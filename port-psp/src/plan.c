#include "plan.h"
#include "host.h"
#include "lent.h"
#include <pspkernel.h>
#include <string.h>

/* rest: what the program takes after the textures (3.7 MB: sound, threads, a movie) and 2.3 MB that stay free for the system's dialogs and the WLAN
 * modules. 7 MB of textures hold what the fullest rooms draw. With more memory the ring is larger, and fewer are made twice (room 305, the way back from a
 * battle). The campfire has 512 KB of vertices in one picture. */
static const Plan s_large = { .commands = 64 << 10, .vertices = 1536 << 10, .ring = 7 << 20, .ringMost = 16 << 20, .rest = 6 << 20, .models = 1400 << 10, .distant = 1280 << 10 };
/* All that can be made again is 4 MB, as large as the memory that the system lends: vertices, lists of the map 684 KB, palettes 256, letters 64, whole
 * textures 256, and the ring has what is left. Halved textures need up to 1.3 MB for a picture, the sphere grid 1.2 */
static const Plan s_small = { .commands = 48 << 10, .vertices = 1024 << 10, .ring = 1808 << 10, .models = 750 << 10, .half = 1 };

Plan plan;
int plan_small = -1;

void plan_init(void)
{
    plan_small = plan_small < 0 ? host_small() * (PLAN_THIN | PLAN_SIZES) : plan_small; /* the GE itself says how much it has */
    plan = plan_small & PLAN_SIZES ? s_small : s_large;
    plan.thin = (plan_small & PLAN_THIN) != 0;
}

static struct { uint8_t *at; int size; } s_again[8];
static int s_count, s_bytes[2];

void *plan_memory(const char *name, int size, int kind)
{
    uint8_t *at = kind == PLAN_AGAIN ? lent_memory(size) : 0; /* on a PSP-1000 */
    SceUID id;

    if (!at) {
        id = sceKernelAllocPartitionMemory(PSP_MEMORY_PARTITION_USER, name, PSP_SMEM_Low, size + 64, NULL);
        if (id < 0)
            host_fatal("no memory: %s, %d KB", name, size >> 10);
        at = (uint8_t *)(((uintptr_t)sceKernelGetBlockHeadAddr(id) + 63) & ~63);
    }
    s_bytes[kind] += size;
    if (kind == PLAN_AGAIN && s_count < (int)(sizeof s_again / sizeof *s_again)) {
        s_again[s_count].at = at;
        s_again[s_count++].size = size;
    }
    if (plan_small)
        host_log("plan: %s %d KB; %d KB stay, %d KB can be made again\n", name, size >> 10, s_bytes[PLAN_STAYS] >> 10, s_bytes[PLAN_AGAIN] >> 10);
    return at;
}

void plan_spoil(void)
{
    int i;

    for (i = 0; i < s_count; i++) {
        memset(s_again[i].at, 0xA5, s_again[i].size);
        sceKernelDcacheWritebackInvalidateRange(s_again[i].at, s_again[i].size);
    }
}
