using System.Buffers.Binary;
using System.Text;
using OpenSpira.PS2;

namespace FfxPrep;

/// <summary>gamedata\SCES-50490\PSP.BIN: the disc's pictures made for the PSP's screen of 480 x 272 (16:9), read by src/psp_bin.c. The disc's are for the 512 x 416
/// of a 4:3 television. It is made from the user's own image and is never a part of OpenSpira. Little endian: "OPSBIN 1", number of entries, size of the
/// file; for each entry its kind, its key, its place and its size (32 bits each); the entries, each at a multiple of 64.</summary>
static class PspBin
{
    public const string FileName = "PSP.BIN";
    const int Head = 16, Entry = 16;

    public sealed record Item(uint Kind, uint Key, byte[] Data);

    static byte[] Make(string image, Job job)
    {
        using var disc = new IsoGameSource(image);
        var items = Pictures.Make(disc, job).Concat(Pages.Make(disc, job)).Concat(ControlPages.Make(disc, job)).DistinctBy(i => (i.Kind, i.Key)).ToList(); // some lie on the disc twice
        int place = (Head + items.Count * Entry + 63) & ~63;
        var all = new byte[place + items.Sum(i => (i.Data.Length + 63) & ~63)];

        Encoding.ASCII.GetBytes("OPSBIN 1").CopyTo(all, 0);
        Put(8, items.Count);
        Put(12, all.Length);
        for (int n = 0; n < items.Count; n++)
        {
            Put(Head + n * Entry, (int)items[n].Kind);
            Put(Head + n * Entry + 4, (int)items[n].Key);
            Put(Head + n * Entry + 8, place);
            Put(Head + n * Entry + 12, items[n].Data.Length);
            items[n].Data.CopyTo(all, place);
            place += (items[n].Data.Length + 63) & ~63;
        }
        return all;

        void Put(int at, int v) => BinaryPrimitives.WriteInt32LittleEndian(all.AsSpan(at), v);
    }

    /// <summary>Returns true if it had to be written.</summary>
    public static bool Write(string image, string folder, Job job)
    {
        string path = Path.Combine(folder, FileName);

        job.Say("Adapting graphics for the PSP");
        byte[] data = Make(image, job);
        if (new FileInfo(path) is { Exists: true } f && f.Length == data.Length && File.ReadAllBytes(path).AsSpan().SequenceEqual(data))
            return false;
        Directory.CreateDirectory(folder);
        Files.Replace(path, data);
        return true;
    }
}

/// <summary>The title, the logos and the end pictures. On the disc each is one layer of 512 x 448 points with 256 colors, of which a 4:3 television shows the
/// lines 16 to 431. Here it gets the shape it has there, in the middle of the PSP's wide screen, and its background goes on to both sides: a line's own color, and for
/// the title's band of water its mirrored picture. The title loses the block above that band (web site, copyright line, the logo of PlayOnline).
/// The way is that of the C# port (src/OpenSpira.Game/Menu/TitleSides.cs).</summary>
static class Pictures
{
    const int W = 512, H = 448, Out = 480, Down = 272, Stride = 512, Group = 19;
    const double Page = W / (Down * 4 / 3.0 / Out);     // of the picture's points, the PSP's screen is so wide
    const int Side = (int)((Page - W) / 2) + 4;         // points beside the picture, with some for the filter

