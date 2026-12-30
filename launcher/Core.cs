using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Runtime.InteropServices;
using System.Text;
using System.Text.RegularExpressions;
using System.Threading;

[assembly: System.Reflection.AssemblyTitle("Toy Story Core for Windows")]
[assembly: System.Reflection.AssemblyVersion("1.0.0.0")]

// Belegung: "k:<RetroArch-Taste>" fuer Tastatur, "m:<Maustaste>" fuer Maus.
class Pad {
    public string Id, Label, Def;
    public Pad(string id, string label, string def) { Id = id; Label = label; Def = def; }
    public static readonly Pad[] All = {
        new Pad("up", "Steuerkreuz hoch", "k:w"),
        new Pad("down", "Steuerkreuz runter", "k:s"),
        new Pad("left", "Steuerkreuz links", "k:a"),
        new Pad("right", "Steuerkreuz rechts", "k:d"),
        new Pad("b", "Kreuz (X)", "k:space"),
        new Pad("y", "Quadrat", "m:1"),
        new Pad("a", "Kreis", "k:q"),
        new Pad("x", "Dreieck", "k:e"),
        new Pad("l", "L1 (Zielansicht)", "m:2"),
        new Pad("r", "R1", "k:r"),
        new Pad("l2", "L2", "k:num1"),
        new Pad("r2", "R2", "k:num3"),
        new Pad("start", "Start", "k:enter"),
        new Pad("select", "Select", "k:backspace"),
        new Pad("sprint", "Sprinten", "k:shift"),
    };
}

static class Settings {
    static readonly Dictionary<string, string> V = new Dictionary<string, string>();
    public static string Get(string k, string d) { string v; return V.TryGetValue(k, out v) ? v : d; }
    public static void Set(string k, string v) { V[k] = v; }
    public static void Load() {
        if (!File.Exists(Paths.Ini)) return;
        foreach (string line in File.ReadAllLines(Paths.Ini, Encoding.UTF8)) {
            int i = line.IndexOf('=');
            if (i > 0) V[line.Substring(0, i)] = line.Substring(i + 1);
        }
    }
    public static void Save() {
        var l = new List<string>();
        foreach (var kv in V) l.Add(kv.Key + "=" + kv.Value);
        l.Sort(StringComparer.Ordinal);
        File.WriteAllLines(Paths.Ini, l.ToArray(), new UTF8Encoding(false));
    }
}

static class Paths {
    public static readonly string App = AppDomain.CurrentDomain.BaseDirectory.TrimEnd('\\');
    public static readonly string Game = Path.Combine(App, "spiel");
    public static readonly string Exe = Path.Combine(Game, "Toy_Story_2_Recomp__DE_Testversion_.exe");
    public static readonly string Data = Path.Combine(App, "daten");
    public static readonly string Mods = Path.Combine(App, "mods");
    public static readonly string Ini = Path.Combine(Data, "launcher.ini");
    public static readonly string Cue = Path.Combine(Game, "spiel.cue");
}

static class Disc {
    public const string Serial = "SLES_024.06";

    // Liefert die BIN/ISO-Datei. Eine CUE mit falschem Dateinamen wird toleriert.
    public static string ResolveImage(string path) {
        if (!string.Equals(Path.GetExtension(path), ".cue", StringComparison.OrdinalIgnoreCase)) return path;
        string dir = Path.GetDirectoryName(path);
        Match m = Regex.Match(File.ReadAllText(path), "FILE\\s+\"([^\"]+)\"", RegexOptions.IgnoreCase);
        if (m.Success) {
            string p = Path.Combine(dir, m.Groups[1].Value);
            if (File.Exists(p)) return p;
        }
        string same = Path.ChangeExtension(path, ".bin");
        if (File.Exists(same)) return same;
        throw new Exception("Die in der CUE-Datei genannte BIN-Datei wurde nicht gefunden.");
    }

