/* Shared by crash.prx (kernel) and src/crash.c. */
#pragma once
#include <stdint.h>

typedef struct { uint32_t r[32], lo, hi, status, bad, cause, epc, f[32], fcr31; } CrashRegs; /* the order that handler.S knows */

#define CRASH_PLACES 8
#define CRASH_SAMPLES 32
#define CRASH_EXTRA (4 << 20)
#define CRASH_MOVED 64
#define CRASH_LAST 8
#define CRASH_GE 10
typedef struct {
    uint32_t entry;                 /* where a thread goes on that made a fault; it is in user mode then, on its own stack: the firmware ends a thread
                                     * whose stack pointer lies elsewhere, and its scheduler did not survive that */
    uint32_t spin;                  /* the same for a thread without a usable stack pointer: a loop without calls */
    volatile uint32_t faults;       /* how many did; regs, thread: of the first */
    CrashRegs regs;
    volatile uint32_t low;          /* accesses near address 0 that went on (see crash_step) */
    uint32_t place[CRASH_PLACES][2]; /* the last ones: the instruction, the address */
    volatile uint32_t moves;        /* accesses that went on at a corrected address: with bit 31, or not a multiple of their size */
    volatile uint32_t moved;        /* the different instructions among them, the first CRASH_MOVED */
    struct { uint32_t at, address, count; } move[CRASH_MOVED];
    uint32_t last[CRASH_LAST][4];   /* the last faults: epc, bad, cause, status */
    volatile uint32_t want;         /* 1: the module fills sample with places where the CPU is, then sets it to 0 */
    uint32_t sample[CRASH_SAMPLES];
    uint32_t ge[CRASH_GE];          /* the GE at the same time: its state, the place in its list, the end of that, two places to return to, vertices, indices, the base; the commands PRIM and VTYPE */
    uint32_t extra;                 /* CRASH_EXTRA bytes of memory that the firmware keeps from programs and does not use, 0 = none */
    int32_t vram;                   /* the answer of the GE's driver to "4 MB of its memory, not 2": 0 = done */
    volatile uint32_t probe;        /* 1: the next fault is only an attempt to use them; it goes on behind the access, and probe is 0 */
} CrashLink;

int crash_step(CrashRegs *r, uint32_t *address); /* 1 = near address 0, 2 = at a corrected address, 0 = a real fault */
