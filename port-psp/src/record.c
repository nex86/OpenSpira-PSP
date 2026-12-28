/* The recording for tests on a PSP, with "Debugging" on (a connection to a PC or only the memory stick):
 *   - each second a line "state key=value ..." in the log: pictures a second, the game's speed in percent, ms of work for a step, the longest step and
 *     how many came late in this second, KB of free memory and its largest block, the clocks, the battery, the place, then the largest parts of a step's work in
 *     microseconds (their names are in profile.c)
 *   - a line for each change of the room, the battle and the buttons
 *   - the whole log in logs/record_1.log, a piece every three seconds, so that it is there when the PSP stands still for good; the ones before it
 *     are record_2.txt to record_5.txt
 * No floats are printed here: that takes memory from the C library, which a thread that made a fault may have locked. */
#include "options.h"
#include "record.h"
#include "ee_mem.h"
#include "gfx.h"
#include "host.h"
#include "profile.h"
#include "paths.h"
#include <kubridge.h>
#include <pspkernel.h>
#include <psppower.h>
#include <psprtc.h>
#include <stdio.h>
#include <string.h>

#define FILES 5

extern volatile uint8_t g_FFXVideoMode; /* the game's: 0 = 60 Hz, 1 = 50 Hz */
extern unsigned char overlay_code[];
extern const uint32_t overlay_build;
extern const char build_commit[], build_time[]; /* made by the Makefile */
int port_place(int *n, float *at);

/* where the player is, noted by the game's thread: another one must not follow the game's pointers, which may be wrong when it writes a report */
static struct { int player, n[4]; float at[3]; } s_where;

typedef struct { uint32_t steps, pictures, late, idle; } Count;
static Count s_count;
static volatile uint32_t s_longest;
static uint32_t s_saved; /* of the log, on the memory stick */

uint32_t record_session(void)
{
    static uint32_t session;

    if (!session) { /* the time of day too: the time since the PSP's start can be the same again */
        uint64_t now = sceKernelGetSystemTimeWide();

        sceRtcGetCurrentTick(&now);
        session = (uint32_t)(now * 2654435761u >> 8) | 1;
    }
    return session;
}

int record_at(int *n, float *at)
{
    memcpy(n, s_where.n, sizeof s_where.n);
    memcpy(at, s_where.at, sizeof s_where.at);
    return s_where.player;
}

void record_place(char *text, int size)
{
    int n[4], at;
    float place[3];
    int player = record_at(n, place);

    at = snprintf(text, size, "room=%d/%d story=%d", n[0], n[1], n[2]);
    if (n[3] > 0)
        snprintf(text + at, size - at, " battle=%d/%d", n[3] >> 16, n[3] & 0xFFFF);
    else if (player)
        snprintf(text + at, size - at, " at=%d,%d,%d", (int)place[0], (int)place[1], (int)place[2]);
}

/* ---------------------------------------------------------------- in the game's thread */

void record_step(int drawn)
{
    static uint32_t last;
    static int room = -1, battle = -1;
    static HostPad before;
    uint32_t now = host_time_us(), time = now - last;
    HostPad pad;
    int *n = s_where.n;

    last = now;
    s_where.player = port_place(n, s_where.at);
    s_count.steps++;
    s_count.pictures += drawn;
    s_count.idle = gfx_stats.idleTime;
    if (time > s_longest && time < 5000000)
        s_longest = time;
    s_count.late += time > (g_FFXVideoMode ? 50000 : 41667); /* a quarter more than it has */
    if (!debug_way)
        return;
    if (n[0] != room || n[3] != battle) {
        room = n[0];
        battle = n[3];
        host_log("place: room %d/%d, story %d, battle %d/%d\n", n[0], n[1], n[2], n[3] >> 16, n[3] & 0xFFFF);
    }
    host_pad(&pad);
    pad.lx = pad.lx >> 5; /* a nub never rests */
    pad.ly = pad.ly >> 5;
    pad.rx = pad.ry = 0;
    if (memcmp(&pad, &before, sizeof pad)) {
        before = pad;
        host_log("pad: %04x %d %d\n", pad.buttons, pad.lx - 4, pad.ly - 4);
    }
}

/* ---------------------------------------------------------------- in the thread of crash.c */

static void state(void)
{
    static Count old;
    static ProfSum sum;
    static uint32_t since;
    uint32_t now = host_time_us(), time = now - since;
    Count c = s_count;
    unsigned steps = c.steps - old.steps, fps = (uint64_t)(c.pictures - old.pictures) * 10000000 / time;
    unsigned work = steps && time > c.idle - old.idle ? (time - (c.idle - old.idle)) / steps / 100 : 0;
    char line[256], place[100] = "", parts[120] = "";

    if (debug_frames)
        record_place(place, sizeof place);
    prof_work(&sum, parts, sizeof parts);
    snprintf(line, sizeof line, "state fps=%u.%u speed=%u work=%u.%u longest=%u late=%u free=%d block=%d cpu=%d/%d battery=%d%s %s%s%s\n", fps / 10, fps % 10,
             (unsigned)((uint64_t)steps * 100000000 / time / (g_FFXVideoMode ? 25 : 30)), work / 10, work % 10, (unsigned)s_longest / 1000, (unsigned)(c.late - old.late),
             (int)sceKernelTotalFreeMemSize() / 1024, (int)sceKernelMaxFreeMemSize() / 1024, clock_now(), scePowerGetBusClockFrequencyInt(),
             scePowerIsBatteryExist() ? scePowerGetBatteryLifePercent() : -1, scePowerIsPowerOnline() ? "+" : "", place, steps ? " |" : "", steps ? parts : "");
    s_longest = 0;
    old = c;
    since = now;
    host_puts(line);
}

/* record_1.txt is new, the others move on */
static void first(void)
{
    char from[300], to[300];
    int i;

    snprintf(to, sizeof to, "%s" LOG_RECORD, host_dir(), FILES);
    host_remove(to);
    for (i = FILES - 1; i > 0; i--) {
        snprintf(from, sizeof from, "%s" LOG_RECORD, host_dir(), i);
        host_rename(from, to);
        strcpy(to, from);
    }
    host_log("OpenSpira " VERSION " %s, %s, session %08x, build %08x, disc %x, model %d, firmware %08x\n", build_commit, build_time, (unsigned)record_session(), (unsigned)overlay_build, ee_region,
             kuKernelGetModel() + 1, sceKernelDevkitVersion());
    host_log("debug_frame at %08x, overlay_code at %08x\n", (unsigned)debug_frame, (unsigned)overlay_code);
}

void record_flush(void)
{
    uint32_t end = log_pos, at = s_saved, n;

    if (!debug_way)
        return;
    if (end - at > LOG_SIZE)
        at = end - LOG_SIZE;
    while (at != end) {
        n = LOG_SIZE - (at & (LOG_SIZE - 1));
        n = n < end - at ? n : end - at;
        if (host_append(PATH_LOGS "record_1.log", log_ring + (at & (LOG_SIZE - 1)), n) < 0)
            break; /* it is tried again */
        at += n;
    }
    s_saved = at; /* the thread that leaves the program may be in here at the same time: then a piece is in the file twice */
}

void record_second(void)
{
    static int seconds;

    if (!debug_way)
        return;
    if (!seconds)
        first();
    state();
    if (seconds++ % 3 == 0)
        record_flush();
}
