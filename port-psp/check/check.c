/* "PSP memory check": a small program of its own that comes with OpenSpira. It lists what the PSP is and who has its memory (MEMORY.PRX): the plugins, the
 * custom firmware and the system's modules, what is left for programs, and what the player can switch off. All of it goes to summarize.txt next to the
 * EBOOT.PBP. Nothing on the PSP is changed.
 * With X it also looks for the reason when OpenSpira does not start: it compares OpenSpira's files with VERSION.TXT, loads each module without starting it
 * and adds the logs that OpenSpira left. Then it can start OpenSpira without the XMB: if the system refuses, it shows the error number, and OpenSpira writes
 * each step of its start to logs/startup.log, which the next check puts into summarize.txt.
 * The file has no game data, saves, names, serial numbers or addresses of the player. In the check each line is on the memory stick before the next step. */
#include <kubridge.h>
#include <pspctrl.h>
#include <pspdebug.h>
#include <pspkernel.h>
#include <psploadexec_kernel.h>
#include <psppower.h>
#include <psprtc.h>
#include <psputility.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <systemctrl.h>
#include <systemctrl_se.h>
#define INVENTORY_CHIPS
#include "../src/inventory.h"
#include "../src/inventory_text.h"
#include "../src/need.h"
#include "../src/model.h"
#include "../src/paths.h"

PSP_MODULE_INFO("OpenSpiraCheck", PSP_MODULE_USER, 1, 0);
PSP_MAIN_THREAD_ATTR(PSP_THREAD_ATTR_USER);
PSP_HEAP_SIZE_KB(512);

#define RECORDING "debugging=stick\r\n" /* a debug.cfg with nothing else is this program's own */

static char s_report[256], s_places[4][160];
static int s_placeCount, s_faults, s_unsaved, s_internal;
static uint8_t s_buffer[128 * 1024] __attribute__((aligned(64)));

/* While the list is made its lines are collected: to open the file for each one takes seconds */
static char s_held[8192];
static int s_hold, s_heldSize;

static void put(const void *data, int size)
{
    int fd = sceIoOpen(s_report, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_APPEND, 0777);

    if (fd < 0 || sceIoWrite(fd, data, size) != size)
        s_unsaved = 1;
    if (fd >= 0)
        sceIoClose(fd);
}

static void flush(void)
{
    if (s_heldSize)
        put(s_held, s_heldSize);
    s_heldSize = 0;
}

static void save(const void *data, int size)
{
    if (!s_hold) {
        put(data, size);
        return;
    }
    if (s_heldSize + size > (int)sizeof s_held)
        flush();
    memcpy(s_held + s_heldSize, data, size); /* a line has at most 600 bytes */
    s_heldSize += size;
}

static void note(const char *format, ...) /* only in the report */
{
    static char text[600];
    va_list a;

    va_start(a, format);
    vsnprintf(text, sizeof text, format, a);
    va_end(a);
    save(text, strlen(text));
}

static void show(const char *format, ...) /* on the screen too */
{
    static char text[600];
    va_list a;

    va_start(a, format);
    vsnprintf(text, sizeof text, format, a);
    va_end(a);
    save(text, strlen(text));
    pspDebugScreenPuts(text);
}

/* --- SHA-256 --- */

static const uint32_t K[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3,
    0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967, 0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13,
    0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208,
    0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2 };

static uint32_t turn(uint32_t x, int n) { return x >> n | x << (32 - n); }

static void sha_blocks(uint32_t *h, const uint8_t *p, int blocks)
{
    uint32_t w[64], v[8], a, b;
    int i;

    for (; blocks > 0; blocks--, p += 64) {
        for (i = 0; i < 16; i++)
            w[i] = (uint32_t)p[4 * i] << 24 | p[4 * i + 1] << 16 | p[4 * i + 2] << 8 | p[4 * i + 3];
        for (; i < 64; i++)
            w[i] = w[i - 16] + (turn(w[i - 15], 7) ^ turn(w[i - 15], 18) ^ w[i - 15] >> 3) + w[i - 7] + (turn(w[i - 2], 17) ^ turn(w[i - 2], 19) ^ w[i - 2] >> 10);
        memcpy(v, h, sizeof v);
        for (i = 0; i < 64; i++) {
            a = v[7] + (turn(v[4], 6) ^ turn(v[4], 11) ^ turn(v[4], 25)) + ((v[4] & v[5]) ^ (~v[4] & v[6])) + K[i] + w[i];
            b = (turn(v[0], 2) ^ turn(v[0], 13) ^ turn(v[0], 22)) + ((v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]));
            memmove(v + 1, v, 7 * sizeof *v);
            v[4] += a;
            v[0] = a + b;
        }
        for (i = 0; i < 8; i++)
            h[i] += v[i];
    }
}

