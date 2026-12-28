/* Helpers of the decomp's include/ffx/rc_vu0.h on the VFPU (see ../vu0_math.h). */

#define RC_VEC4_ITOF0(dst, src) vu0m_store_itof(dst, src, 0)
#define RC_VEC3_ADD_VF31(a, b) vu0m_add(&vu0_regs.vf[31], a, b, 3)
