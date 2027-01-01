/* iopsound.prx on the PSP: two threads, the audio output and the Media Engine.
 *
 *   render thread   output, volumes and the sound of a movie; asks the Media Engine for the buffers or makes them itself
 *   loader thread   everything that comes from the disc
 *
 * The Media Engine makes whole buffers: commands, sequencer and synthesis (blocks()), one while the one before waits for the output. All
 * that these use belongs to it meanwhile and is in no line of the main CPU's cache that this one writes; os_own() waits until it is ready, and empties
 * the cache before and after. In between, its own cache is empty. The rest (Shared in iops.c, MeBox) goes past both caches.
 * The start, the check that it lives and the marker file for a start that froze the console are those of the player (src/me.c, src/player.c), its
 * meboot.prx is used as it is. Before the first start mefirm.prx makes the firmware let go of the Media Engine; second_cpu(0) gives it back. */
#include "system.h"
#include "../mefirm/mefirm.h"
#include "../src/model.h"
#include "../src/paths.h"
#include <pspaudio.h>
#include <pspiofilemgr.h>
#include <pspkernel.h>
#include <psppower.h>

PSP_MODULE_INFO("IOPSOUND", 0, 2, 0);
PSP_NO_CREATE_MAIN_THREAD();

#define BLOCKS 2                       /* of 200 frames in a buffer: 8.3 ms */
#define FRAMES (SPU_BLOCK * BLOCKS)
#define BUFFERS 4                      /* one plays, two wait, one is being made */

int ffxMeStart(void *entry, void *arg, void *stack, int variant);
int ffxMeHalt(void);
int ffxMeStage(void);

static union { Spu spu; } __attribute__((aligned(64))) s_spu;
static s32 s_mix[SPU_BLOCK * 2] __attribute__((aligned(64)));
static s16 s_out[BUFFERS][FRAMES * 2] __attribute__((aligned(64)));
static IopsLink *s_link;
static u32 s_stack;                    /* bytes for each thread and for the Media Engine */

static SceUID s_render = -1, s_loader = -1;
static SceUID s_own;                   /* held by the render thread while it makes a buffer, else by who changes tables or the ME */
static SceUID s_wake;                  /* the loader has something to do */
static SceUID s_disc;                  /* held during a read, and by pause */
static volatile int s_quit, s_paused;

/* ------------------------------------------------------------------ Media Engine */
typedef struct { /* uncached on both sides */
    volatile u32 go, done;             /* number of the last buffer that was asked for, that is ready */
    volatile u32 beat, us;             /* rounds of its loop; time that it worked */
    s16 *out;
    volatile int level[3], leveled;    /* new volumes */
} MeBox;
static union { MeBox box; } __attribute__((aligned(64))) s_box;
static u8 *s_meStack;
#define SYSTEM_TIME (*(volatile u32 *)0xbc600000) /* us; only the kernel and the Media Engine can read it there */
#define BOX ((MeBox *)os_uncached(&s_box))
static int s_me;                       /* it renders */
static int s_meWanted;                 /* it shall: for the end of a pause */
static volatile int s_marker;          /* the file exists; 2 = it can go */
static MeFirm s_firm __attribute__((aligned(64)));
static int s_away;                     /* the firmware has let go of it */
static int s_stops;                    /* s_firm.stops when it started */

/* on either CPU: FRAMES frames */
static void blocks(s16 *out)
{
    for (int n = 0; n < BLOCKS; n++) {
        iops_tick();
        spu_render(&s_spu.spu, s_mix);
        iops_mix(s_mix, SPU_BLOCK);
        for (int i = 0; i < SPU_BLOCK * 2; i++) *out++ = (s16)(s_mix[i] < -32768 ? -32768 : s_mix[i] > 32767 ? 32767 : s_mix[i]);
    }
}

int os_remote(void)
{
    char here;
    return (u32)&here - (u32)s_meStack < s_stack;
}

/* the Media Engine's whole data cache: write back and forget */
static inline void me_forget(void)
{
    __asm__ volatile("sync" : : : "memory");
    for (u32 i = 0; i < 8192; i += 64) __asm__ volatile("cache 0x14, 0(%0)\n cache 0x14, 0(%0)" : : "r"(i));
    __asm__ volatile("sync" : : : "memory");
}
void os_refresh(void) { if (os_remote()) me_forget(); }

