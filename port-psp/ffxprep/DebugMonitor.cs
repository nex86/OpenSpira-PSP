using System.Net;
using System.Net.Sockets;
using System.Text;
using System.Text.RegularExpressions;

namespace FfxPrep;

/// <summary>What the window remembers; tools/psp_debug.py reads the file, too.</summary>
sealed record DebugSettings(string Address, string Code, string Folder)
{
    static readonly string Place = Environment.ExpandEnvironmentVariables(@"%APPDATA%\OpenSpira PSP\debug.txt");

    public static DebugSettings Load()
    {
        string[] lines = File.Exists(Place) ? File.ReadAllLines(Place) : [];
        string? Value(string name) => lines.FirstOrDefault(l => l.StartsWith(name + "="))?[(name.Length + 1)..];
        return new(Value("address") ?? "", Value("code") ?? "", Value("folder") ?? Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.MyDocuments), "OpenSpira PSP", "Debug"));
    }

    public void Store()
    {
        Directory.CreateDirectory(Path.GetDirectoryName(Place)!);
        File.WriteAllLines(Place, [$"address={Address}", $"code={Code}", $"folder={Folder}"]);
    }
}

enum Kind { Log, State, Fault, Note, Report, Answer }

/// <summary>The connection and what becomes of the log: lines for the user, the saved file, a file for each report about a fault, and the relay. show may be called in any thread.</summary>
sealed class DebugMonitor
{
    readonly LogMemory log = new();
    readonly LogMemory.Reader view;
    readonly Action<Kind, string> show;
    readonly Lock saving = new();
    LogMemory.Reader? saver;
    FileStream? file;
    bool lineEnd; // the file's last byte is one
    string folder = "", rest = "", reportName = ""; // rest: a line that is not complete yet
    string? first;
    StringBuilder? report;
    public DebugLink Link { get; }
    public string? SavedIn => file?.Name;
    public string? LastReport { get; private set; }

    public DebugMonitor(Action<Kind, string> show)
    {
        this.show = show;
        view = new(log);
        Link = new(log, Note, Arrived);
    }

    void Note(string text) => show(Kind.Note, text);

    public async Task Run(string address, string code, int port, CancellationToken stop)
    {
        await Task.WhenAll(Link.Run(address, code, stop), new DebugRelay(Link, log, Note).Run(port, stop));
        EndReport();
    }

    /// <summary>Saves the log from now on, with all that is still in the memory. first: the file for the next session; other names are the time.</summary>
    public void Save(bool on, string folder, string? first = null)
    {
        lock (saving)
        {
            file?.Dispose();
            (file, saver, this.folder, this.first) = (null, on ? new(log) : null, folder, first);
            WriteLog();
        }
    }

    public string NewFile(string name)
    {
        string time = Path.Combine(folder, DateTime.Now.ToString("yyyy-MM-dd HH-mm-ss")), path = time + name;
        Directory.CreateDirectory(folder);
        for (int n = 2; File.Exists(path); n++)
            path = $"{time} {n}{name}";
        return path;
    }

    static string Gap(LogMemory.Reader r) => r.Anew ? $"[the first {r.Lost} bytes are not there any more]" : $"[{r.Lost} bytes lost]";

    void Arrived()
    {
        lock (saving)
            WriteLog();
        while (view.Next())
        {
            if (view.Anew || view.Lost > 0)
            {
                if (rest != "")
                    Line(rest);
                rest = "";
                EndReport();
            }
            if (view.Lost > 0)
                show(Kind.Fault, Gap(view));
            string[] lines = (rest + Encoding.Latin1.GetString(view.Bytes.Span)).Split('\n');
            rest = lines[^1];
            foreach (string line in lines[..^1])
                Line(line);
        }
    }

    void WriteLog()
    {
        try
        {
            while (saver?.Next() == true)
            {
                if (saver.Anew)
                {
                    file?.Dispose();
                    file = new FileStream(first ?? NewFile(".log"), FileMode.Create, FileAccess.Write, FileShare.ReadWrite | FileShare.Delete, 0); // no buffer: each piece is in the file at once
                    (first, lineEnd) = (null, true);
                    Note($"The log is saved in {file.Name}");
                }
                if (saver.Lost > 0)
                    file!.Write(Encoding.Latin1.GetBytes((lineEnd ? "" : "\n") + Gap(saver) + "\n"));
                file!.Write(saver.Bytes.Span);
                lineEnd = saver.Bytes.Span[^1] == '\n';
            }
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or ArgumentException or NotSupportedException)
        {
            saver = null;
            show(Kind.Fault, $"The log is not saved any more: {e.Message}");
        }
    }

