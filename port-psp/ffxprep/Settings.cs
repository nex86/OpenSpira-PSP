using System.Text;
using System.Text.Encodings.Web;
using System.Text.Json;

namespace FfxPrep;

/// <summary>What the window remembers, in preptool.json next to this program. A copy lies in %APPDATA%\OpenSpira PSP: the next version, which is unpacked
/// into a folder of its own, begins with it, and so does a program in a folder that cannot be written. The file that was written last counts.
/// The command line neither reads nor writes it; the debug monitor has its own file, which tools/psp_debug.py reads, too.</summary>
sealed record Settings
{
    public string Iso { get; init; } = "";
    public string Target { get; init; } = "";       // the memory stick or folder as it was chosen
    public string? Category { get; init; }          // of the plugin Game Categories Lite; null: none
    public string Vbf { get; init; } = "";
    public bool GameData { get; init; } = true;
    public bool EveryByte { get; init; }
    public bool PspGraphics { get; init; } = true;
    public bool Ps2Movies { get; init; } = true;
    public bool HdMovies { get; init; }
    public bool OriginalMovies { get; init; } = true;
    public int? VideoKbit { get; init; }            // null: those of the movies that are there, or the usual ones
    public int? AudioKbit { get; init; }

    public const string FileName = "preptool.json";
    static readonly string Here = Path.Combine(AppContext.BaseDirectory, FileName), Copy = Environment.ExpandEnvironmentVariables($@"%APPDATA%\OpenSpira PSP\{FileName}");
    static readonly JsonSerializerOptions Form = new()
    {
        WriteIndented = true, PropertyNamingPolicy = JsonNamingPolicy.CamelCase, PropertyNameCaseInsensitive = true, AllowTrailingCommas = true,
        ReadCommentHandling = JsonCommentHandling.Skip, Encoder = JavaScriptEncoder.UnsafeRelaxedJsonEscaping,
    };
    static string last = "";

    /// <summary>note: what the user should know, or null.</summary>
    public static Settings Load(out string? note)
    {
        note = null;
        foreach (string path in new[] { Here, Copy }.Where(File.Exists).OrderByDescending(File.GetLastWriteTimeUtc))
            try
            {
                var s = JsonSerializer.Deserialize<Settings>(File.ReadAllText(path), Form) ?? new();
                last = JsonSerializer.Serialize(s, Form);
                return s;
            }
            catch (JsonException e) // changed by hand: it is not lost when the next one is written
            {
                string kept = Path.ChangeExtension(path, ".unreadable.json");
                Files.Try(() => File.Copy(path, kept, true));
                note = $"{path} cannot be read (line {e.LineNumber + 1}). It is kept as {Path.GetFileName(kept)}. A backslash in a path has to be written twice.";
            }
            catch (Exception e) when (e is IOException or UnauthorizedAccessException) { note = e.Message; }
        return new();
    }

    /// <summary>Writes the files if something has changed. False: neither could be written.</summary>
    public bool Store()
    {
        string text = JsonSerializer.Serialize(this, Form);
        bool written = false;

        if (text == last && File.Exists(Here))
            return true;
        foreach (string path in new[] { Copy, Here })
            Files.Try(() =>
            {
                Directory.CreateDirectory(Path.GetDirectoryName(path)!);
                Files.Replace(path, Encoding.UTF8.GetBytes(text + Environment.NewLine));
                written = true;
            });
        if (written)
            last = text;
        return written;
    }
}
