/* Threads, semaphores, the game's cooperative tasks, the vertical blank and time on the PSP. */
#include "host.h"
#include "gfx.h"
#include "profile.h"
#include <pspkernel.h>
#include <pspdisplay.h>
#include <psprtc.h>
#include <stdio.h>
#include <string.h>

/* EE priorities 0..127 -> the PSP's user range; the order is what counts */
#define PRIORITY(p) (0x18 + (p))

void host_float_mode(void)
{
    /* FCSR: bits 0-1 = 1 round to zero, bit 24 = denormals are zero, no exception enabled */
    __asm__ volatile("ctc1 %0, $31" : : "r"(0x01000001));
}

int host_sema_create(int initial, int max) { return sceKernelCreateSema("s", 0, initial, max, NULL); }
void host_sema_delete(int id) { sceKernelDeleteSema(id); }
int host_sema_signal(int id) { return sceKernelSignalSema(id, 1); }

int host_sema_wait(int id)
{
    ProfMark m;
    int r;

    if (!prof_on || !prof_game_thread())
        return sceKernelWaitSema(id, 1, NULL);
    m = prof_begin();
    r = sceKernelWaitSema(id, 1, NULL);
    prof_end(PROF_WAIT, m);
    return r;
}

int host_sema_waiting(int id)
{
    SceKernelSemaInfo info = { .size = sizeof info };

    return sceKernelReferSemaStatus(id, &info) < 0 ? 0 : info.numWaitThreads;
}

typedef struct { void (*entry)(void *); void *arg; } Start;
static struct { SceUID id; Start start; } s_thread[24];

static int thread_main(SceSize size, void *args)
{
    Start s = *(Start *)args;

    (void)size;
    host_float_mode();
    s.entry(s.arg);
    return 0;
}

int host_thread_create(void (*entry)(void *), int priority, int stack, const char *name)
{
    unsigned i;

    for (i = 0; i < sizeof s_thread / sizeof *s_thread; i++)
        if (s_thread[i].id == 0) {
            SceUID id = sceKernelCreateThread(name, thread_main, PRIORITY(priority), stack, PSP_THREAD_ATTR_USER | PSP_THREAD_ATTR_VFPU, NULL);

            if (id < 0)
                host_fatal("thread %s: %08x", name, id);
            s_thread[i].id = id;
            s_thread[i].start.entry = entry;
            return id;
        }
    host_fatal("too many threads (%s)", name);
}

int host_thread_start(int id, void *arg)
{
    unsigned i;

    for (i = 0; i < sizeof s_thread / sizeof *s_thread; i++)
        if (s_thread[i].id == id) {
            s_thread[i].start.arg = arg;
            return sceKernelStartThread(id, sizeof(Start), &s_thread[i].start);
        }
    return -1;
}

void host_thread_delete(int id)
{
    unsigned i;

    sceKernelTerminateDeleteThread(id);
    for (i = 0; i < sizeof s_thread / sizeof *s_thread; i++)
        if (s_thread[i].id == id)
            s_thread[i].id = 0;
}

int host_thread_self(void) { return sceKernelGetThreadId(); }
void host_thread_priority(int id, int priority) { sceKernelChangeThreadPriority(id, PRIORITY(priority)); }
void host_delay(int us) { sceKernelDelayThread(us); }
uint32_t host_time_us(void) { return sceKernelGetSystemTimeLow(); }

void host_clock(HostTime *t)
{
    ScePspDateTime d;

    sceRtcGetCurrentClockLocalTime(&d);
    t->year = d.year;
    t->month = d.month;
    t->day = d.day;
    t->hour = d.hour;
    t->minute = d.minute;
    t->second = d.second;
}

/* ---------------------------------------------------------------- tasks: a thread for each, that hands over with semaphores */

#define TASKS 12
#define TASK_STACK (host_small() ? 0x4000 : 0x10000) /* 3 KB are used at most */

typedef struct { void *task; SceUID thread, run, back; int busy; } Co;
static Co s_co[TASKS];

struct SaTask;
void saTaskBody(struct SaTask *task);

static int co_main(SceSize size, void *args)
{
    Co *c = *(Co **)args;

    (void)size;
    host_float_mode();
    for (;;) {
        sceKernelWaitSema(c->run, 1, NULL);
        saTaskBody(c->task);
        c->busy = 0;
        sceKernelSignalSema(c->back, 1);
    }
    return 0;
}