static int sha_file(const char *path, char text[65]) /* the file's size, or an error */
{
    uint32_t h[8] = { 0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19 };
    int fd = sceIoOpen(path, PSP_O_RDONLY, 0777), size = 0, n, full, i;

    if (fd < 0)
        return fd;
    do {
        n = sceIoRead(fd, s_buffer, sizeof s_buffer - 64);
        if (n < 0) {
            sceIoClose(fd);
            return n;
        }
        size += n;
        full = n / 64;
        if (n < (int)sizeof s_buffer - 64) { /* the end */
            int used = n % 64, blocks = used < 56 ? 1 : 2;
            uint8_t *last = s_buffer + full * 64;

            memset(last + used, 0, blocks * 64 - used);
            last[used] = 0x80;
            for (i = 0; i < 5; i++)
                last[blocks * 64 - 1 - i] = (uint64_t)size * 8 >> 8 * i;
            full += blocks;
            n = 0;
        }
        sha_blocks(h, s_buffer, full);
    } while (n);
    sceIoClose(fd);
    for (i = 0; i < 8; i++)
        sprintf(text + 8 * i, "%08x", (unsigned)h[i]);
    return size;
}

/* --- parts of the report --- */

static int size_of(const char *path)
{
    SceIoStat s;
    int r;

    memset(&s, 0, sizeof s);
    r = sceIoGetstat(path, &s);
    return r < 0 ? r : (int)s.st_size;
}

/* a text file, at most its last <most> bytes; the line with the code of the WLAN connection stays out */
static void copy(const char *path, int most)
{
    int size = size_of(path), fd, n;
    char *line, *next;

    if (size < 0)
        return;
    note("\r\n----- %s, %d bytes%s\r\n", path, size, size > most ? ", its end" : "");
    fd = sceIoOpen(path, PSP_O_RDONLY, 0777);
    if (fd < 0) {
        note("cannot be opened: %08X\r\n", fd);
        return;
    }
    if (size > most)
        sceIoLseek32(fd, size - most, PSP_SEEK_SET);
    n = sceIoRead(fd, s_buffer, most < (int)sizeof s_buffer - 1 ? most : (int)sizeof s_buffer - 1);
    sceIoClose(fd);
    if (n <= 0)
        return;
    s_buffer[n] = 0;
    for (line = (char *)s_buffer; line; line = next) {
        next = strchr(line, '\n');
        if (next)
            *next++ = 0;
        if (!strncmp(line, "wlan_", 5))
            strcpy(line, "(wlan_...)");
        line[strcspn(line, "\r")] = 0;
        save(line, strlen(line));
        save("\r\n", 2);
    }
}

static int s_lines;

static void list(const char *folder, int depth) /* names and sizes */
{
    char path[256];
    SceIoDirent e;
    int d = sceIoDopen(folder), r, movies = 0;
    unsigned megabytes = 0;

    if (d < 0) {
        note("%s: %08X\r\n", folder, d);
        return;
    }
    while (memset(&e, 0, sizeof e), (r = sceIoDread(d, &e)) > 0 && s_lines < 300) {
        if (e.d_name[0] == '.')
            continue;
        if (strlen(e.d_name) > 4 && !strcasecmp(e.d_name + strlen(e.d_name) - 4, ".mp4")) {
            movies++;
            megabytes += (unsigned)e.d_stat.st_size >> 20;
            continue;
        }
        s_lines++;
        snprintf(path, sizeof path, "%s/%s", folder, e.d_name);
        if (FIO_S_ISDIR(e.d_stat.st_mode)) {
            note("  %s/\r\n", path);
            if (depth > 0 && strcasecmp(e.d_name, "Saves") && strcasecmp(e.d_name, "Memorycards")) /* the player's own */
                list(path, depth - 1);
        } else {
            note("  %s %u\r\n", path, (unsigned)e.d_stat.st_size);
        }
    }
    if (movies)
        note("  %s: %d movies, %u MB\r\n", folder, movies, megabytes);
    if (r < 0)
        note("  reading the folder: %08X\r\n", r);
    sceIoDclose(d);
}

/* --- the list: each row is on the screen and in the file --- */

enum { COLUMNS = 67, ROWS = 420, SHOWN = 33 };
#define WHITE 0xffffff
#define GREY 0xa8a8a8
#define GOLD 0x4fc8ff /* blue, green, red */
#define GREEN 0x60e060
#define RED 0x6060ff
#define BAR 0x502810

typedef struct { uint32_t color; char text[COLUMNS + 1]; } Row;
static Row s_row[ROWS];
static int s_rows;

static void row(uint32_t color, const char *format, ...)
{
    char text[200];
    va_list a;

    va_start(a, format);
    vsnprintf(text, sizeof text, format, a);
    va_end(a);
    note("%s\r\n", text); /* all of it, also what is too long for the screen */
    if (s_rows < ROWS) {
        s_row[s_rows].color = color;
        snprintf(s_row[s_rows++].text, COLUMNS + 1, "%s", text);
    }
}

static void head(const char *text)
{
    row(WHITE, "%s", "");
    row(GOLD, "%s", text);
}

static unsigned kb(uint32_t bytes) { return (bytes + 1023) / 1024; }

static void amount(uint32_t color, const char *name, unsigned size, const char *what) /* in KB */
{
    row(color, what && *what ? "  %-32s %6u KB  %s" : "  %-32s %6u KB", name, size, what);
}