    /// <summary>Data: 256 colors in the order of the GS, then 272 lines of 512 bytes, of which 480 are seen.</summary>
    public static IEnumerable<PspBin.Item> Make(IsoGameSource disc, Job job)
    {
        foreach (int map in new[] { 690, 691, 692 }) // titl00: title, titl01: ends, titl02: logos
            foreach (var (image, colors) in Layers(disc.Read(new GameFileId(disc.Profile.Modules[Group] + map * 2 + 1))))
            {
                job.Stop.ThrowIfCancellationRequested();
                var rgb = new float[W * H * 3];
                for (int i = 0; i < W * H; i++)
                    for (int c = 0; c < 3; c++)
                        rgb[i * 3 + c] = colors[Swizzle(image[i]) * 4 + c];
                if (map != 690 && !Plain(rgb) || Range(rgb) < 8) // pictures of the demo versions; an empty one
                    continue;
                var band = map == 690 ? Band(rgb) : (0, 0);
                if (band.Item2 > 0)
                    Clear(rgb, band);
                var (index, palette) = Palette.Reduce(Resize(Widen(rgb, band)), Out);
                var data = new byte[1024 + Stride * Down];
                for (int i = 0; i < 256; i++)
                    BinaryPrimitives.WriteUInt32LittleEndian(data.AsSpan(Swizzle(i) * 4), palette[i] | 0x80000000);
                for (int y = 0; y < Down; y++)
                    for (int x = 0; x < Stride; x++)
                        data[1024 + y * Stride + x] = index[y * Out + Math.Min(x, Out - 1)];
                yield return new(0x54434950, Key(image, colors), data); // "PICT"
            }
    }

    /// <summary>The number by which the PSP knows the disc's picture: port_pictures.c makes the same one.</summary>
    static uint Key(ReadOnlySpan<byte> image, ReadOnlySpan<byte> colors)
    {
        uint k = 0x811C9DC5;
        for (int i = 0; i < 1024; i += 4)
            k = (k ^ BinaryPrimitives.ReadUInt32LittleEndian(colors[i..])) * 0x01000193;
        for (int i = 0; i < W * H; i += 4 * 61)
            k = (k ^ BinaryPrimitives.ReadUInt32LittleEndian(image[i..])) * 0x01000193;
        return k;
    }

    public static int Swizzle(int i) => i & ~0x18 | (i & 8) << 1 | (i & 16) >> 1;

    /// <summary>The layers of 512 x 448 in a map's file (rcbgSceneLoad of the game): pixels and first palette.</summary>
    static List<(byte[] Image, byte[] Colors)> Layers(byte[] f)
    {
        var found = new List<(byte[], byte[])>();
        int at = f.AsSpan().IndexOf("YNSC"u8);

        if (at < 0)
            throw new InvalidDataException("The title's picture was not found on the disc.");
        int count = Int(at + 16);
        at += 32;
        for (int n = 0; n < count; n++)
        {
            int w = Int(at + 4), h = Int(at + 8), frames = Int(at + 0x90);
            at += 0xA0;
            ReadOnlySpan<byte> image = default;
            if (frames > 0)
            {
                at += frames * 4 + 15 & ~15;
                image = Picture();
            }
            at += 16;
            var colors = Picture();
            if (w == W && h == H && image.Length == W * H)
                found.Add((image.ToArray(), colors[..1024].ToArray()));
        }
        return found;

        int Int(int i) => BinaryPrimitives.ReadInt32LittleEndian(f.AsSpan(i));
        ReadOnlySpan<byte> Picture() // each frame begins with a GIF tag
        {
            int number = Int(at + 24), size = Int(at + 28), first = at + 32;
            at = first + number * size;
            return f.AsSpan(first + 16, size - 16);
        }
    }

    static double Range(float[] rgb) => rgb.Skip(W * 3 * 16).Max() - rgb.Skip(W * 3 * 16).Min();

    /// <summary>The first and the last points of all lines have one color, black or white.</summary>
    static bool Plain(float[] rgb)
    {
        for (int y = 16; y < 432; y++)
            foreach (int x in new[] { 2, 8, W - 9, W - 3 })
                for (int c = 0; c < 3; c++)
                    if (Math.Abs(rgb[(y * W + x) * 3 + c] - rgb[(16 * W + 2) * 3 + c]) > 12)
                        return false;
        return true;
    }

    // ---- as in TitleSides.cs

    const int Border = 2;                     // the picture's last two columns are its dark border
    const int Ground = 26, LogoFrom = 380;    // the ground above the band is darker, the edge of each letter lighter; the logo's first column
    const int Overlap = 7;                    // the logo reaches so many lines into the band

