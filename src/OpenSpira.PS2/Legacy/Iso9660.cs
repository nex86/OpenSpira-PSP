// ISO 9660 images of PS2 games: reader (volume descriptors, path tables, directory tree, the UDF 1.02 bridge that PS2 DVDs carry:
// AVDP at 256 and at the last sector, volume descriptor sequences, partition, LVID, file entries) and a writer that keeps the
// original metadata sectors and patches only what a moved or resized file changes (directory records, volume space size, UDF file
// entries, partition length, LVID size table, last AVDP), so an unchanged layout gives the same bytes.
// Sources: ECMA-119 (ISO 9660), ECMA-167 / OSTA UDF 1.02; layout of the FFX discs checked on SCES_504.92, SLES_518.17, SLPS_250.88.
using Microsoft.Win32.SafeHandles;

namespace FFXToolkit.Core.Ps2;

/// <summary>A file or directory of the ISO 9660 tree.</summary>
public sealed class IsoEntry
{
    public string Path = "";   // '/' separated, without ";1"
    public string Id = "";     // identifier as recorded ("SYSTEM.CNF;1")
    public uint Lba, Size;
    public byte Flags;
    public long RecPos;        // byte position of the directory record in the image
    public long UdfFe = -1;    // sector of the UDF file entry of the same file (-1 = none)
    public bool IsDir => (Flags & 2) != 0;
    public override string ToString() => $"{Path} @{Lba} {Size}";
}

/// <summary>UDF bridge of the image (PS2 DVDs: UDF 1.02 next to ISO 9660 for the same files).</summary>
public sealed class UdfInfo
{
    public long[] Avdp = Array.Empty<long>(); // sectors holding an anchor (256, N-256, N-1 when present)
    public long MainVds, ReserveVds; public int MainVdsLen, ReserveVdsLen;
    public List<long> PdSectors = new(), LvdSectors = new();
    public uint PartStart, PartLen;
    public long Lvid = -1; public int LvidParts;
    public Dictionary<string, long> Fe = new(StringComparer.OrdinalIgnoreCase); // path -> sector of the file entry
}

public sealed class IsoImage : IDisposable
{
    public const int Sector = 2048;
    readonly SafeFileHandle fh; readonly byte[] mem; readonly long memSectors;
    public readonly string FilePath;
    public long Sectors { get; }
    public byte[] Pvd;
    public string SystemId, VolumeId, VolumeSetId, PublisherId, PreparerId, ApplicationId;
    public uint VolumeSpace, PathTableSize, PathL, PathLOpt, PathM, PathMOpt, RootLba, RootSize;
    public readonly List<IsoEntry> Entries = new();
    public readonly List<(long sector, byte type)> Descriptors = new();
    public UdfInfo Udf;

    /// <summary>Opens an image file (read only, shared, thread safe positional reads).</summary>
    public IsoImage(string path)
    {
        FilePath = path; fh = OpenHandle(path, FileShare.Read, FileOptions.RandomAccess);
        try { Sectors = RandomAccess.GetLength(fh) / Sector; Parse(); }
        catch { fh.Dispose(); throw; }   // no handle left open on a file that is no ISO 9660 image
    }

    /// <summary>Parses metadata sectors held in memory (sectors [0, head.Length / 2048) of an image of totalSectors).</summary>
    public IsoImage(byte[] head, long totalSectors) { mem = head; memSectors = head.Length / Sector; Sectors = totalSectors; Parse(); }

    /// <summary>Opens an image read only. "/proc/self/fd/N" (Android: a file picked with the system picker, opened as a file descriptor
    /// by the app) uses that descriptor itself (not owned, the app keeps it open): opening the /proc link again is denied for a picked
    /// file the app has no path access to.</summary>
    public static Microsoft.Win32.SafeHandles.SafeFileHandle OpenHandle(string path, FileShare share, FileOptions options = FileOptions.None)
    {
        if (path.StartsWith("/proc/self/fd/", StringComparison.Ordinal) && int.TryParse(path.AsSpan(14), out int fd))
            return new Microsoft.Win32.SafeHandles.SafeFileHandle(fd, ownsHandle: false);
        return File.OpenHandle(path, FileMode.Open, FileAccess.Read, share, options);
    }


