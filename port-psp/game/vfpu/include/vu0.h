/* Helpers of the decomp's include/vu0.h on the VFPU (see vu0_math.h beside this file). What is not here goes through vu0_math.h. */

static inline void VU0_LERP3_256(void *dst, const void *a, const void *b, const void *t)
{
    VF_LQ("C700", a);
    VF_LQ("C710", b);
    VF_LS("S720", t);
    VF("vfim.s S721, 0.00390625\n\tvmul.s S720, S720, S721\n\t" /* / 256 */
       "vsub.t C710, C710, C700\n\tvscl.t C710, C710, S720\n\tvadd.t C700, C700, C710");
    VF_S3("70", dst);
}

static inline void VU0_FTOI0_CLAMP255_SB(void *dst, int doff, const void *src, int soff)
{
    VF_LS("S700", (const u8 *)src + soff);
    VF("vf2iz.s S700, S700, 23\n\tvi2uc.q S710, C700");
    ((u8 *)dst)[doff] = (u8)VF_OUTI("S710");
}

static inline void VU0_ABM_FTOI4XY(void *dst, const void *src)
{
    VF_LQ("C700", src);
    vu0m_pack_xyzf_c700();
    VF_SQ("C710", dst);
}

/* new: x, y, z, w as integers with frac bits of fraction */
VU0M_FAST void vu0m_store_ints(void *dst, s32 x, s32 y, s32 z, int frac)
{
    VF_IN("S700", x);
    VF_IN("S701", y);
    if (__builtin_constant_p(z) && z == 0) {
        VF("vzero.s S702");
    } else {
        VF_IN("S702", z);
    }
    __asm__ volatile("vi2f.t C700, C700, %0\n\tvone.s S703" : : "i"(frac));
    VF_SQ("C700", dst);
}

#define VU0_ABM_PACK_XYZ1(dst, rec) \
    vu0m_store_ints(dst, ((const s16 *)(rec))[0], ((const s16 *)(rec))[1], ((const s16 *)(rec))[2], 0)
#define VU0_ABM_PACK_XY_OFS(dst, rec, ofs) \
    vu0m_store_ints(dst, ((const s16 *)(rec))[0] + ((const s16 *)(ofs))[0], ((const s16 *)(rec))[1] + ((const s16 *)(ofs))[1], 0, 0)
#define VU0_ABM_PACK_XY_FIX12(dst, src) \
    vu0m_store_ints(dst, ((const s16 *)(src))[0], ((const s16 *)(src))[1], 0, 12)
#define VU0_ABM_XFORM_XY4(dst, src) \
    ({ VF_LM("6", &vu0_regs.vf[28]); VF_IN("S700", (s32)((const s16 *)(src))[0]); VF_IN("S701", (s32)((const s16 *)(src))[1]); \
       VF("vi2f.p C700, C700, 4\n\tvzero.s S702\n\tvone.s S703\n\tvtfm4.q C710, E600, C700"); VF_SQ("C710", dst); })

static inline void vu0m_morph_s16_point(s16 *out, const s16 *a, const s16 *b, float t)
{
    VF_IN("S700", (s32)a[0]);
    VF_IN("S701", (s32)a[1]);
    VF_IN("S702", (s32)a[2]);
    VF_IN("S710", (s32)b[0]);
    VF_IN("S711", (s32)b[1]);
    VF_IN("S712", (s32)b[2]);
    VF_IN("S720", t);
    VF("vi2f.t C700, C700, 0\n\tvi2f.t C710, C710, 0\n\tvsub.t C710, C710, C700\n\tvscl.t C710, C710, S720\n\t"
       "vadd.t C700, C700, C710\n\tvf2iz.t C700, C700, 0");
    out[0] = (s16)VF_OUTI("S700");
    out[1] = (s16)VF_OUTI("S701");
    out[2] = (s16)VF_OUTI("S702");
}

static inline void VU0_KE_SCALE_XYZ(void *dst, const void *src, float f)
{
    VF_LQ("C700", src);
    VF_IN("S710", f);
    vu0m_scale_c700(3, __builtin_constant_p(f) && f <= 1.0f && f >= -1.0f);
    VF_S3("70", dst);
}

