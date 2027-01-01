namespace FfxPrep;

/// <summary>What a running preparation tells: a line about the present step, its share, and the lines of the report.</summary>
sealed class Job(CancellationToken stop, Action<string> say, Action<string> log, Action<double> progress)
{
    readonly Lock gate = new();
    long done, total = 1;
    public CancellationToken Stop { get; } = stop;
    /// <summary>Movies that were made or compared in this run: the next disc shares them, and a memory stick is slow.</summary>
    public readonly System.Collections.Concurrent.ConcurrentDictionary<string, bool> Sure = new(StringComparer.OrdinalIgnoreCase);
    /// <summary>In front of what is said now, e.g. "Disc 2 of 3: ".</summary>
    public string Before = "";

    public void Say(string text) { lock (gate) say(Before + text); }
    public void Log(string text) { lock (gate) log(text); }

    /// <summary>A new part of the work with so many units.</summary>
    public void Begin(long units)
    {
        lock (gate)
        {
            (done, total) = (0, Math.Max(1, units));
            progress(0);
        }
    }

    public void Add(long units)
    {
        lock (gate)
        {
            done += units;
            progress(Math.Clamp((double)done / total, 0, 1));
        }
    }
}

static class Crc32
{
    static readonly uint[] Table = Make();

    static uint[] Make()
    {
        var t = new uint[256];
        for (uint i = 0; i < 256; i++)
        {
            uint c = i;
            for (int k = 0; k < 8; k++)
                c = c >> 1 ^ (0xEDB88320 & (uint)-(int)(c & 1));
            t[i] = c;
        }
        return t;
    }

    public static uint Of(ReadOnlySpan<byte> data, uint before = 0)
    {
        uint c = ~before;
        foreach (byte b in data)
            c = c >> 8 ^ Table[(byte)c ^ b];
        return ~c;
    }

    public static uint OfFile(string path, CancellationToken stop)
    {
        using var f = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.Read, 1);
        byte[] b = new byte[1 << 20];
        uint c = 0;
        for (int n; (n = f.Read(b)) > 0; stop.ThrowIfCancellationRequested())
            c = Of(b.AsSpan(0, n), c);
        return c;
    }
}