    public int Read(long pos, Span<byte> dst)
    {
        if (fh != null) return RandomAccess.Read(fh, dst, pos);
        dst.Clear(); long end = memSectors * Sector; if (pos >= end) return dst.Length;
        int n = (int)Math.Min(dst.Length, end - pos); mem.AsSpan((int)pos, n).CopyTo(dst); return dst.Length;
    }

    public byte[] ReadSectors(long sec, int count) { var b = new byte[count * Sector]; Read(sec * Sector, b); return b; }
    public byte[] ReadFile(IsoEntry e) { var b = new byte[e.Size]; Read((long)e.Lba * Sector, b); return b; }

    static uint U32(byte[] b, int o) => BitConverter.ToUInt32(b, o);
    static string Str(byte[] b, int o, int n) => System.Text.Encoding.ASCII.GetString(b, o, n).TrimEnd(' ', '\0');

    void Parse()
    {
        for (long s = 16; s < 16 + 64; s++)
        {
            var d = ReadSectors(s, 1);
            if (d[1] != 'C' || d[2] != 'D' || d[3] != '0' || d[4] != '0' || d[5] != '1') break;
            Descriptors.Add((s, d[0]));
            if (d[0] == 1 && Pvd == null) Pvd = d;
            if (d[0] == 255) break;
        }
        if (Pvd == null) throw new InvalidDataException("no ISO 9660 primary volume descriptor");
        SystemId = Str(Pvd, 8, 32); VolumeId = Str(Pvd, 40, 32); VolumeSpace = U32(Pvd, 80);
        PathTableSize = U32(Pvd, 132); PathL = U32(Pvd, 140); PathLOpt = U32(Pvd, 144);
        PathM = (uint)System.Buffers.Binary.BinaryPrimitives.ReadInt32BigEndian(Pvd.AsSpan(148)); PathMOpt = (uint)System.Buffers.Binary.BinaryPrimitives.ReadInt32BigEndian(Pvd.AsSpan(152));
        VolumeSetId = Str(Pvd, 190, 128); PublisherId = Str(Pvd, 318, 128); PreparerId = Str(Pvd, 446, 128); ApplicationId = Str(Pvd, 574, 128);
        RootLba = U32(Pvd, 156 + 2); RootSize = U32(Pvd, 156 + 10);
        ReadDir(RootLba, RootSize, "", 0);
        try { ParseUdf(); } catch (Exception) { Udf = null; }
    }

    void ReadDir(uint lba, uint size, string prefix, int depth)
    {
        if (depth > 16 || size > 64 << 20) return;
        var d = new byte[size]; Read((long)lba * Sector, d);
        for (int p = 0; p < size;)
        {
            int rl = d[p];
            if (rl == 0) { p = (p / Sector + 1) * Sector; continue; }
            if (p + 33 > size || p + rl > size) break;
            int nl = d[p + 32]; byte fl = d[p + 25];
            if (!(nl == 1 && d[p + 33] <= 1))   // skip "." and ".."
            {
                string id = System.Text.Encoding.ASCII.GetString(d, p + 33, nl); int semi = id.IndexOf(';');
                string name = semi >= 0 ? id[..semi] : id;
                if ((fl & 2) == 0 && name.EndsWith('.')) name = name[..^1];   // "DEV9.;1" = "DEV9"
                var e = new IsoEntry { Path = prefix + name, Id = id, Lba = U32(d, p + 2), Size = U32(d, p + 10), Flags = fl, RecPos = (long)lba * Sector + p };
                Entries.Add(e);
                if (e.IsDir) ReadDir(e.Lba, e.Size, e.Path + "/", depth + 1);
            }
            p += rl;
        }
    }

    // ------------------------------------------------------------------ UDF bridge
    static int Tag(byte[] b, int o = 0) => BitConverter.ToUInt16(b, o);