static inline void VU0_KE_FTOI0_SB4(void *dst, const void *src)
{
    VF_LQ("C700", src);
    VF("vf2iz.q C700, C700, 0");
    ((u8 *)dst)[0] = (u8)VF_OUTI("S700");
    ((u8 *)dst)[1] = (u8)VF_OUTI("S701");
    ((u8 *)dst)[2] = (u8)VF_OUTI("S702");
    ((u8 *)dst)[3] = (u8)VF_OUTI("S703");
}

static inline void VU0_TAIL_AXES_POS(const void *f)
{
    Vu0Vec *vf = vu0_regs.vf;

    VF_LQ("C700", &vf[2]);
    VF_LQ("C710", &vf[3]);
    VF_LQ("C720", &vf[6]);
    VF_LQ("C730", &vf[7]);
    VF_LS("S500", f);
    VF("vscl.t C700, C720, S500\n\tvscl.t C710, C730, S500");
    VF_CLAMP3("C700", "C720");
    VF_CLAMP3("C710", "C720");
    VF_SQ("C700", &vf[2]);
    VF_SQ("C710", &vf[3]);
    vu0m_apply_point(&vf[5], &vf[10], &vf[29]);
}

static inline void VU0_TAIL_ROLL_AXES(const void *sc)
{
    Vu0Vec *vf = vu0_regs.vf;

    VF_LQ("C700", &vf[2]);
    VF_LQ("C710", &vf[3]);
    VF_LQ("C720", sc);
    VF("vscl.q C500, C700, S721\n\tvscl.q C510, C710, S720\n\tvscl.q C520, C710, S721\n\tvscl.q C530, C700, S720\n\t"
       "vadd.q C700, C500, C510\n\tvsub.q C710, C520, C530");
    VF_SQ("C700", &vf[2]);
    VF_SQ("C710", &vf[3]);
}

static inline void VU0_TAIL_STORE(void *buf)
{
    VF_LM("6", &vu0_regs.vf[2]);
    VF_SM("6", (Vu0Vec *)buf + 12);
    vu0m_copy((Vu0Vec *)buf + 16, &vu0_regs.vf[26]);
    vu0m_copy((Vu0Vec *)buf + 17, &vu0_regs.vf[27]);
    vu0m_copy((Vu0Vec *)buf + 18, &vu0_regs.vf[28]);
}

#define VU0_TAIL_LERP(t) \
    ({ VF_LQ("C700", &vu0_regs.vf[27]); VF_LQ("C710", &vu0_regs.vf[28]); VF_LS("S720", t); \
       VF("vscl.q C700, C700, S720\n\tvadd.q C700, C700, C710"); VF_SQ("C700", &vu0_regs.vf[29]); })
#define VU0_TAIL_NEXT(p) \
    ({ VF_LQ("C700", &vu0_regs.vf[26]); VF_LQ("C710", p); VF("vsub.q C720, C710, C700"); \
       VF_SQ("C700", &vu0_regs.vf[28]); VF_SQ("C710", &vu0_regs.vf[26]); VF_SQ("C720", &vu0_regs.vf[27]); })

/* new: C700 = (length of C700.xyz, y * y, z * z, w) */
VU0M_FAST void vu0m_squares_c700(void)
{
    VF("vdot.t S710, C700, C700\n\tvmul.t C700, C700, C700\n\tvsqrt.s S700, S710");
}

static inline void VU0_TAIL_SEG_LENGTH(void *len)
{
    VF_LQ("C700", &vu0_regs.vf[27]);
    vu0m_squares_c700();
    VF_SQ("C700", len);
}

static inline void YIR_CULL_XFORM(const void *pos, const void *rad, const void *scale, void *c, void *r)
{
    VF_LM("6", &vu0_regs.vf[1]);
    VF_LQ("C700", pos);
    VF_LQ("C720", rad);
    VF_LS("S730", scale);
    VF("vtfm4.q C710, E600, C700\n\tvscl.q C720, C720, S730\n\tvabs.p C710, C710");
    VF_CLAMP4("C720", "C700");
    VF_SQ("C710", &vu0_regs.vf[5]);
    VF_SQ("C710", c);
    VF_SQ("C720", r);
}

