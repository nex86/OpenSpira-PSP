# Ordner-Layout der PSP-Installation

Stand 27.12.2026. Auftrag: das Layout unter `OPENSPIRA/` ordnen, ohne dass Spielstände, Einstellungen, Karten, Filme oder Spieldaten verloren
gehen. Die Namen stehen an einer Stelle, `src/paths.h`; der Bootteil, das Klangmodul, PSP memory check und der Benchmark benutzen dieselbe Datei.

## 1. Zielbaum

```text
OPENSPIRA/
  EBOOT.PBP  OpenSpira.prx  VERSION.TXT
  config/       settings.ini  [debug.cfg]            dazu die Marke saving und die Testeingaben casts.txt, loops.bin, draw.bin
  logs/         openspira.log crash.log hang.log startup.log benchmark.log test.log record_<n>.log profile_<n>.csv
  modules/      crash.prx freecam.prx iopsound.prx meboot.prx mefirm.prx memory.prx profiler.prx usblink.prx
  data/         overlays.bin  usa.prx usa.bin  international.prx international.bin
  tools/        [benchmark.pbp benchk.prx test.pbp]  nur für Entwickler, nicht im Release
  gamedata/     SCES-50490/ SLUS-20312/ SLPS-25088/ ...                      vom Nutzer (ffxprep)
                movies/  HD/SHARED/ *.CAM      vom Nutzer (ffxprep), für alle Discs gemeinsam; bis 0.1.8 MOVIES/ je Disc
  saves/        SCES-50490/ ...                      vom Nutzer
  memorycards/  Mcd001.ps2 ...                       vom Nutzer
```

## 2. Ausgangslage (Commit 472c11ec, Branch claude/cpp-psp-port, Arbeitsbaum sauber)

Bau: `make BUILD=<Ordner> all check` in WSL, `dotnet publish ffxprep`, Release über `tools/package.py`. Vorher gelaufen, alles gut:
`ffxprep_test.py none`, `debug_monitor_test.py` (0 wrong), `psp_debug_test.py`, `test_mc.py --quick` (card 4663, raw 135, psp 561, lists 2629,
rest 140 Prüfungen).

## 3. Inventar

