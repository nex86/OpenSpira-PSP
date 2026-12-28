using System.Text;
using OpenSpira.PS2;

namespace FfxPrep;

/// <summary>One line of what will lie on the memory stick. Size: when all is done. Write: the bytes of it that are written now. Before: the bytes that
/// its files take already. About: the movies' files get their exact size only when they are made.</summary>
sealed record Part(string Name, long Size, long Write, long Before, bool About = false);

/// <summary>The sizes of everything that was asked for, worked out before anything is written.</summary>
sealed class Plan
{
    public readonly List<Part> Parts = [];
    public string Disc = "";
    public long Free;
    public long Size => Parts.Sum(p => p.Size);
    public long Write => Parts.Sum(p => p.Write);
    public long More => Parts.Sum(p => p.Size - p.Before); // than now
    public bool About => Parts.Any(p => p.About);
    long aside; // the program's new files lie beside the present ones until all of them are there
    /// <summary>A file that takes the place of another is written before that one goes.</summary>
    public long Need => Math.Max(Math.Max(More, 0) + (Write > 0 ? 16L << 20 : 0), aside);
    public bool Fits => Free >= Need;

    public static string Text(long bytes) => bytes >= 1L << 30 ? (bytes / (double)(1L << 30)).ToString("F2", System.Globalization.CultureInfo.InvariantCulture) + " GB" : $"{(bytes + (1 << 20) - 1) >> 20} MB";
    static string Text(long bytes, bool about) => (about && bytes > 0 ? "~ " : "") + Text(bytes);

    /// <summary>The table for the window and the report; its columns need letters of one width.</summary>
    public string Table(string place)
    {
        var t = new StringBuilder($"{"",-22}{"final size",12}{"to be written",16}\r\n");
        foreach (var p in Parts)
            t.Append($"{p.Name,-22}{Text(p.Size, p.About),12}{Text(p.Write, p.About),16}\r\n");
        if (Parts.Count > 1)
            t.Append($"{"Together",-22}{Text(Size, About),12}{Text(Write, About),16}\r\n");
        t.Append($"Free on {place}: {Text(Free)} now, ").Append(Fits ? $"{(About ? "about " : "")}{Text(Math.Max(Free - More, 0))} afterwards" : $"which is not enough: {Text(Need - Free, About)} more needed");
        return t.ToString();
    }

    static long There(string folder, IEnumerable<string> names) => names.Select(n => new FileInfo(Path.Combine(folder, n))).Where(f => f.Exists).Sum(f => f.Length);

    public void Program(Bundle? b, string to)
    {
        if (b == null)
            return;
        aside = b.Needed(to);
        Parts.Add(new("OpenSpira", b.Files.Sum(f => f.Size), aside, There(to, b.Files.Select(f => f.Name))));
    }

    public void Game(string image, Destination to, HashSet<int> without)
    {
        string folder = Extract.Folder(to, Disc);
        var old = DiscIndex.Load(folder);
        var files = Extract.Layout(image, Disc, without).Files;

        foreach (bool movies in new[] { false, true })
        {
            var mine = files.Where(p => p.Name.StartsWith("MOVIE_") == movies).ToList();
            long before = Extract.Mine(folder, Disc).Where(f => Path.GetFileName(f).StartsWith("MOVIE_") == movies).Sum(f => new FileInfo(f).Length);
            long write = mine.Where(p => !(new FileInfo(Path.Combine(folder, p.Name)) is { Exists: true } f && f.Length == p.Size && (old == null || old.Files.Exists(p.Same)))).Sum(p => p.Size);
            if (mine.Count > 0 || before > 0)
                Parts.Add(new(movies ? "Original PS2 movies" : "Game data", mine.Sum(p => p.Size), write, before));
        }
    }

    /// <summary>lengths: seconds of each movie. Those that are there with the same rates are taken as right; the preparation looks closer.</summary>
    public void Movies(string name, string set, Destination to, IEnumerable<(int Number, double Seconds)> lengths, Rates rates)
    {
        string folder = to.Movies(set);
        var index = MovieIndex.Load(folder, set);
        long size = 0, write = 0, before = 0;
        bool same = index.Encoder == rates.Encoder;

        foreach (var (number, seconds) in lengths)
        {
            var e = index.Movies.Find(e => e.Movie == number && e.Discs.Split(',').Any(Disc.StartsWith));
            long there = e != null && new FileInfo(Path.Combine(folder, e.File)) is { Exists: true } f && f.Length == e.Bytes ? e.Bytes : 0, will = there > 0 && same ? there : rates.Bytes(seconds);
            size += will;
            before += there;
            write += there > 0 && same ? 0 : will;
        }
        Parts.Add(new(name, size, write, before, write > 0));
    }
}
