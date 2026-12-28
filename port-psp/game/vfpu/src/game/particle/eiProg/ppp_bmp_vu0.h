/* Helpers of the decomp's src/game/particle/eiProg/ppp_bmp_vu0.h on the VFPU (see include/vu0_math.h beside this folder): models with bump maps. */

static inline void pppBuildTextureGradient(const void *buf)
{
    const Vu0Vec *in = (const Vu0Vec *)buf;

    VF_LQ("C500", &in[0]);
    VF_LQ("C510", &in[1]);
    VF_LQ("C600", &in[2]);
    VF_LQ("C610", &in[3]);
    VF_LQ("C620", &in[4]);
    VF_RLEN2("S700", "C500");
    VF_RLEN2("S701", "C510");
    /* S710 = |edge1| / |edge0|, S711 = the cosine between them */
    VF("vdot.p S710, C510, C510\n\tvsqrt.s S710, S710\n\tvmul.s S710, S710, S700\n\tvmin.s S710, S710, S733\n\tvscl.p C500, C500, S700\n\tvscl.p C510, C510, S701\n\tvdot.p S711, C500, C510\n\t"
       "vi2f.t C600, C600, 0\n\tvi2f.t C610, C610, 0\n\tvi2f.q C620, C620, 0\n\t"
       "vmul.s S710, S710, S711\n\tvsub.t C610, C610, C620\n\tvscl.t C610, C610, S710");
    VF_CLAMP3("C610", "C700");
    VF("vadd.t C620, C620, C610\n\tvsub.t C620, C620, C600");
    VF_SQ("C620", &vu0_regs.vf[22]);
    vu0_regs.mac = in[1].f[1] - in[1].f[2] < 0.0f ? 0x40 : 0;
}

static inline void pppReverseTextureGradient(void)
{
    VF_LQ("C700", &vu0_regs.vf[22]);
    VF("vneg.t C700, C700");
    VF_SQ("C700", &vu0_regs.vf[22]);
}

static inline void pppStoreTextureNormal(void *buf)
{
    VF_LQ("C700", &vu0_regs.vf[22]);
    VF_RLEN3("S710", "C700");
    VF("vscl.t C700, C700, S710");
    VF_CLAMP3("C700", "C710");
    VF_SQ("C700", (u8 *)buf + 0x20);
}

static inline void keBmpSetup(const void *wk, const KeBmpReq *req)
{
    const Vu0Vec *w = (const Vu0Vec *)wk, *row = (const Vu0Vec *)req->mtx;
    Vu0Vec *vf = vu0_regs.vf;
    int i;

    VF("vfim.s S500, 4096\n\tvfim.s S501, 4096\n\tvfim.s S502, 0.5\n\tvfim.s S503, -1");
    VF_SQ("C500", &vf[22]);
    for (i = 0; i < 3; i++) {
        VF_LQ("C700", row + i);
        VF_RLEN3("S710", "C700");
        VF("vscl.t C700, C700, S710");
        VF_CLAMP3("C700", "C710");
        VF_SQ("C700", &vf[1 + i]);
    }
    vu0m_load4(&vf[16], req->proj);
    VF_LQ("C700", req->light);
    VF_LQ("C710", &w[15]);
    VF("vneg.q C700, C700\n\tvrcp.p C710, C710");
    VF_CLAMP2("C710", "C720");
    VF_SQ("C700", &vf[26]);
    VF_SQ("C710", &vf[4]);
    vu0m_copy(&vf[5], &w[0]);
    vu0m_load4(&vf[7], &w[2]);
    vu0m_copy(&vf[11], &w[6]);
    vu0m_copy(&vf[13], &w[8]);
    vu0m_copy(&vf[14], &w[9]);
    vu0m_copy(&vf[15], &w[10]);
    vu0m_copy(&vf[23], req->col);
    vu0m_copy(&vf[24], req->v1C);
}

static inline void keBmpLoadTextureTags(const void *wk)
{
    vu0m_copy(&vu0_regs.vf[6], (const u8 *)wk + 0x10);
    vu0m_copy(&vu0_regs.vf[12], (const u8 *)wk + 0x70);
}

