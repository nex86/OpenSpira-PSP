# OpenSpira für die PSP – Dokumentation

Stand: 01.01.2027, Version 0.1.6 (Entwicklungsstand; ersetzt 0.1.1.27 und ist neuer als die internen Stände bis 0.1.14, `ffxprep.exe` vergleicht den Zeitpunkt des Baus, nicht die Nummer)

Diese Datei erklärt den Port als Ganzes: was er ist, was läuft, wie er aufgebaut ist, wie man ihn baut und testet und womit es weitergeht.
Einzelheiten und Prüfergebnisse stehen in `STATUS.md`, der Testplan für die echte PSP in `HARDWARE_TEST.md`.

## 1. Worum es geht

OpenSpira für die PSP ist ein nativer Port von Final Fantasy X (PlayStation 2) für PSP-2000 und PSP-3000 mit Firmware 6.61 und ARK-5.

- Der Spielcode kommt aus dem quelloffenen Projekt `final-fantasy-x-decomp` (MIT). Er wird direkt für die PSP übersetzt; es läuft kein PS2-Emulator.
- Der Port ersetzt nur, was an der PS2-Hardware hängt: Grafik, Ton, Filme, Eingabe, Dateien, Threads, Speicherkarten.
- Die Spieldaten kommen immer von der eigenen Disc des Spielers. Weder der Quellcode noch ein Paket enthält Spieldaten.
- Unterstützte Discs: SCES-50490 (UK, zuerst), SCES-50492 (Deutschland), SLUS-20312 (USA, Kanada) und SLPS-25088 (International, Japan). Alles, was je Disc
  verschieden ist, steht in der Tabelle in `src/region.c`.
- Die beiden europäischen Discs teilen sich ein Programm, USA und International haben je ein eigenes, weil Adressen, Tabellen und Teile des Spielcodes anders sind.
  `boot/boot.c` lädt das zur gewählten Disc passende; der Launcher startet bei einem Wechsel neu.
- International hat alle Texte zweimal. Welche Sprache gilt, legt der Launcher fest (GAME > „Language“, `port_english`) oder im Spiel die Zeile „Language“ der Seite Config,
  ohne Neustart; die Frage beim neuen Spiel entfällt (`game/src/game/port_language.c`), geladene Saves bekommen die gewählte Sprache.

## 2. Stand auf einen Blick

| Bereich | Stand |
|---|---|
| Echte PSP-3000 | Launcher, Vorspann, Lagerfeuer am Anfang (Raum 349), rund 30 weitere Räume, drei Kämpfe und sechs Beschwörungen gelaufen und gemessen, mit Ton von der Media Engine. Debugging über USB und WLAN geht |
| Tempo auf der PSP, 333 MHz | die meisten gemessenen Räume 27–30 Bilder/s, Lagerfeuer 25; einzelne Stellen darunter (Abschnitt 7) |
| Räume | alle Räume mit Daten auf der Disc von 16 bis 401 im Emulator besucht |
| Kämpfe | alle Kampfszenen 0–449 laufen im Emulator, dazu Beschwörungen und die Overdrives aller sieben Figuren |
| Filme | Originalfilme der Disc mit Ton; HD-Filme (MP4, wahlweise PMF) mit dem Decoder der Firmware |
| Spielstände | Memory Card (99 Plätze), Raw (500), PSP-Savedata (999) mit Autosave; byte-gleich mit PS2, PCSX2 und OpenSpira für Windows. Im Launcher, Seite TOOLS: Umwandeln zwischen PSP-Saves und Memory Cards, Kopieren zwischen Karten, Löschen |
| Vollständigkeit | alle Funktionen des Spiels und alle 584 Programme der Kampfeffekte sind übersetzt oder ersetzt (`tools/check_complete.sh`) |
| Nicht auf der PSP geprüft | Speichern und Autosave, HD-Filme ganz bis zum Ende, Standby |

## 3. Wie die Arbeit auf die PSP verteilt ist

