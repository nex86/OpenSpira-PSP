OpenSpira for the PSP
Version @VERSION@

OpenSpira runs Final Fantasy X (PlayStation 2) on the PSP from your own disc. This archive contains no game data.

YOU NEED
  - a PSP-2000 or PSP-3000 (64 MB) with firmware 6.61 and the custom firmware ARK-5. The PSP Go, the PSP Street (E1000) and the PS Vita with Adrenaline
    are UNTESTED, see PSP GO, PSP STREET AND PS VITA below. The PSP-1000 (32 MB) is experimental and can stop for lack of memory, see THE PSP-1000
  - a memory stick with 5 GB of free space, or 2.5 GB without the original movies
  - a disc image (ISO) that you made from your own disc: SCES-50490 (UK), SCES-50492 (Germany), SLUS-20312 (USA, Canada) or
    SLPS-25088 (Final Fantasy X International, Japan)
  - a PC with 64-bit Windows 10 or 11

INSTALL
  1. Unpack the whole archive on the PC. ffxprep.exe needs the folder OPENSPIRA next to it.
  2. Connect the PSP with USB and start ffxprep.exe, the OpenSpira PSP Gamedata Prepare Tool.
  3. Choose the disc image and the memory stick, then Start. It copies OpenSpira, takes the game's files and movies out of the image
     and checks everything it has written. The image itself is only read. A window tells you when it is ready.
     You can choose several disc images at once (hold Ctrl in the window of "Browse...", or drop them on the tool): they are worked off one after the
     other. Each disc needs its own game data, but all share the HD movies. In the launcher you choose which one to play.
     Optional: with "Convert HD Remaster movies" and the file FFX_Data.VBF of your own copy of the HD Remaster (PC) you get its movies in widescreen.
     "Advanced settings..." sets the bit rates of the HD movies from a list or freely (usually 1500 kbit/s video, 192 kbit/s audio).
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
  Since 0.1.12 there are two kinds of movies: the disc's own, and those of the HD Remaster. PS2 movies as MP4 files are not made or played any more. The
  folder gamedata\movies\PS2 of an older version can be deleted by hand. If you left the original movies out because of them, prepare the game data once more.
  Since 0.1.12 ffxprep.exe can also make the HD movies as PMF, the format of the PSP's games, with ATRAC3plus sound: choose it at "Movie format". MP4 stays
  the usual choice. PMF needs at3tool.exe and msvcr71.dll, which are not in this archive: put both into a folder "at3tool" next to ffxprep.exe (or next to it
  directly). PMF files are about a tenth larger and do not look better. Changing the format converts the movies again. OpenSpira plays both.
  In the command line it is --movie-format pmf. Versions before 0.1.12 do not play PMF files.
  HD movies lie in gamedata\movies\HD\SHARED since 0.1.9, and all discs share them. ffxprep.exe moves those of older versions there by itself, also with
  "Install latest OpenSpira only". Nothing is converted again. After that a version before 0.1.9 does not find them.
  The original movies of the European discs had stripes in fast scenes (two half pictures in one); since 0.1.12 they are gone.
  Since 0.1.10 the tool can make PSP_OPTIMIZED.BIN (about 105 MB) with smaller textures for the figures: tick "Optimize assets for PSP" and choose for which PSP.
  The game data stay as they are. Then switch on "Use PSP optimized assets" on the page GRAPHICS of the launcher; it counts from the next start of the game on.
  With the file for the PSP-1000 the large textures of places and effects are halved as well, when they are loaded: less memory, a slightly softer picture.
  Since 0.1.12 the tick "PSP-1000 mode" makes all these settings at once: the game data, the graphics, the optimized assets for the PSP-1000 (about 215 MB)
  and the disc's original movies; HD movies can be added. Without the tick your own settings are back. In the command line it is --psp1000.
  Without the tool: copy the whole folder OPENSPIRA with its folders modules and data over the one on the stick, never only a part of it.