    /// <summary>The lines of the band of water: the longest run whose left edge changes from point to point.</summary>
    static (int From, int To) Band(float[] rgb)
    {
        int best = 0, at = 0, start = -1, gap = 0;
        for (int y = 0; y <= H; y++)
        {
            double sum = 0;
            if (y < H)
                for (int i = 0; i < 60; i++)
                    sum += Math.Abs(rgb[y * W * 3 + i] - rgb[y * W * 3 + i + 3]);
            if (y < H && sum > 240)
            {
                start = start < 0 ? y : start;
                gap = 0;
                continue;
            }
            if (start < 0 || y < H && ++gap <= 3)
                continue;
            int end = y - gap + (y < H ? 1 : 0);
            if (end - start > best)
                (best, at) = (end - start, start);
            (start, gap) = (-1, 0);
        }
        return best >= 3 * Overlap ? (at, at + best) : (0, 0);
    }

    /// <summary>The block above the band goes: each line is filled from its own dark ground beside the letters; where the logo reaches into the band, the
    /// lines below it stand in.</summary>
    static void Clear(float[] rgb, (int From, int To) band)
    {
        for (int y = 0; y < band.From; y++)
        {
            var ink = new bool[W];
            for (int x = 0; x < W; x++)
                if (Math.Max(rgb[(y * W + x) * 3], Math.Max(rgb[(y * W + x) * 3 + 1], rgb[(y * W + x) * 3 + 2])) > Ground)
                    for (int k = Math.Max(0, x - 2); k <= Math.Min(W - 1, x + 2); k++)
                        ink[k] = true;
            for (int x = 0; x < W; x++)
            {
                if (!ink[x])
                    continue;
                int a = x - 1, b = x;
                while (b < W && ink[b])
                    b++;
                if (a < 0 && b >= W)
                    break;
                for (int k = x; k < b; k++)
                    for (int c = 0; c < 3; c++)
                    {
                        float l = rgb[(y * W + (a < 0 ? b : a)) * 3 + c], r = rgb[(y * W + (b >= W ? a : b)) * 3 + c];
                        rgb[(y * W + k) * 3 + c] = l + (r - l) * (k - a) / (b - a);
                    }
                x = b;
            }
        }
        for (int y = band.From; y < band.From + Overlap; y++)
            for (int x = LogoFrom; x < W - Border; x++)
                for (int c = 0; c < 3; c++)
                {
                    int p = (y * W + x) * 3 + c, q = ((2 * (band.From + Overlap) - y) * W + x) * 3 + c;
                    rgb[p] += (rgb[q] - rgb[p]) * Math.Clamp((x - LogoFrom) / 8f, 0, 1);
                }
    }

    /// <summary>The picture with so many points more at each side. In the band these are the mirrored picture, soon upside down, so that no axis shows;
    /// in every other line the color of its edge.</summary>
    static float[] Widen(float[] rgb, (int From, int To) band)
    {
        const int wide = W + 2 * Side, last = W - Border;
        var o = new float[wide * H * 3];

        for (int y = 0; y < H; y++)
        {
            bool water = y >= band.From && y < band.To;
            int turned = band.From + band.To - 1 - y;
            for (int x = 0; x < last; x++)
                for (int c = 0; c < 3; c++)
                    o[(y * wide + Side + x) * 3 + c] = rgb[(y * W + x) * 3 + c];
            for (int n = 0; n < Side + Border; n++)
            {
                float w = Math.Clamp((n - 1) / 10f, 0, 1);
                w = w * w * (3 - 2 * w);
                foreach (bool right in new[] { false, true })
                {
                    int to = right ? Side + last + n : Side - 1 - n, from = right ? last - 1 - n : n;
                    if (to < 0)
                        continue;
                    for (int c = 0; c < 3; c++)
                    {
                        float v = 0;
                        if (water)
                            v = rgb[(y * W + from) * 3 + c] * (1 - w) + rgb[(turned * W + from) * 3 + c] * w;
                        else
                            for (int k = 0; k < 4; k++)
                                v += rgb[(y * W + (right ? last - 1 - k : k)) * 3 + c] / 4;
                        o[(y * wide + to) * 3 + c] = v;
                    }
                }
            }
        }
        return o;
    }

