/* "OpenSpira Bench": measures what a PSP does in which time: single instructions, the caches, the memory, DMA, the kernel's calls, the GE and the memory stick, and
 * CPU, GE and DMA at the same time. The same EBOOT.PBP runs on a PSP and in an emulator; tools/bench.py compares the results. No game data in it or in its
 * results. It writes only logs/benchmark.log in OpenSpira's folder, or benchmark.log beside itself if there is no such folder.
 *
 * Results: "<name> <unit> <value of run 1> <run 2> ... | <checksum>"; cycles are the CPU's at the clock that is set (333 MHz). benchk.prx, if it is there,
 * turns the other 2 MB of the GE's memory on, as OpenSpira's crash.prx does.
 * Arguments: another program to start at the end (OpenSpira itself sends its own name), then words for it. */
#include <malloc.h>
#include <pspctrl.h>
#include <pspdebug.h>
#include <pspdisplay.h>
#include <pspdmac.h>
#include <pspge.h>
#include <pspintrman.h>
#include <pspiofilemgr.h>
#include <pspkernel.h>
#include <psploadexec.h>
#include <psppower.h>
#include <systemctrl.h>
#include <pspsuspend.h>
#include <psputils.h>
#include <pspvfpu.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/paths.h"

PSP_MODULE_INFO("OpenSpiraBench", PSP_MODULE_USER, 1, 0);
PSP_MAIN_THREAD_ATTR(PSP_THREAD_ATTR_USER | PSP_THREAD_ATTR_VFPU);
PSP_MAIN_THREAD_STACK_SIZE_KB(64);
PSP_HEAP_SIZE_KB(256);

#define VERSION_TEXT "OpenSpira Bench 1"
#define UNCACHED(p) ((void *)((uintptr_t)(p) | 0x40000000))
#define VRAM 0x04000000u
#define SCRATCH 0x00010000u
#define BIG (6 << 20)
#define MAX_RUNS 9

static uint8_t s_near[8192] __attribute__((aligned(4096)));
static uint8_t *s_big; /* 6 MB, on a 1 MB border */
static int s_mhz = 333, s_runs = 5;
static char s_dir[200], s_own[200], *s_text; /* the folder with config/, logs/ and gamedata/; this program's own, which is that one or its folder tools/ */
static int s_length;

#include "cpu.h"

/* ---------------------------------------------------------------- the results */

typedef struct { char name[56]; const char *unit; float v[MAX_RUNS]; uint32_t check; uint8_t n, differs; } Result;
#define MOST 900
static Result s_result[MOST];
static int s_results;

static void result(const char *unit, float value, uint32_t check, const char *format, ...)
{
    char name[56];
    va_list a;
    int i;

    va_start(a, format);
    vsnprintf(name, sizeof name, format, a);
    va_end(a);
    for (i = 0; i < s_results && strcmp(s_result[i].name, name); i++) {
    }
    if (i == MOST)
        return;
    Result *r = &s_result[i];
    if (i == s_results) {
        s_results++;
        strcpy(r->name, name);
        r->unit = unit;
        r->check = check;
    }
    r->differs |= check != r->check;
    if (r->n < MAX_RUNS)
        r->v[r->n++] = value;
}

static void text(const char *format, ...)
{
    va_list a;

    va_start(a, format);
    s_length += vsnprintf(s_text + s_length, 160 << 10 > s_length ? (160 << 10) - s_length : 0, format, a);
    va_end(a);
}

static inline uint32_t now(void) { return sceKernelGetSystemTimeLow(); }

static uint32_t crc(uint32_t c, const void *data, uint32_t size)
{
    static uint32_t t[256];
    const uint8_t *p = data;
    uint32_t i, k, v;

    if (!t[1])
        for (i = 0; i < 256; i++) {
            for (v = i, k = 0; k < 8; k++)
                v = v >> 1 ^ (v & 1 ? 0xEDB88320u : 0);
            t[i] = v;
        }
    for (c = ~c; size; size--)
        c = c >> 8 ^ t[(c ^ *p++) & 255];
    return ~c;
}

static uint32_t s_random = 1;
static uint32_t rnd(uint32_t n)
{
    s_random = s_random * 1103515245 + 12345;
    return (uint64_t)(s_random >> 1) * n >> 31;
}

/* cycles for one call's worth, without interrupts. The loop runs once before, so that code and data are there */
static float timed(void (*run)(int), int n)
{
    uint32_t t0, t1;
    int intr;

    run(1 + n / 16);
    intr = sceKernelCpuSuspendIntr();
    t0 = now();
    run(n);
    t1 = now();
    sceKernelCpuResumeIntr(intr);
    return (float)(t1 - t0) * s_mhz / n;
}

/* Rounds to zero, takes denormals for zero and stops for nothing, as in OpenSpira. A new thread's FPU raises an exception for an overflow or an invalid operand:
 * loops with whatever the registers hold must not run like that. */
static void no_float_traps(void)
{
    __asm__ volatile("ctc1 %0, $31" : : "r"(0x01000001));
}

/* ---------------------------------------------------------------- the CPU alone */

static void cpu(void)
{
    unsigned i;

    memset(s_near, 0, sizeof s_near);
    for (i = 0; i < sizeof cpu_loops / sizeof *cpu_loops; i++)
        result("cycles", timed(cpu_loops[i].run, 1500) / 32, 0, "cpu.%s", cpu_loops[i].name);
}

/* ---------------------------------------------------------------- the memory */

static void **s_chain;
static void chase(int n) /* 32 loads, each needs the one before */
{
    register void *p __asm__("$8") = s_chain;

    __asm__ volatile(".set push\n.set noreorder\n.p2align 6\n1:\n.rept 32\nlw %0,0(%0)\n.endr\naddiu %1,%1,-1\nbnez %1,1b\nnop\n.set pop" : "+r"(p), "+r"(n) : : "memory");
    s_chain = p;
}

/* the same with so many additions between two loads, as in a program that also calculates */
#define CHASE_APART(name, loads, adds) \
static void name(int n) \
{ \
    register void *p __asm__("$8") = s_chain; \
\
    __asm__ volatile(".set push\n.set noreorder\n.p2align 6\n1:\n.rept " #loads "\nlw %0,0(%0)\n.rept " #adds "\naddu $9,$9,%0\n.endr\n.endr\naddiu %1,%1,-1\nbnez %1,1b\nnop\n.set pop" \
                     : "+r"(p), "+r"(n) : : "$9", "memory"); \
    s_chain = p; \
}
CHASE_APART(chase_50, 32, 50)
CHASE_APART(chase_150, 16, 150)
CHASE_APART(chase_400, 8, 400)

