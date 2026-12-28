using System.Buffers.Binary;
using System.Runtime.CompilerServices;

namespace OpenSpira.PS2;

/// <summary>Software picture decoder for FINAL FANTASY X (PS2) movies: decodes the IPU macroblock
/// stream of <see cref="Ps2FfxMovie"/> directly to RGBA, without an MPEG-2 round trip and without any
/// operating system or third-party codec. Pure managed code. Format: docs/FFX_IPU_FORMAT.md.
/// <para>Pictures are stored in display order. A predicted picture only references the preceding
/// intra picture, so every picture can be decoded from at most two chunks (cheap random access).</para>
/// <para>Arithmetic follows ISO/IEC 13818-2 (inverse quantisation 7.4.2, saturation, mismatch
/// control, IDCT in double precision rounded to nearest) and matches artifacts/ipu/m2vcheck.py.</para>
/// <para>References outside the picture: the reference picture is surrounded by a 32-pixel black
/// border (Y 16, Cb/Cr 128), exactly the picture <see cref="Ps2FfxMovie.WriteM2v"/> builds with its
/// default border; beyond that border the border edge is repeated, i.e. everything outside the
/// picture reads as black. This is the assumption of ffx2mov; what the console does is not known and
/// only matters for the few macroblocks whose vector leaves the picture.</para></summary>
public sealed class Ps2FfxMovieDecoder
{
    /// <summary>Black border around the reference planes in pixels (luma / chroma).</summary>
    const int PadY=Ps2FfxMovie.BorderMacroblocks*16,PadC=PadY/2;

    sealed class Frame
    {
        public readonly byte[] Y,Cb,Cr;
        public Frame(int strideY,int rowsY,int strideC,int rowsC)
        {
            Y=new byte[strideY*rowsY];Cb=new byte[strideC*rowsC];Cr=new byte[strideC*rowsC];
            Y.AsSpan().Fill(16);Cb.AsSpan().Fill(128);Cr.AsSpan().Fill(128);
        }
    }

    readonly Ps2FfxMovie movie;
    readonly byte[] data;
    readonly IReadOnlyList<Ps2FfxMovie.Chunk> chunks;
    readonly int[] intraBefore;            // per chunk: index of the intra chunk it is predicted from (-1 = none)
    readonly int widthMb,heightMb,strideY,strideC,originY,originC;
    readonly Frame reference,predicted;    // padded planes; the border is filled once and never written
    Frame shown;                           // frame of the most recently decoded picture
    int referenceIndex=-1;                 // chunk whose picture is in "reference"
    int position;
    byte[] rgbaBuffer;

    // per-block state
    readonly int[] coefficients=new int[64],block=new int[64];
    readonly double[] rowPass=new double[64];
    readonly int[] dcPredictor=new int[3];
    readonly int[] intraWeights=new int[64],interWeights=new int[64];   // matrix * quantiser_scale in zigzag order
    int intraWeightScale=-1,interWeightScale=-1;
    int rowMask;                           // bit v set = coefficient row v of the current block is not zero
    int bitPosition,bitEnd;                // absolute bit offsets in "data"

    public Ps2FfxMovie Movie=>movie;
    /// <summary>Visible picture size in pixels (640x416 or 512x416).</summary>
    public int Width{get;}
    public int Height{get;}
    /// <summary>Number of pictures = number of chunks of the movie.</summary>
    public int PictureCount=>chunks.Count;
    /// <summary>Nominal pictures per second (30 or 25). Audio carries exactly 48000 / PictureRate stereo
    /// samples per picture; a player should slave the video to the audio clock.</summary>
    public int PictureRate=>movie.PictureRate;
    public const int SampleRate=Ps2FfxMovie.SampleRate,Channels=Ps2FfxMovie.Channels;
    /// <summary>Display index of the picture the next call of <see cref="Next(Span{byte},out int)"/> returns.</summary>
    public int Position=>position;

