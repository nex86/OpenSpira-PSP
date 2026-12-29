using System.Globalization;
using System.Runtime.InteropServices;
using System.Text;
using OpenSpira.PS2;

namespace FfxPrep;

sealed record Options(string? Iso, string To, bool Game, bool Ps2, string? Vbf, bool EveryByte, bool Originals = true, HashSet<int>? Only = null, Rates? Rates = null, bool Untested = false, bool Graphics = true)
{
    /// <summary>Asked for, or those of the movies that are there, or the usual ones.</summary>
    public Rates Movies => Rates ?? FfxPrep.Rates.Present(new Destination(To)) ?? FfxPrep.Rates.Default;
}

/// <summary>What the user asked for, in the order: PS2 movies, HD movies, disc. OpenSpira itself comes first and always.</summary>
static class Preparer
{
    /// <summary>What will lie on the memory stick, or the reason why it cannot begin.</summary>
    public static Plan Plan(Options o)
    {
        var to = new Destination(o.To);
        var plan = new Plan { Free = Destination.Free(o.To) };

        plan.Program(Bundle.Latest(), o.To);
        if (o.Game || o.Ps2)
        {
            if (string.IsNullOrWhiteSpace(o.Iso))
                throw new InvalidDataException("Choose the disc image (ISO) first.");
            using var source = new IsoGameSource(o.Iso);
            plan.Disc = source.Profile.Serial;
            if (o.Game)
                plan.Game(o.Iso, to, WithoutOriginal(o, to, plan.Disc, true));
            if (o.Ps2)
                plan.Movies("PS2 movies", "PS2", to, MovieMaker.DiscSeconds(source, o.Only), o.Movies);
        }
        if (o.Vbf != null)
        {
            if (MovieMaker.HdProblem(o.Vbf) is { } problem)
                throw new InvalidDataException(problem);
            if (plan.Disc == "")
            {
                var there = to.Discs();
                if (there.Count == 0 && string.IsNullOrWhiteSpace(o.Iso))
                    throw new InvalidDataException("The folder has no prepared game yet. Choose its disc image (ISO), too.");
                plan.Disc = there.Count > 0 ? there[0] : SerialOf(o.Iso!);
            }
            plan.Movies("HD Remaster movies", "HD", to, HdTiming.Known.Where(k => k.Value.Same && o.Only?.Contains(k.Key) != false).Select(k => (k.Key, k.Value.Pictures / 30.0)), o.Movies);
        }
        return plan;
    }

    static string SerialOf(string image)
    {
        using var source = new IsoGameSource(image);
        return source.Profile.Serial;
    }

    /// <summary>The movies whose original stays out: the user does not want it, and there is, or will be, a converted one.</summary>
    static HashSet<int> WithoutOriginal(Options o, Destination to, string disc, bool plan)
    {
        if (o.Originals)
            return [];
        var there = Extract.Converted(to, disc);
        if (plan && o.Ps2)
            there.UnionWith(Enumerable.Range(0, Ps2FfxMovie.LastMovieNumber / 2 + 1).Select(n => n * 2).Where(n => o.Only?.Contains(n) != false));
        if (plan && o.Vbf != null)
            there.UnionWith(HdTiming.Known.Where(k => k.Value.Same && o.Only?.Contains(k.Key) != false).Select(k => k.Key));
        return there;
    }

