#include "lent.h"
#include "host.h"
#include "gfx.h"
#include "swap.h"
#include <pspkernel.h>
#include <pspsuspend.h>

static SceUID s_mine;           /* who has it may use the memory; 0 = there is none */
static uint8_t *s_memory;
static int s_size, s_used;
static volatile int s_resting, s_back; /* s_back: so many want it to be away, a dialog and the standby */
static int s_kept;              /* it is in the swap file */
static SceUID s_turn; /* one after the other goes through lent_back */

static int take(void)
{
    void *memory = 0;
    int size = 0, r = sceKernelVolatileMemLock(0, &memory, &size); /* waits for who has it */

    if (r < 0) {
        host_log("lent memory: error %08x\n", (unsigned)r);
        return r;
    }
    s_memory = memory;
    s_size = size;
    return 0;
}

void lent_init(void)
{
    if (!host_small() || take() < 0)
        return;
    s_turn = sceKernelCreateSema("lent memory's turn", 0, 1, 1, NULL);
    s_mine = sceKernelCreateSema("lent memory", 0, 0, 1, NULL); /* the thread that draws has it */
    host_log("lent memory: %d KB at %p\n", s_size >> 10, s_memory);
}

void *lent_start(void) { return s_memory; }

void *lent_memory(int size)
{
    void *at = s_memory + s_used;

    size = (size + 63) & ~63;
    if (!s_mine || s_used + size > s_size)
        return 0;
    s_used += size;
    return at;
}

void lent_rest(int on)
{
    if (s_mine && on != s_resting) {
        if (on) {
            s_resting = 1;
            sceKernelSignalSema(s_mine, 1);
        } else {
            sceKernelWaitSema(s_mine, 1, NULL);
            s_resting = 0;
        }
    }
}

/* The firmware waits with the standby until the memory is unlocked: first the pictures end, then it goes */
static void back(int on, int keep)
{
    if (!s_mine)
        return;
    sceKernelWaitSema(s_turn, 1, NULL);
    if (on && s_back++ == 0) {
        sceKernelWaitSema(s_mine, 1, NULL);
        s_kept = keep && swap_on();
        if (s_kept) {
            gfx_quiet();
            s_kept = swap_put(SWAP_LENT, s_memory, s_used) == 0;
        }
        mem_lent_keep(1, s_kept);
        if (!s_kept)
            gfx_forget();
        sceKernelVolatileMemUnlock(0);
    } else if (!on && --s_back == 0) {
        if (take() < 0)
            host_fatal("the system does not give its memory back");
        if (s_kept && swap_get(SWAP_LENT, s_memory, s_used) < 0) {
            gfx_forget(); /* it is all made again */
            s_kept = 0;
        }
        mem_lent_keep(0, s_kept);
        s_kept = 0;
        sceKernelSignalSema(s_mine, 1);
    }
    sceKernelSignalSema(s_turn, 1);
}

void lent_back(int on) { back(on, 0); }
void lent_sleep(int on) { back(on, 1); }

void lent_end(void)
{
    if (s_mine && !s_back)
        sceKernelVolatileMemUnlock(0);
}
