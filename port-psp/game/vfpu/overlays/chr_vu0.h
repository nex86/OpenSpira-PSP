/* Helpers of the decomp's overlays/chr_vu0.h on the VFPU (see include/vu0_math.h beside this folder): figures with fog below a height. */

static inline void chrInitState(ChrSpr *spr, const void *setup, unsigned long long clampMask, const void *projection, const void *scale,
                                const void *color, const float *fog, const void *lightColors, const void *lightDirections)
{
    const u8 *in = (const u8 *)setup, *lights = (const u8 *)lightColors, *directions = (const u8 *)lightDirections;
    Vu0Vec *vf = vu0_regs.vf;
    unsigned long long clamp;

    vu0m_copy(spr->cur, in);
    vu0m_copy(spr->cur + 0x20, in + 0x20);
    vu0m_copy(spr->cur + 0x30, in + 0x30);
    vu0m_copy(spr->cur + 0x10, in + 0x40);
    __builtin_memcpy(&clamp, in + 0x40, sizeof(clamp));
    clamp &= clampMask;
    __builtin_memcpy(spr->cur + 0x10, &clamp, sizeof(clamp));
    spr->cur += 0x40;

    VF_LM("6", projection);
    VF_LQ("C700", scale);
    VF("vscl.t C700, C700, S703\n\tvscl.q C600, C600, S700\n\tvscl.q C610, C610, S701\n\tvscl.q C620, C620, S702");
    VF_SM("6", spr->vu0_state);
    VF_LS("S710", fog);
    VF_LS("S711", fog + 1);
    VF("vsub.s S712, S710, S711");
    VF_INV("S712", "S712");
    VF("vzero.s S713\n\tvfim.s S720, 4096\n\tvfim.s S721, 4096\n\tvfim.s S722, 0.5\n\tvfim.s S723, -1");
    VF_SQ("C710", &vf[10]);
    VF_SQ("C720", &vf[23]);
    vu0m_copy(&vf[5], &spr->gif_tag);
    vu0m_copy(&vf[7], &spr->fog_tex0);
    VF_LQ("C700", color);
    VF("vfim.s S710, 255\n\tvfim.s S711, 128\n\tvmul.q C700, C700, C710[x,x,x,y]");
    VF_SQ("C700", &vf[4]);
    VF_LM("6", lights);
    VF_SQ("C600", &vf[1]);
    VF_SQ("C610", &vf[2]);
    VF_SQ("C620", &vf[3]);
    VF_SQ("C630", spr->vu0_state + 0x70);
    vu0m_copy(spr->vu0_state + 0x80, directions);
    vu0m_copy(spr->vu0_state + 0x90, directions + 0x10);
    vu0m_copy(spr->vu0_state + 0xA0, directions + 0x20);
}

/* new: one pass: C400 to C420 = the corners' places with 1 / w, C300 to C320 = their colours, C330 = the weights, S430 = the alpha */
static inline void chrPass(ChrSpr *spr, const void *texture)
{
    u8 *p = spr->cur;

    vu0m_copy(p, &vu0_regs.vf[5]);
    vu0m_copy(p + 0x10, texture);
#define CORNER(i, at) \
    VF_LQ("C700", &spr->st[i]); \
    VF("vi2f.q C700, C700, 12\n\tvscl.p C700, C700, S4" #i "3\n\tvmov.s S702, S4" #i "3\n\tvmov.q C710, C3" #i "0\n\tvmul.s S713, S430, S33" #i "\n\tvf2iz.q C710, C710, 0\n\t" \
       "vf2iz.t C720, C4" #i "0, 4\n\tvzero.s S723"); \
    VF_SQ("C700", p + (at)); \
    VF_SQ("C710", p + (at) + 0x10); \
    VF_SQ("C720", p + (at) + 0x20)
    CORNER(0, 0x20);
    CORNER(1, 0x50);
    CORNER(2, 0x80);
#undef CORNER
    spr->cur = p + 0xB0;
}

static inline void chrDrawTriangle(ChrSpr *spr, const ChrTri *triangle, const u8 *normals)
{
    const float start = vu0_regs.vf[10].f[0], end = vu0_regs.vf[10].f[1], y0 = spr->vtx[0].y, y1 = spr->vtx[1].y, y2 = spr->vtx[2].y;

    VF_LM("6", &vu0_regs.vf[16]);
    VF_LQ("C730", &vu0_regs.vf[23]);
    VF("vmov.p C500, C730");
    /* not drawn unless w > 1 and x and y are within the screen */
#define CORNER(i) \
    VF_LQ("C700", &spr->vtx[i]); \
    VF("vone.s S703\n\tvtfm4.q C710, E600, C700\n\tvsub.s S722, S713, S713[1]"); \
    VF_INV("S713", "S713"); \
    VF("vscl.t C4" #i "0, C710, S713\n\tvmov.s S4" #i "3, S713\n\tvsub.p C720, C500, C4" #i "0\n\tvmin.p C720, C720, C4" #i "0\n\tvmin.s S720, S720, S721\n\tvmin.s S720, S720, S722"); \
    if (!(VF_OUT("S720") > 0.0f)) { \
        return; \
    }
    CORNER(0)
    CORNER(1)
    CORNER(2)
#undef CORNER
    VF("vsub.p C700, C410, C400\n\tvsub.p C710, C420, C410\n\tvdet.p S720, C700, C710");
    if (!(VF_OUT("S720") < 0.0f)) {
        return;
    }
    /* the colours: the ambient light and the three lights by the angle, 0 to 1, times the model's colour */
    VF_LQ("C600", &vu0_regs.vf[1]);
    VF_LQ("C610", &vu0_regs.vf[2]);
    VF_LQ("C620", &vu0_regs.vf[3]);
    VF_LQ("C630", spr->vu0_state + 0x70);
    VF_LQ("C500", spr->vu0_state + 0x80);
    VF_LQ("C510", spr->vu0_state + 0x90);
    VF_LQ("C520", spr->vu0_state + 0xA0);
    VF_LQ("C430", &vu0_regs.vf[4]);
#define CORNER(i, n) \
    VF_LQ("C700", normals + 16 * (n)); \
    VF("vtfm3.t C710, M500, C700\n\tvmax.t C710, C710, C710[0,0,0]\n\tvone.s S713\n\tvtfm4.q C3" #i "0, E600, C710\n\tvsat0.t C3" #i "0, C3" #i "0\n\tvmul.t C3" #i "0, C3" #i "0, C430")
    CORNER(0, triangle->n0);
    CORNER(1, triangle->n1);
    CORNER(2, triangle->n2);
#undef CORNER
    VF("vmov.s S430, S433\n\tvone.q C330");
    if (y0 < start || y1 < start || y2 < start) {
        chrPass(spr, &spr->tex0);
        if (!(y0 > end || y1 > end || y2 > end)) {
            return;
        }
        VF_IN("S330", y0);
        VF_IN("S331", y1);
        VF_IN("S332", y2);
        VF_LQ("C700", &vu0_regs.vf[10]);
        VF("vsub.t C330, C330, C700[y,y,y]\n\tvscl.t C330, C330, S702\n\tvsat0.t C330, C330");
    }
    chrPass(spr, &vu0_regs.vf[7]);
}