    /// <summary>True when nothing failed.</summary>
    public static bool Run(Options o, Job job)
    {
        var to = new Destination(o.To);
        var plan = Plan(o);
        string disc = plan.Disc, drive = Path.GetPathRoot(Path.GetFullPath(to.Root)) ?? "";
        bool good = true;

        var program = Bundle.Latest();
        if (program == null && !(o.Game || o.Ps2 || o.Vbf != null || o.Graphics && !string.IsNullOrWhiteSpace(o.Iso)))
            throw new InvalidDataException("There is nothing to do: the folder OPENSPIRA is missing next to this program. Unpack OpenSpira's archive again, with all its folders.");
        job.Log($"{(disc == "" ? "OpenSpira" : disc)} -> {to.Root}");
        if (disc is not ("SCES_504.90" or "SCES_504.92" or "SLUS_203.12" or "SLPS_250.88" or ""))
            job.Log("Note: OpenSpira for the PSP runs SCES_504.90 (UK), SCES_504.92 (Germany), SLUS_203.12 (USA) and SLPS_250.88 (International) only.");
        job.Log(plan.Table(drive));
        if (!plan.Fits)
            throw new IOException($"Not enough space: about {FfxPrep.Plan.Text(plan.Need)} are needed, {FfxPrep.Plan.Text(plan.Free)} are free on {drive}");
        if ((o.Ps2 || o.Vbf != null) && Destination.Free(Path.GetTempPath()) < 1L << 30)
            throw new IOException($"The movies need 1 GB of free space for a while on {Path.GetPathRoot(Path.GetTempPath())}");
        Directory.CreateDirectory(to.Root);
        if (program != null)
            program.Copy(to.Root, job);
        else
            job.Log("OpenSpira itself is not copied: the folder OPENSPIRA is missing next to this program.");
        if (!string.IsNullOrWhiteSpace(o.Iso))
            Camera.Write(o.Iso, to, SerialOf(o.Iso), job);
        if (o.Ps2 || o.Vbf != null)
        {
            Tools.Prepare(job);
            var rates = o.Movies;
            job.Log($"Movies: {rates}, peaks up to {rates.Peak} kbit/s");
            var maker = new MovieMaker(to, job, rates, o.Only);
            if (o.Ps2)
                Tell("PS2 movies", maker.FromDisc(o.Iso!));
            if (o.Vbf != null)
                Tell("HD Remaster movies", maker.FromRemaster(o.Vbf, disc, o.Untested));
        }
        if (o.Game) // after the movies: an original stays out only when its converted file is there
        {
            var without = WithoutOriginal(o, to, disc, false);
            var (written, kept) = Extract.Run(o.Iso!, to, disc, without, o.EveryByte, job);
            job.Log($"Game data in {Extract.Folder(to, disc)}: {written} files written, {kept} were there and right.");
            if (!o.Originals)
                job.Log($"Original PS2 movies: {without.Count} left out, because their converted files are there; the others are included.");
        }
        if (o.Graphics && !string.IsNullOrWhiteSpace(o.Iso) && Extract.Folder(to, SerialOf(o.Iso)) is var folder && Directory.Exists(folder))
            job.Log($"Graphics for the PSP in {Path.Combine(folder, PspBin.FileName)}: {(PspBin.Write(o.Iso, folder, job) ? "written" : "there and right")}.");
        if (Destination.FreeForTest == null)
            job.Log($"In {to.Root}: {FfxPrep.Plan.Text(Directory.GetFiles(to.Root, "*", SearchOption.AllDirectories).Sum(f => new FileInfo(f).Length))}. Free on {drive}: {FfxPrep.Plan.Text(Destination.Free(to.Root))}.");
        job.Say(good ? "Done." : "Done, but some movies failed. Start again to try them once more.");
        return good;

        void Tell(string name, MovieMaker.Count c)
        {
            job.Log($"{name}: {c.Made} converted, {c.Kept} were there and right, {c.Missing} missing, {c.Unclear} ambiguous, {c.Failed} failed.");
            good &= c.Failed == 0;
        }
    }
}

static class Program
{
    /// <summary>Without options: the window (a file may be dropped on the program). With options, for scripts and tests:
    /// --iso FILE --to FOLDER [--game] [--no-original-movies] [--ps2] [--hd FFX_Data.VBF] [--every-byte] [--only 0,44] [--kbit 1500] [--audio-kbit 192] [--untested]
    /// [--no-psp-graphics].
    /// Without the rates it takes those of the movies that are there already.
    /// --category NAME puts it into PSP\GAME\NAME on a memory stick ("" = PSP\GAME itself); --plan only tells the sizes.
    /// OpenSpira itself is always copied, also when nothing else is asked for: --to FOLDER alone installs the latest one. --program FOLDER takes it from
    /// there instead of OPENSPIRA next to this program. The window's preptool.json is not read here.
    /// monitor ADDRESS [--code TEXT] [--save FILE] [--seconds N]: the debug monitor without its window. The PSP's log goes to the output and into a file.</summary>
    [STAThread]
    static int Main(string[] args)
    {
        if (args is ["monitor", ..] || args.Any(a => a.StartsWith("--", StringComparison.Ordinal)))
            return Command(args);
        ApplicationConfiguration.Initialize();
        Application.Run(new MainForm(args));
        return 0;
    }

