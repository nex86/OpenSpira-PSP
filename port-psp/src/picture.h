/* The game's picture as numbers: for a PC (debug_link.c), and small as the ICON0.PNG of a save. */
#pragma once

void picture_rows(void *to, const void *from, int size);    /* from the GE's memory; whole rows of 512 pixels */

/* A save shows where the player was: the scene alone, before the game draws its fades, map and windows over it. It is taken in the step
 * that asks for the menu, which opens after it. */
extern int picture_wanted;
void picture_ask(void);
void port_menu(int menu);                   /* the game asks for this one */
int port_menu_waits(void);                  /* 1 = it stays closed for one more step, whose scene is still needed */
void picture_keep(const void *top);         /* 32-bit pixels, 512 in each row */
const void *picture_icon(int *size);        /* the kept one as a PNG of 144 x 80; NULL = there is none */
