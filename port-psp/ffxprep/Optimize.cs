using System.Buffers.Binary;
using System.Text;
using FFXToolkit.Core.Ps2;
using Microsoft.Win32.SafeHandles;

namespace FfxPrep;

/// <summary>gamedata\SCES-50490\PSP_OPTIMIZED.BIN: files of the game in a form that is easier for the PSP, above all for one with 32 MB. The game's data themselves stay as they are; the
/// port takes these instead if its option "Use PSP optimized assets" is on (src/disc.c). Each is packed as the game packs its files and belongs to the same sectors of the disc, and the
/// table of sizes (SIZETBL.BIN) comes along with the new ones: the game reads it as if the disc had it so. Made from the user's own image, never a part of OpenSpira.
/// Little endian: "OPSOPT 1", the disc (SCES-50490, 16 bytes), 1000 or 2000, number of entries, sectors of this file, CRC-32 of the list; the list: first sector on the disc, sectors,
/// first sector here; then these, 2048 bytes each. For 1000 the last entry is for motions that are read one by one (Motions.cs), and long scripts that are read in pages (Scripts.cs).</summary>
sealed class Optimized
{
    const int FirstGroup = 28, LastGroup = 34; // the figures: the party, monsters, people, aeons, objects, weapons
    const int Scenes = 12; // the motions and the scripts of the places
    public const string FileName = "PSP_OPTIMIZED.BIN";
    readonly SortedList<long, byte[]> patches = []; // by their first byte on the disc; whole sectors
    readonly SortedList<int, Motions.Group> motions = []; // by module and file
    public int Figures, Textures, Clips;
    public long Before, After; // bytes in the PSP's memory

    public static string Name(Shrink how) => how switch { Shrink.Small => "1000", Shrink.Clear => "2000", _ => "" };
    public static Shrink Parse(string? name) => name switch { "1000" => Shrink.Small, "2000" => Shrink.Clear, null or "" => Shrink.None, _ => throw new InvalidDataException("--optimize takes 1000 or 2000") };

