using System.Globalization;
using System.Security.Cryptography;
using System.Text;
using FFXToolkit.Core.Ps2;
using Microsoft.Win32.SafeHandles;
using OpenSpira.PS2;

namespace FfxPrep;

/// <summary>One file that is made of the disc: runs of its sectors, one behind the other. The last sector may be cut at the file's size.</summary>
sealed class Piece(string name)
{
    public string Name { get; } = name;
    public readonly List<(uint First, uint Count)> Runs = [];
    public long Size;
    public uint Check;
    public string Sha = "";

    public Piece(string name, uint first, long size) : this(name)
    {
        Runs.Add((first, (uint)((size + Extract.Sector - 1) / Extract.Sector)));
        Size = size;
    }

    public void Add(uint first, uint count)
    {
        if (Runs.Count > 0 && Runs[^1] is var last && last.First + last.Count == first)
            Runs[^1] = (last.First, last.Count + count);
        else
            Runs.Add((first, count));
        Size += count * (long)Extract.Sector;
    }

    public bool Same(Piece p) => p.Name == Name && p.Size == Size && p.Runs.SequenceEqual(Runs);
}

/// <summary>INDEX.TXT of a disc's folder, read by src/disc.c of the port: "OPENSPIRA-DATA 1", disc, sectors, for each file a line "file" (name, bytes,
/// CRC-32 of four of its sectors, which the PSP compares at each start, SHA-256) and lines "at" (first sector on the disc, number of sectors), in the
/// end the CRC-32 of the text before.</summary>
sealed class DiscIndex
{
    public const string FileName = "INDEX.TXT";
    const string First = "OPENSPIRA-DATA 1";
    public string Disc = "";
    public long Sectors;
    public List<Piece> Files = [];

    public static DiscIndex? Load(string folder)
    {
        foreach (string name in new[] { FileName, FileName + ".new", FileName + ".old" })
            if (File.Exists(Path.Combine(folder, name)) && Parse(File.ReadAllText(Path.Combine(folder, name))) is { } index)
                return index;
        return null;
    }

    static DiscIndex? Parse(string text)
    {
        int end = text.LastIndexOf("\nend ", StringComparison.Ordinal) + 1;
        var index = new DiscIndex();
        if (end == 0 || !text.StartsWith(First + "\n", StringComparison.Ordinal) || text[(end + 4)..].TrimEnd() != Crc32.Of(Encoding.ASCII.GetBytes(text[..end])).ToString("x8"))
            return null;
        foreach (string[] w in text[..end].Split('\n').Skip(1).Select(l => l.Split(' ')))
            switch (w[0])
            {
                case "disc": index.Disc = w[1]; break;
                case "sectors": index.Sectors = long.Parse(w[1]); break;
                case "file": index.Files.Add(new Piece(w[1]) { Size = long.Parse(w[2]), Check = Convert.ToUInt32(w[3], 16), Sha = w[4] }); break;
                case "at": index.Files[^1].Runs.Add((uint.Parse(w[1]), uint.Parse(w[2]))); break;
            }
        return index;
    }

    public string Text()
    {
        var t = new StringBuilder($"{First}\ndisc {Disc}\nsectors {Sectors}\n");
        foreach (var f in Files)
        {
            t.Append(CultureInfo.InvariantCulture, $"file {f.Name} {f.Size} {f.Check:x8} {f.Sha}\n");
            foreach (var (first, count) in f.Runs)
                t.Append(CultureInfo.InvariantCulture, $"at {first} {count}\n");
        }
        string crc = Crc32.Of(Encoding.ASCII.GetBytes(t.ToString())).ToString("x8");
        return t.Append("end ").Append(crc).Append('\n').ToString();
    }
}

/// <summary>Takes from a disc image what the game needs, into gamedata\SCES-50490: its four file tables, and its program and files in a few large ones. Each
/// of these ends where a file of the game ends and has at most 1 GB; the disc's directory and the program are at the start of the first. The movies' pictures have large files of
/// their own, so that they can be left out. The image is only read. A file gets its name when it was read back and is the same.</summary>
static class Extract
{
    public const int Sector = 2048;
    const int Chunk = 4 << 20, MaxFiles = 24, MaxRuns = 200; // the last two: src/disc.c
    public static long PartBytes = 1L << 30;                 // the tests use smaller ones

