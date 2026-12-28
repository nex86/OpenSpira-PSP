/* crash/step.c against instructions that are made here: what is left of a register set after an access near address 0, and accesses with
 * bit 31 or at odd addresses. make crash-test */
#include "../crash/crash.h"
#include <pspdebug.h>
#include <pspkernel.h>
#include <stdio.h>
#include <string.h>

PSP_MODULE_INFO("CrashTest", PSP_MODULE_USER, 0, 1);
PSP_MAIN_THREAD_ATTR(PSP_THREAD_ATTR_USER | PSP_THREAD_ATTR_VFPU);

static uint32_t s_code[4] __attribute__((aligned(64)));
static CrashRegs s_r;
static int s_bad, s_count;

static void check(const char *name, int ok)
{
    char line[100];

    s_count++;
    s_bad += !ok;
    if (!ok) {
        sceIoWrite(1, line, snprintf(line, sizeof line, "crash-test: %s WRONG, epc +%x\n", name, (unsigned)(s_r.epc - (uint32_t)s_code)));
    }
}

/* the fault is in the first word, or in the second one behind a branch */
static int step(uint32_t first, uint32_t second, int slot, int kind)
{
    uint32_t address;
    int i;

    s_code[0] = first;
    s_code[1] = second;
    for (i = 0; i < 32; i++) {
        s_r.r[i] = 0x1000 + i;
        s_r.f[i] = 0x3F800000 + i;
    }
    s_r.r[0] = s_r.r[4] = 0;
    s_r.r[5] = 0x09000000;
    s_r.r[6] = -1;
    s_r.fcr31 = 0;
    s_r.epc = (uint32_t)s_code;
    s_r.cause = (uint32_t)slot << 31 | kind << 2;
    return crash_step(&s_r, &address);
}

/* one that s_code has already; r[7] is its base */
static int step2(int kind)
{
    uint32_t address, base = s_r.r[7];
    int i;

    for (i = 0; i < 32; i++) {
        s_r.r[i] = i ? 0x1000 + i : 0;
        s_r.f[i] = 0x3F800000 + i;
    }
    s_r.r[7] = base;
    s_r.epc = (uint32_t)s_code;
    s_r.cause = kind << 2;
    return crash_step(&s_r, &address);
}

static int step3(void)
{
    uint32_t address;

    s_r.epc = (uint32_t)s_code;
    s_r.cause = 1u << 31 | 5 << 2;
    return crash_step(&s_r, &address);
}

#define AT(n) (s_r.epc == (uint32_t)s_code + (n))
#define I(op, s, t, imm) ((uint32_t)(op) << 26 | (s) << 21 | (t) << 16 | ((imm) & 0xFFFF))

