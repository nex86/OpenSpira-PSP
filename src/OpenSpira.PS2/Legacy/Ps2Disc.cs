// PS2 discs of FINAL FANTASY X / X-2: every file of the image with its original path (ISO 9660 boot files + the raw file table,
// Ps2Table), reads (compressed files decoded, Ps2Lz), extraction to a folder with a manifest and the rebuild of an image from it.
// Disc rules (checked on SCES_504.92, SLES_518.17, SLPS_250.88): sectors [0, first file) hold the system area, ISO 9660 + UDF
// metadata and the table (ID block, cdrom.mdg, cdrom.fid); from the first file on the table's files follow each other without gaps
// in table order (entries 0..12 are the ISO 9660 boot files); after the end marker the image is zero up to roundup16(end + 1)
// sectors, whose last sector is the second UDF anchor (partition = 262 .. last sector). Unused bytes of last sectors are zero
// (one exception on SLES_518.17, kept in _disc/slack.bin). Entries with bit 23 are numbers without a file (zero sectors).
// Raw sizes are multiples of 8 (the ISO 9660 size / an equal HD file give the exact one). sizetbl.bin: compressed = roundup8(decoded)
// / 8, raw = stored / 8 (24 bits, wraps for files over 128 MB; its own entry is stale on all discs); modulesize.bin = sectors of
// each module on the FFX discs (not on SLES_518.17: there it is only shifted by the change). No copy of the table elsewhere (ELF,
// IRX, IOPRP234.IMG searched); the ELF only knows the table's sectors.
// The extracted folder: <out>/<ISO 9660 files>, <out>/<paths of the table files> (ffx/master/jppc/..., ffx/proj/..., magic/...:
// the paths of the master tree the disc was built from, "host0:" removed; the disc root equals the HD Remaster's ffx_ps2 folder,
// so <out>/ffx/master/jppc = HD ffx_ps2/ffx/master/jppc), <out>/_unnamed/..., <out>/_disc/ (manifest.json, head.bin = metadata
// sectors, packed.bin = the original compressed streams, slack.bin, tail.bin). Rebuild: unchanged files (compressed ones by SHA-1)
// give the same image; a changed file gets a new entry (compressed again by Ps2Lz), every later file moves, and the table,
// sizetbl.bin, modulesize.bin, ISO 9660 / UDF records and the image size are rewritten.
using System.Security.Cryptography;
using System.Text.Json;
using System.Text.Json.Serialization;

namespace FFXToolkit.Core.Ps2;


/// <summary>One file of the disc.</summary>
public sealed class Ps2File
{
    public int Index = -1;          // table index (-1 = only in the ISO 9660 tree)
    public string Path = "";        // '/' separated
    public string Kind = "raw";     // iso (boot file, also a table entry), raw, packed (decoded on read), opaque (compressed flag but no stream)
    public string Named = "";       // iso, fnd, fnd-module, content, position, unnamed
    public string Type = "";        // detected content type
    public int Module = -1;
    public uint Sector, Sectors;
    public long Stored;             // bytes of the table entry (stored stream for packed)
    public long Size;               // bytes of the file as read / extracted
    public IsoEntry Iso;
    public override string ToString() => $"{Index} {Path} {Size}";
}



public sealed class Ps2Disc : IDisposable
{
    public const int S = 2048;
    public readonly string FilePath;
    public readonly IsoImage Iso;
    public readonly Ps2Table Table;
    public byte[] SizeTbl;
    public string Game, Serial, Region, Language, NameSource;
    public readonly List<Ps2File> Files = new();
    public Ps2File[] ByIndex;
    readonly Dictionary<string, Ps2File> byPath = new(StringComparer.OrdinalIgnoreCase);
    readonly Dictionary<string, SortedSet<string>> dirs = new(StringComparer.OrdinalIgnoreCase);
    readonly Dictionary<string, List<Ps2File>> inDir = new(StringComparer.OrdinalIgnoreCase);
    public DateTime Time;

    public static Ps2Disc Open(string path) => new(path, null);
    /// <summary>Opens with a naming result (Ps2Names.Analyse) instead of the cached / fast one.</summary>
    public static Ps2Disc Open(string path, Ps2Names.Result names) => new(path, names);

