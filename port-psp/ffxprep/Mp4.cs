using System.Buffers.Binary;
using System.Text;

namespace FfxPrep;

/// <summary>What the PSP's player needs from a movie file, read the way it does (port-psp/src/movie_mp4.c). Check() refuses what it cannot play.</summary>
sealed class Mp4
{
    public int Width, Height, Profile, Level, Pictures, Scale, Step, KeyDistance, LargestPicture;
    public int SoundRate, SoundChannels, SoundFrames, SoundDelay; // delay: samples of the encoder before the first one that is to be heard
    public bool DataLast;

    public static Mp4 Read(string path)
    {
        using var f = File.OpenRead(path);
        var m = new Mp4();
        long at = 0;
        byte[]? moov = null;
        for (byte[] head = new byte[16]; at + 8 <= f.Length;)
        {
            f.Position = at;
            f.ReadExactly(head, 0, 8);
            long size = BinaryPrimitives.ReadUInt32BigEndian(head);
            string type = Encoding.ASCII.GetString(head, 4, 4);
            if (size == 1)
            {
                f.ReadExactly(head, 8, 8);
                size = BinaryPrimitives.ReadInt64BigEndian(head.AsSpan(8));
            }
            if (size < 8 || at + size > f.Length)
                throw new InvalidDataException("the file is not complete");
            if (type == "moov")
            {
                moov = new byte[size - 8];
                f.Position = at + 8;
                f.ReadExactly(moov);
            }
            m.DataLast = type == "mdat" && moov != null;
            at += size;
        }
        if (moov == null)
            throw new InvalidDataException("the file has no index");
        foreach (var track in Boxes(moov).Where(b => b.Type == "trak"))
            m.Track(track.Data);
        return m;
    }

    static List<(string Type, ArraySegment<byte> Data)> Boxes(ArraySegment<byte> d)
    {
        var list = new List<(string, ArraySegment<byte>)>();
        for (int at = 0; at + 8 <= d.Count;)
        {
            int size = BinaryPrimitives.ReadInt32BigEndian(d.AsSpan(at));
            if (size < 8 || at + size > d.Count)
                throw new InvalidDataException("the file's index is damaged");
            list.Add((Encoding.ASCII.GetString(d.AsSpan(at + 4, 4)), d.Slice(at + 8, size - 8)));
            at += size;
        }
        return list;
    }

    static ArraySegment<byte> Find(ArraySegment<byte> d, params string[] path)
    {
        foreach (string p in path)
            d = Boxes(d).Find(b => b.Type == p).Data;
        return d;
    }

    static int Int(ArraySegment<byte> d, int at) => BinaryPrimitives.ReadInt32BigEndian(d.AsSpan(at));

    void Track(ArraySegment<byte> track)
    {
        var media = Find(track, "mdia");
        string kind = Encoding.ASCII.GetString(Find(media, "hdlr").AsSpan(8, 4));
        var table = Find(media, "minf", "stbl");
        var form = Find(table, "stsd");
        var sizes = Find(table, "stsz");
        var times = Find(table, "stts");
        int scale = Int(Find(media, "mdhd"), 12), count = Int(sizes, 8);

        if (Int(times, 4) != 1 && !(kind == "soun" && Int(times, 4) == 2)) // the last sound frame may be shorter
            throw new InvalidDataException("the pictures do not have the same length");
        if (kind == "vide")
        {
            var entry = form.Slice(16);
            if (Encoding.ASCII.GetString(form.AsSpan(12, 4)) != "avc1")
                throw new InvalidDataException("the picture is not H.264");
            (Width, Height) = (BinaryPrimitives.ReadUInt16BigEndian(entry.AsSpan(24)), BinaryPrimitives.ReadUInt16BigEndian(entry.AsSpan(26)));
            var config = Boxes(entry.Slice(78)).Find(b => b.Type == "avcC").Data;
            (Profile, Level, Pictures, Scale, Step) = (config[1], config[3], count, scale, Int(times, 12));
            for (int i = 0; i < count && Int(sizes, 4) == 0; i++)
                LargestPicture = Math.Max(LargestPicture, Int(sizes, 12 + i * 4));
            var keys = Find(table, "stss");
            int before = 1;
            for (int i = 0; keys.Count > 0 && i <= Int(keys, 4); i++)
            {
                int key = i < Int(keys, 4) ? Int(keys, 8 + i * 4) : count + 1;
                KeyDistance = Math.Max(KeyDistance, key - before);
                before = key;
            }
            if (Boxes(table).Any(b => b.Type == "ctts"))
                throw new InvalidDataException("the pictures are not in the order in which they are shown");
        }
        else if (kind == "soun")
        {
            if (Encoding.ASCII.GetString(form.AsSpan(12, 4)) != "mp4a" || Int(times, 12) != 1024)
                throw new InvalidDataException("the sound is not AAC");
            (SoundRate, SoundChannels, SoundFrames) = (scale, BinaryPrimitives.ReadUInt16BigEndian(form.AsSpan(16 + 16)), count);
            if (Boxes(track).Any(b => b.Type == "edts") && Find(track, "edts", "elst") is { Count: >= 20 } edit)
                SoundDelay = Int(edit, 12);
        }
    }

    public void Check(int pictures, int rateNumber, int rateScale, bool sound)
    {
        if (Width != 480 || Height != 272 || Profile != 77 || Level > 21)
            throw new InvalidDataException($"wrong picture format: {Width}x{Height}, profile {Profile}, level {Level}");
        if ((long)Scale * rateScale != (long)Step * rateNumber)
            throw new InvalidDataException($"wrong picture rate: {Scale}/{Step}");
        if (pictures > 0 && Pictures != pictures)
            throw new InvalidDataException($"{Pictures} pictures in the place of {pictures}");
        if (Pictures == 0 || KeyDistance > (rateNumber + rateScale - 1) / rateScale + 1 || !DataLast)
            throw new InvalidDataException("the file does not have the order that the player needs");
        if (sound != SoundFrames > 0 || sound && (SoundRate != 44100 || SoundChannels != 2))
            throw new InvalidDataException($"wrong sound: {SoundRate} Hz, {SoundChannels} channels");
    }
}
