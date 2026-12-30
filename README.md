![Toy Story Core for Windows](docs/banner.webp)

# Toy Story Core

**Toy Story 2 (PS1, deutsche Version) als echtes Windows-Spiel.** Mod by RatchCore.

> [!IMPORTANT]
> Du brauchst dein **eigenes Disc-Image** der deutschen Version (SLES-02406, BIN/CUE oder ISO).
> Dieses Projekt enthält keine Spieldaten, keinen Code des Spiels und kein Sony-BIOS.
> Der Launcher baut das Spiel auf deinem PC aus deiner Disc.

## So geht's

1. Unter [Releases](../../releases/latest) die Datei **ToyStoryCore.exe** laden und in einen eigenen Ordner legen.
2. Starten, **Disc-Image wählen**, **Installieren**.
3. Beim ersten Mal lädt der Launcher rund 300 MB Werkzeuge ([WinLibs](https://winlibs.com): GCC, CMake, Ninja) und baut das Spiel. Das dauert ein paar Minuten.
4. **Jetzt Spielen.**

Die Datei ist nicht signiert; Windows fragt beim ersten Start eventuell nach ("Weitere Informationen", "Trotzdem ausführen").

**Updates:** Der Launcher prüft beim Start, ob es eine neue Version gibt, lädt sie und baut neu. Deine Spielstände (`spiel/saves`) bleiben erhalten.

## Was drin ist (1.0)

- Breitbild 16:9, 50 Bilder pro Sekunde, freie Maus-Kamera, Sprint, keine Zielautomatik
- Neue Menüs mit Maus, Speicherstände mit Bild (F7) auch aus dem Hauptmenü
- Neues HUD für Leben, Energie, Münzen und Laser
- Level-System bis Level 50, ab Level 5 pinke und goldene Laserschüsse mit eigenem Sound
- Power-Up "Dreifachsprung" in Andys Zimmer
- Eigene Spielfigur: roter Roboter
- F1: Entwickler-Modus

Andere Level und Bosse sind noch wenig getestet. Fehler gern unter Issues melden.

## Aufbau

| Ordner | Inhalt |
|---|---|
| `launcher/` | Launcher (C#/WPF), bauen mit `launcher/build.ps1` |
| `game/` | Unsere Erweiterungen (C), HUD, Spielfigur, Einstellungen |
| `framework/` | Unsere Änderungen an psxrecomp |
| `tools/` | Schnüren des Update-Pakets |

## Dank und Lizenz

Gebaut mit [psxrecomp](https://github.com/mstan/psxrecomp) von Matthew Stanley (PolyForm Noncommercial), mit [OpenBIOS](https://github.com/grumpycoders/pcsx-redux) (MIT), SDL und GCC.

Nur für nicht-kommerzielle Nutzung, siehe [LICENSE](LICENSE). Fan-Projekt ohne Verbindung zu Disney, Pixar, Activision oder Sony. Alle Rechte am Originalspiel und an den Marken liegen bei ihren Inhabern.
