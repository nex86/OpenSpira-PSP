/* The check of the memory at each start, on all PSPs: who has it, and is there enough for OpenSpira? See memory_check.c. */
#pragma once

enum { MEMORY_SHORT, MEMORY_TIGHT, MEMORY_ENOUGH };
extern int memory_state;                /* short: it cannot run; tight: something is missing, see memory_says() */
void memory_look(void);                 /* before the program takes more than it has at the start; writes the log */
void memory_forget(void);               /* the lists go; the state stays */
const char *memory_says(void);          /* one line for the player */

/* the list for the launcher; valid until memory_forget */
int memory_lines(void);                 /* makes it: how many lines. 0 = there is none */
int memory_head(int i);                 /* it is the head of what follows */
int memory_red(int i);                  /* it takes memory from OpenSpira, and the player can switch it off */
const char *memory_left(int i);
const char *memory_right(int i);
const char *memory_note(int i);