/* new: C710 = the point C700 on the screen, S713 = its w before the division, S720 = 1 / w; M600 = $vf16-$vf19 */
#define KE_BMP_PROJECT() ({ VF("vone.s S703\n\tvtfm4.q C710, E600, C700"); VF_INV("S720", "S713"); VF("vscl.t C710, C710, S720"); VF_CLAMP3("C710", "C730"); })

/* new: *p = the point C700 on the screen in 28.4 fixed point, w = the bits of the number in last */
VU0M_FAST void ke_bmp_put(void *p, float last)
{
    KE_BMP_PROJECT();
    VF_IN("S713", last);
    VF("vf2iz.q C710, C710, 4");
    VF_SQ("C710", p);
}

static inline s32 keBmpLight(u8 *o, const KeBmpWork *wk, int i)
{
    const KeBmpVertexOut *out = &keBmpVertexOut[i];
    Vu0Vec *vf = vu0_regs.vf;

    VF_LQ("C500", wk->col[i]);
    VF_LQ("C510", &vf[23]);
    VF_LQ("C700", wk->nrm[i]);
    VF_LQ("C710", &vf[26]);
    VF("vmul.q C500, C500, C510\n\tvf2iz.q C520, C500, 0\n\tvi2f.q C700, C700, 12\n\tvdot.t S720, C700, C710\n\tvadd.s S720, S720, S720[1]\n\tvmul.s S720, S720, S720[1/2]\n\t"
       "vscl.q C500, C500, S720\n\tvf2iz.q C500, C500, 0");
    VF_SQ("C520", o + out->light[0]);
    VF_SQ("C520", o + out->light[1]);
    VF_SQ("C500", o + out->light[2]);
    VF_SQ("C700", &vf[27]);
    VF_LM("6", &vf[16]);
    VF_LQ("C700", wk->pos[i]);
    VF_LQ("C530", &vf[22]);
    VF("vi2f.t C700, C700, 1");
    KE_BMP_PROJECT();
    VF_SS("S713", &vf[29].f[3]);
    VF_SS("S720", &vu0_regs.q);
    VF("vsub.s S732, S713, S713[1]\n\tvmov.s S713, S523\n\tvsub.p C730, C530, C710\n\tvmin.p C730, C730, C710\n\tvmin.s S730, S730, S731\n\tvmin.s S730, S730, S732");
    VF_SQ("C710", &vf[30]);
    return VF_OUT("S730") > 0.0f ? 0 : 0xC0;
}

/* new: the second half of vertex i */
static inline void ke_bmp_emit(u8 *o, const KeBmpWork *wk, int i)
{
    const KeBmpVertexOut *out = &keBmpVertexOut[i];
    Vu0Vec *vf = vu0_regs.vf;

    VF_LQ("C700", &vf[30]);
    VF_SS("S702", &vf[25].f[i]);
    VF("vf2iz.q C700, C700, 4");
    VF_SQ("C700", o + out->screen[0]);
    VF_SQ("C700", o + out->screen[1]);
    VF_SQ("C700", o + out->screen[2]);

    VF_LQ("C500", wk->uv[i]);
    VF_LS("S710", &vu0_regs.q);
    VF("vi2f.q C500, C500, 12\n\tvscl.p C500, C500, S710\n\tvmov.s S502, S710");
    VF_SQ("C500", o + out->uv[0]);
    VF_SQ("C500", o + out->uv[1]);

    /* light direction in the frame (normal x face, face, normal) */
    VF_LQ("C600", &vf[27]);
    VF_LQ("C610", &vf[28]);
    VF_LQ("C620", &vf[26]);
    VF_LQ("C630", &vf[4]);
    VF("vcrsp.t C720, C600, C610\n\tvscl.t C720, C720, S620\n\tvscl.t C730, C610, S621\n\tvadd.t C720, C720, C730\n\tvscl.t C730, C600, S622\n\tvadd.t C720, C720, C730\n\t"
       "vmul.p C720, C720, C630\n\tvscl.p C720, C720, S710\n\tvadd.p C720, C720, C720\n\tvadd.p C500, C500, C720");
    VF_SQ("C500", o + out->bump);

    /* the marker: from the point along the normal */
    VF_LM("6", &vf[16]);
    VF_LQ("C510", wk->pos[i]);
    VF_LQ("C520", wk->nrm[i]);
    VF("vi2f.t C510, C510, 0\n\tvi2f.t C520, C520, 2\n\tvadd.t C700, C510, C520\n\tvone.s S703\n\tvtfm4.q C710, E600, C700");
    VF_INV("S720", "S713");
    VF("vscl.t C710, C710, S720\n\tvmov.s S713, S503\n\tvf2iz.q C710, C710, 4\n\tvfim.s S530, 128\n\tvf2iz.s S530, S530, 0\n\tvzero.t C531\n\tvmov.s S533, S530");
    VF_SQ("C710", o + out->marker[0]);
    VF_SQ("C530", o + out->marker[1]);
    VF_SQ("C530", o + out->marker[2]);
    VF("vmov.t C700, C510");
    ke_bmp_put(o + out->marker[3], 0.0f);
}

