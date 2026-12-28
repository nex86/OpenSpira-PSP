/* Compares the port's vector helpers on the PSP's vector unit (game/vfpu) with the plain C that the decomp has for the same names.
 * Built three times: PLAIN with the decomp's headers as they are, VFPU with the port's definitions in them, and without both the program
 * that calls the two. The calls are in vu0_cases.h. Runs on a PSP and in PPSSPP, prints "vfpu: all right" or "vfpu: FAILED".
 *
 * Numbers: small and large random ones, and ones among which are 0, -0, 1e12 and the limits of the helpers. What counts as equal comes from
 * the plain C itself: it runs again on inputs that differ in the last bits and in the signs of zeros, and the vector unit's result has to
 * lie within some times what that changes.
 * The largest number of a float and denormals are among the inputs of further rounds. There the plain C has other results than the PS2
 * (infinities where that has the largest number, see include/vu0_math.h; denormals, which are 0 for both vector units, though only for some
 * of PPSSPP's instructions). Of these rounds only the numbers are counted where the vector unit gives an infinity or no number and plain C
 * does not. */
#if defined PLAIN || defined VFPU
#ifdef PLAIN
#define SIDE(name) plain_##name
#else
#define SIDE(name) vfpu_##name
#endif
#define vu0_regs SIDE(regs)
#define vu0_data_mem SIDE(data_mem)
#define g_SgVtexTable SIDE(positions)
#define g_OpFogParam SIDE(fog)
#define g_OpFogParamScale SIDE(fog_scale)
#include "common.h"
#include "vu0.h"
#include "vu0_cases_types.h"
Vu0Regs vu0_regs = VU0_REGS_INIT;
Vu0Vec vu0_data_mem[256];
sptr g_SgVtexTable;
OpFogParam g_OpFogParam;
u8 g_OpFogParamScale[16] __attribute__((aligned(16)));
#ifdef VFPU
#include "gfx_face.h"
unsigned int gfx_buckets[(GFX_BUCKETS + 31) / 32], gfx_table;
#define TABLE(p) gfx_table = (unsigned int)(p)
#else
#define TABLE(p)
#endif
#define I(k) (in + (k))
#define O(k) (o + (k))
#define F(k) (in[(k) / 4].f[(k) % 4])
#define VF_(k) (vu0_regs.vf + (k))
#define OF(k) (o[(k) / 4].f[(k) % 4])
/* m = a matrix to the screen, p = n points of which most lie on it, never one on the way back to the one before */
static float small(float f) /* -4..4 */
{
    f = f > 1e6f ? 0.5f : f < -1e6f ? -0.5f : f > 1000.0f || f < -1000.0f ? f * 4e-6f : f;
    return f - (float)((int)(f * 0.25f) * 4);
}
static void screen(Vu0Vec *m, Vu0Vec *p, int n, const Vu0Vec *in)
{
    int i, k;

    for (i = 0; i < 16; i++) {
        m[i / 4].f[i % 4] = (i % 5 ? 10.0f : 900.0f) + small(in[i / 4].f[i % 4]);
    }
    m[0].f[3] = m[1].f[3] = 0.02f;
    m[2] = vu0m_vec(2048.0f * 0.3f, 2048.0f * 0.3f, 20.0f, 0.3f);
    m[3] = vu0m_vec(2048.0f * 4.0f, 2048.0f * 4.0f, 1000.0f, 4.0f);
    for (i = 0; i < n; i++) {
        for (k = 0; k < 3; k++) {
            p[i].f[k] = small(in[4 + i].f[k]) * 3.0f;
        }
        p[i].f[0] += i * i * 0.013f;
        p[i].f[3] = 1.0f;
    }
}
/* n integers of s as floats at number k of the output */
#define INTS(k, s, n) do { int _n; for (_n = 0; _n < (n); _n++) OF((k) + _n) = (float)((const s32 *)(s))[_n]; } while (0)
#define WHOLE CASE
#define CASE(name, n, ...) static void t_##name(Vu0Vec *o, const Vu0Vec *in, const u32 *bits) { __VA_ARGS__ }
#include "vu0_cases.h"
#undef CASE
#undef WHOLE
#define CASE(name, n, ...) { #name, t_##name, n, 0 },
#define WHOLE(name, n, ...) { #name, t_##name, n, 1 }, /* whole numbers (screen, colours), which may be one step apart */
const struct { const char *name; void (*run)(Vu0Vec *, const Vu0Vec *, const u32 *); int numbers, step; } SIDE(cases)[] = {
#include "vu0_cases.h"
    { 0, 0, 0, 0 },
};
#else
typedef union { float f[4]; unsigned int u[4]; } Quad;
typedef struct { const char *name; void (*run)(Quad *, const Quad *, const unsigned int *); int numbers, step; } Case;
extern const Case plain_cases[], vfpu_cases[];

/* vfpu_main.c */
unsigned int test_now(void);
void test_say(const char *text);
int test_print(char *text, int size, const char *name, int good, double worst, int at, int plain, int vfpu);
int snprintf(char *, unsigned int, const char *, ...);
void *memcpy(void *, const void *, unsigned int);

#ifndef MORE
#define MORE 12
#endif
#define ROUNDS 294
#define INPUTS 64
#define OUTPUTS 128
static Quad in[INPUTS] __attribute__((aligned(16))), near[INPUTS] __attribute__((aligned(16)));
static Quad plain[OUTPUTS] __attribute__((aligned(16))), other[OUTPUTS] __attribute__((aligned(16))), vfpu[OUTPUTS] __attribute__((aligned(16)));
static unsigned int bits[64] __attribute__((aligned(16)));
static unsigned int seed = 1;

