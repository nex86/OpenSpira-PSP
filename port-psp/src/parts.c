/* See parts.h. */
#include "parts.h"
#include "disc.h"
#include "ge_dump.h"
#include "host.h"
#include "options.h"
#include "paths.h"
#include "profile.h"
#include "shot.h"
#include "ui.h"
#include <pspkernel.h>
#include <psprtc.h>
#include <psputils.h>
#include <stdio.h>
#include <string.h>

/* tools/parts.py writes these at the end of the file */
typedef struct { uint32_t at, code, relocs, memory; } Head; /* the place in the file: the code with its data, then the relocations; memory: with .bss, in bytes */
typedef struct { Head part[PARTS]; uint32_t link, main; char built[24], magic[8]; } Tail; /* link: the address for which the parts, main: for which overlay_build was linked */

extern const char build_time[]; /* made by the Makefile */
extern const uint32_t overlay_build;

static SceUID s_block[PARTS];

/* 0 = it is not there; the log has the reason */
static const void *load(int n)
{
    Tail t;
    char path[300];
    uint8_t *to;
    uint32_t size = 0, move[2], *r, *end;
    int fd;

    snprintf(path, sizeof path, "%s" PATH_OVERLAYS, host_dir());
    fd = host_open(path, 0);
    if (fd < 0 || host_pread(fd, host_size(fd) - sizeof t, &t, sizeof t) != sizeof t || memcmp(t.magic, "PARTS 1", 8) || strcmp(t.built, build_time)) {
        host_log("parts: " PATH_OVERLAYS " belongs to another build\n");
        host_close(fd);
        return 0;
    }
    /* the relocations lie behind the part for a moment */
    size = t.part[n].memory > t.part[n].code + t.part[n].relocs ? t.part[n].memory : t.part[n].code + t.part[n].relocs;
    s_block[n] = sceKernelAllocPartitionMemory(PSP_MEMORY_PARTITION_USER, "part", PSP_SMEM_High, size, NULL);
    to = s_block[n] >= 0 ? sceKernelGetBlockHeadAddr(s_block[n]) : 0;
    if (!to || host_pread(fd, t.part[n].at, to, t.part[n].code + t.part[n].relocs) != (int)(t.part[n].code + t.part[n].relocs)) {
        host_log("parts: no memory for part %d, or it cannot be read\n", n);
        if (to) {
            sceKernelFreePartitionMemory(s_block[n]);
        }
        host_close(fd);
        return 0;
    }
    host_close(fd);
    move[0] = (uint32_t)to - t.link;
    move[1] = (uint32_t)&overlay_build - t.main;
    for (r = (uint32_t *)(to + t.part[n].code), end = r + t.part[n].relocs / 4; r < end; r++) {
        uint32_t *w = (uint32_t *)(to + (*r & 0xFFFFFF)), by = move[*r >> 28];

        switch (*r >> 24 & 15) {
        case 0: *w += by; break;
        case 1: *w = (*w & 0xFC000000) | (((*w << 2 & 0x0FFFFFFF) + by) >> 2 & 0x03FFFFFF); break;
        case 2: *w = (*w & 0xFFFF0000) | (*++r + by + 0x8000) >> 16; break; /* the whole address stands behind it */
        case 3: *w = (*w & 0xFFFF0000) | ((*w + by) & 0xFFFF); break;
        }
    }
    memset(to + t.part[n].code, 0, size - t.part[n].code);
    sceKernelDcacheWritebackRange(to, size);
    sceKernelIcacheInvalidateAll();
    return to;
}

static void drop(int n) { sceKernelFreePartitionMemory(s_block[n]); }

/* ---------------------------------------------------------------- the debugging connection */

int debug_way, debug_net_profile, debug_usb_kind;
char debug_text[120], debug_code[16], debug_net_address[16]; /* the address instead of the connection's own */
volatile int debug_net_anew;
static volatile int s_runs;

