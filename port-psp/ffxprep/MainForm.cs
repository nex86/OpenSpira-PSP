namespace FfxPrep;

sealed class MainForm : Form
{
    readonly TextBox iso = Path_(), to = Path_(), vbf = Path_();
    readonly Button isoPick = Pick(), toPick = Pick(), vbfPick = Pick();
    readonly CheckBox game = Check("Prepare PS2 game data", true), ps2 = Check("Convert PS2 movies", true), hd = Check("Convert HD Remaster movies", false),
        originals = Check("Include the original PS2 movies (IPU, 2.5 GB) even if they are converted", true),
        categories = Check("Put it into a category of the plugin Game Categories Lite (optional)", false),
        every = Check("Compare every byte of game data that is already there (slow)", false),
        graphics = Check("Adapt graphics for the PSP's wide screen (PSP.BIN)", true);
    readonly ComboBox category = new() { Dock = DockStyle.Fill, Anchor = AnchorStyles.Left | AnchorStyles.Right };
    readonly Label resolved = Text_(), program = Text_(), space = Text_(), step = Text_(), quality = Text_();
    readonly ProgressBar bar = new() { Dock = DockStyle.Fill, Maximum = 1000, Height = 18 };
    readonly TextBox log = new() { Dock = DockStyle.Fill, Multiline = true, ReadOnly = true, ScrollBars = ScrollBars.Vertical, TabStop = false };
    readonly Button start = new() { Text = "Start", AutoSize = true, MinimumSize = new Size(110, 30) };
    readonly Button advanced = new() { Text = "Advanced settings...", AutoSize = true }, debug = new() { Text = "Debug monitor...", AutoSize = true, Anchor = AnchorStyles.Left | AnchorStyles.Right },
        install = new() { Text = "Install latest OpenSpira only", AutoSize = true, Anchor = AnchorStyles.Left | AnchorStyles.Right };
    MonitorForm? monitor;
    readonly System.Windows.Forms.Timer wait = new() { Interval = 400 };
    CancellationTokenSource? running;
    Rates? rates; // null: not chosen, those of the movies on the memory stick or the usual ones
    int plan;
    string? wish; // the category that was chosen, also while its memory stick is not there
    bool stick, there; // the chosen folder is a memory stick; it exists

    static TextBox Path_() => new() { Dock = DockStyle.Fill, Anchor = AnchorStyles.Left | AnchorStyles.Right };
    static Button Pick() => new() { Text = "Browse...", AutoSize = true };
    static CheckBox Check(string text, bool on) => new() { Text = text, Checked = on, AutoSize = true };
    static Label Text_() => new() { AutoSize = true, Dock = DockStyle.Fill, UseMnemonic = false };