static void drive(const char *device, const char *name)
{
    struct { uint32_t clusters, free, sectors, bytes, count; } d;
    void *at = &d;
    uint64_t one;

    memset(&d, 0, sizeof d);
    if (sceIoDevctl(device, 0x02425818, &at, sizeof at, NULL, 0) < 0 || !d.clusters)
        return;
    one = (uint64_t)d.bytes * d.count;
    row(WHITE, "  %-20s %u MB, %u MB free, clusters of %u KB", name, (unsigned)(d.clusters * one >> 20), (unsigned)(d.free * one >> 20), (unsigned)(one >> 10));
}

static const char *s_unitNames[] = { "PSP-1000", "PSP-2000", "PSP-3000", "PSP-3000", "PSP Go", "PSP (model 6)", "PSP-3000", "PSP-3000", "PSP-3000", "PSP-3000", "PSP Street (E1000)" };

static void system_info(void)
{
    static const char *const languages[] = { "Japanese", "English", "French", "Spanish", "German", "Italian", "Dutch", "Portuguese", "Russian", "Korean", "Chinese, traditional",
        "Chinese, simplified" };
    const unsigned fw = sceKernelDevkitVersion();
    const int model = psp_model(), cpu = scePowerGetCpuClockFrequency(), bus = scePowerGetBusClockFrequency();
    int value;
    ScePspDateTime t;

    row(GOLD, "PSP memory check, from OpenSpira %s", VERSION);
    if (sceRtcGetCurrentClockLocalTime(&t) >= 0)
        row(GREY, "%04d-%02d-%02d %02d:%02d, written to summarize.txt", t.year, t.month, t.day, t.hour, t.minute);
    head("This PSP");
    row(WHITE, "  %-20s %s (number %d)", "Model", psp_vita() ? "PS Vita, as a PSP-2000" : model >= 0 && model < (int)(sizeof s_unitNames / sizeof *s_unitNames) ? s_unitNames[model] : "unknown", model);
    row(WHITE, "  %-20s %s", "Memory built in", model == 0 ? "32 MB" : "64 MB");
    row(WHITE, "  %-20s %u.%u%u", "Firmware", fw >> 24, fw >> 16 & 15, fw >> 8 & 15);
    row(WHITE, "  %-20s %s (%08X, %08X)", "Custom firmware", size_of("ms0:/PSP/SAVEDATA/ARK_01234") >= 0 || size_of("ef0:/PSP/SAVEDATA/ARK_01234") >= 0 ? "ARK" : "another one",
        (unsigned)sctrlHENGetVersion(), (unsigned)sctrlSEGetVersion());
    row(WHITE, "  %-20s CPU %d MHz, bus %d MHz", "Clock at the start", cpu, bus);
    note("  start type %X\r\n", kuKernelInitApitype());
    if (scePowerIsBatteryExist() > 0) {
        value = scePowerGetBatteryLifePercent();
        row(WHITE, "  %-20s %d%%, %s", "Battery", value, scePowerIsPowerOnline() > 0 ? scePowerIsBatteryCharging() > 0 ? "charging" : "external power" : "in use");
        value = scePowerGetBatteryVolt();
        if (value > 0)
            row(WHITE, "  %-20s %d.%02d V, %d degrees Celsius", "", value / 1000, value % 1000 / 10, scePowerGetBatteryTemp());
        value = scePowerGetBatteryRemainCapacity();
        if (value > 0)
            row(WHITE, "  %-20s %d mAh left", "", value);
    } else {
        row(WHITE, "  %-20s none, external power", "Battery");
    }
    drive("ms0:", "Memory stick");
    if (model == MODEL_GO)
        drive("ef0:", "Internal storage");
    if (!sceUtilityGetSystemParamInt(PSP_SYSTEMPARAM_ID_INT_LANGUAGE, &value) && value >= 0 && value < (int)(sizeof languages / sizeof *languages))
        row(WHITE, "  %-20s %s", "Language", languages[value]);
    if (!sceUtilityGetSystemParamInt(PSP_SYSTEMPARAM_ID_INT_BUTTON_SWAP, &value))
        row(WHITE, "  %-20s %s", "Button to confirm", value ? "X" : "O");
}

/* --- the memory: who has it, and what the player can change --- */

static MemoryReport s_memory;
static Plugin s_plugin[PLUGINS];
static int s_plugins;

static uint32_t segments(const char *path) /* the memory that a module takes, 0 = unknown; also for a packed one (~PSP) */
{
    uint32_t h[13], part[8], end = 0;
    int fd = sceIoOpen(path, PSP_O_RDONLY, 0777), i;

    if (fd < 0)
        return 0;
    memset(h, 0, sizeof h);
    sceIoRead(fd, h, sizeof h);
    if (h[0] == 0x464c457f) {
        for (i = 0; i < (int)(h[11] & 0xffff) && i < 8; i++) {
            sceIoLseek32(fd, h[7] + i * 32, PSP_SEEK_SET);
            if (sceIoRead(fd, part, sizeof part) == sizeof part && part[0] == 1 && part[2] + part[5] > end)
                end = part[2] + part[5];
        }
    } else if (h[0] == 0x5053507e) {
        sceIoLseek32(fd, 0x54, PSP_SEEK_SET);
        sceIoRead(fd, &end, 4);
    }
    sceIoClose(fd);
    return end;
}

