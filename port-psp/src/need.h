/* How much memory the program needs, in KB, free when its first code runs: for boot/boot.c, which loads it only with enough, and for the check at each start
 * (memory_check.c). Measured in the emulator with the debug line "memory <KB>"; after changes of ee_mem.c, plan.c or iopsound the numbers are measured again. */
#pragma once

#define NEED_LARGE 32768        /* a PSP with 64 MB: below that it cannot run */
#define NEED_LARGE_ALL 36352    /* ... and below that the sound is missing */
#define NEED_EXTRA 4096         /* so much less of both if the system's area 11 is free: crash/crash.c takes it */
#define NEED_SMALL_REST 4956    /* a PSP-1000: what the program takes beside the game's memory */
#define NEED_SMALL_GAME 3072    /* ... and that one: the least (SMALL_LEAST in ee_mem.c) */
#define NEED_SMALL_ALL 4352     /* ... for the large places */
#define NEED_PROGRAM 13800      /* what OpenSpira.prx itself takes, about: for PSP memory check where OpenSpira is not installed yet */
#define NEED_START 2432         /* what the program takes before its first code: the C library's memory and the stack */
#define NEED_START_SMALL 1216