    // Prueft das Dateisystem des Images und gibt die Sektorgroesse zurueck.
    public static int Check(string image) {
        using (var fs = new FileStream(image, FileMode.Open, FileAccess.Read, FileShare.Read)) {
            foreach (int size in new[] { 2352, 2048 }) {
                int off = size == 2352 ? 24 : 0;
                byte[] pvd = Read(fs, 16, size, off);
                if (pvd == null || Encoding.ASCII.GetString(pvd, 1, 5) != "CD001") continue;
                uint lba = BitConverter.ToUInt32(pvd, 158);
                uint len = BitConverter.ToUInt32(pvd, 166);
                for (uint s = 0; s < len / 2048 && s < 64; s++) {
                    byte[] b = Read(fs, lba + s, size, off);
                    if (b == null) break;
                    if (Encoding.ASCII.GetString(b).Contains(Serial)) return size;
                }
                throw new Exception("Das ist ein PS1-Image, aber nicht die deutsche Version von Toy Story 2 (SLES-02406).");
            }
        }
        throw new Exception("Die Datei ist kein lesbares PS1-Image (BIN oder ISO).");
    }

    static byte[] Read(FileStream fs, uint lba, int size, int off) {
        long pos = (long)lba * size + off;
        if (pos + 2048 > fs.Length) return null;
        var b = new byte[2048];
        fs.Position = pos;
        int n = 0;
        while (n < b.Length) { int r = fs.Read(b, n, b.Length - n); if (r <= 0) return null; n += r; }
        return b;
    }

    // Liest eine Datei aus dem Hauptverzeichnis des Images.
    public static byte[] ReadFile(string image, string name) {
        int size = Check(image), off = size == 2352 ? 24 : 0;
        using (var fs = new FileStream(image, FileMode.Open, FileAccess.Read, FileShare.Read)) {
            byte[] pvd = Read(fs, 16, size, off);
            uint lba = BitConverter.ToUInt32(pvd, 158), len = BitConverter.ToUInt32(pvd, 166);
            for (uint s = 0; s < len / 2048 && s < 64; s++) {
                byte[] d = Read(fs, lba + s, size, off);
                if (d == null) break;
                for (int i = 0; i < 2048 && d[i] != 0; i += d[i]) {
                    if (Encoding.ASCII.GetString(d, i + 33, d[i + 32]) != name) continue;
                    uint at = BitConverter.ToUInt32(d, i + 2), n = BitConverter.ToUInt32(d, i + 10);
                    var all = new byte[n];
                    for (uint k = 0; k * 2048 < n; k++) Array.Copy(Read(fs, at + k, size, off), 0, all, k * 2048, Math.Min(2048, n - k * 2048));
                    return all;
                }
            }
        }
        throw new Exception("Das Spielprogramm wurde auf der Disc nicht gefunden.");
    }

    // Eigene CUE mit vollem Pfad: die Dateien des Nutzers bleiben unveraendert.
    public static void WriteCue(string image, int sector) {
        string mode = sector == 2352 ? "MODE2/2352" : "MODE1/2048";
        File.WriteAllText(Paths.Cue, "FILE \"" + Path.GetFullPath(image) + "\" BINARY\r\n  TRACK 01 " + mode +
            "\r\n    INDEX 01 00:00:00\r\n", new UTF8Encoding(false));
    }
}

// Das rekompilierte Spiel im Ordner "spiel": Einstellungen schreiben und starten.
static class Game {
    public const string ReadyEvent = "ToyStoryCore.TitleReady";

    static string Flag(string key, string def) { return Settings.Get(key, def) == "1" ? "1" : "0"; }
    static string One(string key, string def, params string[] allowed) {
        string v = Settings.Get(key, def);
        return Array.IndexOf(allowed, v) >= 0 ? v : def;
    }
    static string Aspect() {
        Match m = Regex.Match(Settings.Get("breitbild", "enabled (16:9)"), @"\d+:\d+");
        return m.Success ? m.Value : "4:3";
    }