    public static string Folder(Destination to, string disc) => Path.Combine(to.Gamedata, disc.Replace(".", "").Replace('_', '-'));

    /// <summary>The numbers of the movies that have a converted file for this disc.</summary>
    public static HashSet<int> Converted(Destination to, string disc) =>
        [.. new[] { "PS2", "HD" }.SelectMany(set => MovieIndex.Load(to.Movies(set), set).Movies
            .Where(e => e.Discs.Split(',').Any(disc.StartsWith) && File.Exists(Path.Combine(to.Movies(set), e.File))).Select(e => e.Movie))];

    /// <summary>What there is to write for this disc, in its order. without: the movies whose original pictures stay out.</summary>
    public static DiscIndex Layout(string image, string disc, HashSet<int> without)
    {
        using var iso = new IsoImage(image);
        using var source = new IsoGameSource(image);
        var table = Ps2Table.Read(iso) ?? throw new InvalidDataException("The disc image has no file table of the game.");
        var index = new DiscIndex { Disc = disc, Sectors = table.EndSector };
        var movies = new Dictionary<int, int>(); // number of the file -> of the movie
        long read = new FileInfo(image).Length;

        if (read % Sector != 0 || iso.VolumeSpace * (long)Sector > read || table.EndSector * (long)Sector > read)
            throw new InvalidDataException("This is not a complete disc image (ISO with sectors of 2048 bytes).");
        for (int n = 0; n <= Ps2FfxMovie.LastMovieNumber; n += 2)
            if (Ps2FfxMovie.FileForMovie(source, n, out _) is { } file)
                movies[file.Value] = n;
        Piece Visible(string name) => iso.Entries.Find(e => e.Path == name) is { } e ? new Piece(name, e.Lba, e.Size) : throw new InvalidDataException($"The disc image has no file {name}.");
        Piece[] sound = [Visible("IOPSOUND.IRX"), Visible("LIBSD.IRX")]; // the port takes two tables from them; it has no use for the other modules (IRX)
        Piece? now = new("DATA_00.BIN"); // first the disc's own directory: with it the PSP's program finds the files below by their names
        byte[] volume = new byte[Sector];
        using (var f = File.OpenRead(image))
        {
            f.Position = 16 * Sector;
            f.ReadExactly(volume);
        }
        now.Add(16, 1);
        now.Add(BitConverter.ToUInt32(volume, 156 + 2), (BitConverter.ToUInt32(volume, 156 + 10) + Sector - 1) / Sector);
        foreach (var (first, count) in new[] { Visible(disc), Visible("SYSTEM.CNF") }.Concat(sound).SelectMany(p => p.Runs))
            now.Add(first, count);
        index.Files.Add(now);
        // the game's own tables, where each file lies and how long it is, by the names that the game has for them; it reads them once, at its start
        index.Files.Add(new Piece("CDROM.MDG", table.MdgSector, table.MdgSize));
        index.Files.Add(new Piece("CDROM.FID", table.FidSector, table.FidSize));
        index.Files.Add(new Piece("SIZETBL.BIN", table.Start(Ps2Table.SizeTblFile), table.Stored(Ps2Table.SizeTblFile)));
        index.Files.Add(new Piece("MODULESIZE.BIN", table.Start(Ps2Table.ModuleSizeFile), table.Stored(Ps2Table.ModuleSizeFile)));
        uint firstFree = iso.Entries.Where(e => !e.IsDir && e.Path != "").Max(e => e.Lba + (e.Size + Sector - 1) / Sector); // behind the disc's visible files
        foreach (bool movie in new[] { false, true })
        {
            if (movie)
                now = null;
            for (int i = 0, k = now == null ? 0 : 1; i < table.Files; i++)
            {
                uint count = table.Sectors(i);
                if (count == 0 || table.Start(i) < firstFree || i is Ps2Table.SizeTblFile or Ps2Table.ModuleSizeFile || movies.ContainsKey(i) != movie || movie && without.Contains(movies[i]))
                    continue;
                if (now == null || now.Size + count * (long)Sector > PartBytes)
                    index.Files.Add(now = new Piece($"{(movie ? "MOVIE" : "DATA")}_{k++:00}.BIN"));
                now.Add(table.Start(i), count);
            }
        }
        if (index.Files.Count > MaxFiles || index.Files.Sum(f => f.Runs.Count) > MaxRuns)
            throw new InvalidDataException("This disc has more parts than the PSP's program can use.");
        return index;
    }

