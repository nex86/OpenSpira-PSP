/* The program around vfpu_test.c and vu0_test.c, whose headers of the game do not go with those of the PSP. Started by OpenSpira ("run", see
 * tests/on_psp.py) it writes what it says to logs/test.log in OpenSpira's folder and starts OpenSpira again; by itself it waits for X. */
#include <pspkernel.h>
#include <pspdebug.h>
#include <psprtc.h>
#include <pspctrl.h>
#include <psppower.h>
#include <systemctrl.h>
#include <stdio.h>
#include <string.h>
#include "../src/paths.h"

PSP_MODULE_INFO("vfpu_test", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);

int vfpu_test(void);

static char s_results[300]; /* logs/test.log, if OpenSpira is to be started again */

unsigned int test_now(void) { u64 t; sceRtcGetCurrentTick(&t); return (unsigned int)t; }

/* Line by line into the file: after a fault its last line tells how far the test came. */
void test_say(const char *text)
{
    int id = *s_results ? sceIoOpen(s_results, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_APPEND, 0777) : -1;

    scePowerTick(PSP_POWER_TICK_ALL); /* no dark display and no standby because nobody presses a button */
    printf("%s", text);
    pspDebugScreenPuts(text);
    if (id >= 0) {
        sceIoWrite(id, text, strlen(text));
        sceIoClose(id);
    }
}

int test_print(char *text, int size, const char *name, int good, double worst, int at, int plain, int vfpu)
{
    return snprintf(text, size, "vfpu: %-12s %s difference %.2g at %d, plain %d us, vector unit %d us\n", name, good ? "ok   " : "WRONG", worst, at, plain, vfpu);
}

/* How long after a comparison its result is there: the unit does not make the CPU wait for it, and an emulator has it at once. Wrong ones of 1000, for
 * mfvc after nothing and after a vnop, behind a quick instruction and a slow one, and for vcmovt. */
#define AFTER(name, before, gap) { unsigned i, wrong = 0; \
    for (i = 0; i < 1000; i++) { \
        union { unsigned u; float f; } x = { 0x3F800000 | (i * 1103515245u + 12345u) << 14 >> 31 << 31 }; \
        unsigned cc; \
        __asm__ volatile("vone.q C700\n\tmtv %1, S702\n\tnop\n\tnop\n\tnop\n\tnop\n\t" before "vcmp.q LT, C700, C700[0,0,0,0]\n\t" gap "mfvc %0, $131" : "=r"(cc) : "r"(x.u)); \
        wrong += (cc >> 4 & 1) != x.u >> 31; \
    } \
    snprintf(s, sizeof s, "comparison, %s: %u wrong\n", name, wrong); test_say(s); }
#define MOVED(name, gap) { unsigned i, wrong = 0; \
    for (i = 0; i < 1000; i++) { \
        union { unsigned u; float f; } x = { 0x3F800000 | (i * 1103515245u + 12345u) << 14 >> 31 << 31 }; \
        unsigned moved; \
        __asm__ volatile("vone.q C700\n\tvzero.q C710\n\tmtv %1, S702\n\tnop\n\tnop\n\tnop\n\tnop\n\tvcmp.q LT, C700, C700[0,0,0,0]\n\t" gap "vcmovt.q C710, C700, 4\n\tmfv %0, S710" \
                         : "=r"(moved) : "r"(x.u)); \
        wrong += (moved != 0) != x.u >> 31; \
    } \
    snprintf(s, sizeof s, "comparison, vcmovt after %s: %u wrong\n", name, wrong); test_say(s); }
#define SLOW "vone.q C720\n\tvdiv.q C700, C700, C720\n\t"

static void comparisons(void)
{
    char s[80];

    AFTER("read at once (wrong on a PSP)", "", "") AFTER("read after a vnop", "", "vnop\n\t") AFTER("read after a slow one and a vnop", SLOW, "vnop\n\t")
    MOVED("nothing", "")
}

static void back(int argc, char **argv)
{
    static char next[400];
    struct SceKernelLoadExecParam param = { sizeof param, 0, next, NULL };
    struct SceKernelLoadExecVSHParam vsh = { .size = sizeof vsh, .argp = next, .key = "game" };
    int i;

    for (i = 1; i < argc && param.args + strlen(argv[i]) + 1 < sizeof next; i++) {
        strcpy(next + param.args, argv[i]);
        param.args += strlen(argv[i]) + 1;
    }
    vsh.args = param.args;
    sceKernelDelayThread(300000);
    sceKernelLoadExec(next, &param); /* only an error comes back: then the way of the custom firmware's own menus */
    if (strncmp(next, "ef0:", 4)) {
        sctrlKernelLoadExecVSHMs2(next, &vsh);
    } else {
        sctrlKernelLoadExecVSHEf2(next, &vsh);
    }
}

int main(int argc, char **argv)
{
    SceCtrlData pad;

    __asm__ volatile("ctc1 %0, $31" : : "r"(0x01000001)); /* a PSP starts programs with exceptions for infinities and the like */
    pspDebugScreenInit();
    if (argc > 1) {
        path_root(s_results, sizeof s_results - 20, argv[0]);
        strcat(s_results, LOG_TEST);
        sceIoRemove(s_results);
    }
    comparisons();
    test_say(vfpu_test() ? "vfpu: FAILED\n" : "vfpu: all right\n");
    if (argc > 1) {
        back(argc, argv);
    }
    test_say("press X\n");
    do {
        sceKernelDelayThread(100000);
        sceCtrlPeekBufferPositive(&pad, 1);
    } while (!(pad.Buttons & PSP_CTRL_CROSS));
    sceKernelExitGame();
    return 0;
}
