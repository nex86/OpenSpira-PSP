/* Helpers of the decomp's src/game/op/op_vu0.h on the VFPU (see include/vu0_math.h beside this folder). */

static inline u32 vu0m_pack_rgba(const void *color)
{
    return vu0m_pack_color_at(color);
}

static inline void op_rgba_to_shade(float *dst, int rgba)
{
    VF_BYTES("C700", "S710", rgba);
    VF("vfim.s S710, 0.0078125\n\tvscl.q C700, C700, S710");
    VF_SQ("C700", dst);
}

static inline void op_status_shade(float *dst, const OpCharacterStatus *status)
{
    VF_BYTES("C700", "S720", status->primaryRgba);
    VF_BYTES("C710", "S720", status->secondaryRgba);
    VF("vfim.s S720, 0.0078125\n\tvscl.t C710, C710, S720\n\tvscl.t C710, C710, S720\n\tvmul.t C700, C700, C710");
    VF_SQ("C700", dst);
}

static inline void op_light_from_slot(void *light, const ScriptSub *t, const ScriptSub *src)
{
    VF_LQ("C700", t->pos);
    VF_LQ("C710", src->pos);
    VF_LQ("C720", &src->params[0]);
    VF("vsub.q C700, C700, C710\n\tvfim.s S710, 0.00390625\n\tvfim.s S711, 0.0078125\n\tvmul.s S710, S710, S711\n\tvmul.s S710, S710, S723\n\t"
       "vscl.t C720, C720, S710");
    VF_CLAMP3("C720", "C500");
    VF_SQ("C700", light);
    VF_SQ("C720", (Vu0Vec *)light + 1);
}

/* new: C700 = base + (v - base) * vf13.x * vf12.x, w = 1 */
VU0M_FAST void vu0m_blend_light_c700(const void *v, const void *base)
{
    VF_LQ("C700", v);
    VF_LQ("C710", base);
    VF_LS("S720", &vu0_regs.vf[13]);
    VF_LS("S721", &vu0_regs.vf[12]);
    VF("vsub.t C700, C700, C710\n\tvscl.t C700, C700, S720\n\tvscl.t C700, C700, S721\n\tvadd.t C700, C700, C710\n\tvone.s S703");
    VF_CLAMP3("C700", "C720");
}

static inline void op_light_blend_direction(void *light, const void *base, float t, u32 scale)
{
    vu0_regs.vf[12].u[0] = scale;
    vu0_regs.vf[13].f[0] = t;
    vu0m_blend_light_c700(light, base);
    VF_SQ("C700", light);
}

static inline void op_light_blend_color(void *light, const void *base, u32 limit)
{
    Vu0Vec *color = (Vu0Vec *)light + 1;

    vu0m_blend_light_c700(color, (const Vu0Vec *)base + 1);
    VF_IN("S710", limit);
    VF("vmin.t C700, C700, C710[x,x,x]\n\tvmax.t C700, C700, C710[0,0,0]");
    VF_SQ("C700", color);
}

#define OPUS_MOTION_LOAD_POSITION(p) \
    (vu0m_copy(&vu0_regs.vf[20], p), vu0m_copy(&vu0_regs.vf[21], (const Vu0Vec *)(p) + 1))
#define OPUS_MOTION_LOAD_VELOCITY(p) vu0m_copy(&vu0_regs.vf[22], (const Vu0Vec *)(p) + 2)

static inline void OPUS_MOTION_INTEGRATE(void *p)
{
    Vu0Vec *v = p, *vf = vu0_regs.vf;

    VF_LQ("C700", &vf[20]);
    VF_LQ("C710", &vf[21]);
    VF_LQ("C720", &vf[22]);
    VF_LQ("C730", &v[3]);
    VF_LQ("C500", &v[4]);
    VF_LQ("C510", &v[5]);
    VF("vadd.q C720, C720, C500\n\tvadd.q C730, C730, C510\n\tvadd.q C700, C700, C720\n\tvadd.q C710, C710, C730");
    VF_SM("7", &vf[20]);
    VF_SM("7", v);
}

