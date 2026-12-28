using System.Buffers.Binary;

namespace OpenSpira.PS2;

/// <summary>FINAL FANTASY X (PS2) movie container: per-picture chunks holding an IPU-style MPEG-2
/// macroblock layer (intra pictures and forward-predicted pictures) plus PCM / DPCM / LZ+DPCM audio.
/// Rebuilds a standard MPEG-2 video elementary stream and decodes the audio to 48 kHz stereo PCM.
/// Format description and evidence: docs/FFX_IPU_FORMAT.md. Own implementation; the VLC tables are
/// the ISO/IEC 13818-2 tables B-1, B-9, B-10, B-12, B-13, B-14 and B-15.</summary>
public sealed partial class Ps2FfxMovie
{
    /// <summary>One table entry of the companion file = one picture (+ optional audio block).</summary>
    public sealed record Chunk(int Index,int Offset,int Length,int VideoOffset,int VideoSize,int UnitCount,bool Intra,
        int IntraQuantiser,int InterQuantiser,int WidthMb,int HeightMb,int Flags,
        int AudioOffset,int AudioType,int AudioDecodedSize,int AudioStoredSize,int Ac3Size)
    {
        /// <summary>True when intra DC values are stored with 10 bits (reset 512) instead of 8 (reset 128).</summary>
        public bool WideDc=>Flags!=0;
    }
    public const int BorderMacroblocks=2,SampleRate=48000,Channels=2;

    readonly byte[] data;
    /// <summary>The complete movie file (shared with <see cref="Ps2FfxMovieDecoder"/>; do not modify).</summary>
    internal byte[] Data=>data;
    readonly byte[] intraMatrix=new byte[64],nonIntraMatrix=new byte[64];
    readonly List<Chunk> chunks=new();
    public IReadOnlyList<Chunk> Chunks=>chunks;
    /// <summary>Quantiser matrices of the companion file in raster order.</summary>
    public ReadOnlySpan<byte> IntraMatrix=>intraMatrix;
    public ReadOnlySpan<byte> NonIntraMatrix=>nonIntraMatrix;
    public int WidthMb=>chunks.Count>0?chunks[0].WidthMb:0;
    public int HeightMb=>chunks.Count>0?chunks[0].HeightMb:0;
    public int Width=>WidthMb*16;
    public int Height=>HeightMb*16;
    /// <summary>True when one audio block carries 4 x 1920 stereo samples (25 pictures per second).</summary>
    public bool Pal{get;}
    public int PictureRate=>Pal?25:30;

    /// <param name="movie">Complete movie file (even file index).</param>
    /// <param name="companion">File with index movie-1: 2 x 64 matrix bytes + u32 chunk sizes.</param>
    public Ps2FfxMovie(byte[] movie,ReadOnlySpan<byte> companion)
    {
        data=movie??throw new ArgumentNullException(nameof(movie));
        if(companion.Length<132)throw new InvalidDataException("Movie companion file is too short.");
        companion[..64].CopyTo(intraMatrix);companion.Slice(64,64).CopyTo(nonIntraMatrix);
        foreach(byte b in companion[..128])if(b==0)throw new InvalidDataException("Movie companion file has no quantiser matrices.");
        long at=0;
        for(int p=128;p+4<=companion.Length;p+=4)
        {
            uint size=BinaryPrimitives.ReadUInt32LittleEndian(companion[p..]);
            if(size==0)break;
            if(size<48||at+size>data.Length)throw new InvalidDataException($"Movie chunk {chunks.Count} exceeds the movie file.");
            int o=(int)at;
            uint video=U32(o);
            if(video>size-48)throw new InvalidDataException($"Movie chunk {chunks.Count}: bad picture size.");
            int a=o+16+(int)video;
            uint type=U32(a),decoded=U32(a+4),stored=U32(a+8),ac3=U32(a+12);
            if(type>=0x100){stored=type;ac3=type>0x6400&&type!=0x7800?type-0x6400:0;}
            if(stored>size-48-video||ac3>stored)throw new InvalidDataException($"Movie chunk {chunks.Count}: bad audio size.");
            chunks.Add(new Chunk(chunks.Count,o,(int)size,o+16,(int)video,(int)U32(o+4),data[o+8]==0,data[o+9],data[o+10],data[o+11],data[o+12],
                data[o+13]|data[o+14]<<8|data[o+15]<<16,a+16,(int)type,(int)decoded,(int)stored,(int)ac3));
            at+=size;
        }
        foreach(var c in chunks)
        {
            if(c.AudioType==0)continue;
            Pal=DecodeAudio(c).Length>=2*7000;break;
        }
    }
    uint U32(int at)=>BinaryPrimitives.ReadUInt32LittleEndian(data.AsSpan(at,4));

