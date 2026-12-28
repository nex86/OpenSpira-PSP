using System.Collections.Concurrent;
using System.Diagnostics;
using System.Text;
using System.Text.RegularExpressions;

namespace FfxPrep;

/// <summary>The window of the debug monitor.</summary>
sealed class MonitorForm : Form
{
    const int Most = 200_000; // lines in the window; the file has them all
    static readonly Color[] Inks = [SystemColors.WindowText, Color.Gray, Color.Firebrick, Color.SteelBlue, Color.White, Color.DarkGreen]; // by Kind
    sealed record Line(Kind Kind, string Text);
    sealed class Lines : ListView
    {
        public event Action? Scrolled;
        public Lines() => DoubleBuffered = true;
        protected override void WndProc(ref Message m)
        {
            base.WndProc(ref m);
            if (m.Msg is 0x100 or 0x115 or 0x20A) // WM_KEYDOWN, WM_VSCROLL, WM_MOUSEWHEEL
                Scrolled?.Invoke();
        }
    }

    readonly TextBox address = Box("the PSP's IP address, or USB"), code = Box("only for commands"), folder = Box(""), filter = Box("only lines with this text"), command = Box("a command for the PSP");
    readonly Button connect = Push("Connect"), open = Push("Open folder"), shot = Push("Screenshot"), send = Push("Send");
    readonly CheckBox save = new() { Text = "Save live to", Checked = true, AutoSize = true, Anchor = AnchorStyles.Left }, states = new() { Text = "Show state lines", AutoSize = true, Anchor = AnchorStyles.Left };
    readonly Label status = new() { AutoSize = true, Dock = DockStyle.Fill, UseMnemonic = false, Margin = new Padding(3, 7, 3, 7) };
    readonly LinkLabel fault = new() { AutoSize = true, Dock = DockStyle.Fill, UseMnemonic = false, Visible = false, Padding = new Padding(6), BackColor = Color.Firebrick, LinkColor = Color.White, ActiveLinkColor = Color.White };
    readonly FlowLayoutPanel state = new() { AutoSize = true, Dock = DockStyle.Fill };
    readonly Lines list = new() { Dock = DockStyle.Fill, View = View.Details, VirtualMode = true, OwnerDraw = true, FullRowSelect = true, HeaderStyle = ColumnHeaderStyle.None, Font = new Font("Consolas", 9) };
    readonly System.Windows.Forms.Timer tick = new() { Interval = 100 };
    readonly ConcurrentQueue<Line> arrived = new();
    readonly DebugMonitor monitor;
    readonly List<Line> all = [];
    List<Line> shown = [];
    CancellationTokenSource? running;
    (bool On, string Folder) saved;
    int longest = 1;
    bool follow = true; // new lines scroll the list, unless the user has scrolled up

    static TextBox Box(string hint) => new() { PlaceholderText = hint, Dock = DockStyle.Fill, Anchor = AnchorStyles.Left | AnchorStyles.Right };
    static Button Push(string text) => new() { Text = text, AutoSize = true, Anchor = AnchorStyles.Left | AnchorStyles.Right };
    static Label Name_(string text) => new() { Text = text, AutoSize = true, Anchor = AnchorStyles.Left };

