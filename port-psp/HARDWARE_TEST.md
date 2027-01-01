# Test auf der echten PSP

Auf einer echten PSP-3000 liefen bisher Launcher, Vorspann, rund 35 Räume, drei Kämpfe, sechs Beschwörungen, Ton und Debugging über USB und WLAN (Messwerte: `DOKUMENTATION.md`, Abschnitt 7); alles andere nur in PPSSPP. Diese Liste prüft in gut einer Stunde alles, was nur eine echte PSP beantworten kann, das Wichtigste zuerst.
Jeder Punkt ist für sich nützlich; bei einem Fehler einfach mit dem nächsten weitermachen.

**Gebraucht:** PSP-2000 oder PSP-3000, Firmware 6.61 mit ARK-5, Netzteil, Memory Stick mit 5 GB frei, `ffxprep.exe` aus dem Release. „Include the original PS2
movies“ eingeschaltet lassen. Keine anderen Plugins aktiv.
**Zurückschicken:** den Ordner `logs/` aus `PSP/GAME/OPENSPIRA/` (Berichte und Messungen; keine Spieldaten, keine Spielstände) und das
PSP-Modell. Stehen bleiben ohne Meldung: Netzschalter zehn Sekunden halten.

| Datei in `logs/` | Woher |
|---|---|
| `record_1.log` … `record_5.log` | alles, was passiert ist, bei „Debugging“ an; 1 ist der neueste Start |
| `crash.log` | ein Absturz: Grund, Register, Aufrufkette, letztes Log. Bei jedem Absturz neu, also vorher wegkopieren |
| `hang.log` | 20 Sekunden kein neues Bild |
| `openspira.log` | die letzten Meldungen, bei „Show: Details“ beim Beenden über das Menü oder HOME geschrieben |
| `profile_1.csv` … | Zeitmessung, siehe Punkt 6 |

Das Skript `psp_debug.py` (im Quellbaum unter `tools/`) liegt im Release neben dieser Datei unter `debug/`.
Auswerten am PC: `py -3 tools/psp_debug.py crash crash.log symbols.txt` (auch für Mitschnitte), `… state record_1.log` (Bilder je Sekunde, Tempo, Arbeit,
Speicher und Takt je Ort) und `… report profile_1.csv symbols.txt`
(`symbols.txt` liegt im Release unter `debug/` und muss zum selben Bau gehören).

## OpenSpira startet gar nicht: „PSP memory check“

1. Den Ordner `MEMORYCHECK` aus dem Release nach `PSP/GAME/MEMORYCHECK` kopieren und „PSP memory check“ im XMB starten. Es zeigt zuerst die Liste zu Speicher und PSP; × prüft dann Firmware, Speicher, alle
   Programmdateien (SHA-256) und ob das System jedes Modul lädt, etwa eine halbe Minute lang.
2. Noch einmal × startet OpenSpira am XMB vorbei. Lehnt das System ab, steht die Fehlernummer auf dem Bildschirm. Sonst schreibt OpenSpira jeden Schritt seines Starts mit.
   Unter „Memory“ steht, wie viel Speicher Programme haben, welche Plugins davon etwas nehmen, was die Firmware zurückhält und was sich ändern lässt;
   im Bericht dazu jedes geladene Modul und jeder Speicherbereich.
3. Ging der Start schief: „PSP memory check“ **noch einmal** starten und × drücken. Danach liegt alles in **einer** Datei, `PSP/GAME/MEMORYCHECK/summarize.txt`: diese zurückschicken.
   Sie enthält keine Spieldaten, Spielstände oder Zugangsdaten.

## 0. Alles mitschneiden (vor allem anderen, 5 Minuten)

Launcher (beim Start L halten) oder Menü im Spiel (L + Start), Seite DEBUG, Zeile **Debugging**. Umschalten geht jederzeit, auch im Spiel:

| Wert | Was es tut |
|---|---|
| Off | nichts (Standard) |
| Memory stick | schreibt alles nach `logs/record_1.log`, ohne PC |
| WLAN | dazu live am PC. Adresse und Code stehen darunter. Der Router muss WPA (nicht nur WPA2) auf 2,4 GHz anbieten |
| USB | dazu live am PC über das USB-Kabel, ohne Code. Kostet kaum Speicher und senkt den Takt nicht: **für Tempomessungen vorziehen** |