    // Tastennamen des Launchers (nach Lage auf der Tastatur) in die Namen des Spiels.
    static string SdlName(string bind) {
        if (bind.StartsWith("m:")) {
            switch (bind.Substring(2)) { case "1": return "Mouse1"; case "2": return "Mouse3"; case "3": return "Mouse2"; case "4": return "Mouse4"; case "5": return "Mouse5"; }
            return "None";
        }
        string k = bind.Substring(2);
        if (k.Length == 1) return k.ToUpperInvariant();
        if (k.StartsWith("num") && k.Length == 4) return k.Substring(3);
        if (k.StartsWith("keypad")) return "Keypad " + k.Substring(6);
        var names = new Dictionary<string, string> {
            { "enter", "Return" }, { "space", "Space" }, { "tab", "Tab" }, { "backspace", "Backspace" },
            { "shift", "Left Shift" }, { "rshift", "Right Shift" }, { "ctrl", "Left Ctrl" }, { "rctrl", "Right Ctrl" },
            { "alt", "Left Alt" }, { "ralt", "Right Alt" }, { "capslock", "CapsLock" },
            { "up", "Up" }, { "down", "Down" }, { "left", "Left" }, { "right", "Right" },
            { "home", "Home" }, { "end", "End" }, { "pageup", "PageUp" }, { "pagedown", "PageDown" }, { "insert", "Insert" }, { "del", "Delete" },
            { "minus", "-" }, { "equals", "=" }, { "leftbracket", "[" }, { "rightbracket", "]" }, { "semicolon", ";" },
            { "quote", "'" }, { "backquote", "`" }, { "backslash", "\\" }, { "period", "." }, { "slash", "/" },
            { "kp_enter", "Keypad Enter" }, { "add", "Keypad +" }, { "subtract", "Keypad -" }, { "multiply", "Keypad *" }, { "divide", "Keypad /" }, { "kp_period", "Keypad ." } };
        string n; return names.TryGetValue(k, out n) ? n : "None";
    }
    static string Bind(Pad p) { return Settings.Get("taste." + p.Id, p.Def); }

    static void WriteKeys() {
        var used = new HashSet<string>();
        foreach (Pad p in Pad.All) used.Add(SdlName(Bind(p)));
        var pad = new Dictionary<string, string> { { "b", "cross" }, { "y", "square" }, { "a", "circle" }, { "x", "triangle" }, { "l", "l1" }, { "r", "r1" } };
        var l = new List<string> { "# wird vom Launcher geschrieben", "[player1]" };
        var sticks = new List<string>();
        foreach (Pad p in Pad.All) {
            if (p.Id == "sprint") continue;
            string name; if (!pad.TryGetValue(p.Id, out name)) name = p.Id;
            string v = SdlName(Bind(p));
            // Pfeiltasten und Esc zusaetzlich, solange sie nicht anders belegt sind.
            string extra = p.Id == "up" ? "Up" : p.Id == "down" ? "Down" : p.Id == "left" ? "Left" : p.Id == "right" ? "Right" : p.Id == "start" ? "Escape" : null;
            if (extra != null && !used.Contains(extra)) v += ", " + extra;
            l.Add(name + " = " + v);
            if (p.Id == "up" || p.Id == "down" || p.Id == "left" || p.Id == "right") sticks.Add("ls_" + name + " = " + v);
        }
        l.Add("l3 = None"); l.Add("r3 = None"); l.AddRange(sticks);
        foreach (string s in new[] { "up", "down", "left", "right" }) l.Add("rs_" + s + " = None");
        File.WriteAllLines(Path.Combine(Paths.Game, "keybinds.ini"), l.ToArray(), new UTF8Encoding(false));
    }

