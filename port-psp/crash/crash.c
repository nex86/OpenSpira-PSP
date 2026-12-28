/* crash.prx: what happens when the program makes a fault, on the PSP itself (an emulator ignores most of them). Accesses near address 0 go on as
 * on the PS2 (step.c). Any other fault sends its thread to a function of the program that writes a report (src/crash.c); without this module the
 * PSP would just stand still. It also gets the 4 MB that ARK holds back at the end of the memory (partition 11), and notes where the CPU is when the program asks for it, because no picture came for a long time. */
#include <pspkernel.h>
#include <pspexception.h>
#include "crash.h"

PSP_MODULE_INFO("OpenSpiraCrash", 0x1006, 1, 0);
PSP_NO_CREATE_MAIN_THREAD();

u32 sctrlHENFindFunction(const char *module, const char *library, u32 nid);
void crash_handler(void);
static CrashLink *s_link;
static int s_sample;

void crash_decide(CrashRegs *r)
{
    CrashLink *k = s_link;
    uint32_t address, at = r->epc;
    uint32_t *last, sp = r->r[29];
    int i;

    if (k->probe) {
        k->probe = 0;
        r->epc += 4;
        return;
    }
    i = crash_step(r, &address);
    if (i == 2) {
        k->moves++;
        for (i = 0; i < (int)k->moved && k->move[i].at != at; i++) {
        }
        if (i < CRASH_MOVED) {
            if (i == (int)k->moved) {
                k->move[i].at = at;
                k->move[i].address = address;
                k->moved++;
            }
            k->move[i].count++;
        }
        return;
    }
    if (i) {
        k->place[k->low % CRASH_PLACES][0] = at;
        k->place[k->low % CRASH_PLACES][1] = address;
        k->low++;
        return;
    }
    if (!k->faults) {
        for (i = 0; i < (int)(sizeof *r / 4); i++) {
            ((uint32_t *)&k->regs)[i] = ((uint32_t *)r)[i];
        }
    }
    last = k->last[k->faults++ % CRASH_LAST];
    last[0] = at;
    last[1] = r->bad;
    last[2] = r->cause;
    last[3] = r->status;
    if (sp >= 0x08800000 + 1024 && sp < 0x0C000000) {
        r->epc = k->entry;
        r->r[29] = (sp & ~15) - 512;
    } else {
        r->epc = k->spin;
    }
    r->fcr31 = 0x01000001; /* no exceptions */
    if (!(r->status & 0x18)) {
        r->status |= 0x10; /* user mode */
    }
    r->status |= 1;
}

static SceUInt tick(void *unused)
{
    CrashLink *k = s_link;
    int i;

    (void)unused;
    if (!k->want) {
        s_sample = 0;
        return 500000;
    }
    __asm__ volatile("mfc0 %0, $14" : "=r"(k->sample[s_sample])); /* EPC: where the interrupt came */
    if (++s_sample < CRASH_SAMPLES) {
        return 3000;
    }
    for (i = 0; i < 8; i++) {
        k->ge[i] = *(volatile uint32_t *)(i ? 0xBD400104 + i * 4 : 0xBD400100);
    }
    k->ge[8] = *(volatile uint32_t *)(0xBD400800 + 0x04 * 4), k->ge[9] = *(volatile uint32_t *)(0xBD400800 + 0x12 * 4);
    s_sample = 0;
    k->want = 0;
    return 500000;
}

/* the numbers of the functions are those of firmware 6.60 and 6.61 (uofw) */
static uint32_t extra(void)
{
    static const char module[] = "sceSystemMemoryManager", library[] = "SysMemForKernel";
    int (*query)(int, u32 *) = (void *)sctrlHENFindFunction(module, library, 0xC4EEAF20);
    int (*take)(int, const char *, int, u32, u32) = (void *)sctrlHENFindFunction(module, library, 0x7158CE7E);
    u32 (*head)(int) = (void *)sctrlHENFindFunction(module, library, 0xF12A62F7);
    u32 info[4] = { sizeof info, 0, 0, 0 }, at;
    int id;

    if (!query || !take || !head || query(11, info) < 0 || info[2] < CRASH_EXTRA) {
        return 0;
    }
    id = take(11, "OpenSpira", 0, CRASH_EXTRA, 0);
    at = id < 0 ? 0 : head(id) & 0x1fffffff;
    return at >= 0x0a000000 && at <= 0x0c000000 - CRASH_EXTRA ? at : 0;
}

/* From the PSP-2000 on the GE has 4 MB of its own memory, of which the firmware gives programs the first 2. Its driver has a function for the
 * other ones; the next program begins with 2 again. */
static int vram(void)
{
    int (*size)(int) = (void *)sctrlHENFindFunction("sceGE_Manager", "sceGe_driver", 0xD8633888);

    size = size ? size : (void *)sctrlHENFindFunction("sceGE_Manager", "sceGe_driver", 0x5BAA5439);
    return size ? size(4 << 20) : -1;
}

int module_start(SceSize size, void *args)
{
    if (size < 4) {
        return 1;
    }
    s_link = *(CrashLink **)args;
    if (sceKernelRegisterDefaultExceptionHandler((void *)((u32)crash_handler | 0x80000000)) < 0) {
        return 1;
    }
    s_link->extra = extra();
    s_link->vram = vram();
    sceKernelSetAlarm(500000, tick, 0);
    return 0;
}

int module_stop(void) { return 0; }
