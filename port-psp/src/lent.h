/* The 4 MB that the system lends to a program (sceKernelVolatileMem...): a PSP-1000 has no other memory for what the renderer can make again. At standby and for its
 * own dialogs the system needs them back, and what was in them is gone. */
#pragma once

void lent_init(void);           /* only on a PSP-1000; before the renderer takes its memory */
void *lent_start(void);         /* all of it, before anybody has a part */
void *lent_memory(int size);    /* whole lines of the cache; 0 = there are none, or not so many */
void lent_sleep(int on);        /* as lent_back, for a standby: what is in the memory goes to the swap file and comes back, if there is one (swap.h) */
void lent_rest(int on);         /* the thread that draws waits for the next picture (1), and goes on (0): only in between can the memory go */
void lent_back(int on);         /* 1 = back to the system, 0 = taken again; as often. From the standby's thread, or from the one that draws after lent_rest(1) */
void lent_end(void);            /* the program ends */
