/* What the port's menu in the look of the game's Config (src/look.c, src/launcher.c) takes from the game. For files with the game's headers and without. */
#pragma once

struct menu_box { short x, y, w, h; };                  /* points of the game's picture, 512 x 416 */
struct menu_place { short x, y; };
struct menu_band { struct menu_box box; unsigned left, right; };
enum { MENU_BANDS = 8 };

struct menu_disc {                      /* addresses in the PS2's memory; its texts are there from TOInit on */
    const unsigned char *font, *widths; /* 128 x 216, 4 bits: two pages of letters, 2 bits each, in cells of 14 x 18 */
    const unsigned char *sheet;         /* 256 x 256, 8 bits: windows, plates, hand */
    const unsigned *palettes;           /* 64 x 64 words: the palettes of all menus */
    const unsigned *shapes;             /* count, offsets of each, then its parts */

    /* how the game's Config is made: colors are R, G, B, A from the lowest byte, left and right */
    unsigned ground[2], window[2], name[2], value[2], help[2], help_back[2], title[2], title_back[2], hand;
    struct menu_band band[MENU_BANDS];  /* over the ground, when they have grown to their full size */
    int bands;
    struct menu_box name_plate, value_plate /* its size */, help_plate, help_back_plate, title_plate, title_back_plate;
    struct menu_place name_text, value_at, help_text, title_text;       /* from the plate each belongs to; value_at: from the name's plate */
    int step;                           /* from one row to the next */
};
int port_menu_disc(struct menu_disc *d);                /* 0: not loaded yet */
int port_colors_corners(unsigned to[4]);
extern int port_quiet;                  /* 1: in the game's pause, which has made the effects and the speech silent itself (patches.py, snd_status.c) */
extern volatile int port_menu_closed;   /* counts how often the port's menu was open: the page Config reads its rows again */
void pad_menu_request(int first);       /* src/pad.c: it opens after the next picture, as with L + START; first: on its first page */
