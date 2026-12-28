/* Helpers of the decomp's src/game/battle/ms_vu0.h on the VFPU (see include/vu0_math.h beside this folder). */

#define MS_TRANSFORM(out, in) vu0m_apply(&vu0_regs.vf[out], &vu0_regs.vf[4], &vu0_regs.vf[in])

static inline void ms_normalize(void)
{
    VF_LQ("C700", &vu0_regs.vf[4]);
    VF_RLEN3("S710", "C700");
    VF("vscl.t C700, C700, S710");
    VF_SQ("C700", &vu0_regs.vf[4]);
}

#define MS_LOAD_DELTA_XYZ(a, b) vu0m_sub(&vu0_regs.vf[4], a, b, 3)

static inline void ms_load_direction(const void *a, const void *b, float scale)
{
    vu0m_sub(&vu0_regs.vf[4], a, b, 3);
    vu0_regs.vf[6].f[0] = scale;
}

static inline void ms_store_scaled(void *dst)
{
    vu0m_scale(dst, &vu0_regs.vf[4], vu0_regs.vf[6].f[0], 3);
}

static inline float ms_length_xyz(void)
{
    return vu0m_len3(&vu0_regs.vf[4]);
}

static inline float ms_length_xz(void)
{
    VF_LQ("C700", &vu0_regs.vf[4]);
    VF("vmov.s S710, S700\n\tvmov.s S711, S702\n\tvdot.p S700, C710, C710\n\tvsqrt.s S700, S700");
    return VF_OUT("S700");
}

static inline void ms_load_translation(const void *t)
{
    VF_LQ("C700", t);
    VF("vmidt.q M600\n\tvadd.q C630, C630, C700");
    VF_SM("6", &vu0_regs.vf[8]);
}

static inline void ms_store_translation(void *dst)
{
    vu0m_load4((Vu0Vec *)dst, &vu0_regs.vf[8]);
}

static inline void ms_project_point(void *out, const void *m, const void *v)
{
    VF_LM("6", m);
    VF_LQ("C700", v);
    vu0m_project_c700();
    VF_CLAMP3("C710", "C720");
    VF_SQ("C710", out);
}

/* new: a and b = numbers a and b of the four rows */
#define MS_TURN(a, b) \
    VF("vscl.q C500, " a ", S700\n\tvscl.q C510, " b ", S710\n\tvscl.q C520, " a ", S701\n\tvscl.q C530, " b ", S711\n\t" \
       "vadd.q " a ", C500, C510\n\tvadd.q " b ", C520, C530")

static inline void vu0m_ms_rotate_matrix(void *dst, const void *src, const float *s, const float *t, int a, int b)
{
    VF_LM("6", src);
    VF_LS("S700", &s[a]);
    VF_LS("S701", &s[b]);
    VF_LS("S710", &t[a]);
    VF_LS("S711", &t[b]);
    if (a == 1) {
        MS_TURN("R601", "R602");
    } else if (b == 2) {
        MS_TURN("R600", "R602");
    } else {
        MS_TURN("R600", "R601");
    }
    VF_SM("6", dst);
}

static inline void ms_polar_to_vector(const void *pitch, const void *yaw, float r)
{
    VF_LQ("C700", pitch);
    VF_LQ("C710", yaw);
    VF_IN("S720", r);
    VF("vscl.t C710, C710, S700\n\tvmov.s S711, S701\n\tvscl.t C710, C710, S720\n\tvzero.s S713");
    VF_CLAMP3("C710", "C720");
    VF_SQ("C710", &vu0_regs.vf[7]);
}

static inline void ms_add_origin(const void *o)
{
    vu0m_add(&vu0_regs.vf[7], &vu0_regs.vf[7], o, 3);
}

static inline void ms_sub_origin(const void *o)
{
    vu0m_sub(&vu0_regs.vf[6], &vu0_regs.vf[6], o, 4);
}

