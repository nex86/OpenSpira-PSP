/* Helpers of the decomp's src/game/atel/atel_vu0.h on the VFPU (see include/vu0_math.h beside this folder). */

static inline void atel_snd_transform_end(void *a, void *b)
{
    vu0m_apply(&vu0_regs.vf[25], &vu0_regs.vf[16], b);
    vu0m_copy(a, &vu0_regs.vf[24]);
    vu0m_copy(b, &vu0_regs.vf[25]);
}

static inline void atel_snd_blend(const void *weights, void *out)
{
    VF_LQ("C700", &vu0_regs.vf[24]);
    VF_LQ("C710", &vu0_regs.vf[25]);
    VF_LQ("C720", weights);
    VF("vscl.t C700, C700, S720\n\tvscl.t C710, C710, S721\n\tvadd.t C700, C700, C710");
    VF_CLAMP3("C700", "C710");
    VF_SQ("C700", &vu0_regs.vf[24]);
    VF_SQ("C700", out);
}

static inline void atel_snd_distance_xz(void)
{
    VF_LQ("C700", &vu0_regs.vf[24]);
    VF("vmul.q C710, C700, C700\n\tvadd.s S700, S710, S712\n\tvsqrt.s S700, S700");
    VF_SQ("C710", &vu0_regs.vf[26]);
    vu0_regs.q = VF_OUT("S700");
}

static inline void atel_snd_distance_xyz(void)
{
    VF_LQ("C700", &vu0_regs.vf[24]);
    VF("vmul.q C710, C700, C700\n\tvdot.t S700, C700, C700\n\tvsqrt.s S700, S700");
    VF_SQ("C710", &vu0_regs.vf[26]);
    vu0_regs.q = VF_OUT("S700");
}

static inline void atel_snd_store_distance(void *out)
{
    vu0_regs.vf[26].f[0] = vu0_regs.q;
    vu0m_copy(out, &vu0_regs.vf[26]);
}
