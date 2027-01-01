/* The start menu, the menu while playing (L + START), standby and the ways out of the program. */
#pragma once
#include <stdint.h>

void launcher_init(const char *program, const char *word); /* first of all; program: the full path of the EBOOT; word: 0, or what launcher_leave gave */
void launcher_run(void);                    /* until the player starts a game: then its disc is open, its data loaded, all is set */

void launcher_frame(void);                  /* after each shown picture, in the game's thread: the place where the menu opens */

void launcher_power(int flags);             /* the system's power callback */
void launcher_watch(void);                  /* each second */
void launcher_leave(int restart) __attribute__((noreturn)); /* 1 = to the start menu, 0 = to the system. From any thread */
void launcher_restart(void) __attribute__((noreturn)); /* the whole program, straight into the game */
void launcher_other(const char *name) __attribute__((noreturn)); /* for measurements: a program beside this one, which starts this one again */
void launcher_movie(const char *text);      /* a movie cannot be played; returns when it is to be tried again */
void launcher_skip_picture(void);           /* the next picture is black */
void launcher_page(int on);                 /* the game stands still, its sound goes on: for a dialog of the system on a PSP-1000 */
void launcher_pause(int on);                /* the game, its movie and its sound stand still while something takes long (ge_dump.c) */
int launcher_holds(void);                   /* the menu is open, or the PSP is in standby */

/* The other parts of the program fill these; launcher.c has empty ones for those that are missing.
 * pause(1) is called when the game stands still (menu, standby, end) and returns when nothing is heard, no read begins and the second CPU has
 * no work; pause(0) goes on at the same place. They come in pairs, from the game's thread or the callback thread.
 * The sound's are in snd.h. */
void mc_shutdown(void);                     /* before the program ends: the running command of the memory card has ended; a half-written save does not count */
