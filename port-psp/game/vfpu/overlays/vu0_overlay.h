/* Helpers of the decomp's overlays/vu0_overlay.h on the VFPU (see include/vu0_math.h beside this folder): the battle overlays.
 * The registers that the macros name stay in vu0_regs, a function loads what it needs. */

/* new: d.xyz = a.xyz + b.xyz (a - b, a * s), the w of d stays */
VU0M_FAST void ovl_add3(void *d, const void *a, const void *b)
{
    VF_LQ("C700", a);
    VF_LQ("C710", b);
    VF("vadd.t C700, C700, C710");
    VF_S3("70", d);
}

/* new */
VU0M_FAST void ovl_sub3(void *d, const void *a, const void *b)
{
    VF_LQ("C700", a);
    VF_LQ("C710", b);
    VF("vsub.t C700, C700, C710");
    VF_S3("70", d);
}

/* new */
VU0M_FAST void ovl_scale3(void *d, const void *a, float s)
{
    VF_LQ("C700", a);
    VF_IN("S710", s);
    VF("vscl.t C700, C700, S710");
    VF_CLAMP3("C700", "C710");
    VF_S3("70", d);
}

/* new: d = the whole numbers of a * s */
VU0M_FAST void ovl_scale_ftoi(void *d, const void *a, float s)
{
    VF_LQ("C700", a);
    VF_IN("S710", s);
    VF("vscl.q C700, C700, S710\n\tvf2iz.q C700, C700, 0");
    VF_SQ("C700", d);
}

/* new: d = the whole numbers of a * b */
VU0M_FAST void ovl_mul_ftoi(void *d, const void *a, const void *b)
{
    VF_LQ("C700", a);
    VF_LQ("C710", b);
    VF("vmul.q C700, C700, C710\n\tvf2iz.q C700, C700, 0");
    VF_SQ("C700", d);
}

#define OVL_VEC3_ADD(dst, a, b) ovl_add3(dst, a, b)
#define OVL_VEC3_ADD_SRC_FIRST(dst, a, b) ovl_add3(dst, a, b)
#define OVL_VEC3_SUB(dst, a, b) ovl_sub3(dst, a, b)
#define OVL_COPY_XYZ(dst, src) ({ VF_LQ("C700", src); VF_S3("70", dst); })
#define OVL_VEC3_ADD_SPLIT(dst, a, b) ovl_add3(dst, a, b)
#define OVL_VEC3_ADD_SPLIT_IN3(dst, a, b) ovl_add3(dst, a, b)
#define OVL_VEC3_SCALE_SPLIT(dst, src, s) ovl_scale3(dst, src, VU0M_RAW(s))
#define OVL_VEC3_SCALE_SPLIT_PAIR(dst, src, s) ovl_scale3(dst, src, VU0M_RAW(s))
#define OVL_SCALE_FTOI0_REVERSED3(d0, d1, d2, base, offset, bits) \
    { \
        void **_src = (void **)((u8 *)(base) + (offset)); \
        VU0_QMTC2(31, (u32)(bits)); \
        ovl_scale_ftoi(d0, _src[2], vu0_regs.vf[31].f[0]); \
        ovl_scale_ftoi(d1, _src[1], vu0_regs.vf[31].f[0]); \
        ovl_scale_ftoi(d2, _src[0], vu0_regs.vf[31].f[0]); \
    }
#define OVL_SCALE_FTOI0_PTR(dst, ptr, base, offset) \
    ((ptr) = *(void **)((u8 *)(base) + (offset)), ovl_scale_ftoi(dst, ptr, vu0_regs.vf[31].f[0]))

/* ---- lengths, quotients and random numbers ---- */

/* new */
VU0M_FAST float ovl_len_xz(const void *v)
{
    VF_LQ("C700", v);
    VF("vzero.s S701\n\tvdot.t S710, C700, C700\n\tvsqrt.s S710, S710");
    return VF_OUT("S710");
}

static inline void ovl_normalize(void *dst, void *len, const void *src)
{
    VF_LQ("C700", src);
    VF("vdot.t S710, C700, C700\n\tvsqrt.s S711, S710\n\tvrsq.s S710, S710\n\tvcst.s S712, VFPU_HUGE\n\tvmin.s S710, S710, S712\n\tvscl.t C700, C700, S710");
    VF_SS("S711", len);
    VF_CLAMP3("C700", "C710");
    VF_SQ("C700", dst);
}

static inline void ovl_random_velocity(void *out, const void *dir, const void *params)
{
    const float *k = (const float *)params;
    float drop = k[2] * (vu0m_rand_next() - 1.0f) + k[3];
    float speed = k[0] * (vu0m_rand_next() - 1.0f) + k[1];

    VF_LQ("C700", dir);
    VF_RLEN3("S710", "C700");
    VF_IN("S720", speed);
    VF_IN("S721", drop);
    VF("vscl.t C700, C700, S710\n\tvscl.t C700, C700, S720\n\tvsub.s S701, S701, S721");
    VF_CLAMP3("C700", "C710");
    VF_SQ("C700", out);
}
#define OVL_LENGTH_XZ(out, v) ((out) = ovl_len_xz(v))

/* ---- transforms ---- */

