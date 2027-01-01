using System.Buffers.Binary;

namespace FfxPrep;

/// <summary>What is made smaller. Clear: only textures that look the same afterwards; Small: all large ones.</summary>
enum Shrink { None, Clear, Small }

/// <summary>Half the width and height for the textures of a figure's file. The links keep the old size, in which
/// the models count: the PSP port sees by it that an image is half as large (Ch_TextureReMapping in game/patches.py).
/// The file is a table of offsets; the second one is that of the textures: links (which image with which palette), palettes, images of 8 bits a point, and
/// the pictures of eyes and mouths that the game puts into an image while it plays (TexAnimHeader and TaNewData of the decompilation).</summary>
sealed class Figures
{
    const int Image = 16, Link = 16, Palette = 8, Channel = 0x110, Head = 32; // bytes; Head: VIF and GIF tags in front of the points
    const float AlphaCounts = 0.3f;
    const double Same = 30;                                                   // dB: from here on the difference is hard to see even when the figure is large
    readonly byte[] f;
    readonly int s;                             // where the textures begin
    readonly List<(int At, int Count)> gone = []; // bytes that are left out
    public int Halved, Left;

    Figures(byte[] file, int at) => (f, s) = (file, at);

    int U16(int at) => BinaryPrimitives.ReadUInt16LittleEndian(f.AsSpan(at));
    int S16(int at) => BinaryPrimitives.ReadInt16LittleEndian(f.AsSpan(at));
    int I32(int at) => BinaryPrimitives.ReadInt32LittleEndian(f.AsSpan(at));
    void U16(int at, int v) => BinaryPrimitives.WriteUInt16LittleEndian(f.AsSpan(at), (ushort)v);
    void I32(int at, int v) => BinaryPrimitives.WriteInt32LittleEndian(f.AsSpan(at), v);

    /// <summary>The smaller file, or null when it is no figure or has nothing to make smaller.</summary>
    public static byte[]? Make(byte[] file, Shrink how, out int halved, out int left)
    {
        halved = left = 0;
        if (how == Shrink.None || file.Length < 64 || BitConverter.ToInt32(file, 0) != 0 || BitConverter.ToInt32(file, 4) is < 2 or > 20 || BitConverter.ToInt32(file, 16 + 8) is var at && (at < 64 || at > file.Length - 64))
            return null;
        var one = new Figures((byte[])file.Clone(), at);
        try
        {
            byte[]? made = one.Run(how);
            (halved, left) = (one.Halved, one.Left);
            return made;
        }
        catch (Exception e) when (e is ArgumentOutOfRangeException or IndexOutOfRangeException or ArgumentException) { return null; } // not what it seemed to be
    }

    sealed record Use(int Channel, int X, int Y, bool Rolls);
    sealed class Small { public int W, H, Data; public byte[] Old = [], New = []; public float[][] Colors = []; public bool[] Used = []; }

