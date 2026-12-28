// Taken unchanged from the user's own FFXToolkit (vendor/FFXToolkit/src/FFXToolkit/Core/Vbf.cs, class Vbf only; 12.12.2026,
// for the option "HD FMVs": the movies of the FFX HD Remaster, Core HdMovie).
// VBF archives of FFX / FFX-2 HD (FFX_Data.vbf, FFX2_Data.vbf, metamenu.vbf). Layout (FFX NextGen src/assets/ng_vbf.cpp, verified there
// on the Steam release): "SRYK", u32 header size, u64 file count; file count x 16 bytes MD5 of the names; file count x 32 bytes
// (u32 first block, u32, u64 size, u64 offset, u64 name offset); u32 name table size (this field included) + names ('/' separated);
// one u16 per 64 KB block of every file (its size in the archive, 0 = 65536; equal to the block's real size = stored, else zlib);
// 16 bytes MD5 of the header at the end. Reads are positional and thread safe.
using System.IO.Compression;
using Microsoft.Win32.SafeHandles;

namespace FFXToolkit.Core;

public sealed class Vbf : IDisposable
{
    public readonly string Path;
    readonly SafeFileHandle fh;
    readonly struct Entry { public readonly uint Block; public readonly long Size, Offset; public readonly string Name; public Entry(uint b, long s, long o, string n) { Block = b; Size = s; Offset = o; Name = n; } }
    readonly Entry[] entries; readonly ushort[] blocks;
    readonly Dictionary<string, int> index = new(StringComparer.OrdinalIgnoreCase);
    // folder tree: folder (lower case, '/' separated, "" = root) -> sub folders, files
    readonly Dictionary<string, SortedSet<string>> dirs = new(StringComparer.OrdinalIgnoreCase);
    readonly Dictionary<string, List<int>> files = new(StringComparer.OrdinalIgnoreCase);
    public DateTime Time;
    public int Count => entries.Length;

    public Vbf(string path)
    {
        Path = path; fh = File.OpenHandle(path, FileMode.Open, FileAccess.Read, FileShare.Read, FileOptions.RandomAccess); Time = File.GetLastWriteTimeUtc(path);
        long len = RandomAccess.GetLength(fh); var h = new byte[16];
        if (len < 48 || RandomAccess.Read(fh, h, 0) != 16 || h[0] != 'S' || h[1] != 'R' || h[2] != 'Y' || h[3] != 'K') throw new InvalidDataException("not a VBF archive");
        uint hs = BitConverter.ToUInt32(h, 4); long n = BitConverter.ToInt64(h, 8);
        if (hs > len || n < 0 || n > 4000000 || 16 + n * 48 + 4 > hs) throw new InvalidDataException("VBF header out of range");
        var hd = new byte[hs]; RandomAccess.Read(fh, hd, 0);
        int eo = 16 + (int)n * 16, o = eo + (int)n * 32; uint nts = BitConverter.ToUInt32(hd, o);
        if (nts < 4 || o + nts > hs) throw new InvalidDataException("VBF name table out of range");
        int nb0 = o + 4, nbEnd = o + (int)nts; int bo = nbEnd; int nb = (int)(hs - bo) / 2; blocks = new ushort[nb]; Buffer.BlockCopy(hd, bo, blocks, 0, nb * 2);
        entries = new Entry[n];
        for (int i = 0; i < n; i++)
        {
            int e = eo + i * 32; uint blk = BitConverter.ToUInt32(hd, e); long size = BitConverter.ToInt64(hd, e + 8), off = BitConverter.ToInt64(hd, e + 16), no = BitConverter.ToInt64(hd, e + 24);
            int ns = nb0 + (int)no, ne = ns; while (ne < nbEnd && hd[ne] != 0) ne++;
            string name = System.Text.Encoding.Latin1.GetString(hd, ns, ne - ns).Replace('\\', '/');
            entries[i] = new Entry(blk, size, off, name); index[name] = i;
            int slash = name.LastIndexOf('/'); string dir = slash < 0 ? "" : name[..slash];
            if (!files.TryGetValue(dir, out var fl)) files[dir] = fl = new(); fl.Add(i);
            for (string d = dir; ; )   // register every folder level
            {
                int s2 = d.LastIndexOf('/'); string parent = s2 < 0 ? "" : d[..s2]; string leaf = s2 < 0 ? d : d[(s2 + 1)..];
                if (d == "") break;
                if (!dirs.TryGetValue(parent, out var sub)) dirs[parent] = sub = new(StringComparer.OrdinalIgnoreCase);
                if (!sub.Add(leaf)) break; d = parent;
            }
        }
    }

