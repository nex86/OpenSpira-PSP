/* Reports about faults on the PSP itself: logs/crash.log with the reason, the registers, what lies on the stack and the last lines of the log,
 * and logs/hang.log when no picture came for a long time. Both also go into the log, and with it to a PC that is connected (debug_link.c), which can go on asking
 * after a fault. With "Show: Details" the last lines of the log are in logs/openspira.log when the program ends. Faults come from crash.prx
 * (crash/crash.c); "tools/psp_debug.py crash <file>" gives the addresses their names. */
#include "config.h"
#include "crash.h"
#include "ee_mem.h"
#include "gfx.h"
#include "host.h"
#include "dialog.h"
#include "launcher.h"
#include "record.h"
#include "../crash/crash.h"
#include "paths.h"
#include <pspctrl.h>
#include <pspdebug.h>
#include <pspdisplay.h>
#include <pspge.h>
#include <pspkernel.h>
#include <pspsdk.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define HANG 20 /* s without a picture */
#define STACK_WORDS 4096
#define STACK_LINES 96

extern unsigned char overlay_code[];
extern const uint32_t overlay_code_max, overlay_build;

static CrashLink s_link __attribute__((aligned(64)));
static SceUID s_sema, s_thread, s_main;
static char s_text[300];
static uint32_t s_program, s_programEnd;
static int s_file;
static int s_reported;
CrashPicture crash_picture;
int crash_game;

static int is_code(uint32_t a)
{
    return !(a & 3) && ((a >= s_program && a < s_programEnd) || (a >= (uint32_t)overlay_code && a < (uint32_t)overlay_code + overlay_code_max));
}

/* no floats here: printing them takes memory from the C library, which the stopped thread may have locked */
static void put(CrashOut *out, const char *format, ...)
{
    char line[200];
    va_list ap;

    va_start(ap, format);
    vsnprintf(line, sizeof line, format, ap);
    va_end(ap);
    out(line);
}

static int to_file(const char *text)
{
    host_report(text);
    return sceIoWrite(s_file, text, strlen(text));
}

static int create(const char *name)
{
    char path[300];

    snprintf(path, sizeof path, "%s%s", host_dir(), name);
    return sceIoOpen(path, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777);
}

/* the last lines before this place, all that the ring holds */
static void put_log(int fd, uint32_t end)
{
    uint32_t at = log_pos > LOG_SIZE ? log_pos - LOG_SIZE : 0, next;

    at = at < end ? at : end;

    for (; at < end; at = next) {
        next = (at | (LOG_SIZE - 1)) + 1 < end ? (at | (LOG_SIZE - 1)) + 1 : end;
        sceIoWrite(fd, log_ring + (at & (LOG_SIZE - 1)), next - at);
    }
}

/* the address behind a call */
static int is_return(uint32_t a)
{
    uint32_t call = is_code(a) && is_code(a - 8) ? ((uint32_t *)a)[-2] : 0;

    return call >> 26 == 3 || (call >> 26 == 0 && (call & 63) == 9) || (call >> 26 == 1 && (call >> 16 & 31) == 17);
}

static int never_used(const SceKernelThreadInfo *info)
{
    const uint32_t *p = info->stack, *start = p + 4, *end = p + info->stackSize / 4;

    if ((uint32_t)p >= 0x0C000000) /* the system's own */
        return 0;
    for (p = start; p < end && *p == 0xFFFFFFFF; p++) {}
    return (p - start) * 4;
}

static void put_thread(CrashOut *out, const SceKernelThreadInfo *info)
{
    put(out, "thread: %s, stack %08x-%08x, status %x, waits %x %x, priority %x, %d bytes never used\n", info->name, (unsigned)info->stack,
        (unsigned)info->stack + info->stackSize, info->status, info->waitType, info->waitId, info->currentPriority, never_used(info));
}