    Ps2Disc(string path, Ps2Names.Result names)
    {
        FilePath = System.IO.Path.GetFullPath(path); Iso = new IsoImage(FilePath); Time = File.GetLastWriteTimeUtc(FilePath);
        try
        {
            Table = Ps2Table.Read(Iso);
            DetectGame();
            if (Table != null && Table.Files > Ps2Table.SizeTblFile) { SizeTbl = ReadStored(Ps2Table.SizeTblFile); if (SizeTbl.Length < Table.Files * 3) SizeTbl = null; }
            names ??= Table != null ? Ps2Names.Resolve(this) : null;
            NameSource = names?.Source;
            Build(names);
        }
        catch { Iso.Dispose(); throw; }
    }

    void DetectGame()
    {
        var boot = Iso.Entries.FirstOrDefault(e => e.Path.Equals("SYSTEM.CNF", StringComparison.OrdinalIgnoreCase));
        if (boot != null)
        {
            string cnf = System.Text.Encoding.ASCII.GetString(Iso.ReadFile(boot)); int k = cnf.IndexOf("cdrom0:\\", StringComparison.OrdinalIgnoreCase);
            if (k >= 0) { int e = cnf.IndexOfAny(new[] { ';', '\r', '\n' }, k); Serial = cnf[(k + 8)..(e < 0 ? cnf.Length : e)].Trim(); }
        }
        string title = Table?.Title ?? Iso.VolumeId ?? "";
        Game = title.StartsWith("FINAL_FANTASY_X_2", StringComparison.OrdinalIgnoreCase) ? "FFX-2" : title.StartsWith("FINAL_FANTASY_X", StringComparison.OrdinalIgnoreCase) ? "FFX" : "";
        string s = (Serial ?? "").ToUpperInvariant();
        Region = s.StartsWith("SLPS") || s.StartsWith("SLPM") || s.StartsWith("SCPS") ? "NTSC-J" : s.StartsWith("SLUS") || s.StartsWith("SCUS") ? "NTSC-U" : s.StartsWith("SLES") || s.StartsWith("SCES") ? "PAL" : "";
        // known releases (serial -> language)
        Language = s switch
        {
            "SCES_504.90" or "SLES_518.15" => "English", "SCES_504.91" or "SLES_518.16" => "French", "SCES_504.92" or "SLES_518.17" => "German",
            "SCES_504.93" or "SLES_518.18" => "Italian", "SCES_504.94" or "SLES_518.19" => "Spanish", "SLUS_203.12" or "SLUS_206.72" => "English",
            "SLPM_675.13" or "SLPS_250.88" or "SLPM_654.78" => "Japanese", _ => ""
        };
    }

    // ------------------------------------------------------------------ file list
    void Build(Ps2Names.Result names)
    {
        var t = Table; var isoByLba = new Dictionary<uint, IsoEntry>();
        foreach (var e in Iso.Entries) if (!e.IsDir) isoByLba.TryAdd(e.Lba, e);
        var usedIso = new HashSet<IsoEntry>();
        if (t != null)
        {
            ByIndex = new Ps2File[t.Files];
            for (int i = 0; i < t.Files; i++)
            {
                if (t.Absent(i)) continue;
                var f = new Ps2File { Index = i, Sector = t.Start(i), Sectors = t.Sectors(i), Stored = t.Stored(i), Module = t.Module(i) };
                if (isoByLba.TryGetValue(f.Sector, out var ie) && (ie.Size + S - 1) / S <= Math.Max(1, f.Sectors) && usedIso.Add(ie))
                { f.Kind = "iso"; f.Iso = ie; f.Path = ie.Path; f.Size = ie.Size; f.Named = "iso"; }
                else
                {
                    f.Kind = t.Packed(i) ? "packed" : "raw";
                    f.Size = f.Stored;
                    if (f.Kind == "packed")
                    {
                        long ds = names?.Size?[i] ?? -1;
                        if (ds >= 0) f.Size = ds; else { long sv = Ps2Table.SizeTbl(SizeTbl, i); if (sv >= 0) f.Size = sv; }
                        if (names?.Opaque != null && names.Opaque[i]) { f.Kind = "opaque"; f.Size = f.Stored; }
                    }
                    else if (names?.Size != null && names.Size[i] >= 0) f.Size = names.Size[i];
                    f.Path = names?.Path?[i]; f.Named = names?.How?[i] ?? "unnamed"; f.Type = names?.Type?[i] ?? "";
                    if (string.IsNullOrEmpty(f.Path)) { f.Path = $"_unnamed/{i:D5}{(f.Type != "" ? "_" + f.Type : "")}.bin"; f.Named = "unnamed"; }
                }
                ByIndex[i] = f; Files.Add(f);
            }
        }
        foreach (var e in Iso.Entries) if (!e.IsDir && !usedIso.Contains(e)) Files.Add(new Ps2File { Kind = "iso", Iso = e, Path = e.Path, Size = e.Size, Sector = e.Lba, Sectors = (e.Size + S - 1) / S, Stored = e.Size, Named = "iso" });
        // unique paths: a second file with the same path gets its table index
        foreach (var f in Files)
        {
            if (byPath.ContainsKey(f.Path)) { string ext = System.IO.Path.GetExtension(f.Path); f.Path = f.Path[..^ext.Length] + $".{f.Index:D5}" + ext; }
            byPath[f.Path] = f;
            int sl = f.Path.LastIndexOf('/'); string dir = sl < 0 ? "" : f.Path[..sl];
            if (!inDir.TryGetValue(dir, out var l)) inDir[dir] = l = new(); l.Add(f);
            for (string d = dir; d != "";)
            {
                int s2 = d.LastIndexOf('/'); string parent = s2 < 0 ? "" : d[..s2], leaf = s2 < 0 ? d : d[(s2 + 1)..];
                if (!dirs.TryGetValue(parent, out var sub)) dirs[parent] = sub = new(StringComparer.OrdinalIgnoreCase);
                if (!sub.Add(leaf)) break; d = parent;
            }
        }
    }

