using System.Buffers.Binary;
using System.Security.Cryptography;

namespace FfxPrep;

/// <summary>The groups of motions of the figures and of the scenes for a PSP with 32 MB: what a group needs to begin one of its motions stays in the memory (2 % of it), the motions' curves are read one
/// by one when a figure begins them. In PSP_OPTIMIZED.BIN all of it is one more entry, for a place that no disc has. Little endian: "CLIPS 1\0", number of groups; for each its key (the
/// game's module * 65536 + the file in it), place and size; then the groups and the motions, each from a multiple of 512 bytes on. Places are bytes from the "CLIPS 1".
/// A group is as on the disc, but where a motion was are 16 bytes: "CLIP", its place, its size, how many curves it has at most. game/src/game/chr/port_clip.c reads them.</summary>
static class Motions
{
    public const uint Place = 0xFFFF0000; // the "sector of the disc"
    public const int Least = 64 << 10;    // smaller groups stay as they are
    const int Align = 512, Magic = 'C' | 'L' << 8 | 'I' << 16 | 'P' << 24;

    public sealed record Group(byte[] Tables, List<(int Entry, byte[] Data, int Curves)> Clips);

    static int Int(byte[] b, int at) => BinaryPrimitives.ReadInt32LittleEndian(b.AsSpan(at));
    static void Put(byte[] b, int at, int v) => BinaryPrimitives.WriteInt32LittleEndian(b.AsSpan(at), v);

    /// <summary>null: this is no group of motions (then nothing is changed).</summary>
    public static Group? Split(byte[] f)
    {
        if (f.Length < Least)
            return null;
        int self = Int(f, 0), count = Int(f, 4), objects = Int(f, 12) - self;
        var pointers = new List<int>(); // where the file has an address
        var clips = new SortedSet<int>();
        var marks = new SortedSet<int> { 0, f.Length };
        bool good = Int(f, 8) == 0 && count is > 0 and < 200;

        int Follow(int at, int bytes)
        {
            int to = good && at >= 0 && at + 4 <= f.Length ? Int(f, at) - self : -1;
            if (to < 16 || to % 2 != 0 || to > f.Length - bytes)
                good = false;
            else
                pointers.Add(at);
            return to;
        }

        marks.Add(Follow(12, count * 20));
        for (int i = 0; i < count && good; i++)
        {
            int o = objects + i * 20, sequences = BinaryPrimitives.ReadInt16LittleEndian(f.AsSpan(o + 8)), records = BinaryPrimitives.ReadInt16LittleEndian(f.AsSpan(o + 10));
            if (sequences < 0 || records < 0)
                return null;
            int entries = Follow(o + 12, sequences * 16), list = Follow(o + 16, records * 16);
            marks.Add(entries);
            marks.Add(list);
            for (int k = 0; k < sequences && good; k++)
            {
                marks.Add(Follow(entries + k * 16 + 8, 0));
                marks.Add(Follow(entries + k * 16 + 12, 0));
            }
            for (int k = 0; k < records && good; k++)
            {
                marks.Add(Follow(list + k * 16 + 8, 0));
                clips.Add(Follow(list + k * 16 + 12, 24));
            }
        }
        if (!good || clips.Overlaps(marks))
            return null;
        marks.UnionWith(clips);

        int[] all = [.. marks];
        var moved = new SortedList<int, int>(); // where each part begins: in the file, in the tables
        var tables = new MemoryStream();
        var found = new List<(int, byte[], int)>();
        for (int i = 0; i + 1 < all.Length; i++)
        {
            while (tables.Length % 16 != all[i] % 16)
                tables.WriteByte(0);
            moved[all[i]] = (int)tables.Length;
            byte[] part = f[all[i]..all[i + 1]];
            if (!clips.Contains(all[i]))
            {
                tables.Write(part);
                continue;
            }
            if (all[i] % 8 != 0)
                return null;
            found.Add(((int)tables.Length, part, Curves(part) ?? Math.Clamp((int)BinaryPrimitives.ReadInt16LittleEndian(part.AsSpan(2)), 0, 512) * 9)); // eight scenes of the disc have one in an older form
            tables.Write(new byte[16]);
        }
        moved[f.Length] = (int)tables.Length;
        while (tables.Length % 16 != 0)
            tables.WriteByte(0);
        byte[] t = tables.ToArray();
        int Moved(int at) { int i = Array.BinarySearch(all, at); return moved[all[i < 0 ? ~i - 1 : i]] + (i < 0 ? at - all[~i - 1] : 0); }
        foreach (int at in pointers)
            Put(t, Moved(at), Moved(Int(f, at) - self) + self);
        return new Group(t, found);
    }

    /// <summary>The game reads a motion so (Ch_MotionSetupFcurve): two bits for each of a bone's nine values, 3 = a curve, whose first number is its length. null: that leads out of it.</summary>
    static int? Curves(byte[] m)
    {
        int bones = BinaryPrimitives.ReadInt16LittleEndian(m.AsSpan(2)), bits = Int(m, 8), data = Int(m, 12), events = BinaryPrimitives.ReadInt16LittleEndian(m.AsSpan(6)), n = 0;
        if (bones is < 0 or > 512 || bits < 0 || data < 0 || bits + (bones * 9 + 31) / 32 * 8 > m.Length || events != 0 && (Int(m, 16) < 0 || Int(m, 16) >= m.Length))
            return null;
        for (int i = 0; i < bones * 9; i++)
        {
            int kind = m[bits + i / 4] >> i % 4 * 2 & 3;
            if (kind < 2)
                continue;
            if (data + 2 > m.Length)
                return null;
            data += 2;
            if (kind == 3)
            {
                n++;
                data += BinaryPrimitives.ReadInt16LittleEndian(m.AsSpan(data - 2)) / 2 * 2 - 2;
                if (data > m.Length)
                    return null;
            }
        }
        return n;
    }

    public static byte[] Bundle(SortedList<int, Group> groups)
    {
        int place = Up(12 + groups.Count * 12), i = 0;
        var there = new Dictionary<string, int>(); // many scenes have the same motions
        var data = groups.Values.Select(g => g.Tables).ToList();
        var to = new MemoryStream();
        byte[] list = new byte[place];

        "CLIPS 1\0"u8.CopyTo(list);
        Put(list, 8, groups.Count);
        foreach (var (key, g) in groups)
        {
            Put(list, 12 + i * 12, key);
            Put(list, 16 + i * 12, place);
            Put(list, 20 + i++ * 12, g.Tables.Length);
            place += Up(g.Tables.Length);
        }
        to.Write(list);
        foreach (var g in groups.Values)
            foreach (var (entry, clip, curves) in g.Clips)
            {
                string hash = Convert.ToHexString(SHA256.HashData(clip));
                if (!there.TryGetValue(hash, out int at))
                {
                    there.Add(hash, at = place);
                    data.Add(clip);
                    place += Up(clip.Length);
                }
                Put(g.Tables, entry, Magic);
                Put(g.Tables, entry + 4, at);
                Put(g.Tables, entry + 8, clip.Length);
                Put(g.Tables, entry + 12, curves);
            }
        foreach (byte[] b in data)
        {
            to.Write(b);
            to.Write(new byte[Up(b.Length) - b.Length]);
        }
        return to.ToArray();
    }
    static int Up(int n) => (n + Align - 1) / Align * Align;
}
