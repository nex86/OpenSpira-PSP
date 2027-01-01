/* The game's side of the sound module: loads it, gives it two tables from the disc, passes the commands on, tells the game when a load command is done. */
#include "snd.h"
#include "ee_mem.h"
#include "disc.h"
#include "host.h"
#include "movie.h"
#include "../iopsound/iops.h"
#include "../iopsound/irx.h"
#include "paths.h"
#include "ui.h"
#include <pspkernel.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern int g_SqsShoutPlayState, g_SqsVoicePlayFlag; /* the game's */

static IopsLink s_link;

/* the request of server 0x1001; the game has one at a time */
static struct { volatile int busy; uint32_t count; void *receive; SndEnd end; volatile void *arg; } s_standby;

static void standby(uint32_t count) /* the module has finished one more load command */
{
    int dispatch = sceKernelSuspendDispatchThread(), mine;

    mine = s_standby.busy == 1 && (int32_t)(count - s_standby.count) >= 0;
    if (mine)
        s_standby.busy = 2;
    sceKernelResumeDispatchThread(dispatch);
    if (!mine)
        return;
    *(uint32_t *)s_standby.receive = count;
    if (s_standby.end)
        s_standby.end(s_standby.arg);
    s_standby.busy = 0;
}

static int read_disc(int64_t position, void *buffer, int size)
{
    return disc_pread(position, buffer, size) != size;
}

int snd_master = 10, snd_level[4] = { 10, 10, 10, 10 }, snd_mono;

void snd_levels(void)
{
    int i;

    for (i = 0; i < 4; i++)
        s_link.level[i] = snd_master * snd_master * snd_level[i] * snd_level[i] * 256 / 10000; /* half of the way sounds like half as loud */
    s_link.mono = snd_mono;
}

void snd_quiet(int on) { s_link.level[IOPS_ALL] = on ? 0 : 256; }

static void tell(const char *what, const char *help)
{
    host_log("sound: %s %s\n", what, help);
    osd_note(what, help);
}

/* what the module needs of the disc's own sound modules. Without it all is heard, but the music has no reverb, and some effects waver in another way */
static void from_disc(IopsTables *t)
{
    static const struct { const char *path; int (*find)(const uint8_t *file, int size, IopsTables *t); const char *missing, *unknown; } modules[] = {
        { "\\IOPSOUND.IRX;1", irx_random, "Some effects sound different: IOPSOUND.IRX is missing.", "Some effects sound different: unknown IOPSOUND.IRX." },
        { "\\LIBSD.IRX;1", irx_reverb, "The music has no reverb: LIBSD.IRX is missing.", "The music has no reverb: unknown LIBSD.IRX." }
    };
    uint32_t sector, size, start = host_time_us();
    int i, good = 0;

    memset(t, 0, sizeof *t);
    for (i = 1; i < 256; i++) /* each number once */
        t->random[i] = (int8_t)(t->random[i - 1] * 141 + 3);
    for (i = 0; i < 2; i++) {
        uint8_t *file = 0;
        int there = !disc_find(modules[i].path, &sector, &size) && size < 512 * 1024 && (file = malloc(size)) &&
                    disc_pread((int64_t)sector * 2048, file, size) == (int)size;

        if (!there)
            tell(modules[i].missing, "Start ffxprep.exe again with your disc image, it adds the file.");
        else if (!modules[i].find(file, size, t))
            tell(modules[i].unknown, "Make the game data again from an unchanged disc image.");
        else
            good++;
        free(file);
    }
    host_log("sound: %d of 2 tables from the disc in %u us\n", good, (unsigned)(host_time_us() - start));
}

/* The module's memory: that of the PS2's driver, or on a PSP-1000 what the disc's data needs. Measured: a sequence has up to 55,296 bytes, a shout 22,528,
 * and the largest reverb of any music, mode 5, 44,504 bytes for each side. With 1,536 KB for the samples each of the 320 rooms has its music and all its
 * effects, but for one to three of the small banks in 205 and 326, or the music there if it comes last; 1,400 KB are too little for seven of them. Two pieces
 * at once often do not fit: then the one that plays ends before the next one is loaded (music_ends() in iops.c) */
static const IopsSizes s_full = { 0x1F5220, 0x2CF00, 0x10000, 0x31000, 0x84000, 0x10000, 0x4000 },
                       s_small = { 1536 * 1024, 0x1F000, 0xD800, 0, 0x6000, 0xAE00, 0x2000 };

int snd_samples = -1;

int snd_shouts(uint32_t sector, uint32_t size)
{
    if (!s_link.shouts || s_link.size.shouts >= size) {
        return 0;
    }
    s_link.shouts(sector, size);
    return 1;
}