    // ----

    /// <summary>The PSP's 480 x 272 points, each from all points that it covers (a cubic filter as wide as the reduction).</summary>
    static float[] Resize(float[] from)
    {
        const int wide = W + 2 * Side;
        var (firstX, x) = Weights(Out, Page / Out, wide / 2.0 - Page / 2, wide);
        var (firstY, y) = Weights(Down, 416.0 / Down, 16, H);
        var half = new float[Out * H * 3];
        var o = new float[Out * Down * 3];

        for (int r = 0; r < H; r++)
            for (int p = 0; p < Out; p++)
                for (int k = 0; k < x[p].Length; k++)
                    for (int c = 0; c < 3; c++)
                        half[(r * Out + p) * 3 + c] += from[(r * wide + firstX[p] + k) * 3 + c] * x[p][k];
        for (int r = 0; r < Down; r++)
            for (int k = 0; k < y[r].Length; k++)
                for (int i = 0; i < Out * 3; i++)
                    o[r * Out * 3 + i] += half[(firstY[r] + k) * Out * 3 + i] * y[r][k];
        for (int i = 0; i < o.Length; i++)
            o[i] = Math.Clamp(o[i], 0, 255);
        return o;
    }

    static (int[] First, float[][] Weight) Weights(int count, double step, double start, int most)
    {
        var first = new int[count];
        var weight = new float[count][];
        for (int i = 0; i < count; i++)
        {
            double middle = start + (i + 0.5) * step - 0.5;
            int a = Math.Max(0, (int)Math.Ceiling(middle - 2 * step)), b = Math.Min(most - 1, (int)Math.Floor(middle + 2 * step));
            var w = Enumerable.Range(a, b - a + 1).Select(k => Cubic(Math.Abs(k - middle) / step)).ToArray();
            first[i] = a;
            weight[i] = [.. w.Select(v => (float)(v / w.Sum()))];
        }
        return (first, weight);
    }

    public static double Cubic(double d) => d < 1 ? (1.5 * d - 2.5) * d * d + 1 : d < 2 ? ((-0.5 * d + 2.5) * d - 4) * d + 2 : 0;
}

/// <summary>The menus' pages that are pictures: the map of the world, and the grounds of the help and of the Monster Arena. The map keeps its shape in the middle,
/// with its border's color at both sides. In the others only what has a shape keeps it (emblem, ornaments of the corners); the quiet parts between take the
/// rest of the width, because the texts stand beside them.</summary>
static class Pages
{
    const int Out = 480, Down = 272, Stride = 512;
    const double Scale = Down * 4 / 3.0 / 512;       // of the PSP's points, one of the disc's is so wide

    static readonly (int File, int Sheet, (int From, int To)[] Keep)[] Help =
    [
        (5, 0, [(0, 75), (150, 362), (437, 511)]), (11, 0, [(0, 75), (180, 335), (437, 511)]),
        (8, 0, [(150, 400)]), (8, 1, [(0, 120), (180, 340), (400, 511)])
    ];

