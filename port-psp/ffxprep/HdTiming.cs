namespace FfxPrep;

/// <summary>The remaster's movies (list "us") compared with those of the PAL discs and of International by their pictures and sound: whether they run in
/// step from the first to the last picture, how many milliseconds the remaster's is later, and its number of pictures. Only those are used.
/// The sound is the same to 0.1 ms from the beginning to the end in all 52; where the search for a picture found several places (slow scenes), pairs of
/// pictures were compared by eye. In each of them the same recording of the sound begins 24.3 ms later; the conversion leaves these out.</summary>
static class HdTiming
{
    /// <summary>All movies together.</summary>
    public static double Seconds => Known.Values.Sum(k => k.Pictures) / 30.0;
    public const string SoundBefore = "0.02433"; // seconds

    /// <summary>Those that can take the place of this disc's own.</summary>
    public static Dictionary<int, (bool Same, int Cue, int Pictures)> For(string disc) =>
        disc.StartsWith("SCES") || disc.StartsWith("SLUS") || disc == "SLPS_250.88" ? Known.Where(k => k.Value.Same).ToDictionary() : [];

    public static readonly Dictionary<int, (bool Same, int Cue, int Pictures)> Known = new()
    {
        [0] = (true, 0, 4750), [2] = (true, 0, 336), [4] = (true, 0, 1350), [6] = (true, 0, 1404), [8] = (true, 0, 616),
        [10] = (true, 0, 418), [12] = (true, 0, 180), [14] = (true, 0, 150), [16] = (true, 0, 1073), [18] = (true, 0, 385),
        [20] = (true, 0, 2675), [22] = (true, 0, 3450), [24] = (true, 0, 987), [26] = (true, 0, 990), [28] = (true, 0, 885),
        [30] = (true, 0, 1575), [32] = (true, 0, 1455), [34] = (true, 0, 540), [36] = (true, 0, 1725), [38] = (true, 0, 300),
        [40] = (true, 0, 186), [42] = (true, 0, 533), [44] = (true, 0, 2331), [46] = (true, 0, 1375), [48] = (true, 0, 450),
        [50] = (true, 0, 300), [52] = (true, 0, 890), [54] = (true, 0, 715), [56] = (true, 0, 1096), [58] = (true, 0, 2660),
        [60] = (true, 0, 1470), [62] = (true, 0, 1485), [64] = (true, 0, 855), [66] = (true, 0, 3975), [68] = (true, 0, 807),
        [70] = (true, 0, 1033), [72] = (true, 0, 390), [74] = (true, 0, 1285), [76] = (true, 0, 209), [78] = (true, 0, 270),
        [80] = (true, 0, 387), [82] = (true, 0, 335), [84] = (true, 0, 1725), [86] = (true, 0, 1050), [88] = (true, 0, 240),
        [90] = (true, 0, 2253), [92] = (true, 0, 240), [94] = (true, 0, 24828), [96] = (true, 0, 1208), [98] = (true, 0, 675),
        [100] = (true, 0, 495), [102] = (true, 0, 1165),
    };
}
