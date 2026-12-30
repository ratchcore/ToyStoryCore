using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Threading;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Interop;
using System.Windows.Markup;
using System.Windows.Media;
using System.Windows.Media.Animation;
using System.Windows.Media.Imaging;
using System.Windows.Shapes;
using System.Windows.Threading;

class MainWindow : Window {
    readonly FrameworkElement root; readonly ToyRoom back = new ToyRoom();
    readonly Button play; readonly TextBlock status, isoText; readonly Ellipse led;
    readonly Dictionary<string, Button> binds = new Dictionary<string, Button>();
    string iso = ""; Pad asking; BitmapSource logo;

    [DllImport("user32.dll")] static extern bool SetForegroundWindow(IntPtr h);
    [DllImport("user32.dll")] static extern int GetSystemMetrics(int i);
    [StructLayout(LayoutKind.Sequential)] struct Box { public int L, T, R, B; }
    [DllImport("user32.dll")] static extern IntPtr GetForegroundWindow();
    [DllImport("user32.dll")] static extern bool GetWindowRect(IntPtr h, out Box r);
    [DllImport("dwmapi.dll")] static extern int DwmSetWindowAttribute(IntPtr h, int attr, ref int v, int size);

    T F<T>(string name) where T : class { return root.FindName(name) as T; }

    public MainWindow(string autoStart) {
        Title = GameWindow.Title; Width = 1200; Height = 720; WindowStyle = WindowStyle.None; ResizeMode = ResizeMode.CanMinimize;
        WindowStartupLocation = WindowStartupLocation.CenterScreen; Background = Brushes.Black;
        using (Stream s = Res("Ui.xaml")) root = (FrameworkElement)XamlReader.Load(s);
        // Auf kleinen Bildschirmen passt sich die Oberflaeche an.
        double fit = Math.Min(1, Math.Min(SystemParameters.WorkArea.Width / 1200, SystemParameters.WorkArea.Height / 720));
        if (fit < 1) { Width *= fit; Height *= fit; }
        root.Width = 1200; root.Height = 720; Content = new Viewbox { Child = root, Stretch = Stretch.Fill };
        var bmp = Bitmap("logo.png"); logo = bmp; F<Image>("Logo").Source = bmp; Icon = BitmapFrame.Create(Res("app.ico"), BitmapCreateOptions.None, BitmapCacheOption.OnLoad);
        F<Grid>("Back").Children.Add(back); F<TextBlock>("VersionText").Text = "Version " + App.Version;
        play = F<Button>("Play"); status = F<TextBlock>("Status"); isoText = F<TextBlock>("IsoText"); led = F<Ellipse>("Led");

        Spin("R1", 60, 1); Spin("R2", 90, -1); Spin("R3", 14, 1);
        var bob = new TranslateTransform(); F<Image>("Logo").RenderTransform = bob;
        bob.BeginAnimation(TranslateTransform.YProperty, new DoubleAnimation(-7, 7, TimeSpan.FromSeconds(3.2)) { AutoReverse = true, RepeatBehavior = RepeatBehavior.Forever, EasingFunction = new SineEase { EasingMode = EasingMode.EaseInOut } });

        F<Grid>("Bar").MouseLeftButtonDown += delegate { DragMove(); };
        F<Button>("Min").Click += delegate { WindowState = WindowState.Minimized; };
        F<Button>("Close").Click += delegate { Close(); };
        F<RadioButton>("NavNews").Checked += delegate { Show("PageNews"); };
        F<RadioButton>("NavSet").Checked += delegate { Show("PageSet"); };
        F<RadioButton>("NavMods").Checked += delegate { LoadMods(); Show("PageMods"); };
        F<Button>("ModReload").Click += delegate { LoadMods(); };
        F<Button>("ModFolder").Click += delegate { Directory.CreateDirectory(Paths.Mods); Process.Start("explorer.exe", "\"" + Paths.Mods + "\""); };
        F<Button>("Pick").Click += delegate { Pick(); };
        play.Click += delegate { if (NeedsInstall) Install(); else Play(); };
        BuildNews(); BuildSettings();
        F<RadioButton>("NavNews").IsChecked = true;

        ComponentDispatcher.ThreadFilterMessage += KeyFilter;
        PreviewMouseDown += AskMouse;
        SourceInitialized += delegate {
            IntPtr h = new WindowInteropHelper(this).Handle; int round = 2;
            try { DwmSetWindowAttribute(h, 33, ref round, 4); } catch (DllNotFoundException) { }
        };
        if (autoStart != null) Loaded += delegate { if (play.IsEnabled && !NeedsInstall) Play(); };
        Loaded += delegate { CheckUpdate(); };
        Closing += delegate(object o, System.ComponentModel.CancelEventArgs e) { if (busy) { e.Cancel = true; Say("Bitte warten, bis die Installation fertig ist.", "#FFB020"); } };
        string start = autoStart ?? Settings.Get("iso", "");
        if (start != "") Use(start, false); else { play.IsEnabled = false; Say("Wähle zuerst dein Disc-Image aus.", "#FFB020"); isoText.Text = "Kein Image ausgewählt"; }
    }