    // ---------------------------------------------------------------- movie number -> disc files

    /// <summary>Movie table of the game executable (SCES_504.92 0x30D438, SLPS_250.88 0x30D0B8; the 104
    /// bytes are identical on both discs): the script's movie number is a byte offset into it,
    /// [number] = file index inside the disc module, [number + 1] = disc module (21 or 49). Valid movie
    /// numbers are therefore even (0 = opening). Lookup function: PAL 0x159E80, International 0x159E60.</summary>
    static ReadOnlySpan<byte> MovieTable=>[0,21,2,21,4,21,6,21,8,21,73,49,75,49,77,49,16,21,79,49,20,21,22,21,24,21,26,21,28,21,30,21,
        32,21,34,21,36,21,87,49,83,49,42,21,44,21,46,21,48,21,0,49,2,49,4,49,6,49,8,49,10,49,12,49,14,49,16,49,18,49,20,49,22,49,24,49,
        26,49,89,49,30,49,32,49,34,49,36,49,85,49,40,49,81,49,44,49,46,49,48,49,50,49,52,49];
    /// <summary>Highest script movie number that names an IPU movie.</summary>
    public const int LastMovieNumber=102;

    /// <summary>Disc files of the movie a script starts with native 0xB000 (movie number, flags).
    /// The table entry names the index file ("companion": matrices + chunk sizes); the picture/sound
    /// data is the following file, as in the game (PAL 0x1598EC: file and file + 1). Movie 0 is
    /// 16163/16164 on SLPS_250.88 and 16114/16115 on SCES_504.92.</summary>
    /// <returns>The movie data file, or null when the number is not an IPU movie of this disc (odd or
    /// out of range numbers; 104..120 are single files of another format in module 49, index number - 50)
    /// or the files are missing.</returns>
    public static GameFileId? FileForMovie(IGameSource source,int movieNumber,out GameFileId companion)
    {
        companion=default;
        ArgumentNullException.ThrowIfNull(source);
        if(movieNumber<0||movieNumber>LastMovieNumber||(movieNumber&1)!=0)return null;
        int module=MovieTable[movieNumber+1];
        var first=source.Profile?.Modules;
        if(first==null||module>=first.Length||first[module]<0)return null;
        int index=first[module]+MovieTable[movieNumber];
        GameResource table=null,movie=null;
        foreach(var f in source.Files)
        {
            if(f.Module!=module)continue;
            if(f.Id.Value==index)table=f;else if(f.Id.Value==index+1)movie=f;
        }
        if(table==null||movie==null||table.Size<132||movie.Size<48)return null;
        companion=table.Id;
        return movie.Id;
    }
    /// <summary>Loads the movie with the given script movie number; null when the disc has none.</summary>
    public static Ps2FfxMovie Open(IGameSource source,int movieNumber)
    {
        if(FileForMovie(source,movieNumber,out var companion) is not GameFileId movie)return null;
        return new Ps2FfxMovie(source.Read(movie),source.Read(companion));
    }

    // ---------------------------------------------------------------- audio

