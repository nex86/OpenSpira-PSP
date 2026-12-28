/* config/settings.ini, for the game and for the launcher: lines "key=value", # starts a comment line.
 *   save_mode=card   a memory card image of the PS2 in memorycards/ (as PCSX2 writes it)
 *   save_mode=raw    the plain save files in saves/<serial>/, up to 500
 *   save_mode=psp    savedata folders of the PSP in PSP/SAVEDATA/
 *   all_regions=on   the lists for loading also have the saves of other releases, see mc.c
 *   card1=Mcd001.ps2, card2=Mcd002.ps2   the images in slot 1 and 2; only the first one is made when it is missing */
#pragma once

void config_load(void);                                         /* the first time also takes the older settings.txt over */
void config_path(char *path, int size);                         /* the file that the settings came from */
const char *config_get(const char *key, const char *otherwise); /* valid until the next config_get */
int config_set(const char *key, const char *value);             /* 0 = done, only in memory */
int config_save(void);                                          /* 0 = done */

/* A file that is replaced as a whole. The new contents go to <path>~new first; whenever the power fails, the old or the new
 * file is there. file_recover puts the names right after a cut; 1 = the file exists. */
int file_commit(const char *path);
int file_recover(const char *path);