    // ----- installieren und aktualisieren -----
    Release latest; bool busy;
    public bool UpdateNow;   // nach dem Selbst-Update des Launchers
    string Wanted { get { return latest != null && !Release.Newer(App.Version, latest.Version) ? latest.Version : App.Version; } }
    bool NeedsInstall { get { string v = Updater.Installed; return v == null || Release.Newer(Wanted, v) || (latest != null && Release.Newer(latest.Version, App.Version)); } }
    void Ready() {
        if (busy) return;
        play.Content = !NeedsInstall ? "Jetzt Spielen" : Updater.Installed == null ? "Installieren" : "Aktualisieren";
        if (NeedsInstall && play.IsEnabled) Say(Updater.Installed == null ? "Einmalig: Das Spiel wird aus deiner Disc gebaut (lädt rund 300 MB)." : "Version " + Wanted + " ist verfügbar.", "#FFB020");
    }
    void VersionState(string state) { F<TextBlock>("VersionText").Text = "Version " + App.Version + "  ·  " + state; }
    void CheckUpdate() {
        Ready(); VersionState("suche Updates …");
        new Thread(() => {
            Release r = Release.Latest();
            Dispatcher.BeginInvoke(new Action(() => {
                latest = r; Ready();
                VersionState(r == null ? "Update-Prüfung nicht möglich" : Release.Newer(r.Version, Updater.Installed ?? App.Version) || Release.Newer(r.Version, App.Version) ? "Update " + r.Version + " verfügbar" : "auf dem neuesten Stand");
                // Automatisch aktualisieren, wenn schon installiert ist (abschaltbar in den Einstellungen).
                if (NeedsInstall && play.IsEnabled && (UpdateNow || (Updater.Installed != null && Settings.Get("auto.update", "1") == "1"))) Install();
            }));
        }) { IsBackground = true }.Start();
    }
    void Install() {
        busy = true; play.IsEnabled = false; play.Content = "Bitte warten";
        string image = iso; Release r = latest;
        Action<string, double> show = (text, part) => Dispatcher.BeginInvoke(new Action(() => { Say(text, "#FFB020"); play.Content = (int)(part * 100) + " %"; }));
        new Thread(() => {
            string error = null; bool restart = false;
            try {
                var u = new Updater(show);
                if (u.SelfUpdate(r)) restart = true; else u.Install(image, r);
            } catch (Exception e) { error = e.Message; }
            Dispatcher.BeginInvoke(new Action(() => {
                busy = false; play.IsEnabled = true;
                if (restart) { Close(); return; }
                if (error == null) { play.Content = "Jetzt Spielen"; Say("Version " + Updater.Installed + " ist bereit.", "#1BFF7D"); }
                else { Ready(); Say(error, "#FF2A33"); }
            }));
        }) { IsBackground = true }.Start();
    }

