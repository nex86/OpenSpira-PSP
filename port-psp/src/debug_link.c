/* The debugging connection's protocol (debug_link.h) and its commands. Off unless the player chooses WLAN or USB (menu, page DEBUG, or a line
 * debugging=wlan or debugging=usb in config/settings.ini). Addresses, bytes, buttons and disc positions are hexadecimal, all else decimal.
 *   mem, stat, room              free memory, the renderer's counters, the place
 *   threads, where [<thread>]    the threads; where the CPU is, and the calls on a thread's stack (without a name: the game's)
 *   read <address> <length>      also of the PS2 program: 00300000..02000000, 70000000 = scratchpad
 *   write <address> <bytes>
 *   shot                         the picture on the screen; after a fault the game's last one. "shot 480 272 <format> <bytes>", then the rows without
 *                                gaps. Formats as in pspdisplay.h: 0 = 5650, 1 = 5551, 2 = 4444, 3 = 8888
 *   pad <buttons> <frames>       the PS2's bits, 0040 = cross
 *   hold, go, step <frames>      the game stands still between two frames, goes on, goes on for some frames
 *   jump <room> <entry>
 *   prof on|off|get|ge|noge|small|whole|tiny|bias <n>  see profile.c
 *   disc <position> <length>     the CRC-32 of a piece of the disc
 *   get <file>                   a file in the program's folder: "file <bytes>", then these
 *   files                        all files and folders in the program's folder: a line "<bytes or -> <name>" for each
 *   config <bytes>               writes config/debug.cfg (see debug.c) for the next start; without bytes it is deleted
 *   restart, exit                the program starts anew, without the launcher; it ends
 *   run <file.pbp>               another program in tools/, for measurements (bench/); it starts this one again
 * The names of the files are those of paths.h; what they were before December 2026 is still understood, for older programs on the PC. */
#include "options.h"
#include "debug_link.h"
#include "crash.h"
#include "disc.h"
#include "gfx.h"
#include "ee_mem.h"
#include "host.h"
#include "launcher.h"
#include "picture.h"
#include "profile.h"
#include "record.h"
#include "snd.h"
#include "paths.h"
#include <malloc.h>
#include <pspdisplay.h>
#include <pspge.h>
#include <pspkernel.h>
#include <psppower.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define BUFFER 4096

extern unsigned char ee_mem[];

int debug_way;
char debug_text[120], debug_code[16];

/* ---------------------------------------------------------------- the way out; one thread uses it, that of the present connection */

static Link *s_link;
static char s_out[BUFFER] __attribute__((aligned(64)));
static int s_filled;

/* 0 = sent */
static int put(const void *data, int size)
{
    const char *p = data;
    int n, tries = 0;

    while (size > 0) {
        n = s_link->send(s_link, p, size);
        if (n < 0 || (n == 0 && ++tries > 2000)) /* ten seconds */
            return -1;
        if (n > 0)
            tries = 0;
        p += n;
        size -= n;
        if (size)
            sceKernelDelayThread(n > 0 ? 1000 : 5000);
    }
    return 0;
}

static int control(const char *format, ...) __attribute__((format(printf, 1, 2)));
static int control(const char *format, ...)
{
    char text[160] = "\1";
    va_list ap;
    int n;

    va_start(ap, format);
    n = vsnprintf(text + 1, sizeof text - 2, format, ap) + 1;
    va_end(ap);
    n = n < (int)sizeof text - 2 ? n : (int)sizeof text - 3;
    text[n++] = '\n';
    return put(text, n);
}

/* an answer is collected: a packet for each line would take minutes */
static int flush(void)
{
    int n = s_filled;

    s_filled = 0;
    return !n ? 0 : control("reply %d", n) || put(s_out, n) ? -1 : 0;
}

static int answer(const char *text)
{
    int n = strlen(text);

    if (s_filled + n > BUFFER && flush())
        return -1;
    memcpy(s_out + s_filled, text, n);
    s_filled += n;
    return 0;
}

static int answerf(const char *format, ...) __attribute__((format(printf, 1, 2)));
static int answerf(const char *format, ...)
{
    char text[256];
    va_list ap;

    va_start(ap, format);
    vsnprintf(text, sizeof text, format, ap);
    va_end(ap);
    return answer(text);
}