    void ParseUdf()
    {
        var a = ReadSectors(256, 1); if (Tag(a) != 2) return;
        var u = new UdfInfo();
        var av = new List<long> { 256 };
        foreach (long s in new[] { Sectors - 256, Sectors - 1 }) if (s > 256 && (fh != null || s < memSectors) && Tag(ReadSectors(s, 1)) == 2) av.Add(s);
        u.Avdp = av.ToArray();
        u.MainVdsLen = (int)U32(a, 16); u.MainVds = U32(a, 20); u.ReserveVdsLen = (int)U32(a, 24); u.ReserveVds = U32(a, 28);
        uint fsdLbn = 0; long lvidLoc = -1;
        foreach (var (vs, vl) in new[] { (u.MainVds, u.MainVdsLen), (u.ReserveVds, u.ReserveVdsLen) })
            for (long s = vs; s < vs + Math.Max(1, vl / Sector); s++)
            {
                var d = ReadSectors(s, 1); int t = Tag(d);
                if (t == 5) { u.PdSectors.Add(s); u.PartStart = U32(d, 188); u.PartLen = U32(d, 192); }
                else if (t == 6) { u.LvdSectors.Add(s); fsdLbn = U32(d, 248 + 4); lvidLoc = U32(d, 432 + 4); }
                else if (t == 8 || t == 0) break;
            }
        if (lvidLoc > 0 && Tag(ReadSectors(lvidLoc, 1)) == 9) { u.Lvid = lvidLoc; u.LvidParts = (int)U32(ReadSectors(lvidLoc, 1), 72); }
        var fsd = ReadSectors(u.PartStart + fsdLbn, 1); if (Tag(fsd) != 256) return;
        uint rootLbn = U32(fsd, 400 + 4);
        UdfDir(u, u.PartStart + rootLbn, "", 0);
        Udf = u;
        foreach (var e in Entries) if (u.Fe.TryGetValue(e.Path, out long fe)) e.UdfFe = fe;
    }

    void UdfDir(UdfInfo u, long feSec, string prefix, int depth)
    {
        if (depth > 16) return;
        var fe = ReadSectors(feSec, 1); if (Tag(fe) != 261) return;
        byte[] data = FeData(u, fe); if (data == null) return;
        for (int p = 0; p + 38 <= data.Length;)
        {
            if (Tag(data, p) != 257) break;
            byte ch = data[p + 18]; int lfi = data[p + 19]; uint icb = U32(data, p + 24); int liu = BitConverter.ToUInt16(data, p + 36);
            int no = p + 38 + liu; string name = "";
            if (lfi > 0) name = data[no] == 16 ? System.Text.Encoding.BigEndianUnicode.GetString(data, no + 1, lfi - 1) : System.Text.Encoding.Latin1.GetString(data, no + 1, lfi - 1);
            if ((ch & 8) == 0 && lfi > 0)   // not the parent
            {
                string path = prefix + name.TrimEnd('.'); long s = u.PartStart + icb; u.Fe[path] = s;
                if ((ch & 2) != 0) UdfDir(u, s, path + "/", depth + 1);
            }
            p += (38 + liu + lfi + 3) & ~3;
        }
    }

    byte[] FeData(UdfInfo u, byte[] fe)
    {
        int lea = (int)U32(fe, 168), lad = (int)U32(fe, 172), at = BitConverter.ToUInt16(fe, 34) & 7; long len = (long)BitConverter.ToUInt64(fe, 56);
        if (len > 16 << 20) return null;
        if (at == 3) return fe.AsSpan(176 + lea, (int)len).ToArray();
        if (at != 0) return null;
        var o = new byte[len]; long got = 0;
        for (int p = 176 + lea; p + 8 <= 176 + lea + lad && got < len; p += 8)
        {
            uint el = U32(fe, p) & 0x3fffffff, pos = U32(fe, p + 4); int n = (int)Math.Min(el, len - got);
            Read((u.PartStart + pos) * (long)Sector, o.AsSpan((int)got, n)); got += n;
        }
        return o;
    }

    public void Dispose() => fh?.Dispose();
}