/* no system calls and no C library beyond memcpy and memset in here, and in all that it calls */
static void me_main(void *arg)
{
    MeBox *b = os_uncached(arg);
    u32 last = b->go, from;
    for (;;) {
        b->beat++;
        if (b->go == last) {
            for (volatile int i = 0; i < 200; i++) {} /* leave the bus to the main CPU */
            continue;
        }
        last = b->go;
        from = SYSTEM_TIME;
        if (b->leveled) {
            const int level[3] = {b->level[0], b->level[1], b->level[2]};
            iops_levels(level);
            b->leveled = 0;
        }
        blocks(b->out);
        me_forget();
        b->us += SYSTEM_TIME - from;
        b->done = last;
    }
}

static const char *file(char path[300], const char *name) /* in the program's folder */
{
    size_t n = strlen(s_link->host.folder);
    if (n > 280) n = 0;
    memcpy(path, s_link->host.folder, n);
    strcpy(path + n, name);
    return path;
}
#define MARKER "me_test.tmp" /* not in modules/: a version before December 2026 looks for it here, too */

static void marker_remove(void)
{
    char path[300];
    sceIoRemove(file(path, MARKER));
    s_marker = 0;
}

static int me_module(void) /* 0 = there is a Media Engine, and the modules that start it are here */
{
    static const char *const names[] = {PATH_MODULE("meboot"), PATH_MODULE("mefirm")};
    static int state = 1;
    char path[300];
    int out = 0, r = 0;
    if (state <= 0) return state;
    if (psp_vita()) {
        s_link->host.log("sound: a PS Vita, no Media Engine\n");
        return state = -1;
    }
    if (sceIoDevctl("kemulator:", 3, NULL, 0, &out, sizeof out) >= 0) {
        s_link->host.log("sound: an emulator, no Media Engine\n");
        return state = -1;
    }
    SceKernelLMOption option = {.size = sizeof option, .mpidtext = PSP_MEMORY_PARTITION_KERNEL, .mpiddata = PSP_MEMORY_PARTITION_KERNEL,
                                .access = 1};
    for (int i = 0; i < 2 && r >= 0; i++) {
        r = sceKernelLoadModule(file(path, names[i]), 0, &option);
        if (r >= 0) r = sceKernelStartModule(r, 0, NULL, NULL, NULL);
        if (r < 0) s_link->host.log("sound: no Media Engine, %s: %08x\n", names[i], (unsigned)r);
    }
    return state = r < 0 ? -1 : 0;
}

static void marker_make(void)
{
    char path[300];
    const SceUID f = sceIoOpen(file(path, MARKER), PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777);
    if (f >= 0) sceIoClose(f);
    s_marker = 1;
}

static int firmware_away(void)
{
    if (s_away) return 1;
    const int r = meFirmAway(&s_firm);
    if (r < 0) {
        const unsigned *c = s_firm.code;
        s_link->host.log("sound: no Media Engine, the firmware keeps it: %d, %08x %08x %08x %08x %08x %08x\n", r, c[0], c[1], c[2], c[3], c[4], c[5]);
        s_link->host.log("sound: %08x %08x %08x %08x %08x %08x\n", c[6], c[7], c[8], c[9], c[10], c[11]);
        return 0;
    }
    return s_away = 1;
}

/* the sound has left it: the firmware's own program runs there again. < 0 = it does not */
static int firmware_back(void)
{
    if (!s_away) { /* it never left; but its program must know the movies' profile */
        if (!me_module()) meFirmBack(&s_firm);
        return 0;
    }
    marker_make();
    s_firm.mhz = scePowerGetBusClockFrequencyInt() * 2;
    const int r = meFirmBack(&s_firm);
    marker_remove();
    s_away = r < 0;
    s_link->host.log("sound: the firmware has the Media Engine: %08x\n", (unsigned)r);
    return r;
}

