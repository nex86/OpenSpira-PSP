/* clock.prx: clocks above 333 MHz. The firmware knows none, ARK-5 has them, but its function (sctrlHENSetSpeed) goes up only, never down again, and
 * switches off the firmware's own functions for the clock; so this module sets the registers itself. It works while it is started and does not stay.
 *
 * How it works was found by m-c/d (https://github.com/mcidclan/psp-555mhz-plugin, MIT): the PLL's clock is a base times a fraction in a register, the
 * CPU's is the PLL's and the bus has half of it. The fraction is changed in small steps with time to settle after each, without interrupts.
 * The PSP's later boards have another base. Nothing of this stays when the PSP is switched off. */
#include <pspkernel.h>
#include <pspsdk.h>
#include "clock.h"

PSP_MODULE_INFO("OpenSpiraClock", 0x1006, 1, 0);
PSP_NO_CREATE_MAIN_THREAD();

int sceKernelGetModel(void);

#define HW(a) (*(volatile u32 *)(a))
#define PLL 0xbc100068      /* the low 4 bits: a ratio, 5 = 1 */
#define FACTOR 0xbc1000fc   /* bits 8-15 / bits 0-7 */
#define CPU 0xbc200000      /* a fraction of the PLL's clock: bits 16-24 / bits 0-8 */
#define BUS 0xbc200004
#define FULL (511 << 16 | 511)

typedef struct { int base, below, high, step; } Board; /* step: about 10 MHz */
static const Board s_early = { 37, 20, 0x0124, 5 }, s_late = { 12, 2, 0x0122, 2 };

static void settle(void)
{
    int i;

    __asm__ volatile("sync");
    for (i = 0; i < 0x2ffff; i++)
        __asm__ volatile("nop; nop; nop; nop; nop; nop; nop");
}

static int mhz(const Board *b, int n) { return n * b->base / b->below; }

/* what the register says, 0 = not a value of this board as it is set here or by ARK */
static int fraction(const Board *b)
{
    u32 f = HW(FACTOR);

    return (f & 0xff) == (u32)b->below ? f >> 8 & 0xff : 0;
}

static void change(const Board *b, int to)
{
    int first = 333 * b->below / b->base, n = fraction(b), i;
    u32 off;

    if (n < first || mhz(b, n) > 500) { /* the firmware's own value of 333 MHz, written in another way */
        off = pspSdkDisableInterrupts();
        HW(FACTOR) = (HW(FACTOR) & 0xffff0000) | first << 8 | b->below;
        __asm__ volatile("sync");
        HW(FACTOR) = (u32)b->high << 16 | first << 8 | b->below;
        settle();
        pspSdkEnableInterrupts(off);
        n = first;
    }
    while (n != to) {
        sceKernelDelayThread(100);
        off = pspSdkDisableInterrupts();
        for (i = 0; i < b->step && n != to; i++) {
            n += n < to ? 1 : -1;
            HW(FACTOR) = (u32)b->high << 16 | n << 8 | b->below;
            __asm__ volatile("sync");
        }
        settle();
        pspSdkEnableInterrupts(off);
    }
}

/* the bus gets its full half of the PLL's clock */
static void bus(void)
{
    u32 up = HW(BUS) >> 16 & 511, down = HW(BUS) & 511, off;

    while (up < 511 || down < 511) {
        up = up + 18 < 511 ? up + 18 : 511;
        down = down + 18 < 511 ? down + 18 : 511;
        off = pspSdkDisableInterrupts();
        HW(BUS) = up << 16 | down;
        settle();
        pspSdkEnableInterrupts(off);
    }
}

int module_start(SceSize size, void *args)
{
    ClockRequest *r = size < 4 ? 0 : *(ClockRequest **)args;
    const Board *b;
    int now;

    if (!r || (u32)r < 0x08800000 || (u32)r >= 0x0c000000)
        return 1;
    r->model = sceKernelGetModel();
    b = r->model == 3 || r->model > 4 ? &s_late : &s_early;
    r->pll = HW(PLL), r->factor = HW(FACTOR), r->cpu = HW(CPU), r->bus = HW(BUS);
    r->error = CLOCK_OK;
    if (r->mhz && (r->mhz < 333 || r->mhz > CLOCK_MOST)) {
        r->error = CLOCK_RANGE;
    } else if (r->mhz && ((r->pll & 0x8f) != 5 || (r->cpu & FULL) != FULL)) {
        r->error = CLOCK_BASE;
    } else if (r->mhz > 333 || (r->mhz && fraction(b))) {
        if (r->mhz > 333)
            bus();
        change(b, r->mhz * b->below / b->base);
    }
    now = (HW(PLL) & 15) == 5 ? mhz(b, fraction(b)) : 0;
    r->now = now > 336 ? now : 0;
    return 1; /* does not stay */
}