    byte[]? Run(Shrink how)
    {
        int links = s + I32(s + 20), palettes = s + I32(s + 24), images = s + I32(s + 28), animation = I32(s + 32), linkCount = U16(s + 4), paletteCount = U16(s + 8), imageCount = U16(s + 12);
        if (I32(s) != 0 || U16(s + 16) < 0x1126 || imageCount is 0 or > 64 || linkCount > 1024 || paletteCount > 256)
            return null;
        var pictures = new Dictionary<int, List<Use>>[imageCount]; // the moving pictures of each image: number, where it is used
        for (int i = 0; i < imageCount; i++)
            pictures[i] = [];
        int a = s + animation, table = 0, data = 0, count = 0;
        var unknown = new HashSet<int>(); // images with something that this program does not know
        if (animation != 0)
        {
            if (f[a] != 2 || f[a + 2] != 1)
                return null;
            (table, data) = (I32(a + 4), I32(a + 8));
            count = (data - table) / 12;
            for (int c = 0; c < 32; c++)
            {
                int kind = (sbyte)f[a + 12 + c], d = a + data + c * Channel;
                if (kind == -1)
                    continue;
                int image = S16(d + 12);
                if (image < 0 || image >= imageCount)
                    return null;
                for (int n = 0; n < 32; n++)
                    if (S16(d + 16 + n * 8 + 4) is > 0 and var keys)
                        for (int k = 0; k < Math.Max(keys, kind is 1 or 3 ? 2 : 1); k++)
                        {
                            int number = f[a + I32(d + 16 + n * 8) + k * 4 + 2];
                            if (number >= count)
                            {
                                if (k < keys)
                                    unknown.Add(image);
                                continue;
                            }
                            var uses = pictures[image].TryGetValue(number, out var l) ? l : pictures[image][number] = [];
                            var use = new Use(c, S16(d + 8), S16(d + 10), kind == 2);
                            if (!uses.Contains(use))
                                uses.Add(use);
                        }
            }
        }
        var made = new Dictionary<int, Small>();
        for (int i = 0; i < imageCount; i++)
        {
            int m = images + i * Image, w = U16(m + 8), h = U16(m + 10), at = s + I32(m + 12);
            var mine = Enumerable.Range(0, linkCount).Select(k => links + k * Link).Where(k => f[k] == i).ToList();
            if (U16(m) != 0x13 || w < 256 || h < 64 || (w | h) % 64 != 0)
                continue;
            bool good = !unknown.Contains(i) && U16(m + 4) == 0 && U16(m + 6) == 0 && mine.Count > 0 && mine.All(k => U16(k + 4) == w && U16(k + 6) == h && U16(k + 2) == 0x13) && Tagged(at, w * h);
            foreach (var (number, uses) in pictures[i])
            {
                int t = a + table + number * 12, pw = S16(t + 4), ph = S16(t + 6);
                good &= pw > 0 && ph > 0 && pw * ph % 16 == 0 && a + I32(t + 8) + Head + pw * ph <= f.Length && !Enumerable.Range(0, imageCount).Any(o => o != i && pictures[o].ContainsKey(number))
                    && uses.All(u => u.X >= 0 && u.Y >= 0 && u.X + pw <= w && u.Y + ph <= h && (!u.Rolls || (u.X | u.Y | pw | ph) % 2 == 0 && pw * ph % 64 == 0))
                    && (uses.Select(u => (u.X, u.Y)).Distinct().Count() == 1 || uses.All(u => (u.X | u.Y | pw | ph) % 2 == 0));
            }
            if (!good)
            {
                Left++;
                continue;
            }
            var p = new Small { W = w, H = h, Data = at, Old = f.AsSpan(at, w * h).ToArray(), Colors = [.. mine.Select(k => (int)f[k + 1]).Distinct().Select(c => Colors(palettes + c * Palette, paletteCount > c))] };
            p.Used = new bool[256];
            foreach (byte b in p.Old)
                p.Used[b] = true;
            p.New = Half(p, p.Old, 0, 0, w / 2, h / 2);
            if (how == Shrink.Clear && Difference(p) < Same)
                continue;
            made[i] = p;
        }
        if (made.Count == 0)
            return null;
        var parts = new Dictionary<int, (int W, int H, byte[] Points)>(); // of the moving pictures
        var places = new Dictionary<int, (int X, int Y)>();              // of the channels
        foreach (var (i, p) in made)
            foreach (var (number, uses) in pictures[i])
            {
                int t = a + table + number * 12, pw = S16(t + 4), ph = S16(t + 6), from = a + I32(t + 8) + Head;
                var (_, x, y, _) = uses[0];
                byte[] whole = (byte[])p.Old.Clone();
                for (int r = 0; r < ph; r++)
                    f.AsSpan(from + r * pw, pw).CopyTo(whole.AsSpan((y + r) * p.W + x));
                foreach (byte b in f.AsSpan(from, pw * ph))
                    p.Used[b] = true;
                int x0 = x / 2, y0 = y / 2, nw = (x + pw + 1) / 2 - x0, nh = (y + ph + 1) / 2 - y0;
                (nw, nh) = Quadwords(nw, nh, p.W / 2 - x0, p.H / 2 - y0);
                if (nw == 0)
                    return null;
                parts[number] = (nw, nh, Half(p, whole, x0, y0, nw, nh));
                foreach (var u in uses)
                    places[u.Channel] = (u.X / 2, u.Y / 2);
            }
        foreach (var (i, p) in made)
        {
            int m = images + i * Image;
            U16(m + 2, U16(m + 2) / 4);
            U16(m + 8, p.W / 2);
            U16(m + 10, p.H / 2);
            Put(p.Data, p.New, p.Old.Length);
            Halved++;
        }
        foreach (var (number, part) in parts)
        {
            int t = a + table + number * 12, old = S16(t + 4) * S16(t + 6), owner = made.First(p => pictures[p.Key].ContainsKey(number)).Value.W;
            U16(t, owner / 2);
            U16(t + 2, S16(t + 2) / 2);
            U16(t + 4, part.W);
            U16(t + 6, part.H);
            Put(a + I32(t + 8) + Head, part.Points, old);
        }
        foreach (var (channel, (x, y)) in places)
        {
            int d = a + data + channel * Channel;
            for (int k = 0; k < 8; k += 4)
                BinaryPrimitives.WriteSingleLittleEndian(f.AsSpan(d + k), BinaryPrimitives.ReadSingleLittleEndian(f.AsSpan(d + k)) / 2);
            U16(d + 8, x);
            U16(d + 10, y);
        }
        return Together(links, palettes, images, paletteCount, imageCount, animation, table, data, count);
    }