static int larger(const void *a, const void *b)
{
    const int x = *(const int *)a, y = *(const int *)b;

    return s_memory.module[x].size != s_memory.module[y].size ? (s_memory.module[x].size < s_memory.module[y].size ? 1 : -1) : x - y;
}

/* the modules of one kind, the largest first */
static void modules_of(int kind, const char *title)
{
    static int order[MEMORY_MODULES];
    const MemoryReport *m = &s_memory;
    char text[80];
    int i, n = 0;
    unsigned sum = 0;

    for (i = 0; i < m->count; i++)
        if (inventory_kind(s_plugin, s_plugins, m->module[i].name) == kind) {
            order[n++] = i;
            sum += kb(m->module[i].size);
        }
    snprintf(text, sizeof text, "%s: %d loaded, %u KB", title, n, sum);
    head(text);
    qsort(order, n, sizeof *order, larger);
    for (i = 0; i < n; i++) {
        const char *name = m->module[order[i]].name, *what = kind == OF_FIRMWARE ? inventory_purpose(name) : 0;
        const int p = kind == OF_PLUGIN ? inventory_plugin(s_plugin, s_plugins, name) : -1, takes = inventory_counts(m, m->module[order[i]].text);

        amount(p >= 0 && takes ? RED : WHITE, p >= 0 ? s_plugin[p].file : name, kb(m->module[order[i]].size), p >= 0 ? takes ? "from the programs" : "system's memory" : what);
    }
    if (kind == OF_PLUGIN)
        for (i = 0; i < s_plugins; i++)
            if (!s_plugin[i].loaded)
                row(GREY, "  %-32s switched on, but not loaded now", s_plugin[i].file);
    if (!n && (kind != OF_PLUGIN || !s_plugins))
        row(GREY, "  None");
}

