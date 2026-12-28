/* Single accesses that the PS2 allows and the PSP does not. The first kind: the PS2 lets its programs read and write near address 0, where its kernel lies, and the game does it here and there with pointers that are 0.
 * The PSP has nothing there and stops the program. crash_step() does what is left of such an instruction: a load gives 0, a store does nothing.
 *   The second kind: addresses with bit 31, which is the scratchpad's mark for the PS2's DMA, and addresses that are no multiple of the access's
 * size. Neither should be in the program any more; an emulator does not notice them. They are done at the right place, slowly, and src/crash.c writes down where they are. */
#include "crash.h"

#define KERNEL_END 0x100000 /* of the PS2 */

static uint32_t s_run[4] __attribute__((aligned(64)));
static const uint32_t s_zero[8] __attribute__((aligned(16)));
static uint8_t s_quad[16] __attribute__((aligned(16)));

/* the address after the branch at r->epc, whose second instruction made the fault; 0 = not known */
static uint32_t after_branch(CrashRegs *r, uint32_t code)
{
    uint32_t at = r->epc, s = r->r[code >> 21 & 31], t = r->r[code >> 16 & 31];
    int taken;

    switch (code >> 26) {
    case 0: /* jr, jalr */
        if ((code & 63) == 9)
            r->r[code >> 11 & 31] = at + 8;
        return (code & 62) == 8 ? s : 0;
    case 1:
        if (code & 0x100000)
            r->r[31] = at + 8;
        taken = code & 0x10000 ? (int32_t)s >= 0 : (int32_t)s < 0;
        break;
    case 3:
        r->r[31] = at + 8;
        /* fallthrough */
    case 2: return ((at + 4) & 0xF0000000) | (code & 0x3FFFFFF) << 2;
    case 4: case 20: taken = s == t; break;
    case 5: case 21: taken = s != t; break;
    case 6: case 22: taken = (int32_t)s <= 0; break;
    case 7: case 23: taken = (int32_t)s > 0; break;
    case 17: /* bc1f, bc1t */
        if ((code >> 21 & 31) != 8)
            return 0;
        taken = (r->fcr31 >> 23 & 1) == (code >> 16 & 1);
        break;
    default: return 0;
    }
    return taken ? at + 4 + (int16_t)code * 4 : at + 8;
}

/* the access of a vector register at another address: the instruction itself */
static void vector(uint32_t code, const void *place)
{
    s_run[0] = (code & 0xFC1F0003) | 4 << 21; /* 0(a0) */
    s_run[1] = 0x03E00008;                    /* jr ra */
    s_run[2] = 0;
    __asm__ volatile("cache 0x1b, 0(%0)\n sync\n cache 0x08, 0(%0)\n sync" : : "r"(s_run) : "memory");
    ((void (*)(const void *))s_run)(place);
}

static uint32_t get(const uint8_t *p, int size)
{
    uint32_t v = 0;
    int i;

    for (i = 0; i < size; i++)
        v |= (uint32_t)p[i] << i * 8;
    return v;
}

static void put(uint8_t *p, uint32_t v, int size)
{
    int i;

    for (i = 0; i < size; i++)
        p[i] = v >> i * 8;
}

/* the program's memory or the VRAM, whatever the upper bits say */
static int is_place(uint32_t address)
{
    uint32_t a = address & 0x3FFFFFFF;

    return (a >= 0x08800000 && a < 0x0C000000) || (a >= 0x04000000 && a < 0x04200000);
}

/* with the memory at address, without bit 31 */
static void move(CrashRegs *r, uint32_t code, uint32_t address)
{
    uint32_t a = address & 0x7FFFFFFF, *t = &r->r[code >> 16 & 31];
    uint8_t *p = (uint8_t *)a;
    int i, n = a & 3;

    switch (code >> 26) {
    case 0x20: *t = (int8_t)*p; break;
    case 0x21: *t = (int16_t)get(p, 2); break;
    case 0x22: *t = (*t & ((1u << (24 - n * 8)) - 1)) | get(p - n, n + 1) << (24 - n * 8); break; /* lwl */
    case 0x23: *t = get(p, 4); break;
    case 0x24: *t = *p; break;
    case 0x25: *t = get(p, 2); break;
    case 0x26: *t = (n ? *t & ~(0xFFFFFFFFu >> n * 8) : 0) | get(p, 4 - n); break; /* lwr */
    case 0x28: *p = *t; break;
    case 0x29: put(p, *t, 2); break;
    case 0x2A: put(p - n, *t >> (24 - n * 8), n + 1); break; /* swl */
    case 0x2B: put(p, *t, 4); break;
    case 0x2E: put(p, *t, 4 - n); break; /* swr */
    case 0x31: r->f[code >> 16 & 31] = get(p, 4); break;
    case 0x39: put(p, r->f[code >> 16 & 31], 4); break;
    case 0x35: case 0x3D: vector(code, p); break; /* lvl.q, lvr.q, svl.q, svr.q: any multiple of 4 */
    case 0x32: case 0x36:
        for (i = 0; i < 16; i++)
            s_quad[i] = i < (code >> 26 == 0x32 ? 4 : 16) ? p[i] : 0;
        vector(code, s_quad);
        break;
    case 0x3A: case 0x3E:
        vector(code, s_quad);
        for (i = 0; i < (code >> 26 == 0x3A ? 4 : 16); i++)
            p[i] = s_quad[i];
        break;
    }
}

/* 1 = the instruction at r->epc was an access near address 0, 2 = one of the second kind; r is as after it */
int crash_step(CrashRegs *r, uint32_t *address)
{
    uint32_t kind = r->cause >> 2 & 31, slot = r->cause >> 31, at = r->epc, code, op, next;
    int low;

    if (kind < 2 || kind > 7 || kind == 6 || at & 3 || (at & 0x7FFFFFFF) < 0x08000000 || (at & 0x7FFFFFFF) >= 0x0C000000)
        return 0; /* a load or store, and an address that has code */
    code = ((uint32_t *)at)[slot];
    op = code >> 26;
    *address = r->r[code >> 21 & 31] + (int16_t)(op >= 0x32 && op != 0x39 ? code & 0xFFFC : code);
    low = *address < KERNEL_END;
    if (!low && (!is_place(*address) || (!(*address >> 31) && kind != 4 && kind != 5)))
        return 0;
    if (op < 0x20 || op == 0x27 || op == 0x2C || op == 0x2D || op == 0x2F || op == 0x30 || op == 0x33 || op == 0x34
        || op == 0x37 || op == 0x38 || op == 0x3B || op == 0x3C || op == 0x3F)
        return 0;
    next = slot ? after_branch(r, *(uint32_t *)at) : at + 4;
    if (!next)
        return 0;
    if (!low)
        move(r, code, *address);
    else if (op < 0x28)
        r->r[code >> 16 & 31] = 0;
    else if (op == 0x31)
        r->f[code >> 16 & 31] = 0;
    else if (op == 0x32 || op == 0x35 || op == 0x36)
        vector(code, (const char *)s_zero + (*address & 15));
    r->r[0] = 0;
    r->epc = next;
    return low ? 1 : 2;
}