    public MainForm(string[] files)
    {
        Text = "OpenSpira PSP Gamedata Prepare Tool";
        AutoScaleMode = AutoScaleMode.Dpi;
        ClientSize = new Size(760, 755);
        MinimumSize = new Size(640, 715);
        StartPosition = FormStartPosition.CenterScreen;
        AllowDrop = true;
        var grid = new TableLayoutPanel { Dock = DockStyle.Fill, ColumnCount = 3, Padding = new Padding(10) };
        grid.ColumnStyles.Add(new ColumnStyle());
        grid.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100));
        grid.ColumnStyles.Add(new ColumnStyle());
        Row("Disc image (ISO)", iso, isoPick);
        Row("Memory stick or folder", to, toPick);
        Row("", categories, null);
        Row("Category", category, null);
        Row("", resolved, null);
        Row("OpenSpira", program, install);
        Row("", game, null);
        Row("", every, null);
        Row("", graphics, null);
        Row("", ps2, null);
        Row("", hd, null);
        Row("FFX_Data.VBF", vbf, vbfPick);
        Row("Movie quality", quality, advanced);
        Row("", originals, null);
        Row("", space, null);
        Row("", bar, start);
        Row("", step, debug);
        grid.RowStyles.Add(new RowStyle(SizeType.Percent, 100));
        grid.Controls.Add(log, 0, grid.RowCount);
        grid.SetColumnSpan(log, 3);
        Controls.Add(grid);

        isoPick.Click += (_, _) => PickFile(iso, "Disc images (*.iso)|*.iso|All files|*.*");
        vbfPick.Click += (_, _) => PickFile(vbf, "FFX_Data.VBF|*.vbf|All files|*.*");
        toPick.Click += (_, _) =>
        {
            using var d = new FolderBrowserDialog { Description = "The PSP's memory stick, or the folder OPENSPIRA", UseDescriptionForTitle = true, InitialDirectory = to.Text };
            if (d.ShowDialog(this) == DialogResult.OK)
                to.Text = d.SelectedPath;
        };
        foreach (var t in new[] { iso, vbf })
            t.TextChanged += (_, _) => Changed();
        to.TextChanged += (_, _) => { Categories(); Changed(); };
        category.TextChanged += (_, _) => Changed();
        categories.CheckedChanged += (_, _) => Changed();
        space.Font = new Font(FontFamily.GenericMonospace, Font.Size);
        foreach (var c in new[] { game, originals, ps2, hd })
            c.CheckedChanged += (_, _) => Changed();
        advanced.Click += (_, _) =>
        {
            using var d = new AdvancedForm(InUse());
            if (d.ShowDialog(this) == DialogResult.OK)
            {
                rates = d.Rates;
                Changed();
            }
        };
        debug.Click += (_, _) =>
        {
            if (monitor?.IsDisposed != false)
                (monitor = new()).Show();
            monitor.Activate();
        };
        start.Click += (_, _) => { if (running != null) { running.Cancel(); start.Enabled = false; } else Begin(false); };
        install.Click += (_, _) => Begin(true);
        Activated += (_, _) => // the PSP was connected, or a new version unpacked
        {
            if (running != null)
                return;
            if (there != Directory.Exists(Target))
                Categories();
            Changed();
        };
        wait.Tick += (_, _) => { wait.Stop(); Store(); Estimate(); };
        DragEnter += (_, e) => e.Effect = running == null && e.Data?.GetDataPresent(DataFormats.FileDrop) == true ? DragDropEffects.Copy : DragDropEffects.None;
        DragDrop += (_, e) => Take(e.Data?.GetData(DataFormats.FileDrop) as string[] ?? []);
        FormClosing += (_, e) =>
        {
            Store();
            if (running == null)
                return;
            running.Cancel();
            e.Cancel = true; // it closes when the work has ended
            closing = true;
        };
        program.Margin = quality.Margin = new Padding(3, 7, 3, 7);
        Restore();
        Take(files);
        Changed();

        void Row(string name, Control c, Control? button)
        {
            int row = grid.RowCount++;
            grid.RowStyles.Add(new RowStyle(SizeType.AutoSize));
            grid.Controls.Add(new Label { Text = name, AutoSize = true, Anchor = AnchorStyles.Left, Margin = new Padding(3, 7, 3, 3) }, 0, row);
            grid.Controls.Add(c, 1, row);
            if (button != null)
                grid.Controls.Add(button, 2, row);
            else
                grid.SetColumnSpan(c, 2);
        }
    }
    bool closing;

    /// <summary>Dropped files and folders go where they belong.</summary>
    void Take(string[] files)
    {
        foreach (string f in files)
            if (Directory.Exists(f))
                to.Text = f;
            else if (f.EndsWith(".vbf", StringComparison.OrdinalIgnoreCase))
                (vbf.Text, hd.Checked) = (f, true);
            else
                iso.Text = f;
        if (to.Text == "" && iso.Text != "")
            to.Text = Path.GetDirectoryName(Path.GetFullPath(iso.Text));
    }

    static string Clean(TextBox box) => box.Text.Trim(' ', '"');
    string Target => Clean(to);

    void Restore()
    {
        var s = Settings.Load(out string? note);

        wish = s.Category;
        (iso.Text, vbf.Text) = (s.Iso, s.Vbf);
        (game.Checked, every.Checked, graphics.Checked, ps2.Checked, hd.Checked, originals.Checked) = (s.GameData, s.EveryByte, s.PspGraphics, s.Ps2Movies, s.HdMovies, s.OriginalMovies);
        if (s is { VideoKbit: { } v, AudioKbit: { } a })
            rates = new(Math.Clamp(v, Rates.LeastVideo, Rates.MostVideo), Math.Clamp(a, Rates.LeastSound, Rates.MostSound));
        to.Text = s.Target;
        if (note != null)
            log.AppendText(note + Environment.NewLine);
    }

    void Store()
    {
        var s = new Settings
        {
            Iso = Clean(iso), Target = Target, Category = wish, Vbf = Clean(vbf), GameData = game.Checked, EveryByte = every.Checked, PspGraphics = graphics.Checked, Ps2Movies = ps2.Checked,
            HdMovies = hd.Checked, OriginalMovies = originals.Checked, VideoKbit = rates?.Video, AudioKbit = rates?.Sound,
        };
        if (unsaved != (unsaved = !s.Store()) && unsaved)
            log.AppendText($"The settings cannot be saved in {Settings.FileName}." + Environment.NewLine);
    }
    bool unsaved;

    /// <summary>The categories on the memory stick. Not everybody has the plugin: without a tick OpenSpira goes to PSP\GAME\OPENSPIRA. The tick is set only
    /// when OpenSpira lies in a category already.</summary>
    void Categories()
    {
        string typed = category.Text;
        stick = false;
        there = Directory.Exists(Target);
        category.Items.Clear();
        try
        {
            if (there && Destination.IsStick(Target))
            {
                stick = true;
                category.Items.AddRange([.. Destination.Categories(Target)]);
                if (Destination.Present(Target) is { } old)
                    (categories.Checked, typed) = (old != "", old);
                else if (wish != null)
                    (categories.Checked, typed) = (true, wish);
            }
        }
        catch (Exception e) when (e is ArgumentException or IOException or NotSupportedException or UnauthorizedAccessException) { }
        if (!stick)
            categories.Checked = false;
        category.Text = typed;
    }

    void PickFile(TextBox box, string filter)
    {
        using var d = new OpenFileDialog { Filter = filter, FileName = box.Text };
        if (d.ShowDialog(this) == DialogResult.OK)
            box.Text = d.FileName;
    }

    string Resolved() => Destination.Resolve(Target, categories.Checked ? category.Text : "");

    Options Chosen() => new(iso.Text.Trim(' ', '"') is { Length: > 0 } f ? f : null, Resolved(), game.Checked, ps2.Checked, hd.Checked ? vbf.Text.Trim(' ', '"') : null, every.Checked, originals.Checked, null, rates, Graphics: graphics.Checked);

    Rates InUse()
    {
        try { return rates ?? (Target == "" ? null : Rates.Present(new Destination(Resolved()))) ?? Rates.Default; }
        catch (Exception e) when (e is ArgumentException or IOException or NotSupportedException or UnauthorizedAccessException) { return Rates.Default; }
    }

    void Changed()
    {
        vbf.Enabled = vbfPick.Enabled = hd.Checked;
        categories.Enabled = stick;
        category.Enabled = stick && categories.Checked;
        every.Enabled = originals.Enabled = game.Checked;
        if (stick)
            wish = categories.Checked ? category.Text.Trim() : null;
        var latest = Bundle.Latest();
        install.Enabled = latest != null;
        program.Text = latest == null ? "Missing: the folder OPENSPIRA is not next to this program. Only data can be prepared." : $"Latest version: {latest.Name}";
        try
        {
            if (latest != null && Target != "")
                program.Text += Bundle.Load(Resolved()) is not { } old ? ". Not installed yet" : old.Build == latest.Build ? ", installed" : $". Installed: {old.Name}";
            resolved.Text = to.Text == "" ? "Choose the memory stick or a folder." : Missing() is { } drive ? drive : categories.Checked && category.Text.Trim() == "" ? "Choose a category or type the name of a new one." : "Goes to " + Resolved();
            if (Target != "" && Destination.Second(Target, Resolved()) is { } note)
                resolved.Text += "\n" + note;
        }
        catch (Exception e) when (e is ArgumentException or IOException or NotSupportedException) { resolved.Text = "This folder's name cannot be used."; }
        quality.Text = InUse().ToString();
        quality.Enabled = advanced.Enabled = ps2.Checked || hd.Checked;
        space.Text = "";
        wait.Stop();
        wait.Start();
    }

    /// <summary>A sentence when the drive of the chosen folder is not there: the paths are remembered, the PSP is not always connected.</summary>
    string? Missing() => Path.GetPathRoot(Path.GetFullPath(Target)) is { Length: > 0 } drive && !Directory.Exists(drive) ? $"{drive} is not there. Connect the PSP with USB first, or choose another folder." : null;

    async void Estimate()
    {
        int mine = ++plan;
        if (running != null || to.Text == "" || iso.Text == "" && (game.Checked || ps2.Checked) || hd.Checked && vbf.Text == "")
            return;
        string text;
        bool enough = true;
        try
        {
            var o = Chosen();
            var p = await Task.Run(() => Preparer.Plan(o));
            text = p.Table(Path.GetPathRoot(o.To) ?? "") + (o.Ps2 || o.Vbf != null ? $"\r\nThe movies need 1 GB for a while on {Path.GetPathRoot(Path.GetTempPath())}" + (Tools.Ready() ? "" : "; FFmpeg is loaded once (114 MB)") : "");
            enough = p.Fits;
        }
        catch (Exception e) when (e is IOException or InvalidDataException or UnauthorizedAccessException or ArgumentException or NotSupportedException) { text = e.Message; }
        if (mine == plan && running == null)
            (space.Text, space.ForeColor) = (text, enough ? SystemColors.ControlText : Color.Firebrick);
    }

    /// <summary>only: OpenSpira itself without the game's data and movies, which needs no disc image.</summary>
    async void Begin(bool only)
    {
        Control[] fixedNow = [iso, to, categories, category, vbf, isoPick, toPick, vbfPick, game, originals, ps2, hd, every, graphics, advanced, install];
        Options o;
        try
        {
            if ((Target == "" ? "Choose the memory stick or a folder first." : categories.Checked && category.Text.Trim() == "" ? "Choose a category first, or switch it off."
                : Missing() ?? (only ? null : hd.Checked && Clean(vbf) == "" ? "Choose FFX_Data.VBF first." : Clean(iso) == "" && (game.Checked || ps2.Checked) ? "Choose the disc image (ISO) first." : null)) is { } first)
            {
                step.Text = first;
                return;
            }
            o = Chosen();
            if (only)
                o = o with { Iso = null, Game = false, Ps2 = false, Vbf = null };
        }
        catch (Exception e) when (e is ArgumentException or IOException or NotSupportedException) { step.Text = e.Message; return; }
        Store();
        running = new CancellationTokenSource();
        start.Text = "Cancel";
        log.Clear();
        foreach (var c in fixedNow)
            c.Enabled = false;
        void Ui(Action a) => BeginInvoke(a);
        var job = new Job(running.Token, s => Ui(() => step.Text = s), s => Ui(() => log.AppendText(s + Environment.NewLine)), p => Ui(() => bar.Value = (int)(p * 1000)));
        bool? good = null; // null: stopped
        string trouble = "";
        try { good = await Task.Run(() => Preparer.Run(o, job)); }
        catch (OperationCanceledException) { Ui(() => step.Text = "Stopped. What is finished stays; Start goes on from here."); }
        catch (Exception e)
        {
            string text = e is IOException or InvalidDataException or UnauthorizedAccessException ? e.Message : e.ToString();
            Ui(() => { step.Text = "It did not work."; log.AppendText(text + Environment.NewLine); });
            (good, trouble) = (false, e.Message);
        }
        running.Dispose();
        running = null;
        foreach (var c in fixedNow)
            c.Enabled = true;
        Categories();
        (start.Text, start.Enabled) = ("Start", true);
        Changed();
        if (closing)
            Close();
        else if (good is { } g)
            Ui(() => Finished(o, only, g, trouble)); // behind the last lines of the report
    }

    /// <summary>The work can take an hour: a window of its own tells that it has ended. Not when it was stopped.</summary>
    void Finished(Options o, bool only, bool good, string trouble)
    {
        string heading, text;
        if (trouble != "")
            (heading, text) = ("It did not work.", trouble + "\n\nWhat is finished stays. Start again to go on from there.");
        else
        {
            var there = Bundle.Load(o.To);
            bool stick = Path.GetPathRoot(Path.GetFullPath(o.To)) is { Length: 3 } root && new DriveInfo(root).DriveType == DriveType.Removable;
            heading = !good ? "Everything is copied, but some movies failed." : only ? "OpenSpira is installed." : "Everything is copied.";
            text = (there == null ? "" : $"OpenSpira {there.Name}\n") + o.To + (good ? "" : "\n\nThe report in the window names the movies. Start again to try them once more.")
                + (stick ? "\n\nEject the memory stick in Windows before you take it out or leave the PSP's USB mode." : "");
        }
        TaskDialog.ShowDialog(this, new TaskDialogPage
        {
            Caption = Text, Heading = heading, Text = text, Icon = trouble != "" ? TaskDialogIcon.Error : good ? TaskDialogIcon.Information : TaskDialogIcon.Warning,
            Buttons = { TaskDialogButton.OK }, SizeToContent = true, AllowCancel = true,
        });
    }
}
