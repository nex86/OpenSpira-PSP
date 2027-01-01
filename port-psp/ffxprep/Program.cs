using System.Globalization;
using System.Runtime.InteropServices;
using System.Text;
using OpenSpira.PS2;

namespace FfxPrep;

sealed record Options(string? Iso, string To, bool Game, string? Vbf, bool EveryByte, bool Originals = true, HashSet<int>? Only = null, Rates? Rates = null, bool Untested = false, bool Graphics = true)
{
    /// <summary>Asked for, or those of the movies that are there, or the usual ones.</summary>
    public Rates Movies(string disc)
    {
        var r = Rates ?? FfxPrep.Rates.Present(new Destination(To), disc) ?? FfxPrep.Rates.Default;
        return r with { Pmf = Pmf ?? r.Pmf };
    }

    /// <summary>The movies' format, PMF or MP4; null: not chosen.</summary>
    public bool? Pmf { get; init; }

    /// <summary>More disc images after the first; they are worked off one after the other.</summary>
    public string[] More { get; init; } = [];
    public Shrink Optimize { get; init; }
    public IEnumerable<Options> Each() => More.Prepend(Iso).Select(i => this with { Iso = i, More = [] });
}

/// <summary>What the user asked for, in the order: HD movies, disc. OpenSpira itself comes first and always.</summary>
static class Preparer
{
    /// <summary>What will lie on the memory stick, or the reason why it cannot begin.</summary>
    public static Plan Plan(Options o)
    {
        var to = new Destination(o.To);
        var plan = new Plan { Free = Destination.Free(o.To) };
        var seen = new Dictionary<string, string>();

        plan.Program(Bundle.Latest(), o.To);
        foreach (var one in o.Each())
        {
            if (o.More.Length > 0)
            {
                string name = Path.GetFileName(one.Iso!), disc;
                try { disc = SerialOf(one.Iso!); }
                catch (Exception e) when (e is IOException or InvalidDataException or UnauthorizedAccessException) { throw new InvalidDataException($"{name}: {e.Message}"); }
                if (!seen.TryAdd(disc, name))
                    throw new InvalidDataException($"{seen[disc]} and {name} are the same disc, {Destination.Serial(disc)}. Choose only one of them.");
            }
            One(one, to, plan, o.More.Length > 0);
        }
        return plan;
    }

    static void One(Options o, Destination to, Plan plan, bool several)
    {
        if (o.Game || o.Optimize != Shrink.None && !string.IsNullOrWhiteSpace(o.Iso))
        {
            if (string.IsNullOrWhiteSpace(o.Iso))
                throw new InvalidDataException("Choose the disc image (ISO) first.");
            plan.Disc = SerialOf(o.Iso);
            string of = several ? " " + Destination.Serial(plan.Disc) : "";
            if (o.Game)
                plan.Game(o.Iso, to, WithoutOriginal(o, to, plan.Disc, true), of);
            if (o.Optimize != Shrink.None)
                plan.Optimized(to, o.Optimize == Shrink.Small, of);
        }
        if (o.Vbf != null)
        {
            if (MovieMaker.HdProblem(o.Vbf) is { } problem)
                throw new InvalidDataException(problem);
            if (!string.IsNullOrWhiteSpace(o.Iso))
                plan.Disc = SerialOf(o.Iso);
            else if (plan.Disc == "")
            {
                var there = to.Discs();
                if (there.Count == 0)
                    throw new InvalidDataException("The folder has no prepared game yet. Choose its disc image (ISO), too.");
                plan.Disc = there[0]; // all discs share them
            }
            plan.Movies(to, plan.Disc, HdTiming.For(plan.Disc).Where(k => o.Only?.Contains(k.Key) != false).Select(k => (k.Key, k.Value.Pictures / 30.0)), o.Movies(plan.Disc));
        }
    }

    public static string SerialOf(string image)
    {
        using var source = new IsoGameSource(image);
        return source.Profile.Serial;
    }

    /// <summary>The movies whose original stays out: the user does not want it, and there is, or will be, the HD one.</summary>
    static HashSet<int> WithoutOriginal(Options o, Destination to, string disc, bool plan)
    {
        if (o.Originals || o.Optimize == Shrink.Small) // a PSP-1000 always has them
            return [];
        var there = Extract.Converted(to, disc);
        if (plan && o.Vbf != null)
            there.UnionWith(HdTiming.For(disc).Where(k => o.Only?.Contains(k.Key) != false).Select(k => k.Key));
        return there;
    }

