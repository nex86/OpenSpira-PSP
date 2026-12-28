/* Helpers of the decomp's src/game/abm/abm_vu0.h on the VFPU (see include/vu0_math.h beside this folder). */

#define VU0_ABM_PERSP_DIV_TO(dst, src, w) vu0m_scale_inv(dst, src, VU0M_RAW(w), 3)
#define VU0_ABM_FTOI4_XY(dst, src) \
    ({ VF_LQ("C700", src); VF("vf2iz.p C700, C700, 4"); VF_SQ("C700", dst); })
#define VU0_ABM_LENGTH_XYZ(len, v) VU0M_SET_RAW(len, vu0m_len3(v))
#define VU0_ABM_NORMALIZE_XYZ(len, v) VU0M_SET_RAW(len, vu0_normalize_xyz_vf8(v))

/* new: 0xC0 if x or y of the n points is not above vf4 or not below high; with w also if the first one's w is not above vf4's */
static inline u32 vu0m_abm_outside(const void *a, const void *b, const void *c, const void *d, u64 high, int n, int w)
{
    VF_LQ("C700", a);
    VF("vmov.p C710, C700");
    if (n > 1) {
        VF_LQ("C720", b);
        VF("vmin.p C700, C700, C720\n\tvmax.p C710, C710, C720");
        VF_LQ("C720", c);
        VF("vmin.p C700, C700, C720\n\tvmax.p C710, C710, C720");
        VF_LQ("C720", d);
        VF("vmin.p C700, C700, C720\n\tvmax.p C710, C710, C720");
    }
    VF_LQ("C720", &vu0_regs.vf[4]);
    VF_IN("S500", (u32)high);
    VF_IN("S501", (u32)(high >> 32));
    VF("vsub.p C500, C500, C710\n\tvsub.q C700, C700, C720\n\tvmin.p C700, C700, C500");
    if (w) {
        VF("vmov.s S702, S703\n\tvcmp.t LE, C700, C720[0,0,0]");
    } else {
        VF("vcmp.p LE, C700, C720[0,0]");
    }
    return VF_CC() & 0x10 ? 0xC0 : 0;
}

#define VU0_ABM_LOAD_LIMITS(lo, hi) (vu0m_copy(&vu0_regs.vf[4], lo), vu0m_copy(&vu0_regs.vf[5], hi))
#define VU0_ABM_CLIP_XY(flag, p, hi) ((flag) = vu0m_abm_outside(p, 0, 0, 0, hi, 1, 1))
#define VU0_ABM_RANGE_XY(flag, p, hi) ((flag) = vu0m_abm_outside(p, 0, 0, 0, hi, 1, 0))
#define VU0_ABM_RANGE_XY4(flag, a, b, c, d, hi) ((flag) = vu0m_abm_outside(a, b, c, d, hi, 4, 0))
