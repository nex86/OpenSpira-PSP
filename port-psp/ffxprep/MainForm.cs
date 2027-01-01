namespace FfxPrep;

sealed class MainForm : Form
{
    readonly TextBox iso = Path_(), to = Path_(), vbf = Path_();
    readonly Button isoPick = Pick(), toPick = Pick(), vbfPick = Pick();
    readonly CheckBox mode1000 = Check("PSP-1000 mode: makes the settings that a PSP-1000 needs (optimized assets, original movies)", false);
    readonly CheckBox game = Check("Prepare PS2 game data", true), hd = Check("Convert HD Remaster movies", false),
        originals = Check("Include the original PS2 movies (IPU, 2.5 GB) even where there are HD movies", true),
        categories = Check("Put it into a category of the plugin Game Categories Lite (optional)", false),
        every = Check("Compare every byte of game data that is already there (slow)", false),
        graphics = Check("Adapt graphics for the PSP's wide screen (PSP.BIN)", true),
        optimize = Check("Optimize assets for PSP (required for PSP-1000)", false);
    readonly RadioButton for1000 = new() { Text = "for PSP-1000: smaller textures for all figures, needs the least memory", AutoSize = true, Checked = true },
        for2000 = new() { Text = "for PSP-2000/3000: only where it makes no visible difference", AutoSize = true };
    readonly FlowLayoutPanel kinds = new() { AutoSize = true, FlowDirection = FlowDirection.TopDown, WrapContents = false, Margin = new Padding(20, 0, 3, 3), Visible = false };
    readonly ComboBox category = new() { Dock = DockStyle.Fill, Anchor = AnchorStyles.Left | AnchorStyles.Right };
    readonly ComboBox format = new() { DropDownStyle = ComboBoxStyle.DropDownList, Dock = DockStyle.Fill, Anchor = AnchorStyles.Left | AnchorStyles.Right };
    readonly Label discs = Text_(), resolved = Text_(), program = Text_(), space = Text_(), step = Text_(), quality = Text_();
    readonly ProgressBar bar = new() { Dock = DockStyle.Fill, Maximum = 1000, Height = 18 };
    readonly TextBox log = new() { Dock = DockStyle.Fill, Multiline = true, ReadOnly = true, ScrollBars = ScrollBars.Vertical, TabStop = false };
    readonly Button start = new() { Text = "Start", AutoSize = true, MinimumSize = new Size(110, 30) };
    readonly Button advanced = new() { Text = "Advanced settings...", AutoSize = true }, debug = new() { Text = "Debug monitor...", AutoSize = true, Anchor = AnchorStyles.Left | AnchorStyles.Right },
        install = new() { Text = "Install latest OpenSpira only", AutoSize = true, Anchor = AnchorStyles.Left | AnchorStyles.Right };
    MonitorForm? monitor;
    readonly System.Windows.Forms.Timer wait = new() { Interval = 400 };
    CancellationTokenSource? running;
    bool? pmf; // the movies' format; null: not chosen, that of the movies on the memory stick or MP4
    bool showing; // the program sets the list, not the user
    Rates? rates; // null: not chosen, those of the movies on the memory stick or the usual ones
    int plan;
    /// <summary>The player's own settings while the PSP-1000 mode has its own; they come back with its end.</summary>
    (bool Game, bool Graphics, bool Optimize, bool For1000, bool Originals)? own;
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
        ClientSize = new Size(760, 885);
        MinimumSize = new Size(640, 845);
        StartPosition = FormStartPosition.CenterScreen;
        AllowDrop = true;
        var grid = new TableLayoutPanel { Dock = DockStyle.Fill, ColumnCount = 3, Padding = new Padding(10) };
        grid.ColumnStyles.Add(new ColumnStyle());
        grid.ColumnStyles.Add(new ColumnStyle(SizeType.Percent, 100));
        grid.ColumnStyles.Add(new ColumnStyle());
        Row("Disc images (ISO)", iso, isoPick);
        Row("", discs, null);
        Row("Memory stick or folder", to, toPick);
        Row("", categories, null);
        Row("Category", category, null);
        Row("", resolved, null);
        Row("OpenSpira", program, install);
        Row("", mode1000, null);
        Row("", game, null);
        Row("", every, null);
        Row("", graphics, null);
        Row("", optimize, null);
        kinds.Controls.AddRange([for1000, for2000]);
        Row("", kinds, null);
        Row("", hd, null);
        Row("FFX_Data.VBF", vbf, vbfPick);
        format.Items.AddRange(["MP4: H.264 and AAC", "PMF: H.264 and ATRAC3plus, as in PSP games (needs at3tool.exe)"]);
        Row("Movie format", format, null);
        Row("Movie quality", quality, advanced);
        Row("", originals, null);
        Row("", space, null);
        Row("", bar, start);
        Row("", step, debug);
        grid.RowStyles.Add(new RowStyle(SizeType.Percent, 100));
        grid.Controls.Add(log, 0, grid.RowCount);
        grid.SetColumnSpan(log, 3);
        Controls.Add(grid);