static void memory(const char *own)
{
    static const char *const use[MEMORY_PARTITIONS] = { "", "kernel", "PROGRAMS", "kernel", "kernel", "lent to dialogs", "programs again", "", "kernel, held back", "held back",
        "", "held back", "" };
    static char text[8192];
    const int small = psp_model() == MODEL_1000;
    MemoryReport *m = &s_memory;
    SceKernelModuleInfo self = { .size = sizeof self };
    char path[256];
    unsigned mine = 768, need = 0, have, left = kb(sceKernelTotalFreeMemSize()), held = 0, others = 0, all; /* mine: this program's heap and stack */
    int i, error, number = 0, left_file = -1;

    if (sceKernelQueryModuleInfo(sceKernelGetModuleIdByAddress(memory), &self) >= 0)
        mine += kb(self.text_size + self.data_size + self.bss_size);
    snprintf(path, sizeof path, "%.*sMEMORY.PRX", (int)(strrchr(own, '/') + 1 - own), own);
    error = inventory_read(path, m);
    if (error) {
        snprintf(path, sizeof path, "%.*smodules.txt", (int)(strrchr(own, '/') + 1 - own), own);
        if (!inventory_file(path, m, &left_file))
            error = 0;
    }
    if (m->tachyon || m->baryon || m->pommel)
        row(WHITE, "  %-20s Tachyon %08X, Baryon %08X, Pommel %08X", "Chips", (unsigned)m->tachyon, (unsigned)m->baryon, (unsigned)m->pommel);
    left = left_file >= 0 ? (unsigned)left_file : left;
    s_plugins = inventory_plugins(s_plugin, m, text, sizeof text);
    for (i = 7; i < MEMORY_PARTITIONS; i++)
        if (m->partition[i].result >= 0 && m->partition[i].start >= 0x88800000)
            held += m->partition[i].free / 1024;
    have = m->partition[2].size ? kb(m->partition[2].size) : left + mine;
    for (i = 0; i < m->count; i++)
        if (!inventory_ours(m->module[i].name) && (m->module[i].text & 0x0fffffff) - (m->partition[2].start & 0x0fffffff) < m->partition[2].size)
            others += kb(m->module[i].size);

    head("Memory for programs");
    amount(WHITE, "All together", have, "");
    amount(WHITE, "Plugins and modules in it", others, "");
    amount(WHITE, "This program", mine, "");
    if (have > others + mine + left)
        amount(WHITE, "Buffers of system and plugins", have - others - mine - left, "");
    amount(GREEN, "Free", left, "");
    amount(WHITE, "Largest free block", left_file >= 0 ? left : kb(sceKernelMaxFreeMemSize()), "");
    if (held)
        amount(GREY, "Held back by the firmware", held, "");
    if (m->partition[1].size)
        amount(GREY, "Free in the system's memory", m->partition[1].free / 1024, "not for programs");

    if (s_placeCount) {
        snprintf(path, sizeof path, "%s/" PATH_PROGRAM, s_places[0]);
        need = kb(segments(path));
    }
    if (!need)
        need = NEED_PROGRAM;
    all = left + mine;
    i = m->partition[11].result >= 0 && m->partition[11].free >= NEED_EXTRA << 10 ? NEED_EXTRA : 0;
    if (s_internal) {
        head("OpenSpira lies in the system storage");
        row(RED, "  It runs only from the memory stick (M2): copy its folder there.");
    }
    head("Is that enough for OpenSpira?");
    {
        const unsigned least = need + (small ? NEED_START_SMALL + NEED_SMALL_REST + NEED_SMALL_GAME : NEED_START + NEED_LARGE - i);
        const unsigned whole = need + (small ? NEED_START_SMALL + NEED_SMALL_REST + NEED_SMALL_ALL : NEED_START + NEED_LARGE_ALL - i);

        amount(WHITE, "It can have", all, "");
        amount(WHITE, "It needs", whole, s_placeCount ? "" : "(about)");
        if (all >= whole)
            row(GREEN, small ? "  Yes. The PSP-1000 is experimental: large places can still stop." : "  Yes");
        else
            row(RED, all >= least ? "  Only just, %u KB are missing for everything" : "  No, %u KB are missing", (all >= least ? whole : least) - all);
    }

    for (i = 0; i < m->count && !(inventory_plugin(s_plugin, s_plugins, m->module[i].name) >= 0 && inventory_counts(m, m->module[i].text)); i++) {}
    if (i < m->count)
        row(RED, "  Red: takes memory from OpenSpira, can be switched off");
    head("Suggestions for more free memory");
    if (!small && have < 40 * 1024)
        row(WHITE, "  %d. XMB, Custom Firmware Settings, Use Extra Memory: Auto or MAX", ++number);
    for (i = 0; i < m->count; i++) {
        const int p = inventory_plugin(s_plugin, s_plugins, m->module[i].name);

        if (p >= 0 && inventory_counts(m, m->module[i].text))
            row(RED, "  %d. The plugin %s: %u KB and its buffers", ++number, s_plugin[p].file, kb(m->module[i].size));
    }
    if (!number)
        row(WHITE, "  Nothing");

    if (error) {
        head("The list of the modules cannot be read");
        row(RED, "  %08X, %d. It needs a custom firmware for 6.60 or 6.61.", (unsigned)error, m->done);
    } else {
        modules_of(OF_PLUGIN, "Plugins");
        modules_of(OF_CFW, "Custom firmware");
        modules_of(OF_FIRMWARE, "Firmware of the PSP");
    }

    /* for the developer: only in the file */
    note("\r\nDetails: the parts of the memory\r\n");
    for (i = 1; i < MEMORY_PARTITIONS; i++)
        if (m->partition[i].result >= 0 && m->partition[i].start)
            note("  part %2d %08X %6u KB, free %6u KB, largest %6u KB, attribute %X  %s\r\n", i, (unsigned)m->partition[i].start, (unsigned)m->partition[i].size / 1024,
                 (unsigned)m->partition[i].free / 1024, (unsigned)m->partition[i].largest / 1024, (unsigned)m->partition[i].attribute, use[i]);
    note("\r\nDetails: all modules, in the order of loading\r\n");
    for (i = 0; i < m->count; i++)
        note("  module %-27s %08X %7u bytes, attribute %04X%s\r\n", m->module[i].name, (unsigned)m->module[i].text, (unsigned)m->module[i].size,
             (unsigned)m->module[i].attribute, inventory_counts(m, m->module[i].text) ? ", in the memory for programs" : "");
    note("\r\nDetails: the plugins that are switched on\r\n");
    for (i = 0; i < s_plugins; i++)
        note("  %s in %s, module %s, %s\r\n", s_plugin[i].file, s_pluginLists[s_plugin[i].list], s_plugin[i].module, s_plugin[i].loaded ? "loaded" : "not loaded now");
}

static void draw(int top)
{
    int i;

    for (i = 0; i <= SHOWN; i++) {
        const Row *r = top + i < s_rows ? &s_row[top + i] : 0;
        char text[COLUMNS + 1];

        pspDebugScreenSetXY(0, i);
        if (i == SHOWN) {
            snprintf(text, sizeof text, "Up/Down, L/R: scroll   %sO: end   %d%%", s_placeCount ? "X: check OpenSpira   " : "", s_rows > SHOWN ? top * 100 / (s_rows - SHOWN) : 100);
            pspDebugScreenSetBackColor(BAR);
            pspDebugScreenSetTextColor(WHITE);
        } else {
            snprintf(text, sizeof text, "%s", r ? r->text : "");
            pspDebugScreenSetBackColor(r && r->color == GOLD ? BAR : 0);
            pspDebugScreenSetTextColor(r ? r->color : WHITE);
        }
        pspDebugScreenPrintf("%-67s", text);
    }
    pspDebugScreenSetBackColor(0);
    pspDebugScreenSetTextColor(WHITE);
}