    public Ps2FfxMovieDecoder(Ps2FfxMovie movie)
    {
        this.movie=movie??throw new ArgumentNullException(nameof(movie));
        data=movie.Data;chunks=movie.Chunks;
        widthMb=movie.WidthMb;heightMb=movie.HeightMb;
        if(chunks.Count==0||widthMb==0||heightMb==0)throw new InvalidDataException("Movie has no pictures.");
        Width=widthMb*16;Height=heightMb*16;
        intraBefore=new int[chunks.Count];
        for(int i=0,last=-1;i<chunks.Count;i++)
        {
            var c=chunks[i];
            if(c.VideoSize!=0&&(c.WidthMb!=widthMb||c.HeightMb!=heightMb))throw new InvalidDataException($"Movie chunk {i}: picture size changes inside the movie.");
            if(c.VideoSize!=0&&c.Intra)last=i;
            intraBefore[i]=last;
        }
        strideY=Width+2*PadY;strideC=Width/2+2*PadC;
        originY=PadY*strideY+PadY;originC=PadC*strideC+PadC;
        reference=new Frame(strideY,Height+2*PadY,strideC,Height/2+2*PadC);
        predicted=new Frame(strideY,Height+2*PadY,strideC,Height/2+2*PadC);
    }

    /// <summary>Continues with the given display index (any picture; 0 = start of the movie).</summary>
    public void Seek(int displayIndex)
    {
        if(displayIndex<0||displayIndex>chunks.Count)throw new ArgumentOutOfRangeException(nameof(displayIndex));
        position=displayIndex;
    }
    public void Reset()=>Seek(0);

    /// <summary>Decodes the next picture in display order.</summary>
    /// <param name="rgba">Width * Height * 4 bytes (R, G, B, 255), top row first. The array belongs to the
    /// decoder and is overwritten by the next call; copy it if it has to live longer.</param>
    /// <returns>False at the end of the movie.</returns>
    public bool Next(out byte[] rgba,out int displayIndex)
    {
        rgba=rgbaBuffer??=new byte[Width*Height*4];
        return Next(rgba.AsSpan(),out displayIndex);
    }
    /// <summary>Decodes the next picture in display order into a caller-owned buffer of at least
    /// Width * Height * 4 bytes.</summary>
    public bool Next(Span<byte> rgba,out int displayIndex)
    {
        if(rgba.Length<Width*Height*4)throw new ArgumentException("RGBA buffer is too small.",nameof(rgba));
        if(!Advance(out displayIndex))return false;
        ToRgba(shown,rgba);
        return true;
    }
    /// <summary>Decodes the next picture without converting it (frame dropping; costs almost nothing
    /// for predicted pictures that are followed by an intra picture).</summary>
    public bool Skip(out int displayIndex)=>Advance(out displayIndex);

    /// <summary>Interleaved 16-bit stereo samples (48 kHz) stored with the given picture; most pictures
    /// carry none, about every fourth carries the sound of four pictures.</summary>
    public short[] DecodeAudio(int displayIndex)=>movie.DecodeAudio(chunks[displayIndex]);
    /// <summary>The complete sound track, interleaved 16-bit stereo, 48 kHz.</summary>
    public short[] DecodePcm()=>movie.DecodePcm();

    bool Advance(out int displayIndex)
    {
        displayIndex=position;
        if(position>=chunks.Count)return false;
        var c=chunks[position];
        int intra=intraBefore[position];
        if(c.VideoSize==0)
        {
            // no picture data: the previous picture stays on screen
            if(shown==null){if(intra>=0)EnsureReference(intra);shown=reference;}
        }
        else if(c.Intra){EnsureReference(position);shown=reference;}
        else
        {
            if(intra<0)throw new InvalidDataException($"Movie chunk {c.Index}: predicted picture without an intra picture.");
            EnsureReference(intra);
            DecodePredicted(c);
            shown=predicted;
        }
        position++;
        return true;
    }
    void EnsureReference(int index)
    {
        if(referenceIndex==index)return;
        referenceIndex=-1;
        DecodeIntra(chunks[index]);
        referenceIndex=index;
    }

    // ---------------------------------------------------------------- pictures

