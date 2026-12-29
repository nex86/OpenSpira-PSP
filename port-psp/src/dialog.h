/* The PSP's own dialogs over the game's picture: the on-screen keyboard and the lists of saves (sceUtility*). The game goes on behind them
 * with its music, it only gets no buttons. They are opened and asked in the game's thread and move on with each picture (gfx_ready). */
#pragma once
#include <stdint.h>

extern volatile int dialog_open;    /* the buttons are the dialog's, and no picture is left out */
void dialog_draw(void);             /* the game's picture is complete */

/* A name or a word. Texts are in the game's characters; allowed[c] != 0: the game's own window has the character c. */
extern int dialog_names;            /* the player's choice: 1 = the PSP's keyboard, 0 = the game's window */
int dialog_name(const uint8_t *allowed, const uint8_t *text, int most, int empty, const uint8_t *title); /* 1 = opened; empty: may be empty */
int dialog_name_done(uint8_t *text); /* 0 = still open, 1 = confirmed: most + 1 bytes, only allowed characters; -1 = left without */
int dialog_letters(char *out, const uint8_t *text, int room); /* the game's text as UTF-8, one line; its length */

/* Savedata folders OPSP00001<name>. Such a folder has the file DATA.BIN, which the system encrypts, beside the game's own file. */
#define DIALOG_FILE "DATA.BIN"
typedef struct {
    enum { DIALOG_LOAD, DIALOG_SAVE, DIALOG_MAKE, DIALOG_READ } kind; /* lists; or without a picture: DATA.BIN of the folder names[0] is made, read */
    char (*names)[20];              /* the last one is empty; SAVE: the first one is new */
    void *data;                     /* on a multiple of 64; LOAD, READ: comes here, with room for a multiple of 16 */
    int size;
    int fresh;                      /* SAVE: the cursor is on the first one */
    char title[128], detail[384];   /* what is saved */
    const char *icon;               /* MAKE: the path of the picture in the folder, NULL = the program's; SAVE takes that of the game (picture.h) */
} DialogSave;
int dialog_save(DialogSave *d);     /* 1 = opened; d and what it points to stay until the end */
int dialog_save_done(char *name);   /* 0 = still open, 1 = done with this folder, -1 = left without, -2 = an error, which the player has seen */