    public MonitorForm()
    {
        Text = "OpenSpira PSP Debug monitor";
        AutoScaleMode = AutoScaleMode.Dpi;
        ClientSize = new Size(1000, 720);
        MinimumSize = new Size(760, 480);
        StartPosition = FormStartPosition.CenterScreen;
        var grid = new TableLayoutPanel { Dock = DockStyle.Fill, ColumnCount = 6, Padding = new Padding(10) };
        foreach (int share in new[] { 0, 60, 0, 40, 0, 0 })
            grid.ColumnStyles.Add(share > 0 ? new ColumnStyle(SizeType.Percent, share) : new ColumnStyle());
        int column = 0;
        foreach (var (control, columns) in new (Control, int)[] {
            (Name_("Address"), 1), (address, 1), (Name_("Code"), 1), (code, 1), (connect, 1), (shot, 1),
            (save, 1), (folder, 3), (open, 2),
            (status, 6), (fault, 6), (state, 6),
            (Name_("Filter"), 1), (filter, 3), (states, 2),
            (list, 6),
            (Name_("Command"), 1), (command, 3), (send, 1) })
        {
            if (column == 0)
                grid.RowStyles.Add(control == list ? new RowStyle(SizeType.Percent, 100) : new RowStyle());
            grid.Controls.Add(control, column, grid.RowStyles.Count - 1);
            grid.SetColumnSpan(control, columns);
            column = (column + columns) % 6;
        }
        Controls.Add(grid);
        list.Columns.Add("");
        monitor = new((kind, text) => arrived.Enqueue(new(kind, text)));
        (address.Text, code.Text, folder.Text) = DebugSettings.Load();

        connect.Click += (_, _) => { if (running == null) Connect(); else running.Cancel(); };
        Enter(address, Connect);
        Enter(code, () => { if (running == null) Connect(); else { Send("code " + code.Text.Trim(), "code"); Remember(); } });
        Enter(folder, Save);
        Enter(command, SendCommand);
        send.Click += (_, _) => SendCommand();
        shot.Click += (_, _) => Screenshot();
        save.CheckedChanged += (_, _) => Save();
        folder.Leave += (_, _) => Save();
        open.Click += (_, _) => Try(() => Process.Start("explorer.exe", $"\"{Directory.CreateDirectory(folder.Text).FullName}\""));
        fault.LinkClicked += (_, _) => Try(() => Process.Start(new ProcessStartInfo(monitor.LastReport!) { UseShellExecute = true }));
        filter.TextChanged += (_, _) => Choose();
        states.CheckedChanged += (_, _) => Choose();
        list.RetrieveVirtualItem += (_, e) => e.Item = new ListViewItem(shown[e.ItemIndex].Text);
        list.DrawSubItem += (_, e) => Draw(e.Graphics!, e.Bounds, shown[e.ItemIndex], e.Item!.Selected);
        list.Resize += (_, _) => Fit();
        list.Scrolled += () => follow = list.VirtualListSize == 0 || list.GetItemRect(list.VirtualListSize - 1).Bottom <= list.ClientSize.Height;
        list.KeyDown += (_, e) =>
        {
            if (e.KeyData == (Keys.Control | Keys.C) && list.SelectedIndices.Count > 0)
                Clipboard.SetText(string.Join("\r\n", list.SelectedIndices.Cast<int>().Select(i => shown[i].Text)));
        };
        tick.Tick += (_, _) => Take();
        tick.Start();
        FormClosing += (_, _) => { tick.Stop(); running?.Cancel(); monitor.Save(false, folder.Text); };
        Save();

        static void Enter(TextBox box, Action done) => box.KeyDown += (_, e) => { if (e.KeyCode == Keys.Enter) { e.SuppressKeyPress = true; done(); } };
        void SendCommand() { Send(command.Text.Trim()); command.Clear(); }
    }

