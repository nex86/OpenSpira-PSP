/* Memory cards. The game's own calls are the functions sceMc* of the PS2's library, declared in the game's headers; this is
 * the list of saves that its patched menus use instead of tables for 99 files (game/patches.py). */
#pragma once
#include <stdint.h>

extern int mc_regions;                           /* the lists for loading have the saves of all releases of the game */
extern int mc_slots;                             /* rows: 99 on a card; up to 500 in the mode raw, 999 in psp */
extern unsigned char mc_slot_state[], mc_slot_kb[]; /* one byte for each row, as the game's tables */
extern int mc_scan_slot;
void mc_slots_clear(int saving);                 /* before a directory listing; saving: only the disc's own saves */
void mc_slot_mark(const char *name);             /* a directory of the listing */
int mc_slot_used(int slot);
void *mc_slot_head(int slot);                    /* the first 0x40 bytes of the file, all that a list shows */
int mc_slot_read(int slot);                      /* reads them at once: 1 = good, 2 = damaged, 0 = not possible, the game reads them step by step */
int mc_slot_saved(int slot);                     /* a save was written: the new number of rows */
int mc_slot_file(int slot, void *data, int size); /* for tests: the whole file at once; 0 = good */
void mc_slots_done(void);                        /* the list is closed: its memory is free soon */
void mc_step(void);                              /* each step of the game */

/* The card images in memorycards/, for the launcher before the game starts */
enum { MC_CARD_NAME = 40 };
const char *mc_card_name(int slot);              /* the image in slot 0 or 1, valid until the next config_get; it may be missing */
int mc_cards(char (*names)[MC_CARD_NAME], int most); /* all that are there, in order; returns how many */
int mc_card_new(char *name);                     /* 0 = a formatted card of 8 MB was made; name: Mcd001.ps2, or the first one that is not there yet */

/* The launcher's page TOOLS (tools.h), also before the game starts: up to two card images are open, port 0 and 1. < 0 = error, the card is as it was. */
enum { MC_TOOL_LARGE = -300, MC_TOOL_THERE, MC_TOOL_NUMBERS }; /* and those of the library, see mc.c */
typedef struct { char folder[33], title[36]; int number, good, seconds, kb, files; } McToolSave; /* number: from 1, 0 = of another game; title: of this game the place */
typedef struct { void *data; int size; uint8_t colors[0xB0]; } McToolIcon; /* from the disc: the icon, and light and colors for icon.sys */
int mc_tool_open(int port, const char *name);
void mc_tool_close(void);
int mc_tool_free(int port);                      /* KB */
int mc_tool_saves(int port, McToolSave **list);  /* how many; the caller frees the list */
int mc_tool_read(int port, const char *folder, void *data); /* the save file of this game: 0x64F8 bytes */
int mc_tool_delete(int port, const char *folder);
int mc_tool_copy(const char *folder, char *name); /* from port 0 to port 1; name: 33 bytes, how it is called there: a save of this game gets a free number */
int mc_tool_import(int region, int wanted, const void *save, const char *place, const McToolIcon *icon); /* to port 0; its number there, the wanted one if it is free */
void mc_tool_folders(int on);                    /* savedata_step works without the game, with the saves of all releases */

/* The savedata folders of the PSP, for savedata.c: the file DATA.BIN in them is the system's copy of the save (dialog.h). */
typedef struct { int slot, own, sealed; char name[20]; } McFolder; /* name: without OPSP00001; own: with the game's file; sealed: with DATA.BIN */
int mc_folders(McFolder **list, int saving);     /* how many, the caller frees the list; -1 = another save_mode */
int mc_autosave(void *data);                     /* writes the autosave beside the game, frees data then; -1 = not now, or another save_mode */
int mc_autosaving(void);                         /* 1 = not done yet: savedata folders and the kept picture (picture.h) are in use */
int mc_folder_new(McFolder *f);                  /* one that does not exist yet; 0 = there are too many */
const char *mc_folder_file(const McFolder *f, const char *file); /* its path; NULL = the game's file */
int mc_folder_read(const McFolder *f, void *data, int size);     /* the game's file; 0 = it is there and has this size */
int mc_folder_write(const McFolder *f, const void *data, int size); /* 0 = done */
