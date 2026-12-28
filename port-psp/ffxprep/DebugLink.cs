using System.Net.Sockets;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Text;
using System.Text.RegularExpressions;
using Microsoft.Win32;
using Microsoft.Win32.SafeHandles;

namespace FfxPrep;

/// <summary>The last 4 MB of the log of one run of the PSP's program; a byte's place is its position on the PSP.</summary>
sealed class LogMemory
{
    const int Size = 4 << 20;
    public const string None = "00000000";
    readonly byte[] ring = new byte[Size];
    readonly List<(long From, long To)> gaps = []; // what was lost
    long begin;
    public string Session { get; private set; } = None;
    public long End { get; private set; }

    /// <summary>The next byte that is added has this position.</summary>
    public void Go(string session, long position)
    {
        lock (gaps)
        {
            if (session != Session)
            {
                gaps.Clear();
                (Session, begin, End) = (session, 0, 0);
            }
            if (position > End)
                gaps.Add((End, position));
            End = position;
        }
    }

    public void Add(ReadOnlySpan<byte> bytes)
    {
        lock (gaps)
        {
            foreach (byte b in bytes)
                ring[End++ % Size] = b;
            begin = Math.Max(begin, End - Size);
        }
    }

    /// <summary>One of those who read the log, each at its own speed.</summary>
    public sealed class Reader(LogMemory log, string session = None, long at = 0)
    {
        readonly byte[] buffer = new byte[32768];
        int have;
        public string Session = session;
        public long At = at; // the position of the first of Bytes
        public ReadOnlyMemory<byte> Bytes => buffer.AsMemory(0, have);
        /// <summary>Bytes are the first of another session.</summary>
        public bool Anew { get; private set; }
        /// <summary>So many bytes are missing before Bytes.</summary>
        public long Lost { get; private set; }

        /// <summary>Gets the next bytes; false = there are none. settle: true also without any, At is then the place where they will be.</summary>
        public bool Next(bool settle = false)
        {
            lock (log.gaps)
            {
                bool anew = Session != log.Session;
                long expected = anew ? 0 : At + have, at = Math.Clamp(expected, log.begin, log.End), end = log.End;
                foreach (var gap in log.gaps)
                    if (at >= gap.From && at < gap.To)
                        at = gap.To;
                    else if (at < gap.From)
                        end = Math.Min(end, gap.From);
                int n = 0;
                for (; n < buffer.Length && at + n < end; n++)
                    buffer[n] = log.ring[(at + n) % Size];
                if (n == 0 && !settle)
                    return false;
                (Session, At, have, Anew, Lost) = (log.Session, at, n, anew, at - expected);
                return true;
            }
        }
    }
}

/// <summary>What a command brought; Error is null after \1ok.</summary>
sealed record Answer(byte[] Data, string? Error);

/// <summary>The PC's side of the protocol in src/debug_link.h. arrived is called after each piece of the log.</summary>
sealed class DebugLink(LogMemory log, Action<string> note, Action arrived)
{
    const int Quiet = 10, Again = 2; // seconds
    const string Broken = "the connection broke";
    readonly SemaphoreSlim sending = new(1);
    readonly MemoryStream data = new();
    readonly Queue<TaskCompletionSource<Answer>> answers = []; // of the commands that were sent, in their order
    CancellationToken end;
    Stream? stream;
    string code = "", word = "", control = ""; // control: a line that began with \1 and is not complete yet
    int reply;
    long twice; // bytes that are here already
    bool free;
    public string Version { get; private set; } = "-";
    public bool Connected { get; private set; }
    /// <summary>The PSP takes commands: it wants no code or has got the right one.</summary>
    public bool Open { get; private set; }
    public bool Accepts(string text) => Open && (free || text == code);

    /// <summary>Stays connected until it is stopped. address: an IP address or a name, also with :port; a serial port (COM5); or USB = the serial port of the PSP on the cable.</summary>
    public async Task Run(string address, string code, CancellationToken stop)
    {
        this.code = code;
        note($"Connecting to {address}...");
        for (string told = ""; !stop.IsCancellationRequested;)
        {
            string why = "";
            try { await Talk(address, stop); }
            catch (OperationCanceledException) { why = $"Nothing came for {Quiet} seconds."; }
            catch (Exception e) { why = Connected ? "The connection broke." : (e as SocketException ?? e.InnerException as SocketException)?.SocketErrorCode.ToString() ?? e.Message; } // whatever it is: the next try may do better
            if (Connected)
                told = "";
            lock (answers)
            {
                Connected = false;
                while (answers.TryDequeue(out var answer))
                    answer.SetResult(new([], Broken));
            }
            if (!stop.IsCancellationRequested && why != told)
                note($"Not connected, trying again every {Again} seconds. {told = why}");
            await Task.Delay(Again * 1000, stop).ContinueWith(_ => { });
        }
        note("Disconnected.");
    }