/* new: C710 = m * v with xyz / w, S720 = 1 / w */
VU0M_FAST void ovl_project_c710(const void *m, const void *v)
{
    VF_LM("6", m);
    VF_LQ("C700", v);
    VF("vtfm4.q C710, E600, C700");
    VF_INV("S720", "S713");
    VF("vscl.t C710, C710, S720");
    VF_CLAMP3("C710", "C730");
}
static inline void ovl_project_point(void *dst, const void *m, const void *v)
{
    ovl_project_c710(m, v);
    VF_SQ("C710", dst);
}
static inline void ovl_screen_offset(void *dst, const void *m, const void *v, const void *origin)
{
    ovl_project_c710(m, v);
    VF_LQ("C700", origin);
    VF("vi2f.p C700, C700, 4\n\tvsub.p C710, C710, C700");
    VF_SQ("C710", dst);
}
static inline void ovl_rotate_xy(void *m, const void *sc)
{
    Vu0Vec *row = (Vu0Vec *)m;

    VF_LQ("C600", row);
    VF_LQ("C610", row + 1);
    VF_LQ("C730", sc);
    VF("vscl.q C700, C600, S731\n\tvscl.q C710, C610, S730\n\tvadd.q C700, C700, C710\n\tvscl.q C620, C610, S731\n\tvscl.q C630, C600, S730\n\tvsub.q C620, C620, C630");
    VF_CLAMP4("C700", "C710");
    VF_CLAMP4("C620", "C710");
    VF_SQ("C700", row);
    VF_SQ("C620", row + 1);
}
static inline void ovl_lerp_xyz(void *dst, const void *a, const void *b, float t)
{
    VF_LQ("C700", a);
    VF_LQ("C710", b);
    VF_IN("S720", t);
    VF("vsub.t C710, C710, C700\n\tvscl.t C710, C710, S720\n\tvadd.t C710, C710, C700");
    VF_CLAMP3("C710", "C700");
    VF_SQ("C710", dst);
}
static inline void ovl_plane_point(void *dst, const void *origin, const void *x, const void *y, const void *k)
{
    VF_LQ("C700", x);
    VF_LQ("C710", y);
    VF_LQ("C720", k);
    VF_LQ("C730", origin);
    VF("vscl.t C700, C700, S720\n\tvscl.t C710, C710, S721\n\tvadd.t C700, C700, C710\n\tvadd.t C700, C700, C730\n\tvone.s S703");
    VF_CLAMP3("C700", "C710");
    VF_SQ("C700", dst);
}
static inline void ovl_orbit_axes(const void *end, const void *start, const void *params, void *x, void *y, void *origin)
{
    VF_LQ("C700", start);
    VF_LQ("C710", end);
    VF_LQ("C720", params);
    VF("vsub.t C710, C710, C700\n\tvscl.t C710, C710, S720\n\tvzero.q C600\n\tvneg.s S600, S712\n\tvmov.s S602, S710\n\t" /* (0, -1, 0) x C710 */
       "vsub.s S722, S722, S600\n\tvmax.s S722, S722, S721\n\tvadd.t C700, C700, C710");
    VF_RLEN3("S720", "C600");
    VF("vmul.s S720, S722, S720\n\tvmin.s S720, S720, S733\n\tvmax.s S720, S720, S733[-x]\n\tvscl.t C600, C600, S720");
    VF_CLAMP3("C600", "C720");
    VF_SQ("C710", x);
    VF_SQ("C700", origin);
    VF_SQ("C600", y);
}
static inline void ovl_point_at_distance(void *dst, void *target, const void *origin, const void *k)
{
    VF_LQ("C700", origin);
    VF_LQ("C710", target);
    VF_LS("S731", (const float *)k + 3);
    VF("vsub.t C710, C710, C700\n\tvmul.t C720, C710, C710\n\tvmov.s S723, S713\n\tvdot.t S720, C710, C710\n\tvsqrt.s S720, S720");
    VF_RLEN3("S730", "C710");
    VF_SQ("C720", target);
    VF("vscl.t C710, C710, S730\n\tvscl.t C710, C710, S731\n\tvadd.t C710, C710, C700\n\tvone.s S713");
    VF_CLAMP3("C710", "C720");
    VF_SQ("C710", dst);
}
static inline void ovl_trail_side(void *side, void *delta, const void *prev, const void *next)
{
    VF_LQ("C700", prev);
    VF_LQ("C710", next);
    VF("vsub.t C710, C710, C700\n\tvmov.s S713, S703\n\tvzero.s S711\n\tvdot.t S720, C710, C710\n\tvsqrt.s S711, S720\n\tvrsq.s S720, S720\n\t"
       "vcst.s S721, VFPU_HUGE\n\tvmin.s S720, S720, S721\n\tvmul.s S710, S710, S720\n\tvmul.s S712, S712, S720");
    VF_SQ("C710", delta);
    VF("vzero.q C720\n\tvmov.s S720, S712\n\tvneg.s S722, S710\n\tvmul.q C720, C720, C720[1/2,1/2,1/2,1/2]");
    VF_SQ("C720", side);
}
static inline void ovl_center_triangle(void *rec, const void *a, const void *b, const void *c)
{
    Vu0Vec *r = (Vu0Vec *)rec;

    VF_LQ("C700", a);
    VF_LQ("C710", b);
    VF_LQ("C720", c);
    VF_IN("S600", 0.33333334f);
    VF("vadd.q C730, C700, C710\n\tvadd.q C730, C730, C720\n\tvscl.t C730, C730, S600\n\tvsub.t C700, C700, C730\n\tvsub.t C710, C710, C730\n\tvsub.t C720, C720, C730\n\tvzero.q C600");
    VF_SQ("C730", r);
    VF_SQ("C700", r + 2);
    VF_SQ("C710", r + 3);
    VF_SQ("C720", r + 4);
    VF_SQ("C600", r + 5);
}

/* ---- colours and fades ---- */

