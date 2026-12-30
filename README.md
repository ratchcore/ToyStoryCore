<p align="center"><img src="docs/logo.webp" alt="Toy Story Core for Windows" width="460"></p>

# Toy Story Core

**Toy Story 2 (PS1, deutsche Version) als echtes Windows-Spiel.** Mod by RatchCore.

> [!IMPORTANT]
> **Inoffizielles Fanprojekt. Wir liefern keine Spielinhalte und keine Disc.**
> Du musst Toy Story 2 (deutsche PS1-Version, SLES-02406) selbst besitzen und brauchst ein Disc-Image
> **deiner eigenen Kopie** (BIN/CUE oder ISO). Der Launcher baut das Spiel daraus auf deinem PC.
> Siehe [Rechtliches](#rechtliches).

## So geht's

1. Unter [Releases](../../releases/latest) die Datei **ToyStoryCore.exe** laden und in einen eigenen Ordner legen.
2. Starten, **Disc-Image wählen**, **Installieren**.
3. Beim ersten Mal lädt der Launcher rund 300 MB Werkzeuge ([WinLibs](https://winlibs.com): GCC, CMake, Ninja) und baut das Spiel. Das dauert ein paar Minuten.
4. **Jetzt Spielen.**

Die Datei ist nicht signiert; Windows fragt beim ersten Start eventuell nach ("Weitere Informationen", "Trotzdem ausführen").

**Updates:** Der Launcher prüft beim Start, ob es eine neue Version gibt, lädt sie und baut neu. Deine Spielstände (`spiel/saves`) bleiben erhalten.

## Was drin ist (1.1)

- Breitbild 16:9, 50 Bilder pro Sekunde, freie Maus-Kamera, Sprint, keine Zielautomatik
- Neue Menüs mit Maus, Speicherstände mit Bild (F7) auch aus dem Hauptmenü
- Neues HUD für Leben, Energie, Münzen und Laser
- Level-System bis Level 50, ab Level 5 pinke und goldene Laserschüsse mit eigenem Sound
- Power-Up "Dreifachsprung" in Andys Zimmer
- Ab Level 10 Turbo-Schuhe, ab Level 15 Gleiten mit den Flügeln
- Skin-Auswahl im Pause-Menü: Buzz Lightyear oder ab Level 10 unser roter Roboter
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

Nur für nicht-kommerzielle Nutzung, siehe [LICENSE](LICENSE). ## Rechtliches

- **Inoffizielles, nicht-kommerzielles Fanprojekt.** Nicht mit Disney, Pixar, Activision, Traveller's Tales oder Sony verbunden und von ihnen weder genehmigt noch unterstützt.
- **Keine Spielinhalte.** Weder dieses Repository noch die Downloads enthalten eine Disc, ein Disc-Image, Spieldateien, Code des Spiels, ein fertig gebautes Spiel oder ein Sony-BIOS.
- **Eigenes Spiel erforderlich.** Nutze den Launcher nur mit einem Abbild einer Disc, die du selbst besitzt, und beachte das Recht deines Landes. Gib weder das Abbild noch das daraus gebaute Spiel weiter.
- **Marken und Rechte** an "Toy Story", den Figuren und dem Originalspiel liegen bei ihren jeweiligen Inhabern.
- **Ohne Gewähr.** Nutzung auf eigene Verantwortung.