/* ---------------------------------------------------------------- commands. 0 = "ok" follows, 1 = an error was told, -1 = the connection ends */

static int oks(void);
static int refuse(const char *why) { return oks() || control("error %s", why) ? -1 : 1; }

static int digit(int c) { return c >= '0' && c <= '9' ? c - '0' : (c | 32) >= 'a' && (c | 32) <= 'f' ? (c | 32) - 'a' + 10 : -1; }

/* hexadecimal text to bytes in its own place; -1 = something else is in it */
static int bytes(char *p)
{
    uint8_t *to = (uint8_t *)p, *start = to;

    for (;; p += 2) {
        while (*p == ' ')
            p++;
        if (!*p)
            return to - start;
        if (digit(p[0]) < 0 || digit(p[1]) < 0)
            return -1;
        *to++ = digit(p[0]) << 4 | digit(p[1]);
    }
}

/* PSP addresses, and the PS2 program's: main memory from EE_LO on and the scratchpad at 0x70000000 */
static uint8_t *memory(uint32_t at, uint32_t size)
{
    static const struct { uint32_t from, to; unsigned char *host; } map[] = {
        { 0x00010000, 0x00014000, (unsigned char *)0x00010000 }, { EE_LO, EE_HI, ee_mem },
        { 0x04000000, 0x04800000, (unsigned char *)0x44000000 }, { 0x08800000, 0x0BC00000, (unsigned char *)0x08800000 },
        { 0x70000000, 0x70004000, (unsigned char *)0x00010000 },
    };
    unsigned i;

    for (i = 0; i < sizeof map / sizeof *map; i++)
        if (at >= map[i].from && at < map[i].to && size <= map[i].to - at)
            return map[i].host + (at - map[i].from);
    return NULL;
}

static int command_read(uint32_t a, uint32_t size)
{
    static const char digits[] = "0123456789abcdef";
    const uint8_t *at = memory(a, size);
    char line[80], *p;
    uint32_t i;

    if (!at)
        return refuse("no such memory");
    for (; size; size -= i, a += i) {
        p = line + sprintf(line, "%08x ", (unsigned)a);
        for (i = 0; i < 32 && i < size; i++, at++) {
            *p++ = digits[*at >> 4];
            *p++ = digits[*at & 15];
        }
        strcpy(p, "\n");
        if (answer(line))
            return -1;
    }
    return 0;
}

static int command_write(uint32_t a, char *text)
{
    int n = bytes(text);
    uint8_t *at = memory(a, n);

    if (n <= 0 || !at)
        return refuse(n <= 0 ? "no bytes in hexadecimal" : "no such memory");
    memcpy(at, text, n);
    if (a >= 0x08800000 && a < 0x0BC00000) { /* it may be code */
        sceKernelDcacheWritebackRange(at, n);
        sceKernelIcacheInvalidateRange(at, n);
    }
    return 0;
}

static int command_shot(void)
{
    void *top = crash_picture.top;
    int width = crash_picture.width, format = crash_picture.format, held = debug_held(), pixel, rows, y, n;

    if (!top) {
        if (!held && !debug_hold(1))
            host_log("debug: the game does not get to the end of its frame, the picture may be torn\n");
        sceDisplayWaitVblankStart();
        sceDisplayWaitVblankStart();
        sceDisplayGetFrameBuf(&top, &width, &format, PSP_DISPLAY_SETBUF_IMMEDIATE);
    }
    pixel = format == PSP_DISPLAY_PIXEL_FORMAT_8888 ? 4 : 2;
    if (top) {
        answerf("shot 480 272 %d %d\n", format, 480 * 272 * pixel);
        rows = BUFFER / (width * pixel);
        for (y = 0; y < 272 && !flush(); y += rows) {
            picture_rows(s_out, (const char *)top + y * width * pixel, rows * width * pixel);
            for (n = 0; n < rows; n++)
                memmove(s_out + n * 480 * pixel, s_out + n * width * pixel, 480 * pixel);
            s_filled = rows * 480 * pixel;
        }
    }
    if (!held)
        debug_hold(0);
    return top ? flush() : refuse("no picture");
}

