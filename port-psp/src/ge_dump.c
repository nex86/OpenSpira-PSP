/* See ge_dump.h. The file is a row of parts, each with a head (Part), its bytes and zeros up to the next 16:
 *   text                one or more lines about the program, the place, the settings
 *   mem                 4 KB of memory at this address, as they are when the list with this number begins; what was not said is as before, at first 0.
 *                       All of the GE's memory, and of the main memory what the lists read; behind the last list all of the game's memory
 *   list                commands that the GE gets at this address. A picture has more than one if it has to wait for the GE in between
 *   state               the GS registers from which the commands at this place of the coming list were made
 *   ge_now, ge_cmd, ge_context, ge_matrices     what the port believes that the GE has, what it has, that as sceGeSaveContext gives it, and its matrices
 *   depth               the depth buffer line by line, as the port reads it
 *   scene               the list with the number "extra" begins with the scene alone
 *   end                 nothing is missing
 * The numbers of lists: 0 = before the picture, 1... = its lists, END = after it. The main memory of the lists is read past the CPU's cache, as the GE reads it. */
#include "ge_dump.h"
#include "crash.h"
#include "ee_mem.h"
#include "gfx_int.h"
#include "launcher.h"
#include "options.h"
#include "parts.h"
#include "paths.h"
#include "record.h"
#include "ui.h"
#include <pspdisplay.h>
#include <pspge.h>
#include <pspkernel.h>
#include <psppower.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

enum { PAGE = 4096, RAM = 0x08000000, RAM_PAGES = 0x4000, VRAM = 0x04000000, VRAM_PAGES = 0x400, BUFFER = 64 << 10, STRIPE = 4, END = 0xFFFF };
typedef struct { char name[16]; uint32_t at, size, extra, list; } Part;
typedef struct {
    uint8_t buffer[BUFFER] __attribute__((aligned(64)));
    uint32_t page[PAGE / 4], bar[STRIPE][SCREEN_W];
    uint32_t number[RAM_PAGES + VRAM_PAGES];    /* made from what the file has of this page, 0 = zeros */
    uint16_t seen[RAM_PAGES + VRAM_PAGES];      /* the last list for which it was looked at */
} Work;

extern const char build_commit[], build_time[]; /* made by the Makefile */
extern const uint32_t overlay_build;
int kuKernelGetModel(void);

static Work *s_work;
static SceUID s_memory;
static int s_file, s_filled, s_failed, s_held, s_list, s_look, s_stale;
static uint32_t s_size, s_draws;
static uint32_t r[256], s_vertex, s_index;      /* the GE's registers while the lists are read; where it goes on to read */
static struct GfxStats s_stats;
static char s_name[40], s_path[300], s_said[80];

/* ---------------------------------------------------------------- the file */

static void write_out(void)
{
    if (!s_failed && s_filled) {
        s_failed = host_pwrite(s_file, s_size, s_work->buffer, s_filled) != s_filled;
    }
    s_size += s_filled;
    s_filled = 0;
}

static void out(const void *data, uint32_t size)
{
    const uint8_t *from = data;

    while (size && !s_failed) {
        const uint32_t room = BUFFER - s_filled, n = size < room ? size : room;

        if (from) {
            memcpy(s_work->buffer + s_filled, from, n);
            from += n;
        } else {
            memset(s_work->buffer + s_filled, 0, n);
        }
        s_filled += n, size -= n;
        if (s_filled == BUFFER) {
            write_out();
        }
    }
}

static void part(const char *name, uint32_t at, const void *data, uint32_t size, uint32_t extra)
{
    Part p = { .at = at, .size = size, .extra = extra, .list = s_list };

    strncpy(p.name, name, sizeof p.name - 1);
    out(&p, sizeof p);
    out(data, size);
    out(0, -size & 15);
}

static void put(const char *name, const void *data, uint32_t size) { part(name, (uint32_t)data, data, size, 0); }

static void say(const char *format, ...)
{
    char text[400];
    va_list ap;

    va_start(ap, format);
    vsnprintf(text, sizeof text, format, ap);
    va_end(ap);
    part("text", 0, text, strlen(text), 0);
}

static int say_text(const char *text)
{
    part("text", 0, text, strlen(text), 0);
    return 0;
}

/* ---------------------------------------------------------------- memory */

