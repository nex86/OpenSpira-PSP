/* The look of the game's page Config for the port's own menu: ground, bands, help bar, plates, windows, hand and letters come from the player's disc, their places
 * and colors from the game's menus (game/src/game/port_menu.c). Places are pixels of the PSP. Drawn with sceGu*, between gfx_menu_begin and gfx_menu_show. */
#pragma once
#include "../game/include/port_menu.h"
#include <stdint.h>

enum { LOOK_LINE = 14 /* from one line of a text to the next */, LOOK_HIGH = 12 /* of a letter, with its shadow 13 */ };
enum { LOOK_WHITE, LOOK_GREY, LOOK_YELLOW, LOOK_COLORS };               /* the game's palettes for texts */
enum { LOOK_NAME /* brushed, behind names */, LOOK_VALUE /* black, behind values */, LOOK_COMMANDS /* behind the row of commands at the top of the game's lists */,
       LOOK_TITLE /* behind the name of the place in the main menu */ };

/* the game's points in pixels */
static inline int look_x(int points) { return (points * 15 + 8) >> 4; }
static inline int look_y(int points) { return (points * 17 + 13) / 26; }

int look_open(void);                        /* 0 = the game has not loaded what is needed */
const struct menu_disc *look_measures(void); /* in points */
void look_begin(void);                      /* before gfx_menu_begin */

void look_page(void);                       /* ground, bands and the help bar */
void look_window(int x, int y, int w, int h); /* as behind the game's questions */
void look_plate(int kind, int x, int y, int w, int h /* only LOOK_VALUE */);
void look_rect(int x, int y, int w, int h, uint32_t left, uint32_t right); /* R, G, B, A from the lowest byte; the A 0x80 is 1 */
void look_bar(int x, int y, int w, int h, int top, int seen, int all); /* the game's scroll bar */
void look_gauge(int x, int y, int w, int part); /* part: 0 to 100; as the volumes on the page Config */
void look_text(int x, int y, int color, const char *text);
int look_width(const char *text);
int look_words(const char *text, int width, char *to, int room); /* the whole words that fit; returns where the rest begins */
void look_hand(int x, int y);               /* points at a text at this place */
void look_stroke(int x, int y, int w);      /* below a chosen word */