/* a ring through "lines" places, stride bytes apart, in order or mixed */
static void ring(uint8_t *base, uint32_t lines, uint32_t stride, int mixed)
{
    static uint16_t order[65536];
    uint32_t i, k, t;

    if (lines > 65536)
        lines = 65536;
    for (i = 0; i < lines; i++)
        order[i] = i;
    s_random = 12345;
    for (i = lines - 1; mixed && i > 0; i--)
        k = rnd(i + 1), t = order[i], order[i] = order[k], order[k] = t;
    for (i = 0; i < lines; i++)
        *(void **)(base + order[i] * stride) = base + order[(i + 1) % lines] * stride;
    s_chain = (void **)base;
}

static uint8_t *s_at;
static uint32_t s_size;
/* one round = 64 bytes; runs through s_size bytes at s_at again and again */
#define SWEEP(name, extra, body) \
    static void name(int n) \
    { \
        uint8_t *p = s_at, *q = s_at + s_size; \
        register uint32_t base __asm__("$10") = (uint32_t)s_at; \
        extra \
        __asm__ volatile(".set push\n.set noreorder\n.p2align 6\n1:\n" body "\naddiu %0,%0,64\nbne %0,%2,2f\naddiu %1,%1,-1\nmove %0,$10\n2:\nbnez %1,1b\nnop\n.set pop" \
                         : "+&r"(p), "+&r"(n) : "r"(q), "r"(base) : "$8", "$9", "$11", "$12", "$13", "$14", "$15", "memory"); \
    }
#define EACH4(op, reg) op " " reg ",0(%0)\n" op " " reg ",4(%0)\n" op " " reg ",8(%0)\n" op " " reg ",12(%0)\n" op " " reg ",16(%0)\n" op " " reg ",20(%0)\n" op " " reg ",24(%0)\n" op " " reg ",28(%0)\n" \
                       op " " reg ",32(%0)\n" op " " reg ",36(%0)\n" op " " reg ",40(%0)\n" op " " reg ",44(%0)\n" op " " reg ",48(%0)\n" op " " reg ",52(%0)\n" op " " reg ",56(%0)\n" op " " reg ",60(%0)\n"
#define EACH16(op, tail) op " C000,0(%0)" tail "\n" op " C010,16(%0)" tail "\n" op " C020,32(%0)" tail "\n" op " C030,48(%0)" tail "\n"
SWEEP(w_lw1, , "lw $8,0(%0)")
SWEEP(w_lw, , EACH4("lw", "$8"))
SWEEP(w_lvq, , EACH16("lv.q", ""))
SWEEP(w_sw1, , "sw $0,0(%0)")
SWEEP(w_sw, , EACH4("sw", "$0"))
SWEEP(w_svq, __asm__ volatile("vzero.q C000\nvzero.q C010\nvzero.q C020\nvzero.q C030"); , EACH16("sv.q", ""))
SWEEP(w_svq_wb, __asm__ volatile("vzero.q C000\nvzero.q C010\nvzero.q C020\nvzero.q C030"); , EACH16("sv.q", ", wb"))
SWEEP(w_svq_new, __asm__ volatile("vzero.q C000\nvzero.q C010\nvzero.q C020\nvzero.q C030"); , "cache 0x18,0(%0)\n" EACH16("sv.q", ""))
SWEEP(w_rw, , "lw $8,0(%0)\nsw $8,4(%0)")
SWEEP(w_miss_4, , "lw $8,0(%0)\n.rept 4\naddu $9,$9,$11\n.endr")
SWEEP(w_miss_60, , "lw $8,0(%0)\n.rept 60\naddu $9,$9,$11\n.endr")
SWEEP(w_miss_120, , "lw $8,0(%0)\n.rept 120\naddu $9,$9,$11\n.endr")
SWEEP(w_miss_same, , "lw $8,0(%0)\nlw $9,4(%0)")
SWEEP(w_miss_other, , "lw $8,0(%0)\nlw $9,0($10)")
SWEEP(w_sw_120, , "sw $8,0(%0)\n.rept 120\naddu $9,$9,$11\n.endr")
SWEEP(w_new, , "cache 0x18,0(%0)")
SWEEP(w_flush, , "cache 0x1b,0(%0)")
SWEEP(w_back, , "cache 0x1a,0(%0)")
SWEEP(w_drop, , "cache 0x19,0(%0)")
SWEEP(w_fetch, , "cache 0x1e,0(%0)")
SWEEP(w_sw1_8, , "sw $0,0(%0)\n.rept 8\nnop\n.endr")
SWEEP(w_sw4_30, , "sw $0,0(%0)\nsw $0,4(%0)\nsw $0,8(%0)\nsw $0,12(%0)\n.rept 30\nnop\n.endr")
SWEEP(w_sw_lw, , "sw $0,0(%0)\nlw $8,32(%0)")

static uint8_t *s_to;
#define COPY(name, body) \
    static void name(int n) \
    { \
        uint8_t *p = s_at, *q = s_at + s_size, *d = s_to; \
        register uint32_t base __asm__("$10") = (uint32_t)s_at; \
        register uint32_t to __asm__("$11") = (uint32_t)s_to; \
        __asm__ volatile(".set push\n.set noreorder\n.p2align 6\n1:\n" body "\naddiu %0,%0,64\naddiu %3,%3,64\nbne %0,%2,2f\naddiu %1,%1,-1\nmove %0,$10\nmove %3,$11\n2:\nbnez %1,1b\nnop\n.set pop" \
                         : "+&r"(p), "+&r"(n), "+&r"(q), "+&r"(d) : "r"(base), "r"(to) : "$8", "$9", "$12", "$13", "$14", "$15", "memory"); \
    }
#define WORDS(a, b, c, e) "lw $8," #a "(%0)\nlw $9," #b "(%0)\nlw $12," #c "(%0)\nlw $13," #e "(%0)\nsw $8," #a "(%3)\nsw $9," #b "(%3)\nsw $12," #c "(%3)\nsw $13," #e "(%3)\n"
COPY(y_lw, WORDS(0, 4, 8, 12) WORDS(16, 20, 24, 28) WORDS(32, 36, 40, 44) WORDS(48, 52, 56, 60))
#define QUADS "lv.q C000,0(%0)\nlv.q C010,16(%0)\nlv.q C020,32(%0)\nlv.q C030,48(%0)\nsv.q C000,0(%3)\nsv.q C010,16(%3)\nsv.q C020,32(%3)\nsv.q C030,48(%3)\n"
COPY(y_vfpu, QUADS)
COPY(y_vfpu_new, "cache 0x18,0(%3)\n" QUADS)