VU0M_FAST void vu0m_fill(void *d, float f)
{
    if (__builtin_constant_p(f) && f == 1.0f) {
        VF("vone.q C700");
    } else {
        VF_IN("S700", f);
        VF("vmov.q C700, C700[x,x,x,x]");
    }
    VF_SQ("C700", d);
}
static inline void ovl_approach(void *v, const void *target, float k)
{
    VF_LQ("C700", v);
    VF_LQ("C710", target);
    VF_IN("S720", k);
    VF("vsub.q C710, C710, C700\n\tvscl.q C710, C710, S720\n\tvadd.q C700, C700, C710");
    VF_CLAMP4("C700", "C710");
    VF_SQ("C700", v);
}
/* new: v += delta * rate */
VU0M_FAST void ovl_add_scaled(void *v, const void *delta, float rate)
{
    VF_LQ("C700", v);
    VF_LQ("C710", delta);
    VF_IN("S720", rate);
    VF("vscl.q C710, C710, S720\n\tvadd.q C700, C700, C710");
    VF_CLAMP4("C700", "C710");
    VF_SQ("C700", v);
}
static inline void ovl_step_2(void *v, const void *delta, const void *k, void *v2, const void *delta2)
{
    float rate = *(const float *)k;

    ovl_add_scaled(v, delta, rate);
    ovl_add_scaled(v2, delta2, rate);
}
static inline void ovl_step(void *v, const void *delta, void *k)
{
    float *rate = (float *)k;

    ovl_add_scaled(v, delta, rate[0]);
    rate[1] += rate[0];
}
static inline void ovl_step_y(void *v, const void *delta, void *k, void *out)
{
    float *rate = (float *)k;

    ovl_add_scaled(v, delta, rate[1]);
    vu0m_store_ftoi(out, v, 0);
    rate[0] += rate[1];
}
/* new: v = to + (from - to) * v.x / v.y as 20.12 fixed point, back: as floats */
static inline void ovl_fade_fix12(void *v, const void *from, const void *to, int back)
{
    float t = vu0m_div((float)((const s32 *)v)[0], (float)((const s32 *)v)[1]);

    VF_LQ("C700", from);
    VF_LQ("C710", to);
    VF_IN("S720", t);
    VF("vsub.q C700, C700, C710\n\tvscl.q C700, C700, S720");
    VF_CLAMP4("C700", "C720");
    VF("vadd.q C700, C700, C710\n\tvf2iz.q C700, C700, 12");
    if (back) {
        VF("vi2f.q C700, C700, 0");
    }
    VF_SQ("C700", v);
}
static inline void ovl_copy_2(void *dst, const void *src, void *dst2, const void *src2)
{
    VF_LQ("C700", src);
    VF_LQ("C710", src2);
    VF_SQ("C700", dst);
    VF_SQ("C710", dst2);
}
static inline void ovl_fill_ftoi0(void *dst, float f)
{
    VF_IN("S700", f);
    VF("vf2iz.s S700, S700, 0\n\tvmov.q C700, C700[x,x,x,x]");
    VF_SQ("C700", dst);
}
static inline void ovl_light_init(const void *src, void *dst, void *zero, void *zero2, void *one, void *one2, void *one3, void *one4)
{
    VF_LQ("C700", src);
    VF("vi2f.q C700, C700, 0\n\tvzero.q C710\n\tvone.q C720");
    VF_SQ("C700", dst);
    VF_SQ("C710", zero);
    VF_SQ("C710", zero2);
    VF_SQ("C720", one);
    VF_SQ("C720", one2);
    VF_SQ("C720", one3);
    VF_SQ("C720", one4);
}
static inline void ovl_track(void *v, int lane)
{
    Vu0Vec *n = (Vu0Vec *)v, *a = n + lane * 2;

    VF_LQ("C700", a);
    VF_LQ("C710", a + 1);
    VF_LS("S720", &n[4].f[lane]);
    VF("vsub.t C700, C700, C710\n\tvscl.t C700, C700, S720\n\tvadd.t C710, C710, C700");
    VF_CLAMP3("C710", "C700");
    VF_SQ("C710", a);
}
static inline void ovl_shake(void *v)
{
    Vu0Vec *n = (Vu0Vec *)v;

    VF_LQ("C700", n + 12);
    VF_LQ("C710", n + 13);
    VF("vmul.t C700, C700, C710");
    VF_SQ("C700", n + 12);
    VF_LQ("C710", n + 11);
    VF_LQ("C720", n + 10);
    VF("vmul.t C710, C710, C700\n\tvadd.t C720, C720, C710");
    VF_SQ("C720", n + 9);
}
static inline void ovl_camera_back(void *v, const void *m)
{
    Vu0Vec *n = (Vu0Vec *)v;
    const Vu0Vec *row = (const Vu0Vec *)m;

    VF_LQ("C600", row);
    VF_LQ("C610", row + 1);
    VF_LQ("C620", row + 2);
    VF_LQ("C700", n + 8);
    VF_LQ("C720", n);
    VF("vtfm3.t C710, E600, C700\n\tvsub.t C720, C720, C710\n\tvmov.s S723, S703");
    VF_SQ("C720", n + 3);
}
#define OVL_MUL_FTOI0(dst, a, b) ovl_mul_ftoi(dst, a, b)
#define OVL_FADE_FTOI12(v, from, to) ovl_fade_fix12(v, from, to, 0)
#define OVL_FADE_FIX12(v, from, to) ovl_fade_fix12(v, from, to, 1)
#define OVL_SCALE_VF29_BY_VF30X() ovl_scale3(&vu0_regs.vf[29], &vu0_regs.vf[31], vu0_regs.vf[30].f[0])

/* ---- vertex loops ---- */

VU0M_FAST Vu0Vec ovl_perspective(Vu0Vec p)
{
    VF_LQ("C700", &p);
    VF_INV("S703", "S703");
    VF("vscl.t C700, C700, S703");
    VF_CLAMP3("C700", "C710");
    VF_SQ("C700", &p);
    return p;
}

/* new: C700 = three s16, w = 1 */
#define OVL_IN_S16(src, frac) ({ const s16 *_h = (const s16 *)(src); VF_IN("S700", (s32)_h[0]); VF_IN("S701", (s32)_h[1]); VF_IN("S702", (s32)_h[2]); \
    VF("vi2f.t C700, C700, " frac "\n\tvone.s S703"); })
/* new: C710 = M600 * C700 with xyz / w, 1 / w */
#define OVL_PROJECT_C710() ({ VF("vtfm4.q C710, E600, C700"); VF_INV("S713", "S713"); VF("vscl.t C710, C710, S713"); VF_CLAMP3("C710", "C720"); })

static inline void ovl_project_points(const void *src, void *dst, s32 n)
{
    const Vu0Vec *in = (const Vu0Vec *)src;
    Vu0Vec *out = (Vu0Vec *)dst;

    VF_LM("6", &vu0_regs.vf[1]);
    for (; n > 0; n--, in++, out++) {
        VF_LQ("C700", in);
        OVL_PROJECT_C710();
        VF_SQ("C710", out);
    }
}

static inline void ovl_project_points_s16(const void *src, void *dst, s32 n)
{
    const s16 *in = (const s16 *)src;
    Vu0Vec *out = (Vu0Vec *)dst;

    VF_LM("6", &vu0_regs.vf[1]);
    for (; n > 0; n--, in += 3, out++) {
        OVL_IN_S16(in, "0");
        OVL_PROJECT_C710();
        VF_SQ("C710", out);
    }
}

static inline void ovl_project_points_both(const void *src, void *dst, s32 n, void *dst2)
{
    const Vu0Vec *in = (const Vu0Vec *)src;
    Vu0Vec *out = (Vu0Vec *)dst, *out2 = (Vu0Vec *)dst2;

    VF_LM("6", &vu0_regs.vf[1]);
    VF_LM("5", &vu0_regs.vf[9]);
    for (; n > 0; n--, in++, out++, out2++) {
        VF_LQ("C700", in);
        VF("vtfm4.q C720, E500, C700");
        VF_SQ("C720", out2);
        OVL_PROJECT_C710();
        VF_SQ("C710", out);
    }
}

static inline void ovl_project_points_depth(int limits, const void *src, void *dst, s32 n, void *dst2, void *depth)
{
    const Vu0Vec *in = (const Vu0Vec *)src;
    float *out = (float *)depth;
    s32 i;

    VF_LM("6", &vu0_regs.vf[1]);
    VF_LQ("C500", &vu0_regs.vf[limits]);
    VF_IN("S502", vu0_regs.i);
    VF_LS("S503", &vu0_regs.vf[21]);
    for (i = 0; i < n; i++, in++, out++) {
        VF_LQ("C700", in);
        VF("vtfm4.q C710, E600, C700\n\tvmul.s S720, S713, S500\n\tvadd.s S720, S720, S502\n\tvmin.s S720, S720, S502\n\tvmax.s S720, S720, S501\n\tvadd.s S720, S720, S503");
        VF_SS("S720", out);
    }
    ovl_project_points_both(src, dst, n, dst2);
}