Die PS2 rechnet Positionen, Richtungen und Farben auf VU0 und VU1. Auf der PSP übernehmen das die VFPU, die Grafikeinheit (GE) und für den Ton die Media Engine (ME).

**Vektorrechnung des Spiels auf der VFPU**
- `game/include/vfpu.h` enthält kleine Bausteine für die VFPU. Bank 7 dient für Vektoren, die Bänke 4–6 für Matrizen; die Bänke 0–3 gehören dem Renderer und der
  Figurenberechnung.
- `game/vfpu/<Pfad>` enthält einzelne Funktionen und Makros. `tools/prepare_decomp.py` setzt sie an die Stelle der gleichnamigen im Decomp. Fehlt ein Name,
  kommt er doppelt vor oder stimmt die Zahl der Parameter nicht, bricht der Bau ab. Alle Dateien des Decomps mit VU0-Befehlen sind umgestellt.
- `tests/vu0_test.c` vergleicht jede dieser Funktionen mit dem C des Decomps, mit Zufalls- und Randwerten (`make vu0-test`, `make vfpu-test`). Auf der echten PSP: 248 verglichen, 6
  weichen nur in Runden mit Extremzahlen ab.
- Hardware: Nach `vcmp` braucht `mfvc $131` ein `vnop` dazwischen, sonst liest es das vorige Ergebnis. Der Emulator zeigt das nicht.

**Rechenregeln der PS2**
- Sie kennt weder NaN noch unendlich: geteilt durch 0 ergibt die größte Zahl, und mal 0 ist immer 0. Umwandlungen in ganze Zahlen laufen nicht über.
- Einige Funktionen des Spiels lesen Werte, die sie nie gesetzt haben. Auf der PS2 stand dort zufällig etwas Harmloses, hier manchmal ein NaN. Das war die Ursache mehrerer
  Bildfehler (Straße in Raum 376, Farbstreifen in sechs Räumen); die Stellen sind in `game/patches.py` benannt.

**Landschaft und Figuren (`src/gfx_vu1.c`, `src/gfx_skin.c`, `src/gfx_lod.h`)**
- Pakete der Landschaft werden beim Raumwechsel einmal in fertige GE-Stapel übersetzt; je Bild wird nur ausgewählt, sortiert und gezeichnet. Verformte Teile, bewegte
  Texturen und eigene Farben haben eigene Formen von Stapeln.
- Die GE bewegt Figuren mit höchstens acht Knochen je Stapel selbst, den Rest die VFPU.
- Mesh, Vegetation und Object LOD mit je mehreren Stufen, Sichtweiten mit weichem Ausblenden (dazu das LOD des Sphärobretts, siehe unten). „Off“ zeichnet alles wie das
  Original. Seit dem 27.12.2026 sind alle vier ab Werk aus (Nutzer). Arbeit je Bild mit „Off“ gegen „Medium“ im Emulator mit PSP-Zeiten: Raum 83 60 statt 48 ms, 104 44,5 statt 41,3,
  95 11,3 statt 9,2, 349 21,4 statt 20,3, 96 gleich.
- Stapel, die über das 16:9-Bild hinausragen, werden an dessen Rand geprüft und nicht an dem des Originals.
- Tiefe: Die GE hat 16 Bit statt 24. Eine feste Nahgrenze streckt sie (`DEPTH_SCALE` in `src/gfx_ge.c`); nur wenn etwas näher kommt, wird sie für kurze Zeit gröber (`ge_depth_next()`).

**2D, Effekte und Bilder (`src/gfx.c`, `src/gfx_ge.c`, `src/gfx_mem.c`)**
- Texturen entstehen erst, wenn sie gebraucht werden, und bleiben, bis das Spiel ihren Platz überschreibt. Die GE kann höchstens 512 Zeilen; die Effekttextur des Spiels
  hat 576, davon wird der benutzte Teil genommen (`part_of_tall`).
- Lichtbrechung und Spiegelungen lesen das Bild an der Stelle, an die das Spiel es gezeichnet hat.
- 2D-Flächen füllen den ganzen Bildschirm, außer Karten, die man verschiebt.

