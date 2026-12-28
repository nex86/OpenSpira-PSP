/* The core of the game's vector helpers (decomp include/vu0_math.h) on the PSP's VFPU. Every definition takes the place of the one
 * of the same name; tools/prepare_decomp.py does that and refuses names that are not there, unless a comment "new" is before them.
 * tests/vu0_test.c compares each with the plain C of the decomp.
 *
 * Functions on addresses run on the VFPU. Those on values that need one instruction for each number stay with the FPU, where the
 * compiler keeps the numbers in registers: a way through memory to the VFPU and back would be longer. */

/* new */
#include "vfpu.h"
/* new */
#define VU0M_FAST static inline __attribute__((always_inline))
/* new */
#define VU0M_LANES(x) do { { enum { i = 0 }; if (n > 0) x; } { enum { i = 1 }; if (n > 1) x; } { enum { i = 2 }; if (n > 2) x; } { enum { i = 3 }; if (n > 3) x; } } while (0)
/* new: one instruction on the first n numbers */
#define VU0M_ON(n, op, regs) do { if ((n) == 4) VF(op ".q " regs); else if ((n) == 3) VF(op ".t " regs); else if ((n) == 2) VF(op ".p " regs); else __builtin_trap(); } while (0)

VU0M_FAST Vu0Vec vu0m_load(const void *p)
{
    const float *f = (const float *)p;
    Vu0Vec v;

    v.f[0] = f[0];
    v.f[1] = f[1];
    v.f[2] = f[2];
    v.f[3] = f[3];
    return v;
}

VU0M_FAST void vu0m_store(void *p, Vu0Vec v)
{
    float *f = (float *)p;

    f[0] = v.f[0];
    f[1] = v.f[1];
    f[2] = v.f[2];
    f[3] = v.f[3];
}

/* in S700 and S701 */
VU0M_FAST float vu0m_div(float a, float b)
{
    if (__builtin_constant_p(a) && a == 1.0f) {
        VF_IN("S700", b);
        VF_INV("S700", "S700");
        return VF_OUT("S700");
    }
    if (b == 0.0f) {
        return (vu0m_bits(a) ^ vu0m_bits(b)) < 0 ? -VU0_FLT_MAX : VU0_FLT_MAX;
    }
    VF_IN("S700", a);
    VF_IN("S701", b);
    VF("vdiv.s S700, S700, S701");
    return VF_OUT("S700");
}

static inline float vu0m_clamp(float x)
{
    s32 i = vu0m_bits(x);

    if (__builtin_expect((i & 0x7FFFFFFF) == 0x7F800000, 0)) {
        return i < 0 ? -VU0_FLT_MAX : VU0_FLT_MAX;
    }
    return x;
}

VU0M_FAST float vu0m_sqrt(float x)
{
    VF_IN("S700", x);
    VF("vsqrt.s S700, S700[|x|]");
    return VF_OUT("S700");
}

VU0M_FAST s32 vu0m_ftoi(float f)
{
    VF_IN("S700", f);
    VF("vf2iz.s S700, S700, 0");
    return VF_OUTI("S700");
}

VU0M_FAST Vu0Vec vu0m_addv(Vu0Vec a, Vu0Vec b, int n)
{
    VU0M_LANES(a.f[i] += b.f[i]);
    return a;
}

VU0M_FAST Vu0Vec vu0m_subv(Vu0Vec a, Vu0Vec b, int n)
{
    VU0M_LANES(a.f[i] -= b.f[i]);
    return a;
}

VU0M_FAST Vu0Vec vu0m_mulv(Vu0Vec a, Vu0Vec b, int n)
{
    VU0M_LANES(a.f[i] *= b.f[i]);
    return a;
}

VU0M_FAST Vu0Vec vu0m_scalev(Vu0Vec a, float s, int n)
{
    VU0M_LANES(a.f[i] = vu0m_clamp(a.f[i] * s));
    return a;
}

VU0M_FAST float vu0m_dot3v(Vu0Vec a, Vu0Vec b)
{
    return (a.f[0] * b.f[0] + a.f[1] * b.f[1]) + a.f[2] * b.f[2];
}

VU0M_FAST float vu0m_len3v(Vu0Vec a)
{
    return vu0m_sqrt(vu0m_dot3v(a, a));
}

static inline Vu0Vec vu0m_xform(const Vu0Vec *row, float x, float y, float z, float w)
{
    Vu0Vec r;

    VF_LM("6", row);
    __asm__ volatile("mtv %0, S700\n\tmtv %1, S701\n\tmtv %2, S702\n\tmtv %3, S703\n\tvtfm4.q C710, E600, C700" : : "r"(x), "r"(y), "r"(z), "r"(w));
    VF_SQ("C710", &r);
    return r;
}