    async Task Talk(string address, CancellationToken stop)
    {
        using var quiet = CancellationTokenSource.CreateLinkedTokenSource(stop);
        (end, word, control, reply, twice) = (quiet.Token, RandomNumberGenerator.GetHexString(8), "", 0, 0);
        data.SetLength(0);
        quiet.CancelAfter(Quiet * 1000);
        try
        {
            using var s = stream = await Connect(address, end);
            _ = Greet(end);
            var buffer = new byte[65536];
            for (int n; (n = await s.ReadAsync(buffer, end)) > 0; quiet.CancelAfter(Quiet * 1000))
                Take(buffer.AsSpan(0, n));
            throw new IOException("The PSP has ended the connection.");
        }
        finally { quiet.Cancel(); }
    }

    async Task Greet(CancellationToken end)
    {
        for (; !Connected && !end.IsCancellationRequested; await Task.Delay(1000))
            await Send("hello " + word);
    }

    /// <summary>Errors are left to the one who reads. False: not sent, there is no connection for a command.</summary>
    async Task<bool> Send(string line, TaskCompletionSource<Answer>? answer = null)
    {
        await sending.WaitAsync();
        try
        {
            if (answer != null)
                lock (answers)
                {
                    if (!Connected)
                        return false;
                    answers.Enqueue(answer);
                }
            await stream!.WriteAsync(Encoding.Latin1.GetBytes(line + "\n"), end);
        }
        catch (Exception e) when (e is IOException or ObjectDisposedException or OperationCanceledException) { }
        finally { sending.Release(); }
        return true;
    }

    void Take(ReadOnlySpan<byte> bytes)
    {
        if (!Connected)
        {
            control += Encoding.Latin1.GetString(bytes);
            var hello = Regex.Match(control, $"\u0001hello (\\S+) (\\S+) (code|free) {word}\n");
            if (!hello.Success)
            {
                control = control[^Math.Min(control.Length, 200)..];
                return;
            }
            bytes = Encoding.Latin1.GetBytes(control[(hello.Index + hello.Length)..]);
            control = "";
            _ = Hello(hello.Groups[1].Value, hello.Groups[2].Value, hello.Groups[3].Value == "free");
        }
        while (bytes.Length > 0)
        {
            int n;
            if (reply > 0)
            {
                n = Math.Min(reply, bytes.Length);
                data.Write(bytes[..n]);
                reply -= n;
            }
            else if (control != "" || bytes[0] == 1)
            {
                n = bytes.IndexOf((byte)'\n') + 1;
                control += Encoding.Latin1.GetString(n > 0 ? bytes[..n] : bytes);
                if (n == 0)
                    return;
                string line = control[1..^1];
                control = "";
                Control(line);
            }
            else
            {
                n = bytes.IndexOf((byte)1) is >= 0 and var at ? at : bytes.Length;
                int skip = (int)Math.Min(twice, n);
                twice -= skip;
                log.Add(bytes[skip..n]);
                arrived();
            }
            bytes = bytes[n..];
        }
    }