static float sweep(void (*run)(int), void *at, uint32_t size)
{
    int n = size / 64;

    s_at = at;
    s_size = size;
    return timed(run, n < 4096 ? (4096 + n - 1) / n * n : n > 16384 ? 16384 : n);
}

static void clean(void) { sceKernelDcacheWritebackInvalidateAll(); }

static uint32_t s_sum;
static void check_range(const void *p, uint32_t size) { s_sum = crc(0, p, size); }

static void memory(void)
{
    static const struct { uint16_t kb4; } sizes[] = { { 16 }, { 32 }, { 48 }, { 60 }, { 64 }, { 68 }, { 72 }, { 80 }, { 96 }, { 128 }, { 256 }, { 1024 }, { 4096 } }; /* quarters of a KB */
    static const uint32_t strides[] = { 64, 128, 256, 512, 1024, 2048, 4096, 8192, 16384, 32768, 65536 };
    static const struct { const char *name; uint32_t at; } place[] = { { "ram", 0 }, { "vram", VRAM + 0x154000 }, { "pad", SCRATCH } };
    unsigned i, k;
    uint8_t *p;

    for (i = 0; i < sizeof sizes / sizeof *sizes; i++) {
        ring(s_big, sizes[i].kb4 * 4, 64, 1);
        clean();
        result("cycles", timed(chase, sizes[i].kb4 > 256 ? 512 : 1024) / 32, 0, "mem.ram.mixed.%d", sizes[i].kb4 * 256);
        if (sizes[i].kb4 >= 48) {
            ring(s_big, sizes[i].kb4 * 4, 64, 0);
            clean();
            result("cycles", timed(chase, sizes[i].kb4 > 256 ? 512 : 1024) / 32, 0, "mem.ram.ordered.%d", sizes[i].kb4 * 256);
        }
    }
    for (i = 0; i < sizeof strides / sizeof *strides; i++) { /* always the same few sets: never in the cache. What the next row of the RAM costs */
        k = BIG / strides[i];
        ring(s_big, k > 65536 ? 65536 : k, strides[i], 0);
        clean();
        result("cycles", timed(chase, k > 1024 ? 512 : 256) / 32, 0, "mem.ram.stride.%u", (unsigned)strides[i]);
        ring(UNCACHED(s_big), k > 65536 ? 65536 : k, strides[i], 0);
        result("cycles", timed(chase, 256) / 32, 0, "mem.ram.stride_uncached.%u", (unsigned)strides[i]);
    }
    ring(s_big, 2, 8192, 0);
    clean();
    result("cycles", timed(chase, 1024) / 32, 0, "mem.conflict.2");
    ring(s_big, 3, 8192, 0);
    clean();
    result("cycles", timed(chase, 1024) / 32, 0, "mem.conflict.3");
    for (i = 0; i < 3; i++) {
        p = place[i].at ? (uint8_t *)place[i].at : s_big;
        k = i == 2 ? 16384 : 512 << 10;
        ring(p, i == 2 ? 256 : 1024, 64, 1);
        clean();
        result("cycles", timed(chase, 512) / 32, 0, "mem.%s.chase", place[i].name);
        ring(UNCACHED(p), i == 2 ? 256 : 1024, 64, 1);
        result("cycles", timed(chase, 256) / 32, 0, "mem.%s.chase_uncached", place[i].name);
#define SWEEPS(run, what) clean(), result("cycles/64B", sweep(run, p, k), 0, "mem.%s." what, place[i].name)
        if (i < 2) { /* the scratch pad is as large as the cache */
            SWEEPS(w_lw1, "read_line");
            SWEEPS(w_lw, "read_words");
            SWEEPS(w_lvq, "read_quads");
            SWEEPS(w_sw1, "write_line");
            SWEEPS(w_sw, "write_words");
            SWEEPS(w_svq, "write_quads");
            SWEEPS(w_svq_new, "write_new");
            SWEEPS(w_rw, "change_line");
            SWEEPS(w_miss_4, "miss_4");
            SWEEPS(w_miss_60, "miss_60");
            SWEEPS(w_miss_120, "miss_120");
            SWEEPS(w_miss_same, "miss_same");
            SWEEPS(w_miss_other, "miss_other");
            SWEEPS(w_sw_120, "write_miss_120");
            SWEEPS(w_svq_wb, "write_wb");
        }
        clean();
        p = UNCACHED(p);
        SWEEPS(w_lw1, "u_read_1");
        SWEEPS(w_lw, "u_read_words");
        SWEEPS(w_lvq, "u_read_quads");
        SWEEPS(w_sw1, "u_write_1");
        SWEEPS(w_sw1_8, "u_write_1_8");
        SWEEPS(w_sw4_30, "u_write_4_30");
        SWEEPS(w_sw, "u_write_words");
        SWEEPS(w_svq, "u_write_quads");
        SWEEPS(w_svq_wb, "u_write_wb");
        SWEEPS(w_sw_lw, "u_write_read");
    }
    p = s_big; /* the cache's instructions, on lines that are there and changed, there, or not there */
    for (i = 0; i < 3; i++) {
        static const struct { const char *name; void (*run)(int); } c[] = { { "new", w_new }, { "flush", w_flush }, { "back", w_back }, { "drop", w_drop }, { "fetch", w_fetch } };
        static const char *const state[] = { "dirty", "there", "away" };

        for (k = 0; k < 5; k++) {
            uint32_t sum = 0, t;
            int round, intr;

            if (k == 3 && i == 0)
                continue; /* throws the changes away */
            for (round = 0; round < 32; round++) { /* 8 KB each */
                clean();
                s_at = p, s_size = 8192;
                w_new(1), c[k].run(1), clean(); /* the code is there */
                if (i == 0)
                    w_sw1(128);
                else if (i == 1)
                    w_lw1(128);
                intr = sceKernelCpuSuspendIntr();
                t = now();
                c[k].run(128);
                sum += now() - t;
                sceKernelCpuResumeIntr(intr);
            }
            result("cycles/64B", (float)sum * s_mhz / 32 / 128, 0, "mem.cache_%s.%s", c[k].name, state[i]);
        }
    }
    for (i = 0; i < (512 << 10) / 4; i++)
        ((uint32_t *)s_big)[i] = i * 0x9E3779B9u;
#define COPIES(run, what, from, to, bytes) \
    do { \
        clean(); \
        s_at = (uint8_t *)(from), s_to = (uint8_t *)(to), s_size = bytes; \
        float v_ = timed(run, bytes < 262144 ? 4096 / (bytes / 64) * (bytes / 64) : bytes / 64); \
        clean(); \
        check_range(UNCACHED(to), bytes); \
        result("cycles/64B", v_, s_sum, "copy." what); \
    } while (0)
    COPIES(y_lw, "words.ram_ram", s_big, s_big + (1 << 20), 262144);
    COPIES(y_vfpu, "quads.ram_ram", s_big, s_big + (1 << 20), 262144);
    COPIES(y_vfpu_new, "quads_new.ram_ram", s_big, s_big + (1 << 20), 262144);
    COPIES(y_vfpu, "quads.ram_vram", s_big, VRAM + 0x154000, 262144);
    COPIES(y_vfpu, "quads.ram_uram", s_big, UNCACHED(s_big + (1 << 20)), 262144);
    COPIES(y_vfpu, "quads.ram_uvram", s_big, VRAM + 0x40154000, 262144);
    COPIES(y_lw, "words.ram_uvram", s_big, VRAM + 0x40154000, 262144);
    COPIES(y_vfpu, "quads.vram_ram", VRAM + 0x154000, s_big + (1 << 20), 262144);
    COPIES(y_vfpu, "quads.near", s_big, s_big + (1 << 20) + 4096, 4096);
    COPIES(y_lw, "words.near", s_big, s_big + (1 << 20) + 4096, 4096);
    COPIES(y_vfpu, "quads.ram_pad", s_big, SCRATCH, 4096);
}

