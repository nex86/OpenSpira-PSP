/* Shared by mefirm.prx (kernel) and the sound module: who has the Media Engine. */
#pragma once

typedef struct { /* in the program's memory */
    volatile int hold;  /* the PSP goes to standby or changes its clock: the Media Engine must not start now */
    volatile int stops; /* so often it was stopped for that */
    volatile unsigned *go, *done; /* uncached, equal = the sound's program has nothing to do. Else its data is half in its cache */
    int mhz;            /* of the PLL, for the firmware's program */
    unsigned code[12];  /* the start of the firmware's function if it does not look as expected */
} MeFirm;

int meFirmAway(MeFirm *m); /* the firmware lets go of the Media Engine: meboot.prx may start another program. < 0 = it must not */
int meFirmBack(MeFirm *m); /* the firmware's own program runs again, for movies, music and dialogs of the system. < 0 = it does not */