    /// <summary>All discs, one after the other. True when nothing failed.</summary>
    public static bool Run(Options o, Job job)
    {
        if (new Destination(o.To).Unused() is { } unused)
            job.Log(unused);
        if (o.More.Length == 0)
            return RunOne(o, job);

        var plan = Plan(o);
        string drive = Path.GetPathRoot(Path.GetFullPath(o.To)) ?? "";
        int number = 0;
        bool good = true;

        job.Log($"{o.More.Length + 1} discs, one after the other\r\n{plan.Table(drive)}");
        if (!plan.Fits)
            throw new IOException($"Not enough space: about {FfxPrep.Plan.Text(plan.Need)} are needed, {FfxPrep.Plan.Text(plan.Free)} are free on {drive}");
        foreach (var one in o.Each())
        {
            string name = $"Disc {++number} of {o.More.Length + 1}";
            job.Log($"\r\n{name}: {Path.GetFileName(one.Iso)}");
            job.Before = name + ": ";
            try { good &= RunOne(one, job); }
            catch (Exception e) when (e is IOException or InvalidDataException or UnauthorizedAccessException) { throw new IOException($"{name}, {Path.GetFileName(one.Iso)}: {e.Message}", e); }
            finally { job.Before = ""; }
        }
        job.Say(good ? $"Done, all {number} discs." : "Done, but some movies failed. Start again to try them once more.");
        return good;
    }

    static bool RunOne(Options o, Job job)
    {
        var to = new Destination(o.To);
        var plan = Plan(o);
        string disc = plan.Disc, drive = Path.GetPathRoot(Path.GetFullPath(to.Root)) ?? "";
        bool good = true;

        var program = Bundle.Latest();
        if (program == null && !(o.Game || o.Vbf != null || (o.Graphics || o.Optimize != Shrink.None) && !string.IsNullOrWhiteSpace(o.Iso)))
            throw new InvalidDataException("There is nothing to do: the folder OPENSPIRA is missing next to this program. Unpack OpenSpira's archive again, with all its folders.");
        job.Log($"{(disc == "" ? "OpenSpira" : disc)} -> {to.Root}");
        if (disc is not ("SCES_504.90" or "SCES_504.92" or "SLUS_203.12" or "SLPS_250.88" or ""))
            job.Log("Note: OpenSpira for the PSP runs SCES_504.90 (UK), SCES_504.92 (Germany), SLUS_203.12 (USA) and SLPS_250.88 (International) only.");
        job.Log(plan.Table(drive));
        if (!plan.Fits)
            throw new IOException($"Not enough space: about {FfxPrep.Plan.Text(plan.Need)} are needed, {FfxPrep.Plan.Text(plan.Free)} are free on {drive}");
        if (o.Vbf != null && o.Movies(disc).Pmf && Tools.At3Folder == null)
            throw new IOException(Tools.At3Missing);
        if (o.Vbf != null && Destination.Free(Path.GetTempPath()) < 1L << 30)
            throw new IOException($"The movies need 1 GB of free space for a while on {Path.GetPathRoot(Path.GetTempPath())}");
        Directory.CreateDirectory(to.Root);
        if (program != null)
            program.Copy(to.Root, job);
        else
            job.Log("OpenSpira itself is not copied: the folder OPENSPIRA is missing next to this program.");
        MovieIndex.Collect(to, disc, job);
        if (!string.IsNullOrWhiteSpace(o.Iso))
            Camera.Write(o.Iso, to, SerialOf(o.Iso), job);
        if (o.Vbf != null)
        {
            Tools.Prepare(job);
            var rates = o.Movies(disc);
            job.Log($"Movies: {rates}, peaks up to {rates.Peak} kbit/s");
            var c = new MovieMaker(to, job, rates, o.Only).FromRemaster(o.Vbf, disc, o.Untested);
            job.Log($"HD Remaster movies: {c.Made} converted, {c.Kept} were there and right, {c.Missing} missing, {c.Unclear} not used, {c.Failed} failed.");
            good = c.Failed == 0;
        }
        if (o.Game) // after the movies: an original stays out only when its HD file is there
        {
            var without = WithoutOriginal(o, to, disc, false);
            var (written, kept) = Extract.Run(o.Iso!, to, disc, without, o.EveryByte, job);
            job.Log($"Game data in {Extract.Folder(to, disc)}: {written} files written, {kept} were there and right.");
            if (!o.Originals && o.Optimize == Shrink.Small)
                job.Log("Original PS2 movies: all included, as always for a PSP-1000.");
            else if (!o.Originals)
                job.Log($"Original PS2 movies: {without.Count} left out, because their HD files are there; the others are included.");
        }
        if (o.Graphics && !string.IsNullOrWhiteSpace(o.Iso) && Extract.Folder(to, SerialOf(o.Iso)) is var folder && Directory.Exists(folder))
            job.Log($"Graphics for the PSP in {Path.Combine(folder, PspBin.FileName)}: {(PspBin.Write(o.Iso, folder, job) ? "written" : "there and right")}.");
        if (o.Optimize != Shrink.None && !string.IsNullOrWhiteSpace(o.Iso) && Extract.Folder(to, SerialOf(o.Iso)) is var its && Directory.Exists(its))
        {
            var smaller = Optimized.Make(o.Iso, o.Optimize, job);
            job.Log($"Optimized for the PSP in {Path.Combine(its, Optimized.FileName)}: {(smaller.Write(its, SerialOf(o.Iso), o.Optimize) ? "written" : "there and right")}. {smaller.Textures} textures of {smaller.Figures} figures; these need {FfxPrep.Plan.Text(smaller.After)} of memory in all instead of {FfxPrep.Plan.Text(smaller.Before)}.{(smaller.Clips > 0 ? $" {smaller.Clips} motions are read one by one." : "")}");
        }
        if (Destination.FreeForTest == null)
            job.Log($"In {to.Root}: {FfxPrep.Plan.Text(Directory.GetFiles(to.Root, "*", SearchOption.AllDirectories).Sum(f => new FileInfo(f).Length))}. Free on {drive}: {FfxPrep.Plan.Text(Destination.Free(to.Root))}.");
        job.Say(good ? "Done." : "Done, but some movies failed. Start again to try them once more.");
        return good;
    }
}