/* code of its own: "add" instructions in a row, or a jump in each line of 64 bytes to a line somewhere else */
static void code(void)
{
    static const uint16_t sizes[] = { 4, 8, 12, 16, 20, 24, 32, 64, 256 };
    uint32_t *c = (uint32_t *)(s_big + (2 << 20)), i, k, t, lines, n;
    unsigned s;
    int mixed, intr;

    for (s = 0; s < sizeof sizes / sizeof *sizes; s++)
        for (mixed = 0; mixed < 2; mixed++) {
            static uint16_t order[4096];

            lines = sizes[s] * 16;
            for (i = 0; i < lines; i++)
                order[i] = i;
            s_random = 777;
            for (i = lines - 1; i > 1 && mixed; i--)
                k = 1 + rnd(i), t = order[i], order[i] = order[k], order[k] = t;
            for (i = 0; i < lines; i++) {
                uint32_t *l = c + order[i] * 16;

                for (k = 0; k < 14; k++)
                    l[k] = 0x01485021; /* addu $10,$10,$8 */
                l[14] = i + 1 < lines ? 0x08000000 | ((uint32_t)(c + order[i + 1] * 16) >> 2 & 0x3ffffff) : 0x03e00008; /* j, jr $31 */
                l[15] = 0;
                if (!mixed && i + 1 < lines)
                    l[14] = 0x01485021;
            }
            sceKernelDcacheWritebackAll();
            sceKernelIcacheInvalidateAll();
            n = 1 + 4096 / lines;
            ((void (*)(void))c)();
            intr = sceKernelCpuSuspendIntr();
            t = now();
            for (i = 0; i < n; i++)
                __asm__ volatile("jalr %0\n\tnop" : : "r"(c) : "$10", "$31");
            t = now() - t;
            sceKernelCpuResumeIntr(intr);
            result("cycles/64B", (float)t * s_mhz / (n * lines), 0, "code.%s.%d", mixed ? "mixed" : "ordered", sizes[s] * 1024);
        }
}

/* ---------------------------------------------------------------- the system */

static SceUID s_ping, s_pong;
static volatile int s_end;
static int partner(SceSize size, void *args)
{
    (void)size; (void)args;
    while (!s_end) {
        sceKernelWaitSema(s_ping, 1, NULL);
        sceKernelSignalSema(s_pong, 1);
    }
    return 0;
}

static void dirty(uint32_t size)
{
    uint32_t i;

    for (i = 0; i < size; i += 64)
        s_big[i] = i;
}

#define TIMES(n, before, what) ({ uint32_t sum_ = 0, t_; for (int i_ = 0; i_ < (n); i_++) { before; t_ = now(); what; sum_ += now() - t_; } (float)sum_ * s_mhz / (n); })

static void system_calls(void)
{
    static const uint32_t sizes[] = { 64, 256, 1024, 4096, 16384, 65536, 262144 };
    static const char *const names[] = { "ram", "vram" };
    uint32_t i, a, b, t, n;
    SceUID id;

    t = now();
    for (i = 0; i < 2000; i++)
        now();
    result("cycles", (float)(now() - t) * s_mhz / 2000, 0, "sys.time");
    t = now();
    for (i = 0; i < 1000; i++)
        sceKernelCpuResumeIntr(sceKernelCpuSuspendIntr());
    result("cycles", (float)(now() - t) * s_mhz / 1000, 0, "sys.intr_off_on");
    id = sceKernelCreateSema("bench", 0, 0, 10, NULL);
    t = now();
    for (i = 0; i < 1000; i++) {
        sceKernelSignalSema(id, 1);
        sceKernelWaitSema(id, 1, NULL);
    }
    result("cycles", (float)(now() - t) * s_mhz / 1000, 0, "sys.sema_signal_wait");
    sceKernelDeleteSema(id);
    s_ping = sceKernelCreateSema("ping", 0, 0, 1, NULL);
    s_pong = sceKernelCreateSema("pong", 0, 0, 1, NULL);
    s_end = 0;
    id = sceKernelCreateThread("partner", partner, sceKernelGetThreadCurrentPriority() - 1, 0x1000, PSP_THREAD_ATTR_USER, NULL);
    sceKernelStartThread(id, 0, NULL);
    t = now();
    for (i = 0; i < 500; i++) {
        s_end = i == 499;
        sceKernelSignalSema(s_ping, 1);
        sceKernelWaitSema(s_pong, 1, NULL);
    }
    result("cycles", (float)(now() - t) * s_mhz / 500, 0, "sys.switch_and_back");
    sceKernelWaitThreadEnd(id, NULL);
    sceKernelDeleteThread(id);
    sceKernelDeleteSema(s_ping);
    sceKernelDeleteSema(s_pong);
    result("us", TIMES(20, , sceKernelDelayThread(500)) / s_mhz, 0, "sys.delay_500");
    result("us", TIMES(6, sceDisplayWaitVblankStart(), sceDisplayWaitVblankStart()) / s_mhz, 0, "sys.vblank");
    for (i = 0; i < sizeof sizes / sizeof *sizes; i++) {
        uint32_t s = sizes[i];

        n = s > 16384 ? 10 : 40;
        result("cycles", TIMES(n, dirty(s), sceKernelDcacheWritebackRange(s_big, s)), 0, "sys.writeback_dirty.%u", (unsigned)s);
        result("cycles", TIMES(n, clean(), sceKernelDcacheWritebackRange(s_big, s)), 0, "sys.writeback_clean.%u", (unsigned)s);
        result("cycles", TIMES(n, dirty(s), sceKernelDcacheWritebackInvalidateRange(s_big, s)), 0, "sys.flush_dirty.%u", (unsigned)s);
    }
    result("cycles", TIMES(20, dirty(16384), sceKernelDcacheWritebackAll()), 0, "sys.writeback_all_dirty");
    result("cycles", TIMES(20, clean(), sceKernelDcacheWritebackAll()), 0, "sys.writeback_all_clean");
    result("cycles", TIMES(20, dirty(16384), sceKernelDcacheWritebackInvalidateAll()), 0, "sys.flush_all_dirty");
    result("cycles", TIMES(20, clean(), sceKernelDcacheWritebackInvalidateAll()), 0, "sys.flush_all_clean");
    result("cycles", TIMES(10, , sceKernelIcacheInvalidateAll()), 0, "sys.icache_all");
    for (i = 0; i < (512 << 10) / 4; i++)
        ((uint32_t *)s_big)[i] = i * 0x9E3779B9u;
    memcpy((void *)(VRAM + 0x154000), s_big, 262144);
    clean();
    for (a = 0; a < 2; a++)
        for (b = 0; b < 2; b++)
            for (i = 0; i < sizeof sizes / sizeof *sizes; i++) {
                void *from = a ? (void *)(VRAM + 0x154000) : s_big, *to = b ? (void *)(VRAM + 0x198000) : s_big + (1 << 20);
                float v = TIMES(sizes[i] > 16384 ? 5 : 20, , sceDmacMemcpy(to, from, sizes[i]));

                result("cycles", v, crc(0, UNCACHED(to), sizes[i]), "dma.%s_%s.%u", names[a], names[b], (unsigned)sizes[i]);
            }
}

