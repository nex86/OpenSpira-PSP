using System.Globalization;
using System.Security.Cryptography;
using System.Text;
using System.Text.RegularExpressions;

namespace FfxPrep;

/// <summary>The program that comes with this tool: the folder OPENSPIRA next to ffxprep.exe, made by tools/package.py. Its VERSION.TXT:
/// "OPENSPIRA-PSP 2", version, build (UTC, yyyyMMddHHmm), commit, for each file a line "file" (name, bytes, SHA-256), in the end the CRC-32 of the text
/// before. The names may have a folder, as modules/crash.prx; the lists of versions before December 2026, "OPENSPIRA-PSP 1", had none. Each run brings it to the memory stick, where settings, saves and game data stay as they are.</summary>
sealed class Bundle
{
    public const string FileName = "VERSION.TXT";
    const string First = "OPENSPIRA-PSP ";
    public static string? Place; // the tests and the option --program take exactly this one
    public string Folder = "", Version = "", Commit = "", Text = "";
    public long Build;
    public List<(string Name, long Size, string Sha)> Files = [];

    /// <summary>"0.1.0 of 2026-12-25"</summary>
    public string Name => $"{Version} of {DateTime.ParseExact(Build.ToString(), "yyyyMMddHHmm", CultureInfo.InvariantCulture):yyyy-MM-dd HH:mm}";

    /// <summary>The newest one: next to this program, or in another release that was unpacked beside this one (OpenSpira-PSP-...; Windows puts it into one
    /// more folder with the same name).</summary>
    public static Bundle? Latest()
    {
        const string own = "OPENSPIRA", release = "OpenSpira-PSP-";
        if (Place != null)
            return Load(Place);
        string here = Path.TrimEndingDirectorySeparator(AppContext.BaseDirectory);
        List<string> places = [Path.Combine(here, own)];
        string? beside = Path.GetDirectoryName(here);
        if (Path.GetFileName(beside)?.StartsWith(release, StringComparison.OrdinalIgnoreCase) == true)
            beside = Path.GetDirectoryName(beside);
        FfxPrep.Files.Try(() =>
        {
            if (beside != null && Path.GetFileName(here).StartsWith(release, StringComparison.OrdinalIgnoreCase))
                foreach (string d in Directory.GetDirectories(beside, release + "*"))
                    places.AddRange([Path.Combine(d, own), Path.Combine(d, Path.GetFileName(d), own)]);
        });
        return places.Select(Load).OfType<Bundle>().MaxBy(b => b.Build); // the first of the same age: its own
    }

    /// <summary>The folders of a release besides the program's own. What lies elsewhere belongs to the player.</summary>
    static readonly string[] Folders = ["modules", "data", "tools"];
    static readonly string[] Players = ["config", "logs", "gamedata", "memorycards", "saves"];

    static readonly Regex Plain = new(@"^[A-Za-z0-9_][A-Za-z0-9_.-]{0,59}$"), Reserved = new(@"^(con|prn|aux|nul|com\d|lpt\d)(\.|$)|\.(tmp|old|new)$|\.$", RegexOptions.IgnoreCase),
        Checksum = new("^[0-9a-f]{64}$");

    /// <summary>True for a file that a release may have: a name, since the list's version 2 also in one of its folders. Nothing leads out of them or to the
    /// player's things.</summary>
    static bool Allowed(string name, bool folders)
    {
        string[] p = name.Split('/');
        string file = p[^1];

        return p.Length <= (folders ? 2 : 1) && (p.Length == 1 || Folders.Contains(p[0])) && Plain.IsMatch(file) && !Reserved.IsMatch(file) &&
            (p.Length == 2 || !Folders.Concat(Players).Append("MOVIES").Append(FileName).Contains(file, StringComparer.OrdinalIgnoreCase));
    }

    public static Bundle? Load(string folder)
    {
        string path = Path.Combine(folder, FileName);
        try
        {
            string text = File.Exists(path) ? File.ReadAllText(path) : "";
            int end = text.LastIndexOf("\nend ", StringComparison.Ordinal) + 1;
            bool folders = text.StartsWith(First + "2\n", StringComparison.Ordinal);
            if (end == 0 || !folders && !text.StartsWith(First + "1\n", StringComparison.Ordinal) || text[(end + 4)..].TrimEnd() != Crc32.Of(Encoding.ASCII.GetBytes(text[..end])).ToString("x8"))
                return null;
            var b = new Bundle { Folder = folder, Text = text };
            var names = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
            foreach (string[] w in text[..end].Split('\n').Skip(1).Select(l => l.Split(' ')))
                switch (w[0])
                {
                    case "version": b.Version = w[1]; break;
                    case "build": b.Build = long.Parse(w[1]); break;
                    case "commit": b.Commit = w[1]; break;
                    case "file" when Allowed(w[1], folders) && names.Add(w[1]) && long.TryParse(w[2], out long size) && size is >= 0 and < 1L << 31 && Checksum.IsMatch(w[3]): b.Files.Add((w[1], size, w[3])); break;
                    case "file": return null;
                }
            _ = b.Name; // a wrong date is found here
            return b.Files.Count > 0 ? b : null;
        }
        catch (Exception e) when (e is IOException or FormatException or IndexOutOfRangeException or OverflowException or UnauthorizedAccessException) { return null; }
    }

    static bool Is(string path, long size, string sha)
    {
        if (!File.Exists(path) || new FileInfo(path).Length != size)
            return false;
        using var f = File.OpenRead(path);
        return Convert.ToHexStringLower(SHA256.HashData(f)) == sha;
    }

    static bool Same(string a, string b) => string.Equals(Path.TrimEndingDirectorySeparator(Path.GetFullPath(a)), Path.TrimEndingDirectorySeparator(Path.GetFullPath(b)), StringComparison.OrdinalIgnoreCase);

