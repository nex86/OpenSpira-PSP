using System.Diagnostics;
using System.IO.Compression;
using System.Security.Cryptography;
using System.Text;

namespace FfxPrep;

/// <summary>FFmpeg and FFprobe with libx264 and AAC: one fixed build, checked by its SHA-256 at each start. It is taken from the folder "ffmpeg"
/// next to this program, from the cache, from its ZIP file next to this program, or from the address below. See THIRD_PARTY.md.</summary>
static class Tools
{
    public const string Version = "9.1";
    const string Zip = "ffmpeg-9.1-essentials_build.zip";
    const string Url = "https://github.com/GyanD/codexffmpeg/releases/download/9.1/" + Zip;
    const string ZipSha = "b9bbbb3acece000cbeec994f856649354e52c773807841e78908374b24d658fd"; // the same at gyan.dev and at GitHub
    static readonly (string Name, string Sha)[] Programs =
    [
        ("ffmpeg.exe", "ed8f66cb877087a96f5bbb40a2944f0e764f2ad8870d5cb647360d912e62bc07"),
        ("ffprobe.exe", "df0199f606faa88e9ad192732a7c3987acfb647663534c297772e17730611a08"),
    ];
    static string folder = "";
    public static string Cache = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "OpenSpira", "ffmpeg-" + Version);

    static bool Good(string at) => Programs.All(p => File.Exists(Path.Combine(at, p.Name)) && ShaOf(Path.Combine(at, p.Name)) == p.Sha);

    static string ShaOf(string path)
    {
        using var f = File.OpenRead(path);
        return Convert.ToHexStringLower(SHA256.HashData(f));
    }

    public static bool Ready() => folder.Length > 0 || Find();

    static bool Find()
    {
        foreach (string at in new[] { Path.Combine(AppContext.BaseDirectory, "ffmpeg"), Cache })
            if (Good(at))
            {
                folder = at;
                return true;
            }
        return false;
    }

    /// <summary>Makes the helpers ready; throws an IOException that says what to do.</summary>
    public static void Prepare(Job job)
    {
        if (Ready())
            return;
        string zip = Path.Combine(AppContext.BaseDirectory, Zip), work = Cache + ".new";
        bool own = !File.Exists(zip) || ShaOf(zip) != ZipSha;
        Directory.CreateDirectory(work);
        try
        {
            if (own)
            {
                zip = Path.Combine(work, Zip);
                job.Log($"FFmpeg {Version} is loaded once (114 MB): {Url}");
                Download(zip, job).GetAwaiter().GetResult();
                if (ShaOf(zip) != ZipSha)
                    throw new IOException("the loaded file is not the expected one");
            }
            job.Say("Unpacking FFmpeg");
            using (var z = ZipFile.OpenRead(zip))
                foreach (var e in z.Entries)
                    if (Programs.Any(p => p.Name == e.Name) || e.Name is "LICENSE" or "README.txt")
                        e.ExtractToFile(Path.Combine(work, e.Name), true);
            if (own)
                File.Delete(zip);
            if (!Good(work))
                throw new IOException("the programs in the ZIP file are not the expected ones");
            if (Directory.Exists(Cache))
                Directory.Delete(Cache, true);
            Directory.Move(work, Cache);
            folder = Cache;
        }
        catch (Exception e) when (e is IOException or HttpRequestException or InvalidDataException or UnauthorizedAccessException)
        {
            throw new IOException($"FFmpeg is needed for the movies and cannot be set up ({e.Message}). Load {Zip} from {Url}, put it next to ffxprep.exe and " +
                                  "start again. The disc image can be prepared without it.");
        }
        finally { Files.Try(() => { if (Directory.Exists(work)) Directory.Delete(work, true); }); }
    }

    static async Task Download(string path, Job job)
    {
        using var client = new HttpClient();
        client.DefaultRequestHeaders.UserAgent.ParseAdd("ffxprep/1.0");
        using var answer = await client.GetAsync(Url, HttpCompletionOption.ResponseHeadersRead, job.Stop).ConfigureAwait(false);
        answer.EnsureSuccessStatusCode();
        job.Begin(answer.Content.Headers.ContentLength ?? 120_000_000);
        job.Say("Loading FFmpeg");
        using var from = await answer.Content.ReadAsStreamAsync(job.Stop).ConfigureAwait(false);
        using var to = File.Create(path);
        byte[] b = new byte[1 << 17];
        for (int n; (n = await from.ReadAsync(b, job.Stop).ConfigureAwait(false)) > 0; job.Add(n))
            to.Write(b, 0, n);
    }

    /// <summary>Runs a helper. feed writes to its input; line gets the lines of its output. Throws with its last messages when it fails.</summary>
    public static void Run(string program, IEnumerable<string> arguments, Action<Stream>? feed, Action<string>? line, CancellationToken stop)
    {
        var start = new ProcessStartInfo(Path.Combine(folder, program + ".exe"), arguments)
        {
            UseShellExecute = false, CreateNoWindow = true, RedirectStandardError = true, RedirectStandardOutput = true, RedirectStandardInput = feed != null,
            StandardErrorEncoding = Encoding.UTF8, StandardOutputEncoding = Encoding.UTF8,
        };
        using var p = Process.Start(start) ?? throw new IOException($"{program} does not start");
        var errors = new Queue<string>();
        p.ErrorDataReceived += (_, e) =>
        {
            if (string.IsNullOrWhiteSpace(e.Data))
                return;
            lock (errors)
            {
                errors.Enqueue(e.Data);
                if (errors.Count > 6)
                    errors.Dequeue();
            }
        };
        p.OutputDataReceived += (_, e) => { if (e.Data != null) line?.Invoke(e.Data); };
        p.BeginErrorReadLine();
        p.BeginOutputReadLine();
        Files.Try(() => p.PriorityClass = ProcessPriorityClass.BelowNormal);
        using var kill = stop.Register(() => { try { p.Kill(true); } catch (InvalidOperationException) { } });
        if (feed != null)
            try
            {
                using var to = p.StandardInput.BaseStream;
                feed(to);
            }
            catch (IOException) { } // it ended early: the messages below say why
        p.WaitForExit();
        stop.ThrowIfCancellationRequested();
        if (p.ExitCode != 0)
            lock (errors)
                throw new IOException($"{program}: {string.Join(" / ", errors)}");
    }
}
