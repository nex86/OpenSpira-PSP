/* See ulv.h. */
#include "ulv.h"
#include "host.h"
#include <pspkernel.h>
#include <psputils.h>

#define SP_4 0x03A0FFFC             /* -4($sp): nothing else of a thread comes below its stack's end, interrupts have stacks of their own */

static uint32_t *s_effect;          /* 4 words for each pair */

/* what the pair spoils, -1 = this is none */
static int pair(const uint32_t *w)
{
    return w[0] >> 26 == 0x35 && !(w[0] & 2) && w[1] >> 26 == 0x35 && (w[1] & 2) && !((w[0] ^ w[1]) & 0x03FF0001) && (int16_t)(w[0] & 0xFFFC) == (int16_t)(w[1] & 0xFFFC) + 12
        ? (int)(w[0] >> 16 & 31) : -1;
}

/* In the program $f4 to $f19 hold nothing when one of these comes (check_ulv.py): the loops over vertices stay as they are. to = 0: only counts */
static int patch(uint32_t *w, uint32_t words, int all, uint32_t *to)
{
    uint32_t *const end = w + words - 1;
    int n = 0, r;

    for (; w < end; w++) {
        if (*w >> 26 != 0x35 || (r = pair(w)) < 0 || (!all && r >= 4 && r < 20))
            continue;
        if (to) {
            to[0] = w[0];
            to[1] = w[1];
            to[2] = 0x08000000 | ((uint32_t)(w + 2) >> 2 & 0x03FFFFFF);
            to[3] = 0xC4000000 | SP_4 | r << 16;
            w[0] = 0x08000000 | ((uint32_t)to >> 2 & 0x03FFFFFF);
            w[1] = 0xE4000000 | SP_4 | r << 16;
            to += 4;
        }
        n++, w++;
    }
    return n;
}

/* 1 = this PSP has the fault, and nothing is done about it */
static __attribute__((noinline)) int spoiled(void)
{
    static const float numbers[5] __attribute__((aligned(16)));
    uint32_t now;

    __asm__ volatile("mtc1 %1, $f28\n\tnop\n\tmtc1 %2, $f1\n\tnop\n\tulv.q C700, 0(%3)\n\tnop\n\tnop\n\tmfc1 %0, $f28\n\tnop" : "=&r"(now) : "r"(0x3F800000), "r"(0x40490FDB), "r"(numbers + 1) : "$f1", "$f28");
    return now != 0x3F800000;
}

void ulv_init(void)
{
    SceKernelModuleInfo info = { .size = sizeof info };
    SceUID id;
    uint32_t *to;
    int n, before;

    if (!host_small())
        return;
    before = spoiled();
    if (sceKernelQueryModuleInfo(sceKernelGetModuleIdByAddress(ulv_init), &info) < 0)
        host_fatal("ulv.q: the program's place is not known");
    n = patch((uint32_t *)info.text_addr, info.text_size / 4, 0, 0);
    id = sceKernelAllocPartitionMemory(PSP_MEMORY_PARTITION_USER, "ulv.q", PSP_SMEM_Low, (n + ULV_EFFECT) * 16, NULL);
    if (id < 0)
        host_fatal("no memory: ulv.q, %d KB", (n + ULV_EFFECT) / 64);
    to = sceKernelGetBlockHeadAddr(id);
    s_effect = to + n * 4;
    patch((uint32_t *)info.text_addr, info.text_size / 4, 0, to);
    sceKernelDcacheWritebackAll();
    sceKernelIcacheInvalidateAll();
    host_log("ulv.q: %d places go another way (%d KB), $f28 was spoiled: %s before, %s now\n", n, (n + ULV_EFFECT) / 64, before ? "yes" : "no", spoiled() ? "yes" : "no");
}

void ulv_effect(uint32_t *code, uint32_t bytes)
{
    if (!host_small())
        return;
    if (patch(code, bytes / 4, 1, 0) > ULV_EFFECT)
        host_fatal("ulv.q: a battle effect has more than %d", ULV_EFFECT);
    sceKernelDcacheWritebackRange(s_effect, patch(code, bytes / 4, 1, s_effect) * 16);
}