    static Stream Res(string n) { return Assembly.GetExecutingAssembly().GetManifestResourceStream(n); }
    static BitmapSource Bitmap(string n) { var b = new BitmapImage(); b.BeginInit(); b.StreamSource = Res(n); b.CacheOption = BitmapCacheOption.OnLoad; b.EndInit(); b.Freeze(); return b; }
    static Brush B(string c) { return (Brush)new BrushConverter().ConvertFromString(c); }
    static TextBlock Txt(string s, double size, string color) { return new TextBlock { Text = s, FontSize = size, Foreground = B(color), TextWrapping = TextWrapping.Wrap }; }
    Style St(string n) { return (Style)root.FindResource(n); }
    void Say(string s, string color) { status.Text = s; led.Fill = B(color); }

    void Spin(string name, double seconds, int dir) {
        var r = new RotateTransform(); F<Ellipse>(name).RenderTransform = r;
        r.BeginAnimation(RotateTransform.AngleProperty, new DoubleAnimation(0, 360 * dir, TimeSpan.FromSeconds(seconds)) { RepeatBehavior = RepeatBehavior.Forever });
    }
    void Show(string page) {
        foreach (string p in new[] { "PageNews", "PageSet", "PageMods" }) F<FrameworkElement>(p).Visibility = p == page ? Visibility.Visible : Visibility.Collapsed;
        var e = F<FrameworkElement>(page); var t = new TranslateTransform(); e.RenderTransform = t; var d = TimeSpan.FromSeconds(0.28);
        t.BeginAnimation(TranslateTransform.XProperty, new DoubleAnimation(-28, 0, d) { EasingFunction = new CubicEase() });
        e.BeginAnimation(OpacityProperty, new DoubleAnimation(0, 1, d));
        F<Grid>("Hero").BeginAnimation(OpacityProperty, new DoubleAnimation(page == "PageSet" ? 0.12 : 1, d));
    }

    void BuildNews() {
        var p = F<StackPanel>("PageNews");
        News(p, "Version 1.1", "Turbo-Schuhe, Flügel und Skins", "Ab Level 10 rennst du mit den Turbo-Schuhen viel schneller. Ab Level 15 hältst du die Sprungtaste und Buzz gleitet mit seinen Flügeln, auch beim Schießen.", true);
        News(p, "Neu", "Wähle deinen Skin", "Im Pause-Menü gibt es den Reiter Skins: Buzz Lightyear, wie du ihn kennst, oder ab Level 10 unser roter Roboter.", false);
        News(p, "Version 1.0", "Toy Story Core ist da", "Breitbild mit 50 Bildern, freie Maus-Kamera, neue Menüs und HUD, Level-System, Dreifachsprung und Updates, die der Launcher von selbst holt.", false);
    }
    void News(StackPanel host, string tag, string head, string body, bool first) {
        var s = new StackPanel(); s.Children.Add(Txt(tag, 13, "#FF5A61"));
        var h = Txt(head, first ? 27 : 19, "#FFFFFF"); h.FontWeight = FontWeights.Bold; h.Margin = new Thickness(0, 2, 0, 5); s.Children.Add(h);
        var b = Txt(body, 15, "#C3CAD6"); b.LineHeight = 21; s.Children.Add(b);
        string c = first ? "#E5383B" : host.Children.Count == 1 ? "#2D7DF6" : "#FFB800";
        var knobs = new StackPanel { Orientation = Orientation.Horizontal, Margin = new Thickness(24, 0, 0, -2) };
        for (int i = 0; i < 4; i++) knobs.Children.Add(new Border { Width = 34, Height = 9, CornerRadius = new CornerRadius(4, 4, 0, 0), Background = Plate(c), Margin = new Thickness(0, 0, 16, 0) });
        var card = new Border { Child = s, Background = B("#EA0E1026"), BorderBrush = Plate(c), BorderThickness = new Thickness(4), CornerRadius = new CornerRadius(14), Padding = new Thickness(20, 9, 20, 12) };
        var all = new StackPanel { Margin = new Thickness(0, 0, 0, 9) }; all.Children.Add(knobs); all.Children.Add(card); host.Children.Add(all);
    }

