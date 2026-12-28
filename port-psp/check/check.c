/* "OpenSpira Check": a small program of its own for a PSP on which OpenSpira does not start. It looks at the system, compares OpenSpira's files with
 * VERSION.TXT, loads each module without starting it, shows who has the memory (MEMORY.PRX) and what the player can change about it, and writes all of it with the logs that OpenSpira left into one file, REPORT.TXT beside its
 * EBOOT.PBP. Then it can start OpenSpira without the XMB: if the system refuses, it shows the error number, and OpenSpira writes each step
 * of its start to logs/startup.log, which the next run of this program puts into the report.
 * The report has no game data, saves, names or addresses. Each line is on the memory stick before the next step begins. */
#include <kubridge.h>
#include <pspctrl.h>
#include <pspdebug.h>
#include <pspkernel.h>
#include <psploadexec_kernel.h>
#include <psppower.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <systemctrl.h>
#include <systemctrl_se.h>
#include "memory.h"
#include "../src/paths.h"

PSP_MODULE_INFO("OpenSpiraCheck", PSP_MODULE_USER, 1, 0);
PSP_MAIN_THREAD_ATTR(PSP_THREAD_ATTR_USER);
PSP_HEAP_SIZE_KB(512);

#define RECORDING "debugging=stick\r\n" /* a debug.cfg with nothing else is this program's own */

static char s_report[256], s_places[4][160];
static int s_placeCount, s_faults;
static uint8_t s_buffer[128 * 1024] __attribute__((aligned(64)));