    static readonly Regex Time = new(@"^ *\d+\.\d+ "), Bad = new(@"\b(error|fault|fatal|fail|crash|hangs|cannot|refused|no memory|not (found|handled|saved|written))|TODO_STUB", RegexOptions.IgnoreCase);

    void Line(string line)
    {
        string text = Time.Replace(line, "");
        if (report == null && text is "=== crash.txt" or "=== hang.txt")
            (report, reportName) = (new(), text[4..]);
        else if (report != null && text != "=== end")
            report.Append(line + "\n");
        show(report != null ? Kind.Fault : text.StartsWith("state ") ? Kind.State : Bad.IsMatch(text) ? Kind.Fault : Kind.Log, line);
        if (text == "=== end")
            EndReport();
    }

    void EndReport()
    {
        if (report == null)
            return;
        try
        {
            File.WriteAllText(LastReport = NewFile(" " + reportName), report.ToString(), Encoding.Latin1);
            show(Kind.Report, $"{(reportName == "crash.txt" ? "OpenSpira has crashed" : "OpenSpira hangs")}. The report: {LastReport}");
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException) { show(Kind.Fault, $"The report cannot be saved: {e.Message}"); }
        report = null;
    }
}

/// <summary>The PSP's side of the protocol for other programs on this PC: the PSP itself has one connection only.</summary>
sealed class DebugRelay(DebugLink link, LogMemory log, Action<string> note)
{
    public const int Port = 7191;

    public async Task Run(int port, CancellationToken stop)
    {
        using var listener = new TcpListener(IPAddress.Loopback, port) { ExclusiveAddressUse = true };
        try { listener.Start(); }
        catch (SocketException)
        {
            note($"Port {port} of this PC is taken, by another debug monitor? Other programs cannot use this connection.");
            return;
        }
        try
        {
            while (true)
                _ = Serve(await listener.AcceptTcpClientAsync(stop), stop);
        }
        catch (OperationCanceledException) { }
    }

    async Task Serve(TcpClient client, CancellationToken stop)
    {
        using var c = client;
        using var end = CancellationTokenSource.CreateLinkedTokenSource(stop);
        var stream = c.GetStream();
        var turn = new SemaphoreSlim(1);
        LogMemory.Reader? watch = null;
        var under = new Queue<Task>(); // the pieces of a file, each 20 ms on its way: up to 48 at once
        try
        {
            await Put(Hello(""));
            _ = Pump();
            using var lines = new StreamReader(stream, Encoding.Latin1);
            while (await lines.ReadLineAsync(end.Token) is { } line && !line.EndsWith(" HTTP/1.1")) // no web page may send commands to the PSP
            {
                string[] w = line.Split(' ', 3);
                if (w[0] == "put" && w.Length == 3)
                {
                    under.Enqueue(Pass(link.Ask(line), under.LastOrDefault() ?? Task.CompletedTask));
                    if (under.Count == 48)
                        await under.Dequeue();
                    continue;
                }
                while (under.TryDequeue(out var piece))
                    await piece;
                if (w[0] == "hello")
                    await Put(Hello(line[5..]));
                else if (w[0] == "watch" && w.Length == 3 && long.TryParse(w[2], out long at))
                    watch = new(log, w[1], at);
                else
                {
                    await Pass(w[0] == "code" ? Task.FromResult(new Answer([], link.Accepts(string.Join(' ', w[1..])) ? null : "wrong code")) : link.Ask(line), Task.CompletedTask);
                }
            }
        }
        catch (Exception e) when (e is IOException or OperationCanceledException) { }
        finally { end.Cancel(); }

        async Task Pass(Task<Answer> answer, Task before)
        {
            var a = await answer;
            await before;
            await Put(a.Data.Length > 0 ? $"\u0001reply {a.Data.Length}\n" : "", a.Data, a.Error == null ? "\u0001ok\n" : $"\u0001error {a.Error}\n");
        }

        string Hello(string word) => $"\u0001hello {link.Version} {log.Session} {(link.Open ? "free" : "code")}{word}\n";

        async Task Pump()
        {
            LogMemory.Reader? before = null;
            for (; !end.IsCancellationRequested; await Task.Delay(50))
                while (watch is { } now && now.Next(now != before))
                {
                    await Put(now != before || now.Anew || now.Lost > 0 ? $"\u0001log {now.Session} {now.At}\n" : "", now.Bytes);
                    before = now;
                }
        }

        async Task Put(string head, ReadOnlyMemory<byte> data = default, string tail = "")
        {
            byte[] all = [.. Encoding.Latin1.GetBytes(head), .. data.Span, .. Encoding.Latin1.GetBytes(tail)];
            await turn.WaitAsync(end.Token);
            try { await stream.WriteAsync(all, end.Token); }
            finally { turn.Release(); }
        }
    }
}
