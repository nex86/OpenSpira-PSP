# Third-party software in OpenSpira for the PSP (folder OPENSPIRA)

OpenSpira itself: MIT licence, `OpenSpira.txt`.

| Part | Used for | Licence |
|---|---|---|
| final-fantasy-x-decomp, Chris Hasiński and contributors, https://github.com/khasinski/final-fantasy-x-decomp (revision in the sources: `port-psp/decomp.rev`) | the game's program, translated for the PSP with OpenSpira's changes: `OpenSpira.prx`, `data/overlays.bin` | MIT, `decomp.txt` |
| PSPSDK, https://github.com/pspdev/pspsdk | interfaces to the PSP's system, all PRX files | BSD, `pspsdk.txt` |
| newlib | C library | several free licences, `newlib.txt` |
| GCC's libgcc | arithmetic functions | GPL 3 with the GCC Runtime Library Exception |
| psp-cfw-sdk | names of the custom firmware's functions (import stubs only) | GPL 3, `psp-cfw-sdk.txt` |
| DejaVu Sans, Sans Bold, Sans Mono | the launcher's characters, the signs of the keys, debugging texts | `font.txt` |

## Sources of knowledge

OpenSpira's own code, written after what these projects have found out about the PSP:

| Project | Used for | Licence |
|---|---|---|
| psp-555mhz-plugin (now psp-beyond-444mhz), m-c/d, https://github.com/mcidclan/psp-beyond-444mhz | how clocks above 333 MHz are set: `clock.prx` | MIT, `psp-555mhz-plugin.txt` |
| psp-media-engine-reload, m-c/d, https://github.com/mcidclan/psp-media-engine-reload | the start of the Media Engine: `meboot.prx` | MIT, `psp-media-engine-reload.txt` |
| uOFW, the uOFW team, https://github.com/uofw/uofw | how the firmware treats the Media Engine and loads modules: `mefirm.prx`, `crash.prx`, OpenSpira Check | MIT, with parts of PSPSDK (BSD), `uofw.txt` |
| PSPSDK sample `me/basic`, J. Forshaw, crazyc | the start of the Media Engine: `meboot.prx` | BSD, `pspsdk.txt` |
| melib, mrbrown | facts about the Media Engine's registers, no code | no statement of a licence found |

`ffxprep.exe` and FFmpeg: `ffxprep.md`.