static void save(const void *data, int size)
{
    int fd = sceIoOpen(s_report, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_APPEND, 0777);

    if (fd >= 0) {
        sceIoWrite(fd, data, size);
        sceIoClose(fd);
    }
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

static void system_info(void)
{
    static const char *const models[] = { "PSP-1000", "PSP-2000", "PSP-3000", "PSP-3000", "PSP Go", "(5)", "PSP-3000", "PSP-3000", "PSP-3000", "PSP-3000", "PSP Street" };
    unsigned fw = sceKernelDevkitVersion();
    int model = kuKernelGetModel(), ids[64], count = 0, i;
    SceKernelModuleInfo m;

    show("Firmware %u.%u%u, %s (%d), CFW %08X %08X\n", fw >> 24, fw >> 16 & 15, fw >> 8 & 15,
         model >= 0 && model < 11 ? models[model] : "PSP?", model, (unsigned)sctrlHENGetVersion(), (unsigned)sctrlSEGetVersion());
    show("Free memory %u KB, largest block %u KB\n", (unsigned)sceKernelTotalFreeMemSize() / 1024, (unsigned)sceKernelMaxFreeMemSize() / 1024);
    note("start type %X, CPU %d MHz, bus %d MHz\r\n", kuKernelInitApitype(), scePowerGetCpuClockFrequency(), scePowerGetBusClockFrequency());
    if (sceKernelGetModuleIdList(ids, sizeof ids, &count) >= 0) {
        for (i = 0; i < count && i < 64; i++) {
            memset(&m, 0, sizeof m);
            m.size = sizeof m;
            if (sceKernelQueryModuleInfo(ids[i], &m) >= 0)
                note("module %s %08X %X\r\n", m.name, m.text_addr, m.text_size);
        }
    }
}

/* --- the memory: who has it, and what the player can change --- */

#define SPARE_KB 16384 /* what boot.c wants beside the program */

static MemoryReport s_memory;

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

/* The lines of a PLUGINS.TXT that are on: where the plugin runs, and what it takes there. A name without a device lies in the file's folder. */
static uint32_t plugins(const char *path)
{
    static char text[8192];
    char file[256], *line, *next, *name, *on;
    uint32_t size, sum = 0;
    int fd = sceIoOpen(path, PSP_O_RDONLY, 0777), n, here;

    n = fd < 0 ? 0 : sceIoRead(fd, text, sizeof text - 1);
    if (fd >= 0)
        sceIoClose(fd);
    text[n > 0 ? n : 0] = 0;
    for (line = text; line; line = next) {
        next = strchr(line, '\n');
        if (next)
            *next++ = 0;
        line += strspn(line, " \t");
        line[strcspn(line, "\r")] = 0;
        name = strchr(line, ',');
        for (n = 0; line[n] && line[n] != ','; n++)
            line[n] |= line[n] >= 'A' && line[n] <= 'Z' ? 32 : 0;
        on = name ? strchr(name + 1, ',') : 0;
        if (*line == '#' || *line == ';' || !on)
            continue;
        *name++ = *on++ = 0;
        name += strspn(name, " \t");
        on += strspn(on, " \t");
        if (strncasecmp(on, "on", 2) && *on != '1' && strncasecmp(on, "true", 4) && strncasecmp(on, "enabled", 7))
            continue;
        name[strcspn(name, " \t")] = 0;
        snprintf(file, sizeof file, "%.*s%s", strchr(name, ':') ? 0 : (int)(strrchr(path, '/') + 1 - path), path, name);
        size = segments(file);
        here = strstr(line, "always") || strstr(line, "all") || strstr(line, "game") || strstr(line, "homebrew") || strstr(line, "app") || strchr(line, '/');
        show("  plugin %s (%s): %u KB, %s\n", strrchr(name, '/') ? strrchr(name, '/') + 1 : name, line, (unsigned)(size + 1023) / 1024,
             here ? "loaded WITH OpenSpira" : "not loaded with OpenSpira");
        if (here)
            sum += size;
    }
    return sum;
}

static int of_sony(const char *name)
{
    return !strncmp(name, "sce", 3) || !strncmp(name, "vsh", 3) || !strncmp(name, "Sce", 3);
}

static void memory(const char *own)
{
    static const char *const use[MEMORY_PARTITIONS] = { "", "kernel", "PROGRAMS", "kernel", "kernel", "lent to dialogs", "programs again", "", "kernel, held back", "held back",
        "", "held back", "" };
    static const char *const lists[] = { "ms0:/SEPLUGINS/PLUGINS.TXT", "ef0:/SEPLUGINS/PLUGINS.TXT", "ms0:/PSP/SAVEDATA/ARK_01234/PLUGINS.TXT",
        "ef0:/PSP/SAVEDATA/ARK_01234/PLUGINS.TXT" };
    MemoryReport *m = &s_memory, *link = m;
    char path[256];
    uint32_t need = 0, with = 0, spare = 0, have, others = 0;
    int id, i, status;

    show("\nMemory\n");
    snprintf(path, sizeof path, "%.*sMEMORY.PRX", (int)(strrchr(own, '/') + 1 - own), own);
    id = sceKernelLoadModule(path, 0, NULL);
    if (id >= 0) {
        sceKernelDcacheWritebackInvalidateRange(m, sizeof *m);
        i = sceKernelStartModule(id, sizeof link, &link, &status, NULL);
        if (i < 0)
            note("  MEMORY.PRX not started: %08X\r\n", i);
    }
    if (id < 0 || m->done != 1)
        show("  The list is not complete (%08X, %d).\n", id, m->done);
    if (s_placeCount) {
        snprintf(path, sizeof path, "%s/OpenSpira.prx", s_places[0]);
        need = (segments(path) + 1023) / 1024;
    }
    for (i = 1; i < MEMORY_PARTITIONS; i++) {
        if (m->partition[i].result < 0 || !m->partition[i].start)
            continue;
        note("  part %2d %08X %6u KB, free %6u KB, largest %6u KB, attribute %X  %s\r\n", i, (unsigned)m->partition[i].start, (unsigned)m->partition[i].size / 1024,
             (unsigned)m->partition[i].free / 1024, (unsigned)m->partition[i].largest / 1024, (unsigned)m->partition[i].attribute, use[i]);
        if (i > 6 && m->partition[i].start >= 0x88800000)
            spare += m->partition[i].free / 1024;
    }
    for (i = 0; i < m->count; i++) {
        int foreign = !of_sony(m->module[i].name), low = (m->module[i].text & 0x0fffffff) >= 0x08800000;

        note("  module %-27s %08X %7u bytes, attribute %04X%s%s\r\n", m->module[i].name, (unsigned)m->module[i].text, (unsigned)m->module[i].size,
             (unsigned)m->module[i].attribute, foreign ? ", not Sony's" : "", low ? ", in the memory for programs" : "");
        if (low && strncmp(m->module[i].name, "OpenSpira", 9) && strcmp(m->module[i].name, "sceKernelLibrary"))
            others += m->module[i].size;
    }
    for (i = 0; i < (int)(sizeof lists / sizeof *lists); i++)
        with += plugins(lists[i]);

    have = m->partition[2].size / 1024;
    if (!have)
        have = sceKernelTotalFreeMemSize() / 1024;
    show("  Programs have %u KB, OpenSpira itself takes %u KB\n", (unsigned)have, (unsigned)need);
    show("  Modules of others in it: %u KB\n", (unsigned)(others + 1023) / 1024);
    show("  Free but held back by the firmware: %u KB\n", (unsigned)spare);
    show("\nWhat you can change:\n");
    i = 0;
    if (have < 40 * 1024)
        show("  %d. Extra memory is off: XMB, Custom Firmware Settings,\n     Use Extra Memory: Auto or MAX.\n", ++i);
    else if (need && have < need + SPARE_KB)
        show("  %d. Set Use Extra Memory to MAX, %u KB are missing.\n", ++i, (unsigned)(need + SPARE_KB - have));
    if (with)
        show("  %d. Switch off the plugins marked WITH: %u KB.\n", ++i, (unsigned)(with + 1023) / 1024);
    if (!i)
        show("  Nothing: extra memory is on, no plugin takes any.\n");
    if (spare >= 256)
        show("  (The %u KB held back are for OpenSpira's developer to use.)\n", (unsigned)spare);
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
            if (s_placeCount < 4) {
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
    write_new(place(folder, 1), "started by OpenSpira Check\r\n"); /* where this file is, the steps of the start go into it */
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

int main(int argc, char **argv)
{
    const char *own = argc > 0 ? argv[0] : "ms0:/PSP/GAME/OSCHECK/EBOOT.PBP";
    const char *slash = strrchr(own, '/');
    SceCtrlData pad;
    int i, old = 0;

    snprintf(s_report, sizeof s_report, "%.*sREPORT.TXT", slash ? (int)(slash + 1 - own) : 0, own);
    pspDebugScreenInit();
    sceIoRemove(s_report);
    show("OpenSpira Check, version 4\n\n");
    system_info();
    scePowerSetClockFrequency(333, 333, 166); /* the checksums take a while */
    find();
    if (!s_placeCount) {
        show("\nOpenSpira is not on this memory stick (PSP/GAME/OPENSPIRA).\n");
        s_faults++;
    }
    memory(slash ? own : "ms0:/PSP/GAME/OSCHECK/EBOOT.PBP");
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
    show("\n%s\nThe report is saved: %s\n", s_faults ? "There are faults, see above." : "No fault found.", s_report);
    show("\n%sO: back to the XMB\n", s_placeCount ? "X: start OpenSpira without the XMB\n" : "");
    for (;;) {
        sceKernelDelayThread(20000);
        sceCtrlPeekBufferPositive(&pad, 1);
        if (!old && pad.Buttons & PSP_CTRL_CROSS && s_placeCount)
            start(s_places[0]);
        if (!old && pad.Buttons & PSP_CTRL_CIRCLE)
            break;
        old = pad.Buttons & (PSP_CTRL_CROSS | PSP_CTRL_CIRCLE);
    }
    sceKernelExitGame();
    return 0;
}