static inline void ovl_project_points_keep_w(const void *m, const void *src, void *dst, s32 n)
{
    const Vu0Vec *in = (const Vu0Vec *)src;
    Vu0Vec *out = (Vu0Vec *)dst;

    VF_LM("6", m);
    VF_SM("6", &vu0_regs.vf[1]);
    for (; n > 0; n--, in++, out++) {
        VF_LQ("C700", in);
        VF("vtfm4.q C710, E600, C700");
        VF_INV("S720", "S713");
        VF("vscl.t C710, C710, S720");
        VF_CLAMP3("C710", "C720");
        VF_SQ("C710", out);
    }
}

static inline void ovl_transform_points(const void *m, void *v, s32 n)
{
    Vu0Vec *p = (Vu0Vec *)v;

    VF_LM("6", m);
    VF_SM("6", &vu0_regs.vf[1]);
    for (; n > 0; n--, p++) {
        VF_LQ("C700", p);
        VF("vtfm4.q C710, E600, C700");
        VF_SQ("C710", p);
    }
}

/* ---- textured meshes ---- */

static inline void ovl_face_normal(void *dst)
{
    VF_LQ("C700", &vu0_regs.vf[22]);
    VF_LQ("C710", &vu0_regs.vf[23]);
    VF_LQ("C720", &vu0_regs.vf[24]);
    VF("vsub.t C710, C710, C700\n\tvsub.t C720, C720, C700\n\tvcrsp.t C730, C710, C720\n\tvzero.s S733");
    VF_SQ("C730", dst);
}

static inline void ovl_load_corners(const void *a, const void *b, const void *c)
{
    VF_LQ("C700", a);
    VF_LQ("C710", b);
    VF_LQ("C720", c);
    VF_SQ("C700", &vu0_regs.vf[22]);
    VF_SQ("C710", &vu0_regs.vf[23]);
    VF_SQ("C720", &vu0_regs.vf[24]);
}

/* The users only ask whether it is 0 */
static inline int ovl_off_screen(void)
{
    VF_LQ("C700", &vu0_regs.vf[22]);
    VF_LQ("C710", &vu0_regs.vf[23]);
    VF_LQ("C720", &vu0_regs.vf[24]);
    VF_LQ("C600", &vu0_regs.vf[21]);
    VF_LQ("C610", &vu0_regs.vf[20]);
    VF("vmin.q C730, C700, C710\n\tvmin.q C730, C730, C720\n\tvsub.q C730, C730, C600\n\tvmax.p C700, C700, C710\n\tvmax.p C700, C700, C720\n\t"
       "vsub.p C700, C610, C700\n\tvmov.s S732, S733\n\tvmin.p C730, C730, C700\n\tvcmp.t LE, C730, C730[0,0,0]");
    return VF_CC() & 0x10;
}

/* new: *p = C700 with xyz * the w of a corner */
VU0M_FAST void ovl_put_stq_c700(int corner, void *p)
{
    VF_LS("S710", &vu0_regs.vf[corner].f[3]);
    VF("vscl.t C700, C700, S710");
    VF_CLAMP3("C700", "C710");
    VF_SQ("C700", p);
}

/* new: C700 = ((texture matrix * v).xy + $vf25) * scale and $vf25.z, v = C700; S712 = $vf25.z */
VU0M_FAST void ovl_normal_st_c700(const void *scale)
{
    VF_LM("6", &vu0_regs.vf[5]);
    VF_LQ("C710", &vu0_regs.vf[25]);
    VF_LQ("C720", scale);
    VF("vtfm4.q C730, E600, C700\n\tvadd.p C730, C730, C710\n\tvmul.q C700, C730, C720\n\tvmov.s S702, S712");
}

/* new: C720 = the light on the normal C700: ($vf9-$vf11 * n, not below 0) through $vf13-$vf16 */
VU0M_FAST void ovl_light_c720(void)
{
    VF_LQ("C600", &vu0_regs.vf[9]);
    VF_LQ("C610", &vu0_regs.vf[10]);
    VF_LQ("C620", &vu0_regs.vf[11]);
    VF_LM("5", &vu0_regs.vf[13]);
    VF("vtfm3.t C710, E600, C700\n\tvmax.t C710, C710, C710[0,0,0]\n\tvone.s S713\n\tvtfm4.q C720, E500, C710");
}

/* new: *p = the colour C720 with xyz within 0..I as whole numbers */
VU0M_FAST void ovl_put_rgba_c720(void *p)
{
    VF_LS("S730", &vu0_regs.i);
    VF("vmax.t C720, C720, C720[0,0,0]\n\tvmin.t C720, C720, C730[x,x,x]\n\tvf2iz.q C720, C720, 0");
    VF_SQ("C720", p);
}

/* new */
static inline void ovl_put_lit(void *p, const void *normal)
{
    VF_LQ("C700", normal);
    ovl_light_c720();
    VF_LQ("C730", &vu0_regs.vf[19]);
    VF("vmul.q C720, C720, C730");
    ovl_put_rgba_c720(p);
}

static inline void ovl_put_xyz(int corner, void *p)
{
    VF_LQ("C700", &vu0_regs.vf[corner]);
    VF("vf2iz.p C710, C700, 4\n\tvf2iz.q C700, C700, 0\n\tvmov.p C700, C710");
    VF_SQ("C700", p);
}

VU0M_FAST void ovl_put_xyzf(int corner, void *p)
{
    VF_LQ("C700", &vu0_regs.vf[corner]);
    VF("vf2iz.q C700, C700, 4");
    VF_SQ("C700", p);
}
#define OVL_XFORM_POINT_VF1(dst, v) vu0m_apply(dst, &vu0_regs.vf[1], v)
#define OVL_PUT_STQ(corner, p, st) ({ VF_LQ("C700", st); ovl_put_stq_c700(corner, p); })
#define OVL_PUT_STQ_S16(corner, p, uv) ({ VF_IN("S700", (s32)((const s16 *)(uv))[0]); VF_IN("S701", (s32)((const s16 *)(uv))[1]); \
    VF("vi2f.p C700, C700, 12\n\tvone.s S702\n\tvzero.s S703"); ovl_put_stq_c700(corner, p); })
#define OVL_PUT_STQ_NORMAL(corner, p, normal) \
    ({ VF_LQ("C700", normal); VF_SQ("C700", &vu0_regs.vf[18]); ovl_normal_st_c700(&vu0_regs.vf[12]); ovl_put_stq_c700(corner, p); })
#define OVL_PUT_LIT_COLOR(p) ovl_put_lit(p, &vu0_regs.vf[18])
#define OVL_PUT_LIT_COLOR_NORMAL(p, normal) (VU0_LQC2(18, 0, normal), ovl_put_lit(p, &vu0_regs.vf[18]))
#define OVL_PUT_LIT_COLOR_VF31(p, normal) ovl_put_lit(p, normal)

/* ---- textured meshes, forms that one renderer uses ---- */