    /// <summary>Key: disc group, file, number of the sheet. The map has its colors in front, as the title; the others use those of their sheet.</summary>
    public static IEnumerable<PspBin.Item> Make(IsoGameSource disc, Job job)
    {
        byte[] map = Read(0x12, 0x17), all = Read(0x12, 8);
        if (map.Length < 512 * 416 || all.Length < 64 * 64 * 4)
            throw new InvalidDataException("The map of the world was not found on the disc.");
        var colors = new byte[1024];
        for (int y = 0; y < 16; y++)
            all.AsSpan(((16 + y) * 64 + 16) * 4, 64).CopyTo(colors.AsSpan(y * 64));
        var (index, palette) = Palette.Reduce(Middle(Points(map, 512, 512, 416, colors)), Out);
        var data = new byte[1024 + Stride * Down];
        for (int i = 0; i < 256; i++)
            BinaryPrimitives.WriteUInt32LittleEndian(data.AsSpan(Pictures.Swizzle(i) * 4), palette[i] | 0x80000000);
        Lines(index).CopyTo(data, 1024);
        yield return new(0x45474150, 0x121700, data); // "PAGE"

        foreach (int group in disc.Profile.Serial == "SLPS_250.88" ? new[] { 0x30, 3 } : [0x30]) // the International disc's English help is group 3
        foreach (var (file, sheet, keep) in Help)
        {
            job.Stop.ThrowIfCancellationRequested();
            byte[] f = Read(group, file);
            int at = 16 + sheet * 16;
            if (Int(4) <= sheet || Word(at) != 512 || Word(at + 2) < 416 || f[at + 4] != 8)
                throw new InvalidDataException("A page of the help was not found on the disc.");
            var own = f.AsSpan(Int(at + 8), 1024).ToArray();
            var points = f.AsSpan(Int(at + 12), 512 * 416).ToArray();
            var used = new bool[256];
            for (int i = 0; i < 512 * 415; i++)
                used[points[i]] |= i % 512 < 511;
            var number = Enumerable.Range(0, 256).Where(i => used[i]).ToArray();
            var fit = Palette.Fit(Warp(Points(points, 512, 511, 415, own), 511, 415, keep), Out,
                [.. number.Select(i => new double[] { own[Pictures.Swizzle(i) * 4], own[Pictures.Swizzle(i) * 4 + 1], own[Pictures.Swizzle(i) * 4 + 2] })], 0.5f);
            yield return new(0x45474150, (uint)(group << 16 | file << 8 | sheet), Lines([.. fit.Select(i => (byte)number[i])]));

            int Int(int i) => BinaryPrimitives.ReadInt32LittleEndian(f.AsSpan(i));
            int Word(int i) => BinaryPrimitives.ReadUInt16LittleEndian(f.AsSpan(i));
        }

        byte[] Read(int group, int file) => disc.Read(new GameFileId(disc.Profile.Modules[group] + file));
    }