Am PC in `ffxprep.exe` „Debug monitor...“ öffnen, Adresse der PSP oder `USB` eintragen, verbinden. Er zeigt das Log und speichert es laufend. Nach einem Absturz
steht dort der Bericht, und die PSP antwortet noch, solange ihre Meldung zu sehen ist: PSP dann nicht ausschalten, bis der Fehler angesehen ist.

1. USB einschalten, Kabel anstecken. Erwartet: Windows richtet ein „Serielles USB-Gerät (COM…)“ ein, unter der Zeile steht „Connected“. Kommt kein Gerät: in
   `config/settings.ini` die Zeile `usb_kind=1` ergänzen, neu starten, nochmal. Geht beides nicht: Text im Menü und `record_1.log` aufheben, WLAN nehmen.
2. WLAN ebenso. In den Zeilen `state` steht `cpu=`: Bleibt es bei 333, oder senkt das WLAN den Takt?

Die KI kommt an dieselbe Verbindung: `py -3 tools/psp_debug.py <Befehle>` nimmt den laufenden Monitor, sonst dessen letzte Adresse. Damit misst sie Punkt 6
allein: `py -3 tools/psp_debug.py "measure messung 16,20,88,140,203,309"` springt in jeden Raum, misst 20 Sekunden und holt ein Bild. `config` und `restart`
starten das Spiel mit anderen Testzeilen neu (Kopf von `src/debug.c`), ohne dass jemand die PSP anfasst.

**Grafikfehler festhalten:** Seite DEBUG, „Save GE framedump L1+R1+START“ auf On, dann am Fehler L + R + Start drücken. Erwartet: Das Spiel steht, unten läuft ein Balken, danach
steht dort „Saved: logs/frame_….dump“ mit der Größe (etwa 30 MB), und das Spiel geht weiter. Bitte notieren, wie lange es dauert. Die Datei enthält Spieldaten: nicht veröffentlichen.

## 1. Start und Absturzbericht (5 Minuten)

1. OpenSpira starten. Erwartet: Speicherliste („Memory check“), Einrichtung in sieben Schritten, danach das Squaresoft-Bild. Meldet das Programm zu wenig Speicher: Text notieren.
   Die Speicherliste ist auf echten Geräten **noch nie gelaufen**: Stehen dort Plugins, „Custom firmware“ und „Firmware“ mit Größen, und passen die Plugins zu den
   eingeschalteten? Steht dort „The list of the modules is missing“, bitte die Zahl im Hilfetext notieren. Später noch einmal: Launcher, Seite TOOLS, „Memory check“.
2. `config/debug.cfg` mit den Zeilen `jump 16` und `crash 100 0` anlegen, starten. Erwartet: Besaid, ein paar Sekunden später „A fault at …“ und
   `logs/crash.log`. Steht darin „1 accesses near address 0“, arbeitet auch der Schutz vor Lesezugriffen auf Adresse 0. Bleibt die PSP stehen oder
   schaltet sie sich aus, lädt `modules/crash.prx` nicht. Danach `debug.cfg` löschen.

## 2. Spielen (15 Minuten)

3. New Game bis nach dem ersten Kampf: Bild, Ton, Stimmen, Eröffnungsfilm, Steuerung mit Nub und Tasten, Kampfmenü.
4. Speichern an einer Speicherkugel (oder mit L + Select, wo die Figur läuft), Programm beenden, laden. Bei „PSP saves“ zeigt die
   Liste der PSP (auch im XMB unter Spiel → Datenverwaltung) ein Bild der Szene, Ort, Zeit, Gil und Gruppe: Farben und Streifen prüfen. Danach dasselbe mit den beiden
   anderen Speicherarten (Launcher: L beim Start halten).
   Autosave (PSP saves): 5 Minuten herumlaufen, dann mit L + Select laden: „[Autosave]“ steht oben. Ruckelt oder knackt es beim Schreiben? Ebenso nach einem Bosskampf.