/* once for each list; uncached: as the GE sees it */
static void page(uint32_t at, int uncached)
{
    const int i = at >= RAM ? (at - RAM) / PAGE : RAM_PAGES + (at - VRAM) / PAGE;
    const uint32_t *from = (const uint32_t *)(at | (uncached ? 0x40000000 : 0));
    uint32_t *to = s_work->page, number = 0;
    int k;

    if (s_work->seen[i] == s_look) {
        return;
    }
    s_work->seen[i] = s_look;
    for (k = 0; k < PAGE / 4; k++) {
        const uint32_t v = from[k];

        to[k] = v;
        number = ((number << 5 | number >> 27) ^ v) * 0x01000193;
    }
    if (number != s_work->number[i]) {
        s_work->number[i] = number;
        part("mem", at, to, PAGE, 0);
    }
}

/* The mirror of the GE's memory that crash.c found shows it line by line, 16 bits at a time. In some emulators no mirror does: tools/ge_dump.py puts the plain memory in order. */
static void depth(void)
{
    const volatile uint16_t *from = (const volatile uint16_t *)(crash_depth + 0x110000);
    const Part p = { "depth", (uint32_t)from, 512 * SCREEN_H * 2, 512, s_list };
    uint16_t *to = (uint16_t *)s_work->page;
    int x, y;

    out(&p, sizeof p);
    for (y = 0; y < SCREEN_H; y++, from += 512) {
        for (x = 0; x < 512; x++) {
            to[x] = from[x];
        }
        out(to, 1024);
    }
}

static void all_vram(void)
{
    const uint32_t size = sceGeEdramGetSize() == 0x400000 ? 0x400000 : 0x200000;
    uint32_t at;

    for (at = 0; at < size; at += PAGE) {
        page(VRAM + at, 1);
    }
    depth();
}

/* The GE will read this. If the CPU's cache has something else for it, the GE gets old data: a fault that no emulator has. */
static void refer(const char *what, uint32_t at, uint32_t size)
{
    uint32_t i, bad = 0, first = 0;

    if (at < 0x08400000 || at >= 0x0C000000 || size > 0x0C000000 - at) {
        if ((at < VRAM || at >= VRAM + 0x400000) && s_stale++ < 100) {
            say("odd: %s at %08x with %u bytes, list %d\n", what, (unsigned)at, (unsigned)size, s_list);
        }
        return;
    }
    if (!size) {
        return;
    }
    for (i = at & ~3; i < at + size; i += 4) {
        if (*(const volatile uint32_t *)i != *(const volatile uint32_t *)(i | 0x40000000)) {
            first = bad++ ? first : i;
        }
    }
    if (bad && s_stale++ < 100) {
        say("stale: %s at %08x with %u bytes, list %d: %u words are only in the CPU's cache, the first one at %08x\n", what, (unsigned)at, (unsigned)size, s_list, (unsigned)bad, (unsigned)first);
    }
    for (i = at & ~(PAGE - 1); i < at + size; i += PAGE) {
        page(i, 1);
    }
}

/* ---------------------------------------------------------------- the GE's lists */

static uint32_t vertex_size(uint32_t t)
{
    static const uint8_t uv[4] = { 0, 1, 2, 4 }, color[8] = { 0, 0, 0, 0, 2, 2, 2, 4 };
    const uint8_t unit[5] = { uv[t >> 9 & 3], uv[t & 3], color[t >> 2 & 7], uv[t >> 5 & 3], uv[t >> 7 & 3] }, count[5] = { (t >> 14 & 7) + 1, 2, 1, 3, 3 };
    uint32_t n = 0, most = 1;
    int i;

    for (i = 0; i < 5; i++) {
        if (unit[i]) {
            n = ((n + unit[i] - 1) & -unit[i]) + unit[i] * count[i];
            most = unit[i] > most ? unit[i] : most;
        }
    }
    return ((n + most - 1) & -most) * ((t >> 18 & 7) + 1);
}

static void texture(void)
{
    static const uint8_t bits[16] = { 16, 16, 16, 32, 4, 8, 16, 32, 4, 8, 8 };
    const int levels = r[G_TEXTURE_MODE] >> 16 & 7;
    int i;

    for (i = 0; i <= levels; i++) {
        const uint32_t at = (r[G_TEXTURE_AT + i] & 0xFFFFF0) | (r[G_TEXTURE_WIDTH + i] & 0x0F0000) << 8, width = r[G_TEXTURE_WIDTH + i] & 0x7FF, high = 1 << (r[G_TEXTURE_SIZE + i] >> 8 & 15);

        refer("a texture", at, width * bits[r[G_TEXTURE_FORMAT] & 15] / 8 * (high > 512 ? 512 : high));
    }
}