static inline void ovl_project_corner(int corner, const void *v, const void *st, void *p)
{
    VF_LM("6", &vu0_regs.vf[1]);
    VF_LQ("C700", v);
    VF("vtfm4.q C710, E600, C700");
    VF_INV("S720", "S713");
    VF_LQ("C700", st);
    VF("vscl.t C700, C700, S720\n\tvscl.t C710, C710, S720");
    VF_CLAMP3("C700", "C730");
    VF_CLAMP3("C710", "C730");
    VF_SQ("C700", p);
    VF_SQ("C710", &vu0_regs.vf[corner]);
    VF_LQ("C720", &vu0_regs.vf[17]);
    VF_LS("S730", &vu0_regs.i);
    VF("vmul.s S713, S713, S720\n\tvadd.s S713, S713, S730\n\tvmin.s S713, S713, S730\n\tvmax.s S713, S713, S721\n\tvf2iz.q C710, C710, 4");
    VF_SQ("C710", (u8 *)p + 32);
}

static inline void ovl_put_stq_scroll_position(int corner, void *p, void *p2, const void *v)
{
    /* C710.xy = the coordinate of the normal, C720 = the place of v, C500 = $vf25 */
    VF_LM("6", &vu0_regs.vf[5]);
    VF_LQ("C700", &vu0_regs.vf[18]);
    VF_LQ("C500", &vu0_regs.vf[25]);
    VF_LQ("C730", &vu0_regs.vf[19]);
    VF("vtfm4.q C710, E600, C700\n\tvadd.p C710, C710, C500\n\tvmul.p C710, C710, C730");
    VF_LQ("C700", v);
    VF_LQ("C510", &vu0_regs.vf[16]);
    VF_LQ("C520", &vu0_regs.vf[17]);
    VF_LS("S530", &vu0_regs.vf[corner].f[3]);
    VF("vtfm4.q C720, E600, C700\n\tvmul.p C720, C720, C510\n\tvadd.p C720, C720, C520\n\tvadd.p C720, C720, C710\n\tvmov.s S722, S502\n\tvadd.s S723, S503, S503[1]\n\t"
       "vscl.t C720, C720, S530");
    VF_CLAMP3("C720", "C730");
    VF_SQ("C720", p);
    if (p2 != 0) {
        VF_LM("6", &vu0_regs.vf[9]);
        VF_LQ("C520", &vu0_regs.vf[15]);
        VF("vtfm4.q C730, E600, C700\n\tvmul.p C730, C730, C510\n\tvadd.p C730, C730, C520\n\tvadd.p C730, C730, C710\n\tvscl.p C720, C730, S530");
        VF_CLAMP3("C720", "C730");
        VF_SQ("C720", p2);
    }
}

static inline void ovl_put_stq_scroll(int corner, void *p)
{
    VF_LQ("C700", &vu0_regs.vf[18]);
    ovl_normal_st_c700(&vu0_regs.vf[19]);
    VF_LQ("C710", &vu0_regs.vf[17]);
    VF("vadd.p C700, C700, C710");
    ovl_put_stq_c700(corner, p);
}

/* new */
static inline void ovl_put_lit_rgba(void *p, const void *normal, const void *color)
{
    VF_LQ("C700", normal);
    VF_SQ("C700", &vu0_regs.vf[18]);
    ovl_light_c720();
    VF_LQ("C730", color);
    VF("vmul.t C720, C730, C720\n\tvmov.s S723, S733");
    ovl_put_rgba_c720(p);
}

static inline void ovl_put_stq_normal_to(int corner, void *dst, void *p, const void *normal)
{
    OVL_IN_S16(normal, "12");
    VF_SQ("C700", &vu0_regs.vf[18]);
    VF_LM("6", &vu0_regs.vf[5]);
    VF_LQ("C720", &vu0_regs.vf[25]);
    VF_LQ("C730", &vu0_regs.vf[19]);
    VF("vtfm4.q C710, E600, C700");
    VF_SQ("C710", dst);
    VF("vadd.p C700, C710, C720\n\tvmul.p C700, C700, C730\n\tvmov.s S702, S722\n\tvmov.s S703, S713");
    ovl_put_stq_c700(corner, p);
}

static inline void ovl_env_direction(void *dst, const void *v)
{
    ovl_project_c710(&vu0_regs.vf[5], v);
    VF_LQ("C700", &vu0_regs.vf[17]);
    VF("vsub.t C710, C710, C700");
    VF_SQ("C710", dst);
}

static inline void ovl_blend(void *dst, float t)
{
    VF_LQ("C700", &vu0_regs.vf[6]);
    VF_LQ("C710", &vu0_regs.vf[5]);
    VF_IN("S720", t);
    VF("vscl.q C700, C700, S720\n\tvocp.s S720, S720\n\tvscl.q C710, C710, S720\n\tvadd.q C700, C700, C710");
    VF_CLAMP4("C700", "C710");
    VF_SQ("C700", dst);
}

static inline void ovl_project_vf31(int corner)
{
    VF_LM("6", &vu0_regs.vf[10]);
    VF_LQ("C700", &vu0_regs.vf[31]);
    VF_LQ("C710", &vu0_regs.vf[19]);
    VF("vsub.t C700, C700, C710\n\tvtfm4.q C710, E600, C700");
    VF_INV("S720", "S713");
    VF("vscl.q C710, C710, S720");
    VF_CLAMP4("C710", "C720");
    VF_SQ("C710", &vu0_regs.vf[corner]);
}

static inline void ovl_put_env_corner(int corner, void *p, const void *dir)
{
    /* C500 = $vf25, S530 = the w of the corner */
    VF_LQ("C500", &vu0_regs.vf[25]);
    VF_LQ("C710", &vu0_regs.vf[16]);
    VF_LQ("C700", dir);
    VF_LS("S530", &vu0_regs.vf[corner].f[3]);
    VF("vadd.p C700, C700, C500\n\tvmul.q C700, C700, C710\n\tvmov.s S702, S502\n\tvscl.t C700, C700, S530");
    VF_CLAMP3("C700", "C710");
    VF_SQ("C700", p);

    VF_LQ("C600", &vu0_regs.vf[9]);
    VF_LQ("C610", &vu0_regs.vf[10]);
    VF_LQ("C620", &vu0_regs.vf[11]);
    VF_LQ("C700", &vu0_regs.vf[18]);
    VF_LQ("C730", &vu0_regs.vf[19]);
    VF_LS("S510", &vu0_regs.vf[21].f[3]);
    VF_LS("S520", &vu0_regs.i);
    VF("vtfm3.t C710, E600, C700\n\tvdot.p S710, C710, C710\n\tvsqrt.s S710, S710\n\tvadd.s S510, S510, S710\n\tvmov.q C720, C500\n\tvocp.s S723, S510\n\t"
       "vmul.q C720, C720, C730\n\tvmax.q C720, C720, C720[0,0,0,0]\n\tvmin.q C720, C720, C520[x,x,x,x]\n\tvf2iz.q C720, C720, 0");
    VF_SQ("C720", (u8 *)p + 16);

    VF_LM("6", &vu0_regs.vf[12]);
    VF_LQ("C730", &vu0_regs.vf[26]);
    VF("vtfm4.q C710, E600, C700\n\tvmul.p C710, C710, C710\n\tvadd.p C710, C710, C500\n\tvmov.s S713, S510\n\tvmul.q C710, C710, C730\n\tvmov.s S712, S502\n\t"
       "vscl.t C710, C710, S530");
    VF_CLAMP3("C710", "C720");
    VF_SQ("C710", (u8 *)p + 160);
}
#define OVL_XFORM_VF18(dst, v) ({ vu0m_apply(&vu0_regs.vf[18], &vu0_regs.vf[5], v); VF_SQ("C710", dst); })
#define OVL_PROJECT_CORNER_S16(corner, dst, v) \
    ({ VF_LM("6", &vu0_regs.vf[1]); OVL_IN_S16(v, "0"); OVL_PROJECT_C710(); VF_SQ("C710", &vu0_regs.vf[corner]); VF_SQ("C710", dst); })