static void co_begin(Co *c)
{
    c->run = sceKernelCreateSema("run", 0, 0, 1, NULL);
    c->back = sceKernelCreateSema("back", 0, 0, 1, NULL);
    c->thread = sceKernelCreateThread("task", co_main, PRIORITY(0x20), TASK_STACK, PSP_THREAD_ATTR_USER | PSP_THREAD_ATTR_VFPU, NULL);
    if (c->thread < 0)
        host_fatal("no memory for a task (%08x)", c->thread);
    sceKernelStartThread(c->thread, sizeof c, &c);
}

static Co *co_find(void *task)
{
    int i;

    for (i = 0; i < TASKS; i++)
        if (s_co[i].task == task && s_co[i].busy)
            return &s_co[i];
    return NULL;
}

/* 1 = a task that has not ended may go on at one of these addresses */
int host_thread_inside(uint32_t from, uint32_t bytes)
{
    int i;

    for (i = 0; i < TASKS; i++) {
        SceKernelThreadInfo info = { .size = sizeof info };
        const uint32_t *p;

        if (!s_co[i].busy || sceKernelReferThreadStatus(s_co[i].thread, &info) < 0) {
            continue;
        }
        for (p = info.stack; p < (const uint32_t *)((const char *)info.stack + info.stackSize); p++) {
            if (*p - from < bytes) {
                host_log("parts: task %d still has %08x\n", i, (unsigned)*p);
                return 1;
            }
        }
    }
    return 0;
}

void saHostTaskStart(struct SaTask *task)
{
    Co *c = co_find(task);
    int i;

    if (c) { /* the game freed the slot of a suspended task */
        sceKernelTerminateDeleteThread(c->thread);
        sceKernelDeleteSema(c->run);
        sceKernelDeleteSema(c->back);
        co_begin(c);
    } else {
        for (i = 0; i < TASKS && s_co[i].busy; i++) {}
        if (i == TASKS)
            host_fatal("too many tasks");
        c = &s_co[i];
        if (!c->thread)
            co_begin(c);
    }
    c->task = task;
    c->busy = 1;
}

void saHostTaskResume(struct SaTask *task)
{
    Co *c = co_find(task);

    if (!c)
        host_fatal("resume of an unknown task");
    sceKernelSignalSema(c->run, 1);
    sceKernelWaitSema(c->back, 1, NULL);
}

void saHostTaskYield(struct SaTask *task)
{
    Co *c = co_find(task);

    sceKernelSignalSema(c->back, 1);
    sceKernelWaitSema(c->run, 1, NULL);
}

/* ---------------------------------------------------------------- vertical blank of the PS2's picture */

static void (*volatile s_vsync)(void);
static volatile int s_hz = 60, s_fast, s_vsyncHold;
static volatile uint32_t s_blank; /* the time of the display's last one */
static SceUID s_vsyncThread;

/* The PSP's display has 59.94 pictures a second, as the PS2's NTSC picture. PAL's 50 are five of each six of its blanks and one more every
 * 20 seconds. So the game's pictures, each for two of the 50, change at a blank, too, and stay for two or three of the display's. */
static int vsync_main(SceSize size, void *args)
{
    int part = 0;

    (void)size;
    (void)args;
    host_float_mode();
    for (;;) {
        void (*handler)(void);

        if (s_fast)
            sceKernelDelayThread(2000);
        else
            sceDisplayWaitVblankStart();
        s_blank = host_time_us();
        gfx_blank();
        if (s_vsyncHold)
            continue;
        if (s_hz == 50 && !s_fast) {
            part += 50 * 1001; /* of 60 * 1000 */
            if (part < 60000)
                continue;
            part -= 60000;
        }
        handler = s_vsync;
        if (handler)
            handler();
    }
    return 0;
}

void host_vsync_rate(int hz) { s_hz = hz; }
int host_vsync_hz(void) { return s_hz; }
void host_vsync_fast(void) { s_fast = 1; }
void host_vsync_hold(int on) { s_vsyncHold = on; }

void host_blank(void)
{
    if (host_time_us() - s_blank > 2000) /* later than in the picture's first lines */
        sceDisplayWaitVblankStart();
}

void host_vsync_handler(void (*handler)(void))
{
    s_vsync = handler;
    if (handler && !s_vsyncThread) {
        s_vsyncThread = sceKernelCreateThread("vsync", vsync_main, 0x12, 0x2000, PSP_THREAD_ATTR_USER | PSP_THREAD_ATTR_VFPU, NULL);
        sceKernelStartThread(s_vsyncThread, 0, NULL);
    }
}