/* the present name of a file that a program on the PC calls by its older one */
static const char *present(const char *name)
{
    static const char *const names[][2] = { { "OVERLAYS.BIN", PATH_OVERLAYS }, { "BENCH.PBP", PATH_TOOLS "benchmark.pbp" }, { "BENCHK.PRX", PATH_TOOLS "benchk.prx" },
        { "TEST.PBP", PATH_TOOLS "test.pbp" }, { "TEST.BIN", PATH_TOOLS "test.bin" }, { "IOPSOUND.PRX", PATH_MODULE("iopsound") }, { "MEBOOT.PRX", PATH_MODULE("meboot") },
        { "MEFIRM.PRX", PATH_MODULE("mefirm") }, { "CRASH.PRX", PATH_MODULE("crash") }, { "PROFILER.PRX", PATH_MODULE("profiler") }, { "USBLINK.PRX", PATH_MODULE("usblink") },
        { "CLOCK.PRX", PATH_MODULE("clock") }, { "Config/" NAME_SETTINGS_OLD, "config/" NAME_SETTINGS }, { "Config/" NAME_COMMANDS_OLD, "config/" NAME_COMMANDS },
        { "Config/crash.txt", LOG_CRASH }, { "Config/hang.txt", LOG_HANG }, { "Config/log.txt", LOG_LAST }, { "Config/start.txt", LOG_START }, { "Config/bench.txt", LOG_BENCH },
        { "Config/test.txt", LOG_TEST }, { "Config/record_1.txt", PATH_LOGS "record_1.log" } };
    unsigned i;

    for (i = 0; i < sizeof names / sizeof *names; i++)
        if (!strcasecmp(name, names[i][0]))
            return names[i][1];
    return name;
}

/* How long the folder's part of the name is, with its /, if a PC may write there: beside the program or in one of its own folders, not the game's data, a
 * card or a saved game. < 0 = no. */
static int own_folder(const char *name)
{
    static const char *const folders[] = { "config/", "modules/", "data/", PATH_TOOLS };
    const char *slash = strrchr(name, '/'), *last = slash ? slash + 1 : name;
    unsigned i;

    if (!*last || strstr(name, "..") || strchr(name, ':'))
        return -1;
    for (i = 0; slash && i < sizeof folders / sizeof *folders; i++)
        if (last - name == (int)strlen(folders[i]) && !strncasecmp(name, folders[i], last - name))
            return last - name;
    return slash ? -1 : 0;
}

static int program(const char *name) /* one that "run" may start */
{
    int folder = own_folder(name);

    return strlen(name) < 40 && (!folder || (folder > 0 && !strncasecmp(name, PATH_TOOLS, folder)));
}
#define NOT_OWN "only files beside the program and in its folders config, modules, data and tools"

static int command_get(const char *name)
{
    char path[320];
    int fd, n, at = 0;

    snprintf(path, sizeof path, "%s%s", host_dir(), name);
    fd = strstr(name, "..") || !*name ? -1 : host_open(path, 0); /* a report of before, too, if it is there */
    if (fd < 0 && *name && present(name) != name) {
        snprintf(path, sizeof path, "%s%s", host_dir(), present(name));
        fd = host_open(path, 0);
    }
    if (fd < 0)
        return refuse("no such file");
    answerf("file %d\n", (int)host_size(fd));
    n = flush();
    while (!n && (n = host_pread(fd, at, s_out, BUFFER)) > 0) {
        at += s_filled = n;
        n = flush();
    }
    host_close(fd);
    return n;
}

/* what lies in the folder, whose name ends with /; from: where the names in the answer begin */
static int command_files(char *path, int size, int from)
{
    const int length = strlen(path);
    HostEntry e;
    int d = host_dir_open(path), bad = 0;

    if (d < 0)
        return answerf("? %s\n", path + from);
    while (!bad && host_dir_next(d, &e)) {
        if (length + (int)strlen(e.name) + 2 > size)
            continue;
        sprintf(path + length, "%s%s", e.name, e.folder ? "/" : "");
        bad = e.folder ? answerf("- %s\n", path + from) || command_files(path, size, from) : answerf("%u %s\n", (unsigned)e.size, path + from);
        path[length] = 0;
    }
    host_dir_close(d);
    return bad;
}