    static void WriteConfig() {
        var utf8 = new UTF8Encoding(false);
        string aa = One("kanten", "fxaa_hq", "off", "fxaa", "fxaa_hq");
        File.WriteAllLines(Path.Combine(Paths.Game, "game.toml"), new[] {
            "# wird vom Launcher geschrieben",
            "[game]", "name = \"ToyStory2\"", "id = \"SLES-02406\"", "players = 1", "exe = \"disc/SLES_024.06\"",
            "load_address = \"0x80010000\"", "entry_pc = \"0x80083128\"", "text_size = \"0x00091800\"", "stack_base = \"0x801FFFF0\"", "",
            "[recompiler]", "seeds = \"seeds/ghidra_funcs.txt\"", "out_dir = \"generated\"", "strict = true", "mod_function_entry_funcs = [\"0x80083254\"]", "",
            "[runtime]", "window_title = \"" + GameWindow.Title + "\"", "memcard_dir = \"saves\"", "overlay_cache = true", "",
            "[video]", "renderer = \"opengl\"", "aspect_ratio = \"4:3\"",
            "internal_resolution = \"" + One("bildhoehe", "display", "native", "720p", "1080p", "1440p", "4k", "display") + "\"",
            "texture_filtering = \"" + One("filter", "bilinear", "nearest", "bilinear", "xbr") + "\"",
            "fmv_filter = \"bicubic\"", "antialiasing = " + (aa == "off" ? "false" : "true"), "antialiasing_mode = \"" + aa + "\"",
            "perspective_texturing = " + (Settings.Get("pgxp", "1") == "1" ? "true" : "false"),
            "geometry_correction = false", "dithering = \"off\"", "low_latency_input = true",
            "vsync = \"" + One("vsync.art", "vrr", "vrr", "on", "off") + "\"",
            "window_width = 1440", "auto_skip_fmv = false", "offer_skip_fmv = true", "",
            "[widescreen]", "gte_game_mode = true", "",
            "[controller]", "default_mode = \"digital\"", "",
            "[timing]", "guest_cycle_scale = " + (Flag("fluessig", "1") == "1" ? "2" : "1") }, utf8);
        // Das Spiel merkt sich Aenderungen aus seinem eigenen Menue in settings.toml; der Launcher hat Vorrang.
        File.WriteAllLines(Path.Combine(Paths.Game, "settings.toml"), new[] { "[video]", "fullscreen = " + Flag("vollbild", "1") }, utf8);
        WriteKeys();
        Updater.SkinState(Path.Combine(Paths.Game, "mods", "texture-packs", "SLES-02406"));
        using (var w = new BinaryWriter(File.Create(Path.Combine(Paths.Data, "tastentexte.bin")))) {
            byte[] d = Prompts.Data();
            w.Write(Prompts.LevelShift()); w.Write(d); w.Write(new byte[(4 - d.Length % 4) % 4]);
        }
        var pokes = new List<string>();
        foreach (Mod m in Mod.All()) if (m.On) foreach (var p in m.Pokes) pokes.Add(p.Key.ToString("X") + ":" + p.Value);
        File.WriteAllLines(Path.Combine(Paths.Data, "mods.txt"), pokes.ToArray(), utf8);
    }

    // Alles, was das Spiel zum Start braucht.
    public static ProcessStartInfo Prepare(string image) {
        if (!File.Exists(Paths.Exe)) throw new Exception("Der Ordner \"spiel\" fehlt oder ist unvollständig.");
        string bin = Disc.ResolveImage(image); int sector = Disc.Check(bin);
        Disc.WriteCue(bin, sector);
        WriteConfig();
        var psi = new ProcessStartInfo(Paths.Exe, "--no-launcher --game game.toml --disc \"" + Paths.Cue + "\"");
        psi.WorkingDirectory = Paths.Game;
        psi.UseShellExecute = false;
        var env = psi.EnvironmentVariables;
        env["TS2_ASPECT"] = Aspect();
        env["TS2_MOUSE"] = Flag("maus.an", "1");
        env["TS2_INVERT"] = Flag("maus.umkehren", "0");
        env["TS2_CROSSHAIR"] = Flag("fadenkreuz", "1");
        env["TS2_SKIP_INTRO"] = Flag("intros.weg", "1");
        env["TS2_SMOOTH"] = Flag("fluessig", "1");
        env["TS2_MOUSE_SPEED"] = Settings.Get("maus.tempo", "10");
        env["TS2_SPRINT_PERCENT"] = Settings.Get("sprint.plus", "35");
        env["TS2_SPRINT_KEY"] = SdlName(Settings.Get("taste.sprint", "k:shift"));
        env["TS2_PROMPTS"] = Path.Combine(Paths.Data, "tastentexte.bin");
        env["TS2_MODS"] = Path.Combine(Paths.Data, "mods.txt");
        return psi;
    }
}

// Scancodes statt Buchstaben, damit Y und Z auf deutschen Tastaturen stimmen.
static class KeyNames {
    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    static extern int GetKeyNameText(int lParam, StringBuilder s, int size);
    static readonly Dictionary<int, string> Map = new Dictionary<int, string>();