| Alter Pfad | Zweck | Schreibt | Liest | Ziel | Beim Update |
|---|---|---|---|---|---|
| `Config/settings.txt` | Einstellungen | `src/config.c` | `config.c`, `debug.c`, Tests | `config/settings.ini` | erster Start: offene Schreibvorgänge der alten Datei zu Ende, dann geprüfte Kopie; das Original bleibt |
| `Config/debug.txt` | Testbefehle, freiwillig | `debug_link.c` (`config`), Check, PC-Werkzeuge | `debug.c` | `config/debug.cfg` | wird **nicht** übernommen und nicht mehr gelesen; eine Zeile im Protokoll sagt es |
| `Config/log.txt` | letzte Zeilen, „Show: Details" | `crash.c` | Check | `logs/openspira.log` | alte Datei bleibt lesbar liegen |
| `Config/crash.txt`, `hang.txt` | Fehlerberichte | `crash.c` | Check, Debug-Monitor (über die Leitung) | `logs/crash.log`, `hang.log` | wie oben; auf der Leitung heißen sie weiter `=== crash.txt`, `=== hang.txt` |
| `Config/start.txt` | Startschritte, nur wenn die Datei da ist | Check legt sie an, `boot.c`, `psp_main.c` | Check | `logs/startup.log` | wie oben |
| `Config/record_<n>.txt` | Aufzeichnung, 5 Starts | `record.c` | Check, `psp_debug.py` | `logs/record_<n>.log` | wie oben, die Zählung beginnt neu |
| `Config/profile_<n>.csv` | Messungen | `profile.c` | `psp_debug.py report` | `logs/profile_<n>.csv` | wie oben |
| `Config/bench.txt` | Ausgabe des Benchmarks (geprüft: nur Ausgabe) | `bench.c` | `tools/bench.py` | `logs/benchmark.log` | – |
| `Config/test.txt` | Ausgabe der Testprogramme | `tests/vfpu_main.c` | `tests/on_psp.py` | `logs/test.log` | – |
| `Config/loops.bin`, `loops.now`, `draw.bin` | Eingaben des Benchmarks und seine Marke | PC | `bench.c` | bleibt `config/` | Eingaben bleiben von Ausgaben getrennt |
| `Config/casts.txt` | Testeingabe für Kämpfe | PC | `debug_effects.c` | bleibt `config/` | – |
| `Config/saving` | Marke: Speichern war offen | `savedata.c` | `savedata.c` | bleibt `config/saving` | derselbe Ordner, die Wiederherstellung findet sie |
| `me_test.tmp` | Marke: Media Engine war beim Start | `iopsound/module.c` | dieselbe | bleibt im Wurzelordner | – |
| `put.tmp`, `<name>.old`, `<name>~new`, `~old` | Zwischendateien | `debug_link.c`, `config.c`, `mc.c` | dieselben, `boot.c` (`OpenSpira.prx.old`) | neben der Datei, zu der sie gehören | – |
| `OVERLAYS.BIN` | Kampfeffekte dieses Baus | Makefile | `overlay.c`, Check | `data/overlays.bin` | die Bauprüfung bleibt; die alte Datei räumt ffxprep weg |
| `CLOCK CRASH IOPSOUND MEFIRM PROFILER USBLINK .PRX`, `meboot.prx` | Hilfsmodule | Makefile | `options.c`, `crash.c`, `snd.c`, `iopsound/module.c`, `profile.c`, `debug_usb.c`, Check | `modules/*.prx` | wie `OVERLAYS.BIN`; im Wurzelordner wird nie mehr gesucht |
| `BENCH.PBP`, `BENCHK.PRX` | Benchmark über die Debug-Verbindung | `tools/bench.py` | `launcher_other`, `bench.c` | `tools/benchmark.pbp`, `tools/benchk.prx` | nur Entwickler |
| `TEST.PBP` | Testprogramm | `tests/on_psp.py` | `launcher_other` | `tools/test.pbp` | nur Entwickler |
| `TEST.BIN` | im Quellbaum schreibt und liest sie nichts | – | – | `tools/test.bin` ist als Ziel erlaubt | unbekannte Datei, bleibt liegen |
| `VERSION.TXT` | Dateiliste mit Prüfsummen | `package.py`, ffxprep | ffxprep, Check | bleibt | Fassung 2 mit Unterordnern, Fassung 1 wird weiter gelesen |
| `Gamedata/`, `Saves/`, `Memorycards/` | Daten des Nutzers | ffxprep, `mc.c` | `launcher.c`, `mc.c`, `bench.c`, Check | `gamedata/`, `saves/`, `memorycards/` | vorhandene Ordner werden so benutzt, wie sie heißen; nichts wird kopiert oder verschoben |
| `gamedata/<Disc>/PSP.BIN` | umgerechnete Bilder der eigenen Disc | ffxprep | `psp_bin.c` | neu seit 27.12.2026 | nie im Paket; fehlt sie, zeigt das Spiel die Bilder der Disc |
| `gamedata/<Disc>/PSP_OPTIMIZED.BIN` | Figuren mit kleineren Texturen (ihr Schalter halbiert auch die der Karten und Effekte, beim Laden) | ffxprep | `disc.c` | neu seit 31.12.2026 | nie im Paket; fehlt sie, kommen die Dateien der Disc |
| `gamedata/movies/` (bis 0.1.8 `MOVIES/`), `ms0:/PSP/SAVEDATA/` | Filme, PSP-Spielstände | ffxprep, System | `movie_file.c`, `mc.c` | bleibt | – |

Zusammengesetzte Pfade beginnen alle mit `host_dir()` (Ordner des Programms aus `argv[0]`); `boot.c`, `check.c`, `bench.c` und
`tests/vfpu_main.c` haben ihre eigene Wurzel. Verzeichnisse durchsuchen `launcher.c` (Spiele), `mc.c` (Karten, Spielstände), `boot.c` und Check
(Kategorien des Plugins).

## 4. Entscheidungen

1. **Groß- und Kleinschreibung.** Der Speicherstick (FAT) kennt keinen Unterschied, `config/` ist dort der vorhandene Ordner `Config/`. Wo es einen gibt,
   sieht das Programm beim Start einmal nach (`paths_init`) und nimmt den vorhandenen Ordner. Haben beide Schreibweisen Inhalt, gilt die neue, beide
   bleiben, und das Protokoll meldet es.
2. **Einstellungen.** `settings.ini` gilt, sobald sie eine Zeile `name=wert` hat. Sonst wird `settings.txt` erst mit der vorhandenen Logik wiederhergestellt,
   dann Byte für Byte über `settings.ini~new` kopiert, zurückgelesen, verglichen und umbenannt. Geht das nicht (Schreibschutz), gelten die alten Werte
   aus der alten Datei.
