/* A file on the memory stick for memory that somebody else needs for a while, on a PSP-1000: what the system lends, during a standby, and the figures that lie
 * where the game's menus or their programs work (game/src/game/port_store.c). Each place of the file holds one thing, whose sum stays in the memory: what comes back is the same. */
#pragma once

enum { SWAP_LENT, SWAP_MENUS, SWAP_PACKETS, SWAP_MAP, SWAP_CODE, SWAP_PAGES = SWAP_CODE + 2, SWAPS };

extern int option_swap;         /* the player's setting; it counts from the next start of the game on */

void swap_init(void *unused); /* unused: 3 MB that may have anything */           /* before the game: makes the file in its full size, so that there is room for it later. Off = it is removed */
int swap_on(void);
int swap_put(int place, const void *memory, int size); /* < 0 = it is not in the file; the memory is not changed */
int swap_get(int place, void *memory, int size);       /* < 0 = it cannot be read, or is not the same any more */
int swap_piece(int place, int at, void *memory, int size, int write); /* a part of a place that holds many things, without a sum; < 0 = it does not work */