    static Brush Plate(string c) { var k = (Color)ColorConverter.ConvertFromString(c); return new LinearGradientBrush(Color.Add(k, Color.FromRgb(50, 50, 50)), Color.FromRgb((byte)(k.R * 0.62), (byte)(k.G * 0.62), (byte)(k.B * 0.62)), 90); }

    void Head(StackPanel p, string s, double top) { var t = Txt(s, 20, "#FFFFFF"); t.FontWeight = FontWeights.Bold; t.Margin = new Thickness(0, top, 0, 8); p.Children.Add(t); }
    void Step(StackPanel p, string label, string key, string def, params string[] items) {
        var g = new Grid { Height = 36 }; var l = Txt(label, 15, "#E9ECF2"); l.VerticalAlignment = VerticalAlignment.Center; g.Children.Add(l);
        var d = new DockPanel { Width = 250, HorizontalAlignment = HorizontalAlignment.Right, VerticalAlignment = VerticalAlignment.Center };
        var a = new Button { Style = St("Ghost"), Content = "‹", Width = 36, ToolTip = "Zurück" }; var z = new Button { Style = St("Ghost"), Content = "›", Width = 36, ToolTip = "Weiter" };
        var v = Txt("", 15, "#FFFFFF"); v.TextAlignment = TextAlignment.Center; v.VerticalAlignment = VerticalAlignment.Center;
        DockPanel.SetDock(a, Dock.Left); DockPanel.SetDock(z, Dock.Right); d.Children.Add(a); d.Children.Add(z); d.Children.Add(v); g.Children.Add(d); p.Children.Add(g);
        int i = Math.Max(0, Array.FindIndex(items, x => x.Split('|')[0] == Settings.Get(key, def)));
        Action<int> go = n => { i = (i + n + items.Length) % items.Length; v.Text = items[i].Split('|')[1]; if (n != 0) { Settings.Set(key, items[i].Split('|')[0]); Settings.Save(); } };
        a.Click += delegate { go(-1); }; z.Click += delegate { go(1); }; go(0);
    }
    void Toggle(StackPanel p, string label, string key, string def) {
        var c = new CheckBox { Style = St("Switch"), Content = label, Height = 32, IsChecked = Settings.Get(key, def) == "1" };
        c.Click += delegate { Settings.Set(key, c.IsChecked == true ? "1" : "0"); Settings.Save(); }; p.Children.Add(c);
    }
    void BuildSettings() {
        var g = F<StackPanel>("ColGfx"); Head(g, "Grafik", 0);
        Step(g, "Interne Auflösung", "bildhoehe", "display", "native|Original", "720p|720p", "1080p|1080p", "1440p|1440p", "4k|4K", "display|Wie Bildschirm");
        Step(g, "Kantenglättung", "kanten", "fxaa_hq", "off|Aus", "fxaa|FXAA", "fxaa_hq|FXAA hoch");
        Step(g, "Texturfilter", "filter", "bilinear", "nearest|Original (scharf)", "bilinear|Bilinear", "xbr|xBR");
        Step(g, "Bildformat", "breitbild", "enabled (16:9)", "disabled|4:3 (Original)", "enabled (16:9)|16:9", "enabled (16:10)|16:10", "enabled (21:9)|21:9");
        Step(g, "V-Sync", "vsync.art", "vrr", "vrr|G-Sync/FreeSync", "on|An", "off|Aus");
        Step(g, "Sprint-Tempo", "sprint.plus", "35", "0|Aus", "25|+25 %", "35|+35 %", "50|+50 %");
        Toggle(g, "Vollbild", "vollbild", "1"); Toggle(g, "Gerade Texturen (Perspektive)", "pgxp", "1");
        Toggle(g, "Intros überspringen", "intros.weg", "1");
        Toggle(g, "Flüssig: 50 Bilder/s", "fluessig", "1");
        Toggle(g, "Updates automatisch installieren", "auto.update", "1");

        var c = F<StackPanel>("ColIn"); Head(c, "Maus", 0);
        Toggle(c, "Maus steuert Kamera und Zielen", "maus.an", "1"); Toggle(c, "Hoch und runter umkehren", "maus.umkehren", "0"); Toggle(c, "Fadenkreuz", "fadenkreuz", "1");
        var row = new Grid { Height = 36 }; var l = Txt("Empfindlichkeit", 15, "#E9ECF2"); l.VerticalAlignment = VerticalAlignment.Center; row.Children.Add(l);
        var s = new Slider { Style = St("Track"), Minimum = 2, Maximum = 40, Value = int.Parse(Settings.Get("maus.tempo", "10")), IsSnapToTickEnabled = true, TickFrequency = 1, Width = 290, HorizontalAlignment = HorizontalAlignment.Right, VerticalAlignment = VerticalAlignment.Center };
        s.ValueChanged += delegate { Settings.Set("maus.tempo", ((int)s.Value).ToString()); Settings.Save(); }; row.Children.Add(s); c.Children.Add(row);
        var keys = new Grid { Margin = new Thickness(0, 2, 0, 6) }; var kt = Txt("Tasten", 20, "#FFFFFF"); kt.FontWeight = FontWeights.Bold; kt.VerticalAlignment = VerticalAlignment.Center; keys.Children.Add(kt); c.Children.Add(keys);
        var u = new System.Windows.Controls.Primitives.UniformGrid { Columns = 2, Margin = new Thickness(-6, 0, -6, 0) }; c.Children.Add(u);
        // Spaltenweise sortieren: links Richtungen und Aktionen, rechts der Rest.
        for (int i = 0; i < Pad.All.Length; i++) {
            Pad p = Pad.All[i / 2 + (i % 2) * ((Pad.All.Length + 1) / 2)]; var k = new Grid { Height = 25, Margin = new Thickness(6, 0, 6, 0) };
            var n = Txt(p.Label.Replace("Steuerkreuz hoch", "Vorwärts").Replace("Steuerkreuz runter", "Rückwärts").Replace("Steuerkreuz links", "Links").Replace("Steuerkreuz rechts", "Rechts"), 14, "#C3CAD6"); n.VerticalAlignment = VerticalAlignment.Center; k.Children.Add(n);
            var b = new Button { Style = St("Ghost"), FontSize = 13, Padding = new Thickness(0), Width = 146, Height = 24, HorizontalAlignment = HorizontalAlignment.Right, Content = KeyNames.Label(Settings.Get("taste." + p.Id, p.Def)) };
            b.Click += delegate { asking = p; F<TextBlock>("AskName").Text = p.Label; F<Grid>("Ask").Visibility = Visibility.Visible; };
            binds[p.Id] = b; k.Children.Add(b); u.Children.Add(k);
        }
        var r = new Button { Style = St("Ghost"), Content = "Standardbelegung", FontSize = 13, HorizontalAlignment = HorizontalAlignment.Right };
        r.Click += delegate { foreach (Pad p in Pad.All) SetBind(p, p.Def); Settings.Save(); }; keys.Children.Add(r);
    }
    void SetBind(Pad p, string b) { Settings.Set("taste." + p.Id, b); binds[p.Id].Content = KeyNames.Label(b); }