    public static Optimized Make(string image, Shrink how, Job job)
    {
        using var iso = new IsoImage(image);
        var table = Ps2Table.Read(iso) ?? throw new InvalidDataException("This is no disc of Final Fantasy X.");
        var o = new Optimized();
        using var f = File.OpenHandle(image);
        byte[] sizes = Read(f, table, Ps2Table.SizeTblFile);
        int[] files = [.. Enumerable.Range(FirstGroup, LastGroup - FirstGroup + 1).Where(m => table.Fid[m] >= 0).SelectMany(m => Enumerable.Range(table.Fid[m], table.ModuleEnd(m) - table.Fid[m])).Distinct().Where(i => table.Packed(i) && table.Stored(i) > 0)];
        var gate = new Lock();

        if (table.Packed(Ps2Table.SizeTblFile))
            throw new InvalidDataException("The disc's table of sizes has an unknown form.");
        job.Say("Optimizing the figures' textures");
        int[] scenes = how != Shrink.Small || table.Fid[Scenes] < 0 ? [] : [.. Enumerable.Range(table.Fid[Scenes], table.ModuleEnd(Scenes) - table.Fid[Scenes]).Where(i => table.Stored(i) > 0)];
        job.Begin(files.Length + scenes.Length);
        Parallel.ForEach(files, new ParallelOptions { CancellationToken = job.Stop, MaxDegreeOfParallelism = Math.Max(1, Environment.ProcessorCount - 2) }, i =>
        {
            byte[] stored = Read(f, table, i), file = Ps2Lz.Decode(stored, out _);
            if (how == Shrink.Small && Motions.Split(file) is { } group)
                lock (gate)
                {
                    int module = Enumerable.Range(FirstGroup, LastGroup - FirstGroup + 1).Where(m => table.Fid[m] >= 0 && table.Fid[m] <= i).MaxBy(m => table.Fid[m]);
                    o.motions.Add(module << 16 | i - table.Fid[module], group);
                    o.Clips += group.Clips.Count;
                }
            else if (FfxPrep.Figures.Make(file, how, out int halved, out _) is { } small)
            {
                int room = (small.Length + 15) / 16 * 16;
                bool plain = how == Shrink.Small && room + 5 <= stored.Length; // shorter than the packed one of the disc: as it is, the game reads only so much
                if (plain)
                    Array.Resize(ref small, room);
                else if (small.Length < stored.Length)
                    Array.Resize(ref small, (stored.Length + 15) / 16 * 16); // the packed file is read into the memory for the unpacked one
                byte[] whole = new byte[table.Sectors(i) * Extract.Sector];
                if (small.Length < file.Length && (plain ? Plain(small) : Pack(small, stored.Length)) is { } stream && Ps2Lz.Decode(stream, out _).AsSpan().SequenceEqual(small))
                    lock (gate)
                    {
                        stream.CopyTo(whole, 0);
                        o.patches.Add(table.Start(i) * (long)Extract.Sector, whole);
                        int size = (small.Length + 7) / 8;
                        (sizes[i * 3], sizes[i * 3 + 1], sizes[i * 3 + 2]) = ((byte)size, (byte)(size >> 8), (byte)(size >> 16));
                        o.Figures++;
                        o.Textures += halved;
                        o.Before += file.Length;
                        o.After += small.Length;
                    }
            }
            job.Add(1);
        });
        Parallel.ForEach(scenes, new ParallelOptions { CancellationToken = job.Stop, MaxDegreeOfParallelism = Math.Max(1, Environment.ProcessorCount - 2) }, i =>
        {
            byte[] file = Read(f, table, i);
            if (table.Packed(i))
                file = Ps2Lz.Decode(file, out _);
            if ((Motions.Split(file) ?? Scripts.Split(file)) is { } group)
                lock (gate)
                {
                    o.motions.Add(Scenes << 16 | i - table.Fid[Scenes], group);
                    o.Clips += group.Clips.Count;
                }
            job.Add(1);
        });
        Array.Resize(ref sizes, (sizes.Length + Extract.Sector - 1) / Extract.Sector * Extract.Sector);
        o.patches.Add(table.Start(Ps2Table.SizeTblFile) * (long)Extract.Sector, sizes);
        if (o.motions.Count > 0)
        {
            byte[] bundle = Motions.Bundle(o.motions);
            Array.Resize(ref bundle, (bundle.Length + Extract.Sector - 1) / Extract.Sector * Extract.Sector);
            o.patches.Add(Motions.Place * (long)Extract.Sector, bundle);
        }
        return o;
    }

    /// <summary>The form 0 of a packed file: 5 bytes, then the file.</summary>
    static byte[] Plain(byte[] file)
    {
        byte[] s = new byte[file.Length + 5];
        BinaryPrimitives.WriteInt32LittleEndian(s.AsSpan(1), file.Length);
        file.CopyTo(s, 5);
        return s;
    }