#include "ge.h"

/* ---------------------------------------------------------------- the memory stick: only reads, a file of the game if it is there */

static void stick(void)
{
    static const uint32_t sizes[] = { 512, 2048, 8192, 32768, 131072, 524288 };
    char path[300];
    SceIoStat st;
    unsigned i;
    int fd, k, n;
    uint32_t t, sum;

    snprintf(path, sizeof path, "%sgamedata/SCES-50490/DATA_00.BIN", s_dir);
    if (sceIoGetstat(path, &st) < 0)
        snprintf(path, sizeof path, "%s../OPENSPIRA/gamedata/SCES-50490/DATA_00.BIN", s_dir);
    if (sceIoGetstat(path, &st) < 0 || st.st_size < 64 << 20)
        return;
    t = now();
    fd = sceIoOpen(path, PSP_O_RDONLY, 0777);
    result("us", now() - t, 0, "stick.open");
    if (fd < 0)
        return;
    for (i = 0; i < sizeof sizes / sizeof *sizes; i++) {
        uint32_t s = sizes[i], check = 0;

        n = s >= 131072 ? 3 : 8;
        sceIoLseek32(fd, (32 << 20) + i * (2 << 20), PSP_SEEK_SET);
        sceIoRead(fd, s_big, s);
        for (k = 0, sum = 0; k < n; k++) {
            t = now();
            sceIoRead(fd, s_big, s);
            sum += now() - t;
            check = crc(check, s_big, s);
        }
        result("us", (float)sum / n, check, "stick.ordered.%u", (unsigned)s);
        s_random = 99 + i;
        for (k = 0, sum = 0; k < n; k++) {
            uint32_t at = rnd(48 << 9) << 11;

            t = now();
            sceIoLseek32(fd, at, PSP_SEEK_SET);
            sceIoRead(fd, s_big, s);
            sum += now() - t;
            check = crc(check, s_big, s);
        }
        result("us", (float)sum / n, check, "stick.jumps.%u", (unsigned)s);
    }
    sceIoClose(fd);
}

/* ---------------------------------------------------------------- loops from a file (tools/bench_loops.py) instead of everything else */

static int loops_from_file(void)
{
    struct { char magic[4]; uint32_t n, runs, size; } head;
    static struct { char name[32]; uint32_t at; } item[MOST];
    uint8_t *code = s_big + (4 << 20);
    char path[300];
    uint32_t i, run;
    int fd;

    snprintf(path, sizeof path, "%sconfig/loops.bin", s_dir);
    fd = sceIoOpen(path, PSP_O_RDONLY, 0777);
    if (fd < 0)
        return 0;
    i = sceIoRead(fd, &head, sizeof head) == sizeof head && !memcmp(head.magic, "LOOP", 4) && head.n <= MOST && head.size <= 2 << 20 &&
        sceIoRead(fd, item, head.n * sizeof *item) == (int)(head.n * sizeof *item) && sceIoRead(fd, code, head.size) == (int)head.size;
    sceIoClose(fd);
    sceIoRemove(path);
    if (!i)
        return 0;
    for (i = 0; i < head.size / 4; i++) /* j and jal: linked for address 0 */
        if (((uint32_t *)code)[i] >> 27 == 1)
            ((uint32_t *)code)[i] += (uint32_t)code >> 2;
    sceKernelDcacheWritebackAll();
    sceKernelIcacheInvalidateAll();
    no_float_traps();
    snprintf(path, sizeof path, "%sconfig/loops.now", s_dir); /* the loop it is at: after a crash the last name in it is the one */
    fd = sceIoOpen(path, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777);
    for (run = 0; run < head.runs; run++)
        for (i = 0; i < head.n; i++) {
            if (run == 0 && fd >= 0) {
                sceIoWrite(fd, item[i].name, strlen(item[i].name));
                sceIoWrite(fd, "\n", 1);
                sceIoSync("ms0:", 0);
            }
            void (*f)(int, void *, void *, void *) = (void (*)(int, void *, void *, void *))(code + (item[i].at & 0xffffff)); /* above: how often the body stands in the loop */
            const int count = item[i].at >> 24, n = 32000 / count;
            uint32_t t;
            int intr;

            memset(s_near, 0, sizeof s_near);
            f(10, s_near, s_near + 4096, s_big);
            intr = sceKernelCpuSuspendIntr();
            t = now();
            f(n, s_near, s_near + 4096, s_big);
            t = now() - t;
            sceKernelCpuResumeIntr(intr);
            result("cycles", (float)t * s_mhz / n / count, 0, "%s", item[i].name);
        }
    if (fd >= 0)
        sceIoClose(fd);
    sceIoRemove(path);
    return 1;
}