    /// <summary>every: also compare each byte of the files that are there; else their sizes and check sums tell. Returns (written, kept).</summary>
    public static (int Written, int Kept) Run(string image, Destination to, string disc, HashSet<int> without, bool every, Job job)
    {
        string folder = Folder(to, disc), path = Path.Combine(folder, DiscIndex.FileName);
        var index = Layout(image, disc, without);
        var old = DiscIndex.Load(folder);
        bool valid = old != null; // the index fits the files that are there
        int written = 0, number = 0;

        job.Begin(index.Files.Sum(p => p.Size));
        Directory.CreateDirectory(folder);
        using var source = File.OpenHandle(image, FileMode.Open, FileAccess.Read, FileShare.Read, FileOptions.SequentialScan);
        foreach (var p in index.Files)
        {
            string file = Path.Combine(folder, p.Name), what = $"{p.Name} ({++number} of {index.Files.Count}, {Plan.Text(p.Size)})";
            var from = OnDisc(source, p);
            bool there = File.Exists(file) && new FileInfo(file).Length == p.Size;

            if (there && !every && old?.Files.Find(p.Same) is { } known)
            {
                job.Say($"Checking {what}");
                using var f = File.OpenHandle(file);
                if (SampleCheck(InFile(f), p.Size) == known.Check && SampleCheck(from, p.Size) == known.Check)
                {
                    (p.Check, p.Sha) = (known.Check, known.Sha);
                    job.Add(p.Size);
                    continue;
                }
                there = false;
            }
            p.Check = SampleCheck(from, p.Size);
            if (there) // from a run that was stopped, or each byte is wanted
            {
                job.Say($"Comparing {what}");
                p.Sha = Hash(from, p.Size, job, 0.5);
                string is_;
                using (var f = OpenUncached(file))
                    is_ = Hash(InFile(f), p.Size, job, 0.5);
                if (is_ == p.Sha)
                    continue;
                job.Log($"{p.Name} is damaged or of another disc and gets written again.");
                job.Add(-p.Size);
            }
            job.Say($"Writing {what}, {Plan.Text(Destination.Free(folder))} free");
            string temp = file + ".tmp";
            try
            {
                p.Sha = Copy(from, p.Size, temp, job);
                job.Say($"Checking {what}");
                using (var f = OpenUncached(temp))
                    if (Hash(InFile(f), p.Size, job, 0.3) != p.Sha)
                        throw new IOException($"{p.Name} is not the same after writing. Check the memory stick.");
                if (valid)
                    File.Delete(path);
                valid = false;
                File.Move(temp, file, true);
            }
            catch
            {
                Files.Try(() => File.Delete(temp));
                throw;
            }
            written++;
        }
        string text = index.Text();
        if (!valid || old!.Text() != text)
            Files.Replace(path, Encoding.ASCII.GetBytes(text));
        foreach (string f in Mine(folder, disc)) // of an earlier choice
            if (!index.Files.Exists(p => p.Name.Equals(Path.GetFileName(f), StringComparison.OrdinalIgnoreCase)))
                File.Delete(f);
        return (written, index.Files.Count - written);
    }

    /// <summary>The files there that this program makes or made for the disc, without the index.</summary>
    public static IEnumerable<string> Mine(string folder, string disc) =>
        !Directory.Exists(folder) ? [] : new[] { "DATA_??.BIN", "MOVIE_??.BIN", disc, "SYSTEM.CNF", "CDROM.MDG", "CDROM.FID", "SIZETBL.BIN", "MODULESIZE.BIN", "IOPSOUND.IRX", "LIBSD.IRX" }.SelectMany(p => Directory.GetFiles(folder, p));

    delegate int Reader(long at, Span<byte> to);

    static Reader InFile(SafeFileHandle f) => (at, to) => RandomAccess.Read(f, to, at);

