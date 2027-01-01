/* The battle effects (magic, techniques, summons, Overdrives, scenes in battle). On the PS2 each is a program that the game loads from the
 * disc to 0x01B00000 and calls through the pointers at its start. The PSP has the same programs compiled for it in data/overlays.bin
 * (tools/overlays.py describes the file). When the game has read an effect's file, its code comes from there and the pointers in the
 * file's data become host pointers. The PS2's machine code in the file is dead then; the lists for this work use its place. */
#include "ee_mem.h"
#include "host.h"
#include "paths.h"
#include "ulv.h"
#include <psputils.h>
#include <string.h>
#include <stdio.h>

#define PLACE 0x01B00000u

/* overlay_imports.S, made together with overlays.bin */
extern const uint32_t overlay_build, overlay_imports[], overlay_func_count, overlay_code_max;
extern const struct { uint32_t ee; void *host; } overlay_funcs[];
extern uint8_t overlay_code[]; /* overlay_code_max bytes */

typedef struct { uint32_t code, relocs, funcs, dataEnd; } Part;

static void relocate(const uint32_t *r, const uint32_t *end)
{
    while (r < end) {
        uint32_t *w = (uint32_t *)overlay_code + (*r & 0xFFFF), sym = *r >> 18, type = *r++ >> 16 & 3;
        uint32_t base = sym == 0 ? (uint32_t)overlay_code : sym == 1 ? (uint32_t)ee_mem : overlay_imports[sym - 2];

        switch (type) {
        case 0: *w += base; break;
        case 1: *w = (*w & 0xFC000000) | (((*w << 2 & 0x0FFFFFFF) + base) >> 2 & 0x03FFFFFF); break;
        case 2: *w = (*w & 0xFFFF0000) | ((*w << 16) + *r++ + base + 0x8000) >> 16; break;
        case 3: *w = (*w & 0xFFFF0000) | ((*w + base) & 0xFFFF); break;
        }
    }
}

/* the main program's function at a PS2 address of the disc in use; 0 = none that the effects' data points to */
static void *main_function(uint32_t a)
{
    int lo = 0, hi = overlay_func_count;

    if (ee_region == REGION_DE)
        a -= a >= 0x2F7FC0 + 64 ? 64 : a >= 0x1CEB28 + 8 ? 8 : 0;
    while (lo < hi) {
        int m = (lo + hi) / 2;

        if (overlay_funcs[m].ee == a)
            return overlay_funcs[m].host;
        if (overlay_funcs[m].ee < a)
            lo = m + 1;
        else
            hi = m;
    }
    return 0;
}

/* funcs: pairs (address - PLACE, place in the code), ascending */
static uint32_t own_function(const uint32_t *funcs, int n, uint32_t a)
{
    int lo = 0, hi = n;

    while (lo < hi) {
        int m = (lo + hi) / 2;

        if (funcs[m * 2] == a)
            return (uint32_t)overlay_code + funcs[m * 2 + 1];
        if (funcs[m * 2] < a)
            lo = m + 1;
        else
            hi = m;
    }
    return 0;
}

/* overlays.bin and the program are built together: 0 = the file is another build's. Its first numbers are in head, the open file in fd. */
static int own_file(int *fd, uint32_t head[3])
{
    char path[300];

    snprintf(path, sizeof path, "%s" PATH_OVERLAYS, host_dir());
    *fd = host_open(path, 0);
    return *fd >= 0 && host_pread(*fd, 0, head, 12) == 12 && !memcmp(head, "OVL2", 4) && head[1] == overlay_build;
}

#define NOT_OWN PATH_OVERLAYS " is missing or belongs to another build of OpenSpira. Copy the whole folder OPENSPIRA again.\n"

/* before the game starts, not in the middle of it at the first battle effect */
void overlay_check(void)
{
    uint32_t head[3];
    int fd;

    if (!own_file(&fd, head))
        host_fatal(NOT_OWN);
    host_close(fd);
}

/* The game has read file `index` of disc group 0x11 (size bytes) to PLACE. Runs in the disc thread, before the game learns of it. */
void overlay_loaded(int index, int size)
{
    uint8_t *file = (uint8_t *)ee_host(PLACE);
    uint32_t head[3], entry[2] = { 0, 0 }, *p, *work, n, functions = 0, addresses = 0, start = host_time_us();
    Part part;
    int fd;

    if (!own_file(&fd, head))
        host_fatal(NOT_OWN);
    if (index < 0 || (uint32_t)index >= head[2] || host_pread(fd, 12 + index * 8, entry, 8) != 8 || !entry[0]
        || host_pread(fd, entry[0], &part, sizeof part) != sizeof part)
        host_fatal("battle effect %d is not in " PATH_OVERLAYS "\n", index);
    n = part.relocs * 4 + part.funcs * 8;
    if (part.code > overlay_code_max || part.dataEnd + n > (uint32_t)size
        || host_pread(fd, entry[0] + sizeof part, overlay_code, part.code) != (int)part.code)
        host_fatal("battle effect %d: cannot read its code\n", index);

    /* the pointers in the data; the lists come over the PS2's machine code behind it */
    work = (uint32_t *)(file + part.dataEnd);
    if (host_pread(fd, entry[0] + sizeof part + part.code, work, n) != (int)n)
        host_fatal("battle effect %d: cannot read its addresses\n", index);
    host_close(fd);
    relocate(work, work + part.relocs);
    for (p = (uint32_t *)file; p < work; p++) {
        uint32_t v = *p, host = 0;

        if (v >= PLACE && v < PLACE + size) {
            host = own_function(work + part.relocs, part.funcs, v - PLACE);
            functions += host != 0;
            if (!host)
                host = ee_host(v);
        } else if (v >= overlay_funcs[0].ee && v < DATA_LO + 64) { /* below DATA_LO: the main program's code, in SCES_504.92 a bit further */
            host = (uint32_t)main_function(v);
        }
        if (host) {
            *p = host;
            addresses++;
        }
    }
    ulv_effect((uint32_t *)overlay_code, part.code);
    sceKernelDcacheWritebackRange(overlay_code, part.code);
    sceKernelIcacheInvalidateAll();
    host_log("battle effect %d: %u KB of code, %u addresses in the data (%u own functions), %u ms\n", index, (unsigned)part.code >> 10,
             (unsigned)addresses, (unsigned)functions, (unsigned)(host_time_us() - start) / 1000);
}