static void walk(const uint32_t *p, const uint32_t *end, int called)
{
    static int textured;

    for (; p < end && !s_failed; p++) {
        const uint32_t v = *p & 0xFFFFFF, c = *p >> 24, high = (r[G_BASE] & 0x0F0000) << 8;

        r[c] = v;
        switch (c) {
        case G_VADDR: s_vertex = high | v; break;
        case G_IADDR: s_index = high | v; break;
        case 0x08: /* a jump */
            p = (const uint32_t *)(high | v) - 1;
            break;
        case G_CALL: {
            const uint32_t *q = (const uint32_t *)(high | v);
            int n = 0;

            if (called > 1 || (high | v) < 0x08400000) {
                say("odd: a call of %08x, list %d\n", (unsigned)(high | v), s_list);
                break;
            }
            while (n < 0x10000 && q[n] >> 24 != G_RETURN) { /* those with vertices in between jump over them: these may look like anything, but have an end behind them */
                n += q[n] >> 24 == 0x08 && ((uint32_t)q & 0x0F000000) + (q[n] & 0xFFFFFF) > (uint32_t)&q[n] ? (((uint32_t)q & 0x0F000000) + (q[n] & 0xFFFFFF) - (uint32_t)&q[n]) / 4 : 1u;
            }
            refer("a list", high | v, (n + 1) * 4);
            walk(q, q + n + 1, called + 1);
            break;
        }
        case G_RETURN:
            if (called) {
                return;
            }
            break;
        case G_CLUT_LOAD:
            refer("colors", (r[G_CLUT] & 0xFFFFF0) | (r[G_CLUT + 1] & 0x0F0000) << 8, (v & 63) * 32);
            break;
        case 0xEA: { /* a copy of a picture */
            const uint32_t stride = (r[G_COPY_FROM + 1] & 0x7FF) * (v & 1 ? 4 : 2), y = r[G_COPY_FROM_AT] >> 10 & 1023, h = (r[G_COPY_SIZE] >> 10 & 1023) + 1;

            refer("a picture", ((r[G_COPY_FROM] & 0xFFFFF0) | (r[G_COPY_FROM + 1] & 0x0F0000) << 8) + y * stride, h * stride);
            break;
        }
        case G_PRIM: {
            const uint32_t type = r[G_VTYPE], n = v & 0xFFFF, size = vertex_size(type), wide = type >> 11 & 3;
            uint32_t least = 0, most = n, k;

            s_draws++;
            if (wide && n) {
                refer("indices", s_index, n * wide);
                for (least = ~0u, most = 0, k = 0; k < n && s_index >= 0x08400000; k++) {
                    const uint32_t x = wide == 1 ? ((const uint8_t *)s_index)[k] : ((const uint16_t *)s_index)[k];

                    least = x < least ? x : least, most = x + 1 > most ? x + 1 : most;
                }
                least = least < most ? least : most;
                s_index += n * wide;
            }
            if (n) {
                refer("vertices", s_vertex + least * size, (most - least) * size);
            }
            s_vertex += wide ? 0 : n * size;
            if (!textured && r[G_TEXTURE] & 1) {
                textured = 1;
                texture();
            }
            break;
        }
        default:
            if ((c >= G_TEXTURE_AT && c < G_TEXTURE_AT + 8) || (c >= G_TEXTURE_WIDTH && c < G_TEXTURE_WIDTH + 8) || (c >= G_TEXTURE_SIZE && c < G_TEXTURE_SIZE + 8) || c == G_TEXTURE_MODE || c == G_TEXTURE_FORMAT) {
                textured = 0;
            }
        }
    }
    if (!called) {
        textured = 0; /* the next list may have others at the same place */
    }
}

static void ge_registers(void) /* it has nothing to do */
{
    static PspGeContext context;
    uint32_t m[8 * 12 + 4 * 16], n = 0;
    int i;

    for (i = 0; i < 256; i++) {
        r[i] = sceGeGetCmd(i) & 0xFFFFFF;
    }
    put("ge_cmd", r, sizeof r);
    put("ge_now", ge_now, sizeof ge_now);
    memset(m, 0, sizeof m);
    for (i = 0; i < 12; i++) { /* eight bones, world, view, projection, texture: 24 bits of each float, 12 or 16 of them */
        sceGeGetMtx(i, &m[n]);
        n += i < 8 ? 12 : 16;
    }
    put("ge_matrices", m, sizeof m);
    memset(&context, 0, sizeof context);
    sceGeSaveContext(&context);
    put("ge_context", &context, sizeof context);
    put("gs", gs, sizeof gs);
}