static int command_config(char *text)
{
    char path[320];
    int n = bytes(text), fd;

    if (n < 0)
        return refuse("no bytes in hexadecimal");
    snprintf(path, sizeof path, "%s%s" NAME_COMMANDS, host_dir(), path_dir(DIR_CONFIG));
    host_remove(path);
    fd = n ? host_open(path, 1) : 0;
    if (fd < 0 || (n && host_pwrite(fd, 0, text, n) != n))
        n = -1;
    if (fd > 0)
        host_close(fd);
    return n < 0 ? refuse("not written") : 0;
}

/* The answer "ok" to a piece of a file waits for those of the next pieces: many small packets are what takes the time. */
static int s_late, s_oks;

static int oks(void)
{
    char text[4 * 16];
    int n;

    for (n = 0; s_oks > 0 && n < 16; n++, s_oks--)
        memcpy(text + n * 4, "\1ok\n", 4);
    return !n ? 0 : put(text, n * 4) || oks() ? -1 : 0;
}

/* A new file for the program's own folders, in two steps: "put <position> <base64>" collects it in put.tmp, "place" checks it and gives it its
 * name; the one that was there becomes <name>.old. put.tmp lies in the folder that "over" named, or beside the program. */
#define PUT 32768 /* collected before the stick writes them: many small pieces take 20 times as long */
static char s_putIn[12];
static uint32_t s_writing; /* us, for the log */
static int put_write(int fd, uint32_t at, const void *data, int size)
{
    uint64_t start = host_time_us();
    int n = host_pwrite(fd, at, data, size);

    s_writing += host_time_us() - start;
    return n == size;
}

static int command_put(char *text)
{
    static int fd = -1, filled;
    static uint32_t begin;
    static uint8_t *piece;
    char path[320], *p;
    uint32_t at = strtoul(text, &p, 16), bits = 0;
    int n = 0, have = 0, v;

    s_late = 1;
    for (; *p == ' '; p++) {}
    for (; *p && *p != '='; p++) {
        v = *p >= 'A' && *p <= 'Z' ? *p - 'A' : *p >= 'a' && *p <= 'z' ? *p - 'a' + 26 : *p >= '0' && *p <= '9' ? *p - '0' + 52 : *p == '+' ? 62 : *p == '/' ? 63 : -1;
        if (v < 0)
            return refuse("no base64");
        bits = bits << 6 | v;
        if ((have += 6) >= 8)
            text[n++] = bits >> (have -= 8); /* behind what is read */
    }
    if (at == 0 || !n) {
        bits = fd < 0 || !filled || put_write(fd, begin, piece, filled);
        if (fd >= 0)
            host_close(fd);
        free(piece);
        piece = 0, filled = 0, fd = -1;
        if (!bits)
            return refuse("not written");
    }
    if (!n)
        return 0;
    if (at == 0) {
        snprintf(path, sizeof path, "%s%sput.tmp", host_dir(), s_putIn);
        host_remove(path); /* a longer one from before would keep its end */
        fd = host_open(path, 1);
        s_writing = 0;
        piece = memalign(64, PUT);
    }
    if (fd < 0 || !piece)
        return refuse("no file or no memory");
    if (filled && (at != begin + filled || filled + n > PUT)) {
        if (!put_write(fd, begin, piece, filled))
            return refuse("not written");
        filled = 0;
    }
    begin = filled ? begin : at;
    memcpy(piece + filled, text, n);
    filled += n;
    return 0;
}

/* "over <name>": the next file will take that one's place. It is written over <name>.old: the stick needs no room for a third one. */
static int command_over(const char *name)
{
    char old[330], to[320];
    int folder;

    name = present(name);
    folder = own_folder(name);
    s_putIn[0] = 0;
    command_put((char[]) { "0" });
    if (folder < 0 || strlen(name) > 63)
        return refuse(NOT_OWN);
    snprintf(s_putIn, sizeof s_putIn, "%.*s", folder, name);
    snprintf(old, sizeof old, "%s%s.old", host_dir(), name);
    snprintf(to, sizeof to, "%s%s", host_dir(), s_putIn);
    if (folder) {
        to[strlen(to) - 1] = 0;
        host_mkdir(to); /* tools/ is not in a release */
    }
    snprintf(to, sizeof to, "%s%sput.tmp", host_dir(), s_putIn);
    host_remove(to);
    host_rename(old, to);
    return 0;
}

