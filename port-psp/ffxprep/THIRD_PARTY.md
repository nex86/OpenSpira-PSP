# Third-party software of OpenSpira PSP Gamedata Prepare Tool (ffxprep.exe)

## FFmpeg 9.1 (separate programs `ffmpeg.exe`, `ffprobe.exe`)

| | |
|---|---|
| Build | "9.1-essentials_build-www.gyan.dev", 64-bit static Windows build, unchanged |
| From | https://github.com/GyanD/codexffmpeg/releases/download/9.1/ffmpeg-9.1-essentials_build.zip (the same file is at https://www.gyan.dev/ffmpeg/builds/) |
| SHA-256 of the ZIP file | `b9bbbb3acece000cbeec994f856649354e52c773807841e78908374b24d658fd` |
| SHA-256 of `ffmpeg.exe` | `ed8f66cb877087a96f5bbb40a2944f0e764f2ad8870d5cb647360d912e62bc07` |
| SHA-256 of `ffprobe.exe` | `df0199f606faa88e9ad192732a7c3987acfb647663534c297772e17730611a08` |
| Licence | GNU General Public License version 3 (this build contains libx264 and other GPL parts); its `LICENSE` and `README.txt` stay next to the programs |
| Source code | https://github.com/FFmpeg/FFmpeg/commit/74e4393595 ; the README.txt of the build lists the versions of the libraries in it |
| Used for | H.264 (libx264) and AAC of the HD movies, reading the remaster's WebM files, the check of each finished file |

`ffxprep.exe` starts these programs with a command line and is not linked with them. Without them it still prepares the disc image; only the
HD Remaster's movies need them. It looks for them in this order and checks both SHA-256 sums at each start:

1. the folder `ffmpeg` next to `ffxprep.exe`,
2. its own cache `%LOCALAPPDATA%\OpenSpira\ffmpeg-9.1`,
3. the ZIP file above next to `ffxprep.exe`, which it unpacks into the cache,
4. the address above, once, into the cache.

An FFmpeg that is installed elsewhere on the computer is never used. **A package that contains the ZIP file or the two programs passes on GPL
software**: keep `LICENSE` and `README.txt` with them, and offer the source code of the build (FFmpeg and the libraries in it) as the GPL asks for.
Leaving them out of the package avoids this; the program then gets them itself.

H.264 and AAC are covered by patents in some countries. The converted files are for the player's own use.

## at3tool (not included)

Only for movies in the format PMF: Sony's encoder for ATRAC3plus, `at3tool.exe` with its `msvcr71.dll`. It is proprietary and **must not be put into a package**.
`ffxprep.exe` starts it when the user has put both files into the folder `at3tool` next to it, or directly next to it. It is not loaded from anywhere, and MP4 movies do
not need it. Tried with version 2.0.0.0 at 64, 128, 192 and 256 kbit/s.

## .NET 10 (inside `ffxprep.exe`)

Runtime, class library and Windows Forms, MIT licence, © .NET Foundation and Contributors, https://github.com/dotnet/runtime and
https://github.com/dotnet/winforms

## Readers of OpenSpira (own work)

`GameSource`, `Iso9660`, `Ps2Disc`, `Ps2Lz`, `Ps2Names`, `Ps2Table`, `Ps2FfxMovie` and `Vbf` are compiled in unchanged from
`src/OpenSpira.PS2` and `src/OpenSpira.Core`; see `THIRD_PARTY_NOTICES.md` of the repository.

## ffx-rust

The format of the disc's compressed files (`Ps2Lz`) and facts about its file table (`Ps2Table`) come from ffx-rust, https://github.com/yutamago/ffx-rust,
© 2026 the ffx-rust contributors, Apache License 2.0 or MIT; used here under the MIT licence, `ffx-rust.txt`. `Ps2Table` also follows the
final-fantasy-x-decomp (MIT, `decomp.txt`).

## Not contained

No Sony tools (UMD Stream Composer, PMF tools) and no game data. Disc images, `FFX_Data.vbf`, the prepared folder and the converted movies belong to the
user and must never be put into a package.