/* the return addresses on a stack from sp on: who called whom, among older ones */
static void put_stack(CrashOut *out, SceUID thread, uint32_t sp)
{
    SceKernelThreadInfo info = { .size = sizeof info };
    uint32_t end, a;
    int n = 0, lines = 0;

    if (sceKernelReferThreadStatus(thread, &info) < 0)
        return;
    end = (uint32_t)info.stack + info.stackSize;
    put_thread(out, &info);
    if (!sp) /* of a thread that did not stop: all that was ever used */
        sp = (uint32_t)info.stack + 16 + never_used(&info);
    if (sp & 3 || sp < (uint32_t)info.stack || sp >= end) {
        put(out, "the stack pointer is not in its stack\n");
        return;
    }
    for (a = sp; a < end && n < STACK_WORDS && lines < STACK_LINES; a += 4, n++)
        if (is_return(*(uint32_t *)a)) {
            put(out, "stack +%x: %08x\n", (unsigned)(a - sp), (unsigned)*(uint32_t *)a);
            lines++;
        }
}

static void put_samples(CrashOut *out)
{
    int i;

    for (i = 0; i < CRASH_SAMPLES && s_link.sample[0]; i++)
        put(out, "cpu %08x\n", (unsigned)s_link.sample[i]);
}

static int s_ge; /* how often it was told what the GE does */

static int to_log(const char *text)
{
    host_log("%s", text);
    return 0;
}

/* what the GE does, and the end of its list as far as it has come */
static void put_ge(CrashOut *out)
{
    const uint32_t *g = s_link.ge, at = (g[1] & 0x0FFFFFFC) | 0x08000000;
    int i;

    put(out, "ge state %x, list %08x to %08x, returns %08x %08x, vertices %08x, indices %08x, base %08x, prim %08x, type %08x\n", (unsigned)g[0], (unsigned)g[1], (unsigned)g[2],
        (unsigned)g[3], (unsigned)g[4], (unsigned)g[5], (unsigned)g[6], (unsigned)g[7], (unsigned)g[8], (unsigned)g[9]);
    if (at >= 0x08804000 + 256 && at < 0x0C000000 - 64) {
        for (i = -64; i < 16; i += 8) {
            const uint32_t *w = (const uint32_t *)at + i;

            put(out, "ge list %08x: %08x %08x %08x %08x %08x %08x %08x %08x\n", (unsigned)w, (unsigned)w[0], (unsigned)w[1], (unsigned)w[2], (unsigned)w[3], (unsigned)w[4],
                (unsigned)w[5], (unsigned)w[6], (unsigned)w[7]);
        }
    }
}

/* the file, and what the report is called on the way to a PC (debug_link.h): the monitors there know these names */
enum { CRASHED, HANGS };
static const struct { const char *file, *name; } s_kinds[] = { { LOG_CRASH, "crash.txt" }, { LOG_HANG, "hang.txt" } };

