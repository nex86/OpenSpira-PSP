/* Helpers of the decomp's overlays/p1_md_vu0.h on the VFPU (see include/vu0_math.h beside this folder): models of the battle effects. */

/* new: what p1MdWriteFace needs in registers: C500 = the shading colour, C510 = specular, C520 = the colour before light, C600 = centre of the
 * view, C610 = (inner, inner, depth), C620 = (outer, outer), see opMdOutside. The renderer uses these too: again after each packet */
static inline void p1MdConstants(const ModelRenderScratch *scratch, int form)
{
    VF_LQ("C500", &scratch->state.shading.color);
    VF_LQ("C510", &scratch->state.shading.specular);
    if (form & P1_MD_PRIM_COLOR) {
        VF_LQ("C520", &scratch->adTag);
    } else {
        VF("vfim.s S520, 128\n\tvmov.q C520, C520[x,x,x,x]");
    }
    VF_LQ("C600", &vu0_regs.vf[27]);
    VF_LS("S610", &vu0_regs.vf[28].f[3]);
    VF_LS("S620", &vu0_regs.vf[29].f[3]);
    VF("vabs.s S612, S603\n\tvabs.s S610, S610\n\tvmov.s S611, S610\n\tvabs.s S620, S620\n\tvmov.s S621, S620");
}

/* After p1MdConstants */
static inline u8 *p1MdWriteFace(u8 *out, const u8 *record, const ModelRenderScratch *scratch, const u8 *vertices, int shift,
                                const Vu0Vec *lights, const Vu0Vec *table, const u8 *piece, int form)
{
    const OmdFlatTriangle *face = (const OmdFlatTriangle *)record;
    const s32 *scroll = scratch->state.shading.uvScroll;
    const u8 *p[3];
    int k;

    p[0] = vertices + (face->v[0] << shift);
    p[1] = vertices + (face->v[1] << shift);
    p[2] = vertices + (face->v[2] << shift);
    VF_LQ("C400", p[0]);
    VF_LQ("C410", p[1]);
    VF_LQ("C420", p[2]);
    if (piece == 0 && scratch->state.request.flags & MODEL_REQ_CULL_BACK) {
        VF("vsub.p C700, C400, C410\n\tvsub.p C710, C420, C410\n\tvdet.p S720, C700, C710\n\tvfim.s S721, 16\n\tvmul.s S720, S720, S721");
        if (VF_OUT("S720") < 1.0f) {
            return 0;
        }
    }
    VF("vmin.t C700, C400, C410\n\tvmax.t C710, C400, C410\n\tvmin.t C700, C700, C420\n\tvmax.t C710, C710, C420\n\tvsub.t C700, C700, C600\n\tvsub.t C710, C710, C600\n\t"
       "vadd.t C720, C710, C610\n\tvsub.t C730, C610, C700\n\tvmin.t C720, C720, C730\n\tvsub.p C710, C620, C710\n\tvadd.p C700, C700, C620\n\t"
       "vmin.p C700, C700, C710\n\tvmin.p C720, C720, C700\n\tvmin.s S720, S720, S721\n\tvmin.s S720, S720, S722");
    if (VF_OUT("S720") < 0.0f) {
        return 0;
    }
    if (piece != 0) {
        VF_IN("S503", (s32)*(const u16 *)(piece + 0x5E));
        VF("vi2f.s S503, S503, 12");
    }
    for (k = 0; k < 3; k++, out += 0x30) {
        s32 u, v;

        if (form & P1_MD_LIT) {
            VF_LQ("C700", &lights[face->n[k]]);
            VF("vmul.t C700, C700, C520\n\tvmov.s S703, S523\n\tvmul.q C700, C700, C500\n\tvadd.q C700, C700, C510");
        } else {
            VF("vmul.q C700, C520, C500\n\tvadd.q C700, C700, C510");
        }
        VF("vfim.s S710, 255");
        if (form & P1_MD_FADE) {
            VF_LS("S711", &table[face->v[k]]);
            VF("vscl.q C700, C700, S711\n\tvmax.q C700, C700, C700[0,0,0,0]");
        } else {
            VF("vmax.q C700, C700, C700[0,0,0,1]");
        }
        VF("vmin.q C700, C700, C710[x,x,x,x]\n\tvf2iz.q C700, C700, 0");
        VF_SQ("C700", out + 0x10);
        if (form & P1_MD_ENV) {
            u = table[face->n[k]].i[0];
            v = table[face->n[k]].i[1];
        } else {
            u = ((const s16 *)&face->uv[k])[0];
            v = ((const s16 *)&face->uv[k])[1];
        }
        VF_IN("S710", u + scroll[0]);
        VF_IN("S711", v + scroll[1]);
        VF_IN("S712", 0x1000 + scroll[2]);
        /* the corners take turns in C400 */
        VF("vi2f.t C710, C710, 12\n\tvscl.t C710, C710, S403\n\tvzero.s S713\n\tvf2iz.t C720, C400, 4\n\tvzero.s S723\n\tvmov.q C400, C410\n\tvmov.q C410, C420");
        VF_CLAMP3("C710", "C730");
        VF_SQ("C710", out);
        VF_SQ("C720", out + 0x20);
        if (form & P1_MD_ENV) {
            ((s32 *)out)[10] += 0x4000;
        }
        if (form & P1_MD_FOG) {
            ((s32 *)out)[11] = *(const s32 *)(p[k] + 0x1C);
        }
    }
    if (piece != 0) {
        VF_LQ("C500", &scratch->state.shading.color);
    }
    return out;
}