/* waits for what it was asked for; 0 = that will not come */
static int me_ready(void)
{
    MeBox *b = BOX;
    for (int i = 0; b->done != b->go; i++) {
        if (s_firm.stops != s_stops) return 0; /* stopped for a standby or another clock: it starts again afterwards */
        if (i == 400) {
            s_link->host.log("sound: the Media Engine stopped at step %x, the main CPU goes on\n", (unsigned)ffxMeStage());
            s_meWanted = 0;
            return 0;
        }
        sceKernelDelayThread(250);
    }
    return 1;
}

/* with s_own */
static void me_leave(void)
{
    if (!s_me) return;
    me_ready();
    ffxMeHalt();
    s_me = 0;
    sceKernelDcacheWritebackInvalidateAll();
    if (s_marker) s_marker = 2;
}

/* with s_own */
static int me_take(void)
{
    int stage[2];
    if (s_me) return 1;
    s_stops = s_firm.stops;
    if (!s_away || s_firm.hold) return 0;
    for (int attempt = 0; attempt < 2; attempt++) {
        MeBox *b = BOX;
        b->done = b->go;
        sceKernelDcacheWritebackInvalidateAll();
        const u32 beat = b->beat;
        const int r = ffxMeStart(me_main, &s_box, s_meStack + s_stack, 1 /* never 0: see player/kernel/stub.S */);
        for (int i = 0; r >= 0 && i < 40; i++) {
            sceKernelDelayThread(1000 + i * 500);
            if (b->beat - beat > 2) return s_me = 1;
            if (s_firm.stops != s_stops) return 0; /* stopped again: later */
        }
        stage[attempt] = r < 0 ? r : ffxMeStage();
        ffxMeHalt();
    }
    s_link->host.log("sound: the Media Engine does not answer, steps %x/%x\n", (unsigned)stage[0], (unsigned)stage[1]);
    return s_meWanted = 0;
}

static int second_cpu(int on)
{
    char path[300];
    SceIoStat stat;
    int r = on;
    if (on && !s_me) {
        if (me_module()) return 0;
        file(path, MARKER);
        if (!s_marker && sceIoGetstat(path, &stat) >= 0) {
            s_link->host.log("sound: the last start of the Media Engine did not end well (%s): main CPU\n", path);
            return 0;
        }
        if (!s_paused) marker_make(); /* in a standby it starts later, and if the PSP is switched off instead the file must not be there */
        if (!firmware_away()) {
            marker_remove();
            return 0;
        }
    }
    sceKernelWaitSema(s_own, 1, NULL);
    s_meWanted = on;
    if (!on) me_leave();
    else if (!s_paused && !me_take()) r = s_meWanted; /* still 1: it comes when the standby or the change of the clock is over */
    sceKernelSignalSema(s_own, 1);
    if ((!r || !s_me) && s_marker) marker_remove();
    return on ? r : firmware_back();
}

/* ------------------------------------------------------------------ rendering */
static struct { u32 blocks, cpu, most, gaps; } s_stat;

/* asks the Media Engine for the next buffer; 0 = it does not run */
static int ask(s16 *out)
{
    MeBox *b = BOX;
    if (s_me && s_firm.stops != s_stops) me_leave();
    if (s_meWanted && !s_me) me_take();
    if (!s_me || s_firm.hold) return 0;
    for (u32 at = (u32)out; at < (u32)out + sizeof *s_out; at += 64) __asm__ volatile("cache 0x1b, 0(%0)" : : "r"(at) : "memory");
    __asm__ volatile("sync" : : : "memory");
    b->out = out;
    b->go++;
    return 1;
}

static void new_levels(void)
{
    static int level[3];
    if (level[0] == s_link->level[0] && level[1] == s_link->level[1] && level[2] == s_link->level[2]) return;
    for (int i = 0; i < 3; i++) level[i] = s_link->level[i];
    if (s_me) {
        for (int i = 0; i < 3; i++) BOX->level[i] = level[i];
        BOX->leveled = 1;
    } else iops_levels(level);
}