/* PSP/GAME/OPENSPIRA, or a category's folder with it */
static void find(void)
{
    static const char *const roots[] = { "ms0:/PSP/GAME", "ef0:/PSP/GAME" };
    char path[256];
    SceIoDirent e;
    int i, d;

    for (i = 0; i < 2; i++) {
        d = sceIoDopen(roots[i]);
        if (d < 0)
            continue;
        while (memset(&e, 0, sizeof e), sceIoDread(d, &e) > 0) {
            if (e.d_name[0] == '.' || !FIO_S_ISDIR(e.d_stat.st_mode))
                continue;
            snprintf(path, sizeof path, strcasecmp(e.d_name, "OPENSPIRA") ? "%s/%s/OPENSPIRA" : "%s/%s", roots[i], e.d_name);
            if (i && size_of(path) >= 0) {
                s_internal = 1; /* does not run there, see boot/boot.c */
            } else if (s_placeCount < 4) {
                char file[300];

                snprintf(file, sizeof file, "%s/EBOOT.PBP", path);
                if (size_of(file) >= 0)
                    snprintf(s_places[s_placeCount++], sizeof *s_places, "%s", path);
            }
        }
        sceIoDclose(d);
    }
}

static void start_file(const char *folder) /* what the XMB looks at */
{
    char path[256];
    uint32_t head[10];
    int fd, n, i;

    snprintf(path, sizeof path, "%s/EBOOT.PBP", folder);
    fd = sceIoOpen(path, PSP_O_RDONLY, 0777);
    if (fd < 0)
        return;
    memset(head, 0, sizeof head);
    sceIoRead(fd, head, sizeof head);
    note("EBOOT.PBP:");
    for (i = 0; i < 10; i++)
        note(" %X", (unsigned)head[i]);
    note("\r\nPARAM.SFO:");
    n = head[3] - head[2] < 1024 ? head[3] - head[2] : 0;
    sceIoLseek32(fd, head[2], PSP_SEEK_SET);
    n = sceIoRead(fd, s_buffer, n);
    sceIoClose(fd);
    for (i = 0; i < n; i++) {
        char c[2] = { s_buffer[i] >= 32 && s_buffer[i] < 127 ? s_buffer[i] : '.', 0 };

        note("%s%s", i % 64 ? "" : "\r\n  ", c);
    }
    note("\r\n");
}

/* what VERSION.TXT names: the modules, and the battle effects, which are not in a folder of their own in a version before December 2026 */
static char s_modules[16][64], s_overlays[64];
static int s_moduleCount;

static int ends(const char *name, const char *with)
{
    int n = strlen(name) - strlen(with);

    return n >= 0 && !strcasecmp(name + n, with);
}

static void files(const char *folder) /* against VERSION.TXT */
{
    static char text[2048];
    char path[256], name[64], want[72], have[72];
    char *line;
    int fd, n, size, got, count = 0;
    unsigned t;

    s_moduleCount = 0;
    strcpy(s_overlays, PATH_OVERLAYS);
    snprintf(path, sizeof path, "%s/VERSION.TXT", folder);
    fd = sceIoOpen(path, PSP_O_RDONLY, 0777);
    n = fd < 0 ? fd : sceIoRead(fd, text, sizeof text - 1);
    if (fd >= 0)
        sceIoClose(fd);
    if (n <= 0) {
        show("  VERSION.TXT cannot be read: %08X\n", n);
        s_faults++;
        return;
    }
    text[n] = 0;
    line = strstr(text, "build ");
    show("  Version: %.18s\n", line ? line : "?");
    for (line = text; line; line = strchr(line, '\n')) {
        line += *line == '\n';
        if (sscanf(line, "file %63s %d %71s", name, &size, want) != 3)
            continue;
        if (ends(name, ".prx") && s_moduleCount < (int)(sizeof s_modules / sizeof *s_modules))
            strcpy(s_modules[s_moduleCount++], name);
        if (ends(name, "overlays.bin"))
            strcpy(s_overlays, name);
        snprintf(path, sizeof path, "%s/%s", folder, name);
        t = sceKernelGetSystemTimeLow();
        got = sha_file(path, have);
        t = (sceKernelGetSystemTimeLow() - t) / 1000;
        count++;
        if (got < 0) {
            show("  %-20s cannot be read: %08X\n", name, got);
            s_faults++;
        } else if (got != size || strcmp(want, have)) {
            show("  %-20s is damaged: %d of %d bytes\n", name, got, size);
            note("    %s\r\n", have);
            s_faults++;
        } else {
            note("  %s is right, %d bytes, %u ms\r\n", name, got, t);
        }
    }
    show("  %d files compared\n", count);
}

/* how many files the memory stick's driver has open at once */
static void handles(const char *folder)
{
    char path[256];
    int fd[40], n = 0, r = 0;

    snprintf(path, sizeof path, "%s/%s", folder, s_overlays);
    while (n < 40 && (r = sceIoOpen(path, PSP_O_RDONLY, 0777)) >= 0)
        fd[n++] = r;
    show("  %d files can be open at once (then %08X)\n", n, r < 0 ? r : 0);
    while (n > 0)
        sceIoClose(fd[--n]);
}

