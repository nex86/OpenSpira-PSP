/* Helpers of the decomp's src/game/tk/tk_vu0.h on the VFPU (see include/vu0_math.h beside this folder). */

/* new: C710 = the sum of three or four points with the weights w */
VU0M_FAST void vu0m_tk_spline_c710(const void *w, const void *p, int count)
{
    const Vu0Vec *row = (const Vu0Vec *)p;

    if (count == 4) {
        VF_LM("6", row);
    } else {
        VF_LQ("C600", row);
        VF_LQ("C610", row + 1);
        VF_LQ("C620", row + 2);
        VF("vzero.q C630");
    }
    VF_LQ("C700", w);
    VF("vtfm4.q C710, E600, C700");
}

/* new: C710.xyz with length 1, w = 1 */
VU0M_FAST void vu0m_tk_store_unit_c710(void *out)
{
    VF_RLEN3("S700", "C710");
    VF("vscl.t C710, C710, S700\n\tvone.s S713");
    VF_SQ("C710", out);
}

static inline void tk_spline3_point(void *out, const void *w, const void *p)
{
    vu0m_tk_spline_c710(w, p, 3);
    VF_SQ("C710", out);
}

static inline void tk_spline3_tangent(void *out, const void *w, const void *p)
{
    vu0m_tk_spline_c710(w, p, 3);
    vu0m_tk_store_unit_c710(out);
}

static inline void tk_spline4_point(void *out, const void *w, const void *p)
{
    vu0m_tk_spline_c710(w, p, 4);
    VF_SQ("C710", out);
}

static inline void tk_spline4_tangent(void *out, const void *w, const void *p)
{
    vu0m_tk_spline_c710(w, p, 4);
    vu0m_tk_store_unit_c710(out);
}

static inline void tk_segment_measure(void)
{
    Vu0Vec *vf = vu0_regs.vf;

    VF_LQ("C700", &vf[4]);
    VF_LQ("C710", &vf[5]);
    VF_LQ("C720", &vf[6]);
    VF("vsub.t C720, C720, C710\n\tvsub.t C710, C710, C700\n\tvmov.q C730, C720\n\tvmul.t C730, C730, C730\n\tvdot.t S700, C720, C720\n\tvmov.s S730, S700");
    VF_SQ("C720", &vf[7]);
    VF_SQ("C710", &vf[8]);
    VF_SQ("C730", &vf[9]);
}

static inline void tk_segment_begin(const void *p, const void *a, const void *b, void *out)
{
    vu0m_copy(&vu0_regs.vf[4], p);
    vu0m_copy(&vu0_regs.vf[5], a);
    vu0m_copy(&vu0_regs.vf[6], b);
    tk_segment_measure();
    vu0m_copy(out, &vu0_regs.vf[9]);
}

static inline void tk_segment_parameter(void *out)
{
    VF_LQ("C700", &vu0_regs.vf[7]);
    VF_LQ("C710", &vu0_regs.vf[8]);
    VF_LS("S720", &vu0_regs.vf[9]);
    VF("vdot.t S721, C700, C710\n\tvmul.t C700, C700, C710");
    VF_INV("S720", "S720");
    VF("vmul.s S700, S721[-x], S720\n\tvsat0.s S700, S700");
    VF_SQ("C700", out);
}