static inline void ms_store_vector_lengths(void *v, void *len)
{
    VF_LQ("C700", &vu0_regs.vf[6]);
    VF("vmov.s S720, S700\n\tvmov.s S721, S702\n\tvzero.q C710\n\tvdot.t S710, C700, C700\n\tvdot.p S711, C720, C720\n\tvsqrt.p C710, C710");
    VF_SQ("C700", v);
    VF_SQ("C710", len);
}

static inline void ms_scale_load(const void *v, const void *factors)
{
    vu0m_copy(&vu0_regs.vf[1], v);
    vu0m_copy(&vu0_regs.vf[3], factors);
}

static inline void ms_scale_sub_center(const void *center)
{
    VF_LQ("C700", center);
    VF_LQ("C710", &vu0_regs.vf[1]);
    VF("vsub.q C710, C710, C700");
    VF_SQ("C700", &vu0_regs.vf[2]);
    VF_SQ("C710", &vu0_regs.vf[1]);
}

static inline void ms_scale_store(void *v)
{
    VF_LQ("C700", &vu0_regs.vf[1]);
    VF_LQ("C710", &vu0_regs.vf[2]);
    VF_LQ("C720", &vu0_regs.vf[3]);
    VF("vmul.q C700, C700, C720\n\tvadd.q C700, C700, C710");
    VF_SQ("C700", v);
}

static inline void ms_div_xyzw(void *v, float s)
{
    vu0m_scale_inv(v, v, s, 4);
}

static inline void ms_cross(void *dst, const void *a, const void *b)
{
    VF_LQ("C700", a);
    VF_LQ("C710", b);
    VF("vcrsp.t C720, C700, C710\n\tvzero.s S723");
    VF_SQ("C720", dst);
}

static inline void ms_look_at(void *dst, const void *eye, const void *at, const void *up, const void *s, const void *t)
{
    Vu0Vec m[4];

    VF_LQ("C700", eye);
    VF_LQ("C710", at);
    VF_LQ("C720", up);
    VF("vsub.t C520, C710, C700"); /* to the front */
    VF_RLEN3("S710", "C520");
    VF("vscl.t C520, C520, S710\n\tvcrsp.t C500, C520, C720"); /* to the side */
    VF_RLEN3("S710", "C500");
    VF("vscl.t C500, C500, S710\n\tvcrsp.t C510, C520, C500"); /* up */
    VF_RLEN3("S710", "C510");
    VF("vscl.t C510, C510, S710\n\tvmidt.q M600\n\tvmov.t R600, C500\n\tvmov.t R601, C510\n\tvmov.t R602, C520\n\t"
       "vdot.t S630, C500, C700\n\tvdot.t S631, C510, C700\n\tvdot.t S632, C520, C700\n\tvneg.t C630, C630");
    VF_SM("6", m);
    MS_ROTATE_MATRIX_Z(dst, m, s, t);
}

static inline void ms_screen_matrix(void *dst, const void *scale, const void *origin, const void *center,
                                    const void *viewport, const void *aspect, const void *offset)
{
    VF_LQ("C500", scale);
    VF_LQ("C510", viewport);
    VF_LQ("C520", aspect);
    VF_LQ("C700", origin);
    VF_LQ("C710", center);
    VF_LQ("C720", offset);
    VF("vadd.p C700, C700, C710\n\tvadd.p C700, C700, C720\n\tvsub.p C700, C700, C510\n\tvone.s S703\n\t"
       "vscl.p C500, C500, S503\n\tvmul.p C500, C500, C522\n\tvrcp.p C530, C512\n\tvcst.p C710, VFPU_HUGE\n\tvmin.p C530, C530, C710\n\t"
       "vmax.p C530, C530, C710[-x,-y]\n\tvmul.p C500, C500, C530\n\t"
       "vmzero.q M600\n\tvmov.s S600, S500\n\tvmov.s S611, S501\n\tvmov.q C620, C700\n\tvmov.s S632, S502");
    VF_SM("6", dst);
}
