/* The interface in its right proportions. The game draws it for 512 x 416 pixels on a picture of 4:3, here these fill 480 x 272: everything would be a third
 * too wide. So letters, symbols and pictures get narrower around one of their points, plates and lines keep their places. Port code. */
#ifndef PORT_WIDE_H
#define PORT_WIDE_H

/* Between the two all 2D of the menus' functions is drawn at 34/45 of its width around x = at. Groups inside a group belong to the outer one. */
void port_group(int at);
void port_group_end(void);
int port_group_own(int at);         /* one of its own even there, for things whose x is in its place already; port_group_back(its result) ends it */
void port_group_back(int outer);
#define PORT_MIDDLE 0x4000 /* added to at: what reaches from the left edge of the picture to the right one still does */

/* for one part of a shape (to_1FA0E8.c): a group of its own if it is a picture. 0: it is a piece of a frame */
int port_shape(int id, unsigned part, int x, int percent);

extern int port_grouped, port_at;
int port_mapped16(int x);
int port_mapped(int x);
static inline int port_x16(int x) { return port_grouped ? port_mapped16(x) : x << 4; }
static inline int port_x(int x) { return port_grouped ? port_mapped(x) : x; }
int port_back(int x);               /* port_x(port_back(x)) is x */
int port_unmapped_width(int w);     /* so wide something must be in a group to get w units on the screen */
int port_scissor(int x, int right);

/* Letters are 17/24 of their width in the PSP's pixels (src/text.c), and each starts at a whole one: the pen moves in pixels, though the game counts it in
 * its units. x + this many pixels: */
#define TEXT_W(w) (((w) * 17 + 12) / 24)
static inline int text_pen(int x, int pixels) { return ((((x * 15 + 8) >> 4) + pixels) * 16 + 15367) / 15 - 1024; }
static inline int text_width(int pixels) { return port_unmapped_width(text_pen(0, pixels)); }
void *port_letter(void *packet, int x, int y); /* TOAdpXYZ2Offset for the corner of a letter: x is never mapped */
#define TOGsLetterXYZ(x, y, ...) (g_TOPktCursor = port_letter(g_TOPktCursor, x, y))
/* where a text must start to reach from there this many pixels to the left of x */
static inline int text_left(int x, int pixels) { return port_back(text_pen(port_x(x), -pixels)); }

extern int port_number_at;          /* the damage numbers that come next belong to a fighter here */

/* the same for what an overlay draws in the middle of the picture, for GS_SCREEN_X */
#define PORT_MIDDLE16(x) ((256 << 4) + ((((x) - 256) * 24758 + 1024) >> 11))
#define PORT_SCREEN_X(x) (PORT_MIDDLE16(x) + (((2048 - 256) << 4) - 8))

/* port_pages.c: the menus' pages that are pictures */
extern int port_page_w, port_page_h;    /* so many points of the map of the world fill the screen */
void port_page_map(void *image);
int port_page_map_x(int x);
void port_page_sheets(int group, int file, void *textures);
void port_page_keys(int key, void *picture);
void port_page_rect(int sheet, short *rect);

#endif
