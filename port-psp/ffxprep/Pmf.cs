using System.Buffers.Binary;
using System.Text;

namespace FfxPrep;

/// <summary>The movie format of the PSP's games: a header "PSMF" and an MPEG program stream in packs of 2048 bytes with H.264 pictures and ATRAC3plus sound.
/// port-psp/src/movie_pmf.c reads what Write makes. Each picture begins a pack of its own; each pack holds one kind of data.</summary>
static class Pmf
{
    const int Pack = 2048, Clock = 90000, Begin = 90000; // the first picture's time
    const int Samples = 2048; // of a frame of ATRAC3plus
    /// <summary>Samples that the encoder and the decoder put before the sound: a frame, and the filters' 368. Measured with at3tool 2.0 at 64 to 256 kbit/s.</summary>
    public const int Delay = Samples + 368;
    const int SoundAhead = Clock / 2; // the sound lies so much before its picture in the file

    /// <summary>A frame as at3tool wrote it, without the header of 8 bytes that it has in a PMF.</summary>
    sealed record Sound(byte[] Data, int At, int Frame, int Frames, byte Form1, byte Form2)
    {
        public static Sound Read(string path)
        {
            byte[] b = File.ReadAllBytes(path);
            int format = Chunk("fmt "), data = Chunk("data"), frame = BinaryPrimitives.ReadUInt16LittleEndian(b.AsSpan(format + 12));
            int bytes = Math.Min(BinaryPrimitives.ReadInt32LittleEndian(b.AsSpan(data - 4)), b.Length - data);
            byte one = b[format + 42], two = b[format + 43]; // the codec's own two bytes: rate, channels, and the frame's length

            if (BinaryPrimitives.ReadUInt16LittleEndian(b.AsSpan(format)) != 0xFFFE || BinaryPrimitives.ReadInt32LittleEndian(b.AsSpan(format + 4)) != 44100
                || one >> 2 != 0x28 >> 2 || Length(one, two) != frame)
                throw new InvalidDataException("at3tool did not make stereo ATRAC3plus sound with 44100 Hz");
            return new(b, data, frame, bytes / frame, one, two);

            int Chunk(string name)
            {
                for (int at = 12; at + 8 <= b.Length; at += 8 + (BinaryPrimitives.ReadInt32LittleEndian(b.AsSpan(at + 4)) + 1 & ~1))
                    if (Encoding.ASCII.GetString(b, at, 4) == name)
                        return at + 8;
                throw new InvalidDataException("at3tool's file is damaged");
            }
        }
    }

    static int Length(int one, int two) => (((one & 3) << 8 | two) + 1) * 8;

    /// <summary>The places of the pictures in a file of H.264 units: each begins with a delimiter. Key: it has its parameters with it.</summary>
    static List<(int At, int Bytes, bool Key)> Pictures(byte[] b)
    {
        var list = new List<(int At, int Bytes, bool Key)>();
        int begin = -1;
        bool key = false;

        for (int i = 0; (i = b.AsSpan(i).IndexOf<byte>([0, 0, 1]) is >= 0 and var n ? i + n : b.Length) < b.Length - 3; i += 3)
            switch (b[i + 3] & 31)
            {
                case 9:
                    int start = i > 0 && b[i - 1] == 0 ? i - 1 : i;
                    if (begin >= 0)
                        list.Add((begin, start - begin, key));
                    (begin, key) = (start, false);
                    break;
                case 5:
                    key = true;
                    break;
            }
        if (begin >= 0)
            list.Add((begin, b.Length - begin, key));
        return list;
    }

