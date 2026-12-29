using System.Buffers.Binary;
using System.Drawing;
using System.Reflection;
using OpenSpira.PS2;

namespace FfxPrep;

/// <summary>The help's three pages about the keys (field, menu, battle): a PSP in place of the PlayStation 2's controller. Title and descriptions are cut out of
/// the disc's pages, so they are in its language; the PSP and the signs of its keys are this project's own (assets/controls.png); the lines are drawn anew.
/// L and R are L1 and R1; with SELECT held they are L2 and R2.</summary>
static class ControlPages
{
    const int Wide = 512, Out = 480, Down = 192, PspX = 22, PspY = 48; // points of the PSP's screen
    const double Across = 17 / 24.0, High = 272 / 416.0;               // so many of them is one of the disc's

    /// <summary>A description: on the disc its text stands above the line <c>Line</c>, between the columns From and To. Here its line is at Y; the text begins at X,
    /// or ends at the right edge if X is 0. Before it stand the keys.</summary>
    record Text(int Line, int From, int To, int X, int Y, string Keys = "");

    static readonly int[][] Move = [[8, 93, 39, 93], [8, 125, 42, 125]];
    static readonly int[] Circle = [260, 93, 470, 93], Cross = [240, 114, 240, 120, 470, 120];

    static readonly (int File, Text[] Usual, Text[] German, int[][] Lines)[] All =
    [
        (0x13, [new(67, 20, 161, 8, 36), new(70, 212, 498, 0, 172), new(145, 310, 491, 0, 66), new(209, 305, 491, 0, 120), new(272, 238, 491, 0, 93)],
               [new(67, 20, 187, 8, 36), new(70, 212, 498, 0, 172), new(145, 310, 491, 0, 66), new(209, 303, 491, 0, 120), new(272, 210, 491, 0, 93)],
               [[8, 36, 8, 125], .. Move, [240, 72, 240, 66, 470, 66], Circle, Cross, [214, 148, 214, 172, 470, 172]]),
        (0x1D, [new(53, 20, 161, 8, 36), new(96, 300, 493, 0, 53, "SELECT+L/R"), new(184, 305, 485, 0, 93), new(215, 300, 485, 0, 120), new(272, 20, 139, 8, 178)],
               [new(53, 20, 192, 8, 36), new(96, 280, 489, 0, 53, "SELECT+L/R"), new(184, 305, 485, 0, 93), new(215, 300, 485, 0, 120), new(272, 20, 176, 8, 178)],
               [[8, 36, 239, 36, 239, 48], [49, 36, 49, 48], [256, 53, 470, 53], [8, 93, 8, 178], .. Move, Circle, Cross]),
        (0x1E, [new(53, 18, 376, 8, 24), new(76, 176, 376, 49, 40, "SELECT+L"), new(102, 290, 485, 0, 53, "R/SELECT+R"), new(145, 290, 485, 0, 68),
                new(184, 305, 485, 0, 93), new(215, 300, 485, 0, 120), new(242, 262, 485, 0, 170), new(272, 20, 363, 8, 188)],
               [new(53, 14, 426, 8, 24), new(76, 170, 426, 49, 40, "SELECT+L"), new(102, 315, 501, 0, 53, "R/SELECT+R"), new(145, 290, 504, 0, 68),
                new(184, 305, 480, 0, 93), new(215, 300, 480, 0, 120), new(242, 238, 480, 0, 170), new(272, 14, 402, 8, 188)],
               [[8, 24, 8, 53, 33, 53], [49, 48, 49, 40], [256, 53, 470, 53], [240, 72, 240, 68, 470, 68], Circle, Cross, [197, 148, 197, 170, 470, 170], [8, 93, 8, 188], .. Move])
    ];

    /// <summary>As the disc's file: width, height, 0, 0, the colors, the points; key: group and file.</summary>
    public static IEnumerable<PspBin.Item> Make(IsoGameSource disc, Job job)
    {
        bool german = disc.Profile.Serial.Contains("504.92");
        if (!german && disc.Profile.Serial is not ("SCES_504.90" or "SLUS_203.12" or "SLPS_250.88"))
            yield break; // where the texts stand is known for these; the others keep the disc's pages
        using var stream = Assembly.GetExecutingAssembly().GetManifestResourceStream("controls.png");
        using var own = new Bitmap(stream!);
        bool international = disc.Profile.Serial == "SLPS_250.88";
        foreach (int group in international ? new[] { 0x30, 3 } : [0x30]) // the International disc's English ones are in group 3
        foreach (var (file, usual, de, lines) in All)
        {
            job.Stop.ThrowIfCancellationRequested();
            byte[] f = disc.Read(new GameFileId(disc.Profile.Modules[group] + file));
            if (f.Length < 1040 + Wide * 293 || BinaryPrimitives.ReadInt32LittleEndian(f) != Wide)
                throw new InvalidDataException("A page about the keys was not found on the disc.");
            var data = new byte[1040 + Wide * Down];
            BinaryPrimitives.WriteInt32LittleEndian(data, Wide);
            BinaryPrimitives.WriteInt32LittleEndian(data.AsSpan(4), Down);
            Colors(Draw(f, own, german ? de : file == 0x13 && international ? Circled(usual, group == 3) : usual, lines), data);
            yield return new(0x45474150, (uint)(group << 16 | file << 8), data); // "PAGE"
        }
    }