static int command_place(char *text)
{
    char from[320], to[320], old[330], sent[64] = "", in[sizeof s_putIn];
    const char *name;
    unsigned size = 0, want = 0;
    uint32_t crc = 0;
    int fd, n, at = 0, copy = -1, longer, folder;

    if ((n = command_put((char[]) { "0" }))) /* closes it */
        return n;
    sscanf(text, "%63s %u %x", sent, &size, &want);
    name = present(sent);
    folder = own_folder(name);
    snprintf(from, sizeof from, "%s%sput.tmp", host_dir(), s_putIn);
    strcpy(in, s_putIn);
    s_putIn[0] = 0;
    if (folder < 0)
        return refuse(NOT_OWN);
    fd = host_open(from, 0);
    if (fd < 0)
        return refuse("nothing was sent");
    if ((int)strlen(in) != folder || strncmp(in, name, folder)) { /* a file's new name cannot bring it to another folder */
        snprintf(to, sizeof to, "%s%.*s", host_dir(), folder, name);
        if (folder) {
            to[strlen(to) - 1] = 0;
            host_mkdir(to);
        }
        snprintf(to, sizeof to, "%s%.*sput.tmp", host_dir(), folder, name);
        host_remove(to);
        copy = host_open(to, 1);
    }
    for (; at < (int)size && (n = host_pread(fd, at, s_out, (int)size - at < BUFFER ? (int)size - at : BUFFER)) > 0; at += n) {
        if (at >> 20 != (at + n) >> 20)
            control("wait"); /* the PC ends a connection from which nothing comes for ten seconds, and this takes longer for the largest file */
        crc = disc_crc(crc, s_out, n);
        if (copy >= 0 && host_pwrite(copy, at, s_out, n) != n)
            crc = ~want;
    }
    longer = host_size(fd) > (int64_t)size; /* it was written over a longer one */
    host_close(fd);
    if (longer && copy < 0) {
        SceIoStat s = { .st_size = size };

        n = sceIoChstat(from, &s, 4);
        host_log("debug: %s made shorter: %08x\n", name, n);
    }
    host_log("debug: %s, %u bytes, the stick took %u ms\n", name, size, (unsigned)(s_writing / 1000));
    if (copy >= 0) {
        host_close(copy);
        host_remove(from);
        strcpy(from, to);
    }
    if ((unsigned)at != size || crc != want)
        return refuse("it arrived damaged");
    snprintf(to, sizeof to, "%s%s", host_dir(), name);
    snprintf(old, sizeof old, "%s.old", to);
    host_remove(old);
    host_rename(to, old);
    if (host_rename(from, to) < 0) {
        host_rename(old, to);
        return refuse("not renamed");
    }
    fd = host_open(to, 0);
    if (fd < 0) {
        host_rename(old, to);
        return refuse("it is not there");
    }
    host_close(fd);
    host_sync();
    return 0;
}

static int command_disc(int64_t pos, uint32_t size)
{
    uint32_t crc = 0, i;
    int n;

    for (i = 0; i < size; i += n) {
        n = disc_pread(pos + i, s_out, size - i < BUFFER ? size - i : BUFFER);
        if (n <= 0)
            break;
        crc = disc_crc(crc, s_out, n);
    }
    return answerf("crc %08x of %u bytes\n", (unsigned)crc, (unsigned)i);
}