PSP GO, PSP STREET AND PS VITA (UNTESTED: nobody has tried them on a real one yet)
  All three give OpenSpira as much memory as the PSP-2000 and run the same program with the same settings. Please tell whether it works on yours, with the
  file summarize.txt of "PSP memory check".
  PSP Go: OpenSpira runs only from a memory stick (M2). The program, the game data, settings and saves all lie there; the system storage is never used. In
  ffxprep.exe choose the drive of the memory stick, not the one of the system storage. If it is started from the system storage, it takes the copy on the
  memory stick, or says that there is none.
  PSP Street: it has no WLAN, so "Debugging" offers only the memory stick and USB. Everything else is the same.
  PS Vita: it needs the custom firmware Adrenaline, whose PSP mode runs OpenSpira. The place of the memory stick is the folder pspemu on the Vita's memory
  card (ux0:pspemu, or the place chosen in Adrenaline): choose that folder in ffxprep.exe. The Vita has no Media Engine for programs, so the main CPU makes
  the sound as well, and heavy places can run slower. Whether the movies play is not known. Debugging over USB is not possible.

THE PSP-1000 (experimental)
  OpenSpira runs on a real PSP-1000, but only a small part of the game was tried there. It is slower than on the other PSPs, and the game can still stop because
  there is too little memory: save often. Switch off plugins that you do not need; the memory check at the start names them.
  Prepare the memory stick with the tick "PSP-1000 mode" in ffxprep.exe, in the version of this archive: PSP_OPTIMIZED.BIN of an older version is not enough.
  It is the same program as for the other PSPs. It sees which PSP it runs on and saves memory only on a PSP-1000: figures, places and effects have smaller
  textures, much is read only when it is needed, and HD movies have 65,536 colors. Loading may take longer, and in battles with many
  different sounds a few are missing.
  "Use a swap file" (launcher, for the PSP-1000 only, on as usual) makes the file swap.bin (13 MB) in OpenSpira's folder. Memory that is seldom used goes
  there, also during standby. Without it, large places can stop with the message "This place needs more memory than is left". The file has parts of the
  game in it: do not publish it. It can be deleted while OpenSpira does not run.
  Since 0.1.6 places with moving textures or a large landscape run faster where memory is free.
  If it stops, please tell where, with the newest of the files logs/crash.log and logs/hang.log.

THE MEMORY CHECK
  At each start OpenSpira looks who has the PSP's memory. At the first start, before the setup, it shows the list: the plugins, the parts of the custom
  firmware and of the PSP's own firmware that are loaded while a game runs, and how much each of them takes. Plugins for the XMB or other games are not
  in it. Red is what takes memory from OpenSpira and can be switched off; the same lines are the suggestions at the top. If there is enough memory, nothing
  has to be changed. Later the result is one line
  while the game loads, and the list (Up / Down: scroll, X: go on) is in the launcher, page TOOLS, "Memory check". OpenSpira itself changes no plugin and no setting of the PSP.
  "Setup assistant" on the same page goes through the settings once more.

PSP MEMORY CHECK (a program of its own, optional)
  Copy the folder MEMORYCHECK to PSP/GAME/ on the memory stick and start "PSP memory check". It works without OpenSpira, too. It lists the model, firmware,
  clock, battery and memory stick of the PSP, and all plugins and modules with the memory that each takes. Red is what can be switched off to give OpenSpira
  more memory. All of it is also written to PSP/GAME/MEMORYCHECK/summarize.txt. The program changes no plugin and no setting, and the file has no names,
  serial numbers or addresses. The list of the modules needs a custom firmware for 6.60 or 6.61.

OPENSPIRA DOES NOT START
  Start "PSP memory check" and press X: it compares OpenSpira's files and looks for the reason. Press X again, and it starts OpenSpira in another way. If that
  fails too, start the check once more, press X and send back its file summarize.txt.

SAVES (the page TOOLS of the launcher)
  Hold L while OpenSpira starts to open the launcher. "Memory card" chooses a PS2 card image (8 MB, .ps2) from the folder memorycards.
  Import PSP save: the PSP's list opens, the chosen save is copied onto the card.
  Manage saves: X on a save copies it to another card, deletes it or exports it as a PSP save.
  Copying never overwrites a save on a card. Only the PSP's own list can overwrite a PSP save, after it has asked. Saves of more than about 240 KB,
  which some other games have, cannot be copied.