    /// <summary>Decodes the audio block of one chunk to interleaved 16-bit stereo (empty when the chunk has none).</summary>
    public short[] DecodeAudio(Chunk c)
    {
        var src=data.AsSpan(c.AudioOffset,c.AudioStoredSize-c.Ac3Size);
        short[] planar;
        switch(c.AudioType)
        {
            case 0:return [];
            case 0x40:planar=Dpcm(src[..Math.Min(src.Length,c.AudioDecodedSize)]);break;
            case 0x50:case 0x51:
                if(src.Length<5||src[0]!=c.AudioType-0x4f)throw new InvalidDataException($"Movie chunk {c.Index}: unsupported audio compression {(src.Length>0?src[0]:-1)}.");
                planar=Dpcm(Unpack(src[5..],c.AudioDecodedSize,c.AudioType==0x51));break;
            case 0x7800:planar=Pcm(src[..Math.Min(src.Length,c.AudioDecodedSize)]);break;
            case 0x6400:case 0x8000:case 0x8700:planar=Pcm(src[..0x6400]);break;
            default:throw new InvalidDataException($"Movie chunk {c.Index}: unsupported audio type 0x{c.AudioType:x}.");
        }
        // 256 samples of the left channel, then 256 of the right; an incomplete block is dropped.
        int blocks=planar.Length/512;
        var pcm=new short[blocks*512];
        for(int b=0;b<blocks;b++)for(int i=0;i<256;i++){pcm[b*512+i*2]=planar[b*512+i];pcm[b*512+i*2+1]=planar[b*512+256+i];}
        return pcm;
    }
    static short[] Pcm(ReadOnlySpan<byte> s)
    {
        var o=new short[s.Length/2];
        for(int i=0;i<o.Length;i++)o[i]=BinaryPrimitives.ReadInt16LittleEndian(s[(i*2)..]);
        return o;
    }
    /// <summary>Delta code: byte with bit 7 = signed 7-bit step, otherwise two bytes = signed 15-bit step.
    /// One accumulator (wrapping 16 bit) runs through the whole block and starts at 0.</summary>
    static short[] Dpcm(ReadOnlySpan<byte> s)
    {
        var o=new List<short>(s.Length);
        int acc=0;
        for(int i=0;i<s.Length;)
        {
            int b=s[i++],step;
            if((b&0x80)!=0)step=(b&0x7f)<<25>>25;
            else{step=b<<25>>17;if(i<s.Length)step|=s[i];i++;}
            acc=(short)(acc+step);
            o.Add((short)acc);
        }
        return o.ToArray();
    }
    /// <summary>LZ77/RLE layer in front of the delta code. Control byte: 0 = end, 1..0x7d = literals,
    /// 0x7e = short fill, 0x7f = long fill, bit 7 = match (type 1: 4-bit length/11-bit distance,
    /// type 2: 3-bit length/12-bit distance). Bytes before the start of the output read as 0.</summary>
    static byte[] Unpack(ReadOnlySpan<byte> s,int size,bool wide)
    {
        var o=new byte[size];
        int p=0,i=0;
        while(i<s.Length&&p<size)
        {
            int b=s[i++];
            if(b==0)break;
            if(b>=0x80)
            {
                if(i>=s.Length)break;
                int length=(wide?b>>4&7:b>>3&15)+3,distance=((wide?b&15:b&7)<<8|s[i++])+1;
                for(;length>0&&p<size;length--,p++)o[p]=p>=distance?o[p-distance]:(byte)0;
            }
            else if(b<0x7e)
            {
                int n=Math.Min(b,Math.Min(s.Length-i,size-p));
                s.Slice(i,n).CopyTo(o.AsSpan(p));i+=b;p+=n;
            }
            else
            {
                int n;byte value;
                if(b==0x7e){if(i+2>s.Length)break;n=s[i]+4;value=s[i+1];i+=2;}
                else{if(i+3>s.Length)break;n=s[i]|s[i+1]<<8;value=s[i+2];i+=3;}
                n=Math.Min(n,size-p);
                o.AsSpan(p,n).Fill(value);p+=n;
            }
        }
        return p==size?o:o[..p];
    }
    /// <summary>All audio as interleaved 16-bit stereo, 48 kHz.</summary>
    public short[] DecodePcm()
    {
        var all=new List<short>();
        foreach(var c in chunks)all.AddRange(DecodeAudio(c));
        return all.ToArray();
    }

    // ---------------------------------------------------------------- video


    internal static readonly byte[] Zigzag={0,1,8,16,9,2,3,10,17,24,32,25,18,11,4,5,12,19,26,33,40,48,41,34,27,20,13,6,7,14,21,28,
        35,42,49,56,57,50,43,36,29,22,15,23,30,37,44,51,58,59,52,45,38,31,39,46,53,60,61,54,47,55,62,63};