static inline s32 keBmpTriBegin(u8 *o, const KeBmpWork *wk, const void *tail)
{
    const Vu0Vec *vf = vu0_regs.vf;

    vu0m_copy(o + 0x000, &vf[5]);
    vu0m_copy(o + 0x010, &vf[12]);
    vu0m_copy(o + 0x020, &vf[7]);
    vu0m_copy(o + 0x030, &vf[8]);
    vu0m_copy(o + 0x040, &vf[9]);
    vu0m_copy(o + 0x050, &vf[10]);
    vu0m_copy(o + 0x0F0, &vf[13]);
    vu0m_copy(o + 0x100, &vf[6]);
    vu0m_copy(o + 0x110, &vf[11]);
    vu0m_copy(o + 0x1B0, &vf[14]);
    vu0m_copy(o + 0x1C0, &vf[15]);
    vu0m_copy(o + 0x1D0, &vf[6]);
    vu0m_copy(o + 0x270, tail);
    vu0m_copy(&vu0_regs.vf[28], wk->fn);
    return keBmpLight(o, wk, 0);
}

static inline void keBmpTriFinish(u8 *o, KeBmpWork *wk)
{
    const float *z = vu0_regs.vf[25].f;

    ke_bmp_emit(o, wk, 2);
    vu0m_copy(o + 0x350, o + keBmpVertexOut[2].marker[3]);
    ((s32 *)(o + 0x340))[0] = ((s32 *)(o + 0x360))[0] = 0;
    ((s32 *)(o + 0x340))[1] = ((s32 *)(o + 0x360))[1] = 128;
    ((s32 *)(o + 0x340))[2] = ((s32 *)(o + 0x360))[2] = 0;
    ((s32 *)(o + 0x340))[3] = ((s32 *)(o + 0x360))[3] = 128;
    VF_LQ("C700", wk->pos[2]);
    VF_LQ("C710", wk->fn);
    VF("vfim.s S720, 1024\n\tvi2f.t C700, C700, 0\n\tvscl.t C710, C710, S720\n\tvadd.t C700, C700, C710");
    ke_bmp_put(o + 0x370, 0.0f);
    VF_LS("S700", &z[0]);
    VF_LS("S701", &z[1]);
    VF_LS("S702", &z[2]);
    VF("vmin.s S701, S701, S700\n\tvmin.s S702, S702, S701\n\tvf2iz.t C700, C700, 4");
    VF_SS("S701", &wk->tw[1]);
    VF_SS("S702", &wk->tw[2]); /* the asm also overwrites tw[0] and tw[3] with left-over values */
}
#define KE_BMP_TRI_NEXT(clip, o, wk, emit, light, vertex) (ke_bmp_emit(o, wk, (vertex) - 1), (clip) = keBmpLight(o, wk, vertex))
