/* Helpers of the decomp's src/game/op/opu/opu_mdc_break_vu0.h on the VFPU (see include/vu0_math.h beside this folder). */

static inline int vu0m_mdc_break_piece(void *packet, const MdcBreakPiece *piece, const void *m, const void *bounds)
{
    const Vu0Vec *limit = (const Vu0Vec *)bounds;
    s32 *out = (s32 *)packet;

    if (piece->color >> 24 == 0) {
        return 0;
    }
    VF_LM("6", m);
    /* C500 to C520 = the corners, w = 1 / w */
#define CORNER(i) \
    VF_LQ("C700", piece->vertices[i]); \
    VF("vone.s S703\n\tvtfm4.q C5" #i "0, E600, C700"); \
    if (VF_OUT("S5" #i "3") <= 0.0f) { \
        return 0; \
    } \
    VF_INV("S5" #i "3", "S5" #i "3"); \
    VF("vscl.t C5" #i "0, C5" #i "0, S5" #i "3"); \
    VF_CLAMP3("C5" #i "0", "C710");
    CORNER(0)
    CORNER(1)
    CORNER(2)
#undef CORNER
    /* wholly outside the first limit, or partly outside the second, which the GS cannot draw: C610 = (x, y, z) of the first, S620 = the second */
    VF_LQ("C600", limit);
    VF_LS("S610", &limit[1].f[3]);
    VF_LS("S620", &limit[2].f[3]);
    VF("vmov.s S611, S610\n\tvmov.s S612, S603\n\tvmin.t C700, C500, C510\n\tvmax.t C710, C500, C510\n\tvmin.t C700, C700, C520\n\tvmax.t C710, C710, C520\n\t"
       "vsub.t C700, C700, C600\n\tvsub.t C710, C710, C600\n\tvadd.t C720, C710, C610\n\tvsub.t C730, C610, C700\n\tvmin.t C720, C720, C730\n\t"
       "vsub.p C710, C620[x,x], C710\n\tvadd.p C700, C700, C620[x,x]\n\tvmin.p C700, C700, C710\n\tvmin.p C720, C720, C700\n\tvmin.s S720, S720, S721\n\tvmin.s S720, S720, S722");
    if (VF_OUT("S720") < 0.0f) {
        return 0;
    }
    out[0] = piece->tex0[0];
    out[1] = piece->tex0[1];
    out[2] = 6; /* GS register TEX0_1 */
    out[3] = 0;
    VF_BYTES("C710", "S710", piece->color);
    VF("vf2iz.q C710, C710, 0");
#define CORNER(i, uv) \
    VF_LS("S700", &(uv)[0]); \
    VF_LS("S701", &(uv)[1]); \
    VF("vscl.p C700, C700, S5" #i "3\n\tvmov.s S702, S5" #i "3\n\tvzero.s S703\n\tvf2iz.t C720, C5" #i "0, 4\n\tvzero.s S723"); \
    VF_SQ("C700", out + 4 + 12 * (i)); \
    VF_SQ("C710", out + 8 + 12 * (i)); \
    VF_SQ("C720", out + 12 + 12 * (i))
    CORNER(0, piece->uv0);
    CORNER(1, piece->uv1);
    CORNER(2, piece->uv2);
#undef CORNER
    return 1;
}