    static int Command(string[] args)
    {
        string? Value(string name) => Array.IndexOf(args, name) is >= 0 and var i && i + 1 < args.Length ? args[i + 1] : null;
        var before = new[] { -11, -12 }.Select(n => (Name: n, Handle: GetStdHandle(n))).ToArray(); // output, errors
        AttachConsole(-1);
        foreach (var (name, handle) in before)
            if (GetFileType(handle) is 1 or 3) // a file or a pipe, which AttachConsole has replaced
                SetStdHandle(name, handle);
        if (Console.IsOutputRedirected)
            Console.SetOut(new StreamWriter(Console.OpenStandardOutput(), args[0] == "monitor" ? Encoding.Latin1 : new UTF8Encoding(false)) { AutoFlush = true });
        if (Console.IsErrorRedirected)
            Console.SetError(new StreamWriter(Console.OpenStandardError(), new UTF8Encoding(false)) { AutoFlush = true });
        using var stop = new CancellationTokenSource();
        Console.CancelKeyPress += (_, e) => { e.Cancel = true; stop.Cancel(); };
        string said = "";
        if (Value("--part-bytes") is { } part)
            Extract.PartBytes = long.Parse(part);
        if (Value("--free") is { } space)
            Destination.FreeForTest = long.Parse(space);
        if (Value("--program") is { } program)
            Bundle.Place = program;
        if (Value("--cache") is { } cache)
            Tools.Cache = cache;
        try
        {
            if (args[0] == "monitor")
            {
                string address = args.Length > 1 ? args[1] : throw new InvalidDataException("the PSP's address is missing: monitor ADDRESS");
                var monitor = new DebugMonitor((kind, text) => (kind is Kind.Note or Kind.Report ? Console.Error : Console.Out).WriteLine(text));
                string? file = Value("--save") is { } name ? Path.GetFullPath(name) : null;
                monitor.Save(true, Path.GetDirectoryName(file) ?? DebugSettings.Load().Folder, file);
                if (Value("--seconds") is { } time)
                    stop.CancelAfter(TimeSpan.FromSeconds(double.Parse(time, CultureInfo.InvariantCulture)));
                monitor.Run(address, Value("--code") ?? "", int.Parse(Value("--relay") ?? $"{DebugRelay.Port}"), stop.Token).GetAwaiter().GetResult();
                return monitor.Link.Version == "-" ? 1 : 0; // 1: there was never a connection
            }
            string? video = Value("--kbit"), sound = Value("--audio-kbit");
            var rates = video == null && sound == null ? null : new Rates(int.Parse(video ?? $"{Rates.Default.Video}"), int.Parse(sound ?? $"{Rates.Default.Sound}")).Checked();
            var o = new Options(Value("--iso"), Destination.Resolve(Value("--to") ?? throw new InvalidDataException("--to FOLDER is missing"), Value("--category")), args.Contains("--game"), args.Contains("--ps2"),
                Value("--hd"), args.Contains("--every-byte"), !args.Contains("--no-original-movies"), Value("--only")?.Split(',').Select(int.Parse).ToHashSet(), rates, args.Contains("--untested"), !args.Contains("--no-psp-graphics"));
            if (args.Contains("--plan"))
            {
                Console.WriteLine(o.To + Environment.NewLine + Preparer.Plan(o).Table(Path.GetPathRoot(o.To) ?? "") + (Destination.Second(Value("--to")!, o.To) is { } note ? Environment.NewLine + note : ""));
                return 0;
            }
            if (Value("--stop-after") is { } seconds) // for the tests
                stop.CancelAfter(TimeSpan.FromSeconds(double.Parse(seconds, CultureInfo.InvariantCulture)));
            return Preparer.Run(o, new Job(stop.Token, s => { if (s != said) Console.WriteLine(said = s); }, Console.WriteLine, _ => { })) ? 0 : 2;
        }
        catch (OperationCanceledException) { Console.WriteLine("Stopped. The next start goes on from here."); return 3; }
        catch (Exception e) when (e is IOException or InvalidDataException or UnauthorizedAccessException or FormatException or ArgumentException) { Console.WriteLine("Error: " + e.Message); return 1; }
    }

    [DllImport("kernel32.dll")]
    [return: MarshalAs(UnmanagedType.Bool)]
    static extern bool AttachConsole(int process);
    [DllImport("kernel32.dll")]
    static extern nint GetStdHandle(int name);
    [DllImport("kernel32.dll")]
    static extern int SetStdHandle(int name, nint handle);
    [DllImport("kernel32.dll")]
    static extern int GetFileType(nint handle);
}