    void StartPicture(Ps2FfxMovie.Chunk c)
    {
        bitPosition=c.VideoOffset*8;bitEnd=bitPosition+c.VideoSize*8;
        dcPredictor[0]=dcPredictor[1]=dcPredictor[2]=c.WideDc?512:128;
        if(intraWeightScale!=c.IntraQuantiser)
        {
            var m=movie.IntraMatrix;
            for(int n=0;n<64;n++)intraWeights[n]=m[Ps2FfxMovie.Zigzag[n]]*c.IntraQuantiser*2;
            intraWeightScale=c.IntraQuantiser;
        }
        if(interWeightScale!=c.InterQuantiser)
        {
            var m=movie.NonIntraMatrix;
            for(int n=0;n<64;n++)interWeights[n]=m[Ps2FfxMovie.Zigzag[n]]*c.InterQuantiser*2;
            interWeightScale=c.InterQuantiser;
        }
    }
    void DecodeIntra(Ps2FfxMovie.Chunk c)
    {
        StartPicture(c);
        int dcScale=c.WideDc?2:8;
        for(int y=0;y<heightMb;y++)
        {
            for(int x=0;x<widthMb;x++)
            {
                if(Read(1)!=1)throw new InvalidDataException($"Movie chunk {c.Index}: unexpected intra macroblock type.");
                IntraMacroblock(reference,x,y,dcScale);
            }
            if(bitPosition>bitEnd)throw new InvalidDataException($"Movie chunk {c.Index}: picture data is truncated.");
        }
    }
    void DecodePredicted(Ps2FfxMovie.Chunk c)
    {
        StartPicture(c);
        int dcScale=c.WideDc?2:8;
        for(int y=0;y<heightMb;y++)
        {
            for(int x=0;x<widthMb;x++)
            {
                int mode=ReadIncrement();
                while(ReadIncrement()==35){}                          // second code: always present, not used
                if(mode==2){IntraMacroblock(predicted,x,y,dcScale);continue;}
                if(mode!=1&&mode!=3)throw new InvalidDataException($"Movie chunk {c.Index}: unknown macroblock mode {mode}.");
                // four motion codes: coarse x, coarse y (16 pixels), fine x, fine y (1 pixel); absolute, full-pel
                int coarseX=ReadMotion(),coarseY=ReadMotion(),fineX=ReadMotion(),fineY=ReadMotion();
                Predict(x,y,coarseX*16+fineX,coarseY*16+fineY);
                if(mode==3)continue;
                int e=Ps2FfxMovie.PatternLookup[Peek(9)];
                if(e==0)throw new InvalidDataException($"Movie chunk {c.Index}: invalid coded block pattern.");
                bitPosition+=e&255;
                int pattern=e>>8,luma=originY+y*16*strideY+x*16,chroma=originC+y*8*strideC+x*8;
                if((pattern&32)!=0){Coefficients(Ps2FfxMovie.CoefB14Lookup,interWeights,0,false,0);Idct();Add(predicted.Y,luma,strideY);}
                if((pattern&16)!=0){Coefficients(Ps2FfxMovie.CoefB14Lookup,interWeights,0,false,0);Idct();Add(predicted.Y,luma+8,strideY);}
                if((pattern&8)!=0){Coefficients(Ps2FfxMovie.CoefB14Lookup,interWeights,0,false,0);Idct();Add(predicted.Y,luma+8*strideY,strideY);}
                if((pattern&4)!=0){Coefficients(Ps2FfxMovie.CoefB14Lookup,interWeights,0,false,0);Idct();Add(predicted.Y,luma+8*strideY+8,strideY);}
                if((pattern&2)!=0){Coefficients(Ps2FfxMovie.CoefB14Lookup,interWeights,0,false,0);Idct();Add(predicted.Cb,chroma,strideC);}
                if((pattern&1)!=0){Coefficients(Ps2FfxMovie.CoefB14Lookup,interWeights,0,false,0);Idct();Add(predicted.Cr,chroma,strideC);}
            }
            if(bitPosition>bitEnd)throw new InvalidDataException($"Movie chunk {c.Index}: picture data is truncated.");
        }
        if(ReadIncrement()!=4||bitPosition>bitEnd)throw new InvalidDataException($"Movie chunk {c.Index}: missing end marker of predicted picture.");
    }
    void IntraMacroblock(Frame f,int x,int y,int dcScale)
    {
        int luma=originY+y*16*strideY+x*16,chroma=originC+y*8*strideC+x*8;
        IntraBlock(0,dcScale);Put(f.Y,luma,strideY);
        IntraBlock(0,dcScale);Put(f.Y,luma+8,strideY);
        IntraBlock(0,dcScale);Put(f.Y,luma+8*strideY,strideY);
        IntraBlock(0,dcScale);Put(f.Y,luma+8*strideY+8,strideY);
        IntraBlock(1,dcScale);Put(f.Cb,chroma,strideC);
        IntraBlock(2,dcScale);Put(f.Cr,chroma,strideC);
    }
    /// <summary>DC difference (table B-12 / B-13) against the predictor that is only reset at the start of
    /// a picture, AC coefficients with table B-15, inverse DCT into <see cref="block"/>.</summary>
    void IntraBlock(int component,int dcScale)
    {
        int e=(component==0?Ps2FfxMovie.DcLumaLookup:Ps2FfxMovie.DcChromaLookup)[Peek(10)];
        if(e==0)throw new InvalidDataException("Invalid DC size code in movie picture.");
        bitPosition+=e&255;
        int size=e>>8,difference=0;
        if(size>0){difference=Read(size);if(difference<1<<size-1)difference-=(1<<size)-1;}
        int dc=(dcPredictor[component]+=difference)*dcScale;
        Coefficients(Ps2FfxMovie.CoefB15Lookup,intraWeights,1,true,dc);
        Idct();
    }

