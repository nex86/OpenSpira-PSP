/* Helpers of the decomp's src/game/op/op_md_c.h on the VFPU (see include/vu0_math.h beside this folder): faces of the
 * effects' models, vertices with a second row, and the four lights. Transform and faces of the others are in game/src/game/op/port_model.c. */

static inline int opMdBackFace(const ModelRenderScratch *scratch, int form, const Vu0Vec *p)
{
    s32 side;

    if (!(scratch->state.request.flags & MODEL_REQ_CULL_BACK)) {
        return 0;
    }
    VF_LQ("C700", &p[0]);
    VF_LQ("C710", &p[1]);
    VF_LQ("C720", &p[2]);
    VF("vsub.p C700, C700, C710\n\tvsub.p C720, C720, C710\n\tvdet.p S730, C700, C720\n\tvf2iz.s S730, S730, 4");
    side = VF_OUTI("S730");
    return form & MD_CLOCKWISE ? side <= 0 : side >= 0;
}

/* new: C500 and C510 = the lowest and the highest of the points, from the middle bounds[0]; S700, S701, S702 = the sizes inner, outer, depth */
VU0M_FAST void op_md_box(const Vu0Vec *p, int n, const Vu0Vec *bounds)
{
    int i;

    VF_LQ("C500", p);
    VF("vmov.t C510, C500");
    for (i = 1; i < n; i++) {
        VF_LQ("C710", &p[i]);
        VF("vmin.t C500, C500, C710\n\tvmax.t C510, C510, C710");
    }
    VF_LQ("C710", &bounds[0]);
    VF_LS("S700", &bounds[1].f[3]);
    VF_LS("S701", &bounds[2].f[3]);
    VF("vsub.t C500, C500, C710\n\tvsub.t C510, C510, C710\n\tvmov.s S702, S713\n\tvabs.t C700, C700");
}

static inline int opMdOutside(const Vu0Vec *p, int n, const Vu0Vec *bounds)
{
    op_md_box(p, n, bounds);
    VF("vadd.p C710, C510, C700[x,x]\n\tvsub.p C712, C700[x,x], C500\n\tvsub.p C720, C700[y,y], C510\n\tvadd.p C722, C500, C700[y,y]\n\t"
       "vadd.s S730, S512, S702\n\tvsub.s S731, S702, S502\n\tvmin.q C710, C710, C720\n\tvmin.p C710, C710, C730\n\tvcmp.q LT, C710, C710[0,0,0,0]");
    return VF_CC() >> 4 & 1;
}

/* new: a corner of the face reaches out of the inner size or the depth */
VU0M_FAST int op_md_crosses(const Vu0Vec *p, int n, const Vu0Vec *bounds)
{
    op_md_box(p, n, bounds);
    VF("vneg.t C500, C500\n\tvmax.t C510, C510, C500\n\tvcmp.t GT, C510, C700[x,x,z]");
    return VF_CC() >> 4 & 1;
}

static inline Vu0Vec opMdBytes(u32 v)
{
    Vu0Vec r;

    VF_BYTES("C700", "S710", v);
    VF_SQ("C700", &r);
    return r;
}

/* new: as opMdFaceColor below, in C700 */
VU0M_FAST void op_md_face_color(const ModelRenderScratch *scratch, int form, const OpMdFace *face, int k, const Vu0Vec *rows)
{
    if (form & MD_PRIM_COLOR) {
        VF_LQ("C700", &scratch->adTag);
    } else {
        VF_BYTES("C700", "S710", form & MD_FLAT ? 0x80808080U : face->color[k]);
    }
    if ((form & MD_LIT) == MD_LIT) {
        VF_LQ("C710", &rows[face->n[k]]);
        VF("vmul.t C700, C700, C710");
    }
    VF_LQ("C710", &scratch->state.shading.color);
    VF("vmul.q C700, C700, C710");
    if (form & MD_FOG) {
        VF_LS("S710", &rows[face->v[k]].f[2]);
        VF("vscl.q C700, C700, S710");
    }
    VF_LQ("C710", &scratch->state.shading.specular);
    VF("vfim.s S720, 255\n\tvadd.q C700, C700, C710\n\tvmin.q C700, C700, C720[x,x,x,x]\n\tvmax.q C700, C700, C700[0,0,0,1]");
}

