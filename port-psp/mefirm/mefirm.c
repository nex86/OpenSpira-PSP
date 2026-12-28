/* mefirm.prx: takes the Media Engine from the firmware for the sound module (meboot.prx) and gives it back. Needs custom firmware.
 *
 * The firmware's driver (me_wrapper.prx, module sceMeCodecWrapper) tells its program on the Media Engine about each standby and each change of the
 * PLL's clock, and waits for the answer without a limit: with another program there the PSP stands still for good. It does so only if it believes that its
 * program runs: a variable that sceMeBootStart sets, and that its handler for these events reads first. While it is 0, the firmware leaves the
 * Media Engine alone, and sceMeBootStart loads the firmware's program anew instead of asking the one that is not there. This comes from uofw's sources
 * of the driver of firmware 6.60 (MIT): src/kd/me_wrapper. If the handler does not look like that, the sound stays on the main CPU.
 *
 * Meanwhile this module stops the Media Engine itself before a standby and a change of the clock: the program's callback may come too late. The change
 * of hands can fall between two of the firmware's events, so each of them stops it again. */
#include <pspkernel.h>
#include <pspsdk.h>
#include <pspsysevent.h>
#include "mefirm.h"

PSP_MODULE_INFO("OpenSpiraMeFirm", 0x1006, 2, 0);
PSP_NO_CREATE_MAIN_THREAD();

u32 sctrlHENFindFunction(const char *module, const char *library, u32 nid);

#define HW(a) (*(volatile u32 *)(a))
#define SYS_RESET 0xbc10004c /* bit 2: Media Engine */
#define SYS_CLOCK 0xbc100050 /* bit 0: Media Engine */
#define SYS_BLOCKS 0xbc100070 /* bit 2: the decoder for pictures (AVC) */
#define ME_VECTOR 0xbfc00000 /* the first code after a reset, in memory that both CPUs share; meboot.prx writes over it */
#define ME_CLOCK 0xbfc00710  /* the driver keeps the PLL's clock here */

static MeFirm *s_user;
static int s_away;
static u32 s_vector[128];

static void halt(void)
{
    HW(SYS_RESET) |= 4;
    __asm__ volatile("sync");
}

static int event(int id, char *name, void *param, int *result)
{
    (void)name;
    (void)param;
    (void)result;
    if (!s_user)
        return 0;
    if (id == 0x102 || (id >= 0x200 && id < 0x10000) || id == 0x1000002) { /* standby begins, or a change of the clock */
        int first = !s_user->hold, i;

        s_user->hold = 1; /* nothing new from now on */
        if (s_away) {
            for (i = 0; first && i < 100000 && *s_user->go != *s_user->done; i++) /* some ms at most */
                ;
            halt();
            if (id == 0x4005) /* here the driver does this for its own program */
                HW(SYS_CLOCK) &= ~1;
            if (first)
                s_user->stops++;
        }
    } else if (id == 0x101 || id == 0x400000 || id == 0x1000020) { /* standby was refused, is over; the clock has changed */
        s_user->hold = 0;
    }
    return 0;
}

static PspSysEventHandler s_events = { .size = sizeof(PspSysEventHandler), .name = "OpenSpiraMe", .type_mask = 0x01FFFF00, .handler = event };

static int same(const char *a, const char *b)
{
    while (*a && *a == *b)
        a++, b++;
    return *a == *b;
}

/* the driver's variable: its handler begins with "if (!started) return 0" */
static int *started(MeFirm *m)
{
    PspSysEventHandler *h = sceKernelReferSysEventHandler();
    const u32 *code;
    int i, k, n;

    while (h && !(h->name && same(h->name, "SceMeRpc")))
        h = h->next;
    if (!h)
        return 0;
    code = (const u32 *)h->handler;
    for (i = 0; i < 12; i++)
        m->code[i] = code[i];
    for (i = 0; i < 12; i++) {
        if (code[i] >> 26 != 0x0F) /* lui */
            continue;
        for (k = i + 1; k < 12; k++) {
            u32 address = (code[i] << 16) + (short)code[k], to = code[k] >> 16 & 31;

            if (code[k] >> 26 != 0x23 || (code[k] >> 21 & 31) != (code[i] >> 16 & 31)) /* lw from there */
                continue;
            for (n = k + 1; n < k + 5 && n < 12; n++) { /* and a branch if it is 0 */
                u32 branch = code[n] >> 26, a = code[n] >> 21 & 31, b = code[n] >> 16 & 31;

                if ((branch == 4 || branch == 5 || branch == 0x14 || branch == 0x15) && ((a == to && !b) || (b == to && !a)) && !(address & 3) &&
                    address - (u32)code + 0x20000 < 0x40000 && *(u32 *)address - 1 < 4)
                    return (int *)address;
            }
            break;
        }
    }
    return 0;
}

static int user(const volatile void *p) { return ((u32)p & 0x1fffffff) >= 0x08800000 && ((u32)p & 0x1fffffff) < 0x0c000000 && !((u32)p >> 31); }

int meFirmAway(MeFirm *m)
{
    u32 k1 = pspSdkSetK1(0);
    int r = 0, i, *p;

    if (!user(m) || !user(m->go) || !user(m->done)) {
        r = -1;
    } else if (!s_away) {
        p = started(m);
        if (!p) {
            r = -2;
        } else if (!s_user && sceKernelRegisterSysEventHandler(&s_events) < 0) {
            r = -3;
        } else {
            s_user = m;
            for (i = 0; i < 128; i++)
                s_vector[i] = HW(ME_VECTOR + i * 4);
            *p = 0;
            halt(); /* a standby may come before the sound's program starts */
            s_away = 1;
        }
    }
    pspSdkSetK1(k1);
    return r;
}

int meFirmBack(MeFirm *m)
{
    u32 k1 = pspSdkSetK1(0);
    /* the numbers are those of 6.60 and 6.61: sceMeBootStart, sceMePowerControlAvcPower, sceSysconCtrlTachyonAvcPower */
    int (*start)(int) = (void *)sctrlHENFindFunction("sceMeCodecWrapper", "sceMeCore_driver", 0x5DFF5C50);
    int (*avc)(int) = (void *)sctrlHENFindFunction("sceMeCodecWrapper", "sceMePower_driver", 0xB37562AA);
    int (*power)(int) = (void *)sctrlHENFindFunction("sceSYSCON_Driver", "sceSyscon_driver", 0x9BC5E33B);
    int r = 0, i;

    if (!s_away) {
        r = start ? start(3) : -4;
    } else if (user(m)) {
        halt();
        if (avc && power) { /* the firmware starts its program only while the decoder for pictures has power, and switches that off afterwards */
            power(1);
            HW(SYS_BLOCKS) |= 4;
        }
        for (i = 0; i < 128; i++)
            HW(ME_VECTOR + i * 4) = s_vector[i];
        s_away = 0; /* from here on the driver's own handler counts */
        r = start ? start(3) : -4; /* its program for pictures up to 480 x 272 with CABAC (profile Main) */
        if (r < 0)
            s_away = 1;
        else
            HW(ME_CLOCK) = m->mhz;
        if (avc && power && r >= 0)
            avc(0);
    }
    pspSdkSetK1(k1);
    return r;
}

int module_start(SceSize size, void *args)
{
    (void)size;
    (void)args;
    return 0;
}

int module_stop(void) { return 1; } /* the handler stays */