    // Tastenabfrage; doppelte Belegungen werden getauscht.
    void Answer(string bind) {
        Pad p = asking; asking = null; F<Grid>("Ask").Visibility = Visibility.Collapsed;
        if (bind == null) return;
        string old = Settings.Get("taste." + p.Id, p.Def);
        foreach (Pad q in Pad.All) if (q != p && Settings.Get("taste." + q.Id, q.Def) == bind) SetBind(q, old);
        SetBind(p, bind); Settings.Save();
    }
    void KeyFilter(ref MSG m, ref bool handled) {
        if (asking == null || (m.message != 0x100 && m.message != 0x104)) return;
        handled = true;
        if ((int)m.wParam == 0x1B) { Answer(null); return; }
        string n = KeyNames.FromLParam(m.lParam.ToInt64()); if (n != null) Answer("k:" + n);
    }
    void AskMouse(object o, MouseButtonEventArgs e) {
        if (asking == null) return;
        e.Handled = true;
        if (asking.Id == "sprint") return; // Sprinten nur auf der Tastatur
        Answer("m:" + (e.ChangedButton == MouseButton.Left ? 1 : e.ChangedButton == MouseButton.Right ? 2 : e.ChangedButton == MouseButton.Middle ? 3 : e.ChangedButton == MouseButton.XButton1 ? 4 : 5));
    }

