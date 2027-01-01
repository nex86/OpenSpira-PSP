# OpenSpira für die PSP – Stand 29.12.2026

Kleinster nativer Port: Der Spielcode des Decomps (Revision in `decomp.rev`) wird direkt für die PSP übersetzt, `tools/prepare_decomp.py`
und `game/` passen ihn an, `src/` ersetzt PS2-Hardware und Systembibliotheken. Kein Emulator, die Spieldaten bleiben unverändert.
Überblick, Aufbau, Bauen und offene Arbeiten: `DOKUMENTATION.md`; hier stehen die Einzelheiten.
Auf einer PSP-3000 liefen am 26./27.12.2026 Launcher, Vorspann, rund 30 Räume, Kämpfe und Beschwörungen (Werte: `DOKUMENTATION.md`, Abschnitt 7). Alles nach Commit 7a97de69 ist nur in
PPSSPP geprüft, 333 MHz, Software-Renderer.

Reihenfolge der Arbeit: Grafikfehler, Tempo, Spielbarkeit; vom Nutzer zurückgestellt sind „übrige große Grafikfehler“ und „starke Tempoeinbrüche“ (Listen unten).

## Echte Hardware: erster Start (26.12.2026)

- Gerät: PSP-3000, 6.61, ARK. Mit „Use Extra Memory: MAX“ hat ein kleines Programm 51,1 MB frei; im Emulator entspricht das `memory:4096`.
- **Behoben, bestätigt:** Das XMB meldete „Das Spiel kann nicht gestartet werden. Die Daten sind defekt.“ Grund war die `PARAM.SFO` mit eigener `DISC_ID` `OPSP00001`.
  Jetzt wie bei `mksfoex` üblich (`UCJS10041`), die EBOOT startet. Die Namen der PSP-Savedata (`OPSP00001…`) bleiben.
- **Behoben, bestätigt (der Launcher läuft):** `OpenSpira.prx` wurde mit `80020148` abgelehnt. Die Firmware lädt kein Modul, in dem ein Abschnitt über 32 MB reicht (Platz in der
  Datei + Größe, uofw `loadelf.c`, `CheckElfSectionPRX`); `.bss` endete bei 34,2 MB. `tools/prx_rules.py` setzt den Platz auf 0 (`.bss` hat keinen Inhalt in
  der Datei) und prüft bei jedem Bau alle Module gegen diese Regeln; PPSSPP prüft sie nicht. Die sechs anderen Module lädt die PSP (`REPORT.TXT`).
- ARK teilt die 56 MB auf (`high_mem.c`): 4 MB (Bereich 11) und 1 MB (Bereich 8) bleiben zurück, für Programme also 51 MB statt 55. `check/memory.c` (MEMORY.PRX)
  listet Bereiche und Module; auf der PSP: Bereich 11 ganz frei, Bereich 8 zu 681 KB.
  `crash.prx` holt die 4 MB aus Bereich 11 für das GS-Abbild (`crash_extra`), nach einem Probezugriff; geht das nicht, bleibt es wie vorher. **Auf der PSP noch zu bestätigen.**
- **Behoben, auf der PSP noch zu bestätigen:** „MOVIE_00.BIN: missing“, obwohl sie da ist. Es war die elfte offene Datei; mehr als 10 vom Memory Stick lässt die PSP offenbar nicht zu
  (PPSSPP: 64). `psp_main.c` hält nur die 6 zuletzt benutzten wirklich offen (`KEEP`) und öffnet die anderen bei Bedarf wieder. „PSP memory check“ misst die Grenze.
- Takt: höchstens 333 MHz. Die Stufen 383 bis 443 MHz und `clock.prx` sind seit dem 01.01.2027 entfernt (Nutzerwunsch); eine höhere Zahl aus einer alten `settings.ini` wird beim
  Start zu 333.
- Voreinstellungen seit dem 01.01.2027 (Nutzer): `cpu=333`, `save_mode=psp`, `text_prompts=psp`. Wer schon ohne gespeicherten Speichermodus spielte, behält die Memory Card: `options_load` schreibt
  dann `save_mode=card`, sonst wären die Spielstände scheinbar weg.
- `make check` baut „PSP memory check“ (`check/check.c`, früher „OpenSpira Check“, im Release `MEMORYCHECK/`): zeigt Angaben zur PSP und die Liste aller Module und Plugins; mit × prüft es Dateien und Module, startet OpenSpira am XMB vorbei und schreibt alles in
  eine `summarize.txt`. Es legt dafür `logs/startup.log` an; nur wenn die Datei da ist, schreiben `boot.c` und `psp_main.c` ihre ersten Schritte dorthin.
- **Bestätigt:** Der Launcher läuft, findet die Daten (höchstens zehn offene Dateien) und verbindet sich mit dem WLAN (2–3 ms).
- **Behoben, auf der PSP noch zu bestätigen:** schwarzes Bild nach „Start“. `op_vram_clear` schrieb über eine Adresse mit gesetztem Bit 31 (Zeichen der PS2 für ihr
  Scratchpad); eine PSP bricht dort ab, PPSSPP nicht. Beide Stellen in `op_2B1E08.c` sind berichtigt (`game/patches.py`); die übrigen gehen nur als Zeiger an den
  Renderer, der das Bit weglässt. Durchsucht: Quelltext, Maschinencode des Programms und der 3132 Effektdateien (`lui 0x8000` bis zum Zugriff).
- Der Absturzmelder schwieg, weil er den Thread auf einem fremden Stapel weiterlaufen ließ: dann beendet die Firmware ihn. Jetzt bleibt es der eigene Stapel, und der
  Wächter meldet einen Absturz auch ohne den Thread, ebenso einen von der Firmware beendeten. `hang.log` kommt auch, wenn noch kein Bild da war.
- Auffangnetz in `crash/step.c`: Zugriffe mit Bit 31 oder an ungeraden Adressen werden an der richtigen Stelle ausgeführt und im Log genannt
  („crash: corrected at …“). Jede solche Zeile ist ein Fehler, der im Code zu beheben ist; das Netz ist langsam. `make crash-test`: 63 Prüfungen, 0 falsch.
- **Bestätigt (26.12., Paket …0108):** Das Spiel läuft auf der PSP-3000: Vorspann mit 30 Bildern/s, Lagerfeuer (Raum 349) mit Figuren, Effekten und Ton. Die 4 MB aus Bereich 11
  sind nutzbar (3004 KB frei vor dem Spiel), der Ton kommt von der Media Engine, WLAN und Profil funktionieren im Spiel.
- `tools/psp_debug.py … "put OpenSpira.prx" restart` schickt eine neue Programmdatei über WLAN oder USB (geprüft per CRC, die alte wird `.old`); nur Dateien neben dem Programm und in
  `config/`. Über USB 4 MB in 5–8 s, seit der Monitor 48 Stücke zugleich unterwegs hat (vorher eines je 20 ms: 23 KB/s). Solange die PSP schreibt, knackt der Ton.
- **Bestätigt:** Debugging über USB (Windows richtet COM9 ohne Treiber ein, Verbindung kommt nach einem Neustart des Spiels von selbst wieder); 2 MB mehr Grafikspeicher
  (`sceGeEdramSetSize`, crash.prx): 1,6 MB für Texturen, der Rest für ein drittes Bild.
- **Behoben:** Nach etwa 90 s am Lagerfeuer 0,8 Bilder/s („no memory for a figure's model“): Der C-Heap hatte 512 KB, die Modelle brauchen dort 600. Jetzt 2 MB (dafür ein kleinerer
  Texturring), und ein Modell ohne Platz wird erst nach 30 Bildern wieder versucht. Auf der PSP bestätigt: über 2,5 Minuten am Lagerfeuer ohne Einbruch.
- **Behoben:** „OVERLAYS.BIN (jetzt `data/overlays.bin`) … does not belong to this EBOOT.PBP“ mitten im Spiel. Programm und Effektdatei gehören zu einem Bau; das wird jetzt beim Start geprüft, nicht erst beim
  ersten Effekt. Über USB dauert das Prüfen der 25 MB nach dem Senden länger als zehn Sekunden, der Monitor hielt die Verbindung für abgebrochen (die Datei kam trotzdem an);
  jetzt meldet sich die PSP dabei. **Beides neu und auf der PSP noch nicht gelaufen.**
- Tabellen in `gfx_mem.c` haben auf der PSP andere Kollisionen als im Emulator, weil die Adressen andere sind: eine Suche mit einem Platz je Eintrag war dort langsam, mit vier nicht.

### Messungen auf der PSP-3000, 333/166 MHz, 30 Bilder/s verlangt

| Stand | Raum 243, ms je Bild | Bilder/s |
|---|---|---|
| Paket …0115, WLAN | 68,4 | 14,6 |
| Texturen in den 2 MB mehr Grafikspeicher, USB | 59,8 | 16,7 |
| Texturdaten nur zu einem Achtel geprüft, Scratchpad der PSP, CPU und GE überlappt | 62,9 | 15,9 |
| dazu Spielcode mit `-Os` (20 % kleiner) | 59,8 | 16,7 |
| dazu Ton der Media Engine durch den Zwischenspeicher gelesen | 58,7 | 17,0 |
| dazu Übertragungen nur vorgemerkt, Blocknummern und Pixel erst bei Bedarf | 51,8 | 19,3 |
| dazu Prüftabelle der Texturen mit vier Plätzen je Eintrag | 50,1 | 19,9 |

| Stand | Lagerfeuer (349), ms je Bild | Bilder/s |
|---|---|---|
| Texturumbau, verdeckte Figuren ausgelassen (b033e2b4) | 70,8 | 14,1 |
| `-mno-memcpy`, kleine Vektorfunktionen ohne Schleifen (37175115) | 63,4 | 15,8 |

Vektorfunktionen des Spiels auf der VFPU (`game/vfpu/`, `DOKUMENTATION.md`, Abschnitt 3): begonnen, übersetzt, drei Bilder im Emulator richtig; **weder verglichen noch auf der PSP gemessen.**

Raum 243 beim Stand mit 58,7 ms: Die CPU allein braucht 45 ms, die GE allein 24; laufen beide zugleich, bremsen sie sich am gemeinsamen Speicher, und es werden 59 (zuletzt 37,8 und 22,7, zusammen 50,1). Die Überlappung bringt deshalb fast nichts,
solange die CPU so viel aus dem Speicher holt (60 % ihrer Zeit; je Bild 50.000 Befehls- und 56.000 Daten-Fehlzugriffe).

## Was läuft

| Teil | Stand |
|---|---|
| Launcher | Jeder Start: Speicherprüfung (Abschnitt unten). Erster Start: Speicherliste, Einrichtung in 7 Schritten (Spiel, Speicherart, Filme, Grafik, Ton, Tasten und System, Übersicht), danach direkt ins Spiel (START) oder in den Launcher (SELECT); später L beim Start halten: Launcher; dieselben Seiten im Spiel mit L + Start |
| Räume | 16–401 besucht, 307 gemessen: 260 unter 33 ms, 285 unter 40 ms Arbeit je Bild |
| Kämpfe | alle Kampfszenen 0–449, Gegner- und Party-Befehle, 8 Aeons, Overdrives aller 7 Figuren laufen (nur Emulator). Zeit je Bild zuletzt: 239 42,5 ms, 416 34,7 (vorher 65,7), 409 30,3 (63–72), 415 27,7 (62,9), 379 24,6 (55,5), 343 19,0 (55,4), 4 7,0 (57). Offen: Niederlage der übrigen Aeons, Yojimbo/Zanmato, Lulus Fury mit Nub, deutsche Disc. Szenen 684, 686–689 (Gegner 201, 203–206) halten mit der Meldung „CH Data Read Sync“ des Spiels an: Die Disc hat für diese Gegner nur leere Modelldateien, und kein Raum nennt die Szenen |
| Filme | Original (IPU) mit Ton, Zeit und Untertiteln; Film 0 ganz: 3950 Bilder, 8 zu spät. `make test-movies ISO=…`: alle 52 Filme der Disc, 68.354 Bilder, kein falscher Code |
| Ton | iopsound.prx: Musik, Effekte, Stimmen; Rechenteil auf der Media Engine, Rückfall Haupt-CPU |
| Spielstände | Speicherkarte (99 Plätze), Raw (500), PSP-Savedata (999); Debug-Option für Saves aller Regionen |
| Auto Frameskip | Standard an (Nutzer, 29.12.): greift erst unter 25 Bildern/s bei 30, unter 20 bei 25 (PAL); 60-s-Test bestanden, nach dem letzten Umbau der Taktung noch nicht wiederholt |
| Debugging (Memory Stick, WLAN, USB) | eingebaut, standardmäßig aus; schneidet alles mit, auch Absturz und Hänger. USB auf einer PSP bestätigt |

## Spieldaten: OpenSpira PSP Gamedata Prepare Tool (`ffxprep.exe`)

Quelle `ffxprep/`, Bau `dotnet publish ffxprep -c Release`, Fremdteile `ffxprep/THIRD_PARTY.md`. Das ISO und `FFX_Data.vbf` werden nur gelesen.

`gamedata/SCES-50490/` (je Disc ein Ordner):

| Datei | Inhalt |
|---|---|
| `INDEX.TXT` | welche Sektoren der Disc in welcher Datei liegen, Größen, Prüfsummen |
| `DATA_00.BIN`, `DATA_01.BIN` | 1,8 GB: am Anfang der ersten das Verzeichnis der Disc, ihr Programm und ihre Kennung, danach alle Spieldateien |
| `CDROM.MDG`, `CDROM.FID`, `SIZETBL.BIN`, `MODULESIZE.BIN` | die vier Dateitabellen des Spiels (128 KB, 130 Byte, 48 KB, 256 Byte): Startsektor jeder Datei, Dateigruppen, Größen. Namen aus dem Programm des Spiels |
| `MOVIE_00.BIN` … `MOVIE_02.BIN` | nur die Bilder der 52 Originalfilme (IPU), 2,5 GB |

- Höchstens 1 GB je Datei (Nutzer), Schnitt immer zwischen zwei Spieldateien; mit `PSP.BIN` und `INDEX.TXT` elf Dateien.
- Die vier Tabellen liegen neben `DATA_00.BIN` (Nutzer, 27.12.2026). Das Spiel liest jede beim Start einmal in den RAM; danach ist die Datei zu und wird nicht mehr gebraucht
  (UK und DE im Emulator im Log gesehen). Der RAM-Bedarf ist derselbe wie vorher. Über Spieldaten einer älteren Aufteilung schreibt `ffxprep.exe` `DATA_xx.BIN` neu und behält die
  Filme. Der Port liest jede Aufteilung, die eine `INDEX.TXT` hat; die älteste Form (`FFX.iso.000` …) liest er nicht mehr.