static void report(int what, const char *why, SceUID thread, uint32_t sp, const CrashRegs *r)
{
    static const char *const kind[] = { "interrupt", "TLB modification", "TLB load", "TLB store", "address error (load)", "address error (store)", "bus error (instruction)",
                                        "bus error (data)", "syscall", "breakpoint", "reserved instruction", "coprocessor unusable", "overflow", "trap", "?", "FPU" };
    CrashOut *out = to_file;
    uint32_t log = log_pos;
    float place[3];
    int i, n[4];

    s_file = create(s_kinds[what].file); /* without a memory stick it still goes into the log */
    host_report("=== ");
    host_report(s_kinds[what].name);
    host_report("\n");
    put(out, "OpenSpira " VERSION ", build %08x, disc %x\n%s\n", (unsigned)overlay_build, ee_region, why);
    put(out, "debug_frame at %08x, overlay_code at %08x, ee_mem at %08x\n", (unsigned)debug_frame, (unsigned)overlay_code, (unsigned)ee_mem);
    if (record_at(n, place))
        put(out, "room %d/%d story %d, %d %d %d\n", n[0], n[1], n[2], (int)place[0], (int)place[1], (int)place[2]);
    else
        put(out, "room %d/%d story %d battle %d/%d\n", n[0], n[1], n[2], n[3] >> 16, n[3] & 0xFFFF);
    put(out, "picture %u, %d KB free, largest block %d KB\n", (unsigned)debug_frames, (int)sceKernelTotalFreeMemSize() / 1024, (int)sceKernelMaxFreeMemSize() / 1024);
    if (r) {
        put(out, "cause %08x (%s), at %08x, bad address %08x, status %08x, lo %08x, hi %08x\n", (unsigned)r->cause, kind[r->cause >> 2 & 15], (unsigned)r->epc,
            (unsigned)r->bad, (unsigned)r->status, (unsigned)r->lo, (unsigned)r->hi);
        for (i = 0; i < 32; i += 8)
            put(out, "r%-2d %08x %08x %08x %08x %08x %08x %08x %08x\n", i, (unsigned)r->r[i], (unsigned)r->r[i + 1], (unsigned)r->r[i + 2], (unsigned)r->r[i + 3],
                (unsigned)r->r[i + 4], (unsigned)r->r[i + 5], (unsigned)r->r[i + 6], (unsigned)r->r[i + 7]);
        for (i = 0; i < 32; i += 8)
            put(out, "f%-2d %08x %08x %08x %08x %08x %08x %08x %08x\n", i, (unsigned)r->f[i], (unsigned)r->f[i + 1], (unsigned)r->f[i + 2], (unsigned)r->f[i + 3],
                (unsigned)r->f[i + 4], (unsigned)r->f[i + 5], (unsigned)r->f[i + 6], (unsigned)r->f[i + 7]);
        if (is_code(r->epc))
            for (i = -4; i < 4; i++)
                put(out, "code %08x: %08x\n", (unsigned)r->epc + i * 4, (unsigned)((uint32_t *)r->epc)[i]);
    } else if (what == HANGS) {
        put_samples(out);
        put_ge(out);
    }
    if (r)
        for (i = 0; i < CRASH_LAST && i < (int)s_link.faults; i++)
            put(out, "fault %d of %u: %08x, address %08x, cause %08x, status %08x\n", i, (unsigned)s_link.faults, (unsigned)s_link.last[i][0], (unsigned)s_link.last[i][1],
                (unsigned)s_link.last[i][2], (unsigned)s_link.last[i][3]);
    for (i = 0; i < (int)s_link.moved; i++)
        put(out, "moved %08x: %08x, %u times\n", (unsigned)s_link.move[i].at, (unsigned)s_link.move[i].address, (unsigned)s_link.move[i].count);
    if (s_link.low) {
        put(out, "%u accesses near address 0, the last ones:\n", (unsigned)s_link.low);
        for (i = 0; i < CRASH_PLACES && i < (int)s_link.low; i++)
            put(out, "low %08x: %08x\n", (unsigned)s_link.place[i][0], (unsigned)s_link.place[i][1]);
    }
    put_stack(out, thread, sp);
    host_report("=== end\n");
    if (s_file >= 0) {
        sceIoWrite(s_file, "\nlog:\n", 6);
        put_log(s_file, log);
        sceIoClose(s_file);
    }
}

static int thread_list(SceUID *id, int most)
{
    int n = 0;

    return sceKernelGetThreadmanIdList(SCE_KERNEL_TMID_Thread, id, most, &n) < 0 ? 0 : n < most ? n : most;
}

int crash_threads(CrashOut *out)
{
    SceUID id[32];
    int i, n = thread_list(id, 32);

    for (i = 0; i < n; i++) {
        SceKernelThreadInfo info = { .size = sizeof info };

        if (sceKernelReferThreadStatus(id[i], &info) >= 0)
            put_thread(out, &info);
    }
    return 0;
}