static int command(char *line)
{
    char name[8] = "", *p, *end;
    int n = 0;
#define IS(text) !strcmp(name, text)

    sscanf(line, "%7s%n", name, &n);
    for (p = line + n; *p == ' '; p++) {}
    if (IS("mem"))
        return answerf("free %d largest %d vram %d stack %d\n%s\n", (int)sceKernelTotalFreeMemSize(), (int)sceKernelMaxFreeMemSize(), (int)sceGeEdramGetSize(),
                       sceKernelGetThreadStackFreeSize(0), mem_usage());
    if (IS("stat")) {
        static const char *const names[] = { "frames", "tags", "vif", "gifPackets", "prims", "vertices", "uploads", "uploadBytes", "textures", "textureBytes",
                                             "uploadTime", "textureTime", "waitTime", "unknown" };
        const struct GfxStats *s = &gfx_stats;
        const uint32_t v[] = { s->frames, s->tags, s->vif, s->gifPackets, s->prims, s->vertices, s->uploads, s->uploadBytes, s->textures, s->textureBytes,
                               s->uploadTime, s->textureTime, s->waitTime, s->unknown };

        for (n = 0; n < (int)(sizeof v / sizeof *v); n++)
            answerf("%s %u\n", names[n], (unsigned)v[n]);
        return 0;
    }
    if (IS("sound")) {
        char text[200];

        snd_report(text, sizeof text);
        return answerf("%s", text);
    }
    if (IS("room")) {
        char text[120];

        record_place(text, sizeof text);
        return debug_frames ? answerf("%s\n", text) : refuse("the game has not begun");
    }
    if (IS("threads"))
        return crash_threads(answer);
    if (IS("where"))
        return crash_where(answer, p) ? refuse("no such thread") : 0;
    if (IS("shot"))
        return command_shot();
    if (IS("hold") || IS("go")) {
        n = debug_hold(IS("hold"));
        return n || IS("go") ? 0 : refuse("the game does not get to the end of its frame");
    }
    if (IS("step"))
        return debug_step(atoi(p)) ? 0 : refuse("the game does not get to the end of its frame");
    if (IS("prof")) {
        if (!strcmp(p, "get"))
            return prof_text(answer);
        if (!strcmp(p, "ge") || !strcmp(p, "noge"))
            prof_hold_ge = *p == 'g';
        else if (!strcmp(p, "small") || !strcmp(p, "tiny") || !strcmp(p, "whole"))
            prof_textures = *p == 't' ? TEXTURES_TINY : *p == 'w' ? TEXTURES_WHOLE : TEXTURES_SMALLER;
        else if (!strncmp(p, "bias ", 5))
            prof_bias = atoi(p + 5);
        else
            prof_record(!strcmp(p, "on"));
        return 0;
    }
    if (IS("get"))
        return command_get(p);
    if (IS("files")) {
        char path[320];

        n = snprintf(path, sizeof path, "%s", host_dir());
        return command_files(path, sizeof path, n);
    }
    if (IS("config"))
        return command_config(p);
    if (IS("put"))
        return command_put(p);
    if (IS("over"))
        return command_over(p);
    if (IS("place"))
        return command_place(p);
    if (IS("restart") || IS("exit") || (IS("run") && program(present(p)))) {
        static char other[40];

        snprintf(other, sizeof other, "%s", IS("run") ? present(p) : "");
        options_save(); /* the way of this connection, too, if it is new */
        if (control("ok"))
            return -1;
        sceKernelDelayThread(300000); /* it arrives */
        if (IS("exit"))
            launcher_leave(0);
        if (*other)
            launcher_other(other);
        launcher_restart();
    }
    if (IS("read") || IS("write") || IS("pad")) {
        uint32_t a = strtoul(p, &end, 16);

        if (IS("read"))
            return command_read(a, strtoul(end, NULL, 0));
        if (IS("write"))
            return command_write(a, end);
        n = atoi(end);
        debug_pad(a, n > 0 ? n : 1);
        return 0;
    }
    if (IS("disc")) {
        int64_t pos = strtoll(p, &end, 16);

        return command_disc(pos, strtoul(end, NULL, 0));
    }
    if (IS("lod")) { /* 0 to 3 for the map, vegetation, objects, two distances, 0 to 3 for the sphere grid: until the next start */
        sscanf(p, "%d %d %d %d %d %d", &gfx_lod[LOD_MESH], &gfx_lod[LOD_VEGETATION], &gfx_lod[LOD_FIGURES], &gfx_sight[0], &gfx_sight[1], &gfx_lod_grid);
        return 0;
    }
    if (IS("jump") && digit(*p) >= 0) {
        n = strtol(p, &end, 10);
        debug_jump(n, atoi(end));
        return 0;
    }
    return refuse("commands: mem stat room threads where read write shot pad hold go step jump lod prof disc get over put place config restart exit run");
#undef IS
}

/* ---------------------------------------------------------------- the connection */

