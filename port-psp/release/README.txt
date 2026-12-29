OpenSpira for the PSP
Version @VERSION@

OpenSpira runs Final Fantasy X (PlayStation 2) on the PSP from your own disc. This archive contains no game data.

YOU NEED
  - a PSP-2000 or PSP-3000 (64 MB) with firmware 6.61 and the custom firmware ARK-5
  - a memory stick with 5 GB of free space, or 2.5 GB without the original movies
  - a disc image (ISO) that you made from your own disc: SCES-50490 (UK), SCES-50492 (Germany), SLUS-20312 (USA, Canada) or
    SLPS-25088 (Final Fantasy X International, Japan)
  - a PC with 64-bit Windows 10 or 11

INSTALL
  1. Unpack the whole archive on the PC. ffxprep.exe needs the folder OPENSPIRA next to it.
  2. Connect the PSP with USB and start ffxprep.exe, the OpenSpira PSP Gamedata Prepare Tool.
  3. Choose the disc image and the memory stick, then Start. It copies OpenSpira, takes the game's files out of the image, converts the
     movies and checks everything it has written. The image itself is only read. A window tells you when it is ready.
     "Advanced settings..." sets the bit rates of the converted movies from a list or freely (usually 1500 kbit/s video, 192 kbit/s audio).
     Before you start, the window shows the final size of each part, the free space on the memory stick and what will be left.
  4. On the PSP: Game > Memory Stick > OpenSpira.
  The tool also takes a folder on the PC instead of the memory stick. Copy its folder OPENSPIRA to PSP/GAME/ on the stick yourself then.

CATEGORIES (optional, only for the plugin Game Categories Lite)
  Without the plugin leave this switched off: OpenSpira goes to PSP/GAME/OPENSPIRA. With it, tick "Put it into a category" and choose one of the
  memory stick or type the name of a new one: OpenSpira then goes to PSP/GAME/<category>/OPENSPIRA. It runs from both. You can also move the
  whole folder OPENSPIRA later; settings, saves and game data move with it (PSP saves stay in PSP/SAVEDATA).

  Your paths and settings are kept in preptool.json next to ffxprep.exe. A new version finds them, too.

UPDATE
  Unpack the new version, start its ffxprep.exe and press "Install latest OpenSpira only". This exchanges OpenSpira and needs no disc image; settings,
  saves, game data and movies on the stick stay as they are. The new files are written and checked first; if that fails, the version before stays. If the new version lies beside the old one (folders OpenSpira-PSP-...), the old
  ffxprep.exe installs it as well. A newer version on the stick is never replaced by an older one.
  Coming from a version before 27 December 2026, use the ffxprep.exe of the new version: the program's files now lie in folders (see "On the memory
  stick" below), which the older one does not know. Your folders are used under the names that they have, your settings are copied from
  Config/settings.txt to settings.ini, and the old file stays. Files of the program that were changed by hand stay as well; the tool names them, and
  they can be deleted. Lines for tests in Config/debug.txt do nothing any more.
  Game data made before 27 December 2026 lack two parts (165 KB) that the sound needs: without them the music has no reverb and some effects sound
  different. PSP.BIN (3 MB) is new, too: title, logos, maps and help pages in the right proportions for the PSP's screen; without it they are stretched.
  OpenSpira says so at the start of the game. Choose your disc image in ffxprep.exe once more: it writes the game data (1.8 GB) anew and keeps the movies.
  Without the tool: copy the whole folder OPENSPIRA with its folders modules and data over the one on the stick, never only a part of it.

OPENSPIRA DOES NOT START
  Copy the folder debug/OSCHECK to PSP/GAME/ on the memory stick and start "OpenSpira Check". It looks for the reason, and with X it starts OpenSpira
  in another way. If that fails too, start the check once more and send back its file PSP/GAME/OSCHECK/REPORT.TXT.