    static Reader OnDisc(SafeFileHandle image, Piece p) => (at, to) =>
    {
        int want = (int)Math.Min(to.Length, p.Size - at), done = 0;
        long begin = 0;
        foreach (var (first, count) in p.Runs)
        {
            long length = count * (long)Sector, inside = at + done - begin;
            if (inside >= 0 && inside < length && done < want)
            {
                int n = (int)Math.Min(length - inside, want - done);
                for (int got = 0, k; got < n; got += k)
                    if ((k = RandomAccess.Read(image, to.Slice(done + got, n - got), first * (long)Sector + inside + got)) <= 0)
                        throw new IOException("The disc image ended too early.");
                done += n;
            }
            begin += length;
        }
        return done;
    };

    /// <summary>From the drive itself, not from the memory of Windows (where the drive allows it).</summary>
    static SafeFileHandle OpenUncached(string path)
    {
        try { return File.OpenHandle(path, FileMode.Open, FileAccess.Read, FileShare.Read, (FileOptions)0x20000000); }
        catch (Exception e) when (e is IOException or ArgumentException) { return File.OpenHandle(path, FileMode.Open, FileAccess.Read, FileShare.Read, FileOptions.SequentialScan); }
    }

    static unsafe string Hash(Reader read, long size, Job job, double weight)
    {
        using var sha = IncrementalHash.CreateHash(HashAlgorithmName.SHA256);
        byte* memory = (byte*)System.Runtime.InteropServices.NativeMemory.AlignedAlloc(Chunk, 4096); // reads past the memory of Windows need this
        try
        {
            for (long done = 0; done < size;)
            {
                int got = (int)Math.Min(read(done, new Span<byte>(memory, Chunk)), size - done);
                job.Stop.ThrowIfCancellationRequested();
                if (got <= 0)
                    throw new IOException("A file ended too early.");
                sha.AppendData(new ReadOnlySpan<byte>(memory, got));
                done += got;
                job.Add((long)(got * weight));
            }
        }
        finally { System.Runtime.InteropServices.NativeMemory.AlignedFree(memory); }
        return Convert.ToHexStringLower(sha.GetHashAndReset());
    }

    /// <summary>The whole length is asked for at once, so that the file lies in one piece where the card has room: the PSP then finds each place fast.</summary>
    static string Copy(Reader from, long size, string path, Job job)
    {
        using var sha = IncrementalHash.CreateHash(HashAlgorithmName.SHA256);
        using var to = new FileStream(path, new FileStreamOptions { Mode = FileMode.Create, Access = FileAccess.Write, Share = FileShare.None, BufferSize = 1, PreallocationSize = size });
        byte[] b = new byte[Chunk];
        for (long done = 0; done < size;)
        {
            int got = from(done, b);
            job.Stop.ThrowIfCancellationRequested();
            to.Write(b, 0, got);
            sha.AppendData(b, 0, got);
            done += got;
            job.Add((long)(got * 0.7));
        }
        to.Flush(true);
        return Convert.ToHexStringLower(sha.GetHashAndReset());
    }

    /// <summary>The first and the last sector and two between them, as src/disc.c; behind the file's end are zeros.</summary>
    static uint SampleCheck(Reader read, long size)
    {
        uint crc = 0;
        for (int k = 0; k < 4; k++)
        {
            byte[] b = new byte[Sector];
            read(((size + Sector - 1) / Sector - 1) * k / 3 * Sector, b);
            crc = Crc32.Of(b, crc);
        }
        return crc;
    }
}

static class Files
{
    public static void Try(Action a)
    {
        try { a(); }
        catch (IOException) { }
        catch (UnauthorizedAccessException) { }
    }

    /// <summary>A small file so that at each time either the old or the new one is there: name.new, name, name.old. The PSP takes the first good one.</summary>
    public static void Replace(string path, byte[] data)
    {
        using (var f = new FileStream(path + ".new", FileMode.Create, FileAccess.Write, FileShare.None, 1))
        {
            f.Write(data);
            f.Flush(true);
        }
        if (!File.ReadAllBytes(path + ".new").AsSpan().SequenceEqual(data))
            throw new IOException($"{Path.GetFileName(path)} is not the same after writing.");
        if (File.Exists(path))
            File.Move(path, path + ".old", true);
        File.Move(path + ".new", path);
        Try(() => File.Delete(path + ".old"));
    }
}