    static KeyNames() {
        Row(0x02, "num1 num2 num3 num4 num5 num6 num7 num8 num9 num0 minus equals backspace tab q w e r t y u i o p leftbracket rightbracket enter ctrl a s d f g h j k l semicolon quote backquote shift backslash z x c v b n m comma period slash rshift multiply alt space capslock");
        Row(0x47, "keypad7 keypad8 keypad9 subtract keypad4 keypad5 keypad6 add keypad1 keypad2 keypad3 keypad0 kp_period");
        Map[0x56] = "oem102";
        Map[0x11C] = "kp_enter"; Map[0x11D] = "rctrl"; Map[0x135] = "divide"; Map[0x138] = "ralt";
        Row(0x147, "home up pageup"); Map[0x14B] = "left"; Map[0x14D] = "right";
        Row(0x14F, "end down pagedown insert del");
    }
    static void Row(int start, string names) { foreach (string n in names.Split(' ')) Map[start++] = n; }

    public static string FromLParam(long lp) {
        string n; return Map.TryGetValue((int)((lp >> 16) & 0x1FF), out n) ? n : null;
    }
    public static string Label(string bind) {
        if (bind.StartsWith("m:")) {
            switch (bind.Substring(2)) {
                case "1": return "Linke Maustaste";
                case "2": return "Rechte Maustaste";
                case "3": return "Mittlere Maustaste";
                case "4": return "Maustaste 4";
                case "5": return "Maustaste 5";
            }
            return bind;
        }
        foreach (var kv in Map) if (kv.Value == bind.Substring(2)) {
            var sb = new StringBuilder(64);
            if (GetKeyNameText(kv.Key << 16, sb, 64) > 0) return sb.ToString();
        }
        return bind.Substring(2);
    }
}

// Maussteuerung: liest rohe Mausbewegungen und veraendert Kamera- und Zielwinkel
// im Arbeitsspeicher des laufenden Spiels. Adressen gelten nur fuer SLES-02406.
// Ein Mod ist ein Ordner unter "mods" mit einer mod.ini:
//   name=...  autor=...  beschreibung=...  speicher=<Adresse hex>:<16-Bit-Wert>  (mehrfach moeglich)
class Mod {
    public string Id, Name, Author = "", Info = "";
    public readonly List<KeyValuePair<int, short>> Pokes = new List<KeyValuePair<int, short>>();
    public bool On { get { return Settings.Get("mod." + Id, "0") == "1"; } set { Settings.Set("mod." + Id, value ? "1" : "0"); Settings.Save(); } }

    public static List<Mod> All() {
        var list = new List<Mod>();
        Directory.CreateDirectory(Paths.Mods);
        foreach (string dir in Directory.GetDirectories(Paths.Mods)) {
            string ini = Path.Combine(dir, "mod.ini");
            if (!File.Exists(ini)) continue;
            var m = new Mod { Id = Path.GetFileName(dir) }; m.Name = m.Id;
            foreach (string line in File.ReadAllLines(ini, Encoding.UTF8)) {
                int i = line.IndexOf('='); if (i < 1) continue;
                string k = line.Substring(0, i).Trim().ToLowerInvariant(), v = line.Substring(i + 1).Trim();
                if (k == "name") m.Name = v; else if (k == "autor") m.Author = v; else if (k == "beschreibung") m.Info = v;
                else if (k == "speicher") {
                    string[] p = v.Split(':'); int a; short w;
                    if (p.Length == 2 && int.TryParse(p[0], System.Globalization.NumberStyles.HexNumber, null, out a) && short.TryParse(p[1], out w)
                        && a >= 0x10000 && a < 0x1FFFFF) m.Pokes.Add(new KeyValuePair<int, short>(a, w));
                }
            }
            list.Add(m);
        }
        return list;
    }
}