    void SequenceHeader(BitWriter w,int widthMb,int heightMb,bool square,int rate)
    {
        w.Bits(0x1b3,32);w.Bits(widthMb*16,12);w.Bits(heightMb*16,12);
        w.Bits(square?1:2,4);w.Bits(rate,4);
        w.Bits(0x9c40,18);w.Bits(1,1);w.Bits(112,10);w.Bits(0,1);   // 16 Mbit/s, VBV 224 KB, not constrained
        w.Bits(1,1);foreach(byte z in Zigzag)w.Bits(intraMatrix[z],8);
        w.Bits(1,1);foreach(byte z in Zigzag)w.Bits(nonIntraMatrix[z],8);
        // sequence_extension: MP@HL, progressive, 4:2:0, no size/bit-rate extension bits
        w.Bits(0x1b5,32);w.Bits(1,4);w.Bits(0x44,8);w.Bits(1,1);w.Bits(1,2);w.Bits(0,4);w.Bits(0,12);w.Bits(1,1);w.Bits(0,8);w.Bits(0,1);w.Bits(0,7);
    }

    /// <summary>Output-side predictor state of one slice.</summary>
    sealed class SliceState
    {
        public readonly int[] Dc=new int[3];
        public int Quantiser,MotionX,MotionY,Reset;
        public void ResetDc(){Dc[0]=Dc[1]=Dc[2]=Reset;}
    }
    static void WriteDc(BitWriter w,SliceState s,int component,int value)
    {
        int diff=value-s.Dc[component],size=0;
        s.Dc[component]=value;
        for(int a=Math.Abs(diff);a!=0;a>>=1)size++;
        var t=component==0?DcSizeLuma:DcSizeChroma;
        for(int i=0;i<t.Length;i+=3)if(t[i+2]==size){w.Bits(t[i],t[i+1]);break;}
        if(size>0)w.Bits(diff<0?diff+(1<<size)-1:diff,size);
    }
    /// <summary>Copies one intra block: the DC difference is recomputed against the output predictor
    /// (the source predictor is only reset at the start of a picture), the AC codes (table B-15) are copied.</summary>
    static void IntraBlock(BitReader r,BitWriter w,SliceState s,int[] sourceDc,int component)
    {
        var t=component==0?DcLumaLookup:DcChromaLookup;
        int e=t[r.Peek(10)];
        if(e==0)throw new InvalidDataException("Invalid DC size code in movie picture.");
        r.Skip(e&255);
        int size=e>>8,diff=0;
        if(size>0){diff=r.Read(size);if(diff<1<<size-1)diff-=(1<<size)-1;}
        sourceDc[component]+=diff;
        WriteDc(w,s,component,sourceDc[component]);
        CopyCoefficients(r,w,CoefB15Lookup,false);
    }
    static void CopyCoefficients(BitReader r,BitWriter w,int[] table,bool first)
    {
        for(int n=0;n<=64;n++,first=false)
        {
            int window=r.Peek(16);
            if(first&&window>=0x8000){w.Bits(r.Read(2),2);continue;}   // "1s" = run 0, level 1 as first coefficient
            int e=table[window];
            if(e==0)throw new InvalidDataException("Invalid DCT coefficient code in movie picture.");
            int length=e&255,run=e>>16;
            if(run==64){w.Bits(r.Read(length),length);return;}
            if(run==65)length+=17;                                      // escape: 6-bit run + 12-bit level
            length++;
            w.Bits(r.Read(length),length);
        }
        throw new InvalidDataException("Movie picture block has more than 64 coefficients.");
    }
    static int ReadIncrement(BitReader r)
    {
        for(int sum=0;;)
        {
            int e=AddrLookup[r.Peek(11)];
            if(e==0)throw new InvalidDataException("Invalid macroblock code in movie picture.");
            r.Skip(e&255);
            int v=e>>8;
            if(v==134)continue;
            if(v==133){sum+=33;continue;}
            return sum+v;
        }
    }
    static int ReadMotion(BitReader r)
    {
        if(r.Read(1)==1)return 0;
        int e=MotionLookup[r.Peek(9)];
        if(e==0)throw new InvalidDataException("Invalid motion code in movie picture.");
        r.Skip(e&255);
        return r.Read(1)==1?-(e>>8):e>>8;
    }


    // ---------------------------------------------------------------- bit streams and tables

