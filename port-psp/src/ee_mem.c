/* Loads the initialized data of the PS2 executable from the user's disc into ee_mem and turns its addresses into host addresses. */
#include "ee_mem.h"
#include "parts.h"
#include "disc.h"
#include "host.h"
#include <pspkernel.h>
#include <stdio.h>
#include <string.h>

unsigned char ee_hw[0x12000] __attribute__((aligned(64))); /* more is not kept: the firmware loads OpenSpira.prx anywhere */

#define HEAP 0xA00000u /* where the PS2 has it */
#define WORK 0x800000u
#define HEAP_SIZE (17 << 20)
#define WORK_SIZE (2 << 20)
#define SMALL_REST (96 << 10) /* a PSP-1000: what stays free for threads of the game and the parts of the program that are loaded when they are used */
#define SMALL_LEAST (3 << 20)

unsigned char *ee_heap, *ee_heapEnd, *ee_work;
unsigned int ee_workSize;
int ee_heapKb; /* debug line "heapsize": how much is enough? */

void ee_memory(void)
{
    const int small = host_small(), work = small ? 0 : WORK_SIZE;
    int size = HEAP_SIZE;
    SceUID id;

    if (small)
        size = ((int)sceKernelMaxFreeMemSize() - SMALL_REST) & ~0xFFF;
    if (ee_heapKb && (!small || ee_heapKb << 10 < size))
        size = ee_heapKb << 10;
    id = size < SMALL_LEAST ? -1 : sceKernelAllocPartitionMemory(PSP_MEMORY_PARTITION_USER, "heap", PSP_SMEM_Low, size + work, NULL);
    if (id < 0)
        host_fatal("no memory: the game's heap, %d KB", (size + work) >> 10);
    if (small)
        host_log("heap: %d KB\n", size >> 10);
    ee_heap = sceKernelGetBlockHeadAddr(id);
    ee_heapEnd = ee_work = ee_heap + size;
    ee_workSize = WORK_SIZE;
    if (small) { /* in the memory of the sphere grid and the shops: the help and the map of the world are never open with them */
        ee_work = (unsigned char *)ee_host(0x1E00000);
        ee_workSize = 1 << 20;
    }
}

unsigned int ee_ps2(unsigned int p)
{
    unsigned int at = p - (unsigned int)ee_mem;

    if (at < EE_SIZE)
        return at + (at < EE_GAP - EE_LO ? EE_LO : EE_TOP - (EE_GAP - EE_LO));
    if (p - (unsigned int)ee_heap < (unsigned int)(ee_heapEnd - ee_heap))
        return p - (unsigned int)ee_heap + HEAP;
    return p - (unsigned int)ee_work < ee_workSize ? p - (unsigned int)ee_work + WORK : 0xFFFFFFFF;
}

unsigned int ee_host(unsigned int a)
{
    if (a >= EE_LO && a < EE_GAP)
        return (unsigned int)ee_mem + a - EE_LO;
    if (a >= EE_TOP && a < EE_HI)
        return (unsigned int)ee_mem + (EE_GAP - EE_LO) + a - EE_TOP;
    if (a >= HEAP && a - HEAP < (unsigned int)(ee_heapEnd - ee_heap))
        return (unsigned int)ee_heap + a - HEAP;
    return a >= WORK && a - WORK < ee_workSize ? (unsigned int)ee_work + a - WORK : 0;
}

/* The German executable has the code moved by 8 bytes from 0x1CEB28 on and by 64 from 0x2F7FC0 on; its data is at the same addresses. */
static unsigned int moved(unsigned int a)
{
    return ee_region != REGION_DE ? a : a >= 0x2F7FC0 ? a + 64 : a >= 0x1CEB28 ? a + 8 : a;
}

int ee_load(void)
{
    unsigned char head[0x60];
    char name[20];
    uint32_t sector, size;
    unsigned int off, i, *w, wrong = 0;
    const TablePart *t;

    memset(ee_spr, 0, 0x4000);
    for (i = 0; i < (unsigned)game_region_count; i++) {
        snprintf(name, sizeof name, "\\%s;1", game_regions[i].file);
        if (region_here(game_regions[i].region) && !disc_find(name, &sector, &size))
            break;
    }
    if (i == (unsigned)game_region_count) {
        host_log("disc: not one for this program, " PROGRAM_FILE "\n");
        return -1;
    }
    ee_region = game_regions[i].region;
    if (disc_pread((int64_t)sector * 2048, head, sizeof head) != sizeof head || memcmp(head, "\177ELF", 4))
        return -1;
    memcpy(&off, head + 0x1c, 4);
    if (off > 0x40)
        return -1;
    w = (unsigned int *)(head + off); /* type, offset, virtual address, ... */
    if (w[2] != 0x100000 || w[4] < DATA_HI - 0x100000)
        return -1;
    size = DATA_HI - DATA_LO;
    if (disc_pread((int64_t)sector * 2048 + w[1] + (DATA_LO - 0x100000), ee_mem + (DATA_LO - EE_LO), size) != (int)size)
        return -1;
    t = part_load(PART_TABLE);
    if (!t)
        return -1;
    for (i = 0; i < (unsigned)*t->func_count; i++) {
        unsigned int *p = (unsigned int *)(ee_mem + (t->funcs[i].at - EE_LO));

        if (*p != moved(t->funcs[i].value)) {
            wrong++;
            continue;
        }
        *p = (unsigned int)t->funcs[i].host;
    }
    for (i = 0; i < (unsigned)*t->data_count; i++) {
        unsigned int *p = (unsigned int *)(ee_mem + (t->data[i] - EE_LO));

        *p = ee_host(*p);
    }
    host_log("%s: %d function and %d data addresses set, %u unexpected\n", region_info(ee_region)->file, *t->func_count - wrong,
             *t->data_count, wrong);
    part_drop(PART_TABLE);
    return wrong ? -1 : 0;
}

/* The draw request that a map file holds (OpMdDrawReq, rcbgModelLoad) was saved with addresses of the PS2's memory: work buffer, points,
 * normals, matrices, lights. */
void ee_draw_request(unsigned char *request)
{
    static const unsigned char at[] = { 0x04, 0x20, 0x24, 0x28, 0x2C, 0x30, 0x34, 0x38, 0x3C, 0x44 };
    unsigned int i, v;

    for (i = 0; i < sizeof at; i++) {
        memcpy(&v, request + at[i], 4);
        if (v >= EE_LO && v < EE_HI) {
            v = ee_host(v);
            memcpy(request + at[i], &v, 4);
        }
    }
}
