# OpenSpira-PSP

<p align="center">
  <img src="docs/openspira_logo.png" alt="OpenSpira logo" width="420">
</p>

<p align="center">
  A native port of the PlayStation 2 version of <b>Final Fantasy X</b> to the Sony PSP.<br>
  No emulation: the game's own code, compiled for the PSP, with a renderer written for its graphics chip.
</p>

<p align="center">
  <img src="docs/screenshots/game-1.png" alt="OpenSpira-PSP: in the game" width="480">
</p>

> **This port would not have been possible without [khasinski](https://github.com/khasinski).**
> OpenSpira-PSP is built from the [Final Fantasy X decompilation](https://github.com/khasinski/final-fantasy-x-decomp) by Chris Hasiński and its contributors, who turned the program of the PlayStation 2 game back into readable C code. Thank you!

> [!IMPORTANT]
> OpenSpira-PSP is made for the **PSP-2000 and the PSP-3000** (64 MB of memory).
> **Support for the PSP-1000 (32 MB) is new and still experimental. The game can still crash there because there is too little memory**, and it is slower. See [PSP-1000](#psp-1000-experimental).
> **Untested: PSP Go, PSP Street (E1000) and PS Vita** (with Adrenaline). The port is prepared for them, but nobody has tried it on a real one yet. See [PSP Go, PSP Street and PS Vita](#psp-go-psp-street-and-ps-vita-untested).

> [!NOTE]
> This is a development version, so expect bugs. **No copyrighted game data is included**; you need your own disc.

## What is new in 0.1.7

- **Fixed: faces and clothes that the camera comes close to.** In places with water, hidden parts such as the inside of the mouth were drawn over the face, also in scenes. After a cut to a near figure the first picture is right now, too
- **PSP-1000: more memory for the game**, so battles are less likely to stop. The menus are in the memory only while they are open, and a battle puts away what belongs to the place before it. Textures there can be a little softer
- **PSP-1000: debugging over USB**: a restart could switch the PSP off. The likely cause is removed, this is not confirmed yet

The fixes were tried in an emulator; the one for near figures is not confirmed on a real PSP yet.

## What was new in 0.1.6

- **Experimental support for the PSP-1000**, with the same program as for the other models ([more](#psp-1000-experimental))
- **PSP Go, PSP Street (E1000) and PS Vita**: prepared for, **untested** ([more](#psp-go-psp-street-and-ps-vita-untested))
- **Save and load anywhere** in the field with **L** + **Select**; the Save Spheres offer "Load", too
- **Skip scenes and movies**: press **Start**, then hold **Triangle** for two seconds
- **Advanced Config**: the menu in the game has a new page UNLOCK, and the game's own Config page has your window colors
- **Memory check** at each start: a list shows which plugins and firmware parts take memory, and what to switch off if there is too little
- **PSP memory check**: a small app of its own, in the archive as `MEMORYCHECK`. It lists the PSP's data and every plugin and module with its memory, and writes all of it to `summarize.txt` ([more](#psp-memory-check))
- **New setup** in seven steps at the first start
- **Optimized assets** (optional): smaller textures for the figures need less memory
- **Original movies** of the European discs no longer have stripes in fast scenes
- **HD movies** can also be made as PMF, the format of the PSP's games (needs two files that are not included). All discs share the converted HD movies
- **Several disc images at once** in `ffxprep.exe`
- **Language** of Final Fantasy X International can be changed in the game, without a restart
- **Graphics**: no more lines in faces and between parts of the ground
- **Changed**: 333 MHz is the highest clock now, and movies of the disc are no longer converted to MP4

## Features

- **The whole game** from your own disc (Europe, Germany, USA or International), in the PSP's 480 x 272, with the full 16:9 picture
- **30 pictures a second** as the target, at the PSP's own 333 MHz; optional 25 for PAL speed; automatic frameskip for the places that are too slow
- **Music, sound effects and voices**, calculated on the PSP's second processor (Media Engine)
- **Movies** from the disc, or in widescreen from your own copy of the HD Remaster (PC)
- **Three kinds of saves**, compatible with OpenSpira for Windows and PCSX2: memory card images, raw files, and PSP saves with picture, place, time and party in the PSP's own menu
- **Save tools** in the launcher: copy PSP saves onto memory cards and back, copy or delete the saves of a card
- **Autosave** every 5 minutes and after each boss (with PSP saves)
- **Level of detail** for the landscape, plants and objects, with adjustable distance (switched off at first)
- **Boosters**: speed 2x/4x, Supercharge, no or double random encounters, Auto-Battle
- **Cheats**: party invincible, 9999 damage, highest attributes, all items, aeons and abilities, and more
- **Free camera** to look around in the field and in battles
- **Hotkeys** for the menu, saving and loading anywhere, skipping scenes, the free camera and screenshots ([list](#hotkeys))
- **Interface made for the PSP**: menus, maps and help pages in the right proportions, the help shows the PSP's buttons, the game's Config page has volumes, Autosave, boosters and your own window colors
- **Names** typed in the game's window or with the PSP's on-screen keyboard
- **Menu in the game** (*Advanced Config*) in the look of the game's own Config page, with your window colors; its pictures and letters come from your disc
- **Brightness, contrast and gamma** with a preview of the game's picture
- **Launcher** with the pages GAME, GRAPHICS, SOUND, BOOST, TOOLS and DEBUG

## Screenshots

**The game**

| Battle | Opening |
|---|---|
| <img src="docs/screenshots/game-2.png" alt="Battle" width="400"> | <img src="docs/screenshots/game-3.png" alt="Opening" width="400"> |

| Besaid | Sphere Grid |
|---|---|
| <img src="docs/screenshots/game-4.png" alt="Besaid" width="400"> | <img src="docs/screenshots/game-spheregrid.png" alt="Sphere Grid" width="400"> |

**The game's own menu, in the right proportions**

| Main menu |
|---|
| <img src="docs/screenshots/game-menu.png" alt="Main menu" width="400"> |

**Launcher**

| Page GAME | Page GRAPHICS |
|---|---|
| <img src="docs/screenshots/launcher-game.png" alt="Page GAME" width="400"> | <img src="docs/screenshots/launcher-graphics.png" alt="Page GRAPHICS" width="400"> |

**Menu in the game** (*Advanced Config*)

| Page GAME | Page CHEATS |
|---|---|
| <img src="docs/screenshots/ingame-game.png" alt="Page GAME" width="400"> | <img src="docs/screenshots/ingame-cheats.png" alt="Page CHEATS" width="400"> |

| Page GRAPHICS | Brightness, with the game's picture |
|---|---|
| <img src="docs/screenshots/ingame-graphics.png" alt="Page GRAPHICS" width="400"> | <img src="docs/screenshots/ingame-brightness.png" alt="Brightness" width="400"> |

The pictures were taken in the emulator PPSSPP, at the PSP's own resolution.

## System requirements

| | |
|---|---|
| PSP | **PSP-2000 or PSP-3000**, firmware 6.61 with the custom firmware ARK-5. **PSP Go, PSP Street and PS Vita (with Adrenaline): untested. PSP-1000: experimental** |
| Memory stick | 5 GB of free space, or 2.5 GB without the original movies |
| Game | an ISO made from your own disc: Final Fantasy X (Europe, Australia) `SCES-50490`, (Germany) `SCES-50492`, (USA, Canada) `SLUS-20312` or International (Japan) `SLPS-25088` |
| PC, for the installation | Windows 10 or 11, 64 bits |

## Installation

1. Unpack the whole archive on the PC.
2. Connect the PSP with USB and start `ffxprep.exe` (OpenSpira PSP Gamedata Prepare Tool).
3. Choose your ISO and the memory stick. **For a PSP-1000 also tick "PSP-1000 mode".** Then press **Start**. The tool installs OpenSpira, copies the game's files, converts the movies and checks everything. The ISO is only read.
4. On the PSP: **Game > Memory Stick > OpenSpira**. The first start asks for the basic settings.

**Launcher:** hold **L** while OpenSpira starts, or press **Select** at the end of the first setup. **Triangle**, pressed twice, sets back all settings.

**Menu in the game:** hold **L**, then press **Start**, or choose *Advanced Config* on the game's Config page. *Advanced Settings Style* in the launcher brings back the simple menu.

**Final Fantasy X International:** Japanese or English, in the launcher (page GAME) or on the game's Config page.

**Update:** unpack the new version, start its `ffxprep.exe` and press **Install latest OpenSpira only**. Saves, settings and game data stay.

More about controls, saves and troubleshooting: `README.txt` in the archive.

## Hotkeys

| Hotkey | What it does |
|---|---|
| Hold **L**, then press **Start** | Opens *Advanced Config*, OpenSpira's menu with settings, boosters and cheats. |
| Hold **L**, then press **Select** | Save and load anywhere, as at a Save Sphere, as soon as you can walk around. |
| **Start** in a scene or movie, then hold **Triangle** for two seconds | Skips it. The picture is black and silent until you can walk, choose or fight; **Start** ends the skipping. Press **Start** again instead to pause as usual. |

These work only when **Hotkeys** is switched on (page GAME); it is off at first:

| Hotkey | What it does |
|---|---|
| Hold **Select**, then press **Start** | Opens *Advanced Config*, too. |
| **L** + **R** + **Select**, in any order | Saves a screenshot as `PICTURE/OPENSPIRA/screen_DD-MM-HH-MM-SS.png` (day, month, time) on the memory stick, for the XMB under *Photo*. |

With **Free Camera** switched on (page DEBUG): hold **L**, then press **Up** + **Triangle** to switch the camera on and off. It does not work in menus and movies.

**While OpenSpira starts:** hold **L** to open the launcher.

**Buttons that the PSP does not have**

| PSP | PlayStation 2 |
|---|---|
| **L**, **R** | L1, R1 |
| Hold **Select**, then **L** or **R** | L2, R2 |
| Analogue nub | left stick; also turned for Lulu's Overdrive (or press **X** repeatedly) |

**Free camera** (the game takes no other buttons meanwhile)

| Button | What it does |
|---|---|
| Analogue nub | fly |
| **Square**, **Circle** | look left, right |
| **Triangle**, **X** | look up, down |
| **R**, **L** | higher, lower |
| **Up**, **Down** | faster, slower |

## PSP-1000 (experimental)

The PSP-1000 has only half the memory of the later models. OpenSpira sees which PSP it runs on and saves memory only there; nothing changes on a PSP-2000 or PSP-3000.

- **It is experimental.** It runs on a real PSP-1000, but only a small part of the game was tried there. Most places were tried only in an emulator with 32 MB.
- **Crashes because of too little memory are still possible**, above all in large places and big battles. Save often.
- **It is slower** than on the other models. Loading can take longer, figures and places have softer textures, and in some battles a few sounds are missing.
- **Prepare the memory stick with "PSP-1000 mode"** in the `ffxprep.exe` of this version. Without it the game does not have the smaller assets that it needs.
- **Leave "Use a swap file" switched on** (launcher). It makes `swap.bin` (13 MB) in OpenSpira's folder for memory that is seldom used. The file has parts of the game in it: do not share it.
- **Switch off plugins** that you do not need. The memory check at the start shows them in red.

If it stops, please open an issue with the place in the game and the file `crash.log` or `hang.log` from `OPENSPIRA/logs`.

## PSP Go, PSP Street and PS Vita (untested)

All three give OpenSpira as much memory as the PSP-2000 and run the same program with the same settings. **Nobody has tried them on a real one yet.** If you have one, please tell us in an issue whether it works, and add the file `summarize.txt` of the [PSP memory check](#psp-memory-check).

- **PSP Go: only from a memory stick (M2).** The program, the game data, settings and saves all lie there; OpenSpira never uses the system storage. In `ffxprep.exe` choose the drive of the memory stick.
- **PSP Street:** it has no WLAN, so the debugging over WLAN is switched off there. Debugging over USB stays.
- **PS Vita:** it needs the custom firmware Adrenaline, whose PSP mode runs OpenSpira. In `ffxprep.exe` choose the folder `pspemu` on the Vita's memory card (or the place that you chose in Adrenaline) as the memory stick. The Vita has no Media Engine for programs, so the main CPU makes the sound as well, and heavy places can run slower. Whether the movies play is not known. Debugging over USB is not possible.

## PSP memory check

A small app that comes with OpenSpira and also runs without it. Copy the folder `MEMORYCHECK` from the archive to `PSP/GAME` on the memory stick and start **PSP memory check**.

- **The PSP:** model, firmware and custom firmware, clock, battery, free space on the memory stick
- **The memory:** all loaded plugins, parts of the custom firmware and modules of the PSP, each with its size, and what is left for programs
- **Suggestions:** red is what takes memory from OpenSpira and can be switched off
- **`summarize.txt`:** everything from the list, and more details, in the app's folder. It has no names, serial numbers or addresses in it, so you can add it to an issue
- **If OpenSpira does not start:** **X** compares its files and looks for the reason

It changes nothing on the PSP. The list of the modules needs a custom firmware for 6.60 or 6.61.

## Known limits

- **PSP-1000:** experimental, see above.

- **Speed:** on a real PSP-3000 at 333 MHz most of the measured places run at 27 to 30 pictures a second, the opening at the camp fire at 25. Some summons and heavy battles drop to about 20 for a moment, a few places stay below 25.
- **Tested on a real PSP so far:** about 35 rooms, three battles and six summons, with an earlier version. Everything else was tried only in an emulator.
- **Not yet tried on a real PSP:** saving and Autosave, HD movies to their end, the free camera, the brightness settings. Keep copies of your saves, and leave "Include the original PS2 movies" switched on.
- **Standby:** the game sometimes stopped with a fault after it. 0.1.4 removes the likely cause, but this is not confirmed on a real PSP yet. Save before you use it.
- **PSP Go, PSP Street and PS Vita:** untested.
- **USA and International** ran only in an emulator so far.
- Some battle effects and summons still have graphics faults.

## Source code

This repository holds the source code of the port, the same files as in `OpenSpira-PSP-0.1.7-source.zip`:

| Folder | Contents |
|---|---|
| [`port-psp`](port-psp) | the port: graphics, sound, saves, launcher, the changes to the game's code, tests |
| [`port-psp/ffxprep`](port-psp/ffxprep) | OpenSpira PSP Gamedata Prepare Tool for Windows |
| [`src`](src) | readers for the disc's files, used by the tool |

The game's code itself is not in here. It is the decompilation, in exactly the revision that [`DECOMP.txt`](DECOMP.txt) names. How to build: [`port-psp/DOKUMENTATION.md`](port-psp/DOKUMENTATION.md) (in German).

## Credits

**[khasinski/final-fantasy-x-decomp](https://github.com/khasinski/final-fantasy-x-decomp)** by Chris Hasiński and contributors (MIT) is the foundation of this port: the game's program, the battle effects and the sound driver as C code. Without this work OpenSpira-PSP would not exist.

Many thanks also to:

| Project | Used for | Licence |
|---|---|---|
| [PSPSDK](https://github.com/pspdev/pspsdk) and [pspdev](https://github.com/pspdev/pspdev), newlib, GCC | tools and libraries for PSP programs | BSD, several free licences |
| [psp-media-engine-reload](https://github.com/mcidclan/psp-media-engine-reload) by m-c/d | the start of the Media Engine | MIT |
| [uOFW](https://github.com/uofw/uofw) by the uOFW team | how the PSP's firmware works | MIT, BSD |
| PSPSDK sample `me/basic` by J. Forshaw and crazyc, melib by mrbrown | first knowledge about the Media Engine | BSD; none found for melib, no code used |
| [vfpu-docs](https://pspdev.github.io/vfpu-docs) by pspdev, [davidgf.net](https://www.davidgf.net/2010/03/04/pspvfpu/) | the fault of the PSP-1000's processor | facts only, no code used |
| ARK-5 and psp-cfw-sdk | the custom firmware, names of its functions | GPL 3 |
| [ffx-rust](https://github.com/yutamago/ffx-rust) by yutamago and contributors | the format of the disc's compressed files | MIT |
| [FFmpeg](https://ffmpeg.org) with x264, build by [gyan.dev](https://www.gyan.dev/ffmpeg/builds/) | converts the movies, separate program | GPL 3 |
| [.NET](https://github.com/dotnet/runtime) | `ffxprep.exe` | MIT |
| [DejaVu Fonts](https://dejavu-fonts.github.io/) | the launcher's letters | free, own terms |

OpenSpira's own code: MIT, [`LICENSE`](LICENSE). The licences of all parts are in the folder `licenses` of the archive and in [`port-psp/release`](port-psp/release).

Final Fantasy X is a trademark of Square Enix. OpenSpira has no connection with Square Enix or Sony.
