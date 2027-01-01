using System.Globalization;
using System.Text;

namespace FfxPrep;

/// <summary>One movie in gamedata/movies. Discs: starts of the names of all discs that it is for ("SCES,SLUS,SLPS_250.88"). Delay: samples of its sound before
/// the first one to be heard. Cue: milliseconds by which it is later than the disc's movie. Source: start of the source's SHA-256, Old = made with other rates.</summary>
sealed record Entry(int Movie, string Discs, string File, long Bytes, uint Crc, int Pictures, int RateNumber, int RateScale, int Sound, int Delay, int Cue, string Source)
{
    public bool Of(string disc) => Discs.Split(',').Any(disc.StartsWith);
    public const string Old = "old";
    public bool In(string folder) => new FileInfo(Path.Combine(folder, File)) is { Exists: true } f && f.Length == Bytes;
}

/// <summary>Which folder a movie belongs to. The remaster's movies fit all four discs, whose own ones show the same at the same time (HdTiming): these discs share one
/// file of each. A disc that was not compared has a folder of its own.</summary>
static class Places
{
    public const string Shared = "SHARED";
    const string All = "SCES,SLUS,SLPS_250.88";

    static bool Together(string disc) => All.Split(',').Any(disc.StartsWith);

    public static string For(string disc) => Together(disc) ? Shared : Destination.Serial(disc);
    public static string Discs(string disc) => Together(disc) ? All : disc;
    /// <summary>True when the disc can use this movie.</summary>
    public static bool Fits(Entry e, string disc) => e.Of(disc) || Together(e.Discs.Split(',')[0]) && Together(disc);
}

/// <summary>index.txt of a folder, read by port-psp/src/movie_file.c. A last line with the CRC-32 of the text before it tells that it is complete.</summary>
sealed class MovieIndex
{
    public const string FileName = "index.txt";
    const string First = "OPENSPIRA-MOVIES 1";
    public string Encoder = "";
    public List<Entry> Movies = [];

    public static MovieIndex Load(string folder)
    {
        foreach (string name in new[] { FileName, FileName + ".new", FileName + ".old" })
            if (File.Exists(Path.Combine(folder, name)) && Parse(File.ReadAllText(Path.Combine(folder, name))) is { } index)
                return index;
        return new MovieIndex();
    }

    /// <summary>A movie on the memory stick, and the rates of its index.</summary>
    public sealed record Found(Entry Entry, string Folder, string Encoder);

    /// <summary>The movies of a disc that are there, also those that Collect has not yet put into the new folders.</summary>
    public static List<Found> Present(Destination to, string disc)
    {
        var list = new List<Found>();
        foreach (string folder in to.OldMovies(disc).Prepend(to.Movies(Places.For(disc))))
        {
            var index = Load(folder);
            foreach (var e in index.Movies)
                if (Places.Fits(e, disc) && e.In(folder) && !list.Exists(f => f.Entry.Movie == e.Movie))
                    list.Add(new(e, folder, index.Encoder));
        }
        return list;
    }

    /// <summary>Movies that were converted with other rates than these stay until they are converted again.</summary>
    public void Use(string encoder)
    {
        if (Encoder != encoder)
            Movies = [.. Movies.Select(e => e with { Source = Entry.Old })];
        Encoder = encoder;
    }

