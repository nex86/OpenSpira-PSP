/* What profiler.prx (kernel) and the program share: memory only, no calls. */
#pragma once
#include <stdint.h>
#define PROFILER_SAMPLES 8192 /* power of two */
typedef struct ProfilerLink {
    volatile uint32_t pos;          /* samples since the start */
    volatile int stop;              /* 1 = no more samples; 0 again: they go on */
    uint32_t *sample;               /* two words: the address that the CPU was at; the cache misses since the one before, data << 16 | instructions */
    uint32_t first[20], last[20];   /* the CPU's counters, see PspDebugProfilerRegs */
} ProfilerLink;