int main(void)
{
    float q[4] __attribute__((aligned(16))) = { 1, 2, 3, 4 };
    char line[100];
    int op, vector_load;

    check("lw", step(I(0x23, 4, 8, 0x10), 0, 0, 7) == 1 && AT(4) && s_r.r[8] == 0 && s_r.r[9] == 0x1009);
    check("lbu", step(I(0x24, 4, 9, 3), 0, 0, 7) == 1 && AT(4) && s_r.r[9] == 0);
    check("lw to zero", step(I(0x23, 4, 0, 0), 0, 0, 7) == 1 && s_r.r[0] == 0);
    check("lwc1", step(I(0x31, 4, 12, 8), 0, 0, 7) == 1 && s_r.f[12] == 0 && s_r.f[13] == 0x3F80000D);
    check("sw", step(I(0x2B, 4, 8, 0), 0, 0, 7) == 1 && AT(4) && s_r.r[8] == 0x1008);
    check("swc1", step(I(0x39, 4, 8, 0), 0, 0, 7) == 1 && AT(4));
    check("lw elsewhere", step(I(0x23, 5, 8, 0), 0, 0, 7) == 0 && AT(0));
    check("lw below 0", step(I(0x23, 4, 8, -4), 0, 0, 7) == 0);
    check("add", step(0x00851020, 0, 0, 7) == 0);
    check("break", step(I(0x23, 4, 8, 0), 0, 0, 9) == 0);
    check("cache", step(I(0x2F, 4, 0x1B, 0), 0, 0, 7) == 0);
    check("beq taken", step(I(4, 0, 0, 0x20), I(0x23, 4, 8, 0), 1, 7) == 1 && AT(4 + 0x80) && s_r.r[8] == 0);
    check("beq not", step(I(4, 5, 0, 0x20), I(0x23, 4, 8, 0), 1, 7) == 1 && AT(8));
    check("bne back", step(I(5, 5, 0, -3), I(0x23, 4, 8, 0), 1, 7) == 1 && AT(-8));
    check("blez", step(I(6, 6, 0, 4), I(0x23, 4, 8, 0), 1, 7) == 1 && AT(20));
    check("bgtz not", step(I(7, 6, 0, 4), I(0x23, 4, 8, 0), 1, 7) == 1 && AT(8));
    check("bltz", step(I(1, 6, 0, 4), I(0x23, 4, 8, 0), 1, 7) == 1 && AT(20));
    check("bgezal not", step(I(1, 6, 17, 4), I(0x23, 4, 8, 0), 1, 7) == 1 && AT(8) && s_r.r[31] == (uint32_t)s_code + 8);
    check("jr", step(5 << 21 | 8, I(0x23, 4, 8, 0), 1, 7) == 1 && s_r.epc == 0x09000000);
    check("jalr", step(5 << 21 | 31 << 11 | 9, I(0x23, 4, 4, 0), 1, 7) == 1 && s_r.epc == 0x09000000 && s_r.r[31] == (uint32_t)s_code + 8);
    check("jal", step(3 << 26 | 0x09000100 >> 2, I(0x23, 4, 4, 0), 1, 7) == 1 && s_r.epc == 0x09000100 && s_r.r[31] == (uint32_t)s_code + 8);
    check("bc1t not", step(I(17, 8, 1, 4), I(0x23, 4, 4, 0), 1, 7) == 1 && AT(8));
    check("bc1f", step(I(17, 8, 0, 4), I(0x23, 4, 4, 0), 1, 7) == 1 && AT(20));
    __asm__ volatile("lv.q C730, %0" : : "m"(q));
    __asm__ volatile("lv.q C720, %0" : : "m"(q));
    __asm__ volatile(".set push\n .set noreorder\n .set noat\n bal 1f\n lui $1, 0\n lv.q C730, 0x20($4)\n1: lw %0, 0($31)\n .set pop" : "=r"(op) : : "$1", "$31");
    vector_load = op;
    check("lv.q", step(op, 0, 0, 7) == 1 && AT(4));
    __asm__ volatile("sv.q C730, %0" : "=m"(q));
    check("lv.q value", q[0] == 0 && q[1] == 0 && q[2] == 0 && q[3] == 0);
    __asm__ volatile("sv.q C720, %0" : "=m"(q));
    check("lv.q others", q[0] == 1 && q[1] == 2 && q[2] == 3 && q[3] == 4);
    __asm__ volatile(".set push\n .set noreorder\n .set noat\n bal 1f\n lui $1, 0\n lv.s S722, 0x24($4)\n1: lw %0, 0($31)\n .set pop" : "=r"(op) : : "$1", "$31");
    check("lv.s", step(op, 0, 0, 7) == 1 && AT(4));
    __asm__ volatile("sv.q C720, %0" : "=m"(q));
    check("lv.s value", q[0] == 1 && q[1] == 2 && q[2] == 0 && q[3] == 4);
    {
        static uint8_t m[48] __attribute__((aligned(16)));
        uint32_t base = (uint32_t)m, i;
        float v[4] __attribute__((aligned(16))), *f = (float *)m;

#define WITH(op, t, at, k) (s_code[0] = I(op, 7, t, (at)), s_r.r[7] = base | 0x80000000, step2(k))
        for (i = 0; i < 48; i++)
            m[i] = 0x81 + i;
        check("31 lw", WITH(0x23, 8, 4, 5) == 2 && AT(4) && s_r.r[8] == 0x88878685);
        check("31 lb", WITH(0x20, 8, 5, 5) == 2 && s_r.r[8] == 0xFFFFFF86);
        check("31 lbu", WITH(0x24, 8, 5, 5) == 2 && s_r.r[8] == 0x86);
        check("31 lh", WITH(0x21, 8, 6, 5) == 2 && s_r.r[8] == 0xFFFF8887);
        check("31 lhu", WITH(0x25, 8, 6, 5) == 2 && s_r.r[8] == 0x8887);
        check("31 lwc1", WITH(0x31, 8, 4, 5) == 2 && s_r.f[8] == 0x88878685);
        check("31 sw", WITH(0x2B, 8, 0, 5) == 2 && AT(4) && *(uint32_t *)m == 0x1008);
        check("31 sh", WITH(0x29, 9, 2, 5) == 2 && *(uint32_t *)m == 0x10091008);
        check("31 sb", WITH(0x28, 10, 3, 5) == 2 && *(uint32_t *)m == 0x0A091008);
        check("31 swc1", WITH(0x39, 1, 0, 5) == 2 && *(uint32_t *)m == 0x3F800001);
        for (i = 0; i < 4; i++) { /* as the CPU itself does it */
            uint32_t a, b;

            memcpy(&a, "\x11\x22\x33\x44", 4);
            b = a;
            __asm__ volatile(".set push\n .set noreorder\n .set noat\n lwl %0, 0(%2)\n lwr %1, 0(%2)\n .set pop" : "+r"(a), "+r"(b) : "r"(m + 8 + i));
            WITH(0x22, 8, 8 + i, 5);
            check("31 lwl", ((s_r.r[8] ^ a) >> (24 - i * 8)) == 0 && (i == 3 || !((s_r.r[8] ^ 0x1008) << (8 + i * 8))));
            WITH(0x26, 8, 8 + i, 5);
            check("31 lwr", !((s_r.r[8] ^ b) << i * 8) && (!i || !((s_r.r[8] ^ 0x1008) >> (32 - i * 8))));
            memset(m + 16, 0x55, 16);
            __asm__ volatile(".set push\n .set noreorder\n .set noat\n swl %0, 0(%1)\n .set pop" : : "r"(0x1008), "r"(m + 16 + i) : "memory");
            WITH(0x2A, 8, 24 + i, 5);
            check("31 swl", !memcmp(m + 16, m + 24, 8));
            memset(m + 16, 0x55, 16);
            __asm__ volatile(".set push\n .set noreorder\n .set noat\n swr %0, 0(%1)\n .set pop" : : "r"(0x1008), "r"(m + 16 + i) : "memory");
            WITH(0x2E, 8, 24 + i, 5);
            check("31 swr", !memcmp(m + 16, m + 24, 8));
        }
        check("odd lw", (s_code[0] = I(0x23, 7, 8, 9), s_r.r[7] = base, step2(4)) == 2 && s_r.r[8] == 0x8D8C8B8A);
        check("odd address, other fault", (s_code[0] = I(0x23, 7, 8, 8), s_r.r[7] = base, step2(7)) == 0 && AT(0));
        check("31 elsewhere", (s_code[0] = I(0x23, 7, 8, 8), s_r.r[7] = 0x88000000, step2(5)) == 0 && AT(0));
        check("31 behind jal", (s_code[0] = 3u << 26 | 0x09000100 >> 2, s_code[1] = I(0x2B, 7, 31, 0), s_r.r[7] = base | 0x80000000, step3()) == 2
              && s_r.epc == 0x09000100 && *(uint32_t *)m == (uint32_t)s_code + 8);
        for (i = 0; i < 12; i++)
            f[i] = i + 1;
        s_r.r[7] = base | 0x80000000;
        s_code[0] = (vector_load & ~(31u << 21 | 0xFFFC)) | 7 << 21 | 16;
        check("31 lv.q", step2(5) == 2);
        __asm__ volatile("sv.q C730, %0" : "=m"(v));
        check("31 lv.q value", v[0] == 5 && v[1] == 6 && v[2] == 7 && v[3] == 8);
        s_r.r[7] = base;
        s_code[0] = (vector_load & ~(31u << 21 | 0xFFFC)) | 7 << 21 | 4;
        check("odd lv.q", step2(4) == 2);
        __asm__ volatile("sv.q C730, %0" : "=m"(v));
        check("odd lv.q value", v[0] == 2 && v[1] == 3 && v[2] == 4 && v[3] == 5);
        s_code[0] = (vector_load & ~(63u << 26 | 31u << 21 | 0xFFFC)) | 0x3Eu << 26 | 7 << 21 | 24; /* sv.q */
        check("odd sv.q", step2(4) == 2 && f[5] == 6 && f[6] == 2 && f[7] == 3 && f[8] == 4 && f[9] == 5 && f[10] == 11);
    }
    pspDebugScreenInit();
    snprintf(line, sizeof line, "crash-test: %d checks, %d wrong\n", s_count, s_bad);
    pspDebugScreenPrintf("%s", line);
    sceIoWrite(1, line, strlen(line));
    sceKernelSleepThread();
    return 0;
}