// Tastennamen statt PlayStation-Symbolen (patch/tasten.s): Die Textzeichner des Spiels tauschen bekannte
// Texte gegen eigene aus, die hier aus der aktuellen Tastenbelegung entstehen.
static class Prompts {
    public const int DataAt = 0xC800, IconText = 0xC9F0, TextAt = 0xCA00;
    public static string Key(string pad) {
        string bind = Settings.Get("taste." + pad, Array.Find(Pad.All, p => p.Id == pad).Def);
        string v = bind.Substring(2);
        if (bind.StartsWith("m:")) return v == "1" ? "Linksklick" : v == "2" ? "Rechtsklick" : v == "3" ? "Mittelklick" : "Maustaste";
        switch (v) {
            case "space": return "Space"; case "enter": case "kp_enter": return "Enter"; case "tab": return "Tab";
            case "ctrl": case "rctrl": return "Strg"; case "shift": case "rshift": return "Shift"; case "alt": case "ralt": return "Alt";
            case "up": return "Hoch"; case "down": return "Runter"; case "left": return "Links"; case "right": return "Rechts";
        }
        string name = KeyNames.Label(bind);
        // Ziffern sind in der Menueschrift des Spiels Tastensymbole, deshalb ausgeschrieben.
        string[] digits = { "Null", "Eins", "Zwei", "Drei", "Vier", "Fünf", "Sechs", "Sieben", "Acht", "Neun" };
        var s = new StringBuilder();
        foreach (char c in name) if (c >= '0' && c <= '9') s.Append(digits[c - '0']); else if (char.IsLetter(c) || c == ' ') s.Append(c);
        return s.Length == 0 ? v : s.Length > 11 ? s.ToString(0, 11) : s.ToString();
    }

    public static int LevelShift() { return Math.Min(130, 18 * Key("b").Length); }

    public static byte[] Data() {
        string cross = Key("b"), square = Key("y"), circle = Key("a"), triangle = Key("x"), start = Key("start");
        var table = new List<uint>(); var text = new List<byte>();
        Action<uint, char, string> add = (old, first, s) => {
            table.Add(old); table.Add(first); table.Add(0x80000000u + (uint)(TextAt + text.Count));
            text.AddRange(Encoding.GetEncoding(28591).GetBytes(s)); text.Add(0);
        };
        add(0x8009c974, '\0', cross + ": Annehmen");
        add(0x8009c980, '\0', triangle + ": Abbrechen");
        add(0x800e3944, '\0', "Drücke " + start);
        add(0x800e39a0, '\0', cross + " - Annehmen");
        add(0x800e3a10, '\0', cross + " Annehmen   " + triangle + " Zurück");
        add(0x800e3a28, '\0', cross + " Annehmen  " + triangle + " Abbrechen");
        // Steuerungsbild: das erste Zeichen nennt das Symbol, das das Spiel gerade fuer die Aktion benutzt.
        string[] keys = { square, cross, circle, triangle }, actions = { "Feuer", "Sprung", "Wirbel" };
        uint[] at = { 0x800e3a40, 0x800e3a4c, 0x800e3a58 };
        for (int a = 0; a < 3; a++) for (int k = 0; k < 4; k++) add(at[a], (char)('1' + k), keys[k] + " - " + actions[a]);
        add(0x800e3b7c, '\0', cross + ": Annehmen");
        add(0x800e3b88, '\0', triangle + ": Zurück");
        add(0x800e3b94, '\0', "Verlassen mit " + cross);
        add(0x800e3bec, '\0', square + ": Laden");
        add(0x800e3bf4, '\0', cross + ": Speichern");
        add(0x800e3c00, '\0', triangle + ": Beenden");
        add(0x800e3c58, '\0', cross + ": Laden");
        add(0x800e3c6c, '\0', cross + ": Speichern");
        add(0x800e3c84, '\0', cross + ": Überschreiben");
        add(0x800e3d18, '\0', cross + ": Bestätigen");
        add(0x800e3d30, '\0', triangle + ": Beenden");
        add(0x800e3de0, '\0', square + ": Formatieren");
        add(0x800e3df0, '\0', triangle + ": Beenden");
        add(0x800e3f18, '\0', cross + ": Auswählen " + triangle + ": Zurück");
        var d = new byte[TextAt - DataAt + text.Count + 1];
        for (int i = 0; i < table.Count; i++) BitConverter.GetBytes(table[i]).CopyTo(d, i * 4);
        Encoding.GetEncoding(28591).GetBytes(cross).CopyTo(d, IconText - DataAt);
        text.CopyTo(d, TextAt - DataAt);
        return d;
    }
}