/* System calls as a program meets them: its own code and data fill the caches before each one, and it needs them again. */
static int s_list, s_nothing;
static void call_none(void) { }
static void call_time(void) { now(); }
static void call_intr(void) { sceKernelCpuResumeIntr(sceKernelCpuSuspendIntr()); }
static void call_sema(void) { sceKernelSignalSema(s_nothing, 1); sceKernelWaitSema(s_nothing, 1, NULL); }
static void call_poll(void) { sceKernelPollSema(s_nothing, 1); }
static void call_switch(void) { sceKernelSignalSema(s_ping, 1); sceKernelWaitSema(s_pong, 1, NULL); }
static void call_stall(void) { sceGeListUpdateStallAddr(s_list, LIST); }
static void call_listsync(void) { sceGeListSync(s_list, 1); }
static void call_writeback(void) { sceKernelDcacheWritebackRange(s_text, 64); }
static void call_vcount(void) { sceDisplayGetVcount(); }
static void call_delay(void) { sceKernelDelayThread(100); }
static void call_pad(void) { SceCtrlData d; sceCtrlPeekBufferPositive(&d, 1); }

static void cold_calls(void)
{
    static const struct { const char *name; void (*run)(void); } call[] = {
        { "nothing", call_none }, { "time", call_time }, { "intr", call_intr }, { "sema", call_sema }, { "poll", call_poll }, { "switch", call_switch }, { "stall", call_stall },
        { "listsync", call_listsync }, { "writeback", call_writeback }, { "vcount", call_vcount }, { "delay_100", call_delay }, { "pad", call_pad } };
    static const int fills[] = { 0, 4, 8, 14 }; /* KB of code and of data */
    uint32_t *code = (uint32_t *)(s_big + (4 << 20));
    int f, c, times, i, k, id;

    s_nothing = sceKernelCreateSema("bench", 0, 0, 10, NULL);
    s_ping = sceKernelCreateSema("ping", 0, 0, 1, NULL);
    s_pong = sceKernelCreateSema("pong", 0, 0, 1, NULL);
    s_end = 0;
    id = sceKernelCreateThread("partner", partner, sceKernelGetThreadCurrentPriority() - 1, 0x1000, PSP_THREAD_ATTR_USER, NULL);
    sceKernelStartThread(id, 0, NULL);
    s_p = LIST;
    G(0x0F, 0), G(0x0C, 0);
    s_list = sceGeListEnQueue(LIST, LIST, -1, NULL); /* which does not begin */
    for (f = 0; f < 4; f++) {
        int lines = fills[f] * 16;
        float before = 0;

        for (i = 0; i < lines * 16; i++)
            code[i] = 0x01485021;
        code[lines * 16] = 0x03e00008, code[lines * 16 + 1] = 0;
        if (lines)
            ring(s_big, lines, 64, 0);
        sceKernelDcacheWritebackAll();
        sceKernelIcacheInvalidateAll();
        for (c = 0; c < (int)(sizeof call / sizeof *call); c++) {
            float took[3] = { 0 };

            for (times = 0; times < 3; times++) {
                uint32_t t = 0;

                for (i = -5; i < 200; i++) {
                    if (i == 0)
                        t = now();
                    if (lines) {
                        ((void (*)(void))code)();
                        chase(lines / 32);
                    }
                    for (k = 0; k < times; k++)
                        call[c].run();
                }
                took[times] = (float)(now() - t) * s_mhz / 200;
            }
            if (c == 0)
                before = took[0];
            result("cycles", took[1] - took[0], 0, "call.%d.%s.first", fills[f], call[c].name);
            result("cycles", took[2] - took[1], 0, "call.%d.%s.second", fills[f], call[c].name);
        }
        result("cycles", before, 0, "call.%d.program", fills[f]);
    }
    /* what interrupts take from a program that only calculates */
    for (k = 0; k < 2; k++) {
        int intr = 0;
        uint32_t t;

        if (k)
            intr = sceKernelCpuSuspendIntr();
        t = now();
        c_add(k ? 200000 : 2000000);
        t = now() - t;
        if (k)
            sceKernelCpuResumeIntr(intr);
        result("cycles", (float)t * s_mhz / (k ? 200000 : 2000000), 0, "call.interrupts.%s", k ? "off" : "on");
    }
    sceGeListDeQueue(s_list);
    s_end = 1;
    sceKernelSignalSema(s_ping, 1);
    sceKernelWaitSema(s_pong, 1, NULL);
    sceKernelWaitThreadEnd(id, NULL);
    sceKernelDeleteThread(id);
    sceKernelDeleteSema(s_ping), sceKernelDeleteSema(s_pong), sceKernelDeleteSema(s_nothing);
}

/* Drawings from config/draw.bin (tools/bench_draw.py): what a primitive costs the GE. */
typedef struct {
    char name[32];
    uint8_t prim, target, swizzled, ram, linear, cull; /* prim: 6 sprites, 3 triangles, 4 strips of 4, 7 copies by the GE */
    int8_t format;
    uint8_t batch; /* primitives for each command; 0: all with one */
    uint16_t flags, vertex, count, columns; /* vertex: the VTYPE's lower bits */
    int16_t x, y, w, h, dx, dy, wrap, same; /* wrap: lines until it starts at y again; same: each has the texture from 0, 0 on */
    float scale;
    uint32_t before[8], between[8]; /* commands: once, and before each batch */
    uint32_t with; /* bits: which work of the CPU runs beside the list, repeated for about 5 ms */
    uint32_t vertices; /* where they lie: 0 RAM, 1 the GE's memory */
    uint32_t figure; /* 1 to 8: so many weights of 8 bits for each vertex; + 16: three lights */
} Drawing;