/* the main CPU's part of a buffer that is ready */
static void finish(s16 *out)
{
    static s16 movie[FRAMES * 2];
    if (s_link->host.movie && s_link->host.movie(movie, FRAMES)) {
        for (int i = 0; i < FRAMES * 2; i++) {
            const int v = out[i] + (movie[i] * s_link->level[IOPS_MOVIES] >> 8);
            out[i] = (s16)(v < -32768 ? -32768 : v > 32767 ? 32767 : v);
        }
    }
    static int all = 256; /* no click when it changes */
    const int wanted = s_link->level[IOPS_ALL], mono = s_link->mono;
    if (all != 256 || wanted != 256 || mono) {
        for (int i = 0; i < FRAMES * 2; i += 2) {
            if ((i & 7) == 0) all += all < wanted ? 1 : all > wanted ? -1 : 0;
            int l = out[i] * all >> 8, r = out[i + 1] * all >> 8;
            if (mono) l = r = (l + r) >> 1;
            out[i] = (s16)l;
            out[i + 1] = (s16)r;
        }
    }
}

static int render_thread(SceSize size, void *args)
{
    (void)size;
    (void)args;
    int asked = 0;
    for (int n = 0; !s_quit; n = (n + 1) % BUFFERS) {
        const u32 t0 = sceKernelGetSystemTimeLow();
        u32 waited = 0;
        int quiet = 0;
        if (!asked || !me_ready()) {
            sceKernelWaitSema(s_own, 1, NULL);
            waited = sceKernelGetSystemTimeLow() - t0;
            if (asked) me_leave();
            quiet = s_paused;
            if (quiet) memset(s_out[n], 0, sizeof s_out[n]);
            else {
                if (s_me) me_leave(); /* it was not asked, because a standby or another clock comes */
                new_levels();
                blocks(s_out[n]);
            }
            sceKernelSignalSema(s_own, 1);
        }
        iops_after();
        if (!quiet) finish(s_out[n]);
        const u32 t1 = sceKernelGetSystemTimeLow();
        sceKernelWaitSema(s_own, 1, NULL);
        waited += sceKernelGetSystemTimeLow() - t1;
        asked = 0;
        if (!s_paused) {
            new_levels();
            asked = ask(s_out[(n + 1) % BUFFERS]);
        }
        sceKernelSignalSema(s_own, 1);
        const u32 us = sceKernelGetSystemTimeLow() - t0;
        s_stat.blocks += BLOCKS;
        s_stat.cpu += us - waited;
        if (us > s_stat.most) s_stat.most = us;
        if (sceAudioSRCOutputBlocking(PSP_AUDIO_VOLUME_MAX, s_out[n]) < 0) sceKernelDelayThread(IOPS_BUFFER_US);
        if (us > 2 * IOPS_BUFFER_US) s_stat.gaps++; /* what the hardware had was played before */
    }
    return 0;
}

static void stats(IopsStats *s)
{
    memset(s, 0, sizeof *s);
    s->sound = s_stat.blocks * 1000 / 240;
    s->cpu = s_stat.cpu;
    s->most = s_stat.most;
    s->gaps = s_stat.gaps;
    static u32 before;
    const u32 now = BOX->us;
    s->second_cpu = now - before;
    before = now;
    s->on_second_cpu = s_me;
    s_stat.blocks = s_stat.cpu = s_stat.most = 0;
    iops_usage(s);
}

/* ------------------------------------------------------------------ what iops.c needs */
void os_wake_loader(void) { sceKernelSignalSema(s_wake, 1); }
void os_wait_loader(void)
{
    SceUInt limit = 1000000; /* then a look at the marker's file */
    sceKernelWaitSema(s_wake, 1, &limit);
}
void os_sleep(int us) { sceKernelDelayThread((SceUInt)us); }
void os_own(int on)
{
    if (on) {
        sceKernelWaitSema(s_own, 1, NULL);
        if (s_me && !me_ready()) me_leave();
    }
    if (s_me) sceKernelDcacheWritebackInvalidateAll();
    if (!on) sceKernelSignalSema(s_own, 1);
}
void iop_spu_sync(const void *p, u32 size)
{
    if (os_remote()) return; /* the end of the buffer does it */
    if (size > 32768) sceKernelDcacheWritebackInvalidateAll();
    else sceKernelDcacheWritebackInvalidateRange(p, size);
}