    async Task Hello(string version, string session, bool free)
    {
        (Version, this.free, Open, Connected) = (version, free, free, true);
        note($"Connected: OpenSpira {version}, session {session}{(free ? "" : code == "" ? ". Commands need the code from the PSP's menu." : "")}");
        await Send($"watch {(session == log.Session ? $"{session} {log.End}" : "0 0")}");
        if (!free && code != "" && (await Ask("code " + code)).Error is { } error && error != Broken)
        {
            note($"The PSP does not take the code: {error}. The log comes without it, commands do not work.");
            code = "";
        }
    }

    void Control(string line)
    {
        string[] w = line.Split(' ', 2);
        if (w[0] == "log")
        {
            string session = w[1].Split(' ')[0];
            long position = long.Parse(w[1][session.Length..]);
            if (session != log.Session && log.Session != LogMemory.None)
                note("The program on the PSP was started anew: here begins another log.");
            twice = session == log.Session ? Math.Max(0, log.End - position) : 0;
            log.Go(session, position + twice);
        }
        else if (w[0] == "reply")
            reply = int.Parse(w[1]);
        else if (w[0] is "ok" or "error")
        {
            var a = new Answer(data.ToArray(), w[0] == "ok" ? null : w.Length > 1 ? w[1] : "error");
            data.SetLength(0);
            lock (answers)
                if (answers.TryDequeue(out var answer))
                    answer.SetResult(a);
        }
    }

    /// <summary>Sends a command and waits for its answer. Others may be on their way: the PSP answers them in turn.</summary>
    public async Task<Answer> Ask(string line)
    {
        if (line.Length > 1022 || line.Split(' ')[0] is "" or "hello" or "watch") // the last two have no \1ok, and DebugLink sends them itself
            return new([], "no command for the PSP");
        var answer = new TaskCompletionSource<Answer>(TaskCreationOptions.RunContinuationsAsynchronously);
        if (!await Send(line, answer))
            return new([], "not connected");
        var a = await answer.Task;
        if (a.Error == null && line.StartsWith("code "))
            (code, Open) = (line[5..], true);
        return a;
    }

    static async Task<Stream> Connect(string address, CancellationToken end)
    {
        if (address.Equals("USB", StringComparison.OrdinalIgnoreCase))
            address = UsbPort(Registry.LocalMachine) ?? throw new IOException("No PSP with its debugging connection over USB is on this PC. Is it switched on in OpenSpira's menu and the cable plugged in?");
        if (address.StartsWith("COM", StringComparison.OrdinalIgnoreCase) || address.StartsWith(@"\\.\"))
            return Serial(address.StartsWith('\\') ? address : @"\\.\" + address);
        string[] w = address.Split(':');
        var client = new TcpClient { NoDelay = true };
        try { await client.ConnectAsync(w[0], w.Length > 1 ? int.Parse(w[1]) : 7190, end); }
        catch { client.Dispose(); throw; }
        return client.GetStream(); // owns the socket
    }

    /// <summary>The port that the PSP has now: Windows remembers one for each socket of the PC where it was plugged in.</summary>
    public static string? UsbPort(RegistryKey machine)
    {
        using var usb = machine.OpenSubKey(@"SYSTEM\CurrentControlSet\Enum\USB");
        using var present = machine.OpenSubKey(@"HARDWARE\DEVICEMAP\SERIALCOMM");
        var ports = present?.GetValueNames().Select(n => present.GetValue(n) as string).ToHashSet() ?? [];
        return (from device in usb?.GetSubKeyNames() ?? []
                where device.StartsWith("VID_054C&PID_0CDC", StringComparison.OrdinalIgnoreCase)
                from place in usb!.OpenSubKey(device)?.GetSubKeyNames() ?? []
                select usb.OpenSubKey($@"{device}\{place}\Device Parameters")?.GetValue("PortName") as string).FirstOrDefault(p => p != null && ports.Contains(p));
    }

    static FileStream Serial(string name)
    {
        var port = File.OpenHandle(name, FileMode.Open, FileAccess.ReadWrite, FileShare.None, FileOptions.Asynchronous); // CreateFile
        var state = new Dcb { Length = 28, Baud = 115200, Flags = 0x1011 /* binary, DTR and RTS on, no flow control */, Bits = 8, Xon = 17, Xoff = 19 };
        var times = new Timeouts { Interval = uint.MaxValue, PerByte = uint.MaxValue, Constant = uint.MaxValue - 1 }; // a read ends with the first bytes, however few
        if (name.StartsWith(@"\\.\pipe\") || SetCommState(port, ref state) && SetCommTimeouts(port, ref times) && EscapeCommFunction(port, 5 /* SETDTR */))
            return new FileStream(port, FileAccess.ReadWrite, 0);
        using (port)
            throw new IOException($"{name} cannot be used, error {Marshal.GetLastPInvokeError()}.");
    }

    struct Dcb { public uint Length, Baud, Flags; public ushort Reserved, XonLimit, XoffLimit; public byte Bits, Parity, Stop, Xon, Xoff, Error, End, Event; public ushort Reserved1; }
    struct Timeouts { public uint Interval, PerByte, Constant, WritePerByte, WriteConstant; }

    [DllImport("kernel32.dll", SetLastError = true)]
    static extern bool SetCommState(SafeFileHandle port, ref Dcb state);
    [DllImport("kernel32.dll", SetLastError = true)]
    static extern bool SetCommTimeouts(SafeFileHandle port, ref Timeouts times);
    [DllImport("kernel32.dll", SetLastError = true)]
    static extern bool EscapeCommFunction(SafeFileHandle port, int function);
}
