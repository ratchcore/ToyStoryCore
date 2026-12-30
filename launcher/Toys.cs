using System;
using System.Collections.Generic;
using System.Globalization;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using System.Windows.Media.Animation;
using System.Windows.Media.Media3D;

// Eigene 3D-Spielzeugwelt: Kinderzimmer bei Nacht mit selbst entworfenem Spielzeug.
class ToyRoom : Grid {
    readonly Viewport3D view = new Viewport3D();
    readonly Model3DGroup toys = new Model3DGroup();
    static readonly Random rnd = new Random(5);

    public ToyRoom() {
        Background = new SolidColorBrush(C("#07081A"));
        view.Camera = new PerspectiveCamera(new Point3D(0, 3.6, 13), new Vector3D(0, -0.12, -1), new Vector3D(0, 1, 0), 45);
        var all = new Model3DGroup();
        all.Children.Add(new AmbientLight(C("#34344E")));
        all.Children.Add(new DirectionalLight(C("#5A6CE0"), new Vector3D(0.7, -0.9, -0.6)));
        all.Children.Add(Lamp("#FF3A40", 2.8, 2.6, 2.2, 0.05)); all.Children.Add(Lamp("#FFC27A", -5.5, 4.5, 5, 0.03)); all.Children.Add(Lamp("#FFFFFF", 4, 6, 8, 0.02));

        BuildToys();
        // Spiegelbild unter dem halbtransparenten Boden, danach Boden, danach die echten Modelle.
        var mirror = new Model3DGroup { Transform = new ScaleTransform3D(1, -1, 1) }; mirror.Children.Add(toys);
        all.Children.Add(Wall()); all.Children.Add(mirror); all.Children.Add(Floor()); all.Children.Add(toys);
        view.Children.Add(new ModelVisual3D { Content = all }); Children.Add(view);
        // Unten abdunkeln, damit Text lesbar bleibt.
        var shade = new LinearGradientBrush(C("#00050510"), C("#F0050510"), 90); shade.GradientStops.Insert(1, new GradientStop(C("#00050510"), 0.72));
        Children.Add(new Border { Background = shade, IsHitTestVisible = false });
    }

    static Color C(string s) { return (Color)ColorConverter.ConvertFromString(s); }
    static Light Lamp(string c, double x, double y, double z, double fall) { return new PointLight(C(c), new Point3D(x, y, z)) { ConstantAttenuation = 0.5, QuadraticAttenuation = fall }; }
    static Material Plastic(string c) { return Shiny(new SolidColorBrush(C(c)), 60, "#C8FFFFFF"); }
    static Material Shiny(Brush b, double power, string spec) {
        var g = new MaterialGroup(); g.Children.Add(new DiffuseMaterial(b)); g.Children.Add(new SpecularMaterial(new SolidColorBrush(C(spec)), power)); return g;
    }
    static Material Glow(string c) { var g = new MaterialGroup(); g.Children.Add(new DiffuseMaterial(Brushes.Black)); g.Children.Add(new EmissiveMaterial(new SolidColorBrush(C(c)))); return g; }
    static Material Chrome() {
        var b = new LinearGradientBrush { StartPoint = new Point(0, 0), EndPoint = new Point(0, 1) };
        foreach (var s in new[] { "#FFFFFF|0", "#7D8798|0.35", "#E8EDF5|0.5", "#4C5364|0.62", "#C9D1DF|1" }) { var p = s.Split('|'); b.GradientStops.Add(new GradientStop(C(p[0]), double.Parse(p[1], CultureInfo.InvariantCulture))); }
        return Shiny(b, 90, "#FFFFFFFF");
    }
    static Model3D Mesh(MeshGeometry3D m, Material mat, Transform3D t = null) { return new GeometryModel3D(m, mat) { BackMaterial = mat, Transform = t ?? Transform3D.Identity }; }
    static Transform3D At(double x, double y, double z, double turn = 0) {
        var g = new Transform3DGroup(); if (turn != 0) g.Children.Add(new RotateTransform3D(new AxisAngleRotation3D(new Vector3D(0, 1, 0), turn)));
        g.Children.Add(new TranslateTransform3D(x, y, z)); return g;
    }