static inline Vu0Vec opMdFaceColor(const ModelRenderScratch *scratch, int form, const OpMdFace *face, int k, const Vu0Vec *rows)
{
    Vu0Vec color;

    op_md_face_color(scratch, form, face, k, rows);
    VF_SQ("C700", &color);
    return color;
}

/* new: as opMdFaceUv below, in C700 */
VU0M_FAST void op_md_face_uv(const ModelRenderScratch *scratch, int form, const OpMdFace *face, int k, int isSigned)
{
    if ((form & MD_ENV) == MD_ENV) {
        /* the original gives the fourth corner of a quad the coordinates of the third */
        VF_LQ("C700", &(*(const Vu0Vec *const *)((const u8 *)scratch + MD_ENV_TABLE))[face->n[k == 3 ? 2 : k]]);
        VF("vi2f.p C700, C700, 12");
    } else if (isSigned) {
        VF_IN("S700", face->uv[k]);
        VF("vs2i.s C700, S700\n\tvi2f.p C700, C700, 28");
    } else {
        VF_IN("S700", face->uv[k]);
        VF("vus2i.s C700, S700\n\tvi2f.p C700, C700, 27");
    }
    VF_LQ("C710", scratch->state.shading.uvScroll);
    VF("vi2f.t C710, C710, 12\n\tvone.s S702\n\tvadd.t C700, C700, C710\n\tvzero.s S703");
}

static inline Vu0Vec opMdFaceUv(const ModelRenderScratch *scratch, int form, const OpMdFace *face, int k, int isSigned)
{
    Vu0Vec uv;

    op_md_face_uv(scratch, form, face, k, isSigned);
    VF_SQ("C700", &uv);
    return uv;
}

/* new: a corner of a packet: [texture coordinates,] color, position p with 4 bits of fraction and the word last. S612 = the z as in the packet. Returns the end */
VU0M_FAST u8 *op_md_put_corner(u8 *out, const ModelRenderScratch *scratch, int form, const OpMdFace *face, int k, const Vu0Vec *p, const Vu0Vec *rows, u32 last)
{
    VF_LQ("C600", p);
    if (form & MD_TEX) {
        op_md_face_uv(scratch, form, face, k, 1);
        VF("vscl.t C700, C700, S603");
        VF_CLAMP3("C700", "C710");
        VF_SQ("C700", out);
        out += 0x10;
    }
    op_md_face_color(scratch, form, face, k, rows);
    VF("vf2iz.q C700, C700, 0\n\tvf2iz.t C610, C600, 4");
    VF_SQ("C700", out);
    VF_IN("S613", last);
    VF_SQ("C610", out + 0x10);
    return out + 0x20;
}

static inline u8 *opMdWriteFace(u8 *out, const u8 **record, const ModelRenderScratch *scratch, const u8 *vtx, const Vu0Vec *rows,
                                int form, s32 *depth)
{
    const Vu0Vec *bounds = &vu0_regs.vf[27];
    int corners = form & MD_QUAD ? 4 : 3;
    OpMdFace face;
    Vu0Vec p[4];
    int k;

    *record = opMdReadFace(*record, form, &face);
    for (k = 0; k < corners; k++) {
        vu0m_copy(&p[k], vtx + face.v[k] * (form & MD_WIDE_VERTEX ? 0x20 : 0x10));
    }
    if (opMdBackFace(scratch, form, p) || opMdOutside(p, corners, bounds)) {
        return 0;
    }
    *depth = 0;
    for (k = 0; k < corners; k++) {
        s32 last = 0, z;

        if (form & MD_FOG) {
            last = vu0m_ftoi(rows[face.v[k]].f[3] * 16.0f);
        } else if (form & MD_WIDE_VERTEX) {
            __builtin_memcpy(&last, vtx + face.v[k] * 0x20 + 0x1C, sizeof(s32));
        }
        if ((form & MD_ENV) != MD_ENV && (form & MD_QUAD) && k < 2) {
            last |= MD_NO_KICK;
        }
        out = op_md_put_corner(out, scratch, form, &face, k, &p[k], rows, last);
        z = VF_OUTI("S612");
        *depth = (s32)((u32)*depth + (u32)z);
        if ((form & MD_ENV) == MD_ENV) {
            ((s32 *)out)[-2] = z + 0x4000;
        }
    }
    return out + (form & MD_FACE20 ? 0x30 : 0);
}