SAVES (the page TOOLS of the launcher)
  Hold L while OpenSpira starts to open the launcher. "Memory card" chooses a PS2 card image (8 MB, .ps2) from the folder memorycards.
  Import PSP save: the PSP's list opens, the chosen save is copied onto the card.
  Manage saves: X on a save copies it to another card, deletes it or exports it as a PSP save.
  Copying never overwrites a save on a card. Only the PSP's own list can overwrite a PSP save, after it has asked. Saves of more than about 240 KB,
  which some other games have, cannot be copied.

IN THE GAME
  Analogue nub or directional buttons: move      L, R: L1, R1      Select + L, Select + R: L2, R2
  Hold L, then press Start: OpenSpira's menu with the pages GAME, GRAPHICS, SOUND, BOOST, CHEATS and DEBUG (L and R change the page). The last row of the
    game's own page "Config", "Advanced Port Settings", opens it, too. It looks like that page and takes its pictures, letters and your window colors from
    your disc; "Advanced Settings Style" in the launcher brings back the simple one.
  Brightness, Contrast, Gamma (page GRAPHICS): while you change them, you see the game's picture as it was when the menu opened. 100% is as the game has it.
  With "Hotkeys" switched on (page GAME), hold the first button, then press the second:
    L, Select: skip the movie or scene, again to stop skipping
    R, Select: load a save                R, Start: the Save Sphere's choice, anywhere in the field
    L, Up + Triangle: free camera on and off
    L + R + Select together, in any order: a screenshot, saved as PICTURE/OPENSPIRA/screen_DD-MM-HH-MM-SS.png; the XMB shows it under Photo
  With "Save GE framedump" switched on (page DEBUG), L + R + Start together write everything the graphics chip got for one picture to
    logs/frame_DD-MM-HH-MM-SS.dump, about 30 MB, to find graphics faults. The game stops meanwhile. The file has parts of the game in it: do not publish it.
  Free camera: the game takes no buttons meanwhile. Nub: fly    Square, Circle: look left, right    Triangle, X: look up, down
    R, L: higher, lower    Up, Down: faster, slower. It does not work in menus and movies.
  The game's own page "Config" also has the volumes, Autosave, hotkeys and boosters. Its first row is "Window Color": Left / Right switch your own
  colors on and off, X opens the editor with the four corners and the sets FFX, FF7 and XMAS.
  Default settings: the last row but one of "Config" sets back that page only; the row in OpenSpira's menu (page GAME) sets back the pages of that menu and
  switches all cheats off.
  Soft Reset (page GAME) goes back to the first screen, without what was not saved.
  With "PSP saves" the PSP's own list, also the one of its main menu, shows a picture of the scene, the place, time, gil and party of each save.

THE LAUNCHER
  The first start asks for the game, the save format, the movies and the basic settings. After that OpenSpira goes straight into the game.
  On the last page of these questions, SELECT saves the settings and opens the launcher instead.
  Hold L while starting OpenSpira to reopen the launcher, or choose Return to Launcher in the menu. Its pages are those of the menu, without CHEATS.
  Triangle, pressed twice, sets back all settings on all pages, also cheats and the save mode. Saves and memory cards stay.
  Advanced Settings Style  The look of the menu in the game: FFX, like the game's page "Config", or SIMPLE
  Auto Frameskip  On as usual: it leaves out pictures only below 25 a second (below 20 with a frame rate of 25). If you had switched it off in an
                 older version, it stays off
  Language       Only for Final Fantasy X International: Japanese or English for the whole game. A new game does not ask for it any more, and your
                 saves work in both languages. The voices are English in both
  Save mode      Memory card (an image as PCSX2 uses it), raw files, or PSP saves with the PSP's own lists for loading and saving
                 Memory cards have 99 places, raw files up to 500, PSP saves up to 999. Raw files lie in saves/<serial>/, as in OpenSpira for
                 Windows: saves/SCES-50490/ffx_001 or with the name on a card, BESCES-50490FF090600
  Autosave       With PSP saves: every 5 minutes, as soon as you walk around, and after each boss. It has a place of its own, "[Autosave]"
                 at the top of the list for loading, and never touches your other saves.
  Memory card 1, Memory card 2, New memory card (only with the save mode Memory card)
                 The images in memorycards/ that lie in the two slots. A new card has 8 MB, is formatted and can be used in PCSX2 too. If there is no
                 card yet, the game makes Mcd001.ps2 by itself. Cards that are there are never replaced
  Saves of all regions (page DEBUG)  The lists for loading also show the saves of other versions of the game, for example
                 saves/SLPS-25088/BISLPS-25088FF090600. They are never changed: saving makes a new save for your disc
  Text Prompts   GAME: names are typed in the game's window. PSP VSH OSK: with the PSP's on-screen keyboard