    // Rotationskoerper aus einem Profil (Radius, Hoehe).
    static MeshGeometry3D Lathe(int seg, params double[] rh) {
        var m = new MeshGeometry3D(); int n = rh.Length / 2;
        for (int i = 0; i < n; i++) for (int s = 0; s <= seg; s++) {
            double a = 2 * Math.PI * s / seg; m.Positions.Add(new Point3D(Math.Cos(a) * rh[2 * i], rh[2 * i + 1], Math.Sin(a) * rh[2 * i]));
            m.TextureCoordinates.Add(new Point((double)s / seg, 1 - (double)i / (n - 1)));
        }
        for (int i = 0; i < n - 1; i++) for (int s = 0; s < seg; s++) Quad(m, i * (seg + 1) + s, i * (seg + 1) + s + 1, (i + 1) * (seg + 1) + s + 1, (i + 1) * (seg + 1) + s);
        return m;
    }
    static void Quad(MeshGeometry3D m, int a, int b, int c, int d) { foreach (int i in new[] { a, c, b, a, d, c }) m.TriangleIndices.Add(i); }
    static MeshGeometry3D Ball(double r) { var p = new List<double>(); for (int i = 0; i <= 28; i++) { double a = Math.PI * i / 28 - Math.PI / 2; p.Add(Math.Max(0.0001, Math.Cos(a) * r)); p.Add(Math.Sin(a) * r); } return Lathe(48, p.ToArray()); }
    static MeshGeometry3D Ring(double R, double r) { var p = new List<double>(); for (int i = 0; i <= 24; i++) { double a = 2 * Math.PI * i / 24; p.Add(R + Math.Cos(a) * r); p.Add(Math.Sin(a) * r); } return Lathe(56, p.ToArray()); }

    // Quader mit abgerundeten Kanten; Texturkoordinaten je Seite 0..1.
    static MeshGeometry3D Box(double w, double h, double d, double r) {
        var m = new MeshGeometry3D(); const int N = 12;
        var dirs = new[] { new Vector3D(0, 0, 1), new Vector3D(0, 0, -1), new Vector3D(1, 0, 0), new Vector3D(-1, 0, 0), new Vector3D(0, 1, 0), new Vector3D(0, -1, 0) };
        foreach (var n in dirs) {
            Vector3D up = n.Y != 0 ? new Vector3D(0, 0, -n.Y) : new Vector3D(0, 1, 0), rt = Vector3D.CrossProduct(up, n); int o = m.Positions.Count;
            for (int i = 0; i <= N; i++) for (int j = 0; j <= N; j++) {
                double u = Ease(i, N), v = Ease(j, N); Vector3D p = n + rt * u + up * v; p = new Vector3D(p.X * w / 2, p.Y * h / 2, p.Z * d / 2);
                var core = new Vector3D(Cl(p.X, w / 2 - r), Cl(p.Y, h / 2 - r), Cl(p.Z, d / 2 - r)); var e = p - core; if (e.Length > 1e-9) e.Normalize(); else e = n;
                m.Positions.Add((Point3D)(core + e * r)); m.Normals.Add(e); m.TextureCoordinates.Add(new Point((u + 1) / 2, (1 - v) / 2));
            }
            for (int i = 0; i < N; i++) for (int j = 0; j < N; j++) Quad(m, o + i * (N + 1) + j, o + (i + 1) * (N + 1) + j, o + (i + 1) * (N + 1) + j + 1, o + i * (N + 1) + j + 1);
        }
        // Umlaufsinn umkehren, damit die Aussenseite vorne liegt.
        for (int i = 0; i < m.TriangleIndices.Count; i += 3) { int t = m.TriangleIndices[i + 1]; m.TriangleIndices[i + 1] = m.TriangleIndices[i + 2]; m.TriangleIndices[i + 2] = t; }
        return m;
    }
    static double Ease(int i, int n) { return Math.Sin((2.0 * i / n - 1) * Math.PI / 2); } // Punkte dichter an den Kanten
    static double Cl(double v, double l) { return Math.Max(-l, Math.Min(l, v)); }