static unsigned int random_bits(void) { return seed = seed * 1103515245 + 12345, seed >> 8 ^ seed << 16; }
static float random_number(float s) { return ((random_bits() & 0xFFFF) / 32768.0f - 1.0f) * s; }
static float size_of(float f) { return f < 0 ? -f : f; }
static int usable(float f) { return size_of(f) < 1e37f && !(size_of(f) > 1.84467e19f && size_of(f) < 1.84468e19f); } /* false for what is not a number and for the
                                                                                                                     * root of the largest one, which stands for more */

/* Up to 1e9: the square of a product of two such numbers still is a number. Beyond that the VU has its largest one and the VFPU infinity. */
static float edge(int more)
{
    static const float e[] = { 0.0f, -0.0f, 1.0f, -1.0f, 1e-9f, 1e9f, -1e9f, 255.0f, 256.0f, 255.999f, 0.5f, 4096.0f, 2048.0f,
                               2147483648.0f, -2147483648.0f, 128.0f, 0.9999999f };
    static const float h[] = { 3.40282347e+38f, -3.40282347e+38f, 1e-40f, 1.17549435e-38f };

    if (more && (random_bits() >> 5) % 3 == 0) {
        return h[random_bits() >> 6 & 3];
    }
    return e[(random_bits() >> 4) % (sizeof e / sizeof e[0])];
}

static void clear(Quad *q, int numbers)
{
    int i;

    for (i = 0; i < numbers; i++) {
        q[i / 4].f[i % 4] = 12345.0f;
    }
}

int vfpu_test(void)
{
    int c, r, i, k, bad = 0;
    char s[160];

    for (c = 0; plain_cases[c].name; c++) {
        const Case *p = &plain_cases[c], *q = &vfpu_cases[c];
        int wrong = 0, at = -1, beyond = 0, infinite = 0, edges = 0;
        float worst = 0;
        unsigned int t0, t1, t2;

        for (seed = 1, i = 0; p->name[i]; i++) { /* the same numbers, whatever comes before */
            seed = seed * 31 + p->name[i];
        }
        for (r = 0; r < ROUNDS; r++) {
            static float spread[OUTPUTS * 4];
            int kind = r % 7, before;

            for (i = 0; i < INPUTS * 4; i++) {
                float f = random_number(kind == 0 ? 1000.0f : kind == 1 ? 1e6f : 2.0f);

                in[i / 4].f[i % 4] = kind == 5 || (kind >= 4 && (random_bits() >> 5) % 6 == 0) ? edge(kind == 6) : f;
            }
            for (i = 0; i < 64; i++) {
                bits[i] = random_bits();
            }
            clear(plain, p->numbers);
            clear(vfpu, p->numbers);
            p->run(plain, in, bits);
            q->run(vfpu, in, bits);
            for (i = 0; i < p->numbers; i++) {
                spread[i] = 0;
            }
            for (k = 0; k < 10; k++) {
                for (i = 0; i < INPUTS * 4; i++) {
                    float f = in[i / 4].f[i % 4];

                    near[i / 4].f[i % 4] = f == 0.0f ? (random_bits() & 256 ? 0.0f : -0.0f) : f * (1.0f - (random_bits() >> 6 & 7) * 5.9604645e-8f);
                }
                clear(other, p->numbers);
                p->run(other, near, bits);
                for (i = 0; i < p->numbers; i++) {
                    float d = size_of(other[i / 4].f[i % 4] - plain[i / 4].f[i % 4]);

                    spread[i] = d <= spread[i] ? spread[i] : d;
                }
            }
            for (i = 0, before = wrong; i < p->numbers; i++) {
                float a = plain[i / 4].f[i % 4], b = vfpu[i / 4].f[i % 4], d, allowed;

                if (kind == 6) {
                    infinite += size_of(a) <= 3.40282347e+38f && !(size_of(b) <= 3.40282347e+38f);
                    continue;
                }
                if (!usable(a) || !usable(spread[i]) || (spread[i] >= 1 && spread[i] > size_of(a) * 0.1f)) { /* too large, or a difference of nearly equal ones */
                    beyond++;
                    continue;
                }
                allowed = spread[i] * 8 + size_of(a) * 4e-6f + 1e-30f + p->step * 1.001f;
                d = size_of(a - b) / allowed;
                if (!(d <= worst)) {
                    worst = d;
                    at = i;
                }
                if (!(d <= 1) && wrong++ < 1 + MORE) {
                    snprintf(s, sizeof s, "vfpu: %s round %d number %d: plain %.9g, vector unit %.9g, allowed %.3g\n", p->name, r, i, a, b, allowed);
                    test_say(s);
                }
            }
            if (kind == 5 && wrong > before && !edges++) { /* all of its numbers are on an edge: in one such round everything may be lost in a difference */
                wrong = before;
            }
        }
        t0 = test_now();
        for (r = 0; r < ROUNDS; r++) {
            p->run(plain, in, bits);
        }
        t1 = test_now();
        for (r = 0; r < ROUNDS; r++) {
            q->run(vfpu, in, bits);
        }
        t2 = test_now();
        test_print(s, sizeof s, p->name, !wrong, worst, at, t1 - t0, t2 - t1);
        test_say(s);
        if (wrong || infinite || beyond > ROUNDS * p->numbers / 2) {
            snprintf(s, sizeof s, "vfpu:   %s: %d numbers wrong, %d of %d not known; with the largest number %d infinite\n", p->name, wrong, beyond, ROUNDS * p->numbers, infinite);
            test_say(s);
        }
        bad += wrong != 0;
    }
    snprintf(s, sizeof s, "vfpu: %d helpers compared, %d wrong\n", c, bad);
    test_say(s);
    return bad;
}
#endif