**Sphärobrett (`game/src/game/abm/port_grid.c`)**
- Brett, Felder, Ringe und Funken haben echtes 16:9, Fenster und Schrift füllen wie überall den Bildschirm. Jede Schicht hat eine feste Tiefe (`gfx_depth_of`), auch wenn
  das Brett gekippt ist.
- Verbindungen, Felder und die Punkte der Figuren gehen je Art in einem Aufruf an die GE statt als Tausende GIF-Pakete.
- „Sphere Grid LOD“ nimmt nach der Größe des Bretts Einzelheiten weg: Linien und Zwischenpunkte der Verbindungen, Flächen der Lichtkuppeln, dunkle Punkte und die beiden
  bildschirmfüllenden Schichten des Schimmers. Dessen Licht bekommen dann die Verbindungen selbst. High: nur ganz klein; Medium: ab der mittleren Größe; Low: immer.
- Rechenzeit der CPU je Bild im Emulator mit PSP-Zeiten, bei den drei Größen: früher 49 / 104 / 98 ms, „Off“ 20 / 29 / 40 ms, „Medium“ 20 / 23 / 27 ms, „Low“ 16 / 16 / 26 ms.
  Auf einer echten PSP noch nicht gemessen.

**Ton**: `modules/iopsound.prx`, der Rechenteil auf der ME, Rückfall auf die Haupt-CPU.

## 4. Aufbau

```
eigene Disc (ISO) ── ffxprep.exe (PC) ──> Memory Stick: gamedata/, gamedata/movies/
                                               │
Decomp (MIT) ── prepare_decomp.py ──> angepasster Spielcode ─┐
game/ (Änderungen des Ports) ────────────────┘              ├─ psp-gcc ──> OpenSpira.prx, data/overlays.bin (UK, Deutschland)
src/ (ersetzt die PS2-Hardware) ─────────────────────────────┘
```

### Ordner

