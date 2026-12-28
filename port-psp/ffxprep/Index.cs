using System.Globalization;
using System.Text;

namespace FfxPrep;

/// <summary>One movie in MOVIES/PS2 or MOVIES/HD. Discs: starts of the disc names that it belongs to ("SCES_504.90", "SCES"). Delay: samples of its sound
/// before the first one to be heard. Cue: milliseconds by which it is later than the disc's movie. Source: start of the source's SHA-256.</summary>
sealed record Entry(int Movie, string Discs, string File, long Bytes, uint Crc, int Pictures, int RateNumber, int RateScale, int Sound, int Delay, int Cue, string Source);

/// <summary>index.txt of a set, read by port-psp/src/movie_file.c. A last line with the CRC-32 of the text before it tells that it is complete.</summary>
sealed class MovieIndex(string set)
{
    public const string FileName = "index.txt";
    const string First = "OPENSPIRA-MOVIES 1";
    public string Set { get; } = set;
    public string Encoder = "";
    public List<Entry> Movies = [];

    public static MovieIndex Load(string folder, string set)
    {
        foreach (string name in new[] { FileName, FileName + ".new", FileName + ".old" })
            if (File.Exists(Path.Combine(folder, name)) && Parse(File.ReadAllText(Path.Combine(folder, name)), set) is { } index)
                return index;
        return new MovieIndex(set);
    }

    static MovieIndex? Parse(string text, string set)
    {
        int end = text.LastIndexOf("\nend ", StringComparison.Ordinal) + 1;
        var index = new MovieIndex(set);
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
        var t = new StringBuilder($"{First}\nset {Set}\nencoder {Encoder}\n");
        foreach (var e in Movies.OrderBy(e => e.Movie).ThenBy(e => e.Discs, StringComparer.Ordinal))
            t.Append(CultureInfo.InvariantCulture, $"movie {e.Movie} {e.Discs} {e.File} {e.Bytes} {e.Crc:x8} {e.Pictures} {e.RateNumber} {e.RateScale} {e.Sound} {e.Delay} {e.Cue} {e.Source}\n");
        string crc = Crc32.Of(Encoding.ASCII.GetBytes(t.ToString())).ToString("x8");
        t.Append("end ").Append(crc).Append('\n');
        Files.Replace(Path.Combine(folder, FileName), Encoding.ASCII.GetBytes(t.ToString()));
    }
}
