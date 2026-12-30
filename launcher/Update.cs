using System;
using System.Collections;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Net;
using System.Security.Cryptography;
using System.Text;
using System.Text.RegularExpressions;
using System.Web.Script.Serialization;

// Installieren und Aktualisieren. Das fertige Spiel wird nie heruntergeladen: Der Launcher holt das
// Paket mit unserem eigenen Code und baut das Spiel hier aus der Disc des Spielers.
static class App {
    public const string Version = "1.1";
    public const string Repo = "ratchcore/ToyStoryCore";
    public const string PackName = "ToyStoryCore-Paket.zip", LauncherName = "ToyStoryCore.exe";
    public const string Title = "Toy Story Core - " + Version;
}

class Release {
    public string Version, PackUrl, PackSha, LauncherUrl, LauncherSha;

    public static bool Newer(string a, string b) {
        Version x, y;
        return System.Version.TryParse(a, out x) && System.Version.TryParse(b, out y) && x > y;
    }
    // Die neueste Veroeffentlichung auf GitHub; null ohne Netz oder ohne Veroeffentlichung.
    public static Release Latest() {
        try {
            using (var web = Updater.Web()) {
                var all = (IDictionary<string, object>)new JavaScriptSerializer().DeserializeObject(web.DownloadString("https://api.github.com/repos/" + App.Repo + "/releases/latest"));
                var r = new Release { Version = ((string)all["tag_name"]).TrimStart('v') };
                foreach (IDictionary<string, object> a in (IEnumerable)all["assets"]) {
                    object d; a.TryGetValue("digest", out d);
                    string name = (string)a["name"], url = (string)a["browser_download_url"], sha = d == null ? null : ((string)d).Replace("sha256:", "");
                    if (name == App.PackName) { r.PackUrl = url; r.PackSha = sha; }
                    if (name == App.LauncherName) { r.LauncherUrl = url; r.LauncherSha = sha; }
                }
                return r.PackUrl != null && r.PackSha != null ? r : null;
            }
        } catch (Exception) { return null; }
    }
}

class Updater {
    // WinLibs: GCC, CMake und Ninja in einem Archiv (github.com/brechtsanders/winlibs_mingw).
    const string ToolUrl = "https://github.com/brechtsanders/winlibs_mingw/releases/download/16.2.0posix-23.1.3-14.0.0-ucrt-r3/winlibs-x86_64-posix-seh-gcc-16.2.0-mingw-w64ucrt-14.0.0-r3.zip";
    const string ToolSha = "3c69305081e4a647144339a936244fcf7d3d9e558319e1ad7be2cd2886d4b6a1";
    const string ExeName = "Toy_Story_2_Recomp__DE_Testversion_.exe";

    readonly Action<string, double> report;
    public Updater(Action<string, double> report) { this.report = report; }

    public static WebClient Web() {
        ServicePointManager.SecurityProtocol |= SecurityProtocolType.Tls12;
        var w = new WebClient { Encoding = Encoding.UTF8 };
        w.Headers[HttpRequestHeader.UserAgent] = "ToyStoryCore";
        return w;
    }