        isoPick.Click += (_, _) => PickFile(iso, "Disc images (*.iso)|*.iso|All files|*.*", true);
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
        foreach (var c in new[] { game, originals, hd, optimize })
            c.CheckedChanged += (_, _) => Changed();
        for1000.CheckedChanged += (_, _) => Changed();
        format.SelectedIndexChanged += (_, _) =>
        {
            if (showing)
                return;
            pmf = format.SelectedIndex == 1;
            Changed();
        };
        mode1000.CheckedChanged += (_, _) => Mode();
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

    /// <summary>A PSP-1000 needs the smaller assets, and it gets the disc's own movies in any case. Whether the HD movies are added stays the user's choice.</summary>
    void Mode()
    {
        if (mode1000.Checked)
        {
            own ??= Kinds;
            Kinds = (true, true, true, true, true);
        }
        else if (own is { } before)
        {
            own = null;
            Kinds = before;
        }
        Changed();
    }

    (bool Game, bool Graphics, bool Optimize, bool For1000, bool Originals) Kinds
    {
        get => (game.Checked, graphics.Checked, optimize.Checked, for1000.Checked, originals.Checked);
        set
        {
            (game.Checked, graphics.Checked, optimize.Checked, originals.Checked) = (value.Game, value.Graphics, value.Optimize, value.Originals);
            (for1000.Checked, for2000.Checked) = (value.For1000, !value.For1000);
        }
    }

    /// <summary>Dropped files and folders go where they belong.</summary>
    void Take(string[] files)
    {
        var images = new List<string>();
        foreach (string f in files)
            if (Directory.Exists(f))
                to.Text = f;
            else if (f.EndsWith(".vbf", StringComparison.OrdinalIgnoreCase))
                (vbf.Text, hd.Checked) = (f, true);
            else
                images.Add(f);
        if (images.Count > 0)
            iso.Text = Together(images);
        if (to.Text == "" && images.Count > 0)
            to.Text = Path.GetDirectoryName(Path.GetFullPath(images[0]));
    }

    static string Clean(TextBox box) => box.Text.Trim(' ', '"');

    /// <summary>One path as it is, several as Windows writes them: "C:\a.iso" "C:\b.iso".</summary>
    static string Together(IReadOnlyList<string> files) => files.Count == 1 ? files[0] : string.Join(' ', files.Select(f => $"\"{f}\""));
    string[] Images => [.. iso.Text.Split('"').Select(p => p.Trim()).Where(p => p != "").Distinct(StringComparer.OrdinalIgnoreCase)];
    string Target => Clean(to);

    void Restore()
    {
        var s = Settings.Load(out string? note);

        wish = s.Category;
        (iso.Text, vbf.Text) = (Together([s.Iso, .. s.MoreIsos ?? []]), s.Vbf);
        (every.Checked, hd.Checked) = (s.EveryByte, s.HdMovies);
        Kinds = (s.GameData, s.PspGraphics, s.Optimize, s.OptimizeFor1000, s.OriginalMovies);
        mode1000.Checked = s.Psp1000;
        if (s is { VideoKbit: { } v, AudioKbit: { } a })
            rates = new(Math.Clamp(v, Rates.LeastVideo, Rates.MostVideo), Math.Clamp(a, Rates.LeastSound, Rates.MostSound));
        pmf = s.MovieFormat switch { "pmf" => true, "mp4" => false, _ => null };
        to.Text = s.Target;
        if (note != null)
            log.AppendText(note + Environment.NewLine);
    }