static inline int opMdCutPolygon(OpMdCorner *out, const OpMdCorner *in, int n, int axis, float side)
{
    int i, m = 0;

    for (i = 0; i < n; i++) {
        const OpMdCorner *a = &in[i], *b = &in[i + 1 < n ? i + 1 : 0];
        u32 outside;

        /* R700, R701 = the coordinate and w of both corners */
        VF_LS("S700", &a->clip.f[axis]);
        VF_LS("S701", &a->clip.f[3]);
        VF_LS("S710", &b->clip.f[axis]);
        VF_LS("S711", &b->clip.f[3]);
        VF_IN("S720", side);
        VF("vscl.p C730, R700, S720\n\tvabs.p C722, R701\n\tvcmp.p GT, C730, C722");
        outside = VF_CC() & 3;
        if (!(outside & 1)) {
            VF_LM("5", a);
            VF_SM("5", &out[m]);
            m++;
        }
        if (outside == 1 || outside == 2) {
            VF("vscl.p C732, R701, S720\n\tvsub.p C732, R700, C732\n\tvsub.s S733, S733, S732\n\tvdiv.s S732, S732, S733\n\tvabs.s S732, S732\n\t"
               "vcst.s S733, VFPU_HUGE\n\tvmin.s S732, S732, S733");
            VF_LM("5", a);
            VF_LM("6", b);
            VF("vsub.q C600, C600, C500\n\tvsub.q C610, C610, C510\n\tvsub.q C620, C620, C520\n\tvsub.q C630, C630, C530\n\tvmscl.q M600, M600, S732\n\t"
               "vadd.q C600, C600, C500\n\tvadd.q C610, C610, C510\n\tvadd.q C620, C620, C520\n\tvadd.q C630, C630, C530");
            VF_SM("6", &out[m]);
            m++;
        }
    }
    return m;
}

static inline u8 *opMdWriteClipped(u8 *out, ModelRenderScratch *scratch, const OpMdFace *face, int form, int *corners)
{
    static const struct { s8 axis, side; } cut[] = { { 2, -1 }, { 0, -1 }, { 0, 1 }, { 1, -1 }, { 1, 1 } };
    OpMdCorner polygon[2][4 + 5 + 1];
    int n = form & MD_QUAD ? 4 : 3, now = 0, k;

    for (k = 0; k < n; k++) {
        /* a quad is a strip: its corners go around in the order 0, 1, 3, 2 */
        int from = n == 4 && k >= 2 ? 5 - k : k;
        OpMdCorner *corner = &polygon[0][k];

        vu0m_copy(&corner->clip, (const Vu0Vec *)scratch->clip + face->v[from]);
        vu0m_copy(&corner->view, (const Vu0Vec *)scratch->vertices + face->v[from]);
        op_md_face_color(scratch, form, face, from, 0);
        VF_SQ("C700", &corner->color);
        if (form & MD_TEX) {
            op_md_face_uv(scratch, form, face, from, 0);
        } else {
            VF("vzero.q C700");
        }
        VF_SQ("C700", &corner->uv);
    }
    for (k = 0; k < 5 && n > 0; k++) {
        n = opMdCutPolygon(polygon[now ^ 1], polygon[now], n, cut[k].axis, cut[k].side);
        now ^= 1;
    }
    opMdCloseTag((u8 *)scratch->activeTag, out);
    vu0m_copy(out, &scratch->clipTag);
    out[0] = n;
    out += 0x10;
    VF_LM("6", &scratch->modelMatrix);
    for (k = 0; k < n; k++) {
        const OpMdCorner *corner = &polygon[now][k];

        VF_LQ("C700", &corner->view);
        VF("vtfm4.q C710, E600, C700");
        VF_INV("S720", "S713");
        if (form & MD_TEX) {
            VF_LQ("C500", &corner->uv);
            VF("vscl.t C500, C500, S720");
            VF_CLAMP3("C500", "C730");
            VF_SQ("C500", out);
            out += 0x10;
        }
        VF_LQ("C500", &corner->color);
        VF("vf2iz.q C500, C500, 0\n\tvscl.t C710, C710, S720");
        VF_SQ("C500", out);
        VF_CLAMP3("C710", "C730");
        VF_IN("S720", k < 2 ? MD_NO_KICK : 0);
        VF("vf2iz.t C710, C710, 4\n\tvmov.s S713, S720");
        VF_SQ("C710", out + 0x10);
        out += 0x20;
    }
    vu0m_copy(out, &scratch->primitiveTag);
    scratch->activeTag = (ModelGifTag *)out;
    *corners = n;
    return out + 0x10;
}

