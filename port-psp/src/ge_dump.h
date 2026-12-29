/* All that the GE gets for one picture, and what the port and the game had at that moment, in one file for a PC: logs/frame_DD-MM-HH-MM-SS.dump, taken with
 * L + R + START while "Save GE framedump" is on (pad.c). tools/ge_dump.py takes it apart. The file has parts of the game in it: it is only for finding faults. */
#pragma once
#include <stdint.h>

extern int ge_dump_keys;                    /* the player's choice */
extern volatile int ge_dump_wanted;         /* 1 = the next picture */
extern int ge_dump_on;                      /* this step goes into a file: the GE gets its list only when it is complete, see prof_hold_ge */
void ge_dump_step(void);                    /* after each step of the game's thread, in its menus and movies, too */
void ge_dump_list(const uint32_t *from, const uint32_t *end); /* the GE gets these commands now, and has nothing else to do */
void ge_dump_scene(void);                   /* all that was drawn so far is the scene, without the windows over it */
void ge_dump_state(const uint32_t *at, int kind, int ctx, int prim); /* what comes to this place of the list is made from the GS registers as they are */

typedef void GeDumpSay(const char *format, ...) __attribute__((format(printf, 1, 2)));
typedef void GeDumpPut(const char *name, const void *data, uint32_t size);
void ge_dump_pictures(GeDumpSay *say);      /* gfx_ge.c */
void mem_dump(GeDumpPut *put);              /* gfx_mem.c */