    /// <summary>video: H.264 units with delimiters, 30 pictures a second of 480 x 272. sound: at3tool's file.</summary>
    public static void Write(string video, string sound, string path)
    {
        byte[] units = File.ReadAllBytes(video);
        var pictures = Pictures(units);
        var at3 = Sound.Read(sound);
        int keys = pictures.Count(p => p.Key), map = 0x82 + 2 * 16, head = (map + keys * 10 + Pack - 1) / Pack * Pack, packs = 0, frame = 0, inFrame = 0;
        long now = 0;
        byte[] header = new byte[head], pack = new byte[Pack], frameHead = [0x0F, 0xD0, at3.Form1, at3.Form2, 0, 0, 0, 0];

        if (pictures.Count == 0 || !pictures[0].Key)
            throw new InvalidDataException("the movie does not begin with a whole picture");
        using var f = new FileStream(path, FileMode.Create, FileAccess.Write, FileShare.None, 1 << 20);
        f.Write(header);
        int entry = map;
        for (int i = 0; i < pictures.Count; i++)
        {
            long time = Begin + i * (Clock / 30L);
            var (at, left, key) = pictures[i];

            now = time - Begin;
            while (frame < at3.Frames && Time(frame) < time + SoundAhead)
                SoundPack();
            if (key)
            {
                header[entry + 1] = 0;
                BinaryPrimitives.WriteUInt32BigEndian(header.AsSpan(entry + 2), (uint)time);
                BinaryPrimitives.WriteUInt32BigEndian(header.AsSpan(entry + 6), (uint)packs);
                entry += 10;
            }
            for (bool first = true; left > 0; first = false)
            {
                int p = Start(), stamp = first ? 5 : 0, room = Pack - p - 9 - stamp, fill = left < room && room - left < 8 ? room - left : 0, n = Math.Min(left, room - fill);
                p = Stream(p, 0xE0, 3 + stamp + fill + n, first ? time : -1, fill);
                units.AsSpan(at, n).CopyTo(pack.AsSpan(p));
                Finish(p + n);
                at += n;
                left -= n;
            }
        }
        while (frame < at3.Frames)
            SoundPack();
        long last = Begin + pictures.Count * (Clock / 30L);
        "PSMF0014"u8.CopyTo(header);
        Big(0x08, head);
        Big(0x0C, packs * Pack);
        Big(0x50, 0x4E); // the lengths of what follows
        Moment(0x54, Begin);
        Moment(0x5A, last);
        Big(0x60, 25000); // the highest rate, in units of 50 bytes a second
        Big(0x64, Clock);
        (header[0x68], header[0x69]) = (2, 1);
        Big(0x6A, 0x34);
        Moment(0x6E, Begin);
        Moment(0x74, last);
        header[0x7B] = 1;
        Big(0x7C, 0x22);
        header[0x81] = 2; // streams
        new byte[] { 0xE0, 0, 0x21, 0xEF, 0, 0, 0, 0, 0, 0, 0, 0, 480 / 16, 272 / 16, 0, 0 }.CopyTo(header, 0x82);
        Big(0x86, map);
        Big(0x8A, keys);
        new byte[] { 0xBD, 0, 0x20, 0x04, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 2, 2 }.CopyTo(header, 0x92);
        f.Position = 0;
        f.Write(header);
        f.Flush(true);

        void Big(int at, int value) => BinaryPrimitives.WriteInt32BigEndian(header.AsSpan(at), value);
        void Moment(int at, long time) => BinaryPrimitives.WriteUInt32BigEndian(header.AsSpan(at + 2), (uint)time);

        int Start() // a pack's head
        {
            long t = now;
            pack.AsSpan().Clear();
            new byte[] { 0, 0, 1, 0xBA, (byte)(0x44 | t >> 27 & 0x38 | t >> 28 & 3), (byte)(t >> 20), (byte)(4 | t >> 12 & 0xF8 | t >> 13 & 3), (byte)(t >> 5), (byte)(4 | t << 3 & 0xF8),
                1, 1, 0x86, 0xA3, 0xF8 }.CopyTo(pack, 0);
            return 14;
        }

        int Stream(int p, byte kind, int length, long time, int fill) // the data's head; where the data goes
        {
            new byte[] { 0, 0, 1, kind, (byte)(length >> 8), (byte)length, 0x81, (byte)(time >= 0 ? 0x80 : 0), (byte)((time >= 0 ? 5 : 0) + fill) }.CopyTo(pack, p);
            p += 9;
            if (time >= 0)
            {
                new byte[] { (byte)(0x21 | time >> 29 & 14), (byte)(time >> 22), (byte)(1 | time >> 14), (byte)(time >> 7), (byte)(1 | time << 1) }.CopyTo(pack, p);
                p += 5;
            }
            pack.AsSpan(p, fill).Fill(0xFF);
            return p + fill;
        }

        void Finish(int p)
        {
            if (p < Pack)
            {
                new byte[] { 0, 0, 1, 0xBE, (byte)(Pack - p - 6 >> 8), (byte)(Pack - p - 6) }.CopyTo(pack, p);
                pack.AsSpan(p + 6).Fill(0xFF);
            }
            f.Write(pack);
            packs++;
        }

        void SoundPack() // as many frames as it holds; the last one goes on in the next
        {
            int whole = at3.Frame + 8, p = Start(), room = Pack - p - 9 - 5 - 4, begins = inFrame == 0 ? 0 : whole - inFrame;
            long left = (long)(at3.Frames - frame) * whole - inFrame;
            int fill = left < room && room - left < 8 ? (int)(room - left) : 0, n = (int)Math.Min(left, room - fill);

            p = Stream(p, 0xBD, 3 + 5 + fill + 4 + n, Time(inFrame == 0 ? frame : Math.Min(frame + 1, at3.Frames - 1)), fill);
            BinaryPrimitives.WriteUInt16BigEndian(pack.AsSpan(p + 2), (ushort)Math.Min(begins, n)); // where the first frame begins that the time is of
            p += 4;
            while (n > 0)
            {
                int k = Math.Min(n, inFrame < 8 ? 8 - inFrame : whole - inFrame);
                (inFrame < 8 ? frameHead.AsSpan(inFrame, k) : at3.Data.AsSpan(at3.At + frame * at3.Frame + inFrame - 8, k)).CopyTo(pack.AsSpan(p));
                p += k;
                n -= k;
                inFrame += k;
                if (inFrame == whole)
                    (frame, inFrame) = (frame + 1, 0);
            }
            Finish(p);
        }
    }