    /// <summary>On the International disc the circle confirms and the cross cancels; on this page the two texts have changed places, on the others the disc's texts are right already.</summary>
    static Text[] Circled(Text[] texts, bool english) => [.. texts.Select(t => t.Line == 209 ? t with { Y = 93 } : t.Line == 272 ? t with { From = english ? 282 : t.From /* a line of the page stands before it */, Y = 120 } : t)];

    /// <summary>red, green, blue (times alpha) and alpha of each point, 0..255</summary>
    static float[] Draw(byte[] f, Bitmap own, Text[] texts, int[][] lines)
    {
        var o = new float[Out * Down * 4];
        for (int y = 0; y < Down; y++) // the ground: as at the left edge of the disc's
        {
            var ground = Part(f, 4, y / High, 6, 1 / High);
            for (int x = 0; x < Out; x++)
                ground.CopyTo(o, (y * Out + x) * 4);
        }
        const int title = 242;
        for (int y = 0; y < 14; y++)
            for (int x = (int)(Out - title * Across); x < Out; x++)
                Part(f, 511 - (Out - x) / Across, y / High, 1 / Across, 1 / High).CopyTo(o, (y * Out + x) * 4);
        Picture(own, 0, 0, own.Width, 104, PspX, PspY);

        var marks = texts.Select(t => Cut(f, t)).ToArray();
        for (int i = 0; i < texts.Length; i++)
        {
            var (t, (mark, w, h)) = (texts[i], marks[i]);
            int keys = Keys(t.Keys, 0, 0, false), left = t.X == 0 ? 466 - w - keys : t.X + 5;
            for (int y = Math.Max(0, t.Y - 13); y < t.Y; y++) // a shadow under the text
                for (int x = left - 8; x < left + keys + w + 8; x++)
                    Point(x, y, 0, .75f * Math.Min(1, (y - t.Y + 14) / 8f) * Math.Min(1, Math.Min(x - left + 9, left + keys + w + 8 - x) / 8f));
            if (t.X != 0)
                Line([t.X, t.Y, left + keys + w + 5, t.Y]);
            Keys(t.Keys, left, t.Y - 12, true);
            for (int y = 0; y < h; y++)
                for (int x = 0; x < w; x++)
                    Point(left + keys + x, t.Y - h + y, 235, mark[y * w + x]);
        }
        foreach (var l in lines)
            Line(l);
        return o;

        void Point(int x, int y, float grey, float alpha)
        {
            if (x < 0 || x >= Out || y < 0 || y >= Down)
                return;
            for (int c = 0; c < 4; c++)
                o[(y * Out + x) * 4 + c] += ((c == 3 ? 255 : grey) - o[(y * Out + x) * 4 + c]) * alpha;
        }
        void Line(int[] l)
        {
            for (int i = 0; i + 3 < l.Length; i += 2)
                for (int y = Math.Min(l[i + 1], l[i + 3]); y <= Math.Max(l[i + 1], l[i + 3]); y++)
                    for (int x = Math.Min(l[i], l[i + 2]); x <= Math.Max(l[i], l[i + 2]); x++)
                        Point(x, y, 225, 1);
        }
        void Picture(Bitmap from, int fx, int fy, int w, int h, int tx, int ty)
        {
            for (int y = 0; y < h; y++)
                for (int x = 0; x < w; x++)
                {
                    var p = from.GetPixel(fx + x, fy + y);
                    int at = ((ty + y) * Out + tx + x) * 4;
                    var v = new[] { p.R, p.G, p.B, (byte)255 };
                    for (int c = 0; c < 4; c++)
                        o[at + c] += (v[c] - o[at + c]) * p.A / 255f;
                }
        }
        int Keys(string keys, int x, int y, bool draw) // their width
        {
            int from = x;
            for (int i = 0; i < keys.Length; i++)
                switch (keys[i])
                {
                    case 'S': Sign(0, 33); i += 5; break;
                    case 'L': Sign(36, 13); break;
                    case 'R': Sign(52, 13); break;
                    default:
                        for (int k = 0; draw && k < 5; k++)
                            if (keys[i] == '+') { Point(x + 1 + k, y + 5, 225, 1); if (k != 2) Point(x + 3, y + 3 + k, 225, 1); }
                            else Point(x + 5 - k, y + 3 + k, 225, 1);
                        x += 7;
                        break;
                }
            return x - from + (keys == "" ? 0 : 6);

            void Sign(int at, int w)
            {
                if (draw)
                    Picture(own, at, 112, w, 11, x, y);
                x += w;
            }
        }
    }

