/* Helpers of the decomp's include/ffx/vu0_sg.h on the VFPU (see ../vu0_math.h). */

#define VU0_SG_PERSPECTIVE_INDEXED(dst, indices, count, stride) \
    do { \
        const Vu0Vec *_pos = (const Vu0Vec *)g_SgVtexTable; \
        VF_LM("6", &vu0_regs.vf[4]); \
        do { \
            VF_LQ("C700", &_pos[*(const u16 *)(indices)]); \
            VF("vtfm4.q C710, E600, C700"); \
            VF_INV("S720", "S713"); \
            VF("vscl.q C710, C710, S720\n\tvf2iz.q C710, C710, 4"); \
            VF_SQ("C710", dst); \
            (indices) += (stride); \
            (dst) = (void *)((u8 *)(dst) + 16); \
        } while (--(count) != 0); \
    } while (0)
