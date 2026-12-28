/* While "Debugging" is on, all that happens goes into the log, and the log to the memory stick and to the PC: record.c. */
#pragma once
#include <stdint.h>

void record_second(void);               /* each second, in the thread of crash.c */
void record_step(int drawn);            /* after each step of the game */
void record_place(char *text, int size);
int record_at(int *n, float *at);       /* as port_place (port_keys.c), from any thread: where the player was at the last step */
void record_flush(void);                /* what is not on the memory stick yet, before the program ends */
uint32_t record_session(void);          /* a number for this start of the program */