IN THE GAME
  Analogue nub or directional buttons: move      L, R: L1, R1      Select + L, Select + R: L2, R2
  Hold L, then press Start: Advanced Config, OpenSpira's menu with the pages GAME, GRAPHICS, SOUND, BOOST, CHEATS, UNLOCK and DEBUG. L and R change the
    page, X changes a setting or does what the row says, Circle or Start goes back. The row "Advanced Config" of the game's own page "Config" opens it, too.
    It looks like that page and takes its pictures, letters and your window colors from your disc; "Advanced Settings Style" in the launcher brings back
    the simple one. What cannot be changed at the moment is grey and says why.
  Hold L, then press Select: save and load anywhere, as at a Save Sphere, as soon as you can walk around. The Save Spheres themselves offer "Load", too.
  Start in a scene or movie: "(Hold Triangle to skip)" appears. Hold Triangle for two seconds to skip it. Press Start again instead to pause as usual.
    While it is skipped, the picture is black and silent until you can walk, choose or fight; Start ends the skipping.
  With "Free Camera" switched on (page DEBUG): hold L, then press Up + Triangle to switch it on and off.
  With "Hotkeys" switched on (page GAME):
    hold Select, then press Start: Advanced Config
    L + R + Select together, in any order: a screenshot, saved as PICTURE/OPENSPIRA/screen_DD-MM-HH-MM-SS.png; the XMB shows it under Photo
  Brightness, Contrast, Gamma (page GRAPHICS): while you change them, you see the game's picture as it was when the menu opened. 100% is as the game has it.
  CHEATS and UNLOCK work only while their main switch "Cheats" is on. The rows of UNLOCK happen once: they ask first and are done as soon as the menu
    is closed. They change your game for good once you save it, so keep a save from before.
  With "Save GE framedump" switched on (page DEBUG), L + R + Start together write everything the graphics chip got for one picture to
    logs/frame_DD-MM-HH-MM-SS.dump, about 30 MB, to find graphics faults. The game stops meanwhile. The file has parts of the game in it: do not publish it.
  Free camera: the game takes no buttons meanwhile. Nub: fly    Square, Circle: look left, right    Triangle, X: look up, down
    R, L: higher, lower    Up, Down: faster, slower. It does not work in menus and movies.
  The game's own page "Config" has three more rows at the end: "Window Color" (Left / Right switch your own colors on and off, X opens the editor with the
  four corners and the sets FFX, FF7 and XMAS), "Advanced Config" and "Restore Defaults", which sets back everything in Advanced Config and the colors.
  Final Fantasy X International has the game's own row "Language" there, too: English or Japanese at once, without a restart. The game reads its texts anew
  when you leave the page. It is the same setting as "Language" in the launcher, and "Restore Defaults" leaves it as it is.
  "Default Settings", the last row of each page of Advanced Config, sets back that page only. Saves and the save mode always stay.
  Soft Reset (page GAME) goes back to the first screen, without what was not saved.
  With "PSP saves" the PSP's own list, also the one of its main menu, shows a picture of the scene, the place, time, gil and party of each save.

THE LAUNCHER
  The first start asks for the game, the save format, the movies and the basic settings. After that OpenSpira goes straight into the game.
  On the last page of these questions, SELECT saves the settings and opens the launcher instead.
  Hold L while starting OpenSpira to reopen the launcher, or choose Return to Launcher in the menu. Its pages are GAME, GRAPHICS,
  SOUND, BOOST, DEBUG and TOOLS.
  Triangle, pressed twice, sets back all settings on all pages, also cheats and the save mode. Saves and memory cards stay.
  Advanced Settings Style  The look of the menu in the game: FFX, like the game's page "Config", or SIMPLE
  Auto Frameskip  On as usual: it leaves out pictures only below 25 a second (below 20 with a frame rate of 25). If you had switched it off in an
                 older version, it stays off
  Language       Only for Final Fantasy X International: Japanese or English for the whole game, as in the game's own "Config". A new game does not ask for it any more, and your
                 saves work in both languages. The voices are English in both
  Save mode      PSP saves with the PSP's own lists for loading and saving (the default), a memory card (an image as PCSX2 uses it), or raw files.
                 If you played an older version without choosing a mode, it stays at the memory card, so that your saves are still there
                 Memory cards have 99 places, raw files up to 500, PSP saves up to 999. Raw files lie in saves/<serial>/, as in OpenSpira for
                 Windows: saves/SCES-50490/ffx_001 or with the name on a card, BESCES-50490FF090600
  Autosave       With PSP saves: every 5 minutes, as soon as you walk around, and after each boss. It has a place of its own, "[Autosave]"
                 at the top of the list for loading, and never touches your other saves.
  Memory card 1, Memory card 2, New memory card (only with the save mode Memory card)
                 The images in memorycards/ that lie in the two slots. A new card has 8 MB, is formatted and can be used in PCSX2 too. If there is no
                 card yet, the game makes Mcd001.ps2 by itself. Cards that are there are never replaced
  Saves of all regions (page DEBUG)  The lists for loading also show the saves of other versions of the game, for example
                 saves/SLPS-25088/BISLPS-25088FF090600. They are never changed: saving makes a new save for your disc
  Text Prompts   PSP VSH OSK: names are typed with the PSP's on-screen keyboard (the default). GAME: in the game's window
  CPU clock      333 MHz (the default, and the highest), 266, 222, or as the system has it. Only while OpenSpira runs

