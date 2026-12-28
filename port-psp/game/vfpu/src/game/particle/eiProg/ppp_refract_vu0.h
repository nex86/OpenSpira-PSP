/* Helpers of the decomp's src/game/particle/eiProg/ppp_refract_vu0.h on the VFPU (see include/vu0_math.h beside this folder): refraction. */

static inline void PPP_REFRACT_INIT_VU0(const void *proj_mtx, const void *view_mtx, const void *req, const void *spr,
                                        const void *col0, const void *col1)
{
    const Vu0Vec *proj = (const Vu0Vec *)proj_mtx, *w = (const Vu0Vec *)spr;
    Vu0Vec *vf = vu0_regs.vf;

    VF_LQ("C700", &proj[3]);
    VF_LS("S700", &proj[0].f[0]);
    VF_LS("S701", &proj[1].f[1]);
    VF_LS("S720", (const u8 *)req + 0x20);
    VF("vscl.p C710, C700, S720");
    VF_SQ("C700", &vf[1]);
    VF_S2("71", &vf[13]);
    vu0m_copy(&vf[2], &proj[2]);
    vu0m_load4(&vf[16], view_mtx);
    vu0m_copy(&vf[5], &w[0]);
    vu0m_copy(&vf[6], &w[1]);
    vu0m_copy(&vf[8], &w[3]);
    vu0m_copy(&vf[10], &w[5]);
    VF_LQ("C710", &w[12]);
    VF("vfim.s S700, 4096\n\tvfim.s S701, 4096\n\tvfim.s S702, 0.0009765625\n\tvone.s S703\n\tvi2f.q C710, C710, 4");
    VF_SQ("C700", &vf[4]);
    VF_SQ("C710", &vf[12]);
    vu0m_copy(&vf[23], col0);
    vu0m_copy(&vf[24], col1);
}

static inline s32 pppRefractDrawTri(u8 *spr, u8 *pkt, int use_cache, int read_cache, int refract_mode, void *cache_ptr)
{
    Vu0Vec *vf = vu0_regs.vf, *cache = (Vu0Vec *)cache_ptr;

    /* M600 = the view matrix, C500 = $vf1, C510 = $vf2, C520 = $vf4; C400 to C420 = the corners in the view with their weight in w,
     * C300 to C320 = on the screen with the w before the division */
    VF_LM("6", &vf[16]);
    VF_LQ("C500", &vf[1]);
    VF_LQ("C510", &vf[2]);
    VF_LQ("C520", &vf[4]);
#define CORNER(i) \
    VF_LQ("C700", spr + 0x60 + (i) * 0x10); \
    VF("vi2f.t C700, C700, 0\n\tvone.s S703\n\tvtfm4.q C710, E600, C700\n\tvmov.q C720, C500\n\tvmul.p C720, C500, C710\n\tvscl.q C730, C510, S712\n\tvadd.q C720, C720, C730"); \
    VF_INV("S730", "S723"); \
    VF("vadd.s S713, S503, S730\n\tvmov.q C4" #i "0, C710\n\tvscl.t C3" #i "0, C720, S730\n\tvmov.s S3" #i "3, S723"); \
    VF_CLAMP3("C3" #i "0", "C710"); \
    VF("vsub.p C710, C520, C3" #i "0\n\tvmin.p C710, C710, C3" #i "0\n\tvsub.s S712, S3" #i "3, S712[1]\n\tvmin.s S710, S710, S711\n\tvmin.s S710, S710, S712"); \
    if (!(VF_OUT("S710") > 0.0f)) { \
        return 0xC0; \
    }
    CORNER(0)
    CORNER(1)
    CORNER(2)
#undef CORNER
    vu0m_copy(pkt + 0x10, &vf[5]);
    vu0m_copy(pkt + 0x20, &vf[6]);
    vu0m_copy(pkt + 0x30, &vf[8]);
    vu0m_copy(pkt + 0x40, &vf[10]);
    VF_LQ("C500", &vf[23]);
    VF_LQ("C510", &vf[13]);
    VF_LQ("C530", &vf[12]);
    VF_LQ("C430", &vf[15]);
    /* direction from the eye, bent into a texture offset around the screen position */
#define CORNER(i, at) \
    VF_LQ("C700", spr + 0x90 + (i) * 0x10); \
    VF("vmul.q C700, C700, C500\n\tvf2iz.q C700, C700, 0\n\tvf2iz.t C710, C3" #i "0, 4\n\tvzero.s S713"); \
    VF_SQ("C700", pkt + (at) + 0x10); \
    VF_SQ("C710", pkt + (at) + 0x20); \
    if (use_cache && read_cache) { \
        VF_LQ("C430", &cache[i]); \
    } else { \
        VF("vsub.t C700, C4" #i "0, C630"); \
        VF_RLEN3("S710", "C700"); \
        VF("vscl.t C700, C700, S710"); \
        if (refract_mode) { \
            VF("vscl.p C700, C700, S702"); \
        } \
        VF("vmul.p C700, C700, C510\n\tvscl.p C700, C700, S4" #i "3\n\tvadd.p C700, C700, C3" #i "0\n\tvsub.p C700, C700, C530\n\tvscl.p C430, C700, S522\n\tvone.s S432"); \
        if (use_cache) { \
            VF_SQ("C430", &cache[i]); \
        } \
    } \
    VF("vmov.s S432, S4" #i "3\n\tvscl.p C430, C430, S432"); \
    VF_SQ("C430", pkt + (at))
    CORNER(0, 0x50);
    CORNER(1, 0x80);
    CORNER(2, 0xB0);
#undef CORNER
    VF_SQ("C430", &vf[15]);
    /* spr[0xC8] = nearest z in 28.4 fixed point, the sort key */
    VF("vmov.s S701, S302\n\tvmin.s S701, S701, S312\n\tvmin.s S702, S701, S322");
    VF_IN("S703", ((const s32 *)(spr + 0x80))[3]);
    VF("vi2f.s S703, S703, 0\n\tvf2iz.q C700, C700, 4");
    VF_SQ("C700", spr + 0xC0);
    return 0;
}