    // Arbeitsordner zum Bauen. Der Compiler vertraegt keine Leerzeichen im Pfad.
    public static string Work {
        get {
            string set = Environment.GetEnvironmentVariable("TSC_ARBEIT");
            if (!string.IsNullOrEmpty(set)) return set;
            string dir = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "ToyStoryCore");
            return dir.Contains(" ") ? Path.Combine(Path.GetPathRoot(dir), "ToyStoryCore") : dir;
        }
    }
    public static string Installed {
        get {
            string f = Path.Combine(Paths.Game, "version.txt");
            return File.Exists(Paths.Exe) && File.Exists(f) ? File.ReadAllText(f).Trim() : null;
        }
    }

    public static string Sha256(string file) {
        using (var s = File.OpenRead(file)) using (var h = SHA256.Create())
            return BitConverter.ToString(h.ComputeHash(s)).Replace("-", "").ToLowerInvariant();
    }

    // Laedt eine Datei und prueft sie, bevor sie verwendet wird.
    public void Download(string url, string sha, string file, string what, double from, double to) {
        if (File.Exists(file) && Sha256(file) == sha) return;
        Directory.CreateDirectory(Path.GetDirectoryName(file));
        using (var web = Web()) using (var src = web.OpenRead(url)) using (var dst = File.Create(file + ".teil")) {
            long total; long.TryParse(web.ResponseHeaders["Content-Length"], out total);
            var buf = new byte[1 << 16]; long done = 0; int n, shown = -1;
            while ((n = src.Read(buf, 0, buf.Length)) > 0) {
                dst.Write(buf, 0, n); done += n;
                int mb = (int)(done >> 20);
                if (mb != shown) { shown = mb; report(what + " laden: " + mb + (total > 0 ? " von " + (total >> 20) : "") + " MB", total > 0 ? from + (to - from) * done / total : from); }
            }
        }
        if (Sha256(file + ".teil") != sha) { File.Delete(file + ".teil"); throw new Exception(what + ": Die Prüfsumme stimmt nicht, die Datei wurde verworfen."); }
        if (File.Exists(file)) File.Delete(file);
        File.Move(file + ".teil", file);
    }

    string Toolchain() {
        string set = Environment.GetEnvironmentVariable("TSC_WERKZEUG");
        if (!string.IsNullOrEmpty(set)) return set;
        string root = Path.Combine(Work, "werkzeug"), bin = Path.Combine(root, "mingw64", "bin"), done = Path.Combine(root, "fertig.txt");
        if (File.Exists(done) && File.ReadAllText(done) == ToolSha) return bin;
        string zip = Path.Combine(Work, "werkzeug.zip");
        Download(ToolUrl, ToolSha, zip, "Werkzeuge", 0.02, 0.20);
        report("Werkzeuge entpacken …", 0.20);
        if (Directory.Exists(root)) Directory.Delete(root, true);
        ZipFile.ExtractToDirectory(zip, root);
        File.WriteAllText(done, ToolSha);
        File.Delete(zip);
        return bin;
    }

    // Entpackt nur, was sich geaendert hat (Ninja baut dann auch nur das neu), und entfernt Altes.
    static void Unpack(string zip, string dir) {
        var keep = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        using (var z = ZipFile.OpenRead(zip))
            foreach (var e in z.Entries) {
                if (e.Name == "") continue;
                string to = Path.GetFullPath(Path.Combine(dir, e.FullName));
                if (!to.StartsWith(Path.GetFullPath(dir) + Path.DirectorySeparatorChar, StringComparison.OrdinalIgnoreCase)) throw new Exception("Fehlerhaftes Paket.");
                keep.Add(to);
                var m = new MemoryStream(); using (var s = e.Open()) s.CopyTo(m);
                WriteIfNew(to, m.ToArray());
            }
        foreach (string sub in new[] { "psxrecomp", Path.Combine("game", "src"), Path.Combine("game", "mods"), "daten" }) {
            string d = Path.Combine(dir, sub);
            if (!Directory.Exists(d)) continue;
            foreach (string f in Directory.GetFiles(d, "*", SearchOption.AllDirectories))
                if (!keep.Contains(Path.GetFullPath(f)) && !f.EndsWith("patches.h") && !f.Contains("__pycache__")) File.Delete(f);
        }
    }
    static void WriteIfNew(string file, byte[] data) {
        if (File.Exists(file) && new FileInfo(file).Length == data.Length && File.ReadAllBytes(file).SequenceEqual(data)) return;
        Directory.CreateDirectory(Path.GetDirectoryName(file));
        File.WriteAllBytes(file, data);
    }

    // Setzt in die Vorlage die Originalwoerter aus dem Programm des Spielers ein.
    static string Fill(string template, byte[] exe) {
        int from = template.IndexOf("jumps[] =");
        return template.Substring(0, from) + Regex.Replace(template.Substring(from), @"\{0x([0-9A-F]{8})u,0x00000000u,", m => {
            long at = Convert.ToUInt32(m.Groups[1].Value, 16) - 0x80010000L + 0x800;
            if (at < 0 || at + 4 > exe.Length) return m.Value;
            return "{0x" + m.Groups[1].Value + "u,0x" + BitConverter.ToUInt32(exe, (int)at).ToString("X8") + "u,";
        });
    }

    void Run(string exe, string args, string dir, string bin, StringBuilder log, Action<string> line) {
        var psi = new ProcessStartInfo(exe, args) { WorkingDirectory = dir, UseShellExecute = false, CreateNoWindow = true, RedirectStandardOutput = true, RedirectStandardError = true };
        psi.EnvironmentVariables["PATH"] = bin + ";" + Environment.GetEnvironmentVariable("SystemRoot") + "\\System32;" + Environment.GetEnvironmentVariable("SystemRoot");
        // Das CMake aus WinLibs kennt von selbst keine Zertifikate; ohne die mitgelieferte Liste scheitern
        // seine Downloads. Die Pruefung bleibt eingeschaltet.
        string ca = Path.Combine(bin, "curl-ca-bundle.crt");
        if (File.Exists(ca)) psi.EnvironmentVariables["SSL_CERT_FILE"] = ca;
        using (var p = new Process { StartInfo = psi }) {
            DataReceivedEventHandler got = (o, e) => { if (e.Data == null) return; lock (log) log.AppendLine(e.Data); if (line != null) line(e.Data); };
            p.OutputDataReceived += got; p.ErrorDataReceived += got;
            p.Start(); p.BeginOutputReadLine(); p.BeginErrorReadLine(); p.WaitForExit();
            if (p.ExitCode != 0) {
                File.WriteAllText(Path.Combine(Work, "bau.log"), log.ToString());
                throw new Exception("Bauen fehlgeschlagen (" + Path.GetFileName(exe) + "). Einzelheiten: " + Path.Combine(Work, "bau.log"));
            }
        }
    }

    // Baut das Spiel aus dem Paket und der Disc und legt es in den Ordner "spiel". "saves" bleibt unberuehrt.
    public void Install(string image, Release release) {
        if (Process.GetProcessesByName(Path.GetFileNameWithoutExtension(ExeName)).Length > 0) throw new Exception("Bitte zuerst das Spiel beenden.");
        string bin = Toolchain();
        string pack = Environment.GetEnvironmentVariable("TSC_PAKET");
        if (string.IsNullOrEmpty(pack)) {
            if (release == null) throw new Exception("Keine Verbindung zu GitHub. Bitte Internetverbindung prüfen.");
            pack = Path.Combine(Work, App.PackName);
            Download(release.PackUrl, release.PackSha, pack, "Spielpaket", 0.21, 0.24);
        }
        report("Spielpaket entpacken …", 0.24);
        string dir = Path.Combine(Work, "bau"), game = Path.Combine(dir, "game"), build = Path.Combine(dir, "build");
        Directory.CreateDirectory(dir);
        Unpack(pack, dir);
        string version = File.ReadAllText(Path.Combine(dir, "version.txt")).Trim();

        report("Programm von der Disc lesen …", 0.26);
        byte[] exe = Disc.ReadFile(Disc.ResolveImage(image), Disc.Serial + ";1");
        WriteIfNew(Path.Combine(game, "disc", "SLES_024.06"), exe);
        WriteIfNew(Path.Combine(game, "src", "patches.h"), Encoding.ASCII.GetBytes(Fill(File.ReadAllText(Path.Combine(game, "src", "patches.h.vorlage")), exe)));

        var log = new StringBuilder();
        // Neu uebersetzen (in C) nur, wenn sich Disc, Einstellungen oder Uebersetzer geaendert haben.
        string tool = Path.Combine(dir, "tools", "psxrecomp-game.exe"), stamp = Path.Combine(game, "generated", "stand.txt");
        string now = Sha256(tool) + Sha256(Path.Combine(game, "game.toml")) + Sha256(Path.Combine(game, "seeds", "ghidra_funcs.txt")) + Sha256(Path.Combine(game, "disc", "SLES_024.06"));
        if (!File.Exists(stamp) || File.ReadAllText(stamp) != now) {
            report("Spielprogramm übersetzen …", 0.28);
            Run(tool, "--config game.toml --project-root ../psxrecomp", game, bin, log, null);
            File.WriteAllText(stamp, now);
        }

        report("Bau vorbereiten (lädt beim ersten Mal SDL und zlib) …", 0.32);
        string cmake = Path.Combine(bin, "cmake.exe"), slash = bin.Replace('\\', '/');
        Run(cmake, "-S game -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=\"" + slash + "/gcc.exe\" -DCMAKE_CXX_COMPILER=\"" + slash + "/g++.exe\" -DCMAKE_MAKE_PROGRAM=\"" + slash + "/ninja.exe\" -DPSX_RECOMP_UI=OFF -DPSX_NETPLAY=OFF -DCMAKE_CXX_FLAGS=-fno-char8_t -DCMAKE_TLS_CAINFO=\"" + slash + "/curl-ca-bundle.crt\" " + Environment.GetEnvironmentVariable("TSC_CMAKE"), dir, bin, log, null);
        Run(cmake, "--build build --target psx-runtime", dir, bin, log, s => {
            var m = Regex.Match(s, @"^\[(\d+)/(\d+)\]");
            if (m.Success) report("Spiel bauen: Schritt " + m.Groups[1].Value + " von " + m.Groups[2].Value, 0.36 + 0.60 * int.Parse(m.Groups[1].Value) / Math.Max(1, int.Parse(m.Groups[2].Value)));
        });

        report("Ins Spiel einsetzen …", 0.97);
        Deploy(build, Path.Combine(dir, "daten"), version);
        report("Fertig", 1);
    }

    static void Copy(string from, string to) {
        if (!Directory.Exists(from)) return;
        foreach (string f in Directory.GetFiles(from, "*", SearchOption.AllDirectories)) {
            string t = Path.Combine(to, f.Substring(from.Length).TrimStart('\\'));
            Directory.CreateDirectory(Path.GetDirectoryName(t));
            File.Copy(f, t, true);
        }
    }
    static void Deploy(string build, string data, string version) {
        string game = Paths.Game;
        Directory.CreateDirectory(Path.Combine(game, "saves"));
        if (File.Exists(Paths.Exe)) File.Copy(Paths.Exe, Path.Combine(game, "vorher.exe.alt"), true);
        File.Copy(Path.Combine(build, ExeName), Paths.Exe, true);
        foreach (string f in Directory.GetFiles(build, "*.execution.json")) File.Copy(f, Path.Combine(game, Path.GetFileName(f)), true);
        foreach (string sub in new[] { "bios", "assets", Path.Combine("mods", "bundled") }) Copy(Path.Combine(build, sub), Path.Combine(game, sub));
        foreach (string f in Directory.GetFiles(Path.Combine(data, "menu"))) File.Copy(f, Path.Combine(game, Path.GetFileName(f)), true);
        string skin = Path.Combine(game, "mods", "texture-packs", "SLES-02406");
        Copy(Path.Combine(data, "skin"), Path.Combine(skin, "replacements"));
        SkinState(skin);
        File.WriteAllText(Path.Combine(game, "version.txt"), version);
    }
    // Die Bemalung laeuft ueber den Mod "HD-Texturen"; er braucht den vollen Pfad des Pakets.
    public static void SkinState(string pack) {
        string state = Path.Combine(Paths.Game, "mods", "state.toml");
        if (!Directory.Exists(pack)) return;
        string line = "pack = \"" + pack.Replace("\\", "\\\\") + "\"";
        if (File.Exists(state)) {
            string old = File.ReadAllText(state), now = Regex.Replace(old, "pack = \".*SLES-02406\"", m => line);
            if (now != old) File.WriteAllText(state, now);
            return;
        }
        Directory.CreateDirectory(Path.GetDirectoryName(state));
        File.WriteAllLines(state, new[] { "format_version = 2", "", "[[package]]", "id = \"psx.enhancement.hd-textures\"", "", "[[feature]]",
            "package_id = \"psx.enhancement.hd-textures\"", "id = \"hd-textures\"", "enabled = true", "[feature.resources]", line }, new UTF8Encoding(false));
    }

    // Tauscht den Launcher gegen den neuen aus. Die laufende Datei darf umbenannt, aber nicht ueberschrieben werden.
    public bool SelfUpdate(Release r) {
        if (r == null || r.LauncherUrl == null || r.LauncherSha == null || !Release.Newer(r.Version, App.Version)) return false;
        string self = typeof(Updater).Assembly.Location, fresh = self + ".neu", old = self + ".alt";
        Download(r.LauncherUrl, r.LauncherSha, fresh, "Launcher", 0, 0.02);
        if (File.Exists(old)) File.Delete(old);
        File.Move(self, old);
        try { File.Move(fresh, self); } catch { File.Move(old, self); throw; }
        Process.Start(new ProcessStartInfo(self, "--aktualisieren") { UseShellExecute = false, WorkingDirectory = Path.GetDirectoryName(self) });
        return true;
    }
}