    void LoadMods() {
        var list = F<StackPanel>("ModList"); list.Children.Clear(); List<Mod> mods = Mod.All();
        if (mods.Count == 0) list.Children.Add(Txt("Noch keine Mods vorhanden.", 15, "#C3CAD6"));
        foreach (Mod x in mods) {
            Mod m = x; var s = new StackPanel(); var h = Txt(m.Name, 18, "#FFFFFF"); h.FontWeight = FontWeights.Bold; s.Children.Add(h);
            if (m.Author != "") s.Children.Add(Txt("von " + m.Author, 13, "#FF5A61"));
            var i = Txt(m.Info, 14, "#C3CAD6"); i.Margin = new Thickness(0, 4, 0, 0); s.Children.Add(i);
            var c = new CheckBox { Style = St("Switch"), Content = s, IsChecked = m.On }; c.Click += delegate { m.On = c.IsChecked == true; };
            list.Children.Add(new Border { Child = c, Background = B("#12FFFFFF"), BorderBrush = B("#22FFFFFF"), BorderThickness = new Thickness(1), CornerRadius = new CornerRadius(3), Padding = new Thickness(18, 12, 18, 13), Margin = new Thickness(0, 0, 0, 10) });
        }
    }

    void Pick() {
        var d = new Microsoft.Win32.OpenFileDialog { Title = "Toy-Story-2-Image auswählen", Filter = "PS1-Images|*.bin;*.cue;*.iso;*.img" };
        if (d.ShowDialog(this) == true) Use(d.FileName, true);
    }
    void Use(string path, bool save) {
        iso = path; isoText.Text = System.IO.Path.GetFileName(path); isoText.ToolTip = path;
        try {
            Disc.Check(Disc.ResolveImage(path)); play.IsEnabled = true; Say("Deutsche Version erkannt", "#1BFF7D");
            if (save) { Settings.Set("iso", path); Settings.Save(); }
        } catch (Exception e) { play.IsEnabled = false; Say(e.Message, "#FF2A33"); }
    }
    public void Picture(string file, bool news) {
        F<RadioButton>(news ? "NavNews" : "NavSet").IsChecked = true; if (news) { Ready(); }
        var view = (FrameworkElement)Content; view.Measure(new Size(1200, 720)); view.Arrange(new Rect(0, 0, 1200, 720)); view.UpdateLayout();
        foreach (string n in new[] { news ? "PageNews" : "PageSet", "Hero" }) { var e = F<FrameworkElement>(n); e.BeginAnimation(OpacityProperty, null); e.Opacity = n == "Hero" && !news ? 0.12 : 1; e.RenderTransform = null; }
        view.UpdateLayout();
        var bmp = new RenderTargetBitmap(1200, 720, 96, 96, PixelFormats.Pbgra32); bmp.Render(view);
        var png = new PngBitmapEncoder(); png.Frames.Add(BitmapFrame.Create(bmp)); using (var f = File.Create(file)) png.Save(f);
    }