    /// <summary>Do the tags in front of the points say so many bytes?</summary>
    bool Tagged(int at, int bytes) => bytes % 16 == 0 && at >= Head && at + bytes <= f.Length && (I32(at - 20) & 0x7F00FFFF) == (0x50000000 | bytes / 16 + 1) && (U16(at - 16) & 0x7FFF) == bytes / 16;

    /// <summary>The size of a moving picture has to be a multiple of 16 bytes: a few points more of the image around it.</summary>
    static (int, int) Quadwords(int w, int h, int mostW, int mostH)
    {
        var best = (W: 0, H: 0);
        for (int y = h; y <= Math.Min(mostH, h + 15); y++)
            for (int x = w; x <= Math.Min(mostW, w + 15); x++)
                if (x * y % 16 == 0 && (best.W == 0 || x * y < best.W * best.H))
                    best = (x, y);
        return best;
    }

    void Put(int at, byte[] points, int old)
    {
        points.CopyTo(f, at);
        I32(at - 20, I32(at - 20) & ~0xFFFF | points.Length / 16 + 1);
        U16(at - 16, U16(at - 16) & 0x8000 | points.Length / 16);
        if (old > points.Length)
            gone.Add((at + points.Length, old - points.Length));
    }

    /// <summary>The colors by the points' numbers: 4 numbers each, 1 = the most. The PS2 has the palette's rows of 8 in another order.
    /// Most figures are drawn without looking at alpha, which then only says how much a point shines: the colors count on their own, alpha a little.</summary>
    float[] Colors(int palette, bool there)
    {
        var c = new float[1024];
        if (!there)
            throw new ArgumentException("no such palette");
        int count = I32(palette), at = s + I32(palette + 4);
        for (int i = 0; i < Math.Min(count, 256); i++)
        {
            int from = at + (count <= 16 ? i : i & ~24 | (i & 8) << 1 | (i & 16) >> 1) * 4;
            float alpha = Math.Min(f[from + 3] / 128f, 1);
            for (int k = 0; k < 3; k++)
                c[i * 4 + k] = f[from + k] / 255f;
            c[i * 4 + 3] = alpha * AlphaCounts;
        }
        return c;
    }

