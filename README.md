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
> **For now OpenSpira-PSP runs only on the PSP-2000 and the PSP-3000** (64 MB of memory).
> The PSP-1000 has too little memory. The PSP Go, the PSP Street (E1000) and the PS Vita are not supported.

> [!NOTE]
> This is a development version, so expect bugs. **No copyrighted game data is included**; you need your own disc.

## Features

- **The whole game** from your own disc (Europe, Germany, USA or International), in the PSP's 480 x 272, with the full 16:9 picture
- **30 pictures a second** as the target, at the PSP's own 333 MHz; optional 25 for PAL speed; automatic frameskip for the places that are too slow
- **Music, sound effects and voices**, calculated on the PSP's second processor (Media Engine)
- **Movies** from the disc, or converted to MP4 to save space, or from your copy of the HD Remaster
- **Three kinds of saves**, compatible with OpenSpira for Windows and PCSX2: memory card images, raw files, and PSP saves with picture, place, time and party in the PSP's own menu
- **Save tools** in the launcher: copy PSP saves onto memory cards and back, copy or delete the saves of a card
- **Autosave** every 5 minutes and after each boss (with PSP saves)
- **Level of detail** for the landscape, plants and objects, with adjustable distance (switched off at first)
- **Boosters**: speed 2x/4x, Supercharge, no or double random encounters, Auto-Battle
- **Cheats**: party invincible, 9999 damage, highest attributes, all items, aeons and abilities, and more
- **Free camera** to look around in the field and in battles
- **Hotkeys** for the menu, skipping scenes, loading, the free camera, and the Save Sphere anywhere in the field ([list](#hotkeys))
- **Interface made for the PSP**: menus, maps and help pages in the right proportions, the help shows the PSP's buttons, the game's Config page has volumes, Autosave, boosters and your own window colors
- **Names** typed in the game's window or with the PSP's on-screen keyboard
- **Menu in the game** in the look of the game's own Config page, with your window colors; its pictures and letters come from your disc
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

**Menu in the game** (*Advanced Port Settings*)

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
| PSP | **PSP-2000 or PSP-3000**, firmware 6.61 with the custom firmware ARK-5 |
| Memory stick | 5 GB of free space, or 2.5 GB without the original movies |
| Game | an ISO made from your own disc: Final Fantasy X (Europe, Australia) `SCES-50490`, (Germany) `SCES-50492`, (USA, Canada) `SLUS-20312` or International (Japan) `SLPS-25088` |
| PC, for the installation | Windows 10 or 11, 64 bits |

## Installation

1. Unpack the whole archive on the PC.
2. Connect the PSP with USB and start `ffxprep.exe` (OpenSpira PSP Gamedata Prepare Tool).
3. Choose your ISO and the memory stick, then press **Start**. The tool installs OpenSpira, copies the game's files, converts the movies and checks everything. The ISO is only read.
4. On the PSP: **Game > Memory Stick > OpenSpira**. The first start asks for the basic settings.

**Launcher:** hold **L** while OpenSpira starts, or press **Select** at the end of the first setup. **Triangle**, pressed twice, sets back all settings.

**Menu in the game:** hold **L**, then press **Start**, or choose *Advanced Port Settings*, the last row of the game's Config page. *Advanced Settings Style* in the launcher brings back the simple menu.

**Final Fantasy X International:** the launcher sets the language, Japanese or English (page GAME).

**Update:** unpack the new version, start its `ffxprep.exe` and press **Install latest OpenSpira only**. Saves, settings and game data stay.

More about controls, saves and troubleshooting: `README.txt` in the archive.

## Hotkeys

The hotkeys are switched off at first. Switch on **Hotkeys** in the launcher, in the menu (page GAME) or on the game's Config page. Only the menu itself always works.
Hold the first button, then press the others.

| Hotkey | What it does |
|---|---|
| **L** + **Start** | Opens OpenSpira's menu with settings, boosters and cheats. Always works, even with Hotkeys off. |
| **Select** + **Start** | Opens the same menu. |
| **L** + **Select** | Skips a movie or scene, until you have control again, have to choose something or a battle begins. Press it again to stop skipping. |
| **R** + **Select** | Loads a save, while you walk around in the field. |
| **R** + **Start** | Save Sphere anywhere in the field: heals the party, then shows its choices, such as saving. |
| **L** + **Up** + **Triangle** | Free camera on and off. Does not work in menus and movies. |
| **L** + **R** + **Select**, in any order | Saves a screenshot as `PICTURE/OPENSPIRA/screen_DD-MM-HH-MM-SS.png` (day, month, time) on the memory stick, for the XMB under *Photo*. In battle press **Select** first, because **L** alone changes the party there. |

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

## Known limits

- **Speed:** on a real PSP-3000 at 333 MHz most of the measured places run at 27 to 30 pictures a second, the opening at the camp fire at 25. Some summons and heavy battles drop to about 20 for a moment, a few places stay below 25.
- **Tested on a real PSP so far:** about 35 rooms, three battles and six summons, with an earlier version. Everything else was tried only in an emulator.
- **Not yet tried on a real PSP:** saving and Autosave, clocks above 333 MHz, converted movies, the free camera, the brightness settings. Keep copies of your saves, and leave "Include the original PS2 movies" switched on.
- **Standby:** the game sometimes stopped with a fault after it. 0.1.4 removes the likely cause, but this is not confirmed on a real PSP yet. Save before you use it.
- **USA and International** ran only in an emulator so far.
- Some battle effects and summons still have graphics faults.

## Source code

This repository holds the source code of the port, the same files as in `OpenSpira-PSP-0.1.5-source.zip`:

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
| [psp-beyond-444mhz](https://github.com/mcidclan/psp-beyond-444mhz) by m-c/d | clocks above 333 MHz | MIT |
| [uOFW](https://github.com/uofw/uofw) by the uOFW team | how the PSP's firmware works | MIT, BSD |
| PSPSDK sample `me/basic` by J. Forshaw and crazyc, melib by mrbrown | first knowledge about the Media Engine | BSD; none found for melib, no code used |
| ARK-5 and psp-cfw-sdk | the custom firmware, names of its functions | GPL 3 |
| [ffx-rust](https://github.com/yutamago/ffx-rust) by yutamago and contributors | the format of the disc's compressed files | MIT |
| [FFmpeg](https://ffmpeg.org) with x264, build by [gyan.dev](https://www.gyan.dev/ffmpeg/builds/) | converts the movies, separate program | GPL 3 |
| [.NET](https://github.com/dotnet/runtime) | `ffxprep.exe` | MIT |
| [DejaVu Fonts](https://dejavu-fonts.github.io/) | the launcher's letters | free, own terms |

OpenSpira's own code: MIT, [`LICENSE`](LICENSE). The licences of all parts are in the folder `licenses` of the archive and in [`port-psp/release`](port-psp/release).

Final Fantasy X is a trademark of Square Enix. OpenSpira has no connection with Square Enix or Sony.
