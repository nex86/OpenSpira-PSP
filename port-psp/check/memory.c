/* MEMORY.PRX: a kernel module of PSP memory check, and modules/memory.prx of OpenSpira. Reads once which modules the system has loaded and how it has divided the memory, changes nothing.
 * The numbers of the functions are those of firmware 6.60 and 6.61; the places in the description of a module come from uofw (include/loadcore.h). */
#include <pspkernel.h>
#include "memory.h"

PSP_MODULE_INFO("OpenSpiraMemory", 0x1006, 1, 0);
PSP_NO_CREATE_MAIN_THREAD();

u32 sctrlHENFindFunction(const char *module, const char *library, u32 nid);

static void *find(const char *module, const char *library, u32 nid)
{
    u32 a = sctrlHENFindFunction(module, library, nid);

    return a >= 0x88000000 && a < 0x88800000 && !(a & 3) ? (void *)a : 0;
}

static void chips(MemoryReport *m)
{
    int (*tachyon)(void) = find("sceLowIO_Driver", "sceSysreg_driver", 0xE2A5D1EE);
    int (*baryon)(int *) = find("sceSYSCON_Driver", "sceSyscon_driver", 0x7EC5A957);
    int (*pommel)(int *) = find("sceSYSCON_Driver", "sceSyscon_driver", 0xE7E87741);
    int v = 0;

    m->tachyon = tachyon ? tachyon() : 0;
    m->baryon = baryon && baryon(&v) >= 0 ? v : 0;
    v = 0;
    m->pommel = pommel && pommel(&v) >= 0 ? v : 0;
}

static void look(MemoryReport *m)
{
    int (*list)(int *, u32, u32 *, u32) = find("sceLoaderCore", "LoadCoreForKernel", 0x37E6F41B);
    const u32 *(*by_id)(int) = find("sceLoaderCore", "LoadCoreForKernel", 0x40972E6E);
    int (*query)(int, u32 *) = find("sceSystemMemoryManager", "SysMemForKernel", 0xC4EEAF20);
    u32 (*total)(int) = find("sceSystemMemoryManager", "SysMemForKernel", 0x0115B0F8);
    u32 (*largest)(int) = find("sceSystemMemoryManager", "SysMemForKernel", 0x13F4A0DE);
    static int ids[MEMORY_MODULES];
    u32 count = 0, info[4];
    int i, k;

    m->done = list && by_id ? 1 : -2;
    if (m->done == 1 && list(ids, sizeof ids, &count, 0) >= 0) {
        for (i = 0; i < (int)count && i < MEMORY_MODULES; i++) {
            const u32 *p = by_id(ids[i]);

            if (!p)
                continue;
            for (k = 0; k < 27; k++)
                m->module[m->count].name[k] = ((const char *)p)[8 + k];
            m->module[m->count].attribute = p[1] & 0xffff;
            m->module[m->count].text = p[27];
            m->module[m->count].size = p[28] + p[29] + p[30];
            m->count++;
        }
    }
    if (!query || !total || !largest) {
        m->done = m->done == 1 ? -3 : -1;
        return;
    }
    for (i = 1; i < MEMORY_PARTITIONS; i++) {
        info[0] = sizeof info;
        info[1] = info[2] = info[3] = 0;
        m->partition[i].result = query(i, info);
        if (m->partition[i].result < 0)
            continue;
        m->partition[i].start = info[1];
        m->partition[i].size = info[2];
        m->partition[i].attribute = info[3];
        if (info[2]) { /* one without memory has no list of blocks */
            m->partition[i].free = total(i);
            m->partition[i].largest = largest(i);
        }
    }
}

int module_start(SceSize size, void *args)
{
    if (size == sizeof(MemoryReport *))
    {
        MemoryReport *m = *(MemoryReport **)args;

        look(m);
        if (m->wish)
            chips(m);
    }
    return 0;
}

int module_stop(void) { return 0; }