int crash_where(CrashOut *out, const char *name)
{
    SceUID id[32], found = *name ? -1 : s_main;
    int i, n = thread_list(id, 32);

    for (i = 0; i < n; i++) {
        SceKernelThreadInfo info = { .size = sizeof info };

        if (sceKernelReferThreadStatus(id[i], &info) >= 0 && !strcmp(info.name, name))
            found = id[i];
    }
    if (found < 0)
        return -1;
    put(out, "debug_frame at %08x, overlay_code at %08x\n", (unsigned)debug_frame, (unsigned)overlay_code);
    s_link.want = s_link.entry != 0;
    for (i = 0; i < 100 && s_link.want; i++)
        sceKernelDelayThread(10000);
    put_samples(out);
    put_ge(out);
    put_stack(out, found, 0);
    return 0;
}

void crash_log(void)
{
    char line[80];
    int fd = create(LOG_LAST);

    if (fd >= 0) {
        sceIoWrite(fd, line, snprintf(line, sizeof line, "OpenSpira " VERSION ", build %08x, disc %x\n", (unsigned)overlay_build, ee_region));
        put_log(fd, log_pos);
        sceIoClose(fd);
    }
}

static void __attribute__((noreturn)) show_and_leave(const char *text)
{
    SceCtrlData pad;
    int i = 0, up = 0;

    host_vsync_hold(1);
    gfx_stopped = 1;
    sceKernelDelayThread(100000); /* the game's thread comes to its next wait and draws no more */
    record_flush();
    sceDisplayGetFrameBuf(&crash_picture.top, &crash_picture.width, &crash_picture.format, PSP_DISPLAY_SETBUF_IMMEDIATE);
    sceKernelDcacheWritebackInvalidateAll();
    /* over the end of the PS2's memory: the game is over, and its variables, for a PC that asks, are at the beginning */
    pspDebugScreenInitEx((void *)((((uint32_t)ee_mem + EE_HI - EE_LO - 512 * 272 * 4) & ~63) | 0x40000000), PSP_DISPLAY_PIXEL_FORMAT_8888, 1);
    pspDebugScreenPrintf("OpenSpira stopped:\n%s\n\nWritten to " LOG_CRASH " in the program's folder.\n\nX: back to the launcher\nSTART: leave\n\n"
                         "If nothing happens then, hold the power switch for ten seconds.\n%s", text, debug_way >= DEBUG_WLAN ? "\nThe PC can still ask.\n" : "");
    do {
        sceKernelDelayThread(50000);
        if (debug_way >= DEBUG_WLAN && ++i % 100 == 0)
            host_puts("state stopped=1\n"); /* every five seconds: the connection lives (debug_link.h) */
        sceCtrlPeekBufferPositive(&pad, 1);
        if (up < 20) /* a second without them: not the presses that were for the game */
            up = pad.Buttons & (PSP_CTRL_START | PSP_CTRL_CROSS) ? 0 : up + 1;
    } while (up < 20 || !(pad.Buttons & (PSP_CTRL_START | PSP_CTRL_CROSS)));
    launcher_leave(pad.Buttons & PSP_CTRL_CROSS);
}

/* host_fatal: the program itself gives up */
static volatile int s_over;

void crash_fatal(const char *text)
{
    s_over = 1; /* no picture comes any more: that is no hang */
    snprintf(s_text, sizeof s_text, "%s", text);
    report(CRASHED, text, sceKernelGetThreadId(), (uint32_t)__builtin_frame_address(0), NULL);
    show_and_leave(s_text);
}

/* a thread that made a fault goes on here, whatever state it was in; the thread below does the rest */
static void fault(void)
{
    static int seen;

    if (!seen) {
        seen = 1;
        s_thread = sceKernelGetThreadId();
        sceKernelSignalSema(s_sema, 1);
    }
    for (;;)
        sceKernelSleepThread();
}

static void __attribute__((noreturn)) spin(void)
{
    for (;;)
        __asm__ volatile("");
}

/* thread: 0 = not known */
static void __attribute__((noreturn)) fault_report(SceUID thread)
{
    s_reported = 1;
    snprintf(s_text, sizeof s_text, "A fault at %08x, address %08x.", (unsigned)s_link.regs.epc, (unsigned)s_link.regs.bad);
    report(CRASHED, s_text, thread ? thread : s_main, s_link.regs.r[29], &s_link.regs);
    show_and_leave(s_text);
}