/* the time to find a place in a large file and to read there: the game's data are up to 1 GB in one file */
static void places(const char *folder)
{
    static const char *const names[] = { "SCES-50490/DATA_00.BIN", "SCES-50490/MOVIE_00.BIN", "SCES-50492/DATA_00.BIN", "SCES-50492/MOVIE_00.BIN" };
    static char data[262144] __attribute__((aligned(64)));
    char path[256];
    unsigned i, k;

    for (i = 0; i < 4; i++) {
        SceInt64 size;
        u32 start, one, most = 0, all = 0;
        int fd;

        snprintf(path, sizeof path, "%s/gamedata/%s", folder, names[i]);
        fd = sceIoOpen(path, PSP_O_RDONLY, 0777);
        if (fd < 0)
            continue;
        size = sceIoLseek(fd, 0, PSP_SEEK_END);
        for (k = 0; k < 32; k++) { /* there and back again */
            start = sceKernelGetSystemTimeLow();
            sceIoLseek(fd, size / 33 * (k * 19 % 32) & ~2047LL, PSP_SEEK_SET);
            sceIoRead(fd, data, 8192);
            one = sceKernelGetSystemTimeLow() - start;
            all += one;
            most = one > most ? one : most;
        }
        start = sceKernelGetSystemTimeLow();
        sceIoLseek(fd, 0, PSP_SEEK_SET);
        for (k = 0; k < 16; k++)
            sceIoRead(fd, data, sizeof data);
        one = sceKernelGetSystemTimeLow() - start;
        sceIoClose(fd);
        show("  %s, %u MB: 8 KB anywhere %u.%u ms, at most %u.%u; 4 MB in %u ms\n", names[i], (unsigned)(size >> 20), (unsigned)(all / 32000), (unsigned)(all / 3200 % 10),
             (unsigned)(most / 1000), (unsigned)(most / 100 % 10), (unsigned)(one / 1000));
    }
}

static void modules(const char *folder) /* loaded, not started */
{
    char path[256];
    int i;
    SceKernelLMOption kernel = { .size = sizeof kernel, .mpidtext = PSP_MEMORY_PARTITION_KERNEL, .mpiddata = PSP_MEMORY_PARTITION_KERNEL, .access = 1 };
    int id, r;

    for (i = 0; i < s_moduleCount; i++) {
        const char *name = s_modules[i];

        snprintf(path, sizeof path, "%s/%s", folder, name);
        note("  loading %s ...\r\n", name);
        id = sceKernelLoadModule(path, 0, ends(name, "mefirm.prx") || ends(name, "meboot.prx") ? &kernel : NULL); /* as OpenSpira does it */
        if (id < 0) {
            show("  %-20s cannot be loaded: %08X\n", name, id);
            s_faults++;
            continue;
        }
        note("  loaded, free now %u KB\r\n", (unsigned)sceKernelTotalFreeMemSize() / 1024);
        r = sceKernelUnloadModule(id);
        if (r < 0)
            note("  not unloaded: %08X\r\n", r);
    }
    show("  %d modules tried\n", s_moduleCount);
}

static void logs(const char *folder)
{
    static const char *const names[] = { LOG_START, LOG_CRASH, LOG_HANG, LOG_LAST, "config/" NAME_SETTINGS, "config/" NAME_COMMANDS, PATH_LOGS "record_1.log",
                                         /* a version before December 2026 */
                                         "Config/start.txt", "Config/crash.txt", "Config/hang.txt", "Config/log.txt", "Config/" NAME_SETTINGS_OLD, "Config/" NAME_COMMANDS_OLD, "Config/record_1.txt" };
    char path[256];
    unsigned i;

    for (i = 0; i < sizeof names / sizeof *names; i++) {
        snprintf(path, sizeof path, "%s/%s", folder, names[i]);
        copy(path, 100000);
    }
}

static int recording(const char *path) /* 1 = the file is this program's */
{
    char text[64];
    int fd = sceIoOpen(path, PSP_O_RDONLY, 0777), n;

    if (fd < 0)
        return 0;
    n = sceIoRead(fd, text, sizeof text);
    sceIoClose(fd);
    return n == sizeof RECORDING - 1 && !memcmp(text, RECORDING, n);
}

static void write_new(const char *path, const char *text)
{
    int fd = sceIoOpen(path, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777);

    if (fd >= 0) {
        sceIoWrite(fd, text, strlen(text));
        sceIoClose(fd);
    }
}

/* the two files that have a start written down, where the version in this folder looks for them */
static const char *place(const char *folder, int trace)
{
    static char path[256];

    snprintf(path, sizeof path, "%s/" PATH_OVERLAYS, folder);
    if (size_of(path) >= 0)
        snprintf(path, sizeof path, "%s/%s", folder, trace ? LOG_START : "config/" NAME_COMMANDS);
    else
        snprintf(path, sizeof path, "%s/Config/%s", folder, trace ? "start.txt" : NAME_COMMANDS_OLD);
    return path;
}

