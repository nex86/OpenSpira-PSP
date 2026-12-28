/* profiler.prx: a small kernel module for measurements on the PSP. About 1000 times a second an alarm notes where the CPU was, and copies its
 * own counters (0xBC400000: clocks, stalls, cache misses). Only loaded while the program records (src/profile.c); needs custom firmware. */
#include <pspkernel.h>
#include "profiler.h"

PSP_MODULE_INFO("OpenSpiraProfiler", 0x1006, 1, 0);
PSP_NO_CREATE_MAIN_THREAD();

#define COUNTERS ((volatile u32 *)0xBC400000)
static ProfilerLink *s_link;
static u32 s_random = 1, s_running, s_code, s_data;

static SceUInt tick(void *unused)
{
    ProfilerLink *k = s_link;
    u32 at, i;

    (void)unused;
    __asm__ volatile("mfc0 %0, $14" : "=r"(at)); /* EPC: where the interrupt came */
    s_random = s_random * 1103515245 + 12345;
    if (k->stop) {
        s_running = 0;
        return 20000; /* looks again later */
    }
    for (i = 0; i < 20; i++) {
        k->last[i] = COUNTERS[i];
    }
    if (!s_running) {
        s_running = 1;
        for (i = 0; i < 20; i++) {
            k->first[i] = k->last[i];
        }
    } else {
        u32 *to = k->sample + (k->pos & (PROFILER_SAMPLES - 1)) * 2, code = k->last[13] - s_code, data = k->last[14] - s_data;

        to[0] = at;
        to[1] = (data > 0xffff ? 0xffff : data) << 16 | (code > 0xffff ? 0xffff : code);
        k->pos++;
    }
    s_code = COUNTERS[13], s_data = COUNTERS[14]; /* without this alarm's own */
    return 800 + (s_random >> 16) % 400; /* not in step with the display */
}

int module_start(SceSize size, void *args)
{
    if (size < 4) {
        return 1;
    }
    s_link = *(ProfilerLink **)args;
    COUNTERS[0] = 1;
    __asm__ volatile("sync");
    return sceKernelSetAlarm(1000, tick, 0) < 0;
}

int module_stop(void) { return 0; }