| Ordner | Inhalt |
|---|---|
| `src/` | der Port selbst: alles, was auf der PS2 Hardware oder Systembibliothek war, dazu Launcher und Debugging |
| `game/` | Änderungen am Spielcode: `patches.py` (Textersetzungen), `src/` und `include/` (ganze Dateien), `vfpu/` (einzelne Vektorfunktionen) |
| `gen/` | erzeugte Tabellen mit Adressen und Zeigern der PS2-Programmdatei; nur Adressen, keine Spieldaten |
| `iopsound/` | der Ton: Programm des PS2-Klangprozessors, rechnet auf der Media Engine. Seine Tabellen berechnet `tools/sound_tables.py` beim Bauen; zwei kommen von der Disc des Spielers (`irx.h`) |
| `boot/` | `EBOOT.PBP`: prüft den Speicher und lädt das eigentliche Programm |
| `crash/`, `profiler/`, `usblink/`, `mefirm/` | kleine Kernelmodule: Absturzbericht, Zeitmessung, USB, Übergabe der Media Engine |
| `freecam/` | die freie Kamera, ein kleines Modul, das nur geladen ist, solange sie an ist |
| `check/` | „PSP memory check“: eigene App mit der Liste aller Module und Plugins und den Angaben zur PSP (`summarize.txt`); sucht auch den Grund, wenn das Programm nicht startet |
| `ffxprep/` | „OpenSpira PSP Gamedata Prepare Tool“ für Windows (C#), mit Debug-Monitor |
| `tools/` | Bauen, Verpacken, Testen, Auswerten |
| `tests/`, `test/` | Prüfungen auf dem PC, im Emulator und auf der PSP |
| `release/`, `assets/` | Texte und Bilder für das fertige Paket |

### Die wichtigsten Dateien in `src/`

| Datei | Aufgabe |
|---|---|
| `psp_main.c`, `psp_thread.c` | Start, Dateien, Threads, Zeit |
| `paths.h`, `paths.c` | alle Namen im Programmordner an einer Stelle; findet die Ordner des Spielers in jeder Schreibweise |
| `ee_sdk.c`, `ee_mem.c` | Systembibliothek der PS2; der Speicher des PS2-Programms mit umgerechneten Zeigern: Variablen und fester Arbeitsbereich im Programm, der Heap (17 MB) erst beim Start angefordert (`ee_memory`), Umrechnung mit `ee_ps2`/`ee_host` |
| `gfx.c` | liest die Grafikpakete des Spiels (DMA, VIF, GIF) und zeichnet 2D und Effekte |
| `gfx_vu1.c` | die beiden VU1-Programme: Figuren und Landschaften |
| `gfx_mem.c` | Grafikspeicher der PS2, Übertragungen, Texturen |
| `gfx_ge.c` | die Grafikeinheit der PSP |
| `region.c` | die unterstützten Discs und was bei ihnen verschieden ist |
| `ulv.c` | nur PSP-1000: Umgehung des Prozessorfehlers mit `ulv.q` |
| `overlay.c` | Programme der Kampfeffekte aus `data/overlays.bin` (`usa.bin`, `international.bin`) |
| `snd.c` | Verbindung zum Klangmodul; holt ihm beim Start zwei Tabellen von der Disc |
| `movie*.c` | Originalfilme (IPU) und HD-Filme (MP4: `movie_mp4.c`, PMF: `movie_pmf.c`) |
| `disc.c` | liest die aufbereiteten Spieldaten |
| `mc.c`, `savedata.c`, `picture.c` | Memory Cards, PSP-Spielstände, Vorschaubild |
| `launcher.c`, `options.c`, `ui.c`, `dialog.c` | Launcher, Einstellungen, Menüs, Systemdialoge |
| `launcher_ffx.h`, `look.c` | das Menü beim Spielen im Aussehen der Seite Config, gezeichnet mit den Grafiken der Disc (`game/src/game/port_menu.c` gibt sie heraus) |
| `tools.h`, `mc_tools.h` | Seite TOOLS des Launchers: Saves umwandeln und verwalten |
| `pad.c`, `pace.c` | Tasten; Bildtakt und Auto Frameskip |
| `debug*.c`, `record.c`, `profile.c`, `crash.c` | Testhilfen, Mitschnitt, Zeitmessung, Absturzbericht |
| `shot.c`, `ge_dump.c` | Screenshot; GE-Framedump: ein Bild mit allen Grafikdaten und Speichern |

Die ersten Zeilen jeder Datei erklären, was sie tut. Kommentare im Code sind englisch.

### Was auf den Memory Stick kommt (`PSP/GAME/OPENSPIRA/`)

| Datei | Zweck |
|---|---|
| `EBOOT.PBP`, `OpenSpira.prx` | Startprogramm und Spiel |
| `data/overlays.bin` | Programme der Kampfeffekte. **Muss vom selben Bau sein wie `OpenSpira.prx`**; das Programm prüft das jetzt gleich beim Start |
| `data/usa.prx`, `usa.bin`, `data/international.prx`, `international.bin` | dasselbe für SLUS-20312 und SLPS-25088; nur nötig, wenn die Disc benutzt wird |
| `modules/iopsound.prx`, `meboot.prx`, `mefirm.prx` | Ton und Media Engine |
| `modules/crash.prx`, `profiler.prx`, `usblink.prx` | Absturzbericht, Zeitmessung, USB |
| `modules/freecam.prx` | freie Kamera (nur geladen, solange sie an ist) |
| `VERSION.TXT` | Liste der Programmdateien mit Größe und SHA-256 (Fassung 2, mit Ordnern) |
| `gamedata/`, `gamedata/movies/` | Spieldaten je Disc und Filme für alle Discs, von `ffxprep.exe` aus der eigenen Disc gemacht |
| `gamedata/<Disc>/PSP.BIN` | Titelbild, Logos, Weltkarte, Hilfe- und Arenaseiten der eigenen Disc, für 480 × 272 umgerechnet, dazu die drei Tastenseiten mit einer PSP statt des PS2-Controllers (3,2 MB, 24 Einträge), ebenfalls von `ffxprep.exe`. Nie in einem Paket |
| `gamedata/<Disc>/PSP_OPTIMIZED.BIN` | Figuren der eigenen Disc mit kleineren Texturen (PAL-UK 102 MB), von `ffxprep.exe`, Häkchen „Optimize assets for PSP (required for PSP-1000)“; benutzt mit der Option „Use PSP optimized assets“; mit ihr hält das Programm auch die großen Texturen von Karten und Effekten nur halb so breit und hoch. Nie in einem Paket |
| `swap.bin` | nur auf einer PSP-1000 (12 MB, legt das Programm selbst an): selten gebrauchter Speicher und der Inhalt während des Standby. Kann gelöscht werden, wenn das Spiel nicht läuft. Nie in einem Paket |
| `config/settings.ini`, `config/debug.cfg` | Einstellungen; Testzeilen, nur zum Entwickeln, in keinem Paket |
| `saves/`, `memorycards/` | Spielstände |
| `logs/` | `startup.log`, `crash.log`, `hang.log`, `openspira.log`, `record_1.log` …, `profile_1.csv` …, `benchmark.log`, `test.log` |
| `tools/` | nur zum Entwickeln: `benchmark.pbp`, `benchk.prx`, `test.pbp` |

Warum es so aufgeteilt ist, was bei einem alten Ordner passiert und wie man zurückkommt: [LAYOUT.md](LAYOUT.md).

## 5. Bauen

**Gebraucht:** Linux oder Windows mit WSL (Ubuntu 24.04), Python 3, awk, make und PSPDEV mit psp-gcc 15.2.0 (verwendet: Ausgabe v20261203,
https://github.com/pspdev/pspdev). Für `ffxprep.exe` Windows mit dem .NET-SDK 10.

In der ZIP liegt der Decomp in der passenden Revision bei. Vom Ordner `OpenSpira/port-psp` aus, in Linux oder WSL:

```bash
make -j8 PSPDEV=<Ordner von pspdev> DECOMP=../../final-fantasy-x-decomp BUILD=$HOME/openspira-build
```

Das Ergebnis liegt in `$HOME/openspira-build/OPENSPIRA/`. Der Bauordner sollte im Linux-Dateisystem liegen, sonst dauert es viel länger.
Einen Decomp aus Git nimmt der Bau ebenso; er muss auf der Revision in `decomp.rev` stehen.

| Ziel | Ergebnis |
|---|---|
| `make` | das Programm mit allen Modulen |
| `make check` | „PSP memory check“ |
| `make vfpu-test` | Vergleich der Figurenberechnung (VFPU) mit C, eigenes PSP-Programm |
| `make crash-test` | Prüfung des Befehls-Dekoders im Absturzmodul |
| `make test-disc`, `make test-usb` | Prüfungen auf dem PC |

| Schalter | Wirkung |
|---|---|
| `MEM_TRACE=1` | vergleicht jede Textur mit einer langsamen, einfachen Fassung des PS2-Speichers |
| `TRACE=1` | schreibt die Grafikpakete eines Bildes auf |
| `SND_TRACE=1` | nennt jeden Klangbefehl im Log |

`ffxprep.exe` unter Windows, ebenfalls aus `OpenSpira/port-psp`:

```powershell
dotnet publish ffxprep -c Release
```

Ein vollständiges Paket macht `tools/package.py`, diese Quellcode-ZIP macht `tools/source_zip.py`. Beide brauchen einen Git-Checkout ohne offene Änderungen.

## 6. Installieren und spielen

1. `ffxprep.exe` starten, eigenes ISO und Memory Stick wählen, „Start“. Der Ordner `OPENSPIRA` muss neben `ffxprep.exe` liegen.
2. Auf der PSP: Spiel > Memory Stick > OpenSpira. Beim ersten Start kommt zuerst die Speicherliste, dann eine Einrichtung in sieben Schritten.

Steuerung: Nub oder Steuerkreuz bewegen, L/R = L1/R1, Select + L/R = L2/R2, **L halten + Start = Menü von OpenSpira** (auch: Hauptmenü > Config, letzte Zeile). L beim Start halten öffnet den Launcher.
Alle weiteren Tasten, Booster und Einstellungen: `STATUS.md`, Abschnitt „Einstellungen, Tasten, Booster“.

## 7. Testen und messen

**Im Emulator (Funktion; Tempo nur geschätzt, mit dem umgebauten PPSSPP):** `tools/ppsspp.py <PPSSPP-Ordner> <Sekunden> <Aktionen>` startet das Programm in PPSSPP, drückt Tasten, macht Bilder und
liest Speicher. Beispiel: `jump:349 wait:20 shot:bild.png`. `tools/psp_tour.py` besucht viele Räume oder Kämpfe hintereinander. Alle starten PPSSPP über
`tools/emulator.py`: unsichtbar, ohne Ton, 333 MHz, Software-Renderer; mit `VISIBLE=1` als gewöhnliches Fenster.

**Auf der PSP:** im Menü, Seite DEBUG, „Debugging“ auf USB stellen und in `ffxprep.exe` den Debug-Monitor verbinden. Danach geht zum Beispiel:

```
py -3 tools/psp_debug.py stat
py -3 tools/psp_debug.py "measure messung 349,243"
py -3 tools/psp_debug.py "put data/overlays.bin data/overlays.bin" "put OpenSpira.prx" restart
```

Neue Programmdateien immer zusammen mit der passenden `overlays.bin` schicken (USA: `usa.prx` und `usa.bin`, International: `international.prx` und
`international.bin`). Die Werkzeuge nehmen die Symbole der Fassung aus der Umgebungsvariable `TARGET` (`usa`, `jp-intl`). Testzeilen für `config/debug.cfg` stehen am Anfang von `src/debug.c`.

**Grafikfehler:** auf der Seite DEBUG „Save GE framedump L1+R1+START“ einschalten, am Fehler L + R + Start drücken, `logs/frame_….dump` auf den PC kopieren und
`py -3 tools/ge_dump.py <Datei>` starten (Python mit numpy und Pillow; `frame.ppdmp` erst ab Python 3.14). Was herauskommt, steht am Anfang des Werkzeugs, der Aufbau der Datei am Anfang von
`src/ge_dump.c`. Dumps enthalten Spieldaten und gehören nicht in Repo oder Paket.

### „Details + Perfmon“ (DEBUG > Show, `src/load.c`)

- **CPU**: Anteil der Zeit, in der irgendein Thread rechnet, aus der Leerlaufzeit des Systems. Emulatoren zählen sie nicht; dort alles außer dem Warten des Spiels.
- **GE**: Der Grafikchip hat keinen eigenen Zähler. Ein Thread sieht etwa 900-mal je Sekunde nach, ob er zeichnet; Warten auf neue Befehle der CPU zählt nicht. In PPSSPP steht „-“.
- **ME**: Zeit der Media Engine für den Ton; „-“, wenn ihn die CPU rechnet oder ein Film sie hat.
- Dazu die vier größten Posten je Schritt (Namen wie in `src/profile.c`), Warten auf die GE, Ton auf der CPU, Zeichenaufrufe, Eckpunkte und neue Texturen je Bild.
- Auf einer echten PSP noch nicht abgelesen.

### Messungen auf der PSP-3000, 333/166 MHz

Arbeit je Bild und angezeigte Bilder je Sekunde, 30 verlangt. Gemessen am 26./27.12.2026, vor der Rückkehr der fehlenden Funken und Lichter (Commit `7a97de69`),
mit den damaligen Voreinstellungen (LOD „Medium“).

| Raum | ms | Bilder/s | zum Vergleich: am Anfang |
|---|---|---|---|
| 243 Guadosalam | 18,6 | 30 | 68,4 ms, 14,6 |
| 349 Lagerfeuer | – | 25,0–25,5 | 70,8 ms, 14,1 |
| 69 Besaid, Hohlweg | 10,5 | 29,4–30 | 51,1 ms |
| 104 Luka | 35,1–36,4 | 27,3–28,4 | 51,0 ms |
| 83 | 36,3–37 | 26,9–27,5 | |
| 95 Mi'ihen | 8–21 | 30 | |
| 55 (3 Minuten) | 28,9 | 29,4 | |
| 96 | 33,4 | 29,8 | |
| 90 | 24,8–35,3 | 27,9–29,9 | |
| erster Kampf auf Besaid | 28,7 | 29,9 | 84,1 ms |
| Kampf 343 | 27–30 | 29,9 | |
| Kampf 409, Dark Shiva | 21–25, Splitter 2 s lang 47–55 | 30, kurz 18–21 | |

Beschwörungen: Valefor 29–30, Ifrit und Ixion mindestens 24, Shiva 28–30 mit kurzen Einbrüchen bis 18, Bahamut mindestens 24, Anima 22–25. Yojimbo und Magus sind nicht gemessen.

Der umgebaute PPSSPP (`psp3000-timing`) trifft diese Werte in den verglichenen Räumen auf etwa 5–10 %. Seine Zahlen sind Schätzungen und stehen überall als „Emulator“ da.
Bis zum 31.12.2026 kannte sein Zeitmodell die verkleinerten Fassungen der Texturen nicht und gab dem Grafikchip in Räumen mit viel Landschaft viel zu viel Zeit (Raum 105: 40,8 statt 14,8 ms).

## 8. Was man über die PSP wissen muss

- **Der Speicher bremst, nicht das Rechnen.** Über die Hälfte der CPU-Zeit wartet auf den Speicher, je Fehlzugriff etwa 94 Takte. CPU und Grafikeinheit teilen sich
  ihn und halten sich gegenseitig auf. Kleiner Code und wenige Speicherzugriffe zählen mehr als schnelle Rechenbefehle.
- Die GE liest Knochen und Eckpunkte erst später als die CPU sie schreibt: Wer sie zu früh überschreibt, bringt sie zum Stehen (`ge_wait`).
- **Der Emulator verzeiht, was die PSP nicht verzeiht:** Adressen ab `0x80000000`, falsch ausgerichtete Zugriffe, mehr als zehn offene Dateien, Module mit einem
  Abschnitt über 32 MB.
- Die PSP-2000/3000 hat 64 MB, für das Programm bleiben etwa 52. Die PSP-1000 hat davon 24 MB und 4 MB, die das System verleiht. Dort lädt das Programm vieles erst bei Bedarf und lagert
  selten Gebrauchtes nach `swap.bin` aus; wie, steht in `STATUS.md`, „PSP-1000“.
- Die PSP-1000 hat einen Fehler, den kein anderes Modell und kein Emulator hat: `ulv.q` zerstört ein FPU-Register. `src/ulv.c` ändert dort beim Start das Programm im Speicher, `tools/check_ulv.py` prüft jeden Bau.
- 4 MB Grafikspeicher (`crash.prx` schaltet die zweiten 2 MB frei): zwei bis drei Bilder, Tiefe, Effekte, rund 1,6 MB für Texturen.
- Landschaftstexturen sind oft Ausschnitte (CLAMP des GS, Modus 2) eines gemeinsamen Puffers, in dem auch bewegte Texturen liegen. Umgewandelt wird nur der
  Ausschnitt (`region_clamp` in `gfx_mem.c`), sonst wird jeder mit der bewegten zusammen neu gemacht (Raum 191 im Emulator: 45,2 statt 28,2 ms je Bild).
- Threads brauchen das Attribut `PSP_THREAD_ATTR_VFPU`, sonst darf der Spielcode darin nicht laufen.

## 9. Festgelegte Regeln

- PSP Go und PSP Street (E1000) laufen mit demselben Programm (`src/model.h`), auf echten Geräten nicht geprüft. Go: alles nur vom Memory Stick (`ms0:`), nie `ef0:` (`boot/boot.c`). Street: kein WLAN (`host_wlan()`).
- PS Vita mit Adrenaline: ungeprüft. Meldet sich als PSP-2000 mit 52 MB, hat aber keine Media Engine für eigene Programme und keinen USB-Anschluss einer PSP. Erkannt an `flash0:/kd/kermit_idstorage.prx` (`psp_vita()` in `src/model.h`).
- PSP-2000/3000, 480×272. 30 Bilder/s, bei PAL wahlweise 25. Gemessen und optimiert wird bei 333 MHz; den Takt ändert nur der Spieler.
- Reihenfolge: Spielbarkeit, Vollständigkeit und Tempo zuerst, Grafikfehler am Ende.
- Tempo kommt aus dem Code, nie aus Einstellungen des Emulators.
- Keine Spieldaten, Spielstände oder privaten Pfade im Quellcode oder in Paketen. ISO und Archive des Spielers werden nur gelesen.
- Der C#-Code von OpenSpira bleibt unverändert; `ffxprep` benutzt einige seiner Leseklassen.
- Unbekanntes wird im Log als `TODO_STUB` genannt und nicht still übergangen. Ein Film wird nie übersprungen, nur um einen Test zu bestehen.

## 10. Offene Arbeiten, in dieser Reihenfolge

1. **Grafikfehler:** Liste am Ende von `STATUS.md`, große zuerst.
2. **Tempo:** Räume und Kämpfe über 33 ms (`STATUS.md`, „Tempo“).
3. **Auf der PSP prüfen, was dort nie lief:** `HARDWARE_TEST.md`. Vor allem Speichern und Autosave, HD-Filme, Standby und Taktwechsel, 25 Bilder/s.
4. Spielbarkeit: einzelne Kampfbefehle (`STATUS.md`, „Offen: Spielbarkeit“).

**Wieder einsteigen:** diese Datei und `STATUS.md` lesen, mit `make` bauen, Lagerfeuer (349), Raum 243, Raum 69 und einen Kampf im Emulator ansehen. Nach jeder
Änderung am Zeichnen erst die Bilder ansehen, dann messen.

## 11. Inhalt der Quellcode-ZIP

| Ordner oder Datei | Inhalt |
|---|---|
| `DOKUMENTATION.md` | diese Datei |
| `STAND.txt` | Commit, Zeitpunkt und SHA-256 jeder enthaltenen Datei |
| `OpenSpira/port-psp/` | der gesamte Quellcode des PSP-Ports |
| `OpenSpira/src/…` | die neun C#-Dateien von OpenSpira, die `ffxprep` mitbenutzt |
| `OpenSpira/LICENSE`, `THIRD_PARTY_NOTICES.md` | Lizenz und Hinweise zu Fremdteilen |
| `DECOMP.txt` | Adresse und Revision des Decomps. Sein Quelltext liegt nicht bei: er enthält Tabellen der Disc, darunter zwei Schriften |

Nicht enthalten:
- Spieldaten, Filme, Spielstände: Sie gehören dem Spieler und kommen von seiner Disc.
- PSPDEV, das .NET-SDK und FFmpeg: frei erhältlich. `ffxprep.exe` holt FFmpeg selbst.
- drei fertige Assembler-Programme des Decomps (`tools/cc`, GPL). Sie dienen nur dessen eigenem PS2-Bau, der Port braucht sie nicht.
- die Windows- und Handheld-Versionen von OpenSpira. Sie sind eigene Programme und liegen im Git-Projekt.

## 12. Lizenzen

OpenSpira: MIT. Decomp: MIT, © 2026 Chris Hasiński und Mitwirkende. PSPSDK: BSD. Schrift des Launchers: DejaVu Sans. Wissen über die PSP: uOFW, psp-555mhz-plugin, psp-media-engine-reload (MIT), melib. Format der
gepackten Spieldateien: ffx-rust (MIT). Alle Fremdteile: `release/THIRD_PARTY.md` und
`ffxprep/THIRD_PARTY.md`.

Final Fantasy X ist eine Marke von Square Enix. OpenSpira steht in keiner Verbindung zu Square Enix oder Sony.
