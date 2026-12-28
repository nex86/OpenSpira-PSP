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

- **The whole game** from your own PAL disc, in the PSP's 480 x 272, with the full 16:9 picture
- **30 pictures a second** as the target, at the PSP's own 333 MHz; optional 25 for PAL speed, optional automatic frameskip
- **Music, sound effects and voices**, calculated on the PSP's second processor (Media Engine)
- **Movies** from the disc, or converted to MP4 to save space, or from your copy of the HD Remaster
- **Three kinds of saves**, compatible with OpenSpira for Windows and PCSX2: memory card images, raw files, and PSP saves with picture, place, time and party in the PSP's own menu
- **Autosave** every 5 minutes and after each boss (with PSP saves)
- **Level of detail** for the landscape, plants and objects, with adjustable distance (switched off at first)
- **Boosters**: speed 2x/4x, Supercharge, no or double random encounters, Auto-Battle
- **Cheats**: party invincible, 9999 damage, highest attributes, all items, aeons and abilities, and more
- **Free camera** to look around in the field and in battles
- **Hotkeys** for the menu, skipping scenes, loading, the free camera, and the Save Sphere anywhere in the field
- **Interface made for the PSP**: menus, maps and help pages in the right proportions, the help shows the PSP's buttons, the game's Config page has volumes, Autosave, boosters and your own window colors
- **Names** typed in the game's window or with the PSP's on-screen keyboard
- **Launcher and in-game menu** with the same pages: GAME, GRAPHICS, SOUND, BOOST, CHEATS (in the game), DEBUG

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

**Menu in the game**

| Page GAME | Page CHEATS |
|---|---|
| <img src="docs/screenshots/ingame-game.png" alt="Page GAME" width="400"> | <img src="docs/screenshots/ingame-cheats.png" alt="Page CHEATS" width="400"> |

All pictures were taken with this version in the emulator PPSSPP, at the PSP's own resolution.

## System requirements

| | |
|---|---|
| PSP | **PSP-2000 or PSP-3000**, firmware 6.61 with the custom firmware ARK-5 |
| Memory stick | 5 GB of free space, or 2.5 GB without the original movies |
| Game | an ISO made from your own disc: Final Fantasy X (Europe, Australia) `SCES-50490` or (Germany) `SCES-50492` |
| PC, for the installation | Windows 10 or 11, 64 bits |

## Installation

1. Unpack the whole archive on the PC.
2. Connect the PSP with USB and start `ffxprep.exe` (OpenSpira PSP Gamedata Prepare Tool).
3. Choose your ISO and the memory stick, then press **Start**. The tool installs OpenSpira, copies the game's files, converts the movies and checks everything. The ISO is only read.
4. On the PSP: **Game > Memory Stick > OpenSpira**. The first start asks for the basic settings.

**Launcher:** hold **L** while OpenSpira starts. **Menu in the game:** hold **L**, then press **Start**.

**Update:** unpack the new version, start its `ffxprep.exe` and press **Install latest OpenSpira only**. Saves, settings and game data stay.

More about controls, saves and troubleshooting: `README.txt` in the archive.

## Known limits

- **Speed:** on a real PSP-3000 at 333 MHz most of the measured places run at 27 to 30 pictures a second, the opening at the camp fire at 25. Some summons and heavy battles drop to about 20 for a moment, a few places stay below 25.
- **Tested on a real PSP so far:** about 35 rooms, three battles and six summons, with an earlier version. Everything else was tried only in an emulator.
- **Not yet tried on a real PSP:** saving and Autosave, standby, clocks above 333 MHz, converted movies, the free camera. Keep copies of your saves, and leave "Include the original PS2 movies" switched on.
- Some battle effects and summons still have graphics faults.

## Source code

This repository holds the source code of the port, the same files as in `OpenSpira-PSP-0.1.0-source.zip`:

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
