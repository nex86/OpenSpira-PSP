namespace FfxPrep;

/// <summary>The folder OPENSPIRA of the PSP and what lies in it.</summary>
sealed class Destination(string root)
{
    public string Root { get; } = root;
    public string Gamedata => Folder(Root, "gamedata", out _);

    /// <summary>The folder with this name that is there, in whatever letters: versions before December 2026 wrote Gamedata, Config, Saves, Memorycards. Two are only
    /// possible where capitals make a difference: then the new name counts unless only the other one has something in it. other: the second one if both have.</summary>
    public static string Folder(string root, string name, out string? other)
    {
        string wanted = Path.Combine(root, name);
        var there = Folders(root).Where(f => Path.GetFileName(f).Equals(name, StringComparison.OrdinalIgnoreCase)).ToList();
        string? older = there.Find(f => Path.GetFileName(f) != name && Directory.EnumerateFileSystemEntries(f).Any()) ?? there.Find(f => Path.GetFileName(f) != name);

        other = null;
        if (older == null)
            return wanted;
        if (!there.Exists(f => Path.GetFileName(f) == name))
            return older;
        if (!Directory.EnumerateFileSystemEntries(older).Any())
            return wanted;
        if (!Directory.EnumerateFileSystemEntries(wanted).Any())
            return older;
        other = Path.GetFileName(older);
        return wanted;
    }

    /// <summary>SCES-50490 for SCES_504.90: the name of a disc's folders.</summary>
    public static string Serial(string disc) => disc.Replace(".", "").Replace('_', '-');

    /// <summary>The cameras of each disc, and below HD the converted movies: SHARED, with its index.txt.</summary>
    public string MoviesRoot => Path.Combine(Gamedata, "movies");
    public string HdRoot => Path.Combine(MoviesRoot, "HD");
    public string Movies(string place) => Path.Combine(HdRoot, place);

    /// <summary>Where versions before 0.1.9 put them: MOVIES\HD\SCES-50490, up to 0.1.5 MOVIES\HD.</summary>
    public string OldRoot => Path.Combine(Root, "MOVIES");
    public List<string> OldMovies(string disc) =>
        [.. Folders(Path.Combine(OldRoot, "HD")).OrderByDescending(f => Path.GetFileName(f).Equals(Serial(disc), StringComparison.OrdinalIgnoreCase)).ThenBy(f => f), Path.Combine(OldRoot, "HD")];

    /// <summary>A sentence about the disc's movies as MP4, which earlier versions made, or null. They are the user's: nothing here touches them.</summary>
    public string? Unused()
    {
        var there = new[] { Path.Combine(MoviesRoot, "PS2"), Path.Combine(OldRoot, "PS2") }.Where(Directory.Exists)
            .Select(f => (Folder: f, Files: Directory.GetFiles(f, "*", SearchOption.AllDirectories))).Where(f => f.Files.Any(n => n.EndsWith(".mp4", StringComparison.OrdinalIgnoreCase))).ToList();
        return there.Count == 0 ? null
            : $"The PS2 movies converted to MP4 in {string.Join(" and ", there.Select(f => f.Folder))} ({Plan.Text(there.Sum(f => f.Files.Sum(n => new FileInfo(n).Length)))}) are not used by OpenSpira any more and can be deleted by hand.";
    }

    const string Own = "OPENSPIRA";

    /// <summary>PSP\GAME of a memory stick, when the stick, its folder PSP or that folder itself was chosen.</summary>
    static string? GameFolder(string p)
    {
        string name = Path.GetFileName(p), above = Path.GetFileName(Path.GetDirectoryName(p) ?? "");

        if (name.Equals("GAME", StringComparison.OrdinalIgnoreCase) && above.Equals("PSP", StringComparison.OrdinalIgnoreCase))
            return p;
        if (name.Equals("PSP", StringComparison.OrdinalIgnoreCase) && Directory.Exists(Path.Combine(p, "GAME")))
            return Path.Combine(p, "GAME");
        return Directory.Exists(Path.Combine(p, "PSP", "GAME")) ? Path.Combine(p, "PSP", "GAME") : null;
    }

    static string Full(string chosen) => Path.TrimEndingDirectorySeparator(Path.GetFullPath(chosen));

    static bool IsOurs(string p) => File.Exists(Path.Combine(p, "OpenSpira.prx")) || File.Exists(Path.Combine(p, "data", "overlays.bin")) || File.Exists(Path.Combine(p, "OVERLAYS.BIN")) ||
        Directory.Exists(Path.Combine(p, "gamedata"));

