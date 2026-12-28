/* Loading and saving with the PSP's own lists, save_mode=psp. */
#pragma once

/* For the game's save screen, once a frame. file: 0x64F8 bytes, the image of a save on the card. 0 = not possible, the game's own list is
 * used; 1 = goes on; 2 = done: saved, or the save is at file; 3 = left without. */
int savedata_step(int save, void *file, int *slot);

/* the game's side (game/src/game/port_dialogs.c) */
void port_save_pack(void *file);                                    /* the game as it is now, for slot 0 */
#define SAVE_TITLE "FINAL FANTASY X"
void port_autosave_later(void);                                     /* the player has saved or loaded: the time until the next autosave begins anew */
/* what the PSP shows of a save, UTF-8, 128 and 384 bytes: all that the game itself notes for its lists. number: from 1, 0 = not known yet, -1 = the autosave */
void port_save_text(const void *file, int number, char *title, char *detail);