    /// <summary>Reads the run/level codes of one block up to the end of block, dequantises
    /// (ISO/IEC 13818-2 7.4.2.3: intra 2*level*W*q/32, non-intra (2*level+1)*W*q/32, truncated towards
    /// zero), saturates to -2048..2047 and applies mismatch control (7.4.4).</summary>
    /// <param name="weights">Quantiser matrix * quantiser_scale in zigzag order.</param>
    /// <param name="n">First zigzag position (1 for intra blocks, whose DC is passed in <paramref name="dc"/>).</param>
    void Coefficients(int[] table,int[] weights,int n,bool intra,int dc)
    {
        var f=coefficients;
        Array.Clear(f);
        f[0]=dc;
        int sum=dc,mask=1,round=intra?0:1;
        bool first=!intra;
        for(;;first=false)
        {
            uint window=Window();
            int run,level;
            bool negative;
            if(first&&(int)window<0){run=0;level=1;negative=(window&0x40000000)!=0;bitPosition+=2;}   // "1s"
            else
            {
                int e=table[window>>16];
                if(e==0)throw new InvalidDataException("Invalid DCT coefficient code in movie picture.");
                int length=e&255;
                run=e>>16;
                if(run==64){bitPosition+=length;break;}
                if(run==65)
                {
                    // escape: 6-bit run, 12-bit two's complement level
                    bitPosition+=length;
                    window=Window();
                    run=(int)(window>>26);level=(int)(window>>14)&0xfff;
                    bitPosition+=18;
                    if((level&2047)==0)throw new InvalidDataException("Forbidden escape level in movie picture.");
                    negative=level>=2048;
                    if(negative)level=4096-level;
                }
                else{level=e>>8&255;negative=(window<<length&0x80000000)!=0;bitPosition+=length+1;}
            }
            n+=run;
            if(n>=64)throw new InvalidDataException("Movie picture block has more than 64 coefficients.");
            int value=(2*level+round)*weights[n]>>5;
            value=negative?-Math.Min(value,2048):Math.Min(value,2047);
            int k=Ps2FfxMovie.Zigzag[n++];
            f[k]=value;sum+=value;mask|=1<<(k>>3);
        }
        if((sum&1)==0){f[63]^=1;mask|=0x80;}
        rowMask=mask;
    }

    // ---------------------------------------------------------------- inverse DCT