    void Play() {
        Loading loading = null; EventWaitHandle ready = null;
        try {
            var psi = Game.Prepare(iso);
            if (Settings.Get("intros.weg", "1") == "1") {
                ready = new EventWaitHandle(false, EventResetMode.ManualReset, Game.ReadyEvent); ready.Reset();
                loading = new Loading(logo, "Maus: umsehen und zielen   ·   " + Prompts.Key("b") + ": springen   ·   " + Prompts.Key("sprint") + ": sprinten");
                loading.Show();
            }
            Process p = Process.Start(psi);
            GameWindow.Watch(p);
            play.IsEnabled = false; play.Content = "Spiel läuft"; Say("Spiel läuft", "#1BFF7D");
            p.EnableRaisingEvents = true;
            p.Exited += delegate { Dispatcher.BeginInvoke(new Action(delegate {
                if (loading != null) { loading.Close(); loading = null; }
                play.IsEnabled = true; play.Content = "Jetzt Spielen"; WindowState = WindowState.Normal; Activate();
                if (p.ExitCode == 0) Say("Bereit", "#1BFF7D"); else Say("Das Spiel wurde mit einem Fehler beendet. Details: spiel\\psx_last_run_report.json", "#FF2A33");
            })); };
            // Erst minimieren, wenn das Spielfenster da ist und den Fokus hat.
            var wait = new DispatcherTimer { Interval = TimeSpan.FromMilliseconds(200) }; int tries = 0;
            wait.Tick += delegate {
                bool gone = p.HasExited; if (!gone) p.Refresh();
                if (!gone && p.MainWindowHandle == IntPtr.Zero && ++tries < 50) return;
                wait.Stop(); if (gone) return;
                SetForegroundWindow(p.MainWindowHandle); WindowState = WindowState.Minimized; SetForegroundWindow(p.MainWindowHandle);
            };
            wait.Start();
            if (loading != null) {
                var shown = Stopwatch.StartNew(); double done = 0;
                var cover = new DispatcherTimer { Interval = TimeSpan.FromMilliseconds(100) };
                cover.Tick += delegate {
                    if (loading == null) { cover.Stop(); ready.Close(); return; }
                    loading.Place(0, 0, GetSystemMetrics(0), GetSystemMetrics(1));
                    if (done == 0 && ready.WaitOne(0)) done = shown.Elapsed.TotalSeconds;
                    if ((done > 0 && shown.Elapsed.TotalSeconds > done + 0.6) || shown.Elapsed.TotalSeconds > 30) { cover.Stop(); loading.Finish(); loading = null; ready.Close(); }
                };
                cover.Start();
            }
        } catch (Exception e) {
            if (loading != null) loading.Close();
            play.IsEnabled = true; play.Content = "Jetzt Spielen"; Say(e.Message, "#FF2A33");
        }
    }
}

static class Program {
    [STAThread]
    static int Main(string[] args) {
        Directory.CreateDirectory(Paths.Data); Settings.Load();
        // "--bild <Datei>" malt die Einstellungsseite in ein Bild, "--pruefen <Image>" schreibt nur die
        // Spieldateien: beides ohne Fenster, fuer Tests.
        if (args.Length == 2 && args[0] == "--pruefen") {
            var psi = Game.Prepare(args[1]);
            var l = new List<string>(); foreach (string k in psi.EnvironmentVariables.Keys) if (k.StartsWith("ts2_", StringComparison.OrdinalIgnoreCase)) l.Add(k.ToUpperInvariant() + "=" + psi.EnvironmentVariables[k]);
            File.WriteAllLines(System.IO.Path.Combine(Paths.Data, "umgebung.txt"), l.ToArray()); return 0;
        }
        if (args.Length >= 2 && args[0] == "--bild") { new Application(); new MainWindow(null).Picture(args[1], args.Length == 3); return 0; }
        // "--start <Image>" startet das Spiel sofort (z. B. fuer Verknuepfungen).
        // "--installieren <Image>" baut das Spiel ohne Fenster (Fehlersuche und Tests).
        if (args.Length == 2 && args[0] == "--installieren") {
            var log = new StreamWriter(System.IO.Path.Combine(Paths.Data, "installation.log")) { AutoFlush = true };
            try { new Updater((t, p) => log.WriteLine((int)(p * 100) + "% " + t)).Install(args[1], Release.Latest()); return 0; }
            catch (Exception e) { log.WriteLine("FEHLER " + e.Message); return 1; }
        }
        try { File.Delete(typeof(Program).Assembly.Location + ".alt"); } catch (Exception) { }
        var app = new Application { ShutdownMode = ShutdownMode.OnMainWindowClose }; app.Exit += delegate { };
        var main = new MainWindow(args.Length == 2 && args[0] == "--start" ? args[1] : null);
        main.UpdateNow = args.Length == 1 && args[0] == "--aktualisieren";
        app.Run(main);
        return 0;
    }
}