3. **Testbefehle.** `debug.txt` wird nicht übernommen: dort stehen einmalige Testaufrufe (`jump`, `btour`), und nach einem Update soll das Spiel normal
   starten. Damit kann eine zurückgelassene alte Datei auch nach dem Löschen von `debug.cfg` nichts mehr auslösen.
4. **Module.** Das Programm sucht nur noch in `modules/`. Eine neue `OpenSpira.prx` mit alten Modulen im Wurzelordner läuft also nie gemischt.
5. **Fernzugriff.** Schreiben über die Debug-Verbindung geht weiter nur in Programmordner (Wurzel, `modules/`, `data/`, `tools/`, `config/`), nie zu Spieldaten
   oder Spielständen. Alte Namen (`OVERLAYS.BIN`, `BENCH.PBP`, `Config/crash.txt` ...) übersetzt das Programm für ältere PC-Werkzeuge.
6. **Update durch ffxprep.** Alles Neue liegt erst vollständig und geprüft als `.tmp` daneben, dann wird umbenannt: Module und Daten, `OpenSpira.prx`,
   zuletzt `EBOOT.PBP`. Bis dahin läuft das alte Programm mit seinen alten Dateien. Bei einem Fehler kommt der alte Stand zurück.

## 5. Stufen

- A/B: `paths.h`, `paths.c`, Einstellungen, Protokolle, Marken.  C: Module, Overlays, Werkzeuge.  D: Paket, ffxprep, Fernzugriff, Check, PC-Werkzeuge, Texte.
- Nach jeder Stufe Bau und passende Tests, dann ein Commit. Ergebnisse stehen am Ende in Abschnitt 6.

## 6. Ergebnisse (27.12.2026)

Umgesetzt in den Commits `c4b8d766` (Programm, Module, Werkzeuge) und `8698519e` (ffxprep, Paket, PC-Werkzeuge, Texte). Alles lief auf dem PC und im
Emulator, **nichts davon auf einer PSP**; die Installation des Nutzers wurde nicht angefasst.

| Prüfung | Ergebnis |
|---|---|
| `tests/test_mc.py --quick`, alle Teile | gut: card 4865, raw 141, psp 538, lists 2629, rest 140, new 5318 |
| `tests/test_mc.py --part layout` (neu): alte Ordner, beide Schreibweisen, Schnitt an jeder Stelle, voller oder schreibgeschützter Stick, zwei Starts | gut, 290 Prüfungen, 35 Schnitte |
| `tests/ffxprep_test.py … none`: dazu Update von Fassung 1, abgebrochen, fehlgeschlagen, zu wenig Platz, veränderte alte Dateien, 28 gefälschte Listen | gut, 103 Prüfungen |
| `tests/debug_monitor_test.py`, `tests/psp_debug_test.py` | gut, unverändert |
| `tests/net_test.py … files` (neu, Emulator): `put`, `get`, `run`, `config`, `files` mit alten und neuen Namen, Verbote | gut |
| Emulator: alte Installation starten, zweiter Start, L beim Start = Launcher | gut, `settings.ini` Byte für Byte gleich, die alten Dateien unverändert |
| Emulator: Vorspann, Kampf mit Effekt aus `overlays.bin`, Lagerfeuer mit Menü, Film, Ton auf der nachgestellten Media Engine | gut |
| Emulator: `tools/test.pbp`, `tools/benchmark.pbp` starten, schreiben nach `logs/` und kehren zurück | gut |
| Emulator: ohne `iopsound.prx` (stumm), ohne `crash.prx` (läuft), ohne oder mit fremder `overlays.bin`, ohne `OpenSpira.prx` | läuft weiter oder nennt die Datei |
| Echte PSP: Start, Media Engine, Standby, USB, Absturzbericht mit den neuen Pfaden | **nicht gelaufen** |

**Zurück zur Vorversion:** deren `ffxprep.exe` oder ihren Ordner `OPENSPIRA` darüberkopieren. Sie legt ihre Dateien wieder in den Wurzelordner und liest
ihre `Config/settings.txt`, die noch da ist; Änderungen seit dem Update stehen nur in `settings.ini`. `modules/` und `data/` bleiben ungenutzt liegen.
Danach wieder vorwärts geht mit dem neuen `ffxprep.exe` (geprüft mit dem alten Installer von vor dem Umbau).
