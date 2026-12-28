using System.Text.RegularExpressions;

namespace FfxPrep;

/// <summary>Kilobits a second of the converted movies. PSP games have about 1000 for the picture with peaks up to 2000; more looks better and costs space and
/// the decoder's time.</summary>
sealed partial record Rates(int Video, int Sound)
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

    /// <summary>What index.txt says about the files; other words there = the movies are converted again.</summary>
    public string Encoder => $"ffmpeg-{Tools.Version} libx264 slow main 2.1 {Video}k/{Peak}k refs 2 aac {Sound}k format 2";

    /// <summary>Bytes of so many seconds of film, some more than expected.</summary>
    public long Bytes(double seconds) => (long)(seconds * (Video + Sound + 7) * 125 * 1.03);

    public Rates Checked() => Video is >= LeastVideo and <= MostVideo && Sound is >= LeastSound and <= MostSound ? this
        : throw new InvalidDataException($"The rates can be {LeastVideo} to {MostVideo} kbit/s for video and {LeastSound} to {MostSound} for audio.");

    /// <summary>Those of the movies that are in the folder already, so that an update does not convert them all again.</summary>
    public static Rates? Present(Destination to)
    {
        foreach (string set in new[] { "PS2", "HD" })
            if (MovieIndex.Load(to.Movies(set), set) is { Movies.Count: > 0 } index && InEncoder().Match(index.Encoder) is { Success: true } m)
                return new Rates(int.Parse(m.Groups[1].Value), int.Parse(m.Groups[2].Value));
        return null;
    }

    [GeneratedRegex(@" (\d{1,5})k/\d+k .* aac (\d{1,4})k ")]
    private static partial Regex InEncoder();

    public override string ToString() => $"{Video} kbit/s video, {Sound} kbit/s audio";
}