VU0M_FAST Vu0Vec vu0m_ftoiv(Vu0Vec a, int frac, int n)
{
    VF_LQ("C700", &a);
    if (n == 4) {
        __asm__ volatile("vf2iz.q C700, C700, %0" : : "i"(frac));
    } else if (n == 3) {
        __asm__ volatile("vf2iz.t C700, C700, %0" : : "i"(frac));
    } else {
        __asm__ volatile("vf2iz.p C700, C700, %0" : : "i"(frac));
    }
    VF_SQ("C700", &a);
    return a;
}

VU0M_FAST Vu0Vec vu0m_itofv(Vu0Vec a, int frac, int n)
{
    VF_LQ("C700", &a);
    if (n == 4) {
        __asm__ volatile("vi2f.q C700, C700, %0" : : "i"(frac));
    } else {
        __asm__ volatile("vi2f.t C700, C700, %0" : : "i"(frac));
    }
    VF_SQ("C700", &a);
    return a;
}

VU0M_FAST Vu0Vec vu0m_crossv(Vu0Vec a, Vu0Vec b)
{
    return vu0m_vec(a.f[1] * b.f[2] - b.f[1] * a.f[2], a.f[2] * b.f[0] - b.f[2] * a.f[0],
                    a.f[0] * b.f[1] - b.f[0] * a.f[1], 0.0f);
}

VU0M_FAST void vu0m_load4(Vu0Vec *row, const void *m)
{
    VF_LM("6", m);
    VF_SM("6", row);
}

VU0M_FAST void vu0m_copy(void *d, const void *a)
{
    VF_LQ("C700", a);
    VF_SQ("C700", d);
}

VU0M_FAST void vu0m_zero(void *d, u32 size)
{
    if (__builtin_constant_p(size) && size <= 64 && !(size & 15)) {
        Vu0Vec *v = (Vu0Vec *)d;

        VF("vzero.q C700");
        VF_SQ("C700", v);
        if (size > 16) {
            VF_SQ("C700", v + 1);
        }
        if (size > 32) {
            VF_SQ("C700", v + 2);
        }
        if (size > 48) {
            VF_SQ("C700", v + 3);
        }
    } else {
        __builtin_memset(d, 0, size);
    }
}

VU0M_FAST void vu0m_unit_w(void *d)
{
    VF("vidt.q C730");
    VF_SQ("C730", d);
}

VU0M_FAST void vu0m_add(void *d, const void *a, const void *b, int n)
{
    VF_LQ("C700", a);
    VF_LQ("C710", b);
    VU0M_ON(n, "vadd", "C700, C700, C710");
    VF_SQ("C700", d);
}

VU0M_FAST void vu0m_sub(void *d, const void *a, const void *b, int n)
{
    VF_LQ("C700", a);
    VF_LQ("C710", b);
    VU0M_ON(n, "vsub", "C700, C700, C710");
    VF_SQ("C700", d);
}

VU0M_FAST void vu0m_mul(void *d, const void *a, const void *b, int n)
{
    VF_LQ("C700", a);
    VF_LQ("C710", b);
    VU0M_ON(n, "vmul", "C700, C700, C710");
    VF_SQ("C700", d);
}

/* new: C700 on its first n numbers times S710, never infinite */
VU0M_FAST void vu0m_scale_c700(int n, int finite)
{
    VU0M_ON(n, "vscl", "C700, C700, S710");
    if (finite) {
    } else if (n == 4) {
        VF_CLAMP4("C700", "C720");
    } else if (n == 3) {
        VF_CLAMP3("C700", "C720");
    } else {
        VF_CLAMP2("C700", "C720");
    }
}

VU0M_FAST void vu0m_scale(void *d, const void *a, float s, int n)
{
    VF_LQ("C700", a);
    VF_IN("S710", s);
    vu0m_scale_c700(n, __builtin_constant_p(s) && s <= 1.0f && s >= -1.0f);
    VF_SQ("C700", d);
}

/* new: a / s */
VU0M_FAST void vu0m_scale_inv(void *d, const void *a, float s, int n)
{
    VF_LQ("C700", a);
    VF_IN("S710", s);
    VF_INV("S710", "S710");
    vu0m_scale_c700(n, 0);
    VF_SQ("C700", d);
}

VU0M_FAST float vu0m_dot3(const void *a, const void *b)
{
    VF_LQ("C700", a);
    VF_LQ("C710", b);
    VF("vdot.t S700, C700, C710");
    return VF_OUT("S700");
}

VU0M_FAST float vu0m_len3(const void *a)
{
    VF_LQ("C700", a);
    VF("vdot.t S700, C700, C700\n\tvsqrt.s S700, S700");
    return VF_OUT("S700");
}

VU0M_FAST float vu0m_dist2(const void *a, const void *b)
{
    VF_LQ("C700", a);
    VF_LQ("C710", b);
    VF("vsub.t C700, C710, C700\n\tvdot.t S700, C700, C700");
    return VF_OUT("S700");
}