    public bool Exists(string inner) => index.ContainsKey(Norm(inner));
    public bool DirExists(string inner) { var d = Norm(inner); return d == "" || dirs.ContainsKey(d) || files.ContainsKey(d); }
    public long Length(string inner) => index.TryGetValue(Norm(inner), out int i) ? entries[i].Size : -1;
    static string Norm(string s) => s.Replace('\\', '/').Trim('/');

    public byte[] Read(string inner)
    {
        if (!index.TryGetValue(Norm(inner), out int i)) throw new FileNotFoundException("not in the archive: " + inner);
        var e = entries[i]; if (e.Size > 0x40000000) throw new IOException("file too large to read in one piece");
        var outb = new byte[e.Size]; if (e.Size == 0) return outb;
        long pos = e.Offset; int nblk = (int)((e.Size + 0xFFFF) >> 16); var tmp = new byte[0x10000];
        for (int k = 0; k < nblk; k++)
        {
            int want = (int)Math.Min(0x10000, e.Size - (long)k * 0x10000); int cs = blocks[e.Block + k] == 0 ? 0x10000 : blocks[e.Block + k];
            if (cs == want) { RandomAccess.Read(fh, outb.AsSpan(k * 0x10000, want), pos); }
            else
            {
                RandomAccess.Read(fh, tmp.AsSpan(0, cs), pos);
                using var z = new ZLibStream(new MemoryStream(tmp, 0, cs), CompressionMode.Decompress);
                int got = 0; while (got < want) { int r = z.Read(outb, k * 0x10000 + got, want - got); if (r <= 0) break; got += r; }
                if (got != want) throw new InvalidDataException($"damaged block {k} of {inner}");
            }
            pos += cs;
        }
        return outb;
    }

    /// <summary>Reads up to dst.Length bytes from offset of a file (only the 64 KB blocks that hold them); returns the bytes read.</summary>
    public int ReadRange(string inner, long offset, Span<byte> dst)
    {
        if (!index.TryGetValue(Norm(inner), out int i)) throw new FileNotFoundException("not in the archive: " + inner);
        var e = entries[i]; if (offset < 0) throw new ArgumentOutOfRangeException(nameof(offset));
        int n = (int)Math.Max(0, Math.Min(dst.Length, e.Size - offset)); if (n == 0) return 0;
        int k0 = (int)(offset >> 16), k1 = (int)((offset + n - 1) >> 16); long pos = e.Offset;
        for (int k = 0; k < k0; k++) pos += blocks[e.Block + k] == 0 ? 0x10000 : blocks[e.Block + k];
        var tmp = new byte[0x10000]; var blk = new byte[0x10000]; int got = 0;
        for (int k = k0; k <= k1; k++)
        {
            int want = (int)Math.Min(0x10000, e.Size - (long)k * 0x10000), cs = blocks[e.Block + k] == 0 ? 0x10000 : blocks[e.Block + k];
            if (cs == want) RandomAccess.Read(fh, blk.AsSpan(0, want), pos);
            else
            {
                RandomAccess.Read(fh, tmp.AsSpan(0, cs), pos);
                using var z = new ZLibStream(new MemoryStream(tmp, 0, cs), CompressionMode.Decompress);
                int g = 0; while (g < want) { int r = z.Read(blk, g, want - g); if (r <= 0) break; g += r; }
                if (g != want) throw new InvalidDataException($"damaged block {k} of {inner}");
            }
            int from = k == k0 ? (int)(offset & 0xFFFF) : 0, cnt = Math.Min(want - from, n - got);
            blk.AsSpan(from, cnt).CopyTo(dst[got..]); got += cnt; pos += cs;
        }
        return got;
    }

    public void Dispose() => fh.Dispose();
}