    static DrawingBrush Paint(double w, double h, Action<DrawingContext> draw) {
        var g = new DrawingGroup(); using (var d = g.Open()) { d.PushClip(new RectangleGeometry(new Rect(0, 0, w, h))); draw(d); d.Pop(); }
        var b = new DrawingBrush(g) { Viewbox = new Rect(0, 0, w, h), ViewboxUnits = BrushMappingMode.Absolute, Stretch = Stretch.Fill }; RenderOptions.SetCachingHint(b, CachingHint.Cache); return b;
    }
    static void Grain(DrawingContext d, double w, double h, string baseCol, string line, int count) {
        d.DrawRectangle(new SolidColorBrush(C(baseCol)), null, new Rect(0, 0, w, h));
        for (int i = 0; i < count; i++) {
            double y = rnd.NextDouble() * h, a = rnd.NextDouble() * 5; var g = new StreamGeometry();
            using (var c = g.Open()) { c.BeginFigure(new Point(0, y), false, false); c.BezierTo(new Point(w * 0.3, y + a), new Point(w * 0.6, y - a), new Point(w, y + a / 2), true, false); }
            var col = C(line); col.A = (byte)(20 + rnd.Next(70)); d.DrawGeometry(null, new Pen(new SolidColorBrush(col), 0.6 + rnd.NextDouble() * 1.6), g);
        }
    }
    // Holzwuerfel mit farbigem Rahmen und eingelegtem Zeichen.
    static Material BlockFace(string color, string sign) {
        return Shiny(Paint(200, 200, d => {
            Grain(d, 200, 200, "#D9A566", "#7A4A1C", 34);
            d.DrawRoundedRectangle(null, new Pen(new SolidColorBrush(C(color)), 20), new Rect(20, 20, 160, 160), 18, 18);
            var t = new FormattedText(sign, CultureInfo.InvariantCulture, FlowDirection.LeftToRight, new Typeface(new FontFamily("Bahnschrift"), FontStyles.Normal, FontWeights.Bold, FontStretches.Normal), 120, new SolidColorBrush(C(color)));
            d.DrawText(t, new Point(100 - t.Width / 2, 100 - t.Height / 2));
        }), 30, "#70FFFFFF");
    }