static class Program
{
    /// <summary>Without options: the window (a file may be dropped on the program). With options, for scripts and tests:
    /// --iso FILE [--iso FILE ...] --to FOLDER [--game] [--no-original-movies] [--hd FFX_Data.VBF] [--every-byte] [--only 0,44] [--kbit 1500] [--audio-kbit 192] [--movie-format mp4|pmf] [--untested]
    /// [--no-psp-graphics] [--optimize 1000|2000].
    /// --psp1000 is everything that a PSP-1000 needs: --game --optimize 1000, with the original movies. --hd can be added.
    /// Without the rates it takes those of the movies that are there already, and so with the format. PMF needs at3tool.exe (Tools.At3Folder).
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
        Tools.At3ForTest = Value("--at3tool");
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
            if (args.Contains("--ps2"))
                throw new InvalidDataException("--ps2 is not possible: the disc's movies are no longer converted, OpenSpira plays the original ones (--game). --hd converts those of the HD Remaster.");
            var isos = args.Zip(args.Skip(1)).Where(a => a.First == "--iso").Select(a => a.Second).ToList();
            string? video = Value("--kbit"), sound = Value("--audio-kbit"), format = Value("--movie-format");
            if (format is not (null or "mp4" or "pmf"))
                throw new InvalidDataException("--movie-format can be mp4 or pmf");
            bool small = args.Contains("--psp1000");
            if (small && (args.Contains("--no-original-movies") || Value("--optimize") is not (null or "1000")))
                throw new InvalidDataException("--psp1000 goes without --no-original-movies and --optimize 2000");
            var rates = video == null && sound == null ? null : new Rates(int.Parse(video ?? $"{Rates.Default.Video}"), int.Parse(sound ?? $"{Rates.Default.Sound}")).Checked();
            var o = new Options(isos.FirstOrDefault(), Destination.Resolve(Value("--to") ?? throw new InvalidDataException("--to FOLDER is missing"), Value("--category")), small || args.Contains("--game"),
                Value("--hd"), args.Contains("--every-byte"), !args.Contains("--no-original-movies"), Value("--only")?.Split(',').Select(int.Parse).ToHashSet(), rates, args.Contains("--untested"), !args.Contains("--no-psp-graphics")) { More = [.. isos.Skip(1)], Pmf = format == null ? null : format == "pmf", Optimize = Optimized.Parse(small ? "1000" : Value("--optimize")) };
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
