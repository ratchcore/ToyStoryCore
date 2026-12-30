using System;
using System.Runtime.InteropServices;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Interop;
using System.Windows.Media;
using System.Windows.Media.Animation;
using System.Windows.Media.Imaging;
using System.Windows.Shapes;

// Fenster ueber dem Spiel, die ihm weder den Fokus noch die Maus wegnehmen.
class Overlay : Window {
    [DllImport("user32.dll")] static extern int GetWindowLong(IntPtr h, int index);
    [DllImport("user32.dll")] static extern int SetWindowLong(IntPtr h, int index, int value);
    [DllImport("user32.dll")] static extern bool SetWindowPos(IntPtr h, IntPtr after, int x, int y, int w, int height, int flags);
    public Overlay() {
        WindowStyle = WindowStyle.None; ResizeMode = ResizeMode.NoResize; ShowActivated = false; ShowInTaskbar = false; Topmost = true;
        Title = "";
        SourceInitialized += delegate {
            IntPtr h = new WindowInteropHelper(this).Handle;
            SetWindowLong(h, -20, GetWindowLong(h, -20) | 0x08000000 | 0x80 | 0x20); // NOACTIVATE, TOOLWINDOW, TRANSPARENT
        };
    }
    // Lage in echten Bildschirmpunkten, unabhaengig von der Windows-Skalierung.
    public void Place(int x, int y, int w, int h) {
        SetWindowPos(new WindowInteropHelper(this).Handle, (IntPtr)(-1), x, y, w, h, 0x10); // obenauf, ohne Fokus
    }
}

// Deckt die schwarzen Sekunden ab, bis das Startbild des Spiels da ist.
class Loading : Overlay {
    readonly TextBlock step;

    static TextBlock Line(string text, double size, Color color, double top) {
        return new TextBlock { Text = text, FontSize = size, FontFamily = new FontFamily("Bahnschrift"), Foreground = new SolidColorBrush(color), HorizontalAlignment = HorizontalAlignment.Center, Margin = new Thickness(0, top, 0, 0) };
    }

    public Loading(BitmapSource logo, string hint) {
        AllowsTransparency = true;
        Width = SystemParameters.PrimaryScreenWidth; Height = SystemParameters.PrimaryScreenHeight; Left = 0; Top = 0;
        Background = new RadialGradientBrush(Color.FromRgb(30, 38, 92), Color.FromRgb(6, 7, 18)) { RadiusX = 0.75, RadiusY = 0.9 };
        Cursor = System.Windows.Input.Cursors.None;
        var all = new StackPanel { Width = 1000, VerticalAlignment = VerticalAlignment.Center };

        var ring = new Grid { Width = 300, Height = 300 };
        ring.Children.Add(Spinner(296, 3, Color.FromRgb(255, 205, 40), 3.2, 1, "14 22"));
        ring.Children.Add(Spinner(268, 6, Color.FromRgb(46, 160, 255), 1.6, -1, "40 200"));
        ring.Children.Add(new Image { Source = logo, Width = 232, VerticalAlignment = VerticalAlignment.Center });
        all.Children.Add(ring);

        all.Children.Add(Line("TOY STORY CORE", 46, Colors.White, 28));
        step = Line("Das Spielzimmer wird aufgeschlossen …", 19, Color.FromRgb(175, 186, 214), 8); all.Children.Add(step);

        var track = new Border { Width = 560, Height = 12, CornerRadius = new CornerRadius(6), Background = new SolidColorBrush(Color.FromArgb(60, 255, 255, 255)), Margin = new Thickness(0, 34, 0, 0), ClipToBounds = true };
        var fill = new Border { Width = 0, Height = 12, CornerRadius = new CornerRadius(6), HorizontalAlignment = HorizontalAlignment.Left, Background = new LinearGradientBrush(Color.FromRgb(232, 36, 48), Color.FromRgb(255, 205, 40), 0) };
        track.Child = fill; all.Children.Add(track);
        // Der Balken naehert sich dem Ende und wird erst voll, wenn das Spiel wirklich bereit ist.
        fill.BeginAnimation(WidthProperty, new DoubleAnimation(20, 520, TimeSpan.FromSeconds(9)) { EasingFunction = new CubicEase { EasingMode = EasingMode.EaseOut } });
        all.Children.Add(Line(hint, 15, Color.FromRgb(125, 138, 172), 46));
        Content = new Viewbox { Child = new Grid { Width = 1280, Height = 720, Children = { all } } };
        Fill = fill;
    }
    readonly Border Fill;

    static Ellipse Spinner(double size, double thickness, Color color, double seconds, int direction, string dashes) {
        var e = new Ellipse { Width = size, Height = size, Stroke = new SolidColorBrush(color), StrokeThickness = thickness, StrokeDashArray = DoubleCollection.Parse(dashes), RenderTransformOrigin = new Point(0.5, 0.5) };
        var r = new RotateTransform(); e.RenderTransform = r;
        r.BeginAnimation(RotateTransform.AngleProperty, new DoubleAnimation(0, 360 * direction, TimeSpan.FromSeconds(seconds)) { RepeatBehavior = RepeatBehavior.Forever });
        return e;
    }

    public void Finish() {
        step.Text = "Los geht's!";
        Fill.BeginAnimation(WidthProperty, new DoubleAnimation(560, TimeSpan.FromSeconds(0.3)));
        var fade = new DoubleAnimation(1, 0, TimeSpan.FromSeconds(0.45)) { BeginTime = TimeSpan.FromSeconds(0.45) };
        var black = new DoubleAnimation(1, 0, TimeSpan.FromSeconds(0.45)) { BeginTime = TimeSpan.FromSeconds(0.45) };
        black.Completed += delegate { Close(); };
        ((UIElement)Content).BeginAnimation(OpacityProperty, fade);
        BeginAnimation(OpacityProperty, black);
    }
}