static void dump_list(const uint32_t *from, const uint32_t *end)
{
    launcher_pause(1);
    s_look = ++s_list;
    all_vram();
    refer("the list", (uint32_t)from, (end - from) * 4);
    part("list", (uint32_t)from, from, (end - from) * 4, s_draws);
    walk(from, end, 0);
    launcher_pause(0);
}

static void dump_state(const uint32_t *at, int kind, int ctx, int prim)
{
    s_list++;       /* it belongs to the list that comes */
    part("state", (uint32_t)at, gs, 0x50 * 8, kind << 16 | ctx << 12 | (prim & 0xFFF));
    s_list--;
}

static void dump_scene(void) { part("scene", 0, 0, 0, s_list + 1); }

/* ---------------------------------------------------------------- begin and end */

static void over(const char *what)
{
    ge_dump_on = 0;
    prof_hold_ge = s_held;
    snprintf(s_said, sizeof s_said, "%s", what);
    host_log("frame dump: %s\n", s_said);
    osd_message(s_said);
}

static int begin(void)
{
    HostTime t;
    int i;

    s_memory = sceKernelAllocPartitionMemory(PSP_MEMORY_PARTITION_USER, "frame dump", PSP_SMEM_High, sizeof *s_work + 64, NULL);
    if (s_memory < 0) {
        osd_message("Not enough memory for a framedump here.");
        return 0;
    }
    s_work = (Work *)(((uint32_t)sceKernelGetBlockHeadAddr(s_memory) + 63) & ~63);
    memset(s_work, 0, sizeof *s_work);
    host_clock(&t);
    snprintf(s_name, sizeof s_name, "frame_%02d-%02d-%02d-%02d-%02d.dump", t.day, t.month, t.hour, t.minute, t.second);
    snprintf(s_path, sizeof s_path, "%s" PATH_LOGS "%s", host_dir(), s_name);
    s_file = host_open(s_path, 1);
    if (s_file < 0) {
        sceKernelFreePartitionMemory(s_memory);
        osd_message("The framedump could not be saved.");
        return 0;
    }
    launcher_pause(1);
    s_filled = s_failed = s_list = s_stale = 0, s_look = END, s_size = s_draws = 0;
    s_stats = gfx_stats;
    out("OPENSPIRA DUMP1\n", 16);
    say("OpenSpira-PSP " VERSION ", commit %s, built %s, overlays %08x\n", build_commit, build_time, (unsigned)overlay_build);
    say("model: PSP %d%s, firmware %08x, CPU %d MHz, bus %d MHz\n", kuKernelGetModel() + 1, host_emulator() ? " (an emulator)" : "", sceKernelDevkitVersion(), scePowerGetCpuClockFrequencyInt(), scePowerGetBusClockFrequencyInt());
    say("time: %04d-%02d-%02d %02d:%02d:%02d, %u s after the start\n", t.year, t.month, t.day, t.hour, t.minute, t.second, (unsigned)(host_time_us() / 1000000));
    say("game: %s, ee_mem %08x = PS2 %08x to %08x and %08x to %08x, heap %08x to %08x\n", region_info(ee_region)->file, (unsigned)ee_mem, EE_LO, EE_GAP, EE_TOP, EE_HI,
        (unsigned)ee_heap, (unsigned)ee_heapEnd);
    record_place(s_said, sizeof s_said);
    say("place: %s\n", s_said);
    for (i = 0; i < OPTIONS; i++) {
        if (option_there(i) && i != OPT_NETWORK) { /* that one has the name of the player's WLAN */
            say("option: %s = %s\n", option_label(i), option_value(i));
        }
    }
    ge_registers();
    all_vram();
    s_held = prof_hold_ge;
    prof_hold_ge = ge_dump_on = 1;
    launcher_pause(0);
    return 1;
}

static void bar(volatile uint32_t *top, int full) /* of 256; over the last lines of the picture that is shown, which the file has already; -1 = they are as they were */
{
    int x, y;

    for (y = 0; y < STRIPE; y++) {
        for (x = 0; x < SCREEN_W; x++) {
            top[(SCREEN_H - STRIPE + y) * 512 + x] = full < 0 ? s_work->bar[y][x] : x * 256 < full * SCREEN_W ? 0xFFE0A040 : 0xFF202020;
        }
    }
}

