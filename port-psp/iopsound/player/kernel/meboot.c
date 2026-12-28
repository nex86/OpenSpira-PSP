/* meboot.prx - tiny kernel module that starts and stops the Media Engine (ME), the PSP's second CPU.
 * User mode programs cannot touch the registers and the shared SRAM at 0xbfc00000, so the player loads
 * this helper (needs custom firmware). It knows nothing about music: it only lets the ME run a function.
 *
 * Hardware facts used here come from the PSPSDK sample "me/basic" (J. Forshaw, crazyc), the melib package
 * (mrbrown) and the psp-media-engine-reload notes (m-c/d). */
#include <pspkernel.h>

/* No imports at all: kernel function numbers differ between firmware versions. */

PSP_MODULE_INFO("FfxMeBoot", 0x1006, 1, 0);
PSP_NO_CREATE_MAIN_THREAD();

#define HW(a) (*(volatile u32 *)(a))
#define SYS_RESET 0xbc10004c   /* bit 2: ME, bit 4: VME */
#define SYS_BUSCLK 0xbc100050  /* bits 0-2: ME and its buses */
#define ME_VECTOR 0xbfc00000   /* shared SRAM, first code the ME executes after a reset */
#define ME_STAGE 0xbfc00018    /* stage word inside the stub, see stub.S */

extern u32 me_stub[], me_stub_args[], me_stub_end[];

static int user_ptr(const void *p) { return (u32)p >= 0x08800000 && (u32)p < 0x0c000000; }

/* resets the ME and lets it run entry(arg); entry must never return. stack = end of a cache line aligned buffer,
 * variant = how the caches are prepared (0 or 1). The caller has written back its data cache. */
int ffxMeStart(void (*entry)(void *), void *arg, void *stack, int variant) {
    if (!user_ptr((void *)entry) || !user_ptr(arg) || !user_ptr(stack)) return -1;
    u32 ic;
    __asm__ volatile("mfic %0, $0\n mtic $0, $0\n sync" : "=r"(ic)); /* interrupts off */
    HW(SYS_RESET) |= 0x14;
    __asm__ volatile("sync");
    volatile u32 *d = (volatile u32 *)ME_VECTOR;
    for (u32 *s = me_stub; s < me_stub_end; s++) *d++ = *s;
    d = (volatile u32 *)ME_VECTOR + (me_stub_args - me_stub);
    d[0] = (u32)entry;
    d[1] = (u32)arg;
    d[2] = (u32)stack;
    d[3] = (u32)variant;
    d[4] = 0;
    __asm__ volatile("sync");
    HW(SYS_BUSCLK) |= 0x07;
    HW(SYS_RESET) &= ~0x14;
    __asm__ volatile("sync\n mtic %0, $0" : : "r"(ic));
    return 0;
}

/* how far the ME has come: 0 = never ran, 1..5 see stub.S */
int ffxMeStage(void) { return (int)HW(ME_STAGE); }

/* holds the ME in reset */
int ffxMeHalt(void) {
    HW(SYS_RESET) |= 0x04;
    __asm__ volatile("sync");
    return 0;
}

int module_start(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    return 0;
}
int module_stop(void) { return 0; }