    static string At(string folder, string name) => Path.Combine([folder, .. name.Split('/')]);

    /// <summary>What an update writes: all that is not there or, going by the list there, another version. The present files stay until the new ones are complete.</summary>
    public long Needed(string to)
    {
        if (Same(Folder, to))
            return 0;
        var there = Load(to);
        return Files.Where(f => !(new FileInfo(At(to, f.Name)) is { Exists: true } i && i.Length == f.Size &&
            (there == null || there.Files.Exists(t => t.Name.Equals(f.Name, StringComparison.OrdinalIgnoreCase) && t.Sha == f.Sha)))).Sum(f => f.Size);
    }

    /// <summary>First everything new is written beside its place and compared. Then the names change, what starts the others last, and the list after all of
    /// them. If that fails, the version before is put back. An older version goes on working until OpenSpira.prx has its new name: before, nothing that it
    /// uses has changed, or it says that data/overlays.bin belongs to another build.</summary>
    public void Copy(string to, Job job)
    {
        var there = Load(to);

        if (Files.Find(f => !Is(At(Folder, f.Name), f.Size, f.Sha)) is { Name: not null } wrong)
            throw new IOException($"{At(Folder, wrong.Name)} is missing or damaged. Unpack OpenSpira's archive again, with all its folders.");
        if (Same(Folder, to))
        {
            job.Log($"OpenSpira {Name} is in this folder already.");
            return;
        }
        if (there != null && there.Build > Build)
        {
            job.Log($"OpenSpira {there.Name} is there, which is newer than the {Name} that came with this program. It stays.");
            return;
        }
        job.Say("Copying OpenSpira");
        Directory.CreateDirectory(to);
        foreach (string folder in Players)
        {
            Directory.CreateDirectory(Destination.Folder(to, folder, out string? other));
            if (other != null)
                job.Log($"Note: {to} has two folders with the name {folder}, and both have something in them. {folder} is used, and {other} stays as it is.");
        }
        foreach (var f in Files)
            FfxPrep.Files.Try(() => File.Delete(At(to, f.Name) + ".tmp")); // of a run that was broken off
        var fresh = Files.Where(f => !Is(At(to, f.Name), f.Size, f.Sha)).OrderBy(f => f.Name == "EBOOT.PBP" ? 2 : f.Name == "OpenSpira.prx" ? 1 : 0).ToList();
        if (Destination.Free(to) < fresh.Sum(f => f.Size))
            throw new IOException($"Not enough space for OpenSpira: {Plan.Text(fresh.Sum(f => f.Size))} are needed. Nothing was changed.");
        var moved = new List<(string Path, bool Had)>();
        string list = Path.Combine(to, FileName);
        try
        {
            foreach (var f in fresh)
            {
                string path = At(to, f.Name), temp = path + ".tmp";
                job.Stop.ThrowIfCancellationRequested();
                Directory.CreateDirectory(Path.GetDirectoryName(path)!);
                File.Copy(At(Folder, f.Name), temp, true);
                File.SetAttributes(temp, FileAttributes.Normal);
                using (var flush = new FileStream(temp, FileMode.Open, FileAccess.ReadWrite))
                    flush.Flush(true);
                if (!Is(temp, f.Size, f.Sha))
                    throw new IOException($"{f.Name} is not the same after writing. Check the memory stick.");
            }
            job.Stop.ThrowIfCancellationRequested();
            foreach (var f in fresh)
            {
                string path = At(to, f.Name);
                bool had = File.Exists(path);
                if (had)
                    File.Move(path, path + ".old", true);
                moved.Add((path, had));
                File.Move(path + ".tmp", path);
            }
            if (there?.Text != Text)
                FfxPrep.Files.Replace(list, Encoding.ASCII.GetBytes(Text));
        }
        catch
        {
            foreach (var (path, had) in Enumerable.Reverse(moved))
                FfxPrep.Files.Try(() =>
                {
                    if (had)
                        File.Move(path + ".old", path, true);
                    else
                        File.Delete(path);
                });
            if (!File.Exists(list) && File.Exists(list + ".old"))
                FfxPrep.Files.Try(() => File.Move(list + ".old", list));
            foreach (var f in fresh)
                FfxPrep.Files.Try(() => File.Delete(At(to, f.Name) + ".tmp"));
            if (moved.Count > 0)
                job.Log("The update did not work. The version before is in its place again.");
            throw;
        }
        foreach (var (path, had) in moved)
            if (had)
                FfxPrep.Files.Try(() => File.Delete(path + ".old"));
        Tidy(to, there, job);
        job.Log(fresh.Count == 0 ? $"OpenSpira {Name} is there already." : $"OpenSpira {Name}: {fresh.Count} files copied{(there != null && there.Build != Build ? $", in the place of {there.Name}" : "")}.");
    }

    /// <summary>What the version before had and this one has not goes away, if it is still the file of that version. Nothing else is deleted.</summary>
    void Tidy(string to, Bundle? there, Job job)
    {
        var stay = new List<string>();

        foreach (var old in there?.Files ?? [])
        {
            string path = At(to, old.Name);
            FfxPrep.Files.Try(() =>
            {
                if (Is(path + ".old", old.Size, old.Sha)) // of an update that was broken off
                    File.Delete(path + ".old");
                if (Files.Exists(f => f.Name.Equals(old.Name, StringComparison.OrdinalIgnoreCase)) || !File.Exists(path))
                    return;
                if (Is(path, old.Size, old.Sha))
                    File.Delete(path);
                else
                    stay.Add(old.Name);
            });
        }
        if (stay.Count > 0)
            job.Log($"Not used any more, but changed since they were installed, so they stay: {string.Join(", ", stay)}. They can be deleted.");
    }
}