    sealed class BitReader(byte[] data,int offset,int length)
    {
        int bit;
        public int Position=>bit;
        public int Peek(int count)
        {
            int at=offset+(bit>>3),end=offset+length;
            uint v=0;
            for(int i=0;i<4;i++)v=v<<8|(at+i<end?data[at+i]:0u);
            return (int)(v<<(bit&7)>>32-count);
        }
        public void Skip(int count)=>bit+=count;
        public int Read(int count)
        {
            if(count<=24){int v=Peek(count);bit+=count;return v;}
            int high=Read(count-16);
            return high<<16|Read(16);
        }
    }
    sealed class BitWriter
    {
        byte[] buffer=new byte[1<<16];
        int length;
        ulong pending;
        int pendingBits;
        public int Length=>length;
        /// <summary>Appends the low <paramref name="count"/> bits (count up to 32), most significant first.</summary>
        public void Bits(int value,int count)
        {
            pending=pending<<count|(uint)value&(count==32?uint.MaxValue:(1u<<count)-1);
            pendingBits+=count;
            while(pendingBits>=8)
            {
                pendingBits-=8;
                if(length==buffer.Length)Array.Resize(ref buffer,length*2);
                buffer[length++]=(byte)(pending>>pendingBits);
            }
        }
        public void Align(){if(pendingBits>0)Bits(0,8-pendingBits);}
        /// <summary>Both writers must be byte aligned.</summary>
        public void Append(BitWriter other)
        {
            if(length+other.length>buffer.Length)Array.Resize(ref buffer,Math.Max(buffer.Length*2,length+other.length));
            Buffer.BlockCopy(other.buffer,0,buffer,length,other.length);
            length+=other.length;
        }
        public void CopyTo(Stream s)=>s.Write(buffer,0,length);
        public void Clear(){length=0;pending=0;pendingBits=0;}
    }