    /// <summary>how much of a point of the PSP the letters cover: they are the light ones of the disc's</summary>
    static (float[] Mark, int W, int H) Cut(byte[] f, Text t)
    {
        const int rows = 17;
        int width = t.To - t.From + 1, first = width, last = 0;
        var light = new float[width * rows];
        float most = 1;
        for (int y = 0; y < rows; y++)
            for (int x = 0; x < width; x++)
            {
                var p = Color(f, t.From + x, t.Line - rows - 1 + y);
                most = Math.Max(most, light[y * width + x] = Math.Min(p[0], Math.Min(p[1], p[2])));
            }
        for (int i = 0; i < light.Length; i++)
            if ((light[i] = Math.Max(0, (light[i] - 60) / (most - 60))) > .25f)
                (first, last) = (Math.Min(first, i % width), Math.Max(last, i % width));
        int w = (int)Math.Ceiling((last - first + 1) * Across), h = (int)Math.Ceiling(rows * High);
        var mark = new float[w * h];
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++)
                mark[y * w + x] = Math.Min(1, 1.25f * Area((sx, sy) => sx >= 0 && sx < width && sy >= 0 && sy < rows ? light[sy * width + sx] : 0,
                    first + x / Across, rows - (h - y) / High, 1 / Across, 1 / High));
        return (mark, w, h);
    }

    static float[] Color(byte[] f, int x, int y)
    {
        int at = 16 + Pictures.Swizzle(f[1040 + Math.Clamp(y, 0, 292) * Wide + Math.Clamp(x, 0, Wide - 1)]) * 4;
        float a = Math.Min(1, f[at + 3] / 128f);
        return [f[at] * a, f[at + 1] * a, f[at + 2] * a, 255 * a];
    }

    static float[] Part(byte[] f, double x, double y, double w, double h) => [.. Enumerable.Range(0, 4).Select(c => Area((sx, sy) => Color(f, sx, sy)[c], x, y, w, h))];

    /// <summary>the mean of a rectangle</summary>
    static float Area(Func<int, int, float> at, double x, double y, double w, double h)
    {
        double sum = 0;
        for (int sy = (int)Math.Floor(y); sy < y + h; sy++)
            for (int sx = (int)Math.Floor(x); sx < x + w; sx++)
                sum += at(sx, sy) * (Math.Min(x + w, sx + 1) - Math.Max(x, sx)) * (Math.Min(y + h, sy + 1) - Math.Max(y, sy));
        return (float)(sum / w / h);
    }

    /// <summary>The 256 colors with their alpha: the widest group is halved until there are so many.</summary>
    static void Colors(float[] rgba, byte[] data)
    {
        var points = Enumerable.Range(0, Out * Down).GroupBy(i => (V(i, 0), V(i, 1), V(i, 2), V(i, 3)))
            .Select(g => (C: new[] { g.Key.Item1, g.Key.Item2, g.Key.Item3, g.Key.Item4 }, All: g.ToArray())).OrderBy(p => p.All[0]).ToArray();
        var groups = new List<(int[] C, int[] All)[]> { points };
        while (groups.Count < 256 && groups.Max(g => Spread(g).Error) > 0)
        {
            var g = groups.MaxBy(g => Spread(g).Error)!;
            int axis = Spread(g).Axis;
            double middle = g.Sum(p => (double)p.C[axis] * p.All.Length) / g.Sum(p => p.All.Length);
            groups.Remove(g);
            groups.Add([.. g.Where(p => p.C[axis] <= middle)]);
            groups.Add([.. g.Where(p => p.C[axis] > middle)]);
        }
        for (int n = 0; n < groups.Count; n++)
        {
            double count = groups[n].Sum(p => p.All.Length), alpha = Mean(3);
            int at = 16 + Pictures.Swizzle(n) * 4;
            for (int c = 0; c < 3; c++)
                data[at + c] = (byte)Math.Min(255, Math.Round(alpha > 0 ? Mean(c) * 255 / alpha : 0));
            data[at + 3] = (byte)Math.Round(alpha * 128 / 255);
            foreach (int i in groups[n].SelectMany(p => p.All))
                data[1040 + i / Out * Wide + i % Out] = (byte)n;

            double Mean(int c) => groups[n].Sum(p => (double)p.C[c] * p.All.Length) / count;
        }
        for (int y = 0; y < Down; y++)
            data.AsSpan(1040 + y * Wide + Out, Wide - Out).Fill(data[1040 + y * Wide + Out - 1]);

        int V(int i, int c) => (int)(rgba[i * 4 + c] + .5f);
        static (double Error, int Axis) Spread((int[] C, int[] All)[] g)
        {
            var best = (Error: 0.0, Axis: 0);
            double count = g.Sum(p => p.All.Length);
            for (int c = 0; c < 4; c++)
            {
                double mean = g.Sum(p => (double)p.C[c] * p.All.Length) / count, error = g.Sum(p => (p.C[c] - mean) * (p.C[c] - mean) * p.All.Length);
                if (error > best.Error)
                    best = (error, c);
            }
            return best;
        }
    }
}