/* The firmware ends a thread whose stack is damaged; the program would stand still without a word. */
static void look_after_main(void)
{
    SceKernelThreadInfo info = { .size = sizeof info };

    if (s_over || s_reported || sceKernelReferThreadStatus(s_main, &info) < 0 || info.status != PSP_THREAD_KILLED)
        return;
    s_reported = 1;
    snprintf(s_text, sizeof s_text, "The PSP's system has ended the game's thread: its stack is damaged.");
    report(CRASHED, s_text, s_main, 0, NULL);
    show_and_leave(s_text);
}

void crash_pretend(void)
{
    s_link.regs.epc = (uint32_t)crash_pretend;
    s_link.regs.cause = 7 << 2;
    s_link.regs.r[29] = (uint32_t)__builtin_frame_address(0);
    s_link.regs.r[31] = (uint32_t)__builtin_return_address(0);
    fault();
}

static int watch(SceSize size, void *args)
{
    uint32_t picture = 0, low = 0, moved = 0;
    int still = 0, told = 0;

    (void)size; (void)args;
    host_float_mode();
    for (;;) {
        SceUInt second = 1000000;

        if (sceKernelWaitSema(s_sema, 1, &second) >= 0)
            fault_report(s_thread);
        if (s_link.faults) /* its thread could not tell */
            fault_report(0);
        look_after_main();
        for (; moved < s_link.moved; moved++)
            host_log("crash: corrected at %08x: address %08x\n", (unsigned)s_link.move[moved].at, (unsigned)s_link.move[moved].address);
        if (s_link.low != low) {
            low = s_link.low;
            host_log("crash: %u accesses near address 0, the last one at %08x\n", (unsigned)low, (unsigned)s_link.place[(low - 1) % CRASH_PLACES][0]);
        }
        record_second();
        launcher_watch();
        still = crash_game && debug_frames == picture && !s_over && !debug_held() && !dialog_open && !launcher_holds() ? still + 1 : 0;
        picture = debug_frames;
        if ((still == 1 || still == HANG - 1) && !told)
            s_link.want = 1;
        if (still == 2 && !told && s_ge++ < 8)
            put_ge(to_log);
        if (still == HANG + 1 && crash_game && !told) {
            told = 1;
            report(HANGS, "No picture for 20 seconds.", s_main, 0, NULL);
        }
    }
    return 0;
}

/* The GE keeps depth values in another order; one of the mirrors of its memory shows them line by line. Which one it is depends on how much of
 * the memory is on, so words are written and read before that, and looked for after it. */
#define VRAM 0x44000000
#define DEPTH_TEST 1024
uint32_t crash_depth = VRAM + 0x600000;

static void depth_mirror(int after)
{
    static uint32_t *seen;
    volatile uint32_t *plain = (volatile uint32_t *)(VRAM + 0x110000), *p;
    uint32_t i, at;

    if (!after) {
        seen = malloc(DEPTH_TEST * 4);
        if (!seen)
            return;
        for (i = 0; i < DEPTH_TEST; i++)
            plain[i] = i * 0x9E3779B9u;
        __asm__ volatile("sync");
        p = (volatile uint32_t *)(crash_depth + 0x110000);
        for (i = 0; i < DEPTH_TEST; i++)
            seen[i] = p[i];
        return;
    }
    if (!seen)
        return;
    for (at = VRAM; at < VRAM + 0x800000; at += 0x200000) {
        p = (volatile uint32_t *)(at + 0x110000);
        for (i = 0; i < DEPTH_TEST && p[i] == seen[i]; i++) {
        }
        host_log("memory: mirror %08x of the GE's memory: %u of %d words as before\n", (unsigned)at, (unsigned)i, DEPTH_TEST);
        if (i == DEPTH_TEST)
            crash_depth = at;
    }
    free(seen);
    seen = 0;
}