    // code, length, value triples (coefficients: value = run << 8 | level, run 64 = end of block, 65 = escape;
    // address increment: 133 = escape, 134 = stuffing; motion codes without the leading 0 bit and sign)
    static readonly ushort[] CoefB14={3,2,1,2,2,16384,3,3,257,5,4,513,4,4,2,7,5,769,6,5,1025,5,5,3,7,6,1281,6,6,258,5,6,1537,4,6,1793,1,6,16640,7,7,2049,6,7,4,5,7,2305,4,7,514,39,8,2561,38,8,5,37,8,259,36,8,770,35,8,2817,34,8,3073,33,8,6,32,8,3329,15,10,1026,14,10,3585,13,10,3841,12,10,260,11,10,515,10,10,7,9,10,1282,8,10,4097,31,12,4353,30,12,1538,29,12,8,28,12,771,27,12,261,26,12,4609,25,12,4865,24,12,9,23,12,5121,22,12,5377,21,12,1794,20,12,516,19,12,10,18,12,1027,17,12,2050,16,12,11,31,13,5633,30,13,5889,29,13,6145,28,13,6401,27,13,6657,26,13,12,25,13,13,24,13,14,23,13,15,22,13,262,21,13,263,20,13,517,19,13,772,18,13,1283,17,13,2306,16,13,2562,31,14,16,30,14,17,29,14,18,28,14,19,27,14,20,26,14,21,25,14,22,24,14,23,23,14,24,22,14,25,21,14,26,20,14,27,19,14,28,18,14,29,17,14,30,16,14,31,31,15,264,30,15,265,29,15,266,28,15,267,27,15,268,26,15,269,25,15,270,24,15,32,23,15,33,22,15,34,21,15,35,20,15,36,19,15,37,18,15,38,17,15,39,16,15,40,31,16,6913,30,16,7169,29,16,7425,28,16,7681,27,16,7937,26,16,2818,25,16,3074,24,16,3330,23,16,3586,22,16,3842,21,16,4098,20,16,1539,19,16,271,18,16,272,17,16,273,16,16,274};
    static readonly ushort[] CoefB15={2,2,1,6,3,2,2,3,257,7,4,3,6,4,16384,29,5,5,28,5,4,7,5,769,6,5,258,5,5,513,7,6,1281,6,6,1025,5,6,6,4,6,7,1,6,16640,124,7,9,123,7,8,122,7,2561,121,7,259,120,7,2305,7,7,514,6,7,1537,5,7,2049,4,7,1793,255,8,15,254,8,14,253,8,1026,252,8,515,251,8,13,250,8,12,39,8,260,38,8,770,37,8,3073,36,8,3329,35,8,10,34,8,11,33,8,2817,32,8,261,7,9,3841,5,9,3585,4,9,1282,13,10,4097,12,10,516,31,12,4353,30,12,1538,29,12,8,28,12,771,27,12,261,26,12,4609,25,12,4865,24,12,9,23,12,5121,22,12,5377,21,12,1794,20,12,516,19,12,10,18,12,1027,17,12,2050,16,12,11,31,13,5633,30,13,5889,29,13,6145,28,13,6401,27,13,6657,26,13,12,25,13,13,24,13,14,23,13,15,22,13,262,21,13,263,20,13,517,19,13,772,18,13,1283,17,13,2306,16,13,2562,31,14,16,30,14,17,29,14,18,28,14,19,27,14,20,26,14,21,25,14,22,24,14,23,23,14,24,22,14,25,21,14,26,20,14,27,19,14,28,18,14,29,17,14,30,16,14,31,31,15,264,30,15,265,29,15,266,28,15,267,27,15,268,26,15,269,25,15,270,24,15,32,23,15,33,22,15,34,21,15,35,20,15,36,19,15,37,18,15,38,17,15,39,16,15,40,31,16,6913,30,16,7169,29,16,7425,28,16,7681,27,16,7937,26,16,2818,25,16,3074,24,16,3330,23,16,3586,22,16,3842,21,16,4098,20,16,1539,19,16,271,18,16,272,17,16,273,16,16,274};
    static readonly ushort[] AddrIncrement={1,1,1,3,3,2,2,3,3,3,4,4,2,4,5,3,5,6,2,5,7,7,7,8,6,7,9,11,8,10,10,8,11,9,8,12,8,8,13,7,8,14,6,8,15,23,10,16,22,10,17,21,10,18,20,10,19,19,10,20,18,10,21,35,11,22,34,11,23,33,11,24,32,11,25,31,11,26,30,11,27,29,11,28,28,11,29,27,11,30,26,11,31,25,11,32,24,11,33,15,11,134,8,11,133};
    static readonly ushort[] MotionCode={1,1,1,1,2,2,1,3,3,3,5,4,5,6,5,4,6,6,3,6,7,11,8,8,10,8,9,9,8,10,17,9,11,16,9,12,15,9,13,14,9,14,13,9,15,12,9,16};
    static readonly ushort[] BlockPattern={7,3,60,13,4,4,12,4,8,11,4,16,10,4,32,19,5,12,18,5,48,17,5,20,16,5,40,15,5,28,14,5,44,13,5,52,12,5,56,11,5,1,10,5,61,9,5,2,8,5,62,15,6,24,14,6,36,13,6,3,12,6,63,23,7,5,22,7,9,21,7,17,20,7,33,19,7,6,18,7,10,17,7,18,16,7,34,31,8,7,30,8,11,29,8,19,28,8,35,27,8,13,26,8,49,25,8,21,24,8,41,23,8,14,22,8,50,21,8,22,20,8,42,19,8,15,18,8,51,17,8,23,16,8,43,15,8,25,14,8,37,13,8,26,12,8,38,11,8,29,10,8,45,9,8,53,8,8,57,7,8,30,6,8,46,5,8,54,4,8,58,7,9,31,6,9,47,5,9,55,4,9,59,3,9,27,2,9,39,1,9,0};
    static readonly ushort[] DcSizeLuma={1,2,2,0,2,1,6,3,4,5,3,3,4,3,0,14,4,5,30,5,6,62,6,7,126,7,8,254,8,9,511,9,11,510,9,10};
    static readonly ushort[] DcSizeChroma={2,2,2,1,2,1,0,2,0,6,3,3,14,4,4,30,5,5,62,6,6,126,7,7,254,8,8,510,9,9,1023,10,11,1022,10,10};
    internal static readonly int[] CoefB14Lookup=Lookup(CoefB14,16),CoefB15Lookup=Lookup(CoefB15,16),AddrLookup=Lookup(AddrIncrement,11),
        MotionLookup=Lookup(MotionCode,9),PatternLookup=Lookup(BlockPattern,9),DcLumaLookup=Lookup(DcSizeLuma,10),DcChromaLookup=Lookup(DcSizeChroma,10);
    /// <summary>Prefix lookup: index = next <paramref name="bits"/> stream bits, entry = value &lt;&lt; 8 | length (0 = invalid).</summary>
    static int[] Lookup(ushort[] codes,int bits)
    {
        var t=new int[1<<bits];
        for(int i=0;i<codes.Length;i+=3)
        {
            int shift=bits-codes[i+1];
            for(int k=0;k<1<<shift;k++)t[codes[i]<<shift|k]=codes[i+2]<<8|codes[i+1];
        }
        return t;
    }
}