static int hello(const char *word)
{
    return control("hello " VERSION " %08x %s %.40s", (unsigned)record_session(), s_link->free || s_link->known ? "free" : "code", word);
}

/* sends as much of the log as fits now */
static int log_step(Link *l)
{
    uint32_t left = log_pos - l->position;
    int at, n;

    if (left > LOG_SIZE - 256) { /* the oldest text is written over at any moment */
        l->position = log_pos > LOG_SIZE - 1024 ? log_pos - (LOG_SIZE - 1024) : 0;
        return control("log %08x %u", (unsigned)record_session(), (unsigned)l->position) ? -1 : 1;
    }
    if (!left)
        return 0;
    at = l->position & (LOG_SIZE - 1);
    n = left < 1400 ? left : 1400;
    n = l->send(l, log_ring + at, n < LOG_SIZE - at ? n : LOG_SIZE - at);
    if (n > 0)
        l->position += n;
    return n;
}

static int watch(const char *text)
{
    unsigned session = 0, position = 0;

    sscanf(text, "%x %u", &session, &position);
    if (session != record_session() || position > log_pos)
        position = 0;
    s_link->position = position;
    s_link->watching = 1;
    return log_pos - position > LOG_SIZE - 256 ? log_step(s_link) : control("log %08x %u", (unsigned)record_session(), position);
}

static int one_line(char *line)
{
    int n;

    if (!strncmp(line, "hello", 5)) {
        s_link->watching = 0;
        return hello(line + 5 + (line[5] == ' '));
    }
    if (!strncmp(line, "watch ", 6))
        return watch(line + 6);
    if (!strncmp(line, "code ", 5)) {
        s_link->known = !strcmp(line + 5, debug_code);
        if (s_link->known)
            return control("ok");
        host_log("debug: a wrong code\n");
        sceKernelDelayThread(3000000); /* nobody tries all of them */
        return refuse("wrong code");
    }
    if (!s_link->free && !s_link->known)
        return refuse("the code first");
    s_late = 0;
    if (strncmp(line, "put ", 4) && oks())
        return -1;
    n = command(line);
    if (n == 0 && s_late && !s_filled) {
        s_oks++;
        return s_oks < 16 ? 0 : oks();
    }
    return n < 0 || (n == 0 && (flush() || control("ok"))) ? -1 : 0;
}

int link_begin(Link *l, int greet)
{
    s_link = l;
    l->known = l->watching = l->have = 0;
    s_filled = s_oks = 0;
    return greet ? hello("") : 0;
}

static int lines(Link *l) /* takes what has come: 0 = nothing */
{
    int n = l->recv(l, l->line + l->have, LINK_LINE - 1 - l->have), did = n > 0;
    char *end;

    if (n <= 0)
        return n;
    l->have += n;
    l->line[l->have] = 0;
    while ((end = strchr(l->line, '\n'))) {
        *end = 0;
        if (end > l->line && end[-1] == '\r')
            end[-1] = 0;
        if (l->line[0] && one_line(l->line) < 0)
            return -1;
        end++;
        l->have -= end - l->line;
        memmove(l->line, end, l->have + 1);
    }
    if (l->have == LINK_LINE - 1) {
        l->have = 0;
        if (refuse("the line is too long") < 0)
            return -1;
    }
    return did;
}

int link_step(Link *l)
{
    int n, did, i;

    for (i = did = 0; i < 64 && (n = lines(l)) != 0; i++, did = 1) {
        if (n < 0)
            return -1;
    }
    if (oks())
        return -1;
    n = l->watching ? log_step(l) : 0;
    if (l->known && (did || n))
        scePowerTick(PSP_POWER_TICK_ALL); /* measured from the PC: no standby because nobody presses a button */
    return n < 0 ? -1 : did || n;
}

void link_own(int on)
{
    static volatile int owned; /* both threads have the same priority: neither comes between the look and the change */

    while (on && owned)
        sceKernelDelayThread(50000);
    owned = on;
}

/* debug_way has changed: the threads of the ways see it and end, and the chosen one begins */
void debug_switch(void)
{
    if (debug_way)
        prof_on = 1; /* the state line has the times */
    debug_net_switch();
    debug_usb_switch();
}