    void Store()
    {
        var mine = own ?? Kinds;
        var s = new Settings
        {
            Psp1000 = mode1000.Checked,
            Iso = Images.FirstOrDefault() ?? "", MoreIsos = [.. Images.Skip(1)], Target = Target, Category = wish, Vbf = Clean(vbf), GameData = mine.Game, EveryByte = every.Checked, PspGraphics = mine.Graphics, Optimize = mine.Optimize, OptimizeFor1000 = mine.For1000,
            HdMovies = hd.Checked, OriginalMovies = mine.Originals, VideoKbit = rates?.Video, AudioKbit = rates?.Sound, MovieFormat = pmf switch { true => "pmf", false => "mp4", _ => null },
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

    void PickFile(TextBox box, string filter, bool several = false)
    {
        string now = several ? Images.FirstOrDefault() ?? "" : box.Text;
        using var d = new OpenFileDialog { Filter = filter, FileName = now, Multiselect = several, Title = several ? "Choose one or more disc images (hold Ctrl for more)" : "" };
        if (d.ShowDialog(this) == DialogResult.OK)
            box.Text = Together(d.FileNames);
    }

    string Resolved() => Destination.Resolve(Target, categories.Checked ? category.Text : "");

    Options Chosen() => new(Images.FirstOrDefault(), Resolved(), game.Checked, hd.Checked ? vbf.Text.Trim(' ', '"') : null, every.Checked, originals.Checked, null, rates, Graphics: graphics.Checked)
    {
        More = [.. Images.Skip(1)], Pmf = pmf, Optimize = !optimize.Checked ? Shrink.None : for1000.Checked ? Shrink.Small : Shrink.Clear,
    };

    readonly Dictionary<string, string> known = [];

    string DiscOf(string image) // "" = it cannot be read
    {
        if (!known.TryGetValue(image, out string? disc))
        {
            disc = "";
            try { disc = Preparer.SerialOf(image); }
            catch (Exception e) when (e is IOException or InvalidDataException or UnauthorizedAccessException or ArgumentException or NotSupportedException) { }
            if (disc != "")
                known[image] = disc;
        }
        return disc;
    }

    string DiscHere() => Images is [var first, ..] ? DiscOf(first) : ""; // of the first chosen image, "" = none

    Rates InUse()
    {
        Rates? r = rates;
        try { r ??= Target == "" ? null : Rates.Present(new Destination(Resolved()), DiscHere()); }
        catch (Exception e) when (e is ArgumentException or IOException or NotSupportedException or UnauthorizedAccessException) { }
        r ??= Rates.Default;
        return r with { Pmf = pmf ?? r.Pmf };
    }

    void Changed()
    {
        discs.Visible = Images.Length > 1;
        discs.Text = $"{Images.Length} discs, one after the other: " + string.Join(", ", Images.Select(i => DiscOf(i) is { Length: > 0 } d ? Destination.Serial(d) : Path.GetFileName(i) + " (cannot be read)"));
        vbf.Enabled = vbfPick.Enabled = hd.Checked;
        categories.Enabled = stick;
        category.Enabled = stick && categories.Checked;
        every.Enabled = game.Checked;
        optimize.Enabled = kinds.Enabled = !mode1000.Checked;
        originals.Enabled = game.Checked && !mode1000.Checked;
        kinds.Visible = optimize.Checked;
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
        var use = InUse();
        showing = true;
        format.SelectedIndex = use.Pmf ? 1 : 0;
        showing = false;
        quality.Text = use + (use.Pmf && Tools.At3Folder == null ? "\n" + Tools.At3Missing : "");
        quality.ForeColor = use.Pmf && Tools.At3Folder == null ? Color.Firebrick : SystemColors.ControlText;
        quality.Enabled = advanced.Enabled = format.Enabled = hd.Checked;
        space.Text = "";
        wait.Stop();
        wait.Start();
    }

    /// <summary>A sentence when the drive of the chosen folder is not there: the paths are remembered, the PSP is not always connected.</summary>
    string? Missing() => Path.GetPathRoot(Path.GetFullPath(Target)) is { Length: > 0 } drive && !Directory.Exists(drive) ? $"{drive} is not there. Connect the PSP with USB first, or choose another folder." : null;

    async void Estimate()
    {
        int mine = ++plan;
        if (running != null || to.Text == "" || Images.Length == 0 && game.Checked || hd.Checked && vbf.Text == "")
            return;
        string text;
        bool enough = true;
        try
        {
            var o = Chosen();
            var p = await Task.Run(() => Preparer.Plan(o));
            text = p.Table(Path.GetPathRoot(o.To) ?? "") + (o.Vbf != null ? $"\r\nThe movies need 1 GB for a while on {Path.GetPathRoot(Path.GetTempPath())}" + (Tools.Ready() ? "" : "; FFmpeg is loaded once (114 MB)") : "");
            enough = p.Fits;
        }
        catch (Exception e) when (e is IOException or InvalidDataException or UnauthorizedAccessException or ArgumentException or NotSupportedException) { text = e.Message; }
        if (mine == plan && running == null)
            (space.Text, space.ForeColor) = (text, enough ? SystemColors.ControlText : Color.Firebrick);
    }

    /// <summary>only: OpenSpira itself without the game's data and movies, which needs no disc image.</summary>
    async void Begin(bool only)
    {
        Control[] fixedNow = [iso, to, categories, category, vbf, isoPick, toPick, vbfPick, mode1000, game, originals, hd, every, graphics, optimize, kinds, format, advanced, install];
        Options o;
        try
        {
            if ((Target == "" ? "Choose the memory stick or a folder first." : categories.Checked && category.Text.Trim() == "" ? "Choose a category first, or switch it off."
                : Missing() ?? (only ? null : hd.Checked && Clean(vbf) == "" ? "Choose FFX_Data.VBF first." : hd.Checked && InUse().Pmf && Tools.At3Folder == null ? Tools.At3Missing : Images.Length == 0 && game.Checked ? "Choose the disc image (ISO) first." : null)) is { } first)
            {
                step.Text = first;
                return;
            }
            o = Chosen();
            if (only)
                o = o with { Iso = null, More = [], Game = false, Vbf = null };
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
            heading = !good ? "Everything is copied, but some movies failed." : only ? "OpenSpira is installed." : o.More.Length > 0 ? $"Everything is copied, all {o.More.Length + 1} discs." : "Everything is copied.";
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