IF IT STOPS
  A fault shows a message and writes logs/crash.log in OpenSpira's folder; if no picture comes for 20 seconds, it writes logs/hang.log.
  They hold the place in the program and the last lines of its log, nothing personal and no game data. X goes back to the launcher.
  If the PSP does not react at all, hold the power switch for ten seconds.
  For tests, "Debugging" on the page DEBUG writes down all that happens: on the memory stick (logs/record_1.log), and with WLAN or USB also live on a
  PC. There, choose "Debug monitor..." in ffxprep.exe and enter the PSP's address that the menu shows, or USB. It is off unless you switch it on. Over
  WLAN, use it only in your own network: nothing is encrypted, though commands need the code that the menu shows.

THIS VERSION
  This is a development version. It runs only on the PSP-2000 and PSP-3000.
  Measured on a real PSP-3000 at 333 MHz: about 35 rooms, three battles and six summons. Most of them reach 27 to 30 pictures a second, the camp fire at the
  beginning 25; some summons and heavy battles drop to about 20 for a moment. All other rooms and battles were tried only in an emulator.
  Standby: up to version 0.1.3 the game sometimes stopped with a fault after it. The likely cause is removed, but that is not confirmed on a PSP yet: save
  before you use it.
  Not yet tried on a real PSP: saving and Autosave, clocks above 333 MHz and converted movies. Leave "Include the original PS2 movies"
  switched on until then: OpenSpira takes the original where a converted movie does not play.

FILES
  ffxprep.exe      the OpenSpira PSP Gamedata Prepare Tool
  OPENSPIRA        the program for the PSP
  ffmpeg-*.zip     converts the movies. If it is missing, the tool gets it from the internet once
  licenses         licences of OpenSpira and of the software in it
  debug            only for the developers; HARDWARE_TEST.md lists what still has to be tried on a real PSP (in German)

ON THE MEMORY STICK (PSP/GAME/OPENSPIRA)
  EBOOT.PBP, OpenSpira.prx     starts OpenSpira; OpenSpira for the European discs. Those for the USA and International are in data
  modules, data                parts of OpenSpira; they belong to exactly this version
  config                       your settings (settings.ini)
  gamedata, MOVIES             the game's files and movies, made from your disc by ffxprep.exe
  saves, memorycards           your saves
  logs                         reports of faults and tests; they can be deleted at any time
  Capitals in the names of your folders do not matter: Config or Saves of an older version stay as they are.

CREDITS
  This port would not have been possible without khasinski: Chris Hasiński and the contributors of the Final Fantasy X decompilation turned
  the program of the PlayStation 2 game back into readable C code. OpenSpira-PSP is that code, compiled for the PSP. Thank you!
    https://github.com/khasinski/final-fantasy-x-decomp

  Thanks also to:
    pspdev, PSPSDK and newlib              the tools and libraries for PSP programs
    m-c/d (mcidclan)                       psp-media-engine-reload and psp-beyond-444mhz: Media Engine and clocks
    the uOFW team                          how the PSP's firmware works
    J. Forshaw, crazyc, mrbrown            first knowledge about the Media Engine (PSPSDK sample, melib)
    the makers of ARK-5 and psp-cfw-sdk    the custom firmware and its interfaces
    yutamago and the ffx-rust contributors the format of the disc's compressed files
    FFmpeg, x264 and gyan.dev              the conversion of the movies
    .NET, DejaVu Fonts                     the Windows tool; the launcher's letters
  Their licences are in the folder licenses.

Final Fantasy X is a trademark of Square Enix. OpenSpira has no connection with Square Enix or Sony.