    /// <summary>A part of the image in half the size: each point is the palette's color that is nearest to the average of four, for all palettes of the image together.</summary>
    static byte[] Half(Small p, byte[] from, int x0, int y0, int w, int h)
    {
        var o = new byte[w * h];
        int sets = p.Colors.Length;
        byte[] numbers = [.. Enumerable.Range(0, 256).Where(i => p.Used[i]).Select(i => (byte)i)];
        Span<float> want = stackalloc float[sets * 4];
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++)
            {
                int at = (y0 + y) * 2 * p.W + (x0 + x) * 2;
                byte a = from[at], b = from[at + 1], c = from[at + p.W], d = from[at + p.W + 1];
                if (a == b && a == c && a == d)
                {
                    o[y * w + x] = a;
                    continue;
                }
                for (int n = 0; n < sets; n++)
                    for (int k = 0; k < 4; k++)
                        want[n * 4 + k] = (p.Colors[n][a * 4 + k] + p.Colors[n][b * 4 + k] + p.Colors[n][c * 4 + k] + p.Colors[n][d * 4 + k]) / 4;
                float least = float.MaxValue;
                foreach (byte i in numbers)
                {
                    float sum = 0;
                    for (int n = 0; n < sets && sum < least; n++)
                    {
                        var set = p.Colors[n];
                        for (int k = 0; k < 4; k++)
                        {
                            float e = set[i * 4 + k] - want[n * 4 + k];
                            sum += e * e;
                        }
                    }
                    if (sum < least)
                        (least, o[y * w + x]) = (sum, i);
                }
            }
        return o;
    }

    /// <summary>dB between the image and the half one, drawn at its size with the filter that the PSP uses.</summary>
    static double Difference(Small p)
    {
        int w = p.W / 2, h = p.H / 2;
        double worst = 100;
        foreach (var set in p.Colors)
        {
            double sum = 0;
            for (int y = 0; y < p.H; y++)
                for (int x = 0; x < p.W; x++)
                {
                    int x0 = (x - 1) >> 1, y0 = (y - 1) >> 1;
                    float fx = x % 2 == 0 ? 0.75f : 0.25f, fy = y % 2 == 0 ? 0.75f : 0.25f;
                    int l = Math.Max(x0, 0), r = Math.Min(x0 + 1, w - 1), t = Math.Max(y0, 0) * w, b = Math.Min(y0 + 1, h - 1) * w;
                    for (int k = 0; k < 4; k++)
                    {
                        float is_ = ((1 - fx) * set[p.New[t + l] * 4 + k] + fx * set[p.New[t + r] * 4 + k]) * (1 - fy) + ((1 - fx) * set[p.New[b + l] * 4 + k] + fx * set[p.New[b + r] * 4 + k]) * fy;
                        float e = is_ - set[p.Old[y * p.W + x] * 4 + k];
                        sum += e * e;
                    }
                }
            worst = Math.Min(worst, sum == 0 ? 100 : -10 * Math.Log10(sum / (p.W * p.H * 3.0)));
        }
        return worst;
    }

    /// <summary>The file without the bytes that nobody needs any more; all offsets that count over them get smaller.</summary>
    byte[] Together(int links, int palettes, int images, int paletteCount, int imageCount, int animation, int table, int data, int count)
    {
        gone.Sort();
        int Now(int at) => at - gone.TakeWhile(g => g.At < at).Sum(g => g.Count);
        void Move(int field, int origin) // an offset from the origin
        {
            if (I32(field) != 0)
                I32(field, Now(origin + I32(field)) - Now(origin));
        }
        int a = s + animation, entries = I32(4);

        if (animation != 0)
        {
            for (int n = 0; n < count; n++)
                Move(a + table + n * 12 + 8, a);
            for (int c = 0; c < 32; c++)
                if ((sbyte)f[a + 12 + c] != -1)
                    for (int n = 0; n < 32; n++)
                        if (S16(a + data + c * Channel + 16 + n * 8 + 4) > 0)
                            Move(a + data + c * Channel + 16 + n * 8, a);
            Move(a + 4, a);
            Move(a + 8, a);
        }
        for (int i = 0; i < paletteCount; i++)
            Move(palettes + i * Palette + 4, s);
        for (int i = 0; i < imageCount; i++)
            Move(images + i * Image + 12, s);
        for (int k = 20; k <= 32; k += 4)
            Move(s + k, s);
        for (int i = 0; i < entries; i++)
            Move(16 + i * 8, 0);
        var o = new byte[f.Length - gone.Sum(g => g.Count)];
        int from = 0, to = 0;
        foreach (var (at, n) in gone.Append((f.Length, 0)))
        {
            f.AsSpan(from, at - from).CopyTo(o.AsSpan(to));
            to += at - from;
            from = at + n;
        }
        return o;
    }
}