uint8_t *crash_vram(void)
{
    uint32_t i, first = VRAM, more = VRAM + 0x200000, bad = 0;

    if (s_link.vram != 0 || sceGeEdramGetSize() != 0x400000) {
        host_log("memory: the GE has 2 MB (%08x, %x)\n", (unsigned)s_link.vram, (unsigned)sceGeEdramGetSize());
        return 0;
    }
    for (i = 0; i < 0x200000 && s_link.vram == 0; i += 4096) { /* they must not be the first ones once more */
        s_link.probe = 1;
        __asm__ volatile("sw %0, 0(%1)\n\tsync\n\tnop\n\tnop\n\tnop\n\tnop\n\tsw %0, 0(%2)\n\tsync\n\tnop\n\tnop\n\tnop\n\tnop" : : "r"(i ^ 0x5a5a1234), "r"(more + i), "r"(more + i) : "memory");
        bad += !s_link.probe;
        s_link.probe = 0;
        if (bad)
            break;
        *(volatile uint32_t *)(first + i) = i;
    }
    for (i = 0; i < 0x200000 && !bad; i += 4096)
        bad += *(volatile uint32_t *)(more + i) != (i ^ 0x5a5a1234) || *(volatile uint32_t *)(first + i) != i;
    host_log("memory: 2 MB more of the GE's memory%s\n", bad ? " cannot be used" : "");
    return bad ? 0 : (uint8_t *)0x04200000;
}

void crash_init(void)
{
    SceKernelModuleInfo info = { .size = sizeof info };
    CrashLink *link = (CrashLink *)&s_link;
    char path[300];
    SceUID id;
    int status = 0;

    if (sceKernelQueryModuleInfo(sceKernelGetModuleIdByAddress(crash_init), &info) >= 0) {
        s_program = info.text_addr;
        s_programEnd = info.text_addr + info.text_size;
    }
    s_main = sceKernelGetThreadId();
    s_sema = sceKernelCreateSema("crash", 0, 0, 1, NULL);
    id = sceKernelCreateThread("crash", watch, 0x12, 0x2000, PSP_THREAD_ATTR_USER, NULL);
    if (id >= 0)
        sceKernelStartThread(id, 0, NULL);
    if (host_emulator())
        return; /* it knows no such faults */
    s_link.vram = -1;
    depth_mirror(0);
    s_link.entry = (uint32_t)fault;
    s_link.spin = (uint32_t)spin;
    sceKernelDcacheWritebackInvalidateRange(link, sizeof *link);
    snprintf(path, sizeof path, "%s" PATH_MODULE("crash"), host_dir());
    id = sceKernelLoadModule(path, 0, NULL);
    if (id >= 0)
        id = sceKernelStartModule(id, sizeof link, &link, &status, NULL);
    host_log("crash: " PATH_MODULE("crash") " %08x\n", (unsigned)id);
    depth_mirror(1);
}

/* A program may not be allowed to use that memory: tries it first, 64 KB apart. A fault there goes on behind the access and clears probe. */
void *crash_extra(void)
{
    uint32_t at = s_link.extra, i, v;

    s_link.extra = 0;
    for (i = 0; at && i < CRASH_EXTRA; i += 65536) {
        volatile uint32_t *p = (volatile uint32_t *)((at + i) | 0x40000000); /* the memory itself, not the cache */

        s_link.probe = 1;
        __asm__ volatile("sw %1, 0(%2)\n\tsync\n\tnop\n\tnop\n\tnop\n\tnop\n\tlw %0, 0(%2)\n\tsync\n\tnop\n\tnop\n\tnop\n\tnop"
                         : "=&r"(v) : "r"(at ^ i ^ 0x5a5a1234), "r"(p) : "memory");
        if (!s_link.probe || v != (at ^ i ^ 0x5a5a1234)) {
            host_log("memory: the firmware's 4 MB at %08x cannot be used\n", (unsigned)(at + i));
            at = 0;
        }
        s_link.probe = 0;
    }
    if (at)
        host_log("memory: 4 MB more at %08x\n", (unsigned)at);
    return (void *)at;
}