static void start(const char *folder)
{
    static char path[256];
    static struct SceKernelLoadExecVSHParam p;
    int r;

    snprintf(path, sizeof path, "%s/config", folder);
    sceIoMkdir(path, 0777);
    snprintf(path, sizeof path, "%s/logs", folder);
    sceIoMkdir(path, 0777);
    if (size_of(place(folder, 0)) < 0)
        write_new(place(folder, 0), RECORDING);
    write_new(place(folder, 1), "started by PSP memory check\r\n"); /* where this file is, the steps of the start go into it */
    snprintf(path, sizeof path, "%s/EBOOT.PBP", folder);
    show("\nStarting %s ...\n", path);
    memset(&p, 0, sizeof p);
    p.size = sizeof p;
    p.args = strlen(path) + 1;
    p.argp = path;
    p.key = "game";
    sctrlSESetBootConfFileIndex(0);
    sctrlSESetUmdFile("");
    r = path[0] == 'e' ? sctrlKernelLoadExecVSHEf2(path, &p) : sctrlKernelLoadExecVSHMs2(path, &p);
    show("The system refuses to start it: %08X\n", r);
}

/* why does OpenSpira not start? */
static void check_program(void)
{
    int i;

    pspDebugScreenClear();
    s_faults = 0;
    for (i = 0; i < s_placeCount; i++) {
        show("\n%s\n", s_places[i]);
        start_file(s_places[i]);
        show("  Comparing the files, this takes a moment ...\n");
        files(s_places[i]);
        handles(s_places[i]);
        places(s_places[i]);
        modules(s_places[i]);
        s_lines = 0;
        list(s_places[i], 3);
        logs(s_places[i]);
        if (recording(place(s_places[i], 0)))
            sceIoRemove(place(s_places[i], 0));
        sceIoRemove(place(s_places[i], 1));
    }
    copy("ms0:/SEPLUGINS/PLUGINS.TXT", 8000);
    copy("ms0:/SEPLUGINS/SETTINGS.TXT", 8000);
    copy("ms0:/PSP/SAVEDATA/ARK_01234/PLUGINS.TXT", 8000);
    copy("ms0:/PSP/SAVEDATA/ARK_01234/SETTINGS.TXT", 8000);
    note("\r\n----- end, %d faults\r\n", s_faults);
    show("\n%s\nAdded to %s\n", s_faults ? "There are faults, see above." : "No fault found.", s_report);
    show("\nX: start OpenSpira without the XMB\nO: back to the list\n");
}

static unsigned pressed(void) /* waits for a button; the directions and shoulder buttons repeat */
{
    static unsigned old;
    static int held;
    SceCtrlData pad;
    unsigned hit;

    for (;;) {
        sceKernelDelayThread(16000);
        sceCtrlPeekBufferPositive(&pad, 1);
        pad.Buttons &= PSP_CTRL_UP | PSP_CTRL_DOWN | PSP_CTRL_LEFT | PSP_CTRL_RIGHT | PSP_CTRL_LTRIGGER | PSP_CTRL_RTRIGGER | PSP_CTRL_CROSS | PSP_CTRL_CIRCLE;
        hit = pad.Buttons & ~old;
        held = pad.Buttons && pad.Buttons == old ? held + 1 : 0;
        old = pad.Buttons;
        if (held > 20 && held % 3 == 0)
            hit = pad.Buttons & ~(PSP_CTRL_CROSS | PSP_CTRL_CIRCLE);
        if (hit)
            return hit;
    }
}

int main(int argc, char **argv)
{
    const char *own = argc > 0 && strrchr(argv[0], '/') ? argv[0] : "ms0:/PSP/GAME/MEMORYCHECK/EBOOT.PBP";
    unsigned hit = 0;
    int top = 0, last;

    snprintf(s_report, sizeof s_report, "%.*ssummarize.txt", (int)(strrchr(own, '/') + 1 - own), own);
    pspDebugScreenInit();
    pspDebugScreenPuts("Looking at the PSP ...\n");
    sceIoRemove(s_report);
    s_hold = 1;
    system_info();
    flush();
    scePowerSetClockFrequency(333, 333, 166); /* the checksums take a while */
    find();
    memory(own);
    s_hold = 0;
    flush();
    if (s_unsaved && s_rows > 1) {
        s_row[1].color = RED;
        snprintf(s_row[1].text, sizeof s_row[1].text, "summarize.txt could not be written. Is the memory stick full?");
    }
    last = s_rows > SHOWN ? s_rows - SHOWN : 0;
    pspDebugScreenClear();
    for (;;) {
        draw(top);
        hit = pressed();
        if (hit & PSP_CTRL_CIRCLE)
            break;
        if (hit & PSP_CTRL_CROSS && s_placeCount) {
            check_program();
            do {
                hit = pressed();
                if (hit & PSP_CTRL_CROSS)
                    start(s_places[0]);
            } while (!(hit & PSP_CTRL_CIRCLE));
            pspDebugScreenClear();
            continue;
        }
        top += hit & PSP_CTRL_DOWN ? 1 : hit & PSP_CTRL_UP ? -1 : hit & (PSP_CTRL_RIGHT | PSP_CTRL_RTRIGGER) ? SHOWN - 1 : hit & (PSP_CTRL_LEFT | PSP_CTRL_LTRIGGER) ? 1 - SHOWN : 0;
        top = top < 0 ? 0 : top > last ? last : top;
    }
    sceKernelExitGame();
    return 0;
}
