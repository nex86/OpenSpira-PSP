/* gamedata/<disc>/PSP.BIN: the disc's pictures as ffxprep.exe has made them for the PSP's screen (ffxprep/PspBin.cs has the format). */
#pragma once
#include <stdint.h>

#define PSP_BIN_PICTURE 0x54434950 /* "PICT": 256 colors in the order of the GS, 272 lines of 512 bytes, of which 480 are seen */
#define PSP_BIN_PAGE 0x45474150 /* "PAGE": 272 lines of 512 bytes, for the map of the world (key 121700) with the colors in front; key = disc group, file, sheet */

extern int psp_bin_on;                      /* the option "Use PSP optimized assets" */

int psp_bin_open(const char *folder);       /* reads its list; the file is open only while something is read. Returns the number of entries */
int psp_bin_count(void);
int psp_bin_read(uint32_t kind, uint32_t key, void *to, int room); /* the entry's size, 0 = it is not there, or the option is off */