static uint8_t *put_vertex(uint8_t *p, const Drawing *d, float u, float v, int x, int y)
{
    uint32_t type = d->vertex;
    uint8_t *start = p;
    int i;

    for (i = 0; i < (int)(d->figure & 15); i++)
        *p++ = i ? 0 : 128;
#define ALIGN(n) while ((p - start) & ((n) - 1)) *p++ = 0
    ALIGN((type & 3) == 3 ? 4 : 2);
    if ((type & 3) == 2)
        ((int16_t *)p)[0] = u, ((int16_t *)p)[1] = v, p += 4;
    else if ((type & 3) == 3)
        ((float *)p)[0] = u, ((float *)p)[1] = v, p += 8;
    if ((type >> 2 & 7) == 7) {
        ALIGN(4);
        *(uint32_t *)p = 0xff808080, p += 4;
    } else if ((type >> 2 & 7) >= 4) {
        ALIGN(2);
        *(uint16_t *)p = 0xf777, p += 2;
    }
    if ((type >> 5 & 3) == 1)
        p[0] = p[1] = 0, p[2] = 127, p += 3;
    else if ((type >> 5 & 3) == 2) {
        ALIGN(2);
        ((int16_t *)p)[0] = ((int16_t *)p)[1] = 0, ((int16_t *)p)[2] = 32767, p += 6;
    } else if ((type >> 5 & 3) == 3) {
        ALIGN(4);
        ((float *)p)[0] = ((float *)p)[1] = 0, ((float *)p)[2] = 1, p += 12;
    }
    if ((type >> 7 & 3) == 2) {
        ALIGN(2);
        ((int16_t *)p)[0] = x, ((int16_t *)p)[1] = y, ((int16_t *)p)[2] = 100, p += 6;
    } else {
        ALIGN(4);
        ((float *)p)[0] = x, ((float *)p)[1] = y, ((float *)p)[2] = 100, p += 12;
    }
    ALIGN((type >> 7 & 3) == 3 || (type & 3) == 3 || (type >> 2 & 7) == 7 ? 4 : 2);
    return p;
}

/* the picture's points as the unit, 16 bits are 1/32768; bones that change nothing, light on normals */
static void figure_state(const Drawing *d)
{
    const float scale = (d->vertex >> 7 & 3) == 2 ? 32768 : 1, project[16] = { scale / 240, 0, 0, 0, 0, -scale / 136, 0, 0, 0, 0, scale / 32768, 0, -1, 1, 0, 1 };
    int i, k;

    G(0x3A, 0), G(0x3C, 0), G(0x3E, 0);
    for (i = 0; i < 12; i++)
        G(0x3B, f24(i % 4 == 0)), G(0x3D, f24(i % 4 == 0));
    for (i = 0; i < 16; i++)
        G(0x3F, f24(project[i]));
    for (k = 0; k < (int)(d->figure & 15); k++) {
        G(0x2A, k * 12);
        for (i = 0; i < 12; i++)
            G(0x2B, f24(i % 4 == 0));
    }
    if (d->figure & 16) {
        G(0x17, 1), G(0x5C, 0x202020), G(0x5D, 0xff), G(0x54, 0), G(0x55, 0xffffff), G(0x56, 0xffffff), G(0x57, 0), G(0x5E, 0);
        for (i = 0; i < 3; i++) {
            G(0x18 + i, 1), G(0x5F + i, 0), G(0x63 + i * 3, f24(i == 0)), G(0x64 + i * 3, f24(i == 1)), G(0x65 + i * 3, f24(1));
            G(0x8F + i * 3, 0), G(0x90 + i * 3, 0x606060), G(0x91 + i * 3, 0);
        }
    }
}

static void draw_list(const Drawing *d, int count, int passes)
{
    uint8_t *p = d->vertices ? (uint8_t *)(0x40000000 + VRAM + 0x1A8000) : UNCACHED(RAM_VERTICES), *v = p;
    uint32_t from = place(d->ram ? RAM_TEXTURES : (void *)(VRAM + TEXTURES));
    int i, k, n = d->prim == 6 ? 2 : d->prim == 3 ? 3 : 4, batch = d->batch ? d->batch : count;

    state(d->target, d->flags);
    texture(d->format, d->swizzled, d->ram, d->linear, d->flags);
    if (d->cull)
        G(0x1D, 1), G(0x9B, 0);
    for (i = 0; i < 8 && d->before[i]; i++)
        *s_p++ = d->before[i];
    if (d->flags & TRANSFORM)
        figure_state(d);
    G(0x12, d->vertex | (d->figure & 15 ? 1 << 9 | ((d->figure & 15) - 1) << 14 : 0) | (d->flags & TRANSFORM ? 0 : 0x800000));
    for (int pass = 0; pass < passes; pass++)
    for (i = 0; i < count; i++) {
        int x = d->x + i % d->columns * d->dx, y = d->y + i / d->columns * d->dy % d->wrap;

        if (i == 0)
            G(0x10, place(v) >> 8 & 0xf0000), G(0x01, place(v));
        if (i % batch == 0) {
            for (k = 0; k < 8 && d->between[k]; k++)
                *s_p++ = d->between[k];
            if (d->prim != 7)
                G(0x04, (d->prim) << 16 | n * (count - i < batch ? count - i : batch));
        }
        if (d->prim == 7) { /* from the texture's place to the picture */
            G(0xB2, from), G(0xB3, (from >> 8 & 0xff0000) | 512), G(0xB4, TARGET), G(0xB5, 0x040000 | 512), G(0xEB, d->same ? 0 : y << 10 | x), G(0xEC, y << 10 | x),
                G(0xEE, (d->h - 1) << 10 | (d->w - 1)), G(0xEA, d->format == T_8888);
            continue;
        }
        for (k = 0; k < n && !pass; k++) {
            int right = n == 2 ? k : k == 1 || (n == 4 && k == 3), down = n == 2 ? k : k >= 2;
            float u = ((d->same ? 0 : x) + right * d->w) * d->scale, w = ((d->same ? 0 : y) + down * d->h) * d->scale;

            p = put_vertex(p, d, u, w, x + right * d->w, y + down * d->h);
        }
    }
}

static int drawings_from_file(void)
{
    struct { char magic[4]; uint32_t n, runs, size; } head;
    static Drawing item[MOST];
    char path[300];
    uint32_t i, run;
    int fd;

    snprintf(path, sizeof path, "%sconfig/draw.bin", s_dir);
    fd = sceIoOpen(path, PSP_O_RDONLY, 0777);
    if (fd < 0)
        return 0;
    i = sceIoRead(fd, &head, sizeof head) == sizeof head && !memcmp(head.magic, "DRAW", 4) && head.n <= MOST && head.size == sizeof *item &&
        sceIoRead(fd, item, head.n * sizeof *item) == (int)(head.n * sizeof *item);
    sceIoClose(fd);
    sceIoRemove(path);
    if (!i)
        return 0;
    no_float_traps();
    for (run = 0; run < head.runs; run++) {
        textures();
        for (i = 0; i < head.n; i++) {
            const Drawing *d = &item[i];
            float a, b;
            uint32_t sum;

            if (!strcmp(d->name, "calls")) {
                cold_calls();
                continue;
            }
            if (d->with) {
                int passes = 1, w;

                draw_list(d, d->count, 1);
                once();
                draw_list(d, d->count, 1);
                a = once();
                passes = a > 5000 ? 1 : a > 25 ? 5000 / a : 200;
                draw_list(d, d->count, passes);
                a = once();
                result("us", a / passes, 0, "with.%s.alone", d->name);
                for (w = 0; w < WORKS; w++)
                    if (d->with >> w & 1) {
                        work_begin(&work[w]);
                        draw_list(d, d->count, passes);
                        work_while_drawing(&work[w], a, d->name);
                    }
                continue;
            }
            wipe();
            draw_list(d, d->count, 1);
            once();
            sum = picture();
            draw_list(d, d->count / 4, 1); /* the difference of a long and a short list: without the start and the end */
            a = once();
            draw_list(d, d->count, 1);
            b = once();
            result("cycles", (b - a) * s_mhz / (d->count - d->count / 4), sum, "%s", d->name);
        }
    }
    return 1;
}