// Gibt dem Spielfenster Titel und Symbol des Launchers, auch in der Taskleiste. Das Spiel selbst bleibt unveraendert.
static class GameWindow {
    public const string Title = App.Title;
    delegate bool EnumProc(IntPtr h, IntPtr l);
    [DllImport("user32.dll")] static extern bool EnumWindows(EnumProc f, IntPtr l);
    [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr h);
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern int GetWindowText(IntPtr h, StringBuilder s, int n);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern IntPtr SendMessageTimeout(IntPtr h, int msg, IntPtr w, string l, int flags, int ms, out IntPtr r);
    [DllImport("user32.dll")] static extern IntPtr SendMessageTimeout(IntPtr h, int msg, IntPtr w, IntPtr l, int flags, int ms, out IntPtr r);
    [DllImport("shell32.dll", CharSet = CharSet.Unicode)] static extern uint ExtractIconEx(string file, int index, out IntPtr big, out IntPtr small, uint n);
    [DllImport("shell32.dll")] static extern int SHGetPropertyStoreForWindow(IntPtr h, ref Guid iid, out IPropertyStore store);

    [StructLayout(LayoutKind.Sequential, Pack = 4)] struct Key { public Guid Id; public int Pid; }
    [StructLayout(LayoutKind.Sequential)] struct Variant { public short Type, R1, R2, R3; public IntPtr Value, Pad; }
    [ComImport, Guid("886D8EEB-8CF2-4446-8D02-CDBA1DBDCF99"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    interface IPropertyStore {
        void GetCount(out uint n); void GetAt(uint i, out Key k); void GetValue(ref Key k, out Variant v);
        void SetValue(ref Key k, ref Variant v); void Commit();
    }

    // System.AppUserModel.*: eigener Eintrag in der Taskleiste statt des Spielprogramms; Anheften startet den Launcher.
    static void Taskbar(IntPtr h, string exe) {
        var iid = typeof(IPropertyStore).GUID; IPropertyStore s;
        if (SHGetPropertyStoreForWindow(h, ref iid, out s) != 0) return;
        var values = new[] { "2|\"" + exe + "\"", "3|" + exe + ",0", "4|" + Title, "5|ToyStoryCore.Spiel" };
        foreach (string x in values) {
            var k = new Key { Id = new Guid("9F4C2855-9F79-4B39-A8D0-E1D42DE1D5F3"), Pid = x[0] - '0' };
            var v = new Variant { Type = 31, Value = Marshal.StringToCoTaskMemUni(x.Substring(2)) }; // VT_LPWSTR
            try { s.SetValue(ref k, ref v); } finally { Marshal.FreeCoTaskMem(v.Value); }
        }
        s.Commit(); Marshal.ReleaseComObject(s);
    }

    public static void Watch(Process game) { new Thread(() => Run(game)) { IsBackground = true }.Start(); }
    static void Run(Process game) {
        string exe = typeof(GameWindow).Assembly.Location; IntPtr big, small, r; ExtractIconEx(exe, 0, out big, out small, 1);
        var done = new HashSet<IntPtr>(); // Vollbildwechsel kann ein neues Fenster anlegen
        try {
            while (!game.HasExited) {
                EnumWindows(delegate(IntPtr h, IntPtr l) {
                    uint pid; GetWindowThreadProcessId(h, out pid);
                    if (pid != game.Id || !IsWindowVisible(h)) return true;
                    if (done.Add(h)) {
                        SendMessageTimeout(h, 0x80, IntPtr.Zero, small, 2, 500, out r); SendMessageTimeout(h, 0x80, (IntPtr)1, big, 2, 500, out r); // WM_SETICON
                        try { Taskbar(h, exe); } catch (COMException) { }
                    }
                    var t = new StringBuilder(200); GetWindowText(h, t, t.Capacity);
                    if (t.ToString() != Title) SendMessageTimeout(h, 0x0C, IntPtr.Zero, Title, 2, 500, out r); // WM_SETTEXT
                    return true;
                }, IntPtr.Zero);
                Thread.Sleep(50);
            }
        } catch (InvalidOperationException) { } catch (System.ComponentModel.Win32Exception) { }
    }
}