static inline const void *p1MdDrawTriangles(const void *records, s32 count, const void *vertices, int shift, const void *lights,
                                            void *spr, const void *table, const P1MdPieces *pieces, int form)
{
    ModelRenderScratch *scratch = (ModelRenderScratch *)spr;
    const u8 *record = (const u8 *)records;
    int buffer = 0;

    while (count > 0) {
        u8 *packet, *out;
        int faces = 0;

        buffer ^= 1;
        packet = (u8 *)spr + 0x800 + buffer * 0x800;
        vu0m_copy(packet + 0x10, &scratch->primitiveTag);
        out = packet + 0x20;
        p1MdConstants(scratch, form);
        do {
            const u8 *piece = 0;
            u8 *end = 0;
            int index = -1;

            if (pieces != 0) {
                index = pieces->index[*pieces->face];
                *pieces->face = (*pieces->face & ~0xFFFF) | ((*pieces->face + 1) & 0xFFFF);
                if (index >= 0) {
                    piece = pieces->pieces + index * 0x60;
                }
            }
            if (index != -2) {
                end = p1MdWriteFace(out, record, scratch, (const u8 *)vertices, shift, (const Vu0Vec *)lights, (const Vu0Vec *)table, piece, form);
            }
            if (end != 0) {
                out = end;
                faces++;
            }
            record += sizeof(OmdFlatTriangle);
            count--;
        } while (faces < 8 && count > 0);
        if (form & P1_MD_ENV) {
            scratch->triangles += faces;
        }
        if (faces != 0) {
            u32 control = opMdWaitDma(DMA_GIF_CHANNEL);
            u32 tag = 0x70000000 | ((packet[0x17] >> 4) * faces + 1);

            packet[0x10] = faces;
            vu0m_zero(packet, 16);
            *(u32 *)packet = tag;
            opMdStartGif(packet, control);
        }
    }
    return record;
}

static inline void p1MdTransformFaded(const P1MdOmd *omd, OpMdDrawReq *req, void *vertices, Vu0Vec *weights, u16 *last,
                                      float maxY, float maxZ, float slopeY, float slopeZ, const Vu0Vec *fog)
{
    const Vu0Vec *point = (const Vu0Vec *)req->geometry.points;
    const int count = (u16)omd->vtx_cnt;
    u8 *out = (u8 *)vertices;
    int i;

    VF_LM("6", req->matrix);
    VF_LM("5", req->localMatrix);
    if (fog != 0) {
        VF_LQ("C400", fog);
    }
    *last = 0;
    req->secondMatrix = req->matrix;
    for (i = 0; i < count; i++, point++, out += fog != 0 ? 0x20 : 0x10) {
        float py, pz, y, z;

        VF_LQ("C700", point);
        VF("vone.s S703\n\tvtfm4.q C720, E500, C700\n\tvtfm4.q C710, E600, C700");
        py = VF_OUT("S721");
        pz = VF_OUT("S722");
        y = p1MdWeight(py, maxY, slopeY);
        z = p1MdWeight(pz, maxZ, slopeZ);
        if ((py > maxY && y > 0.0f) || (pz > maxZ && z > 0.0f)) {
            *last = i;
        }
        weights[i].f[0] = z * y;
        if (!(VF_OUT("S713") > 0.0f)) {
            vu0m_unit_w(out);
            continue;
        }
        if (fog != 0) {
            VF("vmul.s S720, S713, S400\n\tvadd.s S720, S720, S403\n\tvmin.s S720, S720, S403\n\tvmax.s S720, S720, S401\n\tvf2iz.s S720, S720, 4");
            VF_SS("S720", out + 0x1C);
        }
        VF_INV("S713", "S713");
        VF("vscl.t C710, C710, S713");
        VF_CLAMP3("C710", "C720");
        VF_SQ("C710", out);
    }
}

/* Triangles with a reflection map go straight to the renderer (port_model.c); their tag switches fog off, so what the larger vertices have of it does not matter */
#define P1_MD_DRAW_TRIS_4818(prim, count, vtx_buf, nrm_buf, spr, vtx_shift) \
    ((prim) = (void *)(uptr)port_model_draw(prim, count, spr, vtx_buf, (const void *)(nrm_buf), \
                                            MD_FLAT | MD_LIT | MD_ENV | MD_CLOCKWISE | ((vtx_shift)[0] == '5' ? MD_WIDE_VERTEX : 0), 0), \
     (count) = 0)
#define P1_MD_DRAW_TRIS_4FD0(prim, count, vtx_buf, nrm_buf, spr, vtx_shift) \
    ((void)(nrm_buf), \
     (prim) = (void *)(uptr)port_model_draw(prim, count, spr, vtx_buf, 0, MD_FLAT | MD_ENV | MD_CLOCKWISE | ((vtx_shift)[0] == '5' ? MD_WIDE_VERTEX : 0), 0), \
     (count) = 0)