static int read_disc(int64_t position, void *buffer, int size)
{
    sceKernelWaitSema(s_disc, 1, NULL);
    const int r = s_quit ? 0 : s_link->host.read(position, buffer, size);
    sceKernelSignalSema(s_disc, 1);
    return r;
}

static int loader_thread(SceSize size, void *args)
{
    (void)size;
    (void)args;
    while (!s_quit) {
        iops_loader();
        if (s_marker == 2 || (s_marker == 1 && s_me && BOX->done > 5 * 240 / BLOCKS)) marker_remove(); /* it works */
    }
    return 0;
}

/* ------------------------------------------------------------------ */
static void module_pause(int on)
{
    if (on == s_paused) return;
    if (on) sceKernelWaitSema(s_disc, 1, NULL);
    sceKernelWaitSema(s_own, 1, NULL);
    s_paused = on;
    if (on) me_leave();
    else if (s_meWanted) me_take();
    sceKernelSignalSema(s_own, 1);
    if (on && s_marker == 2) marker_remove(); /* it was stopped in order, and the PSP may be switched off now */
    if (!on) sceKernelSignalSema(s_disc, 1);
}

static void stop(void)
{
    SceUInt timeout = 200000;
    if (s_quit) return;
    s_quit = 1;
    sceKernelWaitThreadEnd(s_render, &timeout);
    if (s_me) me_ready();
    if (s_me) { /* the threads may hang, but the Media Engine must not run on in memory that is given back */
        ffxMeHalt();
        s_me = 0;
    }
    if (s_marker) marker_remove();
    sceKernelDelayThread(BUFFERS * IOPS_BUFFER_US); /* until the output has played what it got */
    sceAudioSRCChRelease();
}

int module_start(SceSize size, void *args)
{
    static IopsHost host;
    int r;
    if (size < sizeof(IopsLink *)) return 1;
    s_link = *(IopsLink **)args;
    host = s_link->host;
    host.read = read_disc;
    s_own = sceKernelCreateSema("iops own", 0, 1, 1, NULL);
    s_wake = sceKernelCreateSema("iops wake", 0, 0, 0x7fff, NULL);
    s_disc = sceKernelCreateSema("iops disc", 0, 1, 1, NULL);
    memset(BOX, 0, sizeof(MeBox));
    s_firm.go = (volatile unsigned *)&BOX->go;
    s_firm.done = (volatile unsigned *)&BOX->done;
    s_stack = s_link->size.stack;
    const u32 bytes = s_stack + iops_memory(&s_link->size);
    const SceUID block = sceKernelAllocPartitionMemory(PSP_MEMORY_PARTITION_USER, "iopsound", PSP_SMEM_Low, bytes + 64, NULL);
    if (block < 0) {
        host.log("sound: no memory, %u KB: %08x\n", (unsigned)bytes / 1024, (unsigned)block);
        return 1;
    }
    s_meStack = (u8 *)(((u32)sceKernelGetBlockHeadAddr(block) + 63) & ~63u);
    memset(s_meStack, 0, bytes);
    iops_init(&host, &s_spu.spu, &s_link->size, s_meStack + s_stack);
    r = sceAudioSRCChReserve(FRAMES, SPU_RATE, 2);
    if (r < 0) {
        host.log("sound: no output: %08x\n", (unsigned)r);
        sceKernelFreePartitionMemory(block);
        return 1;
    }
    s_render = sceKernelCreateThread("iops render", render_thread, 0x12, (int)s_stack, PSP_THREAD_ATTR_USER, NULL);
    s_loader = sceKernelCreateThread("iops loader", loader_thread, 0x20, (int)s_stack, PSP_THREAD_ATTR_USER, NULL);
    if (s_render < 0 || s_loader < 0) return 1;
    s_link->rpc = iops_rpc;
    s_link->transfer = iops_transfer;
    s_link->shouts = iops_shouts;
    s_link->count = iops_count;
    s_link->second_cpu = second_cpu;
    s_link->pause = module_pause;
    s_link->stop = stop;
    s_link->stats = stats;
    sceKernelStartThread(s_render, 0, NULL);
    sceKernelStartThread(s_loader, 0, NULL);
    return 0;
}

int module_stop(SceSize size, void *args)
{
    (void)size;
    (void)args;
    stop();
    return 0;
}