IF IT STOPS
  A fault shows a message and writes logs/crash.log in OpenSpira's folder; if no picture comes for 20 seconds, it writes logs/hang.log.
  They hold the place in the program and the last lines of its log, nothing personal and no game data. X goes back to the launcher.
  If the PSP does not react at all, hold the power switch for ten seconds.
  For tests, "Debugging" on the page DEBUG writes down all that happens: on the memory stick (logs/record_1.log), and with WLAN or USB also live on a
  PC. There, choose "Debug monitor..." in ffxprep.exe and enter the PSP's address that the menu shows, or USB. It is off unless you switch it on. Over
  WLAN, use it only in your own network: nothing is encrypted, though commands need the code that the menu shows.

THIS VERSION
  This is a development version, made for the PSP-2000 and PSP-3000. The PSP-1000 is experimental, the PSP Go, the PSP Street and the PS Vita are untested.
  New in 0.1.7: faces and clothes that the camera comes close to are drawn correctly, also in scenes and right after a cut. On a PSP-1000 the game has more
  memory for battles, and the swap file has 13 MB. ffxprep.exe goes by the time of the build, not by the number.
  Measured on a real PSP-3000 at 333 MHz: about 35 rooms, three battles and six summons. Most of them reach 27 to 30 pictures a second, the camp fire at the
  beginning 25; some summons and heavy battles drop to about 20 for a moment. All other rooms and battles were tried only in an emulator.
  Standby: up to version 0.1.3 the game sometimes stopped with a fault after it. The likely cause is removed, but that is not confirmed on a PSP yet: save
  before you use it.
  Not yet tried on a real PSP: saving and Autosave, and HD movies to their end. Leave "Include the original PS2 movies" switched on
  until then: OpenSpira takes the original where an HD movie does not play.

FILES
  ffxprep.exe      the OpenSpira PSP Gamedata Prepare Tool
  OPENSPIRA        the program for the PSP
  ffmpeg-*.zip     converts the HD movies. If it is missing, the tool gets it from the internet once
  licenses         licences of OpenSpira and of the software in it
  debug            only for the developers; HARDWARE_TEST.md lists what still has to be tried on a real PSP (in German)

ON THE MEMORY STICK (PSP/GAME/OPENSPIRA)
  EBOOT.PBP, OpenSpira.prx     starts OpenSpira; OpenSpira for the European discs. Those for the USA and International are in data
  modules, data                parts of OpenSpira; they belong to exactly this version
  config                       your settings (settings.ini)
  gamedata                     the game's files, a folder for each disc, and in movies the HD movies, made from your files by ffxprep.exe
  saves, memorycards           your saves
  logs                         reports of faults and tests; they can be deleted at any time
  Capitals in the names of your folders do not matter: Config or Saves of an older version stay as they are.

CREDITS
  This port would not have been possible without khasinski: Chris Hasiński and the contributors of the Final Fantasy X decompilation turned
  the program of the PlayStation 2 game back into readable C code. OpenSpira-PSP is that code, compiled for the PSP. Thank you!
    https://github.com/khasinski/final-fantasy-x-decomp

  Thanks also to:
    pspdev, PSPSDK and newlib              the tools and libraries for PSP programs
    m-c/d (mcidclan)                       psp-media-engine-reload: Media Engine
    the uOFW team                          how the PSP's firmware works
    J. Forshaw, crazyc, mrbrown            first knowledge about the Media Engine (PSPSDK sample, melib)
    the makers of ARK-5 and psp-cfw-sdk    the custom firmware and its interfaces
    pspdev vfpu-docs, davidgf.net          the fault of the PSP-1000's processor, for the way around it
    yutamago and the ffx-rust contributors the format of the disc's compressed files
    FFmpeg, x264 and gyan.dev              the conversion of the movies
    .NET, DejaVu Fonts                     the Windows tool; the launcher's letters
  Their licences are in the folder licenses.

Final Fantasy X is a trademark of Square Enix. OpenSpira has no connection with Square Enix or Sony.