static inline void YIR_VF5_LENGTH(void *out)
{
    VF_LQ("C700", &vu0_regs.vf[5]);
    vu0m_squares_c700();
    VF("vadd.s S701, S701, S702");
    VF_SQ("C700", &vu0_regs.vf[5]);
    VF_SQ("C700", out);
}

#define VU0_DIV_XYZ_INPLACE(v, div) vu0m_scale_inv(v, v, div, 3)
#define MMI_ZERO_MAT4(m) vu0m_zero(m, 64)

static inline void VU0_WEIGHTED_BLEND_XYZ(void *dst, const void *a, const void *b, float weightA, float weightB)
{
    VF_LQ("C700", a);
    VF_LQ("C710", b);
    VF_IN("S720", weightA);
    VF_IN("S721", weightB);
    VF("vadd.s S722, S720, S721");
    VF_INV("S722", "S722");
    VF("vscl.t C700, C700, S721\n\tvscl.t C710, C710, S720\n\tvadd.t C700, C700, C710\n\tvscl.t C700, C700, S722");
    VF_CLAMP3("C700", "C710");
    VF_SQ("C700", dst);
}

static inline void vu0_apply_basis_vf4(void *dst, const void *m, const void *v)
{
    const Vu0Vec *row = (const Vu0Vec *)m;

    VF_LQ("C600", row);
    VF_LQ("C610", row + 1);
    VF_LQ("C620", row + 2);
    VF_LQ("C700", v);
    VF("vzero.q C630\n\tvtfm4.q C710, E600, C700");
    VF_SQ("C710", dst);
}

static inline void vu0_normalize_step(void *next)
{
    VF_LQ("C700", &vu0_regs.vf[4]);
    VF_IN("S710", vu0_regs.q);
    VF_INV("S710", "S710");
    vu0m_scale_c700(3, 0);
    VF_LQ("C710", next);
    VF("vzero.s S703");
    VF_SQ("C710", &vu0_regs.vf[4]);
    VF_SQ("C700", (u8 *)next - 16);
}

#define VU0_MUL_ADD_XYZ_VF10(dst, a, b) \
    ({ VF_LQ("C700", a); VF_LQ("C710", b); VF("vmul.t C700, C700, C710\n\tvadd.t C710, C710, C700"); VF_SQ("C710", dst); })

static inline void vu0_scale_basis_vf9(void *dst, const void *src, const void *s)
{
    const Vu0Vec *in = (const Vu0Vec *)src;
    Vu0Vec *out = (Vu0Vec *)dst;

    VF_LQ("C600", in);
    VF_LQ("C610", in + 1);
    VF_LQ("C620", in + 2);
    VF_LQ("C700", s);
    VF("vscl.t C600, C600, S700\n\tvscl.t C610, C610, S701\n\tvscl.t C620, C620, S702");
    VF_CLAMP3("C600", "C710");
    VF("vmin.t C610, C610, C710\n\tvmax.t C610, C610, C710[-x,-y,-z]\n\tvmin.t C620, C620, C710\n\tvmax.t C620, C620, C710[-x,-y,-z]");
    VF_SQ("C600", out);
    VF_SQ("C610", out + 1);
    VF_SQ("C620", out + 2);
}

static inline void vu0_length_xyz_to(void *out, const void *v)
{
    VF_LQ("C700", v);
    vu0m_squares_c700();
    VF_SQ("C700", out);
}

#define VU0_DISTANCE_XYZ_VF9(out, a, b) ((out) = vu0m_distance(a, b))

/* new */
VU0M_FAST float vu0m_distance(const void *a, const void *b)
{
    VF_LQ("C700", a);
    VF_LQ("C710", b);
    VF("vsub.t C700, C710, C700\n\tvdot.t S700, C700, C700\n\tvsqrt.s S700, S700");
    return VF_OUT("S700");
}