static void end(void)
{
    const uint32_t log = log_pos, had = log < LOG_SIZE ? log : LOG_SIZE, first = (log - had) & (LOG_SIZE - 1), last = LOG_SIZE - first < had ? LOG_SIZE - first : had;
    const uint32_t start[2] = { (uint32_t)ee_mem & ~(PAGE - 1), (uint32_t)ee_heap & ~(PAGE - 1) }, sizes[2] = { (uint32_t)ee_mem + EE_SIZE - start[0], (uint32_t)ee_heapEnd - start[1] };
    const uint32_t size = sizes[0] + sizes[1];
    const int lists = s_list;
    uint32_t at;
    void *top = 0;
    int width = 0, format = 0, x, y;

    launcher_pause(1);
    s_list = END, s_look = END - 1;
    ge_registers();
    all_vram();
    sceDisplayGetFrameBuf(&top, &width, &format, PSP_DISPLAY_SETBUF_IMMEDIATE);
    say("lists: %d with %u draws\n", lists, (unsigned)s_draws);
    say("shown: %08x, %d pixels in a row, format %d\n", (unsigned)top, width, format);
    ge_dump_pictures(say);
#define EACH(field) (unsigned)(gfx_stats.field - s_stats.field)
    say("picture: %u tags, %u VIF, %u GIF packets, %u draws, %u vertices, %u uploads with %u bytes, %u textures with %u bytes, %u unknown\n", EACH(tags), EACH(vif), EACH(gifPackets), EACH(prims),
        EACH(vertices), EACH(uploads), EACH(uploadBytes), EACH(textures), EACH(textureBytes), EACH(unknown));
#undef EACH
    say("since the start: %u unknown, see the lines GS: in the log\n", (unsigned)gfx_stats.unknown);
    say("memory: %d KB free, largest block %d KB\n", (int)sceKernelTotalFreeMemSize() / 1024, (int)sceKernelMaxFreeMemSize() / 1024);
    say_text(mem_usage());
    say_text("\n");
    crash_threads(say_text);
    part("log", 0, log_ring + first, last, 0);
    part("log", 0, log_ring, had - last, 0);
    part("vu1", 0, vu1_mem, sizeof vu1_mem, vu1_top);
    part("scratchpad", 0x70000000, ee_spr, 0x4000, 0);
    mem_dump(put);
    top = top && width == 512 && format == PSP_DISPLAY_PIXEL_FORMAT_8888 ? (void *)((uint32_t)top | 0x44000000) : 0;
    for (y = 0; y < STRIPE && top; y++) {
        for (x = 0; x < SCREEN_W; x++) {
            s_work->bar[y][x] = ((volatile uint32_t *)top)[(SCREEN_H - STRIPE + y) * 512 + x];
        }
    }
    for (at = 0; at < size && !s_failed; at += PAGE) {
        if (top && at % (1 << 20) == 0) {
            bar(top, at / (size >> 8));
        }
        page(at < sizes[0] ? start[0] + at : start[1] + ((at - sizes[0]) & ~(PAGE - 1)), 0);
    }
    if (top) {
        bar(top, -1);
    }
    part("end", 0, 0, 0, 0);
    write_out();
    host_close(s_file);
    if (s_failed) {
        host_remove(s_path);
    }
    sceKernelFreePartitionMemory(s_memory);
    launcher_pause(0);
    if (s_failed) {
        over("The framedump could not be saved. Is the memory stick full?");
    } else {
        char text[64];

        snprintf(text, sizeof text, "Saved: logs/%s, %u MB", s_name, (unsigned)(s_size >> 20));
        over(text);
    }
}

static int dump_step(void)
{
    static int wait;

    if (ge_dump_on) {
        if (gfx_drawn) { /* otherwise the step had no picture: the next one */
            end();
        }
        return ge_dump_on;
    }
    if (ge_dump_wanted) {
        ge_dump_wanted = 0;
        wait = wait ? wait : osd_message(0) ? 4 : 1; /* the last message does not belong into the picture */
    }
    if (wait && !--wait) {
        ge_sync();
        return begin();
    }
    return wait;
}

PART DumpPart dump_part = { dump_step, dump_list, dump_scene, dump_state };
