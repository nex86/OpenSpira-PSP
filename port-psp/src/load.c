/* How busy the PSP's processors are, for DEBUG > Show > Details + Perfmon (ui.c). Nothing of it runs while that is off. */
#include "load.h"
#include "gfx.h"
#include "host.h"
#include "options.h"
#include "snd.h"
#include <pspkernel.h>

int ge_working(void);

static volatile uint32_t s_looks, s_busy;
static volatile int s_runs;

/* The GE has no counter of its own, so this looks about 900 times a second whether it draws. While it waits for the CPU's next commands it does not. The
 * pauses are not all the same, or they could keep step with the pictures. */
static int look(SceSize size, void *args)
{
    unsigned n = 1;

    (void)size; (void)args;
    while (option_show > 2) {
        n = n * 5 + 1;
        sceKernelDelayThread(800 + (n >> 8 & 511));
        s_busy += ge_working();
        s_looks++;
    }
    s_runs = 0;
    return sceKernelExitDeleteThread(0);
}

static int percent(uint32_t part, uint32_t all)
{
    const uint32_t p = all ? (uint32_t)((uint64_t)part * 100 / all) : 0;

    return p > 100 ? 100 : (int)p;
}

void load_read(Load *l, uint32_t time)
{
    static uint32_t looks, busy, idle, none, waited;
    SceKernelSystemStatus system = { .size = sizeof system };
    uint32_t free = 0;
    int sound, media;

    if (!s_runs) {
        SceUID id = sceKernelCreateThread("load", look, 0x11, 0x1000, PSP_THREAD_ATTR_USER, NULL);

        s_runs = id >= 0;
        if (id >= 0)
            sceKernelStartThread(id, 0, NULL);
    }
    snd_load(&sound, &media);
    if (sceKernelReferSystemStatus(&system) >= 0) {
        free = system.idleClocks.low - none; /* microseconds in which no thread had anything to do */
        none = system.idleClocks.low;
    }
    if (free == 0 || free > time + time / 8) /* an emulator does not count them: then all but the game's own waiting, and the sound */
        free = gfx_stats.idleTime - idle + gfx_stats.waitTime - waited, free -= free > (uint32_t)sound ? (uint32_t)sound : free;
    l->cpu = 100 - percent(free, time);
    l->ge = s_busy ? percent(s_busy - busy, s_looks - looks) : -1; /* an emulator draws at once */
    l->me = snd_on_second_cpu() ? percent(media, time) : -1;
    l->sound = sound;
    idle = gfx_stats.idleTime, waited = gfx_stats.waitTime, looks = s_looks, busy = s_busy;
}
