/* Helpers of the decomp's include/ffx/vu0_lib.h on the VFPU (see ../vu0_math.h). */

static inline void libvu0_normalize(void *dst, const void *src)
{
    VF_LQ("C700", src);
    VF_RLEN3("S710", "C700");
    VF("vscl.t C700, C700, S710\n\tvzero.s S703");
    VF_SQ("C700", dst);
}

static inline void libvu0_transpose(void *dst, const void *src)
{
    VF_LM("6", src);
    VF_SM_TURNED("6", dst);
}

static inline void libvu0_inverse_rigid(void *dst, const void *src)
{
    VF_LM("6", src);
    VF("vtfm3.t C700, M600, C630\n\tvmov.s S703, S633\n\tvneg.t C700, C700\n\tvzero.t C630\n\t"
       "vmov.q C500, R600\n\tvmov.q C510, R601\n\tvmov.q C520, R602\n\tvmov.q C530, C700");
    VF_SM("5", dst);
}

static inline void libvu0_div(void *dst, const void *src, float divisor)
{
    vu0m_scale_inv(dst, src, divisor, 4);
}

static inline void libvu0_div_xyz(void *dst, const void *src, float divisor)
{
    vu0m_scale_inv(dst, src, divisor, 3);
}

static inline void libvu0_lerp(void *dst, const void *lhs, const void *rhs, float weight)
{
    VF_LQ("C700", lhs);
    VF_LQ("C710", rhs);
    VF_IN("S720", weight);
    VF("vocp.s S721, S720\n\tvscl.q C700, C700, S720\n\tvscl.q C710, C710, S721\n\tvadd.q C700, C700, C710");
    VF_CLAMP4("C700", "C710");
    VF_SQ("C700", dst);
}

static inline void libvu0_lerp_xyz(void *dst, const void *lhs, const void *rhs, float weight)
{
    VF_LQ("C700", lhs);
    VF_LQ("C710", rhs);
    VF_IN("S720", weight);
    VF("vocp.s S721, S720\n\tvscl.t C700, C700, S720\n\tvscl.t C710, C710, S721\n\tvadd.t C700, C700, C710");
    VF_CLAMP3("C700", "C710");
    VF_SQ("C700", dst);
}

static inline void libvu0_translate(void *dst, const void *src, const void *offset)
{
    vu0_translate_matrix(dst, src, offset);
}

static inline void libvu0_copy_matrix(void *pa, const void *pb)
{
    VF_LM("6", pb);
    VF_SM("6", pa);
}

static inline void libvu0_itof4(void *dst, const void *src)
{
    vu0m_store_itof(dst, src, 4);
}

static inline void libvu0_itof0(void *dst, const void *src)
{
    vu0m_store_itof(dst, src, 0);
}

static inline void libvu0_unit_matrix(void *dst)
{
    vu0m_diagonal(dst, 1.0f, 1.0f, 1.0f);
}

static inline void libvu0_clamp(void *dst, const void *src, float lower, float upper)
{
    VF_LQ("C700", src);
    VF_IN("S710", lower);
    VF_IN("S720", upper);
    VF("vmax.q C700, C700, C710[x,x,x,x]\n\tvmin.q C700, C700, C720[x,x,x,x]");
    VF_SQ("C700", dst);
}

/* new: one point from C700, m = M600 */
VU0M_FAST void libvu0_project_c700(void *dst, int integerDepth)
{
    vu0m_project_c700();
    if (integerDepth) {
        VF("vf2iz.q C720, C710, 0\n\tvf2iz.p C720, C710, 4");
    } else {
        VF("vf2iz.q C720, C710, 4");
    }
    VF_SQ("C720", dst);
}

static inline void libvu0_m_project(void *dst, const Vu0Vec *m, const void *src, int integerDepth)
{
    VF_LM("6", m);
    VF_LQ("C700", src);
    libvu0_project_c700(dst, integerDepth);
}

static inline void libvu0_project_points(void *dst, const void *matrix, const void *src, int count, int integerDepth)
{
    VF_LM("6", matrix);
    do {
        VF_LQ("C700", src);
        libvu0_project_c700(dst, integerDepth);
        dst = (Vu0Vec *)dst + 1;
        src = (const Vu0Vec *)src + 1;
    } while (--count != 0);
}

static inline void libvu0_project_point(void *dst, const void *matrix, const void *src, int integerDepth)
{
    libvu0_m_project(dst, (const Vu0Vec *)matrix, src, integerDepth);
}

/* new: 0xC0 if one of C700.xyw is not positive or one of C710.xy not below 4096 */
VU0M_FAST int libvu0_flags_c700(void)
{
    VF("vfim.s S720, 4096\n\tvmov.s S702, S703\n\tvsub.p C710, C720[x,x], C710\n\tvmin.p C700, C700, C710\n\tvcmp.t LE, C700, C710[0,0,0]");
    return VF_CC() & 0x10 ? 0xC0 : 0;
}

static inline int libvu0_m_screen_flags(const void *p)
{
    VF_LQ("C700", p);
    VF("vmov.p C710, C700");
    return libvu0_flags_c700();
}

static inline int libvu0_clip_screen3(const void *a, const void *b, const void *c)
{
    VF_LQ("C700", a);
    VF_LQ("C710", b);
    VF_LQ("C730", c);
    VF("vmax.p C720, C700, C710\n\tvmin.q C700, C700, C710\n\tvmax.p C710, C720, C730\n\tvmin.q C700, C700, C730");
    return libvu0_flags_c700();
}

static inline int libvu0_m_all_outside(const void *lower, const void *upper, const void *matrix, const void *vertices, int count)
{
    VF_LM("6", matrix);
    VF_LQ("C500", lower);
    VF_LQ("C510", upper);
    VF("vmov.s S522, S503\n\tvmov.s S532, S513"); /* the limits of w */
    do {
        u32 above;

        VF_LQ("C700", vertices);
        VF("vtfm4.q C710, E600, C700\n\tvscl.p C520, C500, S713\n\tvscl.p C530, C510, S713\n\tvmov.s S712, S713\n\tvcmp.t LT, C520, C710");
        above = VF_CC();
        VF("vcmp.t LT, C710, C530");
        if (above & VF_CC() & 0x20) {
            return 0;
        }
        vertices = (const Vu0Vec *)vertices + 1;
    } while (--count != 0);
    return 1;
}

static inline void libvu0_cross(void *dst, const void *lhs, const void *rhs)
{
    VF_LQ("C700", lhs);
    VF_LQ("C710", rhs);
    VF("vcrsp.t C720, C700, C710\n\tvzero.s S723");
    VF_SQ("C720", dst);
}