#define OPUS_MOTION_STORE_POS(p) \
    ({ VF_LQ("C700", &vu0_regs.vf[21]); VF_LS("S710", &vu0_regs.vf[26]); vu0m_scale_c700(4, 0); \
       VF_SQ("C700", &vu0_regs.vf[21]); VF_SQ("C700", (Vu0Vec *)(p) + 6); })
#define OP_FIFO_LENGTH_ADD(points, from, to) \
    (vu0_regs.vf[28].f[0] += vu0m_distance((points) + (from), (points) + (to)), \
     ((float *)((points) + (to)))[3] = vu0_regs.vf[28].f[0])

static inline void vu0m_grow_box(const void *m, const void *v)
{
    Vu0Vec *box = &vu0_regs.vf[16];

    VF_LM("6", m);
    VF_LQ("C700", v);
    VF_LQ("C500", box);
    VF_LQ("C510", box + 1);
    VF("vone.s S703\n\tvtfm4.q C710, E600, C700\n\tvmin.t C500, C500, C710\n\tvmax.t C510, C510, C710");
    VF_SQ("C500", box);
    VF_SQ("C510", box + 1);
}

#define OP_MD_BBOX_TRANSFORM_VERTS(m, v, k) \
    do { \
        VF_LM("6", m); \
        VF_LQ("C500", &vu0_regs.vf[16]); \
        VF_LQ("C510", &vu0_regs.vf[17]); \
        for (; (k) > 0; (k)--, (v)++) { \
            VF_LQ("C700", v); \
            VF("vone.s S703\n\tvtfm4.q C710, E600, C700\n\tvmin.t C500, C500, C710\n\tvmax.t C510, C510, C710"); \
        } \
        VF_SQ("C500", &vu0_regs.vf[16]); \
        VF_SQ("C510", &vu0_regs.vf[17]); \
    } while (0)

static inline void op_light_flip_directions(void *dir)
{
    Vu0Vec *row = dir;

    VF_LQ("C600", row);
    VF_LQ("C610", row + 1);
    VF_LQ("C620", row + 2);
    VF("vneg.t C600, C600\n\tvneg.t C610, C610\n\tvneg.t C620, C620\n\tvone.s S603\n\tvone.s S613\n\tvone.s S623");
    VF_SQ("C600", row);
    VF_SQ("C610", row + 1);
    VF_SQ("C620", row + 2);
}

static inline u32 vu0m_light_color_pack(const void *color, u32 mask)
{
    VF_LQ("C700", color);
    VF("vfim.s S710, 256\n\tvfim.s S711, 255\n\tvscl.q C700, C700, S710\n\tvmin.q C700, C700, C710[y,y,y,y]\n\tvf2iz.q C700, C700, 0");
    return ((VF_OUTI("S700") & 0xFF) | (VF_OUTI("S701") & 0xFF) << 8 | (VF_OUTI("S702") & 0xFF) << 16 | (u32)VF_OUTI("S703") << 24) & mask;
}

static inline void OP_MIRROR_BEGIN(void *d, const void *a, const void *b, void *save)
{
    VF_LQ("C700", a);
    VF_LQ("C710", b);
    VF("vsub.s S710, S700, S710\n\tvsub.s S712, S702, S712");
    VF_SQ("C710", d);
}

static inline void OP_MIRROR_END(void *out, const void *a, const void *d, const void *save)
{
    VF_LQ("C700", a);
    VF_LQ("C710", d);
    VF("vadd.s S700, S700, S710\n\tvadd.s S702, S702, S712");
    VF_SQ("C700", out);
}

#define OP_STORE_ST_PLUS_ONE(pkt, q) \
    do { \
        u_long128 _stq = (q); \
        VF_LQ("C700", &_stq); \
        VF("vadd.q C700, C700, C700[1,1,0,0]"); \
        VF_SQ("C700", (pkt) + 0xC0); \
    } while (0)