    static long Time(int frame) => Begin + ((long)frame * Samples - Delay) * Clock / 44100;

    /// <summary>Reads a file of Write from its first to its last byte. Throws when it is not whole.</summary>
    public static int Check(string path)
    {
        using var f = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.Read, 1 << 20);
        byte[] b = new byte[Pack];
        int pictures = 0, keys = 0, frames = 0, head;
        var sound = new List<byte>();

        f.ReadExactly(b);
        head = BinaryPrimitives.ReadInt32BigEndian(b.AsSpan(8));
        if (!b.AsSpan(0, 8).SequenceEqual("PSMF0014"u8) || head < Pack || head % Pack != 0 || head + (long)BinaryPrimitives.ReadUInt32BigEndian(b.AsSpan(12)) != f.Length || f.Length % Pack != 0
            || b[0x8E] != 480 / 16 || b[0x8F] != 272 / 16)
            throw new InvalidDataException("the file is not a whole movie of this program");
        byte[] header = new byte[head];
        f.Position = 0;
        f.ReadExactly(header);
        int map = BinaryPrimitives.ReadInt32BigEndian(header.AsSpan(0x86)), count = BinaryPrimitives.ReadInt32BigEndian(header.AsSpan(0x8A));
        for (int pack = 0; f.Position < f.Length; pack++)
        {
            f.ReadExactly(b);
            int length = b[18] << 8 | b[19], data = 23 + b[22], end = 20 + length;
            if (b[0] != 0 || b[1] != 0 || b[2] != 1 || b[3] != 0xBA || b[16] != 1 || end > Pack || data > end)
                throw Damaged();
            if (b[17] == 0xE0 && (b[21] & 0x80) != 0)
            {
                if (keys < count && BinaryPrimitives.ReadUInt32BigEndian(header.AsSpan(map + keys * 10 + 6)) == pack
                    && BinaryPrimitives.ReadUInt32BigEndian(header.AsSpan(map + keys * 10 + 2)) == Begin + pictures * (Clock / 30L))
                    keys++;
                if (b[data + 2] != 0 || b[data + 3] != 1 || b[data + 4] != 9)
                    throw Damaged();
                pictures++;
            }
            else if (b[17] == 0xBD)
            {
                sound.AddRange(b.AsSpan(data + 4, end - data - 4));
                int at = 0;
                for (; at + 8 <= sound.Count; frames++)
                {
                    if (sound[at] != 0x0F || sound[at + 1] != 0xD0)
                        throw Damaged();
                    if (at + 8 + Length(sound[at + 2], sound[at + 3]) is var next && next > sound.Count)
                        break;
                    at = next;
                }
                sound.RemoveRange(0, at);
            }
            else if (b[17] != 0xE0)
                throw Damaged();
        }
        if (pictures == 0 || frames == 0 || sound.Count != 0 || keys != count || keys == 0)
            throw Damaged();
        return pictures;

        static InvalidDataException Damaged() => new("the file is damaged");
    }
}