#define OVL_PROJECT_S16_VF31(corner, v) ({ OVL_IN_S16(v, "0"); VF_SQ("C700", &vu0_regs.vf[31]); ovl_project_vf31(corner); })
#define OVL_XYZF_VF31(corner) ovl_put_xyzf(corner, &vu0_regs.vf[31])
#define OVL_LOAD_STQ_VF31(corner, st) OVL_PUT_STQ(corner, &vu0_regs.vf[31], st)
#define OVL_PUT_STQ_S16_SHIFTED(corner, p, uv) \
    ({ VF_IN("S700", (s32)((const s16 *)(uv))[0]); VF_IN("S701", (s32)((const s16 *)(uv))[1]); VF_LQ("C710", &vu0_regs.vf[19]); \
       VF("vi2f.p C700, C700, 12\n\tvadd.p C700, C700, C710\n\tvone.s S702\n\tvzero.s S703"); ovl_put_stq_c700(corner, (u8 *)(p) + 176); })
#define OVL_PUT_STQ_NORMAL_S16(corner, p, normal) \
    ({ OVL_IN_S16(normal, "12"); VF_SQ("C700", &vu0_regs.vf[18]); ovl_normal_st_c700(&vu0_regs.vf[12]); ovl_put_stq_c700(corner, (u8 *)(p) + 352); })
#define OVL_PUT_LIT_RGBA(p, normal, color) ovl_put_lit_rgba(p, normal, color)
#define OVL_LIT_RGBA_VF31(p, normal, color) ovl_put_lit_rgba(&vu0_regs.vf[31], normal, color)
#define OVL_PROJECT_ORIGIN(m, v) \
    ({ VF_LM("6", m); VF_LQ("C700", v); OVL_PROJECT_C710(); VF_SQ("C710", &vu0_regs.vf[17]); })
#define OVL_NORMALIZE_VF29(v) ({ VF_LQ("C700", v); VF_RLEN3("S710", "C700"); VF("vscl.t C700, C700, S710"); VF_S3("70", v); })

/* ---- single operations ---- */

static inline void ovl_set_128(void *a, void *b, void *i)
{
    VF("vfim.s S700, 128\n\tvmov.q C700, C700[x,x,x,x]\n\tvf2iz.q C710, C700, 0");
    VF_SQ("C700", a);
    VF_SQ("C700", b);
    VF_SQ("C710", i);
}
#define OVL_MUL_FTOI0_DST_FIRST(dst, a, b) ovl_mul_ftoi(dst, a, b)
#define OVL_FACE_NORMAL_VF6(dst, a, b, c) \
    ({ VF_LQ("C700", a); VF_LQ("C710", b); VF_LQ("C720", c); VF("vsub.t C710, C710, C700\n\tvsub.t C720, C720, C700\n\tvcrsp.t C730, C710, C720"); VF_S3("73", dst); })

/* ---- effect meshes, points and arcs of 09044, the point fan and the model trace ---- */

static inline void ovl_put_rgb_alpha(void *p, u32 rgb, int alpha)
{
    u32 *v = (u32 *)p;

    v[0] = rgb & 0xFF;
    v[1] = rgb >> 8 & 0xFF;
    v[2] = rgb >> 16 & 0xFF;
    v[3] = alpha & 0xFF;
}

/* new: C710 = the screen position of C700 (w is taken as 1) with 1 / w, M600 = $vf16-$vf19 */
#define OVL_SCREEN_C710() ({ VF("vone.s S703"); OVL_PROJECT_C710(); })
/* new: *p = the place C710 as the GS wants it */
#define OVL_PUT_SCREEN_C710(p) ({ VF("vf2iz.t C710, C710, 4\n\tvzero.s S713"); VF_SQ("C710", p); })

static inline void ovl_put_screen_point(void *p, Vu0Vec screen)
{
    VF_LQ("C710", &screen);
    OVL_PUT_SCREEN_C710(p);
}

static inline void ovl_corner_distances_yz(const void *corners, void *distances)
{
    const Vu0Vec *in = (const Vu0Vec *)corners;
    Vu0Vec *out = (Vu0Vec *)distances;
    int n;

    VF_LQ("C710", &vu0_regs.vf[21]);
    for (n = 3; n > 0; n--, in++, out++) {
        VF_LQ("C700", in);
        VF("vsub.t C700, C700, C710\n\tvmul.t C700, C700, C700\n\tvadd.s S702, S702, S701\n\tvsqrt.s S700, S702");
        VF_SQ("C700", out);
    }
}

static inline void ovl_put_faded_triangle(u8 *p, const u8 *tri, const void *test)
{
    int i;

    __builtin_memcpy(p, tri, 8);
    ((u32 *)p)[2] = 6; /* GS register TEX0_1 */
    ((u32 *)p)[3] = 0;
    vu0m_copy(p + 16, test);
    VF_LM("6", &vu0_regs.vf[16]);
    for (i = 0, p += 32; i < 3; i++, p += 48) {
        const u8 *st = tri + 16 + 16 * i;

        VF_LQ("C700", tri + 64 + 16 * i);
        OVL_SCREEN_C710();
        VF_LQ("C700", st);
        VF("vscl.t C700, C700, S713");
        VF_CLAMP3("C700", "C720");
        VF_SQ("C700", p);
        ovl_put_rgb_alpha(p + 16, 0x808080, st[12]);
        OVL_PUT_SCREEN_C710(p + 32);
    }
}