    static string Norm(string s) => s.Replace('\\', '/').Trim('/');
    public Ps2File Find(string inner) => byPath.TryGetValue(Norm(inner), out var f) ? f : null;
    public bool Exists(string inner) => byPath.ContainsKey(Norm(inner));
    public bool DirExists(string inner) { var d = Norm(inner); return d == "" || dirs.ContainsKey(d) || inDir.ContainsKey(d); }
    public long Length(string inner) => Find(inner)?.Size ?? -1;

    // ------------------------------------------------------------------ reads
    /// <summary>The stored bytes of table entry i (Stored long).</summary>
    public byte[] ReadStored(int i) { var b = new byte[Table.Stored(i)]; Iso.Read(Table.Start(i) * (long)S, b); return b; }

    readonly object cacheLock = new(); int cacheIdx = -1; byte[] cacheData;

    /// <summary>Decoded content of a compressed entry (lenient: as long as the stream says; the last one is cached).</summary>
    public byte[] Decoded(int i)
    {
        lock (cacheLock) if (cacheIdx == i) return cacheData;
        var d = Ps2Lz.Decode(ReadStored(i), out _);
        lock (cacheLock) { cacheIdx = i; cacheData = d; }
        return d;
    }

    public byte[] Read(string inner) => Read(Find(inner) ?? throw new FileNotFoundException("not on the disc: " + inner));

    public byte[] Read(Ps2File f)
    {
        if (f.Size > 0x40000000) throw new IOException("file too large to read in one piece");
        if (f.Kind == "packed") { var d = Packed(f); if (d != null) return d; }
        var b = new byte[f.Size]; Iso.Read(f.Sector * (long)S, b); return b;
    }

    /// <summary>Decoded data of a packed file; a stream that is no stream turns the file into an opaque one (null), a decoded
    /// length other than the one known so far becomes the file's size.</summary>
    byte[] Packed(Ps2File f)
    {
        try { var d = Decoded(f.Index); f.Size = d.Length; return d; }
        catch (InvalidDataException) { f.Kind = "opaque"; f.Size = f.Stored; return null; }
    }

    /// <summary>Reads count bytes from offset (fewer at the end of the file); returns the bytes read.</summary>
    public int ReadRange(Ps2File f, long offset, Span<byte> dst)
    {
        if (offset < 0) throw new ArgumentOutOfRangeException(nameof(offset));
        if (f.Kind == "packed" && Packed(f) is byte[] d) { int k = (int)Math.Max(0, Math.Min(dst.Length, d.Length - offset)); if (k > 0) d.AsSpan((int)offset, k).CopyTo(dst); return k; }
        int n = (int)Math.Max(0, Math.Min(dst.Length, f.Size - offset)); if (n == 0) return 0;
        Iso.Read(f.Sector * (long)S + offset, dst[..n]); return n;
    }

    public void Dispose() => Iso.Dispose();

}