    static Model3D Wall() {
        var m = new MeshGeometry3D(); foreach (var p in new[] { new Point3D(-9, 0, -4), new Point3D(9, 0, -4), new Point3D(9, 10, -4), new Point3D(-9, 10, -4) }) m.Positions.Add(p);
        foreach (var p in new[] { new Point(0, 1), new Point(1, 1), new Point(1, 0), new Point(0, 0) }) m.TextureCoordinates.Add(p); foreach (int i in new[] { 0, 1, 2, 0, 2, 3 }) m.TriangleIndices.Add(i);
        var b = Paint(1800, 1000, d => {
            d.DrawRectangle(new LinearGradientBrush(C("#0B0D2C"), C("#2B1545"), 90), null, new Rect(0, 0, 1800, 1000));
            for (int x = 0; x < 1800; x += 75) d.DrawRectangle(new SolidColorBrush(C(x / 75 % 2 == 0 ? "#0CFFFFFF" : "#12000000")), null, new Rect(x, 0, 75, 800));
            // Holzpaneele unten mit Neonleiste
            d.DrawRectangle(new LinearGradientBrush(C("#3A1A3C"), C("#1B0C22"), 90), null, new Rect(0, 800, 1800, 200));
            for (int x = 0; x < 1800; x += 120) d.DrawRoundedRectangle(null, new Pen(new SolidColorBrush(C("#30FFFFFF")), 2), new Rect(x + 12, 826, 96, 150), 8, 8);
            d.DrawRectangle(new LinearGradientBrush(C("#00FF2A33"), C("#80FF2A33"), 90), null, new Rect(0, 730, 1800, 62));
            d.DrawRectangle(new SolidColorBrush(C("#FF5058")), null, new Rect(0, 790, 1800, 8));
            // Fenster mit Mond
            var win = new Rect(730, 395, 330, 310);
            d.DrawRoundedRectangle(new LinearGradientBrush(C("#1A2C8C"), C("#6A4BC8"), 90), new Pen(new SolidColorBrush(C("#8A93B8")), 16), win, 22, 22);
            for (int i = 0; i < 40; i++) d.DrawEllipse(new SolidColorBrush(Color.FromArgb((byte)rnd.Next(90, 255), 255, 255, 255)), null, new Point(745 + rnd.NextDouble() * 300, 410 + rnd.NextDouble() * 280), 1.6, 1.6);
            var halo = new RadialGradientBrush(C("#90FFF3C8"), C("#00FFF3C8")); d.DrawEllipse(halo, null, new Point(985, 520), 90, 90); d.DrawEllipse(new SolidColorBrush(C("#FFF6D8")), null, new Point(985, 520), 38, 38);
            var bar = new Pen(new SolidColorBrush(C("#8A93B8")), 9); d.DrawLine(bar, new Point(895, 395), new Point(895, 705)); d.DrawLine(bar, new Point(730, 600), new Point(1060, 600));
            // Regal mit bunten Buechern
            string[] cols = { "#E5383B", "#2D7DF6", "#FFC02E", "#25B45C", "#8C52E0", "#FF7A2F" }; double bx = 1420;
            for (int i = 0; i < 13; i++) { double w = 18 + rnd.Next(16), h = 92 + rnd.Next(46); d.DrawRoundedRectangle(new SolidColorBrush(C(cols[i % 6])), null, new Rect(bx, 560 - h, w, h), 4, 4); d.DrawRectangle(new SolidColorBrush(C("#70FFFFFF")), null, new Rect(bx + 3, 560 - h + 16, w - 6, 4)); bx += w + 2; }
            d.DrawRoundedRectangle(new SolidColorBrush(C("#9C6532")), null, new Rect(1390, 560, 420, 20), 5, 5); d.DrawRectangle(new SolidColorBrush(C("#C0FF4A52")), null, new Rect(1396, 581, 414, 4));
        });
        var g = new MaterialGroup(); g.Children.Add(new DiffuseMaterial(b)); g.Children.Add(new EmissiveMaterial(b) { Color = C("#8C8C8C") });
        return new GeometryModel3D(m, g);
    }
    static Model3D Floor() {
        var m = new MeshGeometry3D(); foreach (var p in new[] { new Point3D(-9, 0, 7), new Point3D(9, 0, 7), new Point3D(9, 0, -4), new Point3D(-9, 0, -4) }) m.Positions.Add(p);
        foreach (var p in new[] { new Point(0, 1), new Point(1, 1), new Point(1, 0), new Point(0, 0) }) m.TextureCoordinates.Add(p); foreach (int i in new[] { 0, 1, 2, 0, 2, 3 }) m.TriangleIndices.Add(i);
        var b = Paint(1800, 1100, d => {
            string[] tone = { "#6B3A1E", "#7A4424", "#5E3219", "#744021" };
            for (int i = 0; i < 18; i++) { d.PushTransform(new MatrixTransform(0, 1, -1, 0, i * 100 + 100, 0)); Grain(d, 1100, 97, tone[i % 4], "#2A1206", 22); d.Pop(); }
        });
        b.Opacity = 0.84; return new GeometryModel3D(m, Shiny(b, 70, "#60FF8A80"));
    }

    void Add(Model3D m) { toys.Children.Add(m); }
    void Shadow(double x, double z, double r) {
        var m = new MeshGeometry3D(); foreach (var p in new[] { new Point3D(-r, 0, r), new Point3D(r, 0, r), new Point3D(r, 0, -r), new Point3D(-r, 0, -r) }) m.Positions.Add(p);
        foreach (var p in new[] { new Point(0, 1), new Point(1, 1), new Point(1, 0), new Point(0, 0) }) m.TextureCoordinates.Add(p); foreach (int i in new[] { 0, 1, 2, 0, 2, 3 }) m.TriangleIndices.Add(i);
        Add(new GeometryModel3D(m, new DiffuseMaterial(new RadialGradientBrush(C("#B0000000"), C("#00000000")))) { Transform = new TranslateTransform3D(x, 0.012, z) });
    }
    static RotateTransform3D Spin(double seconds, Vector3D axis) {
        var a = new AxisAngleRotation3D(axis, 0); a.BeginAnimation(AxisAngleRotation3D.AngleProperty, new DoubleAnimation(0, 360, TimeSpan.FromSeconds(seconds)) { RepeatBehavior = RepeatBehavior.Forever }); return new RotateTransform3D(a);
    }