    static string[] Folders(string p)
    {
        try { return Directory.GetDirectories(p); }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException) { return []; }
    }

    static readonly string[] Programs = ["EBOOT.PBP", "PARAM.PBP", "PBOOT.PBP"];

    /// <summary>The categories on the memory stick, as the plugin Game Categories Lite finds them (PSP\GAME\category\program): folders of PSP\GAME that hold
    /// no program themselves and have folders inside. An empty folder counts, too: it is a new category, which the plugin shows when something is in it.</summary>
    public static List<string> Categories(string chosen)
    {
        if (GameFolder(Full(chosen)) is not { } game)
            return [];
        return [.. Folders(game).Where(f => !Path.GetFileName(f).StartsWith('.') && !Path.GetFileName(f).Equals(Own, StringComparison.OrdinalIgnoreCase) && !IsOurs(f) &&
            !Programs.Any(p => File.Exists(Path.Combine(f, p))) && (Folders(f).Length > 0 || !Directory.EnumerateFileSystemEntries(f).Any())).Select(f => Path.GetFileName(f)!).Order()];
    }

    /// <summary>True when the choice is a memory stick, on which a category can be chosen.</summary>
    public static bool IsStick(string chosen) => GameFolder(Full(chosen)) != null;

    /// <summary>The category in which OpenSpira lies, "" = right in PSP\GAME, null = it is not there.</summary>
    public static string? Present(string chosen)
    {
        if (GameFolder(Full(chosen)) is not { } game)
            return null;
        return new[] { "" }.Concat(Categories(chosen)).FirstOrDefault(c => IsOurs(Path.Combine(game, c, Own)));
    }

    /// <summary>A sentence when this choice would make a second copy.</summary>
    public static string? Second(string chosen, string to) =>
        Present(chosen) is { } there && Resolve(chosen, there) is var old && !old.Equals(to, StringComparison.OrdinalIgnoreCase)
            ? $"OpenSpira is on this memory stick already, in {old}. This makes a second copy, without its saves and settings." : null;

    /// <summary>What a chosen folder means: the folder OPENSPIRA itself, the memory stick (or its folder PSP or PSP\GAME), or a folder that gets one. category:
    /// "" = right in PSP\GAME, null = where OpenSpira lies already.</summary>
    public static string Resolve(string chosen, string? category = null)
    {
        string p = Full(chosen);

        if (Path.GetFileName(p).Equals(Own, StringComparison.OrdinalIgnoreCase) || IsOurs(p))
            return p;
        if (GameFolder(p) is not { } game)
            return Path.Combine(p, Own);
        category = (category ?? Present(chosen) ?? "").Trim();
        if (category != "" && (category.IndexOfAny(Path.GetInvalidFileNameChars()) >= 0 || category[0] == '.' || category[^1] == '.' || category.Any(c => c > 126) && !Directory.Exists(Path.Combine(game, category))))
            throw new ArgumentException("This name cannot be used for a category: it may have letters without accents, digits, spaces and signs like - and _ only.");
        if (System.Text.Encoding.UTF8.GetByteCount(category) > 51)
            throw new ArgumentException("This name of a category cannot be used: it may have 51 letters at most."); // what the plugin can show
        if (category != "" && Programs.Any(p => File.Exists(Path.Combine(game, category, p))))
            throw new ArgumentException($"PSP\\GAME\\{category} holds a program and cannot be a category.");
        return Path.Combine(game, category, Own);
    }

    /// <summary>The discs that are there, e.g. SCES_504.90.</summary>
    public List<string> Discs() => !Directory.Exists(Gamedata) ? [] : [.. Directory.GetDirectories(Gamedata).Select(DiscIndex.Load).OfType<DiscIndex>().Select(d => d.Disc)];

    public static long? FreeForTest;

    public static long Free(string path)
    {
        if (FreeForTest is { } wanted)
            return wanted;
        string? at = Path.GetFullPath(path);
        while (at != null && !Directory.Exists(at))
            at = Path.GetDirectoryName(at);
        return at != null && GetDiskFreeSpaceEx(at, out long free, out _, out _) ? free : 0; /* also for folders on a network */
    }

    [System.Runtime.InteropServices.DllImport("kernel32.dll", CharSet = System.Runtime.InteropServices.CharSet.Unicode, EntryPoint = "GetDiskFreeSpaceExW")]
    [return: System.Runtime.InteropServices.MarshalAs(System.Runtime.InteropServices.UnmanagedType.Bool)]
    static extern bool GetDiskFreeSpaceEx(string folder, out long free, out long total, out long totalFree);
}