/* ---------------------------------------------------------------- everything */

static void out(void)
{
    char path[300];
    int fd, i, k;

    for (i = 0; i < s_results; i++) {
        const Result *r = &s_result[i];

        text("%s %s", r->name, r->unit);
        for (k = 0; k < r->n; k++)
            text(" %.3f", r->v[k]);
        text(" | %08x%s\n", (unsigned)r->check, r->differs ? " differs" : "");
    }
    text("end\n");
    snprintf(path, sizeof path, "%s" LOG_BENCH, s_dir);
    fd = sceIoOpen(path, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777);
    if (fd < 0) {
        snprintf(path, sizeof path, "%sbenchmark.log", s_own);
        fd = sceIoOpen(path, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777);
    }
    if (fd >= 0) {
        sceIoWrite(fd, s_text, s_length);
        sceIoClose(fd);
    }
    pspDebugScreenPrintf("\nThe results are in %s\n", fd >= 0 ? path : "no file: the stick cannot be written");
}

static void begin(void)
{
    char path[300];
    uint32_t answer = 0;
    int id, status = 0;

    text("# %s, firmware %08x, CPU %d MHz, bus %d MHz, %d runs, emulator %d\n", VERSION_TEXT, sceKernelDevkitVersion(), scePowerGetCpuClockFrequencyInt(),
         scePowerGetBusClockFrequencyInt(), s_runs, sceIoDevctl("kemulator:", 3, NULL, 0, &answer, sizeof answer) >= 0);
    text("# buffer at %08x, code at %08x, GE's memory %x bytes\n", (unsigned)(uintptr_t)s_big, (unsigned)(uintptr_t)begin, (unsigned)sceGeEdramGetSize());
    snprintf(path, sizeof path, "%sbenchk.prx", s_own);
    layout("2MB");
    id = sceKernelLoadModule(path, 0, NULL);
    if (id >= 0) {
        int *to = &status, answer2 = -1;

        id = sceKernelStartModule(id, sizeof to, &to, &answer2, NULL);
        text("# benchk.prx %08x, answer %08x, GE's memory %x bytes\n", (unsigned)id, (unsigned)status, (unsigned)sceGeEdramGetSize());
        layout("4MB");
    }
}

int main(int argc, char **argv)
{
    static const struct { const char *name; void (*run)(void); } part[] = { { "CPU", cpu }, { "memory", memory }, { "code", code }, { "system, DMA", system_calls },
                                                                          { "GE", ge }, { "CPU, GE and DMA together", together }, { "memory stick", stick } };
    static char next[400];
    uint8_t *block;
    char *slash;
    unsigned i;
    int run, size = 0;

    snprintf(s_own, sizeof s_own, "%s", argc > 0 ? argv[0] : "ms0:/PSP/GAME/OSBENCH/EBOOT.PBP");
    path_root(s_dir, sizeof s_dir, s_own);
    slash = strrchr(s_own, '/');
    if (slash)
        slash[1] = 0;
    for (run = 1; run < argc && size + strlen(argv[run]) + 1 < sizeof next; run++) {
        strcpy(next + size, argv[run]);
        size += strlen(argv[run]) + 1;
    }
    scePowerSetClockFrequency(333, 333, 166);
    s_mhz = scePowerGetCpuClockFrequencyInt();
    pspDebugScreenInit();
    pspDebugScreenPrintf("%s\n\nmeasures this PSP, about a minute. Nothing to do; please do not switch it off.\n\n", VERSION_TEXT);
    int id = sceKernelAllocPartitionMemory(2, "bench", PSP_SMEM_Low, BIG + (1 << 20) + (160 << 10), NULL);
    block = id >= 0 ? sceKernelGetBlockHeadAddr(id) : NULL;
    if (!block) {
        pspDebugScreenPrintf("not enough memory\n");
        sceKernelDelayThread(5000000);
        sceKernelExitGame();
    }
    no_float_traps();
    s_text = (char *)block;
    s_big = (uint8_t *)(((uintptr_t)block + (160 << 10) + (1 << 20) - 1) & -(1 << 20));
    sceKernelDcacheWritebackInvalidateAll();
    begin();
    pspDebugScreenInit();
    pspDebugScreenPrintf("%s\n\nmeasures this PSP, about a minute. Nothing to do; please do not switch it off.\n\n", VERSION_TEXT);
    for (run = loops_from_file() || drawings_from_file() ? s_runs : 0; run < s_runs; run++)
        for (i = 0; i < sizeof part / sizeof *part; i++) {
            pspDebugScreenPrintf("%d of %d: %s\n", run + 1, s_runs, part[i].name);
            scePowerTick(0);
            part[i].run();
        }
    out();
    if (size) {
        struct SceKernelLoadExecParam param = { sizeof param, size, next, NULL };
        struct SceKernelLoadExecVSHParam vsh = { .size = sizeof vsh, .args = size, .argp = next, .key = "game" };

        sceKernelDelayThread(300000);
        sceKernelLoadExec(next, &param); /* only an error comes back: then the way of the custom firmware's own menus */
        if (strncmp(next, "ef0:", 4))
            sctrlKernelLoadExecVSHMs2(next, &vsh);
        else
            sctrlKernelLoadExecVSHEf2(next, &vsh);
    }
    pspDebugScreenPrintf("Finished. Any button ends the program.\n");
    for (;;) {
        SceCtrlData pad;

        sceCtrlReadBufferPositive(&pad, 1);
        if (pad.Buttons & 0xffff)
            sceKernelExitGame();
        sceKernelDelayThread(20000);
    }
}