    void Try(Action what)
    {
        try { what(); }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or ArgumentException or NotSupportedException or System.ComponentModel.Win32Exception) { arrived.Enqueue(new(Kind.Fault, e.Message)); }
    }

    void Remember() => Try(new DebugSettings(address.Text.Trim(), code.Text.Trim(), folder.Text).Store);

    void Save()
    {
        if (saved == (saved = (save.Checked, folder.Text)))
            return;
        monitor.Save(save.Checked, folder.Text);
        Remember();
    }

    async void Connect()
    {
        string to = address.Text.Trim(), with = code.Text.Trim();
        if (to == "")
            return;
        Remember();
        (running, connect.Text, address.Enabled, fault.Visible) = (new(), "Disconnect", false, false);
        await Task.Run(() => monitor.Run(to, with, DebugRelay.Port, running.Token));
        running = null;
        if (!IsDisposed)
            (connect.Text, address.Enabled) = ("Connect", true);
    }

    /// <summary>null: there was an error, which the list tells.</summary>
    async Task<byte[]?> Ask(string line, string shown)
    {
        arrived.Enqueue(new(Kind.Answer, "> " + shown));
        var a = await monitor.Link.Ask(line);
        if (a.Error != null)
            arrived.Enqueue(new(Kind.Fault, "error: " + a.Error));
        return a.Error == null ? a.Data : null;
    }

    async void Send(string line, string? shown = null)
    {
        if (await Ask(line, shown ?? line) is not { } data)
            return;
        bool text = data.All(b => b >= ' ' || b is 9 or 10 or 13);
        foreach (string l in (text ? Encoding.Latin1.GetString(data) + "\nok" : $"ok, {data.Length} bytes that are no text").Split('\n', StringSplitOptions.RemoveEmptyEntries))
            arrived.Enqueue(new(Kind.Answer, l));
    }

    /// <summary>The answer is a line "shot width height format bytes" and the rows; formats as in pspdisplay.h: 5650, 5551, 4444, 8888, red in the lowest bits.</summary>
    async void Screenshot()
    {
        if (await Ask("shot", "shot") is not { } data)
            return;
        int start = Array.IndexOf(data, (byte)'\n') + 1;
        var head = Regex.Match(Encoding.Latin1.GetString(data, 0, start), @"^shot (\d+) (\d+) ([0-3]) \d+\n$");
        int[] n = [.. head.Groups.Values.Skip(1).Select(g => int.Parse(g.Value))]; // width, height, format
        int size = head.Success && n[2] == 3 ? 4 : 2;
        if (!head.Success || data.Length - start != n[0] * n[1] * size)
        {
            arrived.Enqueue(new(Kind.Fault, "The answer is no picture."));
            return;
        }
        int[] bits = new[] { new[] { 5, 6, 5 }, [5, 5, 5], [4, 4, 4], [8, 8, 8] }[n[2]];
        using var picture = new Bitmap(n[0], n[1]);
        for (int i = 0, at = start; at < data.Length; i++, at += size)
        {
            int v = size == 4 ? BitConverter.ToInt32(data, at) : BitConverter.ToUInt16(data, at);
            int Next(int b) { int c = v & (1 << b) - 1; v >>= b; return c * 255 / ((1 << b) - 1); }
            picture.SetPixel(i % n[0], i / n[0], Color.FromArgb(Next(bits[0]), Next(bits[1]), Next(bits[2])));
        }
        Try(() =>
        {
            string path = monitor.NewFile(".png");
            picture.Save(path, System.Drawing.Imaging.ImageFormat.Png);
            arrived.Enqueue(new(Kind.Answer, "The screenshot is in " + path));
        });
    }

    bool Wanted(Line l) => l.Kind is Kind.Note or Kind.Report or Kind.Answer || (l.Kind != Kind.State || states.Checked) && l.Text.Contains(filter.Text, StringComparison.OrdinalIgnoreCase);

    void Take()
    {
        var link = monitor.Link;
        status.Text = (running == null ? "Not connected. Address: the one in OpenSpira's menu on the PSP, or USB for the cable." : !link.Connected ? $"Not connected to {address.Text}, trying..." : $"Connected to {address.Text}, OpenSpira {link.Version}{(link.Open ? "" : ". Commands need the code")}.")
            + (monitor.SavedIn is { } file ? $"  Log: {file}" : "");
        status.ForeColor = running == null ? SystemColors.ControlText : link.Connected ? Color.DarkGreen : Color.Firebrick;
        state.Enabled = link.Connected;
        if (arrived.IsEmpty)
            return;
        string newest = "";
        while (arrived.TryDequeue(out var line))
        {
            all.Add(line);
            if (Wanted(line))
                shown.Add(line);
            longest = Math.Max(longest, line.Text.Length);
            if (line.Kind == Kind.State)
                newest = line.Text;
            if (line.Kind == Kind.Report)
                (fault.Text, fault.Visible) = (line.Text, true);
        }
        if (newest != "")
            Tell(newest);
        if (all.Count > Most)
        {
            all.RemoveRange(0, all.Count - Most * 3 / 4);
            Choose();
        }
        list.VirtualListSize = shown.Count;
        Fit();
    }

    /// <summary>Makes the list anew; the line at its top stays there.</summary>
    void Choose()
    {
        var stays = list.TopItem is { } first ? shown[first.Index] : null;
        int at = 0;
        shown = [];
        foreach (var line in all)
        {
            if (ReferenceEquals(line, stays))
                at = shown.Count;
            if (Wanted(line))
                shown.Add(line);
        }
        list.SelectedIndices.Clear();
        list.VirtualListSize = shown.Count;
        if (at < shown.Count)
            list.TopItem = list.Items[at];
        list.Invalidate();
        Fit();
    }

    void Fit()
    {
        int width = Math.Clamp(longest * TextRenderer.MeasureText("0000000000", list.Font, Size.Empty, TextFormatFlags.NoPadding).Width / 10 + 8, list.ClientSize.Width, 30000);
        if (list.Columns[0].Width != width)
            list.Columns[0].Width = width;
        if (follow && list.VirtualListSize > 0)
            list.EnsureVisible(list.VirtualListSize - 1);
    }

    /// <summary>The pairs key=value of a state line, whatever they are; a value may have spaces.</summary>
    void Tell(string line)
    {
        var pairs = Regex.Matches(line, @"([^\s=]+)=(.*?)(?= [^\s=]+=|$)");
        while (state.Controls.Count < pairs.Count)
            state.Controls.Add(new Label { AutoSize = true, MinimumSize = new Size(LogicalToDeviceUnits(70), 0), UseMnemonic = false });
        for (int i = 0; i < state.Controls.Count; i++)
            if (state.Controls[i].Visible = i < pairs.Count)
                state.Controls[i].Text = $"{pairs[i].Groups[1]}\n{pairs[i].Groups[2]}";
    }

    void Draw(Graphics g, Rectangle at, Line line, bool selected)
    {
        using var paper = new SolidBrush(selected ? SystemColors.Highlight : line.Kind == Kind.Report ? Color.Firebrick : SystemColors.Window);
        g.FillRectangle(paper, at);
        TextRenderer.DrawText(g, line.Text, list.Font, at, selected ? SystemColors.HighlightText : Inks[(int)line.Kind], TextFormatFlags.NoPrefix | TextFormatFlags.SingleLine | TextFormatFlags.VerticalCenter | TextFormatFlags.NoPadding);
    }
}
