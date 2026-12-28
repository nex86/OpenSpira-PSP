/* Helpers of the decomp's src/game/op/opu/opu_vu0.h on the VFPU (see include/vu0_math.h beside this folder). */

static inline void vu0m_lerp_scaled(void *dst, const void *a, const void *b, float t, float k)
{
    vu0m_between_c700(a, b, t);
    VF_IN("S710", k);
    VF("vscl.t C700, C700, S710");
    VF_CLAMP3("C700", "C710");
    VF_S3("70", dst);
}

static inline void vu0m_lerp_pos(void *dst, const void *a, const void *b, float t, float height, float k)
{
    vu0m_between_c700(a, b, t * k);
    VF_IN("S710", height);
    VF("vadd.s S701, S701, S710");
    VF_S3("70", dst);
}

static inline void vu0m_normalize_basis(void *m)
{
    vu0_normalize_basis(m, m);
}

#define OPU_VELOCITY_FROM_POINT(sub, p) \
    ({ VF_LQ("C700", (sub)->pos); VF_LQ("C710", p); VF("vfim.s S720, 16\n\tvsub.t C700, C700, C710\n\tvscl.t C700, C700, S720"); VF_CLAMP3("C700", "C710"); \
       VF_S3("70", (sub)->velocity[1].xyz); })
#define OPU_LENGTH_XYZ(th) ((th)->result.vectors[1].x = vu0m_len3(&(th)->result))
#define OPU_ADD_PARAM_XYZ(dst, sub, th) \
    ({ VF_LQ("C700", &(th)->result); VF_LQ("C710", &(sub)->params[1]); VF("vadd.t C700, C700, C710"); VF_S3("70", (dst)->params[1].xyz); })

static inline void vu0m_color_shade(const void *color)
{
    VF_LQ("C700", color);
    VF("vfim.s S710, 0.0078125\n\tvmul.s S710, S710, S703\n\tvscl.t C700, C700, S710");
    VF_CLAMP3("C700", "C710");
    VF_SQ("C700", &vu0_regs.vf[31]);
}

#define OPU_COLOR_LOAD_PARAM(sub, n) vu0m_copy(&vu0_regs.vf[31], &(sub)->params[n])
#define OPU_COLOR_LOAD_RESULT(th) vu0m_copy(&vu0_regs.vf[31], th)
#define OPU_COLOR_LOAD_WORDS(th) vu0m_store_itof(&vu0_regs.vf[31], th, 0)
#define OPU_COLOR_PACK(rgba) ((rgba) = vu0m_pack_color_at(&vu0_regs.vf[31]))
#define OPU_COLOR_PACK_RESULT(th, sub) ((sub)->data.draw.color.word = vu0m_pack_color_at(th))
#define OPU_COLOR_STORE_UNIT(th) \
    ({ VF_LQ("C700", &vu0_regs.vf[31]); VF("vfim.s S710, 0.0078125\n\tvscl.q C700, C700, S710\n\tvsat0.q C700, C700"); VF_SQ("C700", th); })
#define OPU_PACK_COLOR(rgba, sub) ((rgba) = vu0m_pack_color_at(&(sub)->params[1]))

static inline void vu0m_unpack_uv(void *dst, u32 uv)
{
    VF_IN("S700", (s32)(uv & 0xFFFF));
    VF_IN("S701", (s32)(uv >> 16));
    VF("vzero.p C702\n\tvi2f.p C700, C700, 12");
    VF_SQ("C700", dst);
}

static inline void vu0m_break_place_piece(MdcBreakPiece *e)
{
    int i;

    VF_LM("6", &vu0_regs.vf[16]);
    for (i = 0; i < 3; i++) {
        VF_LQ("C700", e->vertices[i]);
        VF("vmov.s S720, S703\n\tvzero.s S703\n\tvtfm4.q C710, E600, C700\n\tvadd.s S713, S713, S720");
        VF_SQ("C710", e->vertices[i]);
    }
    VF_LQ("C700", e->centroid);
    VF("vone.s S703\n\tvtfm4.q C710, E600, C700");
    VF_SQ("C710", e->centroid);
    VF_LQ("C700", &vu0_regs.vf[12]);
    VF("vsub.t C710, C710, C700\n\tvdot.t S713, C710, C710\n\tvsqrt.s S713, S713");
    VF_RLEN3("S720", "C710");
    VF("vscl.t C710, C710, S720\n\tvzero.q C700");
    VF_SQ("C710", e->direction); /* and distance */
    VF_SQ("C700", e->rotation);
    VF_SQ("C700", &e->xB0);
}

static inline void vu0m_break_move(MdcBreakPiece *e, const void *center)
{
    VF_LQ("C700", e->direction);
    VF_LQ("C710", center);
    VF_LS("S720", &e->distance);
    VF_LS("S721", &e->verticalOffset);
    VF("vscl.t C700, C700, S720\n\tvadd.t C700, C700, C710\n\tvadd.s S701, S701, S721");
    VF_CLAMP3("C700", "C710");
    VF_S3("70", e->centroid);
}

#define OPU_BREAK_SET_CENTER(center) vu0m_copy(&vu0_regs.vf[12], center)
