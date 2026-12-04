namespace BeoPort.Setup;

/// <summary>Wizard: choose beoport.exe → target folder → install → done.</summary>
public sealed class SetupWizard : Form
{
    private readonly Panel[] pages;
    private readonly Button back = new() { Text = "< Zurück", Width = 90 };
    private readonly Button next = new() { Text = "Weiter >", Width = 90 };
    private readonly Button cancel = new() { Text = "Abbrechen", Width = 90 };
    private readonly TextBox setupExe = new() { Width = 420 };
    private readonly TextBox targetDir = new()
    {
        Width = 420,
        Text = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ProgramFilesX86), @"Bang & Olufsen\BeoPort"),
    };
    private readonly TextBox logBox = new() { Multiline = true, ReadOnly = true, ScrollBars = ScrollBars.Vertical, Width = 520, Height = 240 };
    private readonly Label doneText = new() { AutoSize = false, Width = 520, Height = 240 };
    private readonly CheckBox driver = new() { Text = "USB-Treiber (WinUSB) für die Box einrichten", Checked = true, AutoSize = true, Margin = new Padding(0, 12, 0, 0) };
    private readonly Label driverHint = new() { Text = "Die Box muss dafür jetzt am USB angesteckt sein.", AutoSize = true, ForeColor = Color.DarkRed };
    private int page;
    private bool busy;

    public SetupWizard()
    {
        Text = "BeoPort Setup";
        ClientSize = new Size(560, 360);
        FormBorderStyle = FormBorderStyle.FixedDialog;
        MaximizeBox = false;
        StartPosition = FormStartPosition.CenterScreen;

        pages =
        [
            Page("1. B&O-Setup wählen",
                "Wählen Sie Ihre eigene beoport.exe (das Original-Setup von Bang & Olufsen).\r\n" +
                "Die B&O-Dateien werden daraus entpackt; dieses Setup enthält selbst keine B&O-Dateien.",
                setupExe, Browse(setupExe, file: true)),
            Page("2. Zielordner",
                "Hinweis: BeoIpcML.exe wird durch den Nachbau ersetzt, MLsrv.dll kommt dazu.\r\n" +
                "Das Original bleibt als BeoIpcML.exe.original im Ordner.",
                targetDir, Browse(targetDir, file: false), driver, driverHint),
            Page("3. Installation", "", logBox),
            Page("4. Fertig", "", doneText),
        ];

        var buttons = new FlowLayoutPanel { Dock = DockStyle.Bottom, Height = 40, FlowDirection = FlowDirection.RightToLeft, Padding = new Padding(8) };
        buttons.Controls.AddRange([cancel, next, back]);
        Controls.Add(buttons);
        foreach (var p in pages)
            Controls.Add(p);

        back.Click += (_, _) => Show(page - 1);
        next.Click += (_, _) => Next();
        cancel.Click += (_, _) => Close();
        FormClosing += (_, e) => e.Cancel = busy;

        var beside = Path.Combine(AppContext.BaseDirectory, "beoport.exe");
        if (File.Exists(beside))
            setupExe.Text = beside;
        Show(0);
    }

    private static Panel Page(string title, string text, params Control[] controls)
    {
        var panel = new FlowLayoutPanel { Dock = DockStyle.Fill, FlowDirection = FlowDirection.TopDown, Padding = new Padding(16), WrapContents = false };
        panel.Controls.Add(new Label { Text = title, AutoSize = true, Font = new Font(SystemFonts.MessageBoxFont!.FontFamily, 12, FontStyle.Bold) });
        if (text.Length > 0)
            panel.Controls.Add(new Label { Text = text, AutoSize = true, MaximumSize = new Size(520, 0), Margin = new Padding(0, 8, 0, 8) });
        panel.Controls.AddRange(controls);
        return panel;
    }

    private static Button Browse(TextBox box, bool file)
    {
        var button = new Button { Text = "Durchsuchen …", AutoSize = true };
        button.Click += (_, _) =>
        {
            if (file)
            {
                using var dialog = new OpenFileDialog { Filter = "B&O-Setup (beoport.exe)|*.exe", FileName = box.Text };
                if (dialog.ShowDialog() == DialogResult.OK)
                    box.Text = dialog.FileName;
            }
            else
            {
                using var dialog = new FolderBrowserDialog { SelectedPath = box.Text };
                if (dialog.ShowDialog() == DialogResult.OK)
                    box.Text = dialog.SelectedPath;
            }
        };
        return button;
    }

    private void Show(int index)
    {
        page = index;
        for (var i = 0; i < pages.Length; i++)
            pages[i].Visible = i == index;
        back.Enabled = index is 1;
        next.Text = index switch { 1 => "Installieren", 3 => "Schließen", _ => "Weiter >" };
        next.Enabled = index != 2;
        cancel.Enabled = index < 2;
    }

    private async void Next()
    {
        switch (page)
        {
            case 0:
                if (!File.Exists(setupExe.Text))
                {
                    MessageBox.Show(this, "Die Datei wurde nicht gefunden.", Text);
                    return;
                }
                Show(1);
                break;
            case 1:
                Show(2);
                busy = true;
                var installer = new Installer(setupExe.Text, targetDir.Text, driver.Checked, Log);
                string? error = null;
                try
                {
                    await Task.Run(installer.Run);
                }
                catch (Exception ex)
                {
                    error = ex.Message;
                    Log("Fehler: " + ex.Message);
                }
                busy = false;
                doneText.Text = error is null
                    ? "Die Installation ist abgeschlossen.\r\n" + installer.DriverStatus + "\r\n\r\n" + logBox.Text
                    : "Die Installation ist fehlgeschlagen:\r\n" + error + "\r\n\r\n" + logBox.Text;
                Show(3);
                break;
            case 3:
                Close();
                break;
        }
    }

    private void Log(string line)
    {
        if (InvokeRequired)
            Invoke(() => Log(line));
        else
            logBox.AppendText(line + Environment.NewLine);
    }
}