    // cos(k*pi/16)/2: the orthonormal 8-point DCT basis (C4 is the DC factor 1/sqrt(8))
    const double C1=0.49039264020161522,C2=0.46193976625564337,C3=0.41573480615127262,C4=0.35355339059327379,
        C5=0.27778511650980111,C6=0.19134171618254489,C7=0.09754516100806413;

    /// <summary>Separable 8x8 inverse DCT of <see cref="coefficients"/> in double precision (even/odd
    /// decomposition, no approximations), rounded to the nearest integer into <see cref="block"/>.
    /// Coefficient rows that are zero (<see cref="rowMask"/>) are skipped in the horizontal pass.</summary>
    void Idct()
    {
        var f=coefficients;var t=rowPass;var o=block;
        int mask=rowMask;
        if(mask==1)
        {
            // only the first coefficient row: every output row is the same
            RowIdct(f,t,0);
            for(int x=0;x<8;x++)
            {
                int v=(int)Math.Round(t[x]*C4);
                for(int y=x;y<64;y+=8)o[y]=v;
            }
            return;
        }
        for(int v=0;v<8;v++)
        {
            if((mask>>v&1)!=0)RowIdct(f,t,v*8);
            else t.AsSpan(v*8,8).Clear();
        }
        for(int x=0;x<8;x++)
        {
            double x0=t[x],x1=t[x+8],x2=t[x+16],x3=t[x+24],x4=t[x+32],x5=t[x+40],x6=t[x+48],x7=t[x+56];
            double a0=(x0+x4)*C4,a1=(x0-x4)*C4,a2=x2*C6-x6*C2,a3=x2*C2+x6*C6;
            double e0=a0+a3,e1=a1+a2,e2=a1-a2,e3=a0-a3;
            double o0=x1*C1+x3*C3+x5*C5+x7*C7,o1=x1*C3-x3*C7-x5*C1-x7*C5,o2=x1*C5-x3*C1+x5*C7+x7*C3,o3=x1*C7-x3*C5+x5*C3-x7*C1;
            o[x]=(int)Math.Round(e0+o0);o[x+56]=(int)Math.Round(e0-o0);
            o[x+8]=(int)Math.Round(e1+o1);o[x+48]=(int)Math.Round(e1-o1);
            o[x+16]=(int)Math.Round(e2+o2);o[x+40]=(int)Math.Round(e2-o2);
            o[x+24]=(int)Math.Round(e3+o3);o[x+32]=(int)Math.Round(e3-o3);
        }
    }
    static void RowIdct(int[] f,double[] t,int at)
    {
        double x0=f[at],x1=f[at+1],x2=f[at+2],x3=f[at+3],x4=f[at+4],x5=f[at+5],x6=f[at+6],x7=f[at+7];
        double a0=(x0+x4)*C4,a1=(x0-x4)*C4,a2=x2*C6-x6*C2,a3=x2*C2+x6*C6;
        double e0=a0+a3,e1=a1+a2,e2=a1-a2,e3=a0-a3;
        double o0=x1*C1+x3*C3+x5*C5+x7*C7,o1=x1*C3-x3*C7-x5*C1-x7*C5,o2=x1*C5-x3*C1+x5*C7+x7*C3,o3=x1*C7-x3*C5+x5*C3-x7*C1;
        t[at]=e0+o0;t[at+7]=e0-o0;t[at+1]=e1+o1;t[at+6]=e1-o1;t[at+2]=e2+o2;t[at+5]=e2-o2;t[at+3]=e3+o3;t[at+4]=e3-o3;
    }
    /// <summary>Stores <see cref="block"/> clamped to 0..255 (intra block).</summary>
    void Put(byte[] plane,int at,int stride)
    {
        var o=block;
        for(int y=0;y<64;y+=8,at+=stride)
        {
            var d=plane.AsSpan(at,8);
            for(int x=0;x<8;x++)d[x]=Clamp(o[y+x]);
        }
    }
    /// <summary>Adds <see cref="block"/> to the motion-compensated prediction, clamped to 0..255.</summary>
    void Add(byte[] plane,int at,int stride)
    {
        var o=block;
        for(int y=0;y<64;y+=8,at+=stride)
        {
            var d=plane.AsSpan(at,8);
            for(int x=0;x<8;x++)d[x]=Clamp(d[x]+o[y+x]);
        }
    }
    [MethodImpl(MethodImplOptions.AggressiveInlining)]
    static byte Clamp(int v)=>(uint)v<=255?(byte)v:v<0?(byte)0:(byte)255;