static inline int opMdSameSideOut(const Vu0Vec *p, int n)
{
    int k;

    /* C500 = the least of x - |w| and so on, C510 = the greatest of x + |w| */
    for (k = 0; k < n; k++) {
        VF_LQ("C700", &p[k]);
        VF("vabs.s S703, S703\n\tvsub.q C710, C700, C700[w,w,w,w]\n\tvadd.q C720, C700, C700[w,w,w,w]");
        if (k == 0) {
            VF("vmov.t C500, C710\n\tvmov.t C510, C720");
        } else {
            VF("vmin.t C500, C500, C710\n\tvmax.t C510, C510, C720");
        }
    }
    VF("vneg.t C510, C510\n\tvmax.t C500, C500, C510\n\tvcmp.t GT, C500, C500[0,0,0]");
    return VF_CC() >> 4 & 1;
}

static inline const u8 *opMdDrawClipped(const void *prim, s32 count, void *spr, const void *vtx, int form)
{
    ModelRenderScratch *scratch = spr;
    const Vu0Vec *bounds = &vu0_regs.vf[27];
    const u8 *record = prim;
    int corners = form & MD_QUAD ? 4 : 3, buffer = 0;

    opMdSetPacketSize(scratch, 2);
    while (count > 0) {
        u8 *base, *out;
        int written = 0;
        u32 control;

        buffer ^= 1;
        base = (u8 *)spr + MD_BUFFERS + buffer * MD_BUFFER_SIZE;
        out = base + 0x20;
        vu0m_copy(base + 0x10, &scratch->primitiveTag);
        scratch->activeTag = (ModelGifTag *)(base + 0x10);
        do {
            OpMdFace face;
            Vu0Vec p[4], clip[4];
            int k;

            record = opMdReadFace(record, form, &face);
            count--;
            for (k = 0; k < corners; k++) {
                vu0m_copy(&p[k], (const Vu0Vec *)vtx + face.v[k]);
                vu0m_copy(&clip[k], (const Vu0Vec *)scratch->clip + face.v[k]);
            }
            if (opMdBackFace(scratch, form, p) || opMdSameSideOut(clip, corners)) {
                continue;
            }
            if (op_md_crosses(p, corners, bounds)) {
                int cutCorners;

                out = opMdWriteClipped(out, scratch, &face, form, &cutCorners);
                written += cutCorners;
            } else {
                for (k = 0; k < corners; k++) {
                    out = op_md_put_corner(out, scratch, form, &face, k, &p[k], 0, (form & MD_QUAD) && k < 2 ? MD_NO_KICK : 0);
                }
                written += corners;
            }
        } while (written < MD_BATCH_CLIP_VERTICES && count > 0);
        *opMdDrawnCount(scratch, form) += written;
        if (written == 0) {
            continue;
        }
        control = opMdWaitDma(DMA_GIF_CHANNEL);
        opMdCloseTag((u8 *)scratch->activeTag, out);
        *(u16 *)base = (out - base) / 16 - 1;
        base[3] = 0x70;
        opMdStartGif(base, control);
    }
    return record;
}

#define OP_MD_UNPACK_COLOR(color) op_rgba_to_shade(vu0_regs.vf[31].f, color)
#define OP_MD_UNPACK_SPECULAR(word, spr) \
    ({ VF_BYTES("C700", "S710", *(const u32 *)(word)); VF_SQ("C700", &((ModelRenderScratch *)(spr))->state.shading.specular); })