- „PSP memory check“ misst auf der PSP, wie lange ein Sprung in den großen Dateien dauert.
- Von den elf IRX-Modulen der PS2 sind nur `IOPSOUND.IRX` und `LIBSD.IRX` dabei (zusammen 165 KB), aus denen der Port zwei Tabellen des Tons liest; ausgeführt wird
  keines. Sie liegen in `DATA_00.BIN`.
- **`PSP.BIN`** (27.12.2026): Titelbild, Logos und Endbilder in 16:9 ohne Verzerrung. Die PS2 zeigt sie mit 4:3; gestreckt sahen sie auf der PSP zu breit aus. `ffxprep.exe` rechnet sie aus der
  ISO um (Häkchen „Adapt graphics for the PSP's wide screen“, `--no-psp-graphics`, Voreinstellung an): Logos mit weißen bzw. schwarzen Seiten, Titel ohne den PlayOnline-Hinweis und mit
  verlängertem Hintergrund wie in der PC-Fassung. Dazu die Seiten der Menüs, die ganze Bilder sind (Weltkarte, Hilfe, Monster-Arena), und die drei Tastenseiten der Hilfe
  mit einer PSP statt des PS2-Controllers: Texte aus der ISO in ihrer Sprache, Zeichnung vom Nutzer (`assets/controls.png`), Linien neu; L2/R2 heißen dort SELECT + L/R
  (`ffxprep/ControlPages.cs`, UK und DE). Eine Datei je Disc, 24 Einträge, 3,2 MB; sie ist nur offen, während ein Bild gelesen wird. Das Bild kommt an die Stelle des alten im Speicher:
  auf dem Titel gleich lange Bildzeit, kein zusätzlicher Speicher. Schalter im Launcher: GRAPHICS, „Use PSP adapted graphics“ (`psp_assets`, bis 0.1.9 „Use PSP optimized assets“). Fehlt die Datei, sagt das Programm es beim Start und zeigt
  die Bilder wie bisher; einmal `ffxprep.exe` mit der ISO genügt. Quellen: `ffxprep/PspBin.cs`, `src/psp_bin.c`, `game/src/game/port_pictures.c`, `port_pages.c`. Im Emulator geprüft (UK und DE), auf der PSP nicht.
- **`PSP_OPTIMIZED.BIN`** (31.12.2026): Figuren mit Texturen halber Kantenlänge, für wenig Speicher. Häkchen „Optimize assets for PSP (required for PSP-1000)“ mit zwei Stufen, `--optimize 1000|2000`:
  1000 = alle Texturen ab 256 × 64, 2000 = nur, wo der Abstand über 30 dB liegt. UK, Stufe 1000: 733 Texturen in 661 Dateien, im Speicher zusammen 111 statt 152 MB, Datei 102 MB, 4 s. `DATA_xx.BIN` bleibt
  unverändert; `disc.c` legt die Sektoren der Datei samt neuer `SIZETBL.BIN` über die der Disc. Schalter „Use PSP optimized assets“ (`psp_optimized`), wirkt ab dem nächsten Spielstart, an nur auf einer
  PSP-1000. Eine Figur bleibt mindestens so groß wie ihre gepackte Datei (das Spiel entpackt am Zielort). Quellen: `ffxprep/Figures.cs`, `Optimize.cs`, `src/disc.c`; `make test-disc`.
  Im Emulator geprüft: UK, ein Kampf in Besaid mit und ohne. Andere Discs und die PSP: nicht.
- **Szenentexturen halb so groß** (01.01.2027, `mem_half` in `gfx_mem.c`): Derselbe Schalter hält auch die Palettentexturen ab 64 × 64 von Karten, Effekten und Waffen nur halb so breit und hoch, umgerechnet beim
  Laden. Auf einer PSP-1000 oder mit einer `PSP_OPTIMIZED.BIN` der Stufe 1000. Menüs samt Sphärobrett (`port_in_menu`; seine Rahmen und Schriften waren sonst zerfressen) und ständig bewegte Texturen bleiben ganz. Texturspeicher im Emulator: Raum 65 2922 → 540 KB, Raum 85 3083 → 820,
  Raum 105 2042 → 694. Bild etwas weicher. Kein PSP-Texturformat hält dieselben Bilder verlustfrei kleiner: DXT1 hat zwar 4 Bit je Punkt, verliert aber Farben; 8 → 4 Bit ohne Verlust ging in einer Stichprobe
  bei 26 von 4268 Blöcken. Im Emulator mit und ohne verglichen: elf Räume, sechs Kämpfe, Sphärobrett, Valefors Beschwörung. Nicht geprüft: Weltkarte, andere Discs, die PSP.
- **Linien in Gesichtern und im Boden** (31.12.2026): Die verkleinerten Fassungen der Texturen (`gfx_small.h`) nahmen einen von vier Punkten. Bei Figuren kam so die Farbe zwischen den Teilen der Textur ins
  Gesicht, das an der Mitte endet; bei Karten passten Nachbarn an der Naht nicht zusammen. Jetzt bleibt diese Farbe draußen, die Teile wachsen um einen Punkt, der Rand einer Kartentextur ist das Mittel ihres
  echten Randes, und Figuren wiederholen ihre Textur nur, wenn sie es brauchen (`figure_wrap`). Alles beim Laden, nichts je Bild. Nachgestellt mit erzwungenen kleineren Stufen (`prof_bias`); auf der PSP offen.
- „Include the original PS2 movies“ aus: Die Originale bleiben weg, aber nur bei Filmen, deren HD-Datei da ist. Ohne sie belegt die
  Disc 1,8 GB, dazu 0,7 GB HD-Filme. **Bis die HD-Filme auf der PSP sicher laufen, die Originale behalten.**
- Warum große Dateien: Von 7338 Spieldateien sind 4300 höchstens 32 KB groß. Ein Raumwechsel und ein Kampf lesen 213-mal, davon 147-mal höchstens
  8 KB. Einzeln wäre jedes Mal eine Datei zu suchen und zu öffnen. Der Port öffnet die großen einmal beim Start (Prüfung dabei 0,2 s im
  Emulator) und liest jede Spieldatei in einem Zug in ihren Zielspeicher.
- **Größen**: Vor dem Start zeigt das Fenster (Befehlszeile: `--plan`) je Teil die Endgröße und das noch zu Schreibende, dazu den freien Platz jetzt
  und danach; noch nicht umgewandelte Filme sind geschätzt („~“). Jede Datei nennt beim Schreiben ihre Größe und den Rest. Zu wenig Platz: Abbruch
  vor dem ersten Byte.
- **Mehrere ISOs auf einmal** (Nutzer, 31.12.2026): „Browse...“ nimmt mehrere, ebenso das Ziehen auf das Fenster; Befehlszeile: `--iso` mehrmals. Vor dem ersten Byte werden alle geprüft
  (lesbar, keine Disc doppelt, Platz für alle zusammen), dann läuft eine nach der anderen; der Schritt nennt „Disc 2 of 3“. Gemeinsame Filme werden nur einmal gezählt, umgewandelt und
  verglichen. Scheitert eine Disc, endet der Lauf mit ihrem Namen; was fertig ist, bleibt, und Start macht dort weiter.
- **`preptool.json`** neben `ffxprep.exe` merkt sich Pfade, Häkchen, Kategorie und Bitraten des Fensters (`ffxprep/Settings.cs`), eine Kopie liegt in
  `%APPDATA%\OpenSpira PSP`: Eine neue Version in ihrem eigenen Ordner beginnt damit; es zählt die zuletzt geschriebene. Unlesbare Dateien bleiben als
  `preptool.unreadable.json` erhalten. Die Befehlszeile nutzt sie nicht.
- Am Ende meldet ein eigenes Fenster, dass alles kopiert ist (auch bei „Install latest OpenSpira only“) oder woran es lag; nach „Cancel“ kommt keines.
- **„Install latest OpenSpira only“** kopiert nur das Programm, ohne ISO: das neueste aus dem eigenen Ordner oder aus daneben entpackten
  `OpenSpira-PSP-…`. Befehlszeile: `--to` allein. Test des Fensters: `tests/ffxprep_window_test.ps1`.
- **Kategorie-Ordner** (Plugin [Game Categories Lite](https://github.com/wad11656/game-categories-lite)): Kategorie ist jeder Ordner in `PSP/GAME` mit
  Unterordnern und ohne eigenes `EBOOT.PBP`/`PARAM.PBP`/`PBOOT.PBP`; Namen bis 51 Byte. freiwillig, ohne Häkchen (`--category`) geht
  alles nach `PSP/GAME/OPENSPIRA`; ein vorhandenes OPENSPIRA in einer Kategorie findet ffxprep selbst. Der Port nimmt alles aus dem Ordner seines `EBOOT.PBP`; fehlt der Pfad beim Start, sucht `boot/boot.c` in
  `PSP/GAME` und den Kategorien. Geprüft in PPSSPP: Start, Spieldaten, PSP-Spielstand laden, Return to Launcher, Ordner mit Leerzeichen und Umlaut
  (`CATEGORY=… tools/ppsspp.py`). Offen: mit dem Plugin auf echter Hardware.
- `gamedata/movies/<Disc>.CAM` (bis 0.1.8 `MOVIES/`): Kameradaten der Filme 32, 46, 50, 70, 72 für Figuren über dem Film (fehlen in den MP4-Dateien).
- Prüfungen: `make test-disc ISO=… DATA=…`, `tests/gamedata_check.py` (jede Spieldatei gegen das ISO), `tests/ffxprep_test.py`.

## HD-Filme

- **Zwei Arten von Filmen** (Nutzer, 01.01.2027): die der Disc (IPU) und die des HD Remasters als MP4 oder PMF. PS2-Filme als MP4 (bis 0.1.11, `gamedata/movies/PS2`) gibt es nicht mehr: Der Port liest sie nicht, ffxprep
  wandelt keine um. Alte Dateien bleiben liegen; ffxprep nennt Ort und Größe, löschen kann man sie von Hand.
- **PMF als zweite Wahl** (Nutzer, 01.01.2027): In ffxprep wählt man unter „Movie format“ MP4 (H.264 + AAC, Voreinstellung) oder PMF (H.264 + ATRAC3plus, das Format der PSP-Spiele); Befehlszeile
  `--movie-format pmf`. Der Nutzer legt `at3tool.exe` und `msvcr71.dll` selbst in den Ordner `at3tool` neben `ffxprep.exe` oder direkt daneben; sie gehören nie ins Repo oder Paket.
  `ffxprep/Pmf.cs` schreibt Kopf (`PSMF0014`, Tabelle der Schlüsselbilder) und Programmstrom: Packs zu 2048 Byte, jedes Bild beginnt ein neues, der Ton liegt eine halbe Sekunde voraus. Deshalb rund ein
  Zehntel größer als MP4, das Bild ist gleich gut. Ton 64 bis 256 kbit/s (mehr passt nicht in ein Pack); Encoder und Decoder setzen 2416 Samples davor (gemessen), im Index steht das als Verzögerung.
  `src/movie_pmf.c` liest es, die Bild-Packs gehen unverändert in den Ringpuffer (auf allen Modellen, auch PSP-3000), der Ton über `sceAudiocodec` 0x1000. Wer das Format wechselt, wandelt neu um.
  Prüfung: `make test-pmf PMF=…` (gegen eine eigene Lesung, jeder Sprung), `tests/ffxprep_test.py … --at3tool <Ordner>` (Wechsel der Formate, beschädigte Dateien). Im Emulator mit 32 und 64 MB: Film 8 ganz
  (616 Bilder, keins zu spät oder fehlerhaft), Film 66 der Anfang (32 MB); der mitgeschnittene Ton liegt auf ein, zwei Samples so wie bei der MP4-Datei, auch nach vier Standbys mitten im Film (64 MB).
  Auf einer echten PSP ungeprüft.
- **Eine Datei für alle Discs**: `gamedata/movies/HD/SHARED` mit `index.txt`. PAL hat 25 Bilder/s, USA und International 30, die HD-Filme 30; der Port wählt das Bild nach der Zeit.
- Frühere Orte: 0.1.6 bis 0.1.8 `MOVIES/HD/<Kennung>`, davor `MOVIES/HD`. `ffxprep.exe` räumt sie bei jedem Start um, auch bei „Install latest OpenSpira only“ (`MovieIndex.Collect`): verschieben
  statt kopieren, Doppeltes nur einmal behalten, nichts neu umwandeln. Das Programm findet Filme auch noch an den alten Orten.
- Andere Bitraten gelten für alle Discs: Wer sie bei einer ändert, ersetzt die gemeinsamen Dateien.
- **Film 94** hat einen Index von 705 KB (`MOOV_BYTES`: 736 KB). Auf USA und International zählt der Port die Bilder mit 30 statt 25 in der Sekunde, damit die vier HD-Filme, die etwas länger sind als die der Disc,
  auch dort ganz laufen.
- **Auf der PSP-1000** (01.01.2027): Der Weg des Firmware-Players (MP4 direkt, `sceMpegGetAvcNalAu`) braucht 2,1 MB Arbeitsspeicher, die dort fehlen. Darum bekommt der Decoder die Bilder wie die Filme der PSP-Spiele
  (PMF: MPEG-Programmstrom über einen Ringpuffer, 128 + 210 KB); der Port packt sie beim Abspielen aus derselben MP4-Datei um, neu umwandeln muss niemand. Alles zusammen (Decoder, Index, Lesefenster) sind 1,35 MB am
  Ende des Filmbereichs des Spiels (bis 0x1F00000), davor liegen vier Bilder. Die geliehenen 4 MB bleiben beim Renderer. Zum Prüfen auf einer PSP-2000/3000: Zeile `smallmovies` in `config/debug.cfg`.
  Spielt der Decoder den Film nicht, kommt der der Disc.
- **HD-Filme auch für SLPS-25088** (30.12.2026): alle 52 mit den Filmen der International-Disc verglichen (mit dem früheren `tools/compare_movies.py`): Ton überall auf 0,0 ms gleich, Bilder im Takt; wo die Suche
  mehrere Stellen fand (langsame Szenen), die Bewegung von Bild zu Bild, bei 12, 50 und 72 Bilder von Hand. Genommen wird die Liste „us“ des Remasters mit den englischen Stimmen. Die USA-Disc hat in den
  sechs verglichenen Filmen (12, 14, 76, 78, 88, 92) Byte für Byte dieselben Daten. Für andere Discs nennt ffxprep keine HD-Größe mehr und nimmt keine Filme.
  Im Emulator mit International geprüft: Film 52 (890 Bilder, keins ausgelassen). Auf der PSP nicht.
- `src/movie_file.c` liest `gamedata/movies/HD/SHARED`, dann die alten Orte. GRAPHICS > Movies, `movies_SCES-50490=iso|hd`: „PS2 (disc)“, „HD Remaster“; ohne Einstellung (oder mit dem alten `ps2`) HD, wenn
  welche da sind. Fehlt der gewählte, kommt der andere; ist keiner da, fragt der Port nach. Ist eine HD-Datei beschädigt oder liefert der Decoder zwölfmal nichts, kommt der der Disc; das Log nennt den Grund.
- Das Spiel behält seine Filmschleife, bekommt aber Stücke ohne Bild und Ton (`game/src/game/movie/movie_port.c`): Bildnummern, Texte, Skripte und
  Kameras laufen wie beim Original. Ein eigener Thread liest voraus, der gehörte Ton gibt die Zeit, auch für die Wahl des Bildes bei 30 Bildern/s.
- `src/movie_avc.c`: Auf der PSP bekommt der Decoder der Firmware (`sceMpeg` aus `mpeg_vsh.prx`) jedes Bild so, wie es in der MP4-Datei steht. In PPSSPP
  fehlt dieser Weg, dort packt der Port die Bilder in einen Programmstrom, ebenso auf der PSP-1000. AAC über `sceAudiocodec`, dann 44,1 auf 48 kHz.
- Gehört die Media Engine gerade dem Klangmodul, startet `mefirm.prx` vorher die Firmware auf ihr neu; danach bekommt sie der Ton zurück (siehe „Media Engine“).
- Speicher auf der PSP-2000/3000: die 4 MB, die das System Programmen leiht (Decoder, Lesefenster, Index), dazu sechs Bilder im Filmbereich des Spiels.
- Bitrate 1500 kbit/s mit Spitzen bis 3000, Ton 192 (Vorgabe des Nutzers; Filme in PSP-Spielen haben meist um 1000 mit Spitzen bis 2000). In `ffxprep.exe`
  unter „Advanced settings...“ aus einer Liste oder frei einstellbar (Video 300–4000, Ton 64–320; `--kbit`, `--audio-kbit`); sind schon Filme da, gelten ohne eigene Wahl deren
  Werte. Verglichen mit nahezu verlustfreien Kopien in 480×272 (Filme 0, 2, 24, 72 aus beiden Quellen, Helligkeit): 1500 = 36–43 dB
  und SSIM 0,975–0,985, 2000 = 38–44 dB und 0,982–0,988, 2500 = 39–46 dB und 0,986–0,990. Von 1500 auf 2000 sind es 1,3–1,7 dB, die schlechtesten Bilder
  gewinnen am meisten; von 2000 auf 2500 nur noch 1,1–1,5 dB für ein Viertel mehr Platz und mehr Arbeit für den Decoder.
- Geprüft in PPSSPP: Film 2 aus beiden Sätzen ganz (280 und 336 Bilder, keins ausgelassen), Film 0, 46 und 72, Ton gegen FFmpeg: 0 Abtastwerte
  Versatz, 52–57 dB. Film 0 ganz aus beiden Sätzen (3958 und 4750 Bilder, keins zu spät), Film 46 mit Figuren davor aus allen drei Quellen, das Menü mitten im
  Film, viele nachgestellte Standbys. **Offen auf der PSP: der ganze Decoder-Weg, die Übergabe der Media Engine, Standby im Film.**
- **Behoben (28.12.), auf der PSP noch zu bestätigen:** Das Bild blieb nach einer Weile stehen, der Ton lief weiter (gemeldet für PS2 MP4 und HD MP4, nicht für IPU). Zwei
  Ursachen im Player, nachgestellt mit `make test-movie-file MP4=…` (der echte Player auf dem PC, mit eigener Uhr): 1. War ein Bild einmal zu spät, warfen Ton und Bild einander das
  Lesefenster weg; der Film wurde dreimal gelesen und holte nie mehr auf. 2. Gab der Decoder nach einem Bild nichts mehr, blieb es dabei bis zum Ende des Films. Jetzt bleibt im
  Fenster, was das Bild noch braucht, ein zu später Film springt zum nächsten Schlüsselbild, und ein stummer Decoder beginnt dort neu (höchstens etwa eine Sekunde). Welche
  der beiden Ursachen es auf der PSP war, sagt das Log („new beginnings“, „the decoder begins anew“); der Neubeginn selbst läuft nur auf der PSP, PPSSPP hat diesen Weg nicht.
- Beschädigte umgewandelte Filme (Daten in der Mitte, Kopf, halbe Länge): Der Port nennt den Grund im Log und zeigt den Film von der Disc.
  Höchste und niedrigste Bitrate (4000/320, 300/64) laufen im Emulator ohne ausgelassene Bilder.
- Deutsche Disc: Hauptmenü, Items, Kampfmenüs, Hilfetexte und Titelbild mit Umlauten angesehen, in Ordnung.
- Originalfilme rechnet die Haupt-CPU allein: bei 333 MHz im Emulator 15–23 ms je Bild (Filme 72 und 2), höchstens 45, bei 40 ms je Bild, kein Bild zu
  spät. Der Emulator zählt keine Wartezeiten auf den Speicher. Erst wenn die echte PSP damit zu langsam ist (`HARDWARE_TEST.md`, Punkt 8), lohnt es
  sich, IDCT und Farben auf die Media Engine zu legen; im Emulator läuft die Media Engine nicht, der Weg wäre dort nicht prüfbar.
- **Streifen in den Originalfilmen der PAL-Discs** (Nutzer, 01.01.2027: „im player code fehlt ein deinterlacer“): Die Filme wurden mit 30 Bildern/s gemacht und für 50 Hz in Halbbildern umgerechnet; von fünf
  Bildern haben drei gerade und ungerade Zeilen aus zwei Momenten. Der Decoder erkennt solche Bilder (`ipu_mixed` in `src/movie_ipu.c`), und die GE zeigt von ihnen nur die geraden Zeilen, dazwischen gemittelt
  (`draw_even_lines` in `src/gfx_ge.c`); ganze Bilder bleiben, wie sie waren. Am PC gemessen, je Film rund 50 Bilder: UK wie erwartet, USA keins gemischt und keins falsch erkannt. Kein zusätzlicher Speicher. Im Emulator an sechs
  Stellen von Film 2 angesehen: keine Streifen.
- Originalfilme mit Figuren davor (46, 72, Anfang von 32 und 70) brachen mit „no memory for a movie“ ab; die Lesepuffer sind jetzt kleiner.

## Menüs in 16:9, Schrift

Das Spiel zeichnet seine Oberfläche mit 512 × 416 Punkten für ein Bild von 4:3; auf 480 × 272 gestreckt wäre alles ein Drittel zu breit. Seit 27.12.2026 behalten Buchstaben, Symbole,
Porträts, Hände und Zahlen ihre Proportion (34/45 der Breite um einen festen Punkt), Rahmen, Balken und Linien reichen weiter über das ganze Bild (`game/src/game/port_wide.c`,
`game/patches_wide.py`). Ein Rand kommt immer auf denselben gerundeten Pixel, damit nichts reißt und kein Symbol die Spalte neben sich liest.
- **Schrift** (`src/text.c`): Jeder Buchstabe der Disc wird einmal in PSP-Pixeln angelegt, mit so viel Farbe je Pixel, wie er bedeckt (5 Stufen, 24 × 3 Punkte auf 17 × 2). Vorher wurden ganze
  Spalten zusammengelegt; das zerhackte S und C und machte aus f fast ein F. Gleich viel Speicher.
- Angesehen (UK): Launcher, alle elf Zeilen des Hauptmenüs, Laden, Name, Speichern, Kampf mit Zielwahl, Zahlen, Tausch, die Overdrive-Fenster aller sieben Figuren, Siegposen, Sphärobrett,
  Weltkarte, Hilfe, Arena, Tutorials, Luftschiffkarte, Reisekarte 139, Blitzball (Menü und Spiel), Vorspanntext. Deutsch: Hauptmenü, Optionen, Umbau, Umlaute. Nicht angesehen: Sensor,
  Yojimbos Bezahlfenster, Game over, Pause, Al-Bhed-Seite, Luftschiff und Blitzball auf Deutsch.
- **Bildschirme ohne Kamera** (Luftschiffkarte, 15 Reisekarten, Blitzball-Menü, Grafiken aus Raumskripten, Abspanntext) skaliert der Port beim Zeichnen; umgewandelte Dateien brauchen sie nicht.
- **Texte**: Lulus Overdrive und die Hilfe nennen den Stick der PSP oder X statt des rechten Analog-Sticks.
- **Behoben**: fehlendes Stück Himmel nach einem Film (das Bild der Untertitel lag über Texturen des Raums); Yunas gezackte Ärmel und Haare (vereinfachte Figuren bei zu geringer Entfernung).
- **Debug-Texte**: eigene Zeichen aus DejaVu Sans Mono statt der zwei Schriften der Disc.

## Große Texturen (gemessen 27.12.2026)

Frage: Muss `ffxprep.exe` große 3D-Texturen verkleinern (`PSPTEXTURES.BIN`)? Nein:
- Alle 295 Raum- und Kampfkarten der UK-Disc haben zusammen 14.243 Texturen; **keine ist größer als 256 × 256**, 4149 haben genau diese Größe. Die größte Karte braucht 4,5 MB, wenn alles gesehen
  wird, die mittlere 1,3 MB; der Texturring hat 7–16 MB. Sie sind kein Absturzrisiko.
- Größere (bis 512 × 448, in Raum 49 einmal 512 × 512) kamen beim Mitschreiben in 14 von 28 Räumen vor, nach ihrem Platz im GS-Speicher (ab 0x3C00) wohl 2D-Bilder und Effektbögen.
  Sie kosten meist einmal 3,5–5,9 ms; in Raum 243 entstanden zwei Größen je 15-mal in etwa zwei Sekunden. Die übrigen Räume sind so nicht erfasst, die PSP auch nicht.
- **Entschieden (Nutzer, 27.12.2026):** keine `PSPTEXTURES.BIN`, solange große Texturen auf der PSP nicht zum Problem werden.
- Halb so große Texturen bringen nichts: Warten auf die GE in sieben Räumen (83, 225, 159, 104, 255, 54, 243) mit und ohne Halbierung auf 0,7 ms gleich. In der Ferne nimmt der Port schon die
  kleineren Stufen, die er selbst anlegt.
- Teuer war das Auspacken der Texturen, die das Spiel in den oberen Bits anderer versteckt (T8H, T4HL, T4HH). Es geht jetzt wortweise: Raum 191 20,1 → 4,1 ms je Bild.

## Einstellungen, Tasten, Booster

`src/options.c` ist die gemeinsame Liste aller Einstellungen (Name, Zeile in `config/settings.ini`, Wirkung), `src/launcher.c` ordnet sie in Seiten:
GAME, GRAPHICS, SOUND, BOOST, DEBUG, umgeschaltet mit L und R, nur im Launcher dazu TOOLS, nur im Spiel CHEATS und UNLOCK. Namen, Reihenfolge und Verhalten des Menüs im Spiel sind die der Ports für PS2 und Xbox (`play_…` in `options.c`), der Launcher behält seine. Die Einrichtung beim ersten Start nutzt dieselben Zeilen.

| Tasten | |
|---|---|
| L halten, Start | „Advanced Config“, immer (Nutzer, 27.12.) |
| L halten, Select | wo der Spieler läuft: die Auswahl der Speicherkugel mit ihren Tönen (Laden, Speichern, Abbrechen), immer (Nutzer, 30.12.; `game/src/game/port_sphere.c`). „Laden“ steht auch an den Kugeln selbst über „Speichern“ |
| Start in Szene oder Film | unten rechts „(Hold △ to skip)“; Dreieck zwei Sekunden halten überspringt: schwarz, stumm, sechsfach, bis zur Steuerung, einer Auswahl oder einem Kampf; Start bricht ab (Nutzer, 30.12.; `port_skip.c`) |
| L halten, Oben + Dreieck | freie Kamera an und aus, wenn DEBUG > „Free Camera“ an ist |
| Select halten, Start | „Advanced Config“, nur mit „Hotkeys“ |
| L + R + Select, in beliebiger Reihenfolge | nur mit „Hotkeys“: Screenshot: `PICTURE/OPENSPIRA/screen_TT-MM-HH-MM-SS.png` auf dem Memory Stick (im XMB unter Foto), 480 x 272, wie auf dem Bildschirm (`src/shot.c`) |

Screenshots gehen im Feld, im Kampf, in Menüs und Filmen, nicht in den Systemfenstern der PSP und im Menü des Ports. Der Port kopiert das Bild und schreibt es nebenher; dafür braucht er kurz
383 KB freien Speicher. L + Select wartet deshalb eine Zehntelsekunde auf die dritte Taste. L allein öffnet im Kampf den Wechsel: Dort Select zuerst halten.
Geprüft im Emulator (28.12.2026): alle drei Reihenfolgen, Datei und Name. Auf der PSP noch nicht.

**GE-Framedump** (DEBUG > „Save GE framedump L1+R1+START“, Standard Off, unabhängig von „Hotkeys“; `src/ge_dump.c`): L + R + Start in beliebiger Reihenfolge schreibt ein
ganzes Bild nach `logs/frame_TT-MM-HH-MM-SS.dump`, 24 bis 29 MB. Darin: alle Befehlslisten des GE mit ihren Vertices, Texturen, Paletten und den PS2-Registern dahinter, Grafikspeicher
und Tiefe vor, zwischen und nach den Listen, Register und Matrizen des GE, Speicher des Spiels, GS-Speicher, Texturtabellen, VU1, Einstellungen, Ort, Threads und Log. Das Spiel steht solange; Ton und Film
auch. Er meldet selbst, wo der Cache der CPU und der Speicher auseinandergehen, wo eine Liste an unerlaubte Adressen zeigt und wo der GE andere Register hat, als der Port glaubt.
Braucht kurz 165 KB freien Speicher. Nicht im Menü des Ports und in den Systemfenstern der PSP. Bei „On“ wartet Start nach L oder R eine Zehntelsekunde auf die dritte Taste.
Am PC: `py -3 tools/ge_dump.py <Datei>` macht daraus Bilder, Texturen, eine Liste aller Zeichnungen und `frame.ppdmp` für den GE-Debugger von PPSSPP. **Enthält Spieldaten: nicht weitergeben.**
Geprüft im Emulator (29.12.2026): Feld, Kampfbeginn, Kampf, Film, Lademenü; die Wiedergabe von `frame.ppdmp` ist mit dem Bildschirm pixelgleich; L + Start öffnet weiter das Menü.
Nicht geprüft: auf der PSP (Dauer, Cache-Meldungen).

Select zuerst gehalten bleibt L2/R2. Soft Reset (Menü, GAME) führt zum Squaresoft-Bild: das Zurücksetzen des Originals mit geleerten Skriptvariablen;
geht es zehn Sekunden lang nicht (Blitzball), startet das Programm neu. Booster nach dem HD Remaster: Tempo 2x/4x (der Zeitraffer der Entwickler,
nicht in Filmen), Supercharge, Zufallskämpfe aus/doppelt, Auto-Battle (Berserk-Befehl), Karte aus. Lautstärken
rechnet das Klangmodul (100 % ist bitgleich mit vorher). DEBUG: Bildrate, Einzelheiten oder dazu „Perfmon“ im Bild, Zeitmessung, nur Originalfilme, Debugging im
laufenden Spiel (belegt 0,6 MB, wird beim Ausschalten frei). Spielt ein Film weder umgewandelt noch von der Disc, fragt das Menü: Retry oder Launcher.

Geprüft in PPSSPP: jede Seite, jede Taste, Laden mit Sprung in den Raum des Spielstands, Speichern über die Kugel, Reset, beide Arten des
Überspringens, Auto-Battle und Supercharge in bsil05/0, WLAN mit Verbindung, L beim Start, fehlender Film. Nicht geprüft: Reset im Kampf und beim
Blitzball, Luftschiff und Blitzball der Kugel, Zufallskämpfe aus/doppelt, 4x.

**Cheats** (Seite CHEATS im Menü beim Spielen, `game/src/game/port_cheats.c`): die der Windows-Fassung, alle aus, solange man sie nicht einschaltet. 14 Schalter
(`cheat_…` in `config/settings.ini`): Gruppe unverwundbar, immer 9999, keine MP-Kosten, Ekstase voll, Erstschlag, dreifache AP, AP für alle, doppelte Gil, seltene Beute beim Stehlen, Items
und Ausrüstung fallen immer, Fang zählt zehnfach, Items unbegrenzt, Umbau für ein Viertel. Zwölf Zeilen wirken einmal: Kampf gewinnen (mit der nächsten Aktion), alles heilen, höchste
HP/MP, höchste Werte, 99 Sphäroid-Level, alle Fähigkeiten, alle Ekstase-Arten, alle Bestias, alle Items, alle Ausrüstung (20 Plätze bleiben frei), alle Al-Bhed-Lexika, Gil. Nicht
übernommen: „zwei Sphären tragen“. Geprüft (UK): jede einmalige Zeile außer Gil; im Kampf bsil05:1 unverwundbar, 9999, Kampf gewinnen, AP für alle, dreifache AP, doppelte Gil, Erstschlag, Items unbegrenzt (Kampf), Items und
Ausrüstung. Nicht geprüft: Stehlen, Fang, Umbau für ein Viertel, Items unbegrenzt beim Sphärobrett.

**Hauptmenü, Seite Config** (`game/src/game/port_config.c`): „Vibration“ ist weg, die PSP hat keine. Dazu Lautstärke von Musik, Effekten, Stimmen und Filmen, Autospeichern, Tastenkürzel,
Spieltempo, Volle Kraft, Zufallskämpfe, Auto-Kampf, englisch und deutsch, mit Bildlauf. Ganz unten „Erweiterte Einstellungen“: öffnet das Menü des Ports. Es sind dieselben Einstellungen wie im Menü des Ports; beim Verlassen werden sie gespeichert.
Erste Zeile „Fensterfarbe“, siehe unten.
Davor „Standardwerte“ (zweimal X): setzt nur die Einstellungen dieser Seite zurück. Eine eigene Zeile „Default settings“ im Menü beim Spielen (GAME) setzt alles auf den Seiten dieses
Menüs zurück, also auch Grafik, Cheats und Debugging; Speicherart und Spielstände bleiben. Tastenkürzel sind danach aus, L + Start geht immer. Geprüft: UK und DE.

**Fensterfarbe** (`game/src/game/port_colors.c`), nachgebaut nach der Windows-Fassung (dort `docs/WINDOW_COLOR.md`): vier Farben, eine je Ecke, für den Hintergrund der Menüs, die Meldungs-
und Auswahlfenster, das Fenster der Namenseingabe und die Befehlslisten im Kampf. Links/Rechts schaltet sie in der Zeile ein und aus, X öffnet den Editor mit Ecken, Rot/Grün/Blau und
Übernehmen, Abbrechen, FFX, FF7, XMAS. Aus (Voreinstellung) zeichnet das Spiel wie immer. Hilfe, Zeilenplatten und Statusfenster im Kampf behalten ihre Farben. Gespeichert in
`config/settings.ini` (`window_colors`), nicht im Spielstand; „Standardwerte“ setzt sie zurück. Kosten: 7 KB, keine Textur, kein weiterer Zeichenaufruf: Die Farben kommen in die Ecken der Fenster, die
das Spiel ohnehin zeichnet. Eine Abweichung: Auch die Bestätigungsfenster der Läden sind gefärbt (die Windows-Fassung lässt das des Itemladens aus, ihre Beschreibung nennt es).
Im Emulator gesehen: Config und Editor (UK und DE), alle drei Vorgaben, Neustart mit gespeicherten Farben, Hauptmenü, Items, Status, Speichern, Namenseingabe, Auswahlfenster im
Gespräch (auch ausgeschaltet), Befehlslisten im Kampf. Nicht gesehen: Läden, Waffenumbau, Gil-Eingabe im Kampf.

**Menü beim Spielen** („Advanced Config“, L + Start oder die Zeile auf der Seite Config, `src/launcher_ffx.h`, `src/look.c`, `game/src/game/port_menu.c`): sieht aus wie die Seite Config
des Spiels und verhält sich wie sie; die Zeilen und Seiten sind die des Ports. Hintergrund, Platten, Fenster, Hand, Pinselstrich, Schrift, Maße und Farben kommen zur Laufzeit aus den Daten der Disc
(das Blatt des Menüs liegt schon im Speicher des Spiels), im Port steckt keine Grafik. Eingestellte Fensterfarben gelten auch hier: Hintergrund und Fragefenster. Die Musik läuft weiter, Cursor und
Zurück klicken mit den Tönen des Spiels. Lange Hilfetexte laufen in Teilen durch, alle drei Sekunden der nächste. Launcher > GAME > „Advanced Settings Style“: FFX (Standard) oder SIMPLE, das
bisherige Menü; ist das Blatt der Disc nicht brauchbar, kommt von selbst das einfache. Beide füllen immer den ganzen Bildschirm.

**Gleich in den Ports für PS2, PSP und Xbox** (Nutzer, 30.12.): Seiten GAME, GRAPHICS, SOUND, BOOST, CHEATS, UNLOCK, DEBUG. Kreuz = nächster Wert oder Aktion, Kreis oder Start = zurück, L und R = Seite.
„Default Settings“ steht auf jeder Seite unten und setzt nur sie zurück, „Soft Reset“ direkt darüber auf GAME. CHEATS und UNLOCK haben einen gemeinsamen Hauptschalter; einmalige Aktionen fragen
vorher und geschehen, sobald das Menü zu ist („Waiting“). Was gerade nicht geht, ist grau und sagt warum. Die Seite Config des Spiels hat unten „Window Color“, „Advanced Config“ und „Restore Defaults“.
Nur die PSP hat Autosave, Text Prompts, Hotkeys, Helligkeit und die Einstellungen ihrer Grafik.
In PPSSPP gesehen (31.12.2026, UK): alle Seiten, Speichern und Laden mit L + Select, der ganze Anfang des Spiels und Film 2 übersprungen, Soft Reset, die ersten zehn Aktionen von UNLOCK,
im Kampf One-Hit Kills, 9999 Damage, Overdrive, Regen, AP und AP für alle, die freie Kamera, der Launcher (unverändert). Für 0.1.7 dazu: Anfangsszene (Raum 132)
mit Dreieck übersprungen (UK; dort nur den Beginn gesehen, nicht das Ende), DE: Menü, L + Select, Laden, International: L + Select und Speichern. „Laden“ fehlte auf der deutschen Disc,
weil nur „Save“ und das japanische Wort erkannt wurden (`with_load` in `port_sphere.c`). Der Emulator läuft in Szenen etwa halb so schnell: Dreieck dort acht Sekunden halten.
**Nicht geprüft:** die übrigen Cheats einzeln, USA, alles auf der PSP.

**Helligkeit, Kontrast, Gamma** (nur im Menü beim Spielen, GRAPHICS, 0–200 %, 100 % = wie das Spiel, dann ohne Kosten): Beim Verstellen verschwindet das Menü; zu sehen ist das Spielbild vom
Öffnen des Menüs, eingefroren, mit dem Regler. Zwei Sekunden nach dem letzten Schritt oder mit jeder anderen Taste kommt das Menü wieder. Gerechnet wird vom GE am fertigen Bild (`tune()` in `src/gfx_ge.c`).

**Launcher:** Dreieck, zweimal, setzt alle Einstellungen zurück, auch Cheats und Speicherart; Spielstände und Karten bleiben. Steht in einer älteren `settings.ini` „Auto Frameskip“ auf aus, bleibt es
aus, bis man es einschaltet oder zurücksetzt.

Geprüft im Emulator (29.12.2026): FFX- und SIMPLE-Menü mit L + Start und aus der Seite Config, alle Seiten, Bildlauf, Fragefenster, Fensterfarben (FF7), Regler mit Vorschau in beiden Menüs, Feld und
Kampf mit veränderter Helligkeit (kein Aufschaukeln), Assistent mit SELECT, Launcher mit Dreieck; UK, dazu das Menü auf DE und International. Nicht geprüft: USA, Töne und Musik im Menü (der
Emulator läuft stumm), Kosten der Regler und alles davon auf der PSP.

**Freie Kamera** (`src/freecam.c`, `freecam/`), wie in der Windows-Fassung: Sie beginnt an der gezeigten Kamera, das Spiel läuft weiter, bekommt aber keine Tasten; danach ist seine eigene Kamera
wieder da. Nub = fliegen, Dreieck/X = hoch/runter schauen, Viereck/O = links/rechts schauen, R/L = steigen/sinken, Steuerkreuz hoch/runter = Tempo in Stufen von 1,5. Im Feld, in Szenen und
Kämpfen, nicht in Menüs und Filmen. `modules/freecam.prx` (2,3 KB) ist nur im Speicher, solange sie an ist. Geprüft im Emulator: Räume 69 und 42, Kampf bsil05:1, UK und DE. Laden und
Entladen auf der PSP noch nicht.

## Dialoge der Firmware

- **Text Prompts** (`text_prompts=game|psp`): Bei „PSP VSH OSK“ öffnet jedes Namensfenster (Tidus, Bestia, Umbenennen im Itemmenü, Passwort des
  Luftschiffs) die Bildschirmtastatur der PSP, mit dem bisherigen Namen vorbelegt. Höchstlänge und erlaubte Zeichen kommen aus dem Fenster des
  Spiels (8, Passwort 10); mit anderen Zeichen oder leer kommt die Tastatur mit dem bereinigten Text wieder. Abbrechen = das Spiel fragt, ob der
  Name so bleiben soll.
- **Autosave** (`autosave=on|off`, nur bei `save_mode=psp`, Voreinstellung an; Launcher und Menü, Seite GAME): alle 5 Minuten, sobald der Spieler
  eine Sekunde lang steuert und das Hauptmenü öffnen darf (nicht in Ereignis, Film, Kampf, Fenster, Minispiel), und nach jedem Kampf mit einem
  Boss. Boss = das Spiel zeigt ihn in der Zugliste als „BOSS“ (Monsterwert `iconType` 0x15 oder 0x16). Eigener Ordner `OPSP00001SCES504xx000`,
  der nur in den Listen zum Laden steht (ganz vorn). Er wird neben dem Spiel geschrieben; reißt der Strom ab, bleibt der alte oder der neue
  (`tests/test_mc.py --part lists`, 144 Schnitte). `DATA.BIN` für die Liste der PSP selbst entsteht erst, wenn das nächste Mal eine Liste im Spiel
  aufgeht. Geprüft im Emulator: Räume 243 und 69, Laden, Kampf klyt01:0 (Boss) und bsil05:3 (keiner). Auf der PSP noch nicht.
- **Texte zur Memory Card**: Speicher- und Lademenü, Startbildschirm und Al-Bhed-Sammelsphären nennen PSP und Memory Stick statt PlayStation 2
  und Memory Card (`game/src/game/port_words.c`, beim Holen des Textes ersetzt; die Disc und die Spielstände bleiben, wie sie sind). Beide Discs,
  Deutsch und Englisch: `tests/words_test.py <ISO>` gibt alle 35 (UK) und 53 (DE) Texte vorher und nachher aus. Im Emulator angesehen: Auswahl des
  Steckplatzes, Liste, Warnung beim Speichern, Startbildschirm, deutsche Liste. "Memory card" im Launcher meint weiter die Kartendatei.
- **Save mode PSP saves** (`save_mode=psp`): Laden und Speichern mit den Listen der PSP (`src/savedata.c`). Jeder Ordner hat die Datei des
  Spiels, byte-gleich mit der auf der Memory Card, und `DATA.BIN`, die verschlüsselte Kopie des Systems. Es zählt die Datei des Spiels; wer eine
  von Hand hineinlegt, bekommt `DATA.BIN` und `PARAM.SFO` beim nächsten Öffnen der Liste. Ein Schnitt zwischen beiden wird erkannt.
  `PARAM.SFO` nennt, was das Spiel selbst zu einem Spielstand notiert (`port_save_text`): Platz, Ort und Spielzeit im Titel, Ort, Zeit, Gil und
  Gruppe darunter. `ICON0.PNG` (144×80, `src/picture.c`) zeigt die Szene beim Speichern: Karte, Figuren und Effekte, aufgenommen im Schritt vor
  dem Speichermenü, bevor das Spiel Blenden, Minikarte und Fenster darüberzeichnet (`gfx_scene` vor `Sg_DrawFilter`). Die Spieldatei bleibt
  byte-gleich. Hineinkopierte Spielstände behalten ihr Bild, ohne Bild bekommen sie das Programmsymbol.
- Das Spiel läuft dahinter weiter, mit Musik (`src/dialog.c`). In PPSSPP geprüft; auf der PSP offen: Speicher der Dialoge (4 MB des Systems,
  vom Port nicht benutzt), Reihenfolge der Threads, ihr Bild über dem des Spiels.

## Memory Cards

Nur im Modus „Memory card“ zeigt der Launcher (Seite GAME, auch in der Einrichtung) „Memory card 1“, „Memory card 2“ und „New memory card“:
- **New memory card** legt in `memorycards/` eine formatierte Karte mit 8 MB an, unter der ersten freien Nummer (`Mcd001.ps2` …). Sie kommt in Slot 1, wenn dort
  keine Karte ist, sonst in Slot 2. Vorhandene Dateien werden nie überschrieben.
- Fehlt die Karte in Slot 1, legt das Spiel sie beim ersten Zugriff an, gleich formatiert, ohne zu fragen. Eine vorhandene unformatierte Karte formatiert weiterhin
  nur das Spiel selbst, nach seiner Frage.
- Links/Rechts wechselt unter den Karten in `memorycards/`; Slot 2 kann leer sein (`card2=none`). Dieselbe Karte in beiden Slots gibt es nicht.
- Geprüft (`tests/test_mc.py --part new`): Abbruch an jeder Schreibstelle, die andere Karte bleibt Byte für Byte gleich; gleicher Inhalt wie eine vom Spiel formatierte.

## Seite TOOLS: Saves umwandeln und verwalten (29.12.2026)

Nur im Launcher (`src/tools.h`, Kartenseite `src/mc_tools.h`), unabhängig vom eingestellten Speichermodus und von den Karten in den Slots:
- **Memory card**: die Karte aus `memorycards/`, mit der die Zeilen darunter arbeiten. **New memory card** legt eine an, ohne die Slots zu ändern.
- **Import PSP save**: Die Liste der PSP öffnet sich, der gewählte Save (auch der Autosave) wird auf die Karte kopiert. Er behält seine Nummer, wenn sie dort frei ist, sonst
  bekommt er die niedrigste freie. Ordner, `icon.sys` und Symbol entstehen wie vom Spiel geschrieben; Symbol und Farben kommen beim Import von der Disc des Nutzers.
- **Manage saves**: alle Saves der Karte, auch die anderer Spiele. X öffnet: **Copy to another card** (überschreibt nie; ein FFX-Save bekommt bei belegter Nummer die nächste
  freie), **Delete** (mit Rückfrage), **Export as PSP save** (nur FFX; die Speicherliste der PSP öffnet sich mit „New save“ unter dem Cursor).
- Jede Änderung einer Karte ist ein Commit des Journals: Sie gilt ganz oder gar nicht. Deshalb sind Saves über etwa 240 KB vom Kopieren ausgenommen (auf der Testkarte Jak and Daxter und Gran Turismo 4).
- Export von Saves anderer Regionen als PAL nur mit „Saves of all regions“ (DEBUG); sie werden dann Saves der eingelegten Disc.

Geprüft: `tests/test_mc.py --part tools` (Import, Export, Kopieren, Löschen, volle Karte, versteckte Dateien; Stromausfall an 2870 Stellen, die Karte ist danach die alte oder die neue) und
`--part real --card <Kopie einer Karte>` (28 von 30 Ordnern mehrerer Spiele kopiert, bytegleich mit Zeiten und Attributen, und gelöscht; zwei sind zu groß). In PPSSPP mit beiden Discs: Export, Import, Kopieren, Löschen;
Symbol bytegleich mit einer echten Karte, das Spiel zeigt importierte Saves in seiner Ladeliste. **Offen:** auf der echten PSP, der Browser einer PS2.

## Spielstände aller Regionen

Alle Ausgaben des Spiels schreiben denselben Aufbau (25.848 Byte, gleiche Prüfsummen); verglichen an 108 International-Saves und je einem aus USA,
Asien, Korea und den PAL-Ländern. Mit „Saves of all regions“ (Seite DEBUG, `all_regions=on`, Standard aus) stehen sie in den Listen zum **Laden**:

- **Raw:** `saves/<Kennung>/`, z. B. `saves/SLPS-25088/BISLPS-25088FF090600`, als Datei oder in einem gleichnamigen Ordner, auch `ffx_NNN`. Die
  Struktur ist die der C#-Version. Für die eigene Disc gelten beide Namen auch ohne die Option.
- **Memory Card:** Saves der anderen Kennungen auf der Karte bekommen die Zeilen, die die eigenen frei lassen. **PSP:** die der anderen PAL-Disc.
- Eigene Saves behalten ihren Platz. Die Listen zum Speichern zeigen nur sie, die Spieldatei einer anderen Region wird nie geändert oder gelöscht.
- `port_save_adapt` löscht beim Laden die Bits für das Englisch der International-Version und für Hiragana (die PAL-Discs haben dafür keine Texte; auf der
  International-Disc bekommt das Save die eingestellte Sprache)
  und ersetzt japanische und koreanische Namen durch die der Disc. FFX-2-Saves werden ausgelassen.
- Eine Liste liest je Save nur die ersten 64 Byte. Etwa 100 Byte je Zeile sind belegt, solange sie offen ist, danach nichts.

Geprüft: `tests/test_mc.py` (alle fünf Teile, mit `--regions` eine Karte mit 19 Saves aller Regionen); in PPSSPP 22 International-Saves bis Story 360
in ihren Raum geladen, danach gespeichert. **Offen:** die übrigen Saves, Kampf, Menü und Sphärobrett damit (der Nutzer prüft das selbst). Werkzeug:
`tools/psp_tour.py <PPSSPP> <Ausgabe> saves 0 107`.
- **Behoben (27.12.2026):** Bei einem Spielstand mit fremden Schriftzeichen hieß die ganze Gruppe „Tidus“. Die Namen kommen jetzt aus der Datei für ein neues Spiel (`port_save_adapt`).

## Release

`py -3 tools/package.py "<Ordner>" --ffmpeg <ffmpeg-9.1-essentials_build.zip>` baut das PSP-Programm (WSL, eigener Bauordner `~/osp/release`) und
`ffxprep.exe` aus dem ausgecheckten Commit und legt `OpenSpira-PSP-<Version>-<Bau>/` samt ZIP und SHA-256 an: `ffxprep.exe`, `OPENSPIRA/` (Programm mit
`VERSION.TXT`), `README.txt` (Vorlage `release/README.txt`), FFmpeg, `licenses/`, `debug/symbols.txt`. Uncommittete Änderungen lehnt es ab.
Das Werkzeug gehört zu jedem Release: Es kopiert das Programm aus `OPENSPIRA/` bei jedem Lauf mit auf den Memory Stick (auch ohne ISO, als
Update), prüft jede Datei per SHA-256, entfernt Dateien der Vorversion und lässt eine neuere Version, Einstellungen und Spielstände stehen.

**Tabellen des Tons:** Bis 27.12.2026 lagen in `iopsound/player/core/tables.h` Tabellen aus zwei Modulen einer FFX-2-Disc. Die Datei gibt es nicht mehr, und keiner ihrer
Werte ohne Formel liegt noch im Quellcode oder in `iopsound.prx`:
- Sinus, Tonhöhen, Tonleitern und Panorama berechnet `tools/sound_tables.py` beim Bauen, Byte für Byte gleich mit denen der Disc (geprüft per CRC-32, sonst bricht der Bau ab).
- Die Hallarten (`LIBSD.IRX`, 9 × 64 Byte) und die Zufallszahlen des Klangtreibers (`IOPSOUND.IRX`, 256 Byte) haben keine Formel. `snd.c` liest sie beim Start von der Disc
  des Spielers, `iopsound/irx.h` findet sie an ihrer Form. Beide Module sind auf SCES-50490, SCES-50492 und SLPS-25088 gleich; auch in den anderen geprüften Fassungen (NTSC
  Alpha, FFX-2) findet sie die Suche.
- Fehlt ein Modul oder ist es unbekannt, stehen Grund und Abhilfe 15 Sekunden lang über dem Bild und im Log. Der Ton läuft weiter: ohne `LIBSD.IRX` ohne Hall, ohne
  `IOPSOUND.IRX` mit anderem Zufall in einem Teil der Effekte.
- Geprüft auf dem PC gegen den Stand davor: 103 Musikstücke zu 60 s, Effekte 0–1100 zu 3 s, Stimmen und Filmton, für beide PAL-Discs ohne einen abweichenden Abtastwert
  (`iopsound/test/build.sh`). Im Emulator kostet das Lesen beim Start 16 ms, bei nachgetragenen Dateien 36 ms. Vor dem Spiel sind 58 KB mehr frei als vorher, weil der Ring des
  Halls nur noch so groß ist, wie die Hallarten ihn brauchen. Auf der PSP nicht gemessen.

Wie ein Paket geprüft wird: `HARDWARE_TEST.md` und die Prüfungen in `DOKUMENTATION.md`. Bisher ist kein Paket vom 27.12.2026 auf einer echten PSP gelaufen.

## Vollständigkeit gegen den Decomp (Stand 5a762c0d, 26.12.2026; seit 29.12.2026 gilt f9ac12d1, siehe unten)

Abgleich vom 27.12.2026 mit `origin/main`: Gegenüber 077cede1 haben sich nur README, Code-Tour und Codemap geändert; die 4702 vorbereiteten Quelldateien
sind Byte für Byte gleich. Zwischen der ersten Revision des Ports (64e72ee5) und 077cede1 änderten sich im Spielcode (`src/game`) nur Namen, Typen und Kommentare.
`Ch_MotionApply`, `Ch_MotionCalcHokan`, `Ch_AnimCopy2`, `SG_StepChannels`, `SG_RewindChannels` und `Ch_MotionRemappingFcurve` meldet `check_complete.sh`
als fehlend, weil `game/src/game/chr/port_motion.c` sie in einem Durchgang zusammenfasst. Offene Pull Requests des Decomps sind nicht berücksichtigt.

- `tools/check_complete.sh`: alle 10.961 Funktionen des Spiels sind übersetzt oder durch den Port ersetzt, dazu alle 584 Programme der Kampfeffekte.
  Eine Funktion hat der Decomp selbst nicht als C: der erste Schritt des Flammenwerfers (Datei 9357, 0x01B00558); sie steht in `game/patches.py`.
- Blitzball, Minispiele, Prüfungen und Luftschiff sind Raumskripte von der Disc; dafür gibt es im Decomp keinen eigenen C-Code.
- Nur teilweise: im Klangmodul die Hallarten 7/8 (Delay) und AC-3; die Entwicklerfunktionen 2, 3, 6, 7 und 11 des Klangtreibers sind leer.

## Fassungen USA und International (29.12.2026)

- Decomp f9ac12d1: UK, USA, International und weitere Discs stimmen dort Byte für Byte mit dem Original überein. Der Port nutzt davon USA (SLUS-20312) und International
  (SLPS-25088); die deutsche Disc ist im Decomp keine eigene Fassung und läuft weiter mit dem PAL-Programm und eigenen Adressen.
- Je Fassung ein Bau: `TARGET=usa` und `TARGET=jp-intl` im Makefile, `make all` baut alle drei. Adressen stehen in `gen/usa/` und `gen/jp-intl/` (`tools/release.py` liest
  die Tabellen des Decomps). Gemeinsam sind EBOOT, Module, Launcher und der Quellcode.
- NTSC: feste 30 Bilder je Sekunde, die Zeile „Frame rate“ gibt es nur bei PAL.
- International: Kreis bestätigt, Kreuz bricht ab, wie auf der Disc. **Sprache:** GAME > „Language“ im Launcher (`international_language=japanese|english`, Standard Japanisch wie
  in der C#-Version) oder im Spiel die Zeile „Language“ der Seite Config, die es wie auf der PS2 nur auf dieser Disc gibt. Sie schaltet sofort um (`config_language()`), beim Verlassen der
  Seite liest das Spiel seine Texte selbst neu, ohne Neustart; die Wahl steht danach in den Einstellungen und gilt auch im Launcher. „Restore Defaults“ lässt sie, wie sie ist. In „Advanced Config“
  steht sie absichtlich nicht (Nutzer, 31.12.2026). Gilt für Texte, Menüs, Kampfdaten, Hilfe und geladene Saves; Titel und Frage der Sprachwahl beim neuen Spiel (Meldungen 8 und 9 des
  Startskripts) öffnet `port_language.c` nicht.
- Eigene Texte des Ports (Config, Farben, Memory Stick statt Memory Card) gibt es auch auf Japanisch. Sie stehen als Shift-JIS im Programm und werden mit der Zeichentabelle
  der Disc umgerechnet (`port_letters_keep()` hebt die japanische beim Start auf, das Spiel hat nur die der laufenden Sprache); nur Zeichen, die dort vorkommen, sind erlaubt (`tests/words_test.py <ISO> [--japanese]`).
- `PSP.BIN` hat für International die Tasten- und Hilfeseiten in beiden Sprachen (Gruppen 0x30 und 3).
- Umschalten in Config im Emulator gesehen (31.12.2026): beide Richtungen, Hauptmenü, Fensterfarbe, Kampf danach, Neustart, „Restore Defaults“; auf der UK-Disc gibt es die Zeile nicht. Nicht auf
  einer echten PSP. Dabei behoben: `mem_page_state()` (`src/gfx_mem.c`) gab für jede Seite, die ein Upload ganz füllt, 0, ein Wechsel der Schrift blieb unbemerkt („とith“ statt „with“).
- **Behoben:** Spielzeit im Hauptmenü zeigte bei USA nur das erste Zeichen. Der Spielcode beschreibt von mehreren Positionen nur die untere Hälfte.
- Geprüft in PPSSPP (29.12.2026): neues Spiel International auf Englisch und Japanisch ohne Sprachfrage, Haupt- und Config-Menü, Farbeditor, Hilfe, ein Kampf je Fassung, zwei
  Effektprogramme, Speichern und Laden (auch ein japanisch angelegtes Save auf Englisch), ein Film (USA), Wechsel der Disc im Launcher von International und USA nach UK;
  UK-Kampf und das deutsche Menü nach der Umstellung.
- **Offen:** nichts davon lief auf einer echten PSP. Nicht geprüft: Weltkarte, Sphärobrett, Memory Card und Raw-Saves dieser Fassungen, Blitzball, Filme von International, und
  die Dark Aeons und Penance der International-Disc.

## Abstürze auf der PSP

`crash.prx` (`crash/`, Kernelmodul, 4 KB) fängt Fehler ab, bei denen die PSP sonst nur stehen bliebe; `src/crash.c` schreibt `logs/crash.log` (Grund,
Register, Rücksprungadressen auf dem Stapel, Raum, letztes Log), nach 20 Sekunden ohne Bild `logs/hang.log`. `tools/psp_debug.py crash <Datei>` nennt die
Funktionen. Zugriffe nahe Adresse 0 laufen weiter wie auf der PS2, wo dort der lesbare Speicher ihres Kernels liegt (Lesen ergibt 0, Schreiben nichts),
und stehen im Bericht. Geprüft in PPSSPP: der Bericht, die Meldung, der Hänger, der Decoder (`make crash-test`, 63 Prüfungen). **Der Kernelteil läuft nur
auf einer echten PSP** und ist dort ungetestet. Testplan: `HARDWARE_TEST.md`.

## Debugging

Eine Einstellung (Launcher und Spielmenü, Seite DEBUG): Off, Memory stick, WLAN, USB. `src/record.c` schreibt jede Sekunde eine Zeile `state` (Bilder, Tempo,
Arbeit, längster Schritt, Speicher, Takt, Ort, größte Posten), dazu jeden Wechsel von Raum, Kampf und Tasten; alles landet in `logs/record_1.log` (fünf Starts).
Vertrag mit dem PC: `src/debug_link.h`, Befehle: Kopf von `src/debug_link.c`. Wege: `src/debug_net.c` (TCP 7190, Befehle nur mit Code) und `src/debug_usb.c` mit
`usblink.prx` (`usblink/`, serieller USB-Anschluss). Am PC: Debug-Monitor in `ffxprep.exe` und `tools/psp_debug.py` für die KI, das über den laufenden Monitor
geht. Nach einem Absturz antwortet die PSP weiter (Speicher, Threads, letztes Spielbild). WLAN braucht etwa 580 KB, solange es an ist.
Geprüft in PPSSPP: WLAN mit allen Befehlen, Absturz und Hänger bei offener Verbindung, Neustart aus der Ferne, Umschalten im Launcher, Menü 25 s offen ohne
falschen Bericht; der Debug-Monitor am laufenden Port samt Absturzbericht, Neustart (neues Log) und `psp_debug.py` durch ihn hindurch. Tests:
`tests/debug_monitor_test.py` (nachgebaute PSP), `make test-usb` (nachgebauter USB-Treiber). USB ist an einer PSP-3000 mit
Windows 11 bestätigt.

## Media Engine, Standby, Takt

Die Firmware schickt ihrem Programm auf der Media Engine bei jedem Standby und jedem Wechsel des PLL-Takts einen Befehl und wartet ohne Grenze auf Antwort
(uofw, `src/kd/me_wrapper`, Firmware 6.60). Solange dort das Klangprogramm läuft, hinge die PSP: im Standby, beim Wechsel des Takts und beim Beenden, weil
dann der alte Takt zurückkommt. Früher sperrte das Klangmodul den Standby ganz; der Druck auf den Schalter hätte das Spiel dann für immer angehalten.
Jetzt nimmt `mefirm.prx` der Firmware die Media Engine ordentlich weg (ihre Merkvariable „läuft“ wird 0, sie fragt dann nicht mehr), hält sie vor Standby
und Taktwechsel selbst an und startet für Filme und Systemdialoge das Programm der Firmware wieder. Sieht deren Treiber anders aus als erwartet, bleibt der Ton
auf der Haupt-CPU, und der Mitschnitt nennt die ersten Befehle des Treibers. **Auf keiner PSP ausprobiert; ein Emulator hat keine Media Engine.**
Kommt nach dem Druck auf den Schalter kein Standby, geht das Spiel nach sechs Sekunden weiter.

**Absturz nach dem Standby** (Bericht des Nutzers, 29.12.2026): Nach dem Einschlafen stehen im Cache der Media Engine zufällige Einträge. Das Klangmodul begann mit einer Anlaufart, die den
Cache zurückschreibt; damit konnten zufällige Zeilen über den Speicher des Spiels kommen, und das Spiel stürzte irgendwo ab, nicht jedes Mal. Jetzt werden die Einträge verworfen, wie es das Programm
der Firmware tut, nie zurückgeschrieben (`iopsound/player/kernel/stub.S`, `me_take()` in `iopsound/module.c`). Die Ursache ist aus dem Code und dem Bericht geschlossen;
**auf der PSP noch nicht bestätigt**, der Emulator hat keine Media Engine.

Zweite Prüfung (nur gelesen, 25.12. abends), behoben: Der Druck auf den Schalter in dem Moment, in dem ein umgewandelter Film geöffnet wird, ließ die 4 MB des
Systems gesperrt; die PSP wäre weder eingeschlafen noch weitergelaufen. Jetzt wartet der Rückruf, bis der Film offen ist (`s_own` in `src/movie_file.c`).
Außerdem: `me_test.tmp` blieb beim Ausschalten liegen (danach Ton für immer auf der Haupt-CPU), ein Film nach dem Standby wartet auf den Memory Stick und
nimmt sonst die nächste Quelle, Kameras und Tabellen werden nie aus zurückgegebenem Speicher gelesen, die Media Engine wird bei jedem Ereignis und
schon bei der Übergabe angehalten, und das AVC-Bauteil hat Strom, wenn die Firmware ihr Programm wieder startet.

Im Emulator nachstellen: `standby:<alle ms>:<Dauer ms>` (0 = immer, wenn ein Film die 4 MB nimmt), mit anderem Inhalt der 4 MB danach; `memory:4096` nimmt die
4 MB weg, die PPSSPP zu viel gibt. Film 2 mit 24 Standbys und Raum 193 mit Film 46 und 31 Standbys laufen durch.

## Sphärobrett öffnete sich nicht (0.1.4, behoben 30.12.2026)

Alle Discs mit 0.1.4: Beim Öffnen des Bretts blieb das Spiel stehen (`hang.log`, Schleife in `abmap_send_gs_reg`). Der Decomp f9ac12d1 startet den GIF-Kanal dort mit `ABM_DMA_START`
statt `0x100`; `tools/prepare_decomp.py` ersetzte nur die alte Schreibweise durch `eeGifKick()`. So wurde nichts gesendet und das Warten auf den Kanal endete nie. Das Werkzeug kennt den
neuen Namen und bricht den Bau jetzt ab, wenn ein Start des Kanals unbekannt ist. Geprüft in PPSSPP: Brett öffnen in UK, DE, USA und International; Menü und Cursor in UK und DE; zurück ins Hauptmenü
in USA und International. Mit dem Paket 0.1.5 (UK): Figur bewegen, Sphäre benutzen, alle erreichbaren Seiten des Hauptmenüs außer Aeons. Nicht geprüft: echte PSP.

## Offen: Spielbarkeit

- „sound: bank N needs … bytes“ und „music N is not loaded“ in vielen Räumen: vielleicht fehlender Ton.
- Raum 275: falsche Speicherzugriffe beim Zeichnen der Figuren. Raum 202 und Kampf bsil05/1 neu prüfen. Einige Räume (81–83, 333–338 u. a.)
  nehmen den Sprung der Raumprüfung erst beim zweiten Mal an.
- Lulus Fury und Select + L/R nach dem Zusammenführen nicht im Spiel geprüft.

## Tempo

Zahlen der PSP stehen in `DOKUMENTATION.md`, Abschnitt 7. Der Emulator zählt nicht alle Wartezeiten auf den Speicher: Auf der PSP dauert es länger. Zum Vergleichen zweier Stände:
`tools/psp_tour.py`, immer mit 333 MHz. Vom Nutzer zurückgestellt: schwere Räume und Kämpfe (Liste unten).

### Geplant für alle PSP-Modelle: Media Engine und VME (Nutzer, 01.01.2027)
Eigener Schritt nach der PSP-1000. Bisher rechnet die Media Engine nur den Ton; ihr Rechenwerk VME ist unbenutzt. Kandidaten, in dieser Reihenfolge:
1. Texturen umwandeln und Filmfarben auf der Media Engine, mit der VME (Vorlage: `texture-processing`, Programme im Voraus laden wie in `switching-ram-context`).
2. Filme der Disc: IDCT.
3. Dabei messen, was bei 222 MHz fehlt, und die doppelt genauen Rechnungen im Bildtakt (`Sg_QuaternionSlerp`, `yiKeyFrameWrapAngles`, `Ch_Neck`) ersetzen; Code im Cache anordnen.
Nicht geeignet: Figuren und Matrizen (die VME rechnet dort mit 16 Bit Festkomma, die VFPU ist genauer). Speicher bringt die VME keinen.
Quellen, MIT, mit Nennung: https://github.com/mcidclan/psp-virtual-mobile-engine-ext, https://github.com/mcidclan/psp-media-engine-custom-core. Vier der zwölf Beispiele sind auf der
PSP-1000 ungeprüft. Kein Emulator hat eine Media Engine: Prüfung nur auf echten Geräten, mit Rückfall auf den bisherigen Weg.

## Offen: echte Hardware

Liste zum Abarbeiten: `HARDWARE_TEST.md`. Media Engine, `make vfpu-test`, Standby, Exit, WLAN (Takt?), `sceMpeg`, Lesen von der Karte (Raumwechsel), Bildraten je Szene
mit profiler.prx.

## Gesammelte Grafikfehler (zum Schluss)

Prüfungen vom 27.12.2026 (Emulator, 333 MHz, Software-Renderer):
- **Behoben:** Der Boden flimmerte etwa eine Sekunde lang nach jedem Menü und nach jedem Raumwechsel: Die kleineren Texturstufen kamen erst nach und nach. Im ersten Bild, für das
  fast alle Texturen neu entstehen, kommen sie jetzt mit (`gfx_mem.c`, `all_new`). Die Bildzeit danach ist gleich.
- `GE_CHECK` und `EDGE_CHECK` an 13 Orten (Titel, Kampf, Hauptmenü, Räume 48, 62, 77, 104, 139, 159, 191, 243, 349, 382): keine falschen Befehle, keine fehlenden Dreiecke am Rand.
  Übrig bleibt eine Meldung in Raum 48 (Ecken weit draußen), das Bild ist richtig.
- Sphärobrett gekippt in allen drei Stufen und das Einsetzen einer Sphäre gesehen; ebenso Pause, Speicherlisten (Karte, Raw), Ja/Nein-Fenster, Lulus Zeile „Rotate the analog stick or
  tap the X button!“ (UK und DE). Im Kampf gibt es auch im Original keine Pause (`Atel_CheckPause`).
- Titel mit und ohne `PSP.BIN`: gleicher Speicher (2829 KB frei), gleiche Arbeit je Bild (3,7 ms).
- Nicht im Bild gesehen: Game over, Yojimbos Bezahlfenster, Sensor/Scan, Chocobo-Uhr, Blitzzähler, Al-Bhed-Seite.

- **Behoben (29.12.):** Wasserspritzer und Nebel in Raum 63 waren nach mehreren Raumwechseln manchmal türkis, pink oder violett. Das Spiel schickt die Paletten der Raumeffekte nur einmal
  je Raum (`op_clut_dma_upload`) und benutzt den Speicher gleich wieder; ab dem vierten Mal ließ der Port sie warten und verlor sie („texture data for block 33f0 changed before it was read“).
  Jetzt kopiert er sofort, was über `eeGifKick`/`eeGifChain` kommt (`src/ee_sdk.c`), und nur was in jedem Bild wiederkommt, wartet über das Bildende hinaus (`goes_on()` in `src/gfx_mem.c`).
  Gefunden mit einem Framedump der PSP-3000, im Emulator nachgestellt (Räume 63 und 52 im Wechsel). Auf der PSP noch nicht geprüft.
- **Behoben (28.12.):** In der Auswahl des Sphärobretts lag der Zeiger auf dem ersten Buchstaben. Die Korrektur für den Titel aus `PSP.BIN` galt auch in den Fenstern danach (`port_picture_x()`).
- **Behoben (02.01.2027), auf der PSP noch zu bestätigen:** Kam die Kamera einer Figur nahe, lag Verdecktes vorn (Mundinneres über der Oberlippe, Zacken in Schulter und Kragen), vom Nutzer
  auf PSP-1000 und PSP-3000 gemeldet. In Räumen mit Wasser (Raum 71) zeichnet das Spiel nach jeder Szene das Wasserbild dorthin, wo die Tiefe liegt; der Port hielt deshalb auch die Tiefe des
  nächsten Bildes für verloren und sah nie mehr nach, wie nah etwas ist. Die Streckung blieb auf 8, und alles unter dem Abstand 8 bekam dieselbe Tiefe. Jetzt gilt die Tiefe wieder, sobald
  das Bild sie löscht (`ge_state`). Nach einem Schnitt auf eine nahe Figur stimmt die Streckung außerdem vom ersten Bild an (`port_view`, `gfx_near`); vorher waren zwei Bilder falsch.
  Im Emulator mit einer Testkamera 7 bis 9 Einheiten vor Tidus verglichen: vorher Zacken, nachher keine. Räume 71, 95, 349 und ein Kampf (223, 32 und 64 MB) ohne Auffälligkeit.
- **Behoben (28.12.):** Nach einem Kamerawechsel flackerte die Geometrie kurz. Die Tiefenstreckung fiel dabei auf den gröbsten Stand zurück und sprang einige Bilder lang. Jetzt gilt eine
  feste Nahgrenze (`DEPTH_SCALE` 8 in `src/gfx_ge.c`), die ein Kamerawechsel nicht ändert. Nur wenn etwas näher kommt, geht der Port für mindestens eine Sekunde auf eine gröbere Stufe.
  Preis: Weit Entferntes kann etwas eher flimmern. Im Emulator (Software-Renderer) angesehen: Kampf nagi00, Räume 52 und 87, Hauptmenü, Spielanfang; in allen ohne eine Umschaltung. Die
  Stufen darunter sind nur mit einer erzwungenen Grenze von 64 geprüft. Nicht geprüft: der Endstand im Vergleich zu 0.1.0 (Tempo), weitere Räume, die PSP selbst.
- **Behoben (27.12.):** Mit PPSSPPs Hardware-Renderer lagen Augen über dem Gesicht, naher Boden fehlte. Der Port streckt die Tiefe danach, was er aus dem Tiefenpuffer zurückliest; dieser
  Renderer schreibt ihn nicht in den Speicher der PSP. In Emulatoren prüft jetzt ein Kontrollwert, ob das Lesen geht; sonst bleibt die Streckung aus (`look_mark` in `src/gfx_ge.c`).
  Auf der PSP läuft das nicht mit. Test: `HARDWARE=1 tools/ppsspp.py` mit dem unveränderten PPSSPP; die Kopien mit PSP-Timing geben sich nicht als Emulator zu erkennen.
- **Behoben (27.12.):** Yunas Haarband stand im Vorspann starr ab. Der Stoff wurde gerechnet, aber nicht gezeichnet: Der Port fragte die Schalter der Figur ein Bit zu tief ab (20 und 21
  statt 21 = hat Stoff, 22 = bewegt sich). Traf jede Figur, bei der Bit 20 aus ist (`moves_cloth()` in `game/src/game/chr/port_figure.c`). Verglichen mit der C#-Fassung in Raum 349.
- **Behoben (27.12.):** Im Titel lag der Zeiger auf dem ersten Buchstaben, mit und ohne PSP-Bilder (`port_picture_x()`).
- **Vom Nutzer zurückgestellt:** Beschwörungen in Bildern durchgehen (Valefor, Ifrit, Shiva, Bahamut, Yojimbo, Magus), Overdrive-Fenster von Auron und Lulu; Tempo: Kämpfe 239, 416, 103,
  Räume über 33 ms, Cockpit-Tür, 368, 376, Luka, Ixions Ekstase.
- **Behoben (27.12.):** Yunas Ärmel und Haare standen als große Flächen im Bild. Die einfachere Form ferner Figuren nummeriert die Knochen neu; Punkte, an denen Stoff hängt, behielten die alte
  Nummer und lasen fremden Speicher, und der Stoff kam danach nicht mehr zurück. Traf jede Figur mit Stoff, die einmal weit weg war (`simpler()` in `src/gfx_skin.c`).
- **Behoben (27.12.):** Valefors Bodenkreise waren grüne Platten, aufgerissener Boden hatte Rauschen statt Textur, Untertitel in Filmen fehlten (Effekte zeichnen eigene kleine Texturen, `src/gfx_ge.c`).
- Luka, mittlere Brücke: Der Nutzer sah das Bild ganz blau, nur die Minikarte blieb. Im Emulator nicht nachgestellt; `HARDWARE_TEST.md`, Abschnitt 2.
- Animas harte Kante am Boden ist richtig: Dort steht die Kamera im Hang.
- Ixions Auftritt: Die gebrochene Bildkopie wird wie im Original auf das Bild begrenzt (CLAMP_1); noch nicht angesehen.
- Meldungen: „fog on a textured 2D primitive“, „blending with a constant above 1“, „alpha test that keeps the depth“, „texture data for block … changed
  before it was read“, im Film „drawing to another place, FRAME 10a0082/10a0000“.
- 4:3-Filme als Hintergrund (Film 46 in Raum 193, Film 68 in Raum 309) lassen links und rechts schwarze Ränder wie das Original; bleibt so.
- Raum 132 (Lagerfeuer am Anfang): Bei der Überblendung zu Yunas gesenktem Kopf ist der obere Rand des überblendeten Bilds kurz ein Rauschen.

Bauen: `make` in Linux oder WSL mit PSPDEV, Testlauf: `tools/ppsspp.py`, Debug-Zeilen: Kopf von `src/debug.c`.

## Tempo, 01.01.2027 (0.1.11)

Emulator mit berichtigtem Zeitmodell, 333 MHz, CPU-Arbeit und Grafikchip je Bild:

| Szene | CPU vorher | CPU jetzt | Grafikchip |
|---|---|---|---|
| Raum 83 | 38,0 | 36,3 | 15,9 |
| Raum 104 Luka | 30,0 | 29,5 | 13,5 |
| Raum 153 | 27,8 | 26,7 | 14,1 |
| Raum 105 | 22,5 | 21,4 | 14,9 |
| Raum 63 | 15,4 | 15,1 | 8,5 |
| Raum 57 | 12,6 | 11,9 | 6,1 |

- Kartenobjekte mit gleicher Matrix und Farbe schicken sie nur einmal (`alike_of` in `port_map.c`).
- Effektflächen ohne Deckkraft werden nicht mehr gezeichnet (`shapes` in `gfx.c`): Der Alphatest verwarf jeden Punkt, der Grafikchip las sie trotzdem. In einem Kampf waren es in 42 s 9 Millionen Punkte.
- Verkleinerte Texturen entstehen schneller, byte-gleich mit vorher (6000 Zufallsfälle verglichen); das zählt in den ersten Bildern eines Raums oder Kampfes.
- Flächen über das ganze Bild in Spalten von 32 Punkten; `double`-Rechnungen in Funktionen, die in jedem Bild laufen, durch gleichwertige mit `float` ersetzt; neue Texturblöcke ohne vorheriges Lesen.
- Fehler behoben: Der Blick auf den Tiefenpuffer (`depth_look`) las in 4 von 9 Bildern hinter dem Puffer.
- Die Bremse ist die CPU, ihr Profil ist flach (nichts über 3 %). Offene Ideen mit kleinem Gewinn: Schweife von Effekten in einem Aufruf (0,5–0,9 ms in Raum 105), Bilder der Figuren nicht in jedem Bild vergleichen (0,1–0,2 ms).

## Speicherprüfung bei jedem Start, alle Modelle (01.01.2027)

- `src/memory_check.c` läuft vor `crash_init`, etwa 0,05 bis 0,1 s: freier Speicher, Liste der geladenen Module und Speicherbereiche über `modules/memory.prx` (`check/memory.c`, wird gleich wieder
  entladen), eingeschaltete Plugins aus den Listen von ARK und älteren CFW. Ergebnis im Protokoll (`memory check: …`) und als Zeile auf dem Ladebild.
- Ein Plugin wird am **Modulnamen in seiner Datei** erkannt (ELF oder `~PSP`) und nur gezählt, wenn dieses Modul jetzt geladen ist: das ist, was mit einem Spiel läuft. Gruppen: Plugins,
  Custom Firmware (alles ohne `sce`/`vsh` am Anfang), Firmware. Gemeinsamer Code: `src/inventory.h` (Programm, `boot/boot.c`, PSP memory check); Testliste und Erklärungen der Namen in `src/inventory_text.h`.
- Vorschläge nur für das, was Speicher **für Programme** freimacht: Use Extra Memory, Plugins in Bereich 2, Debug-Verbindung, auf der PSP-1000 die Auslagerungsdatei. Plugins im Systemspeicher
  stehen in der Liste mit dem Hinweis, dass sie OpenSpira nichts wegnehmen; was ohne Modul belegt ist, heißt „Buffers of system and plugins“.
- Anzeige: nur die Liste, im Vollbild (`memory_show`, Nutzerwunsch), hoch/runter und seitenweise, × weiter. Immer vor der Einrichtung; sonst bei zu wenig Speicher, bei knappem einmal (`memory_seen`). Jederzeit: Launcher, TOOLS, „Memory check“; „Setup assistant“ wiederholt die Einrichtung.
- **Rot** ist in beiden Listen, was OpenSpira Speicher wegnimmt und sich abschalten lässt (Nutzerwunsch, 01.01.2027): Plugins im Speicher für Programme, ihre Puffer, die Debug-Verbindung; dieselben Zeilen stehen als Vorschlag oben.
- Grenzen in `src/need.h`, gemessen mit `memory:<KB>` (PSP-3000, Raum 16): frei beim Start 36.116 KB läuft ganz, 35.092 KB ohne Ton, 33.044 KB ohne Ton, 30.996 KB gar nicht. `boot.c` verlangte
  vorher nur 17,5 MB neben dem Programm: zu wenig seit dem eigenen Heap des Spiels. Jetzt zeigt es vor dem Laden dieselben Gruppen und Vorschläge. Nach Änderungen an `ee_mem.c`, `plan.c` oder
  `iopsound` neu messen.
- **Geprüft** nur im Emulator mit einer erfundenen Liste (`logs/modules.txt`, Zeilen wie in `summarize.txt`, dazu `free <KB>`), 32 und 64 MB: genug, knapp, zu wenig. Der Emulator hat diese Module nicht;
  die echte Liste lief zuerst auf einer PSP-1000 (01.01.2027).

## PSP-1000 (Stand 01.01.2027: läuft auf einer echten)

**Erster Lauf auf einer echten PSP-1000** (0.1.12, 6.61): Launcher, Speicherprüfung samt echter Modulliste und Landschaft laufen. Schwarze Titelbilder, keine Figuren und Waffen, unleserliche Schrift im Vorspann, Abbruch
„too little memory for the motions of 6 figures at once“ (213 KB fehlten).

**Der Fehler `ulv.q`** (Ursache der fehlenden Figuren, sehr wahrscheinlich auch der Titelbilder): Nur bei diesem Modell schreibt jedes `lvl.q`/`lvr.q` (zusammen `ulv.q`) nebenbei einen alten Wert in ein FPU-Register. Nummer = die
unteren 5 Bit des VFPU-Registers: C000 `$f0`, C010 `$f1` … C730 `$f31`. Kein Emulator bildet das nach. Quellen: pspdev `vfpu-docs`, „Known VFPU bugs“; davidgf.net, 04.03.2010.
- Ausgezählt (2061 `ulv.q` im Programm): an 1824 Stellen wird der zerstörte Wert noch gebraucht, fast immer vom Aufrufer, denn `$f20` bis `$f31` gehören ihm. Am häufigsten `$f28` (C700), dann `$f24` bis `$f27`, `$f29`, `$f20` bis `$f23`.
- **Umgehung nur auf der PSP-1000** (Entscheidung des Nutzers): `src/ulv.c` ersetzt beim Start jedes betroffene Paar im Speicher durch einen Sprung zu einem Ersatzstück, das das Register sichert und zurückholt: 1920 Stellen,
  mit dem Puffer der Kampfeffekte 38 KB. Kampfeffekte ebenso nach dem Laden (`overlay.c`), höchstens 391 Stellen. Andere Modelle führen denselben Code aus wie vorher.
- `tools/check_ulv.py` prüft bei jedem Bau, ob das überall geht und ob die ausgelassenen Register `$f4` bis `$f19` wirklich frei sind; sonst bricht der Bau ab.
- Das Protokoll sagt `ulv.q: … $f28 was spoiled: yes before, no now`. Im Emulator steht zweimal „no“.

**Außerdem behoben:** Schrift im Vorspann (wurde wie Landschaft halbiert, `texture_or_not` in `gfx_ge.c`); Bildmüll statt Überblendung am Lagerfeuer, wenn das Kopieren des alten Bildes in ein ausgelassenes Bild fiel (`ge_target`, alle
Modelle); 192 KB mehr Platz für Bewegungen, und ist auch der Heap voll, rücken vor dem Abbruch Dateien zusammen (`port_clip.c`). Dieser Abbruch ließ sich im Emulator nicht nachstellen.

**0.1.13 läuft auf der echten PSP-1000** (Rückmeldung des Nutzers, 01.01.2027), aber langsamer als eine PSP-3000. Gemessen:

| Was | Ergebnis |
|---|---|
| Umgehung von `ulv.q` | kein messbarer Unterschied in den Räumen 374 und 104 (unter 0,1 ms je Bild, Emulator, 32 MB); rund 1 % der Stichproben außerhalb des Wartens |
| Raum 104, 333 MHz, nichts ausgelassen (Emulator) | 64 MB 36 bis 37 ms je Bild, 32 MB 50 ms, davon 7,6 ms Warten |
| davon Karte mit Index (`mapform 2`, spart ein Achtel Speicher) | allein 7 ms, auf 64 MB gemessen: 43,5 ms |
| kompaktes GS-Abbild, kleinere Puffer (`small_gfx 1`, `2`) | unter 1 ms |
| 2 MB Grafikspeicher | kein drittes Bild: die Bildzeit rastet auf ganze Bildschirmtakte ein (50 ms = 3) |
| echte PSP-1000, mit Auto Frameskip, gezeigte Bilder je Sekunde | Räume 123, 77, 382, 107: 29 bis 30; 104 und 95: 20; **374: 8**, Landschaft dort im Schnitt 14 ms je Schritt |

**Schneller seit 0.1.14** (veröffentlicht als 0.1.6; nur PSP-1000, auf dem Gerät noch nicht gemessen). Die Karte wird weiter sparsam geladen. Was das Spiel danach freilässt (beide Ablagen, vom Heap alles über 1 MB), bekommen in dieser Reihenfolge:
- **Bewegte Texturen**: Sie kamen bisher bei jedem Bildwechsel aus `swap.bin`, mitten beim Zeichnen; in Raum 374 rund 50 mal je Sekunde. Das erklärt rechnerisch die 8 Bilder dort (der Emulator liest ohne Wartezeit, darum war es nicht zu sehen;
  auf dem Gerät noch zu bestätigen). Jetzt wird jedes Einzelbild nur noch einmal gelesen (`port_map_frame`).
- **Sichtbare Kartenteile ohne Index** (`src/gfx_map_fast.h`): Die GE braucht für Vertices mit Index doppelt so lange. Teile, die im Bild sind, werden daneben ausgepackt; Blöcke, von denen 32 Bilder lang nichts zu sehen war, werden neu vergeben.

Wer Speicher anfordert, bekommt ihn sofort zurück (`fast_drop` in `port_store.c`): Figuren, Menü, Kampf, Film, Raumwechsel. Eine Sekunde später geht es von vorn los. Vorher übernimmt der Renderer alle Texturdaten, die noch an ihrer
Quelle warten (`mem_sources_gone` in `gfx_mem.c`).

| Raum (Emulator, 32 MB) | vorher | nachher |
|---|---|---|
| 104, GE je Bild | 25,4 ms | 12,8 ms |
| 374, GE je Bild | 16,9 ms | 8,8 ms |
| 83, GE je Bild (nur 768 KB frei) | 24,6 ms | 22,3 ms |
| 374 mit Auto Frameskip, Bilder je Sekunde | 19 | 23 bis 24 |
| 104 mit Auto Frameskip, Bilder je Sekunde | 20 (auf der PSP) | 28 bis 29 |

Ohne Gewinn: Räume, deren Speicher voll ist (138, 223). In Raum 95 bremst die CPU (Landschaft 22 ms je Bild, auf der PSP und im Emulator gleich); das betrifft alle Modelle.

**Vorsicht beim ersten Versuch:** den Index beim Laden wegzulassen, wenn der Platz nach Schätzung reicht, brach in Raum 223 ab. Die Schätzung taugt dafür nicht.
Auch 16 KB mehr Programm (Tabellen) ließen Raum 223 abbrechen: Dort waren nur 4 KB frei. Darum liegen die Tabellen im geliehenen Platz, und die Zeichenlisten `s_late` und `s_over` (44 KB) im Renderspeicher (der Texturring hat dafür auf der
PSP-1000 48 KB weniger). Beim direkten Start sind in 223 jetzt 21 KB frei. **Jedes neue feste Feld nimmt der PSP-1000 Heap weg.**

**Zerstückelter Speicher:** Auf dem Weg 215 → 219 → 223 fehlten 403 KB, obwohl 435 KB frei waren (größtes Stück 208 KB). `pack` in `port_store.c` ist der letzte Ausweg: Alle beweglichen Dateien der Figuren gehen in `swap.bin` und kommen in einer
Reihenfolge zurück, in der die neue mit hineinpasst. Im Emulator sind das 34 Dateien mit 2 MB in 28 ms; auf einem echten Memory Stick nicht gemessen, geschätzt rund eine Sekunde. Ohne Auslagerungsdatei gibt es diesen Ausweg nicht. 223 bleibt mit
1 KB Reserve auf diesem Weg der knappste bekannte Raum. Geprüft auch mit erzwungenem Umsortieren bei jeder vierten Datei: Raum 104 mit Menü und ein Kampf, Bilder richtig.

Alles Folgende nur im PPSSPP mit `PSPModel = 0` (32 MB, 2 MB Grafikspeicher). Alle Änderungen für wenig Speicher gelten nur dort (`host_small()`); auf der PSP-2000/3000
bleibt der Spielcode, wie ihn die PS2 hat (Entscheidung des Nutzers, 01.01.2027).

**Geprüft (32 MB, PAL-UK):** die Räume, die in den Läufen vorher an Speicher scheiterten, darunter die Stille Ebene (223), Bikanel (138), Blitzball (62), 109 und 219; 31 Kampfszenen mit Bossen, je etwa 50 Sekunden; alle acht Aeons;
Menü, Sphärobrett, Gegenstände, Hilfe (Räume 223 und 16) und Weltkarte (Raum 223) in knappen Räumen; Standby samt `swap.bin` in Raum 223; Originalfilme 8 und 46; HD-Filme 8, 46, 66 und 94 (je der Anfang); Namenstastatur und PSP-Listen.
**Nicht geprüft:** auf einem echten Gerät alles nach dem Vorspann, das Tempo der Nachladestellen auf einem echten Memory Stick, ganze Kämpfe bis zum Ende, ein durchgehender Spielverlauf, USA und International mit 32 MB.
**Bekannte Grenze:** In Kämpfen mit großen Klangbänken fehlen einzelne Klänge (Stücke 50, 166, 181).

Was die Spieldaten dafür brauchen: `ffxprep.exe`, Häkchen „PSP-1000 mode“ (`--psp1000`): Spieldaten, PSP.BIN, `PSP_OPTIMIZED.BIN` Stufe 1000 und die Originalfilme, HD-Filme nach Wahl. Die Datei muss von 0.1.12 sein:
ältere haben weder ungepackte Figuren noch Skriptseiten.

Der größte gemessene Bedarf war 5395 KB (Raum 83, dabei 177 KB frei). Woher der Platz kommt:

| Was | Wie | Quelle |
|---|---|---|
| 4 MB des Systems („volatile“) | dort arbeitet der Renderer; während der Dialoge und im Standby geht der Inhalt nach `swap.bin` | `src/lent.c`, `src/swap.c` |
| Figuren | halbe Texturen; kürzer als ihre gepackte Datei liegen sie ungepackt | `ffxprep/Figures.cs` |
| Bewegungen | einzeln gelesen statt als ganze Datei | `ffxprep/Motions.cs`, `chr/port_motion.c` |
| Karten | stückweise entpackt, ihre Pakete kürzer gespeichert | `yi/port_map_stream.c`, `src/gfx_map_short.h` |
| bewegte Texturen großer Karten | Einzelbilder nach `swap.bin`, das gezeigte wird zurückgelesen; ist Platz frei, bleiben sie dort | `yi/port_map_stream.c` |
| lange Skripte (ab 200 KB, Blitzball 4,6 MB) | Seiten zu 4 KB aus `PSP_OPTIMIZED.BIN`, 12 oder 24 im Speicher | `ffxprep/Scripts.cs`, `port_script.c` |
| Ablage 1 (0x1B00000, 2 MB) und 2 (Menübereich, 1,7 MB) | für Figuren, solange niemand den Bereich braucht; der Menübereich geht beim Öffnen nach `swap.bin` | `port_store.c` |
| Partikel | der zweite Teil des Kartenspeichers kommt erst, wenn der erste voll ist; Paketliste 160 statt 320 KB, wenn wenig frei ist | `port_store.c` |
| Kampf | Zustandseffekte und Monsterbefehle werden erst zum Kampf geladen; 464 KB des Partikelspeichers gehören im Kampf zum Heap | `ms_effect_common.c`, `ms_battle.c` |
| Hilfe im Menü | Bild und Textverzeichnis der Hilfe liegen ab 0x1F60000 statt im Menübereich, die Paketliste ist so lange kürzer | `port_help_memory` in `port_store.c` |
| voller Heap | Dateien rücken zusammen (`port_store_up`), dann weicht die größte in eine Ablage aus (`port_store_move`) | `port_store.c` |
| Sprachproben | aus den Spieldaten gelesen statt ganz im Speicher; kleinere Tonpuffer | `src/snd.c`, `iopsound` |
| Filme | HD-Filme mit 16 Bit je Punkt; der Arbeitsbereich endet bei 0x1E00000 | `src/movie_file.c` |
| USB, WLAN, Bildschirmfotos | Module, nur geladen, wenn eingeschaltet (alle Modelle) | `debug_link.c` |

**`swap.bin`** (12,5 MB, im Ordner des Programms, nur PSP-1000): 4 MB Renderer, 1 MB Menübereich, 1 MB Pakete samt Menücode, 6 MB bewegte Texturen, 512 KB Grafikseiten. Option „Use a swap file“ im Launcher, Voreinstellung an, gilt ab dem nächsten
Spielstart. Aus: große Orte brechen mit einer Meldung ab (geprüft: 65 und 223; Raum 16 läuft). Der Inhalt sind Spieldaten: nie ins Repo oder in ein Paket.

Zum Prüfen: `MODEL=0` in `tools/emulator.py`; Debugzeile `heap` zeigt je Raum den Bedarf und bei einem Abbruch alle großen Blöcke. Ein Abbruch durch zu wenig Speicher sagt „This place needs more memory than is left“.

## PSP Go und PSP Street (0.1.6, 01.01.2027)

- Nutzerauftrag: Go nur vom Memory Stick, Street ohne WLAN. Modellnummern in `src/model.h` (Go 4, Street 10).
- Go: Ein Start aus `ef0:` wird nie dort fortgesetzt. `boot.c` sucht OpenSpira auf `ms0:` und startet es von dort, sonst kommt ein Hinweis. Auch die Plugin-Liste auf `ef0:` liest nur noch „PSP memory check“, nicht OpenSpira: Plugins von dort stehen in OpenSpiras Liste unter „Custom firmware“.
- Street: „Debugging“ hat nur Off, Memory stick und USB, die Zeile „Network“ fehlt, `debugging=wlan` aus Einstellungen eines anderen Geräts wird Off. Dafür steht WLAN in der Aufzählung jetzt zuletzt. Der Import von `sceWlanDrv` ist schwach, fehlt er, lädt das Programm trotzdem.
- Geprüft nur im Emulator: `make PSP_MODEL=10` (Launcher, Menü im Spiel, PSP memory check) und ein Starttest mit vorgetäuschtem `ef0:`-Pfad. **Auf keiner echten Go oder Street gelaufen.** Offen dort: Media Engine, PSP-Saves (wohin die Firmware der Go sie legt), USB, Standby.

## PS Vita (0.1.6, 01.01.2027)

- Nutzerauftrag: aufnehmen und ausdrücklich als ungetestet nennen.
- Aus den Quellen von Adrenaline (nur gelesen, kein Code übernommen): `kuKernelGetModel()` gibt immer 1 (PSP-2000), ein Programm mit `MEMSIZE=1` bekommt 52 MB. Die unteren 16 MB des Zusatzspeichers gelten als stabil, der obere Teil weniger; OpenSpira braucht ihn. Mit `MEMSIZE=2` gäbe es nur 40 MB, das reicht nicht.
- Eine frei programmierbare Media Engine gibt es dort nicht. `iopsound` versucht ihren Start deshalb gar nicht erst, die Haupt-CPU macht den Ton. USB-Debugging ist aus, WLAN bleibt.
- Geprüft nur der Weg im Emulator mit `make PSP_VITA=1`. **Auf keiner echten Vita gelaufen.** Offen: Stabilität des Speichers, Tempo ohne Media Engine, Movies (`mpeg_vsh.prx`), Systemdialoge, Standby.

## PSP-1000: Abbruch beim Kampfbeginn (01.01.2027)

- Gemeldet vom Nutzer, zweimal auf der echten PSP-1000 (Räume 22 und 95, Besaid): „This place needs more memory than is left: 324 KB more“, direkt vor dem Splittereffekt. Im Emulator mit `jump:22 battle:bsil07:0:100` und 32 MB genauso nachgestellt.
- Ursache: Beim Kampfbeginn wird der Partikelspeicher (496 KB) dem Heap geliehen. Dann kamen zuerst die Figurendateien aus dem Menüspeicher hinein, danach passten die 324 KB Effektdaten (`MsEtEffectRead`) nicht mehr. Die Karte des Ortes (2,8 MB) ist zu dem Zeitpunkt noch da, weil der Splittereffekt das Bild braucht.
- Jetzt kommen erst die Tabellen des Kampfes, dann die Dateien (`port_store_left`). Sie müssen vor dem Splittereffekt aus dem Menüspeicher weg, denn der zeichnet ab 0x1D00000 bis dort hinein. Solange die Karte noch da ist, liegen sie im Bereich der Filme (bis 0x1D00000), den beim Kampfbeginn niemand braucht.
- Zweiter Fehler, erst beim gewonnenen Kampf im Emulator gefunden: „147 KB more“ bei der Rückkehr. Das Spiel lädt die Figuren des Ortes schon während der Ergebnisanzeige, der Bereich dafür (1280 KB) liegt dann in `swap.bin`. Jetzt warten sie (`port_figures_wait`), die Anzeige geht zuerst zu, und `read_figures` lädt den Rest hinter dem letzten, schwarzen Bild.
- Dritter Fehler, auf der echten PSP beim zweiten Kampf ohne Neustart (Raum 95): „1 KB more“ in der Ergebnisanzeige. Auch die Karte wartet jetzt, bis die Anzeige zu ist. Effektpakete überschreiben keine Bewegungen mehr.
- Raum 223 (Calm Lands, vorher offen) geht: Beim Kampfbeginn entlädt `port_actors_leave` (`port_leave.c`) zuerst Figuren des Ortes, die niemand sieht. Kopien von Figuren liegen in freien Plätzen des Vorrats (`port_memory.c`), die Befehle der Monster kommen erst danach.
- PSP-2000/3000 unverändert (`host_small()`).

## PSP-1000: mehr Speicher für das Spiel (01.01.2027)

Der Heap des Spiels ist zuletzt von 4928 auf **5440 KB** gewachsen, auf der echten PSP-1000 gemessen. Was dafür getan wurde:

- **Teile des Programms erst bei Bedarf** (`src/parts.c`, `src/lazy.S`, `tools/parts.py`, `tools/lazy.py`): Portmenü, Starttabelle und der Code der Spielmenüs liegen am Ende von `overlays.bin`. Auf 64 MB bleibt ein Teil nach dem ersten Laden da. `OpenSpira.prx` und `overlays.bin` müssen aus demselben Bau sein.
- Der Code der Spielmenüs (160 KB) bekommt Platz in der Ablage, deren Inhalt so lange in `swap.bin` liegt (`port_code_place`).
- **512 KB Grafikseiten in den geliehenen 4 MB** (`LENT_PAGES` in `gfx_mem.c`), nur mit Auslagerungsdatei. Der Texturvorrat hat dafür 1296 statt 1808 KB. Diese Seiten lassen sich nicht neu machen, darum gehen sie bei Systemdialogen und Standby in die Datei (`mem_lent_keep`). Tempo auf der PSP-1000 gleich: 110, 95 und 223 im Mittel 29 Bilder je Sekunde.
- Die 4 MB, die das System für den Standby zurückhält, nutzt der Renderer schon ganz (`lent.c`). Den Standby abzuschalten, brächte keinen Speicher.
- **Nicht nutzen: Speicherteil 4 (`0x88300000`, 1 MB).** Die Firmware meldet ihn als frei, aber dort liegt ihr Programm für die Media Engine. Gemessen auf der PSP-1000: Solange der Ton die Media Engine hat, ändert sich nichts, beim Start eines HD-Films schreibt die Firmware den Bereich neu. Entscheidung des Nutzers: in Ruhe lassen.

Auf der echten PSP-1000 ohne Neustart hintereinander gewonnen: 223, 95, 22 (Heap 4,9 MB), danach 95, 223 mit 5440 KB. Im Emulator mit 32 MB: Tastatur, Speichern, Spielmenü, nachgestellter Standby. **Offen:** echter Standby, Beschwörungen und große Bosskämpfe auf der PSP-1000.

**Die PSP-1000 ging beim Neustart über USB manchmal aus** (zweimal von fünf am 01.01.2027). Wahrscheinliche Ursache: Beim Verlassen des Programms blieben USB-Port und Treiber aktiv, während die Firmware ihren Kernel neu lädt. Jetzt beendet `debug_leave` (`debug_usb.c`) beides vorher. **Auf dem Gerät noch nicht bestätigt**; ein Emulator hat keinen USB-Port. Ohne USB-Debugging gab es diesen Zustand nicht.
