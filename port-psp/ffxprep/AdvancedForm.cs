namespace FfxPrep;

/// <summary>The settings that most people can leave alone.</summary>
sealed class AdvancedForm : Form
{
    readonly NumericUpDown video = Number(Rates.LeastVideo, Rates.MostVideo, 100), sound = Number(Rates.LeastSound, Rates.MostSound, 16);
    readonly ComboBox preset = new() { DropDownStyle = ComboBoxStyle.DropDownList, Width = 300, Anchor = AnchorStyles.Left };
    readonly Label result = new() { AutoSize = true, MaximumSize = new Size(430, 0), Margin = new Padding(3, 10, 3, 10) };
    readonly bool pmf;
    public Rates Rates => new((int)video.Value, (int)sound.Value, pmf);

    static NumericUpDown Number(int least, int most, int step) => new() { Minimum = least, Maximum = most, Increment = step, Width = 90, TextAlign = HorizontalAlignment.Right };

    public AdvancedForm(Rates now)
    {
        pmf = now.Pmf;
        Text = "Advanced settings";
        AutoScaleMode = AutoScaleMode.Dpi;
        FormBorderStyle = FormBorderStyle.FixedDialog;
        StartPosition = FormStartPosition.CenterParent;
        MinimizeBox = MaximizeBox = ShowInTaskbar = false;
        AutoSize = true;
        AutoSizeMode = AutoSizeMode.GrowAndShrink;
        var grid = new TableLayoutPanel { ColumnCount = 3, AutoSize = true, Padding = new Padding(12), Dock = DockStyle.Fill };
        grid.Controls.Add(new Label { Text = "Preset", AutoSize = true, Anchor = AnchorStyles.Left }, 0, 0);
        grid.Controls.Add(preset, 1, 0);
        grid.SetColumnSpan(preset, 2);
        preset.Items.AddRange([.. Rates.Presets.Select(p => $"{p.Name} ({p.Rates.Video} / {p.Rates.Sound})"), "Own values"]);
        Row(1, "Video bit rate", video, Rates.LeastVideo, Rates.MostVideo);
        Row(2, "Audio bit rate", sound, Rates.LeastSound, Rates.MostSound);
        grid.Controls.Add(result, 0, 3);
        grid.SetColumnSpan(result, 3);
        var buttons = new FlowLayoutPanel { AutoSize = true, FlowDirection = FlowDirection.RightToLeft, Dock = DockStyle.Fill, WrapContents = false };
        Button cancel = Push("Cancel"), ok = Push("OK");
        (ok.DialogResult, cancel.DialogResult) = (DialogResult.OK, DialogResult.Cancel);
        (AcceptButton, CancelButton) = (ok, cancel);
        buttons.Controls.AddRange([cancel, ok]);
        grid.Controls.Add(buttons, 0, 4);
        grid.SetColumnSpan(buttons, 3);
        Controls.Add(grid);
        foreach (var n in new[] { video, sound })
            n.ValueChanged += (_, _) => Tell();
        preset.SelectedIndexChanged += (_, _) =>
        {
            if (!telling && preset.SelectedIndex < Rates.Presets.Length)
                Set(Rates.Presets[preset.SelectedIndex].Rates);
        };
        Set(now);
        Tell();

        void Row(int row, string name, NumericUpDown number, int least, int most)
        {
            grid.Controls.Add(new Label { Text = name, AutoSize = true, Anchor = AnchorStyles.Left }, 0, row);
            grid.Controls.Add(number, 1, row);
            grid.Controls.Add(new Label { Text = $"kbit/s  ({least} to {most})", AutoSize = true, Anchor = AnchorStyles.Left }, 2, row);
        }
        static Button Push(string text) => new() { Text = text, AutoSize = true, MinimumSize = new Size(80, 28) };
    }

    void Set(Rates r)
    {
        video.Value = Math.Clamp(r.Video, Rates.LeastVideo, Rates.MostVideo);
        sound.Value = Math.Clamp(r.Sound, Rates.LeastSound, Rates.MostSound);
    }

    bool telling; // the list follows the numbers

    void Tell()
    {
        int i = Array.FindIndex(Rates.Presets, p => p.Rates == Rates with { Pmf = false });
        telling = true;
        preset.SelectedIndex = i >= 0 ? i : Rates.Presets.Length;
        telling = false;
        result.Text = $"Peaks up to {Rates.Peak} kbit/s. All movies: about {Plan.Text(Rates.Bytes(HdTiming.Seconds))}.\n\n"
        + "PSP games mostly have about 1000 kbit/s with peaks up to 2000. More looks better, but needs more space and more of the PSP's decoder. "
        + "Movies that were converted with other rates are converted again."
        + (pmf && Rates.At3 != Rates.Sound ? $"\n\nIn PMF files the sound gets {Rates.At3} kbit/s, the nearest rate that at3tool has for them." : "");
    }
}