    void BuildToys() {
        // Buehne fuer das Logo
        Shadow(2.85, -1, 2.4);
        Add(Mesh(Lathe(72, 0, 0.0, 1.62, 0.0, 1.7, 0.06, 1.7, 0.2, 1.6, 0.27, 0, 0.27), Plastic("#23263F"), At(2.85, 0, -1)));
        Add(Mesh(Ring(1.64, 0.035), Glow("#FF3A42"), At(2.85, 0.25, -1)));
        Add(Mesh(Lathe(72, 0, 0.27, 1.25, 0.27, 1.32, 0.32, 1.32, 0.42, 1.25, 0.48, 0, 0.48), Chrome(), At(2.85, 0, -1)));

        // Holzwuerfel
        var cubes = new[] { new[] { 5.05, 0.55, -1.7, 18 }, new[] { 6.2, 0.55, -1.5, -14 }, new[] { 5.55, 1.65, -1.65, -6 }, new[] { 0.35, 0.4, -2.2, 28 } };
        string[] col = { "#E5383B", "#2D7DF6", "#25B45C", "#FFB800" }, sign = { "R", "2", "C", "+" };
        for (int i = 0; i < 4; i++) { double s = i == 3 ? 0.8 : 1.08; if (i != 2) Shadow(cubes[i][0], cubes[i][2], s); Add(Mesh(Box(s, s, s, 0.09), BlockFace(col[i], sign[i]), At(cubes[i][0], cubes[i][1], cubes[i][2], cubes[i][3]))); }

        // Ringpyramide
        Shadow(0.9, -0.6, 1); Add(Mesh(Lathe(48, 0, 0, 0.62, 0, 0.66, 0.05, 0.62, 0.12, 0, 0.14), Plastic("#F4F1E8"), At(0.9, 0, -0.6)));
        string[] rc = { "#E5383B", "#FF8A1F", "#FFCB2E", "#25B45C", "#2D7DF6" };
        for (int i = 0; i < 5; i++) Add(Mesh(Ring(0.42 - i * 0.055, 0.145), Plastic(rc[i]), At(0.9, 0.27 + i * 0.25, -0.6)));
        Add(Mesh(Ball(0.17), Plastic("#8C52E0"), At(0.9, 1.6, -0.6)));

        // Kreisel, dreht sich
        var top = new Model3DGroup(); var bands = new LinearGradientBrush { StartPoint = new Point(0, 0), EndPoint = new Point(1, 0), SpreadMethod = GradientSpreadMethod.Repeat, MappingMode = BrushMappingMode.RelativeToBoundingBox };
        string[] bc = { "#E5383B", "#FFCB2E", "#2D7DF6", "#F4F1E8" };
        for (int i = 0; i < 8; i++) { bands.GradientStops.Add(new GradientStop(C(bc[i % 4]), i / 8.0)); bands.GradientStops.Add(new GradientStop(C(bc[i % 4]), (i + 1) / 8.0)); }
        top.Children.Add(Mesh(Lathe(64, 0.01, 0, 0.1, 0.12, 0.42, 0.38, 0.5, 0.5, 0.42, 0.6, 0.12, 0.7, 0.06, 0.74), Shiny(bands, 70, "#FFFFFFFF")));
        top.Children.Add(Mesh(Lathe(24, 0.05, 0.7, 0.05, 1.0, 0.09, 1.03, 0.09, 1.1, 0.001, 1.13), Chrome()));
        var tt = new Transform3DGroup(); tt.Children.Add(Spin(1.6, new Vector3D(0, 1, 0))); tt.Children.Add(new RotateTransform3D(new AxisAngleRotation3D(new Vector3D(0, 0, 1), -9))); tt.Children.Add(Spin(7, new Vector3D(0, 1, 0))); tt.Children.Add(new TranslateTransform3D(4.55, 0, 0)); top.Transform = tt;
        Shadow(4.55, 0, 0.7); Add(top);

        // Holzeisenbahn faehrt durchs Zimmer
        var train = new Model3DGroup(); Material wood = Shiny(Paint(200, 200, d => Grain(d, 200, 200, "#D9A566", "#7A4A1C", 34)), 30, "#60FFFFFF");
        Action<Model3D> T = m => train.Children.Add(m); var side = new RotateTransform3D(new AxisAngleRotation3D(new Vector3D(0, 0, 1), -90)); var wheel = Lathe(28, 0, -0.07, 0.07, -0.07, 0.07, -0.07, 0.08, -0.04, 0.08, -0.04, 0.16, -0.04, 0.16, -0.04, 0.19, -0.03, 0.19, -0.03, 0.19, 0.03, 0.19, 0.03, 0.16, 0.04, 0.16, 0.04, 0.08, 0.04, 0.08, 0.04, 0.07, 0.07, 0.07, 0.07, 0, 0.07);
        Action<double, string> Wheels = (x, c) => { foreach (double dx in new[] { -0.36, 0.36 }) foreach (double z in new[] { -0.36, 0.36 }) { var g = new Transform3DGroup(); g.Children.Add(new RotateTransform3D(new AxisAngleRotation3D(new Vector3D(1, 0, 0), 90))); g.Children.Add(new TranslateTransform3D(x + dx, 0.19, z)); T(Mesh(wheel, Plastic(c), g)); } };
        T(Mesh(Box(1.3, 0.16, 0.62, 0.05), wood, At(0, 0.32, 0))); Wheels(0, "#E5383B"); T(Mesh(Box(0.46, 0.72, 0.6, 0.06), Plastic("#2D7DF6"), At(-0.38, 0.74, 0))); T(Mesh(Box(0.6, 0.1, 0.72, 0.04), Plastic("#FFCB2E"), At(-0.38, 1.14, 0)));
        var boiler = new Transform3DGroup(); boiler.Children.Add(side); boiler.Children.Add(new TranslateTransform3D(-0.2, 0.64, 0)); T(Mesh(Lathe(40, 0, 0, 0.25, 0, 0.27, 0.03, 0.27, 0.78, 0.22, 0.86, 0, 0.88), Plastic("#E5383B"), boiler));
        T(Mesh(Lathe(28, 0.09, 0, 0.09, 0.22, 0.15, 0.32, 0.13, 0.34, 0, 0.3), Chrome(), At(0.4, 0.86, 0))); T(Mesh(Ball(0.075), Glow("#FFE9A0"), At(0.69, 0.64, 0)));
        string[] wc = { "#25B45C", "#FF8A1F" };
        for (int i = 0; i < 2; i++) { double x = -1.6 - i * 1.5; T(Mesh(Box(0.4, 0.06, 0.1, 0.02), Chrome(), At(x + 0.78, 0.3, 0))); T(Mesh(Box(1.2, 0.16, 0.62, 0.05), wood, At(x, 0.32, 0))); Wheels(x, "#FFCB2E"); T(Mesh(Box(1.1, 0.34, 0.58, 0.06), Plastic(wc[i]), At(x, 0.55, 0)));
            for (int k = 0; k < 3; k++) T(Mesh(Ball(0.16), Plastic(rc[(k + i * 2) % 5]), At(x - 0.33 + k * 0.33, 0.8, 0))); }
        var move = new TranslateTransform3D(0, 0, 0.75); train.Transform = move; Add(train);
        var loop = new DoubleAnimationUsingKeyFrames { RepeatBehavior = RepeatBehavior.Forever, Duration = TimeSpan.FromSeconds(38) };
        loop.KeyFrames.Add(new DiscreteDoubleKeyFrame(-0.9, KeyTime.FromTimeSpan(TimeSpan.Zero))); loop.KeyFrames.Add(new LinearDoubleKeyFrame(10.5, KeyTime.FromTimeSpan(TimeSpan.FromSeconds(19))));
        loop.KeyFrames.Add(new DiscreteDoubleKeyFrame(-7, KeyTime.FromTimeSpan(TimeSpan.FromSeconds(19.01)))); loop.KeyFrames.Add(new LinearDoubleKeyFrame(-0.9, KeyTime.FromTimeSpan(TimeSpan.FromSeconds(38))));
        move.BeginAnimation(TranslateTransform3D.OffsetXProperty, loop);
    }
}
