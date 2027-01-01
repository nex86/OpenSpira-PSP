using System.Text.RegularExpressions;

namespace FfxPrep;

/// <summary>Kilobits a second of the converted movies. PSP games have about 1000 for the picture with peaks up to 2000; more looks better and costs space and
/// the decoder's time.</summary>
sealed partial record Rates(int Video, int Sound, bool Pmf = false)
{
    public static readonly Rates Default = new(1500, 192);

    /// <summary>To choose from in the window; the first is what PSP games usually have.</summary>
    public static readonly (string Name, Rates Rates)[] Presets =
    [
        ("Small, as in PSP games", new(1000, 128)), ("Standard", Default), ("High", new(2000, 192)), ("Very high", new(2500, 256)), ("Maximum", new(MostVideo, MostSound)),
    ];

    public const int LeastVideo = 300, MostVideo = 4000, LeastSound = 64, MostSound = 320; // 4000: all that H.264 level 2.1 allows

    /// <summary>The most in a second: twice the average up to 3000.</summary>
    public int Peak => Math.Max(Video, Math.Min(Video * 2, 3000));

    static readonly int[] At3Rates = [64, 96, 128, 160, 192, 256]; // at3tool has more, but with them a frame does not fit into a pack of a PMF

    /// <summary>The sound's real rate in a PMF: the next that at3tool has.</summary>
    public int At3 => At3Rates.MinBy(r => Math.Abs(r - Sound));
    public string Format => Pmf ? "PMF" : "MP4";

    /// <summary>What index.txt says about the files; other words there = the movies are converted again.</summary>
    public string Encoder => $"ffmpeg-{Tools.Version} libx264 slow main 2.1 {Video}k/{Peak}k refs 2 {(Pmf ? $"at3+ {At3}k pmf 1" : $"aac {Sound}k format 2")}";

    /// <summary>Bytes of so many seconds of film, some more than expected.</summary>
    public long Bytes(double seconds) => (long)(seconds * (Pmf ? (Video + At3) * 1.02 + 250 : Video + Sound + 7) * 125 * 1.03); // in a PMF each picture begins a pack

    public Rates Checked() => Video is >= LeastVideo and <= MostVideo && Sound is >= LeastSound and <= MostSound ? this
        : throw new InvalidDataException($"The rates can be {LeastVideo} to {MostVideo} kbit/s for video and {LeastSound} to {MostSound} for audio.");

    /// <summary>Those of the movies that are in the folder already, so that an update does not convert them all again. All discs share them.</summary>
    public static Rates? Present(Destination to, string disc = "") =>
        to.OldMovies(disc).Prepend(to.Movies(Places.For(disc))).Prepend(to.Movies(Places.Shared))
            .Select(MovieIndex.Load).Where(i => i.Movies.Count > 0).Select(i => Of(i.Encoder)).FirstOrDefault(r => r != null);

    /// <summary>Those that an index names.</summary>
    public static Rates? Of(string encoder) => InEncoder().Match(encoder) is { Success: true } m ? new Rates(int.Parse(m.Groups[1].Value), int.Parse(m.Groups[3].Value), m.Groups[2].Value != "aac") : null;

    [GeneratedRegex(@" (\d{1,5})k/\d+k .* (aac|at3\+) (\d{1,4})k ")]
    private static partial Regex InEncoder();

    public override string ToString() => $"{Format}, {Video} kbit/s video, {(Pmf ? At3 : Sound)} kbit/s audio";
}