    // ---------------------------------------------------------------- motion compensation

    /// <summary>Copies the 16x16 prediction of one macroblock from the reference picture. The vector is
    /// in full luma pixels; chroma uses the MPEG rule (vector / 2 towards zero in half-pel units, bilinear
    /// interpolation with rounding).</summary>
    void Predict(int mbX,int mbY,int vectorX,int vectorY)
    {
        int x0=mbX*16+vectorX,y0=mbY*16+vectorY,to=originY+mbY*16*strideY+mbX*16;
        byte[] source=reference.Y,target=predicted.Y;
        if(x0>=-PadY&&y0>=-PadY&&x0+16<=Width+PadY&&y0+16<=Height+PadY)
        {
            int from=originY+y0*strideY+x0;
            for(int y=0;y<16;y++,from+=strideY,to+=strideY)source.AsSpan(from,16).CopyTo(target.AsSpan(to,16));
        }
        else
        {
            int maxX=strideY-1,maxY=Height+2*PadY-1;
            for(int y=0;y<16;y++,to+=strideY)
            {
                int row=Math.Clamp(y0+y+PadY,0,maxY)*strideY;
                for(int x=0;x<16;x++)target[to+x]=source[row+Math.Clamp(x0+x+PadY,0,maxX)];
            }
        }
        // the luma vector in half-pel units is 2*v, the chroma vector therefore v half chroma pixels
        int cx=mbX*8+(vectorX>>1),cy=mbY*8+(vectorY>>1),halfX=vectorX&1,halfY=vectorY&1;
        PredictChroma(reference.Cb,predicted.Cb,mbX,mbY,cx,cy,halfX,halfY);
        PredictChroma(reference.Cr,predicted.Cr,mbX,mbY,cx,cy,halfX,halfY);
    }
    void PredictChroma(byte[] source,byte[] target,int mbX,int mbY,int x0,int y0,int halfX,int halfY)
    {
        int to=originC+mbY*8*strideC+mbX*8,width=Width/2,height=Height/2;
        if(x0>=-PadC&&y0>=-PadC&&x0+8+halfX<=width+PadC&&y0+8+halfY<=height+PadC)
        {
            int from=originC+y0*strideC+x0;
            if((halfX|halfY)==0)
            {
                for(int y=0;y<8;y++,from+=strideC,to+=strideC)source.AsSpan(from,8).CopyTo(target.AsSpan(to,8));
                return;
            }
            int right=halfX,below=halfY*strideC,round=halfX+halfY,shift=round;   // 1 -> (a+b+1)>>1, 2 -> (a+b+c+d+2)>>2
            for(int y=0;y<8;y++,from+=strideC,to+=strideC)
            {
                var a=source.AsSpan(from,8+right);var b=source.AsSpan(from+below,8+right);var d=target.AsSpan(to,8);
                if(shift==2)for(int x=0;x<8;x++)d[x]=(byte)(a[x]+a[x+1]+b[x]+b[x+1]+2>>2);
                else for(int x=0;x<8;x++)d[x]=(byte)(a[x]+b[x+right]+1>>1);
            }
            return;
        }
        int maxX=strideC-1,maxY=height+2*PadC-1;
        for(int y=0;y<8;y++,to+=strideC)
        {
            int row0=Math.Clamp(y0+y+PadC,0,maxY)*strideC,row1=Math.Clamp(y0+y+halfY+PadC,0,maxY)*strideC;
            for(int x=0;x<8;x++)
            {
                int column0=Math.Clamp(x0+x+PadC,0,maxX),column1=Math.Clamp(x0+x+halfX+PadC,0,maxX);
                target[to+x]=(byte)(source[row0+column0]+source[row0+column1]+source[row1+column0]+source[row1+column1]+2>>2);
            }
        }
    }

    // ---------------------------------------------------------------- colour conversion