    /// <summary>Brings the movies of versions before 0.1.9, which had a folder for each disc, into the new folders. What is there for several discs is kept once: that
    /// of this disc, otherwise that with the higher rate. Goes on where it was stopped: a folder's old index goes last.</summary>
    public static void Collect(Destination to, string disc, Job job)
    {
        if (!Directory.Exists(to.OldRoot))
            return;
        var old = to.OldMovies(disc).Select(f => (Folder: f, Index: Load(f), First: Path.GetFileName(f) == Destination.Serial(disc))).Where(o => Directory.Exists(o.Folder)).ToList();
        var all = new Dictionary<string, MovieIndex>();
        int moved = 0;
        long saved = 0;

        try
        {
            foreach (var (from, index, _) in old.OrderByDescending(o => o.First).ThenByDescending(o => Rates.Of(o.Index.Encoder)?.Video ?? 0).ThenByDescending(o => o.Index.Movies.Count))
            {
                foreach (var e in index.Movies)
                {
                    string place = Places.For(e.Discs.Split(',')[0]), folder = to.Movies(place);

                    job.Stop.ThrowIfCancellationRequested();
                    if (!all.TryGetValue(place, out var into))
                        all[place] = into = Load(folder);
                    if (into.Movies.Exists(m => m.Movie == e.Movie && m.In(folder)))
                    {
                        if (e.In(from))
                            saved += e.Bytes;
                        continue;
                    }
                    if (e.In(from))
                    {
                        Directory.CreateDirectory(folder);
                        File.Move(Path.Combine(from, e.File), Path.Combine(folder, e.File), true);
                    }
                    else if (!e.In(folder)) // it is, when this was stopped before the new index was written
                        continue;
                    if (into.Movies.Count == 0)
                        into.Encoder = index.Encoder;
                    into.Movies.RemoveAll(m => m.Movie == e.Movie);
                    into.Movies.Add(e with { Discs = Places.Discs(e.Discs), Source = into.Encoder == index.Encoder ? e.Source : Entry.Old });
                    moved++;
                }
            }
        }
        finally
        {
            foreach (var (place, index) in all)
                if (index.Movies.Count > 0)
                    index.Save(to.Movies(place));
        }
        foreach (string from in old.Where(o => o.Index.Movies.Count > 0 || !Directory.EnumerateFiles(o.Folder).Any()).Select(o => o.Folder)) // without its index nobody knows its files
        {
            foreach (string f in Directory.GetFiles(from, "???-????????.mp4*").Concat(Directory.GetFiles(from, "???-????????.pmf*")).Concat(Directory.GetFiles(from, FileName + "*")))
                Files.Try(() => File.Delete(f));
            Files.Try(() => Directory.Delete(from)); // only when nothing else is in it
        }
        if (moved > 0 || saved > 0)
            job.Log($"HD movies: {moved} moved into {to.HdRoot}, for all discs together{(saved > 0 ? $"; {Plan.Text(saved)} less, because several discs had the same ones" : "")}.");
        foreach (string f in Directory.GetFiles(to.OldRoot, "*.CAM"))
        {
            Directory.CreateDirectory(to.MoviesRoot);
            File.Move(f, Path.Combine(to.MoviesRoot, Path.GetFileName(f)), true);
        }
        Files.Try(() => Directory.Delete(to.OldRoot));
    }

    static MovieIndex? Parse(string text)
    {
        int end = text.LastIndexOf("\nend ", StringComparison.Ordinal) + 1;
        var index = new MovieIndex();
        if (end == 0 || !text.StartsWith(First + "\n", StringComparison.Ordinal) || text[(end + 4)..].TrimEnd() != Crc32.Of(Encoding.ASCII.GetBytes(text[..end])).ToString("x8"))
            return null;
        foreach (string[] w in text[..end].Split('\n').Skip(1).Select(l => l.Split(' ')))
            if (w[0] == "encoder")
                index.Encoder = string.Join(' ', w.Skip(1));
            else if (w[0] == "movie" && w.Length == 13)
                index.Movies.Add(new Entry(int.Parse(w[1]), w[2], w[3], long.Parse(w[4]), Convert.ToUInt32(w[5], 16), int.Parse(w[6]), int.Parse(w[7]),
                    int.Parse(w[8]), int.Parse(w[9]), int.Parse(w[10]), int.Parse(w[11], CultureInfo.InvariantCulture), w[12]));
        return index;
    }

    public void Save(string folder)
    {
        var t = new StringBuilder($"{First}\nset HD\nencoder {Encoder}\n");
        foreach (var e in Movies.OrderBy(e => e.Movie).ThenBy(e => e.Discs, StringComparer.Ordinal))
            t.Append(CultureInfo.InvariantCulture, $"movie {e.Movie} {e.Discs} {e.File} {e.Bytes} {e.Crc:x8} {e.Pictures} {e.RateNumber} {e.RateScale} {e.Sound} {e.Delay} {e.Cue} {e.Source}\n");
        string crc = Crc32.Of(Encoding.ASCII.GetBytes(t.ToString())).ToString("x8");
        t.Append("end ").Append(crc).Append('\n');
        Files.Replace(Path.Combine(folder, FileName), Encoding.ASCII.GetBytes(t.ToString()));
    }
}
