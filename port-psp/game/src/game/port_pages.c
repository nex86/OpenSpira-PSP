/* The menus' pages that are pictures, as ffxprep.exe has made them for the PSP's wide screen (port). Each takes the place of the disc's page in memory before the
 * game sends it to the GS: 480 x 272 points at the upper left of its 512 x 416. Without PSP.BIN all stays as it is on the disc, stretched. */
#include "common.h"

#define PAGE 0x45474150 /* "PAGE", src/psp_bin.h */
#define W 480
#define H 272
#define BYTES (512 * H)

int psp_bin_read(u32 kind, u32 key, void *to, int room);
#include <string.h>
void *TOGetClutPackAdrs(void);

int port_page_w = 512, port_page_h = 416;
static u32 s_sheets; /* bit n: sheet n of the help is one of PSP.BIN */

/* Its colors are in the picture of all palettes, 64 x 64, which the game sends again and again: 16 x 16 at (16, 16) */
void port_page_map(void *image)
{
    static u32 disc[256];
    u32 *colors = (u32 *)TOGetClutPackAdrs() + 16 * 64 + 16;
    int y, on = psp_bin_read(PAGE, 0x121700, image, 512 * 416) == 1024 + BYTES;

    for (y = 0; y < 16; y++) {
        if (port_page_w == 512) {
            memcpy(disc + y * 16, colors + y * 64, 64);
        }
        memcpy(colors + y * 64, on ? (u32 *)image + y * 16 : disc + y * 16, 64);
    }
    if (on) {
        memmove(image, (u8 *)image + 1024, BYTES);
    }
    port_page_w = on ? W : 512;
    port_page_h = on ? H : 416;
}

int port_page_map_x(int x)
{
    return port_page_w == 512 ? x : 256 + ((x - 256) * 34 + (x < 256 ? -22 : 22)) / 45;
}

void port_page_sheets(int group, int file, void *textures)
{
    int i, count = ((int *)textures)[1];

    s_sheets = 0;
    for (i = 0; i < count && i < 8; i++) {
        int *entry = (int *)textures + 4 + i * 4;

        if (entry[0] >> 16 >= 416 && psp_bin_read(PAGE, group << 16 | file << 8 | i, (u8 *)textures + entry[3], 512 * 416) == BYTES) {
            s_sheets |= 1 << i;
        }
    }
}

/* the whole page: from, to in both directions */
void port_page_rect(int sheet, short *rect)
{
    if (s_sheets >> sheet & 1 && rect[0] == 0 && rect[2] == 0 && rect[1] == 511 && rect[3] == 415) {
        rect[1] = W - 1;
        rect[3] = H - 1;
    }
}

/* the picture of the keys that has just been read, with the PSP */
void port_page_keys(int key, void *picture)
{
    psp_bin_read(PAGE, key, picture, 512 * 512);
}