#define OP_MD_UNPACK_PRIM_COLOR(prim, spr) \
    ({ VF_BYTES("C700", "S710", ((const u32 *)(prim))[1]); VF_SQ("C700", &((ModelRenderScratch *)(spr))->adTag); })

static inline void OP_MD_INIT_FOG_SPECULAR(const void *specular, s32 alpha, u32 fog, void *spr)
{
    VF_BYTES("C700", "S720", *(const u32 *)specular);
    VF_BYTES("C710", "S720", fog);
    VF_IN("S720", alpha);
    VF("vi2f.s S720, S720, 7\n\tvocp.s S721, S720\n\tvscl.q C700, C700, S721\n\tvscl.q C710, C710, S720\n\tvadd.q C700, C700, C710");
    VF_SQ("C700", &((ModelRenderScratch *)spr)->state.shading.specular);
}

static inline void opMdTransformWide(const OmdH *omd, OpMdDrawReq *req, ModelRenderScratch *scratch)
{
    extern u8 g_OpFogParamScale[];
    struct { Vu0Vec screen, fog; } *out = (void *)scratch->vertices;
    const Vu0Vec *point = (const Vu0Vec *)req->geometry.points;
    int n = (u16)omd->vc;

    VF_LM("6", req->matrix);
    VF_LQ("C500", g_OpFogParamScale);
    req->secondMatrix = req->matrix;
    for (; n > 0; n--, point++, out++) {
        VF_LQ("C700", point);
        VF("vone.s S703\n\tvtfm4.q C710, E600, C700");
        if (!(VF_OUT("S713") > 0.0f)) {
            vu0m_unit_w(&out->screen);
            continue;
        }
        VF("vmul.s S720, S713, S500\n\tvadd.s S720, S720, S503\n\tvmin.s S720, S720, S503\n\tvmax.s S720, S720, S501\n\tvf2iz.s S720, S720, 4");
        VF_INV("S713", "S713");
        VF("vscl.t C710, C710, S713");
        VF_SQ("C710", &out->screen);
        VF_SS("S720", &out->fog.f[3]);
    }
}

/* The matrices stay in registers for the normals, which follow without another helper between them */
#define OP_MD_LOAD_LIGHT_MATRICES(directions, req) \
    ({ VF_LM("6", directions); VF_LM("5", ((const OpMdDrawReq *)(req))->lightColors); VF("vcst.q C730, VFPU_HUGE"); })
#define OP_MD_LIGHT_NORMAL_S16(normal, out) \
    ({ const s16 *_n = (const s16 *)(normal); VF_IN("S700", (s32)_n[0]); VF_IN("S701", (s32)_n[1]); VF_IN("S702", (s32)_n[2]); \
       VF("vi2f.t C700, C700, 12\n\tvone.s S703\n\tvtfm4.q C710, E600, C700\n\tvmax.q C710, C710, C710[0,0,0,0]\n\tvmin.q C710, C710, C730\n\t" \
          "vtfm4.q C720, E500, C710\n\tvmax.q C720, C720, C720[0,0,0,0]\n\tvmin.q C720, C720, C730"); \
       VF_SQ("C720", out); })

/* new */
#include "vfpu_light.h"

static inline void opMdTransformAndLight(const OpMdDrawReq *req, const OmdH *omd, int count, Vu0Vec *light, Vu0Vec *out)
{
    const u16 *source = (const u16 *)((const u8 *)omd + omd->vna + 0x10), *list = source + omd->nc;
    const Vu0Vec *point = (const Vu0Vec *)req->geometry.points, *normals = (const Vu0Vec *)req->geometry.normals;

    VF_LM("6", req->matrix);
    vfpu_light_load(req->localMatrix, req->lightPositions, req->lightColors);
    for (; count > 0; count--, point++, out++) {
        int n = *list++;

        if (n == 0) {
            continue;
        }
        VF_LQ("C700", point);
        vfpu_light_at();
        VF("vtfm4.q C710, E600, C700");
        VF_INV("S713", "S713");
        VF("vscl.t C710, C710, S713");
        VF_CLAMP3("C710", "C720");
        VF_SQ("C710", out);
        for (; n > 0; n--) {
            int index = *list++;

            VF_LQ("C700", &normals[source[index]]);
            vfpu_light_on();
            VF_SQ("C720", &light[index]);
        }
    }
}