VU0M_FAST void vu0m_store_ftoi(void *d, const void *a, int frac)
{
    VF_LQ("C700", a);
    __asm__ volatile("vf2iz.q C700, C700, %0" : : "i"(frac));
    VF_SQ("C700", d);
}

/* new */
VU0M_FAST void vu0m_store_itof(void *d, const void *a, int frac)
{
    VF_LQ("C700", a);
    __asm__ volatile("vi2f.q C700, C700, %0" : : "i"(frac));
    VF_SQ("C700", d);
}

/* The game leaves w unset where the matrix has only 0 for it. What lies there may be no number: for the PS2 it is a large one, and 0 times that is 0. */
static inline void vu0m_apply(void *d, const void *m, const void *v)
{
    VF_LM("6", m);
    VF_LQ("C700", v);
    VF_CLAMP4("C700", "C710");
    VF("vtfm4.q C710, E600, C700");
    VF_SQ("C710", d);
}

static inline void vu0m_apply_point(void *d, const void *m, const void *v)
{
    VF_LM("6", m);
    VF_LQ("C700", v);
    VF("vone.s S703\n\tvtfm4.q C710, E600, C700");
    VF_SQ("C710", d);
}

static inline void vu0m_mul_matrix(void *d, const void *m, const void *a)
{
    VF_LM("6", m);
    VF_LM("5", a);
    VF("vmmul.q M400, M600, M500");
    VF_SM("4", d);
}

VU0M_FAST Vu0Vec vu0m_normalizev(Vu0Vec v)
{
    VF_LQ("C700", &v);
    VF_RLEN3("S710", "C700");
    VF("vscl.t C700, C700, S710");
    VF_SQ("C700", &v);
    return v;
}

VU0M_FAST Vu0Vec vu0m_clampv(Vu0Vec v, float lo, float hi, int n)
{
    VF_LQ("C700", &v);
    VF_IN("S710", lo);
    VF_IN("S720", hi);
    if (n == 4) {
        VF("vmin.q C700, C700, C720[x,x,x,x]\n\tvmax.q C700, C700, C710[x,x,x,x]");
    } else if (n == 3) {
        VF("vmin.t C700, C700, C720[x,x,x]\n\tvmax.t C700, C700, C710[x,x,x]");
    } else {
        VF("vmin.s S700, S700, S720\n\tvmax.s S700, S700, S710");
    }
    VF_SQ("C700", &v);
    return v;
}

VU0M_FAST u32 vu0m_pack_color(Vu0Vec color)
{
    VF_LQ("C700", &color);
    return VF_PACK("C700");
}

/* new: the same from an address */
VU0M_FAST u32 vu0m_pack_color_at(const void *color)
{
    VF_LQ("C700", color);
    return VF_PACK("C700");
}

VU0M_FAST void vu0m_store3(void *d, Vu0Vec a)
{
    float *f = (float *)d;

    f[0] = a.f[0];
    f[1] = a.f[1];
    f[2] = a.f[2];
}

VU0M_FAST void vu0m_store2(void *d, Vu0Vec a)
{
    float *f = (float *)d;

    f[0] = a.f[0];
    f[1] = a.f[1];
}

VU0M_FAST float vu0m_len_xy(Vu0Vec v)
{
    return vu0m_sqrt(v.f[0] * v.f[0] + v.f[1] * v.f[1]);
}

VU0M_FAST void vu0m_diagonal(void *m, float x, float y, float z)
{
    VF("vmidt.q M600");
    if (!(__builtin_constant_p(x) && x == 1.0f)) {
        VF_IN("S600", x);
    }
    if (!(__builtin_constant_p(y) && y == 1.0f)) {
        VF_IN("S611", y);
    }
    if (!(__builtin_constant_p(z) && z == 1.0f)) {
        VF_IN("S622", z);
    }
    VF_SM("6", m);
}

/* new: C700 (x, y, z, w) as a vertex of the GS: x and y with 4 bits of fraction, z and w without */
VU0M_FAST void vu0m_pack_xyzf_c700(void)
{
    VF("vf2iz.q C710, C700, 0\n\tvf2iz.p C710, C700, 4");
}

/* new: C710 = the point C700 on the screen, m = M600 */
VU0M_FAST void vu0m_project_c700(void)
{
    VF("vtfm4.q C710, E600, C700");
    VF_INV("S720", "S713");
    VF("vscl.t C710, C710, S720");
}

/* new: a + (b - a) * t on three numbers is left in C700, whose fourth is a's */
VU0M_FAST void vu0m_between_c700(const void *a, const void *b, float t)
{
    VF_LQ("C700", a);
    VF_LQ("C710", b);
    VF_IN("S720", t);
    VF("vsub.t C710, C710, C700\n\tvscl.t C710, C710, S720\n\tvadd.t C700, C700, C710");
    VF_CLAMP3("C700", "C710");
}
