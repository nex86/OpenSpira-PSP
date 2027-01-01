/* Text and boxes of the port's own menus, see ui.c */
#pragma once
#include <stdint.h>

enum { WHITE = 0xFFFFFFFF, GREY = 0xFFBDA89E, DIM = 0xFF917D73, GOLD = 0xFF73DBFF, LIGHT_RED = 0xFF7070FF, PANEL = 0xFF52291A, BAR = 0xFFA85C40, BACK = 0xFF140805 };
enum { W = 480, H = 272 };

void ui_rect(int x, int y, int w, int h, uint32_t color);
int ui_text_width(const char *text, int n);     /* n letters, -1 = all */
void ui_text_part(int x, int y, int half, uint32_t color, const char *text, int n); /* half: the size in halves, 2 = as the font is */
void ui_text(int x, int y, uint32_t color, const char *s);
void ui_text_lines(int x, int y, int w, int lines, uint32_t color, const char *s);
void ui_slider(int x, int y, int w, int part, int selected); /* part: 1 to 100 */
void ui_row(int x, int y, int w, int h, int at, int selected, int choices, const char *label, const char *value); /* at: the place of the value */
extern int ui_dim;                          /* 1: rows that cannot be used */

void osd_step(int drawn);
void osd_draw(void);
int osd_message(const char *text); /* for two seconds, at most 79 letters. 0 = none any more. Returns whether there was one */
void osd_note(const char *what, const char *help); /* over the first 15 seconds of the game: two faults at most and the last one's help; the texts are not copied */