void snd_init(void)
{
    IopsLink *link = &s_link;
    char path[300];
    int id, status = 0;
    IopsTables tables;

    snd_levels();
    snd_quiet(0);
    from_disc(&tables);
    s_link.host = (IopsHost){ read_disc, host_log, standby, host_dir(), movie_audio_read, &tables };
    s_link.size = (snd_samples < 0 ? host_small() : snd_samples > 0) ? s_small : s_full;
    if (snd_samples > 0)
        s_link.size.samples = snd_samples * 1024;
    snprintf(path, sizeof path, "%s" PATH_MODULE("iopsound"), host_dir());
    id = sceKernelLoadModule(path, 0, NULL);
    if (id >= 0)
        id = sceKernelStartModule(id, sizeof link, &link, &status, NULL);
    if (!s_link.rpc) {
        host_log("sound: " PATH_MODULE("iopsound") ": %08x\n", (unsigned)id);
        tell("No sound: " PATH_MODULE("iopsound") " does not start.", "Install OpenSpira again with ffxprep.exe.");
        return;
    }
    host_log("sound: on the %s\n", snd_second_cpu(1) ? "Media Engine" : "main CPU");
}

void snd_report(char *text, int size)
{
    IopsStats s = { 0 };

    if (s_link.stats)
        s_link.stats(&s);
    snprintf(text, size, "%u ms made in %u us (second CPU %u us), slowest buffer %u us, %u gaps, %u voices, %u KB loaded, %u KB free\n",
             (unsigned)s.sound, (unsigned)s.cpu, (unsigned)s.second_cpu, (unsigned)s.most, (unsigned)s.gaps, (unsigned)s.voices,
             (unsigned)s.loaded / 1024, (unsigned)s.room / 1024);
}

void snd_load(int *cpu, int *second)
{
    IopsStats s = { 0 };

    if (s_link.stats)
        s_link.stats(&s);
    *cpu = (int)s.cpu, *second = (int)s.second_cpu;
}

#ifdef SND_TRACE
static void trace(int function, const uint32_t *p, int size)
{
    static uint32_t last;
    char text[200];
    int i, n;

    if (function)
        host_log("sound: function %d %x %x\n", function, (unsigned)p[0], (unsigned)p[1]);
    for (i = 0; !function && i < size / 32; i += n, p += n * 8) {
        n = p[0] == 0x34 ? 4 : p[0] == 0x0e ? 2 : 1;
        host_log("sound: %u ms, command %02x: %d %d %d %d %d %d\n", (unsigned)host_time_us() / 1000, (unsigned)p[0], (int)p[1], (int)p[2],
                 (int)p[3], (int)p[4], (int)p[5], (int)p[6]);
    }
    if (host_time_us() - last < 5000000)
        return;
    last = host_time_us();
    snd_report(text, sizeof text);
    host_log("sound: %s", text);
}
#endif

void snd_rpc(uint32_t server, int function, const void *send, int sendSize, void *receive, int receiveSize, SndEnd end,
             volatile void *arg)
{
    if (server == 0x1001) {
        const uint32_t *request = send; /* wait, number */
        s_standby.count = request[0] && s_link.rpc ? request[1] : 0;
        s_standby.receive = receive;
        s_standby.end = end;
        s_standby.arg = arg;
        s_standby.busy = 1;
        standby(s_link.rpc ? s_link.count() : request[1]);
        return;
    }
#ifdef SND_TRACE
    if (s_link.rpc)
        trace(function, send, sendSize);
#endif
    if (s_link.rpc) {
        s_link.rpc(function, send, sendSize, receive, receiveSize);
    } else {
        if (!function) /* the game waits for the ends of shouts and voices */
            g_SqsShoutPlayState = g_SqsVoicePlayFlag = 0;
        if (receive && receiveSize > 0)
            memset(receive, 0, receiveSize);
    }
    if (end)
        end(arg);
}

int snd_busy(uint32_t server) { return server == 0x1001 && s_standby.busy; }

void snd_transfer(const void *data, uint32_t iopAddress, int size)
{
    if (s_link.transfer)
        s_link.transfer(data, iopAddress, size);
}

/* The driver's own commands, past the queue in which the game collects its own: that one and its counters stay as the game left them. */
static void command(uint32_t what, uint32_t a, uint32_t b, uint32_t c, uint32_t d, uint32_t e)
{
    const uint32_t packet[8] = { what, a, b, c, d, e };

    if (s_link.rpc)
        s_link.rpc(0, packet, sizeof packet, 0, 0);
}

void snd_hush(int on) { command(9, 2 + 4 /* 1 = the music */, on, 0, 0, 0); }
void snd_click(int n) { command(0x29, 0 /* the bank that is always there */, 0, n, 0x3F, 0x7F); }

static int s_onSecond;

int snd_on_second_cpu(void) { return s_onSecond; }

int snd_second_cpu(int on)
{
    int r = s_link.second_cpu ? s_link.second_cpu(on) : 0;

    s_onSecond = r > 0;
    return r;
}

void snd_pause(int on)
{
    if (s_link.pause)
        s_link.pause(on);
}

void snd_stop(void)
{
    if (s_link.stop)
        s_link.stop();
}