static inline void ovl_put_orbit_point(u8 *p, const void *center, float x, float radius, int angle, int alpha, const float *sine)
{
    VF_LM("6", &vu0_regs.vf[16]);
    VF_LQ("C700", center);
    VF_LS("S711", &sine[angle & 0xFFF]);
    VF_LS("S712", &sine[(angle + 1024) & 0xFFF]);
    VF_IN("S710", x);
    VF_IN("S720", radius);
    VF("vmul.s S711, S711, S720\n\tvmul.s S712, S712, S720\n\tvadd.t C700, C700, C710");
    OVL_SCREEN_C710();
    ovl_put_rgb_alpha(p, 0x808080, alpha);
    OVL_PUT_SCREEN_C710(p + 16);
}

static inline void ovl_transform_mesh(const void *m, const void *src, void *dst, int n)
{
    const Vu0Vec *in = (const Vu0Vec *)src;
    Vu0Vec *out = (Vu0Vec *)dst;

    VF_LM("6", m);
    do {
        VF_LQ("C700", in);
        VF("vone.s S703\n\tvtfm4.q C710, E600, C700");
        VF_SQ("C710", out);
        in++;
        out++;
    } while (--n > 0);
}

static inline void ovl_fade_by_height(const void *m, const void *src, void *out, int n, float center, float slope)
{
    const Vu0Vec *in = (const Vu0Vec *)src;
    float *fade = (float *)out;

    VF_LM("6", m);
    for (; n > 0; n--, in++, fade += 4) {
        float y, f;

        VF_LQ("C700", in);
        VF("vone.s S703\n\tvdot.q S710, R601, C700");
        y = VF_OUT("S710");
        f = 1.0f + (y <= center ? y - center : center - y) * slope;
        if (f <= 0.0f) {
            f = 0.0f;
        }
        fade[0] = y <= center ? f : 1.0f;
        fade[1] = f * 256.0f;
    }
}

static inline void ovl_split_triangle_6(const void *p0, const void *p1, const void *p2, const u8 *face, u8 *dst, const void *tex0)
{
    Vu0Vec point[7], uv[7]; /* around the triangle: corner, middle of the side, corner, ..., the first corner again */
    const s16 *texel = (const s16 *)(face + 8);
    int i;

    /* M500 and M400 = the corners' places and texture coordinates, the last column = the centre's */
    VF_LM("6", &vu0_regs.vf[8]);
    VF_LQ("C700", p0);
    VF_LQ("C710", p1);
    VF_LQ("C720", p2);
    VF("vone.q R703\n\tvtfm4.q C500, E600, C700\n\tvtfm4.q C510, E600, C710\n\tvtfm4.q C520, E600, C720\n\tvzero.q C430\n\tvone.s S432\n\tvmov.q C400, C430\n\tvmov.q C410, C430\n\tvmov.q C420, C430");
    VF_IN("S400", (s32)texel[0]);
    VF_IN("S401", (s32)texel[1]);
    VF_IN("S410", (s32)texel[2]);
    VF_IN("S411", (s32)texel[3]);
    VF_IN("S420", (s32)texel[4]);
    VF_IN("S421", (s32)texel[5]);
    VF_IN("S730", 1.0f / 3.0f);
    VF("vi2f.p C400, C400, 12\n\tvi2f.p C410, C410, 12\n\tvi2f.p C420, C420, 12\n\t"
       "vadd.t C530, C500, C510\n\tvadd.t C530, C530, C520\n\tvscl.t C530, C530, S730\n\tvmov.s S533, S503\n\t"
       "vadd.p C430, C400, C410\n\tvadd.p C430, C430, C420\n\tvscl.p C430, C430, S730");
#define MIDDLE(k, a, b) VF("vadd.t C700, C5" a "0, C5" b "0\n\tvmul.t C700, C700, C700[1/2,1/2,1/2]\n\tvmov.s S703, S5" a "3\n\t" \
        "vadd.p C710, C4" a "0, C4" b "0\n\tvmul.p C710, C710, C710[1/2,1/2]\n\tvmov.p C712, C402"); \
    VF_SQ("C5" a "0", &point[k]); VF_SQ("C4" a "0", &uv[k]); VF_SQ("C700", &point[(k) + 1]); VF_SQ("C710", &uv[(k) + 1])
    MIDDLE(0, "0", "1");
    MIDDLE(2, "1", "2");
    MIDDLE(4, "2", "0");
#undef MIDDLE
    VF_SQ("C500", &point[6]);
    VF_SQ("C400", &uv[6]);
    for (i = 0; i < 6; i++, dst += 128) {
        __builtin_memcpy(dst, tex0, 8);
        ((u32 *)dst)[2] = 0;
        VF_LQ("C700", &uv[i]);
        VF_LQ("C710", &uv[i + 1]);
        VF_SQ("C430", dst + 0x10);
        VF_SQ("C700", dst + 0x20);
        VF_SQ("C710", dst + 0x30);
        VF_LQ("C700", &point[i]);
        VF_LQ("C710", &point[i + 1]);
        VF("vadd.t C720, C530, C700\n\tvadd.t C720, C720, C710\n\tvscl.t C720, C720, S730\n\tvmov.s S723, S533");
        VF_SQ("C530", dst + 0x40);
        VF_SQ("C700", dst + 0x50);
        VF_SQ("C710", dst + 0x60);
        VF_SQ("C720", dst + 0x70);
    }
}

static inline u8 *ovl_put_arc_point(u8 *p, const void *vector, const float *sine, int phase, u32 color, int alpha)
{
    VF_LM("6", &vu0_regs.vf[16]);
    VF_LQ("C700", vector);
    VF_LS("S710", &sine[phase & 0xFFF]);
    VF_LS("S712", &sine[(phase + 1024) & 0xFFF]);
    VF("vone.s S711\n\tvmul.t C700, C710, C700\n\tvmul.s S700, S700, S703\n\tvmul.s S702, S702, S703");
    OVL_SCREEN_C710();
    ovl_put_rgb_alpha(p, color, alpha);
    OVL_PUT_SCREEN_C710(p + 16);
    return p + 32;
}