    /// <summary>Packs so that the stream is about as long as the disc's tables say (they cannot tell another length): the first bytes stay unpacked.
    /// The game unpacks a file in its own memory: all but the last 6 KB of the packed bytes are moved to the end, and it writes from the beginning.
    /// null: it would run into bytes that are not read yet.</summary>
    static byte[]? Pack(byte[] file, int stored)
    {
        int low = 0, high = file.Length; // unpacked bytes at the beginning
        byte[]? best = null;
        while (low <= high)
        {
            int plain = (low + high) / 2;
            byte[] rest = Ps2Lz.Encode(file.AsSpan(plain), 1), other = Ps2Lz.Encode(file.AsSpan(plain), 2);
            if (other.Length < rest.Length)
                rest = other;
            int length = rest.Length + plain + (plain + Literal - 1) / Literal;
            if (length > stored)
            {
                high = plain - 1;
                continue;
            }
            best = new byte[length];
            best[0] = rest[0];
            BinaryPrimitives.WriteInt32LittleEndian(best.AsSpan(1), file.Length);
            int to = 5;
            for (int from = 0; from < plain; from += Literal)
            {
                int n = Math.Min(Literal, plain - from);
                best[to++] = (byte)n;
                file.AsSpan(from, n).CopyTo(best.AsSpan(to));
                to += n;
            }
            // a copy may reach in front of the first byte of "rest" only within it: the encoder knows no more, so the distances stay right
            rest.AsSpan(5).CopyTo(best.AsSpan(to));
            if (stored - length <= Aside / 2)
                break;
            low = plain + 1;
        }
        return best != null && Fits(best, file.Length, stored) ? best : null;
    }
    const int Literal = 0x7D, Aside = 0x1800;

    /// <summary>As cd_decode_data of the decompilation does it: is no byte written over one that is still to be read?</summary>
    static bool Fits(byte[] s, int size, int stored)
    {
        int first = stored - Aside, read = 5, written = 0;
        if (stored > size)
            return false;
        while (s[read] is not 0 and var code)
        {
            read += code < 0x7E ? code + 1 : code == 0x7E ? 3 : code == 0x7F ? 4 : 2;
            int before = read - (code < 0x7E ? code : 0);
            written += code < 0x7E ? code : code == 0x7E ? s[read - 2] + 4 : code == 0x7F ? s[read - 3] | s[read - 2] << 8 : s[0] == 1 ? (code >> 3 & 15) + 3 : (code >> 4 & 7) + 3;
            if (first > 0 && before < first && written > size - first + before)
                return false;
        }
        return written == size;
    }

    static byte[] Read(SafeFileHandle f, Ps2Table table, int i)
    {
        byte[] b = new byte[table.Stored(i)];
        for (int done = 0, n; done < b.Length; done += n)
            if ((n = RandomAccess.Read(f, b.AsSpan(done), table.Start(i) * (long)Extract.Sector + done)) <= 0)
                throw new IOException("The disc image ended too early.");
        return b;
    }

    /// <summary>Returns true if it had to be written.</summary>
    public bool Write(string folder, string disc, Shrink how)
    {
        const int Head = 40, Entry = 12;
        string path = Path.Combine(folder, FileName);
        int place = (Head + patches.Count * Entry + Extract.Sector - 1) / Extract.Sector;
        var list = new byte[patches.Count * Entry];
        var all = new byte[(place + patches.Values.Sum(p => p.Length / Extract.Sector)) * (long)Extract.Sector];

        for (int i = 0; i < patches.Count; i++)
        {
            byte[] p = patches.Values[i];
            Put(list, i * Entry, unchecked((int)(uint)(patches.Keys[i] / Extract.Sector)));
            Put(list, i * Entry + 4, p.Length / Extract.Sector);
            Put(list, i * Entry + 8, place);
            p.CopyTo(all, place * (long)Extract.Sector);
            place += p.Length / Extract.Sector;
        }
        Encoding.ASCII.GetBytes("OPSOPT 1").CopyTo(all, 0);
        Encoding.ASCII.GetBytes(Destination.Serial(disc)).CopyTo(all, 8);
        Put(all, 24, int.Parse(Name(how)));
        Put(all, 28, patches.Count);
        Put(all, 32, place);
        Put(all, 36, (int)Crc32.Of(list));
        list.CopyTo(all, Head);
        if (new FileInfo(path) is { Exists: true } f && f.Length == all.Length && File.ReadAllBytes(path).AsSpan().SequenceEqual(all))
            return false;
        Directory.CreateDirectory(folder);
        Files.Replace(path, all);
        return true;

        static void Put(byte[] to, int at, int v) => BinaryPrimitives.WriteInt32LittleEndian(to.AsSpan(at), v);
    }
}