static int debug_thread(SceSize size, void *args)
{
    int intr, way;

    (void)size, (void)args;
    host_float_mode();
    do {
        sceKernelDelayThread(700000); /* the player may only pass this choice */
        way = debug_way;
        if (way >= DEBUG_USB) {
            const DebugPart *part = load(PART_DEBUG);

            if (part) {
                (way == DEBUG_WLAN ? part->wlan : part->usb)();
                drop(PART_DEBUG);
            } else {
                strcpy(debug_text, "Not possible: there is not enough memory, or files of another version.");
                while (debug_way == way) { /* the reason stays in the menu until the player switches it off */
                    sceKernelDelayThread(100000);
                }
            }
        }
        intr = sceKernelCpuSuspendIntr();
        s_runs = debug_way >= DEBUG_USB;
        sceKernelCpuResumeIntr(intr);
    } while (s_runs);
    return sceKernelExitDeleteThread(0);
}

void debug_net_again(void) { debug_net_anew = 1; }

/* debug_way has changed: the connection sees it and ends, and the chosen one begins */
void debug_switch(void)
{
    SceUID thread;

    if (debug_way == DEBUG_WLAN && !host_wlan()) { /* of the settings of another PSP */
        debug_way = DEBUG_OFF;
    }
    if (debug_way) {
        prof_on = 1; /* the state line has the times */
    }
    if (debug_way < DEBUG_USB) {
        return;
    }
    if (debug_way == DEBUG_WLAN && !debug_code[0]) { /* made up once, then it stays in the settings: the PC knows it again */
        u64 tick = 0;

        sceRtcGetCurrentTick(&tick);
        tick ^= (u64)sceKernelGetSystemTimeLow() << 20;
        sprintf(debug_code, "%06u", (unsigned)(disc_crc(0, &tick, sizeof tick) % 1000000));
        setting("wlan_code", debug_code);
    }
    strcpy(debug_text, debug_way == DEBUG_WLAN ? "Loading the PSP's network modules..." : "Setting up the USB port...");
    if (s_runs) {
        return;
    }
    s_runs = 1;
    /* Above the game's main thread, or nothing would answer while the game is slow or hangs; below sound, disc and vertical blank. It never runs for
     * long: it looks for data 5 to 50 times a second and waits after each piece that it sends. The network functions want 4 KB of the stack free. */
    thread = sceKernelCreateThread("debug", debug_thread, 0x30, 0x2800, PSP_THREAD_ATTR_USER, NULL);
    if (thread < 0 || sceKernelStartThread(thread, 0, NULL) < 0) {
        host_log("debug: no thread (%08x)\n", thread);
        snprintf(debug_text, sizeof debug_text, "Not possible: no thread (%08x).", thread);
        s_runs = 0;
    }
}

/* ---------------------------------------------------------------- pictures and dumps: loaded when the player presses the buttons */

volatile int shot_wanted, ge_dump_wanted;
int ge_dump_keys, ge_dump_on;
static const DumpPart *s_dump;

void shot_step(void)
{
    static const ShotPart *part;

    if (shot_wanted && !part) {
        part = load(PART_SHOT);
        if (!part) {
            shot_wanted = 0;
            osd_message("Not enough memory for a screenshot here.");
        }
    }
    if (part && !part->step()) {
        drop(PART_SHOT);
        part = 0;
    }
}

void ge_dump_step(void)
{
    if (ge_dump_wanted && !s_dump) {
        s_dump = load(PART_DUMP);
        if (!s_dump) {
            ge_dump_wanted = 0;
            osd_message("Not enough memory for a framedump here.");
        }
    }
    if (s_dump && !s_dump->step()) {
        drop(PART_DUMP);
        s_dump = 0;
    }
}

void ge_dump_list(const uint32_t *from, const uint32_t *end) { s_dump->list(from, end); }
void ge_dump_scene(void) { s_dump->scene(); }
void ge_dump_state(const uint32_t *at, int kind, int ctx, int prim) { s_dump->state(at, kind, ctx, prim); }