    // BT.601 studio range, single precision like the reference script: Y' = (Y - 16) * 1.164,
    // R = Y' + 1.596 Cr', G = Y' - 0.392 Cb' - 0.813 Cr', B = Y' + 2.017 Cb', clamped and truncated.
    static readonly float[] LumaTable=Table(1.164f,16),CrRed=Table(1.596f,128),CbGreen=Table(0.392f,128),CrGreen=Table(0.813f,128),CbBlue=Table(2.017f,128);
    static float[] Table(float factor,int zero)
    {
        var t=new float[256];
        for(int i=0;i<256;i++)t[i]=(i-zero)*factor;
        return t;
    }
    [MethodImpl(MethodImplOptions.AggressiveInlining)]
    static byte ToByte(float v)=>v>=255f?(byte)255:v>0f?(byte)(int)v:(byte)0;

    /// <summary>YCbCr 4:2:0 -> RGBA; each chroma sample covers 2x2 pixels (no interpolation).</summary>
    void ToRgba(Frame f,Span<byte> rgba)
    {
        int width=Width,half=width/2;
        for(int y=0;y<Height;y++)
        {
            var luma=f.Y.AsSpan(originY+y*strideY,width);
            var cb=f.Cb.AsSpan(originC+(y>>1)*strideC,half);
            var cr=f.Cr.AsSpan(originC+(y>>1)*strideC,half);
            var o=rgba.Slice(y*width*4,width*4);
            for(int x=0;x<half;x++)
            {
                int u=cb[x],v=cr[x];
                float red=CrRed[v],green0=CbGreen[u],green1=CrGreen[v],blue=CbBlue[u];
                float l=LumaTable[luma[2*x]];
                int p=x*8;
                o[p]=ToByte(l+red);o[p+1]=ToByte(l-green0-green1);o[p+2]=ToByte(l+blue);o[p+3]=255;
                l=LumaTable[luma[2*x+1]];
                o[p+4]=ToByte(l+red);o[p+5]=ToByte(l-green0-green1);o[p+6]=ToByte(l+blue);o[p+7]=255;
            }
        }
    }

    // ---------------------------------------------------------------- bit stream (MSB first)

    /// <summary>The next bits of the stream, left aligned; at least 25 bits are valid.</summary>
    [MethodImpl(MethodImplOptions.AggressiveInlining)]
    uint Window()
    {
        int at=bitPosition>>3;
        uint v=(uint)at<=(uint)(data.Length-4)?BinaryPrimitives.ReadUInt32BigEndian(data.AsSpan(at,4)):Tail(at);
        return v<<(bitPosition&7);
    }
    uint Tail(int at)
    {
        uint v=0;
        for(int i=0;i<4;i++)v=v<<8|((uint)(at+i)<(uint)data.Length?data[at+i]:0u);
        return v;
    }
    /// <param name="count">1..24.</param>
    [MethodImpl(MethodImplOptions.AggressiveInlining)]
    int Peek(int count)=>(int)(Window()>>32-count);
    [MethodImpl(MethodImplOptions.AggressiveInlining)]
    int Read(int count){int v=Peek(count);bitPosition+=count;return v;}
    /// <summary>Table B-1 (macroblock_address_increment) code; used for the macroblock mode and the end marker.</summary>
    int ReadIncrement()
    {
        for(int sum=0;;)
        {
            int e=Ps2FfxMovie.AddrLookup[Peek(11)];
            if(e==0||bitPosition>bitEnd)throw new InvalidDataException("Invalid macroblock code in movie picture.");
            bitPosition+=e&255;
            int v=e>>8;
            if(v==134)continue;
            if(v==133){sum+=33;continue;}
            return sum+v;
        }
    }
    /// <summary>Table B-10 motion code with sign, no residual bits.</summary>
    int ReadMotion()
    {
        if(Read(1)==1)return 0;
        int e=Ps2FfxMovie.MotionLookup[Peek(9)];
        if(e==0)throw new InvalidDataException("Invalid motion code in movie picture.");
        bitPosition+=e&255;
        return Read(1)==1?-(e>>8):e>>8;
    }
}
