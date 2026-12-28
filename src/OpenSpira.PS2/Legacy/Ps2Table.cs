// The raw file table of the FFX / FFX-2 PS2 discs (everything but the boot files lives in raw sectors addressed by it).
// ID block (sector 0x117 on all known discs): u32 1, u32 2, id sector, id size, cdrom.mdg sector, size, cdrom.fid sector, size,
// the volume name at +0x40. cdrom.mdg: one u32 per file number (FileMax 32768 = 128 KB), the last used entry is an end marker:
//   bits 0-21 start sector, bit 22 stored LZ compressed (Ps2Lz), bit 23 no file (the number is unused; its sector = the next file's),
//   bits 24-31 unused bytes of the last sector / 8 (of the stored stream for compressed files).
//   size = ((next start - start) * 256 - top) * 8 (libmscd.c of the decompilation, ffx-rust docs/formats/ps2-disc.md).
// cdrom.fid: 65 i16, [0] = 1, [m] = first file number of module m (-1 = none); the module of a file = the largest start at or
// below it. File 15 = sizetbl.bin (3 bytes per file number: decoded size / 8, rounded up), file 16 = modulesize.bin (u32 per
// module: its sectors) (HD cdrom.def: _system_file_sizetbl 15, _system_module_sizetbl 16; checked on all three discs).
namespace FFXToolkit.Core.Ps2;

public sealed class Ps2Table
{
    public const int SizeTblFile = 15, ModuleSizeFile = 16;
    public uint IdSector, IdSize, MdgSector, MdgSize, FidSector, FidSize;
    public byte[] Id, MdgRaw, FidRaw;
    public uint[] E;           // used entries, the end marker included
    public short[] Fid;        // 65 module starts
    public string Title;
    public int Files => E.Length - 1;

    public uint Start(int i) => E[i] & 0x3fffff;
    public uint Sectors(int i) => Start(i + 1) - Start(i);
    public bool Packed(int i) => (E[i] & 0x400000) != 0 && (E[i] & 0x800000) == 0;
    public bool Absent(int i) => (E[i] & 0x800000) != 0;
    public byte Top(int i) => (byte)(E[i] >> 24);
    /// <summary>Bytes the table gives for the file (for compressed files the stored stream, rounded up to 8).</summary>
    public long Stored(int i) => Absent(i) ? 0 : ((long)Sectors(i) * 256 - Top(i)) * 8;
    public uint EndSector => Start(E.Length - 1);

    /// <summary>Module of file i (cdrom.fid), -1 = none.</summary>
    public int Module(int i)
    {
        int best = -1, bs = -1;
        for (int m = 1; m < Fid.Length; m++) if (Fid[m] >= 0 && Fid[m] <= i && Fid[m] >= bs) { if (Fid[m] > bs || best < 0) best = m; bs = Fid[m]; }
        return best;
    }

    /// <summary>First file number after the module that starts at start (the next larger start, else the end marker).</summary>
    public int ModuleEnd(int m)
    {
        int s = Fid[m], e = Files; if (s < 0) return -1;
        for (int k = 1; k < Fid.Length; k++) if (Fid[k] > s && Fid[k] < e) e = Fid[k];
        return e;
    }

    /// <summary>Finds the ID block in sectors 0x100..0x800 and reads the table.</summary>
    public static Ps2Table Read(IsoImage iso)
    {
        var s = new byte[2048];
        for (uint sec = 0x100; sec < 0x800 && sec < iso.Sectors; sec++)
        {
            iso.Read(sec * 2048L, s);
            uint U(int k) => BitConverter.ToUInt32(s, k * 4);
            if (U(0) != 1 || U(2) != sec || U(3) == 0 || U(3) > 2048) continue;
            uint mdgS = U(4), mdgN = U(5), fidS = U(6), fidN = U(7);
            if (mdgS != sec + (U(3) + 2047) / 2048 || mdgN < 8 || mdgN > 0x100000 || (mdgN & 3) != 0 || fidS != mdgS + (mdgN + 2047) / 2048 || fidN < 4 || fidN > 2048) continue;
            if (s[0x40] < 0x20 || s[0x40] > 0x7e) continue;
            var t = new Ps2Table { IdSector = sec, IdSize = U(3), MdgSector = mdgS, MdgSize = mdgN, FidSector = fidS, FidSize = fidN };
            t.Id = s.AsSpan(0, (int)t.IdSize).ToArray();
            int z = 0x40; while (z < s.Length && s[z] != 0) z++; t.Title = System.Text.Encoding.ASCII.GetString(s, 0x40, z - 0x40);
            t.MdgRaw = new byte[mdgN]; iso.Read(mdgS * 2048L, t.MdgRaw);
            t.FidRaw = new byte[fidN]; iso.Read(fidS * 2048L, t.FidRaw);
            int n = (int)mdgN / 4; while (n > 0 && BitConverter.ToUInt32(t.MdgRaw, (n - 1) * 4) == 0) n--;
            if (n < 2) continue;
            t.E = new uint[n]; Buffer.BlockCopy(t.MdgRaw, 0, t.E, 0, n * 4);
            t.Fid = new short[fidN / 2]; Buffer.BlockCopy(t.FidRaw, 0, t.Fid, 0, t.Fid.Length * 2);
            for (int i = 1; i < n; i++) if (t.Start(i) < t.Start(i - 1)) throw new InvalidDataException($"file table: entry {i} starts before entry {i - 1}");
            return t;
        }
        return null;
    }

    /// <summary>The 3 byte entry of sizetbl.bin (decoded size / 8).</summary>
    public static long SizeTbl(byte[] st, int i) => st != null && i * 3 + 3 <= st.Length ? (long)(st[i * 3] | st[i * 3 + 1] << 8 | st[i * 3 + 2] << 16) << 3 : -1;

    /// <summary>mdg bytes (MdgSize) for new entries.</summary>
    public static byte[] Pack(uint[] e, uint size) { var b = new byte[size]; Buffer.BlockCopy(e, 0, b, 0, e.Length * 4); return b; }
}