static inline void ovl_fan_setup(const void *view, const void *proj, const void *size, const void *offset, const void *center)
{
    Vu0Vec *vf = vu0_regs.vf;

    /* C700 = the scale in x and y, C710 = that along the diagonals, C720 = offset, C730 = centre */
    VF_LS("S700", view);
    VF_LS("S701", (const float *)view + 5);
    VF_LQ("C720", offset);
    VF_LQ("C730", center);
    VF_LM("6", proj);
    VF_LS("S500", size);
    VF_LS("S501", (const float *)size + 1);
    VF("vcst.s S710, VFPU_SQRT1_2\n\tvscl.p C710, C700, S710\n\tvrcp.p C500, C500\n\tvcst.p C502, VFPU_HUGE\n\tvmin.p C500, C500, C502\n\tvmax.p C500, C500, C502[-x,-y]\n\tvzero.p C502");
    VF_SM("6", &vf[4]);
    VF_SQ("C500", &vf[24]);
    VF_SQ("C730", &vf[11]);
    VF("vzero.q C520\n\tvzero.q C530\n\tvzero.q C510\n\tvmul.p C510, C700, C720\n\tvmov.s S512, S722\n\tvscl.p C520, C700, S722\n\tvscl.p C530, C710, S722");
    VF_S3("51", &vf[1]);
    VF_S2("52", &vf[18]);
    VF_S2("53", &vf[19]);
    VF("vzero.q C510\n\tvzero.q C520\n\tvzero.q C530\n\tvmul.s S511, S733, S701\n\tvmul.p C520, C710, C732\n\tvmul.s S530, S732, S700\n\tvfim.s S700, 4096\n\tvzero.q C710\n\tvmov.p C710, C700[x,x]");
    VF_SQ("C510", &vf[15]);
    VF_SQ("C520", &vf[16]);
    VF_SQ("C530", &vf[17]);
    VF_SQ("C710", &vf[28]);
}

static inline void ovl_fan_project(const void *position)
{
    Vu0Vec *vf = vu0_regs.vf;

    /* C710 = the centre, S720 = 1 / its w, C722 = the spokes along x and y */
    ovl_project_c710(&vf[4], position);
    VF_LQ("C700", &vf[16]);
    VF_LS("S722", &vf[17].f[0]);
    VF_LS("S723", &vf[15].f[1]);
    VF("vscl.p C700, C700, S720\n\tvscl.p C722, C722, S720");
    VF_SS("S720", &vu0_regs.q);
    VF_SQ("C710", &vf[12]);
    VF_SQ("C700", &vf[16]);
    VF_SS("S722", &vf[17].f[0]);
    VF_SS("S723", &vf[15].f[1]);
    /* left and top, what is left of the screen on the other side, w */
    VF_LQ("C730", &vf[28]);
    VF("vsub.p C700, C710, C722\n\tvadd.p C710, C722, C722\n\tvsub.p C710, C730, C710\n\tvsub.p C702, C710, C700\n\tvsub.s S713, S713, S713[1]\n\tvmin.s S700, S700, S713\n\t"
       "vcmp.q LT, C700, C700[0,0,0,0]");
    vu0_regs.status = VF_CC() & 0x10 ? 0x80 : 0;
}

/* The nine corners around the centre: down, diagonal, right and so on */
static inline void ovl_put_fan(const void *color, u8 *fan, void *depth)
{
    Vu0Vec *vf = vu0_regs.vf;

    /* C500 = the centre, C510 = the middle of the screen moved, C520 = 1 / size of the texture, C530 = colour;
     * C600 = the spokes along the axes and their moves, C610 = along the diagonals, S620 = 1 / w */
    VF_LQ("C500", &vf[12]);
    VF_LQ("C510", &vf[11]);
    VF_LQ("C520", &vf[24]);
    VF_LQ("C530", color);
    VF_LQ("C700", &vf[1]);
    VF_LQ("C710", &vf[18]);
    VF_LQ("C720", &vf[19]);
    VF_LQ("C730", &vf[16]);
    VF_LS("S600", &vf[17].f[0]);
    VF_LS("S601", &vf[15].f[1]);
    VF_LS("S620", &vu0_regs.q);
    VF("vscl.p C700, C700, S620\n\tvadd.p C510, C510, C700\n\tvscl.p C602, C710, S620\n\tvscl.p C612, C720, S620\n\tvmov.p C610, C730\n\tvf2iz.q C530, C530, 0");
    VF_SQ("C510", &vf[11]);
    /* a corner = the centre + the spoke with the signs of side, and its texture coordinates */
#define CORNER(spoke, side) \
    VF("vmov.q C700, C6" spoke "0" side "\n\tvmov.q C710, C500\n\tvadd.p C710, C710, C700\n\tvsub.p C720, C710, C510\n\tvadd.p C720, C720, C702\n\tvmul.p C720, C720, C520\n\t" \
       "vmov.p C722, C722[1,0]\n\tvf2iz.q C710, C710, 4"); \
    VF_SQ("C530", fan + 16); \
    VF_SQ("C720", fan + 32); \
    VF_SQ("C710", fan + 48); \
    fan += 48
    CORNER("0", "[0,0,0,0]");
    VF("vzero.s S533");
    CORNER("0", "[0,y,0,w]");
    CORNER("1", "[x,y,z,w]");
    CORNER("0", "[x,0,z,0]");
    CORNER("1", "[x,-y,z,-w]");
    CORNER("0", "[0,-y,0,-w]");
    CORNER("1", "[-x,-y,-z,-w]");
    CORNER("0", "[-x,0,-z,0]");
    CORNER("1", "[-x,y,-z,w]");
    CORNER("0", "[0,y,0,w]");
#undef CORNER
    VF_SQ("C500", depth);
}

static inline void ovl_trace_triangle(const void *v0, const void *v1, const void *v2, float *best, s32 *hit, int nearest, void *out)
{
    float t;

    /* C500, C510, C520 = the corners, C400, C410, C420 = the sides, C530 = normal, C430 = the point; the dot products with it say the side */
    VF_LQ("C500", v0);
    VF_LQ("C510", v1);
    VF_LQ("C520", v2);
    VF_LQ("C600", &vu0_regs.vf[1]);
    VF_LQ("C610", &vu0_regs.vf[2]);
    VF("vsub.t C400, C510, C500\n\tvsub.t C410, C520, C510\n\tvsub.t C420, C500, C520\n\tvcrsp.t C530, C400, C410\n\t"
       "vdot.t S720, C530, C610\n\tvdot.t S721, C530, C500\n\tvsub.s S720, S720, S721\n\tvdot.t S721, C530, C600");
    t = vu0m_div(VF_OUT("S720"), VF_OUT("S721"));
    VF_IN("S720", t);
    VF("vscl.t C700, C600, S720");
    VF_CLAMP3("C700", "C730");
    VF("vsub.t C430, C610, C700\n\t"
       "vsub.t C700, C430, C510\n\tvcrsp.t C710, C400, C700\n\tvdot.t S720, C530, C710\n\t"
       "vsub.t C700, C430, C520\n\tvcrsp.t C710, C410, C700\n\tvdot.t S721, C530, C710\n\t"
       "vsub.t C700, C430, C500\n\tvcrsp.t C710, C420, C700\n\tvdot.t S722, C530, C710\n\tvcmp.t LT, C720, C720[0,0,0]");
    if ((VF_CC() & 0x10) || (*best - t < 0.0f) == (nearest != 0)) {
        return;
    }
    *best = t;
    *hit = 1;
    VF_LM("6", &vu0_regs.vf[9]);
    VF("vone.s S433\n\tvtfm4.q C700, E600, C430");
    VF_SQ("C700", out);
}