5. Luka, Raum 77 (`Luca - Bridge`, zwischen Platz, Theater und Stadion): über die ganze Brücke laufen, auch hin und zurück durch alle Ausgänge. Der Nutzer hat dort
   (27.12.2026) ein ganz blaues Bild gesehen: Landschaft und Figuren weg, nur die Minimap noch da. Im Emulator nicht nachzustellen. Wenn es wieder geschieht: nicht
   weitergehen, Raum, Eingang und Ort von der Seite DEBUG abschreiben und das Protokoll sichern. `camera: ... looks along ...` darin heißt: die Kamera hat ungültige
   Werte. Fehlt die Zeile, liegt es am Zeichnen. Ohne Hand im Emulator: Testzeile `roam` (`src/debug.c`), die einen Raum abläuft und leere Bilder meldet.

## 3. Tempo (15 Minuten)

6. Launcher: Takt 333 MHz, Frameskip Off, DEBUG > Show: Details + Perfmon, Record speed: On. Je Ort eine Minute, dann L + Start (schreibt die Messung):
   Besaid-Dorf, Luca, Donnersteppe, ein Kampf mit drei Gegnern, eine Beschwörung mit Overdrive. Notieren: „fps“ und „ms a step“ aus der Ecke.
   Mit angeschlossenem Debug-Monitor geht es ohne Hand: `measure messung 349,194,376,368,104,83,203,48`. Neu seit der letzten Messung und deshalb zuerst: 194 (Brücke des
   Flugschiffs), 376 und 368 (Zanarkand), dazu Valefor und Ifrit, deren Funken und Lichter wieder da sind.
   Bild prüfen: Straße in Raum 376 und Brücke in 194, während sich die Kamera bewegt. Flimmern Flächen, die hintereinander liegen? Die Tiefe hat eine feste Nahgrenze; flackert nach einem Kamerawechsel noch etwas?
   PAL-Tempo: GRAPHICS > Frame rate 25, zwei Minuten in Besaid und ein Kampf: Laufen Bild, Ton und Uhr gleich schnell?
7. Dasselbe in Besaid mit 222 und 266 MHz und mit „Auto (experimental)“ bei Frameskip.
8. Raumwechsel und Kampfbeginn: Wie lange dauern sie in Sekunden?

## 4. Filme und Ton (10 Minuten)

9. GRAPHICS > Movies: PS2 (disc), HD Remaster. Je einmal den Eröffnungsfilm ganz ansehen: flüssig, Ton synchron, danach normal weiter?
   Gleich danach über das Menü beenden: `openspira.log` nennt je Film die Bilder, die verspäteten und die Rechenzeit je Bild (Vergleichswert im Emulator bei 333 MHz
   für Original PS2: 15 bis 23 ms im Schnitt, höchstens 45 ms, bei 40 ms je Bild).
   Blieb das Bild stehen, während der Ton weiterlief (bis 0.1.2)? Die Zeile nennt „not shown because they were late“, „bad“ und „new beginnings“: bitte notieren.
   Der Weg der PSP-1000 lässt sich auf jeder PSP prüfen: Zeile `smallmovies` in `config/debug.cfg`, dann derselbe HD-Film.
   Ruckelt ein HD-Film (1500 kbit/s, Spitzen bis 3000), in `ffxprep.exe` unter „Advanced settings...“ 1000 einstellen (der übliche Wert der
   PSP-Spiele) und vergleichen; nur den Eröffnungsfilm: `ffxprep.exe --to <Memory Stick> --hd <FFX_Data.VBF> --only 0 --kbit 1000`. Läuft er gut, ebenso 2000.
10. Ton über Lautsprecher und Kopfhörer: Knacken, Aussetzer, falsche Tonhöhe? Im Mitschnitt steht, ob die Media Engine rechnet.

## 4a. Nur mit einer PSP-1000 (0.1.12 lief am 01.01.2027 bis in den Vorspann)

Spieldaten mit dem Häkchen „PSP-1000 mode“ vorbereiten. Alles hier lief bisher nur im Emulator mit 32 MB.
- Seit 0.1.13: Titelbilder da? Figuren und Waffen im Vorspann? Schrift lesbar? Läuft er am Lagerfeuer weiter? In `openspira.log` muss stehen: `ulv.q: … $f28 was spoiled: yes before, no now`.
- Startet das Programm, kommt das Titelbild, kann man ein neues Spiel beginnen? `startup.log` und `openspira.log` aufheben.
- Liegt danach `swap.bin` (12,5 MB) im Ordner des Programms? Wie lange dauern Menü auf und zu, Raumwechsel und Kampfbeginn in Sekunden?
- Standby im Raum, im Menü und im Kampf, je einmal, dann weiterspielen.
- Namenstastatur, Speichern und Laden mit den Listen der PSP. Ein Originalfilm und ein HD-Film ganz.
- Große Orte: Stille Ebene, Bikanel, Blitzball in Luca; mindestens ein Boss und eine Beschwörung bis zum Ende.