static inline float vu0_normalize_xyz_vf8(void *v)
{
    VF_LQ("C700", v);
    VF("vdot.t S720, C700, C700\n\tvsqrt.s S721, S720");
    VF_RLEN3("S710", "C700");
    VF("vscl.t C700, C700, S710");
    VF_SQ("C700", v);
    return VF_OUT("S721");
}

static inline int vu0m_clip_flags(const Vu0Vec *m, const void *v)
{
    u32 over, under;

    VF_LM("6", m);
    VF_LQ("C700", v);
    VF("vtfm4.q C710, E600, C700\n\tvabs.s S720, S713\n\tvcmp.t GT, C710, C720[x,x,x]");
    over = VF_CC() & 7;
    VF("vcmp.t LT, C710, C720[-x,-x,-x]");
    under = VF_CC() & 7;
    over = (over & 1) | (over & 2) << 1 | (over & 4) << 2;
    under = (under & 1) | (under & 2) << 1 | (under & 4) << 2;
    return over | under << 1;
}

static inline void vu0_ribbon_basis(const void *d, void *basis, const void *pos)
{
    VF_LQ("C700", d);
    VF_LQ("C630", pos);
    VF_RLEN2("S710", "C700");
    VF("vscl.p C700, C700, S710\n\tvzero.q C600\n\tvidt.q C620\n\tvzero.q C610\n\tvmov.p C600, C700\n\tvmov.p C610, C700[y,-x]");
    VF_SM("6", basis);
}

static inline void VU0_UNIT_MATRIX_VF4(void *m)
{
    vu0m_diagonal(m, 1.0f, 1.0f, 1.0f);
}

static inline void vu0_translate_matrix(void *dst, const void *src, const void *t)
{
    VF_LM("6", src);
    VF_LQ("C700", t);
    VF("vadd.t C630, C630, C700");
    VF_SM("6", dst);
}

static inline void vu0_mul_matrix33(void *dst, const void *m, const void *a)
{
    VF_LM("6", m);
    VF_LM("5", a);
    VF("vzero.q C630\n\tvmmul.q M400, M600, M500\n\tvmov.q C430, C530");
    VF_SM("4", dst);
}

static inline void vu0_project_point_ftoi4(void *dst, const void *m, const void *v)
{
    VF_LM("6", m);
    VF_LQ("C700", v);
    VF("vone.s S703");
    vu0m_project_c700();
    VF("vf2iz.q C710, C710, 4");
    VF_SQ("C710", dst);
}

static inline void vu0_normalize_basis(void *dst, const void *src)
{
    const Vu0Vec *in = (const Vu0Vec *)src;
    Vu0Vec *out = (Vu0Vec *)dst;

    VF_LQ("C600", in);
    VF_LQ("C610", in + 1);
    VF_LQ("C620", in + 2);
    VF_RLEN3("S710", "C600");
    VF_RLEN3("S711", "C610");
    VF_RLEN3("S712", "C620");
    VF("vscl.t C600, C600, S710\n\tvscl.t C610, C610, S711\n\tvscl.t C620, C620, S712");
    VF_SQ("C600", out);
    VF_SQ("C610", out + 1);
    VF_SQ("C620", out + 2);
}

static inline void vu0_scale_vec3_vf30(void *dst, const void *src, float s)
{
    VU0_KE_SCALE_XYZ(dst, src, s);
}

static inline void vu0_direction(void *dst, const void *a, const void *b)
{
    VF_LQ("C700", a);
    VF_LQ("C710", b);
    VF("vsub.t C710, C710, C700\n\tvone.s S713");
    VF_SQ("C710", dst);
}

static inline float vu0_distance_xyz_gpr(const void *a, const void *b)
{
    return vu0m_distance(a, b);
}

#define RC_VEC4_SCALE_VF31(a, f) vu0m_scale(&vu0_regs.vf[31], a, f, 4)

static inline void vu0_normalize_length(void)
{
    vu0_regs.q = vu0m_len3(&vu0_regs.vf[4]);
}