    static float[] Points(byte[] index, int stride, int w, int h, byte[] colors)
    {
        var rgb = new float[w * h * 3];
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++)
                for (int c = 0; c < 3; c++)
                    rgb[(y * w + x) * 3 + c] = colors[Pictures.Swizzle(index[y * stride + x]) * 4 + c];
        return rgb;
    }

    static byte[] Lines(byte[] index)
    {
        var data = new byte[Stride * Down];
        for (int y = 0; y < Down; y++)
            for (int x = 0; x < Stride; x++)
                data[y * Stride + x] = index[y * Out + Math.Min(x, Out - 1)];
        return data;
    }

    static float[] Middle(float[] rgb)
    {
        const int w = 512, h = 416;
        double left = (Out - w * Scale) / 2;
        var o = Resize(rgb, w, h, [.. Enumerable.Range(0, Out + 1).Select(x => (x - left) / Scale)]);
        for (int y = 0; y < Down; y++)
            foreach (bool right in new[] { false, true })
            {
                int from = Math.Clamp(y * h / Down - 40, 0, h - 80);
                for (int c = 0; c < 3; c++)
                {
                    var v = new List<float>();
                    for (int r = from; r < from + 80; r++)
                        for (int x = 2; x < 8; x++)
                            v.Add(rgb[(r * w + (right ? w - 1 - x : x)) * 3 + c]);
                    v.Sort();
                    for (int x = right ? (int)Math.Floor(Out - left) : 0; x < (right ? Out : (int)Math.Ceiling(left)); x++)
                        o[(y * Out + x) * 3 + c] = v[v.Count / 2];
                }
            }
        return o;
    }

    static float[] Warp(float[] rgb, int w, int h, (int From, int To)[] keep)
    {
        const int soft = 20;
        var kept = Enumerable.Range(0, w).Select(x => keep.Any(k => x >= k.From && x < k.To)).ToArray();
        double rest = (Out - kept.Count(k => k) * Scale) / kept.Count(k => !k);
        var wide = Enumerable.Range(0, w).Select(x => Enumerable.Range(x - soft, 2 * soft + 1).Average(k => kept[Math.Clamp(k, 0, w - 1)] ? Scale : rest)).ToArray();
        double all = wide.Sum(), to = 0;
        var from = new double[Out + 1];
        for (int x = 0, n = 0; x < w; x++)
        {
            double next = to + wide[x] * Out / all;
            for (; n <= Out && (n <= next || x == w - 1); n++)
                from[n] = Math.Min(w, x + (n - to) / (next - to));
            to = next;
        }
        return Resize(rgb, w, h, from);
    }

    /// <summary>Point x of the PSP's lines covers from[x]..from[x + 1] of the picture's.</summary>
    static float[] Resize(float[] rgb, int w, int h, double[] from)
    {
        var half = new float[Out * h * 3];
        var o = new float[Out * Down * 3];
        for (int x = 0; x < Out; x++)
            foreach (var (k, part) in Weights(from[x], from[x + 1], w))
                for (int y = 0; y < h; y++)
                    for (int c = 0; c < 3; c++)
                        half[(y * Out + x) * 3 + c] += rgb[(y * w + k) * 3 + c] * part;
        for (int y = 0; y < Down; y++)
            foreach (var (k, part) in Weights((double)y * h / Down, (y + 1.0) * h / Down, h))
                for (int i = 0; i < Out * 3; i++)
                    o[y * Out * 3 + i] += half[k * Out * 3 + i] * part;
        for (int i = 0; i < o.Length; i++)
            o[i] = Math.Clamp(o[i], 0, 255);
        return o;
    }

    static (int, float)[] Weights(double from, double to, int most)
    {
        double middle = (from + to) / 2 - 0.5, step = Math.Max(1, to - from);
        var w = Enumerable.Range((int)Math.Ceiling(middle - 2 * step), (int)(4 * step) + 1).Select(k => (Math.Clamp(k, 0, most - 1), Pictures.Cubic(Math.Abs(k - middle) / step))).ToArray();
        double all = w.Sum(v => v.Item2);
        return [.. w.Select(v => (v.Item1, (float)(v.Item2 / all)))];
    }
}

/// <summary>Pictures with 256 colors.</summary>
static class Palette
{
    /// <summary>The colors (red in the lowest byte) are the middles of 256 groups of the picture's own; what a point loses by that goes on to its neighbours.</summary>
    public static (byte[] Index, uint[] Colors) Reduce(float[] rgb, int width)
    {
        var count = new Dictionary<int, int>();
        for (int i = 0; i < rgb.Length; i += 3)
        {
            int c = (int)(rgb[i] + .5f) | (int)(rgb[i + 1] + .5f) << 8 | (int)(rgb[i + 2] + .5f) << 16;
            count[c] = count.GetValueOrDefault(c) + 1;
        }
        var points = count.OrderBy(p => p.Key).Select(p => new[] { p.Key & 255, p.Key >> 8 & 255, p.Key >> 16, (double)p.Value }).ToArray();
        var middle = Middles(points);
        return (Fit(rgb, width, middle, 0.9f), [.. middle.Select(m => (uint)Math.Round(m[0]) | (uint)Math.Round(m[1]) << 8 | (uint)Math.Round(m[2]) << 16), .. new uint[256 - middle.Length]]);
    }