## 5. System (10 Minuten)

11. Netzschalter kurz (Standby) und wieder an: im Feld, im Kampf, im Film, im schwarzen Moment vor einem Film, in einer Speicherliste der PSP. Kommt Bild und Ton zurück? Takt im Menü umstellen,
    während Musik läuft. HOME > Beenden, danach das XMB: normal? Hängt eines davon, liegt es wahrscheinlich an der Media Engine: Mitschnitt aufheben, Zeilen mit
    „Media Engine“ suchen. Standby zehnmal hintereinander, auch einmal mehrere Minuten: Bis 0.1.4 (29.12.) stürzte das Spiel danach hin und wieder ab. Lag dabei `me_test.tmp` im Programmordner, rechnet der nächste Start den Ton auf der Haupt-CPU; zum neuen Versuch löschen.
12. Launcher: Text Prompts PSP VSH OSK, dann Neues Spiel bis zur Namenseingabe; Save mode PSP saves, speichern und laden mit den Listen der PSP.
13. Mit „Debugging: USB“ und dann „WLAN“: Standby und zurück, Kabel ab und wieder an. Verbindet sich der Monitor von selbst wieder?

    Launcher > TOOLS, mit einer Kopie der Karte: Import PSP save, Manage saves > Export as PSP save, Copy to another card, Delete. Steht danach alles in den Listen des Spiels?

14. DEBUG > Free Camera On, dann L + Oben + Dreieck: die Freecam (`modules/freecam.prx`) wird erst jetzt geladen. Mit Nub, Kreuz- und Symboltasten fliegen, wieder ausschalten,
    fünfmal wiederholen, einmal im Kampf. Bleibt das Spiel stehen? Mit Show: Details muss der freie Speicher nach dem Ausschalten wieder wie vorher sein.
15. Menü > CHEATS: im Emulator noch nicht geprüft sind „Steal rare items“, „A capture counts ten“, „Customize for a quarter“ und unbegrenzte Items auf dem Sphärobrett.
    Config: „Fensterfarbe“ (erste Zeile, X = Editor, FF7 wählen): Menüs, Dialog und Kampfliste gefärbt, nach einem Neustart noch da?
    Config: Lautstärken, „Default settings“ (zweimal X), danach stimmen Bild und Ton mit den Zeilen überein?

    Menü (L + Start und Config, letzte Zeile): läuft die Musik weiter, klickt der Cursor? Helligkeit, Kontrast, Gamma verstellen: Kostet es Bilder je Sekunde (Show: Details)?

16. Neue Discs (USA, International), je einmal mit `ffxprep.exe` vorbereitet; bisher nur im Emulator gelaufen. Launcher > GAME: Disc wechseln, startet das Spiel danach mit der richtigen?
    Ein Kampf, ein Film, speichern und laden, auch als Memory Card. International: „Language“ auf English, dann auf Japanese, jeweils New Game: Es darf keine Sprachfrage kommen.

## 6. Für die Entwicklung

`make vfpu-test` baut `VFPUTEST/EBOOT.PBP`: nach `PSP/GAME/VFPUTEST/` kopieren, starten; es vergleicht die Vektoreinheit mit gewöhnlichem Code. Erwartet:
0 Fehler. `make vu0-test` vergleicht ebenso die Vektorfunktionen des Spiels (`VU0TEST/`); eine Runde mit Extremzahlen darf abweichen. `make crash-test` ebenso für den Decoder von `crash.prx`.

Was der Emulator nicht prüfen kann: Zugriffe auf falsche Adressen (er übergeht sie), Datencache und Speicherbus, Media Engine, `sceMpeg` und das AVC-Bauteil,
Lesezeiten des Memory Sticks, Speicher und Bild der Systemdialoge, Standby, Takt mit WLAN, USB, `mefirm.prx`, `profiler.prx`, `crash.prx`, `usblink.prx`. Er gibt Programmen außerdem
56 MB Speicher, die PSP etwa 52 MB.