    /// <summary>The nearest of these colors for each point; so much of what it loses goes on to its neighbours.</summary>
    public static byte[] Fit(float[] rgb, int width, double[][] middle, float spread)
    {
        var index = new byte[rgb.Length / 3];
        var left = (float[])rgb.Clone();
        var near = new Dictionary<int, int>();

        for (int i = 0; i < index.Length; i++)
        {
            int x = i % width;
            var v = new[] { Math.Clamp(left[i * 3], 0, 255), Math.Clamp(left[i * 3 + 1], 0, 255), Math.Clamp(left[i * 3 + 2], 0, 255) };
            int key = (int)(v[0] * 2) | (int)(v[1] * 2) << 10 | (int)(v[2] * 2) << 20;
            if (!near.TryGetValue(key, out int m))
                near[key] = m = Nearest(middle, v[0], v[1], v[2]);
            index[i] = (byte)m;
            for (int c = 0; c < 3; c++)
            {
                float error = (v[c] - (float)Math.Round(middle[m][c])) * spread;
                Give(1, 0, 7);
                Give(-1, 1, 3);
                Give(0, 1, 5);
                Give(1, 1, 1);

                void Give(int dx, int dy, int part)
                {
                    int to = (i + dx + dy * width) * 3 + c;
                    if (x + dx >= 0 && x + dx < width && to < left.Length)
                        left[to] += error * part / 16;
                }
            }
        }
        return index;
    }

    static int Nearest(double[][] middle, double r, double g, double b)
    {
        int best = 0;
        double least = double.MaxValue;
        for (int m = 0; m < middle.Length; m++)
        {
            double x = middle[m][0] - r, y = middle[m][1] - g, z = middle[m][2] - b, d = x * x + y * y + z * z;
            if (d < least)
                (least, best) = (d, m);
        }
        return best;
    }

    /// <summary>Median cut (the group with the largest error is halved), then the groups settle around their middles.</summary>
    static double[][] Middles(double[][] points)
    {
        var groups = new List<double[][]> { points };
        var error = new List<(double Error, int Axis)> { Spread(points) };
        while (groups.Count < 256 && error.Max(e => e.Error) > 0)
        {
            int n = error.IndexOf(error.MaxBy(e => e.Error)), axis = error[n].Axis;
            double middle = Mean(groups[n])[axis];
            var (low, high) = (groups[n].Where(p => p[axis] <= middle).ToArray(), groups[n].Where(p => p[axis] > middle).ToArray());
            (groups[n], error[n]) = (low, Spread(low));
            groups.Add(high);
            error.Add(Spread(high));
        }
        var m = groups.Select(Mean).ToArray();
        for (int round = 0; round < 6 && points.Length > 256; round++)
        {
            var sum = m.Select(_ => new double[4]).ToArray();
            var to = new int[points.Length];
            Parallel.For(0, points.Length, i => to[i] = Nearest(m, points[i][0], points[i][1], points[i][2]));
            for (int i = 0; i < points.Length; i++)
            {
                for (int c = 0; c < 3; c++)
                    sum[to[i]][c] += points[i][c] * points[i][3];
                sum[to[i]][3] += points[i][3];
            }
            m = [.. m.Select((old, i) => sum[i][3] > 0 ? new[] { sum[i][0] / sum[i][3], sum[i][1] / sum[i][3], sum[i][2] / sum[i][3] } : old)];
        }
        return m;
    }

    static double[] Mean(double[][] p)
    {
        double n = p.Sum(v => v[3]);
        return [p.Sum(v => v[0] * v[3]) / n, p.Sum(v => v[1] * v[3]) / n, p.Sum(v => v[2] * v[3]) / n];
    }

    static (double Error, int Axis) Spread(double[][] p)
    {
        var m = Mean(p);
        var e = Enumerable.Range(0, 3).Select(c => p.Sum(v => (v[c] - m[c]) * (v[c] - m[c]) * v[3])).ToArray();
        int axis = Array.IndexOf(e, e.Max());
        return (p.Length > 1 ? e[axis] : 0, axis);
    }
}
