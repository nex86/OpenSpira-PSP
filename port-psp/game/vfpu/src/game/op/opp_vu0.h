/* Helpers of the decomp's src/game/op/opp_vu0.h on the VFPU (see include/vu0_math.h beside this folder). */

static inline void OPP_COPY_MATRIX(void *dst, const void *src)
{
    VF_LM("6", src);
    VF_SM("6", dst);
}

#define OPP_PACK_COLOR(rgba, sub) ((rgba) = vu0m_pack_color_at(&(sub)->params[1]))

static inline u8 vu0m_clamp_byte(float f)
{
    VF_IN("S700", f);
    VF("vf2iz.s S700, S700, 23\n\tvi2uc.q S710, C700");
    return (u8)VF_OUTI("S710");
}

/* new: the bytes of a colour as floats times k */
VU0M_FAST void vu0m_color_scaled(void *dst, u32 rgba, float k)
{
    VF_BYTES("C700", "S710", rgba);
    if (!(__builtin_constant_p(k) && k == 1.0f)) {
        VF_IN("S710", k);
        VF("vscl.q C700, C700, S710");
    }
    VF_SQ("C700", dst);
}

#define OPP_UNPACK_COLOR(dst, src) vu0m_color_scaled(dst, *(const u32 *)(src), 1.0f)
#define OPP_COLOR_SCALED(dst, words, v, k) vu0m_color_scaled(dst, v, vu0m_float((s32)(k)))

static inline void vu0m_parallel_light(const void *source, const void *light, float level, float falloff, u32 rgba, void *pos, void *color)
{
    VF_LQ("C700", light);
    VF_LQ("C710", source);
    VF_IN("S721", falloff);
    VF_IN("S722", level);
    VF("vsub.q C700, C700, C710");
    if (falloff == 0.0f) {
        VF("vone.s S720");
    } else {
        VF_RLEN3("S720", "C700");
        VF("vmul.s S720, S720, S721");
    }
    VF("vfim.s S723, 0.00390625\n\tvmul.s S720, S720, S723\n\tvmul.s S703, S720, S722");
    VF_SQ("C700", pos);
    vu0m_color_scaled(color, rgba, 1.0f / 64.0f);
}

static inline void vu0m_point_light_color(u32 rgba, float level, void *dst)
{
    VF_BYTES("C700", "S710", rgba);
    VF_IN("S710", level);
    VF("vfim.s S711, 0.00390625\n\tvscl.t C700, C700, S710\n\tvscl.q C700, C700, S711\n\tvfim.s S712, 0.0078125\n\tvscl.t C700, C700, S712"); /* / 32768 */
    VF_CLAMP3("C700", "C710");
    VF_SQ("C700", dst);
}

static inline void vu0m_point_light(const void *light, float falloff, u32 rgba, void *pos, void *color)
{
    VF_LQ("C700", light);
    VF_IN("S710", falloff);
    VF("vfim.s S711, 0.0625\n\tvmul.s S703, S710, S711");
    VF_SQ("C700", pos);
    vu0m_color_scaled(color, rgba, 1.0f / 64.0f);
}

/* new: out = C700 + (C710 - C700) / their distance * (t - C700.w), w = 1 */
VU0M_FAST void vu0m_trail_lerp_c700(void *out, float t)
{
    VF_IN("S720", t);
    VF("vsub.t C710, C710, C700\n\tvsub.s S720, S720, S703\n\tvdot.t S721, C710, C710");
    if (VF_OUT("S721") != 0.0f) {
        VF("vrsq.s S721, S721\n\tvmul.s S720, S720, S721\n\tvscl.t C710, C710, S720\n\tvadd.t C700, C700, C710");
    }
    VF("vone.s S703");
    VF_SQ("C700", out);
}

static inline void vu0m_trail_lerp(void *out, Vu0Vec a, Vu0Vec b, float t)
{
    VF_LQ("C700", &a);
    VF_LQ("C710", &b);
    vu0m_trail_lerp_c700(out, t);
}

#define OPP_TRAIL_LERP(th, a, b, t, scratch) \
    ({ VF_LQ("C700", a); VF_LQ("C710", b); vu0m_trail_lerp_c700((th)->drawMatrix[3], t); })
#define OPP_TRAIL_LOAD_A(a) vu0m_copy(&vu0_regs.vf[31], a)
#define OPP_TRAIL_LOAD_B(b) vu0m_copy(&vu0_regs.vf[30], b)
#define OPP_TRAIL_LERP_LOADED(th) \
    ({ VF_LQ("C700", &vu0_regs.vf[31]); VF_LQ("C710", &vu0_regs.vf[30]); \
       vu0m_trail_lerp_c700((th)->drawMatrix[3], vu0_regs.vf[28].f[0]); })

static inline void vu0m_trail_follow(void *p, const void *move, float len, float t, float ground, s32 *hits)
{
    Vu0Vec *point = p;

    VF_LQ("C700", point);
    VF_LQ("C710", move);
    VF_LQ("C720", point + 1);
    VF_IN("S500", len);
    VF("vadd.t C700, C700, C710\n\tvsub.t C700, C700, C720");
    VF_RLEN3("S710", "C700");
    VF("vscl.t C700, C700, S710\n\tvscl.t C700, C700, S500\n\tvadd.t C700, C700, C720");
    VF_IN("S703", t);
    VF_SQ("C700", point);
    if (ground <= point->f[1]) {
        point->f[1] = ground;
        ++*hits;
    }
}

static inline void vu0m_trail_color_ramp(void *color, void *step, u32 from, u32 to, s32 count, s32 first)
{
    VF_BYTES("C700", "S710", from);
    VF_BYTES("C710", "S720", to);
    VF_IN("S720", count);
    VF_IN("S721", first);
    VF("vi2f.p C720, C720, 0\n\tvsub.q C710, C710, C700");
    VF_INV("S720", "S720");
    VF("vscl.q C710, C710, S720");
    VF_CLAMP4("C710", "C500");
    VF_SQ("C710", step);
    VF("vscl.q C710, C710, S721\n\tvadd.q C700, C700, C710");
    VF_SQ("C700", color);
}

static inline u32 vu0m_trail_color_next(void *color, const void *step)
{
    VF_LQ("C700", color);
    VF_LQ("C710", step);
    VF("vadd.q C710, C700, C710");
    VF_SQ("C710", color);
    return VF_PACK("C700"); /* the ramp stays between 0 and 255 but for its last bits, which must not turn a byte over */
}

#define OPP_ANM_LOAD(reg, e, field) vu0m_copy(&vu0_regs.vf[reg], &(e)->field)

static inline void vu0m_anm_move(void *position, void *velocity)
{
    Vu0Vec *vf = vu0_regs.vf;

    VF_LQ("C700", &vf[16]);
    VF_LQ("C710", &vf[17]);
    VF_LQ("C720", &vf[18]);
    VF("vadd.t C710, C710, C720\n\tvadd.t C700, C700, C710");
    VF_SQ("C710", &vf[17]);
    VF_SQ("C700", &vf[16]);
    VF_S3("71", velocity);
    VF_S3("70", position);
}

#define OPP_ANM_SCALE_KEPT() vu0m_scale(&vu0_regs.vf[16], &vu0_regs.vf[16], vu0_regs.vf[31].f[0], 3)
#define OPP_ANM_SCALE_VF27(k) vu0m_scale(&vu0_regs.vf[16], &vu0_regs.vf[16], vu0m_float((s32)(k)), 3)
#define OPP_ANM_LOAD_POLAR(th) (vu0_regs.vf[31].u[0] = 0x3D800000, vu0m_copy(&vu0_regs.vf[16], (th)->drawMatrix[0]))
#define OPP_ANM_ADD_VF30_SCALE() (vu0m_add(&vu0_regs.vf[16], &vu0_regs.vf[16], &vu0_regs.vf[30], 3), OPP_ANM_SCALE_KEPT())

static inline void vu0m_anm_add_lerp(const void *a, const void *b)
{
    vu0m_between_c700(a, b, vu0_regs.vf[29].f[2]);
    VF_LQ("C710", &vu0_regs.vf[16]);
    VF("vadd.t C710, C710, C700");
    VF_SQ("C710", &vu0_regs.vf[16]);
}

#define OPP_ANM_SAVE(th) vu0m_copy((th)->drawMatrix[0], &vu0_regs.vf[16])
#define OPP_ANM_RELOAD(th) vu0m_copy(&vu0_regs.vf[16], (th)->drawMatrix[0])

static inline void vu0m_anm_matrix(void *out, const void *local, const void *projection, const float *sines, s16 angle, s16 scale)
{
    VF_LM("6", local);
    VF_LQ("C700", &vu0_regs.vf[16]);
    VF_LS("S710", &sines[angle & 0xFFF]);
    VF_LS("S711", &sines[(angle + 0x400) & 0xFFF]);
    VF_IN("S712", (s32)scale);
    VF("vone.s S703\n\tvi2f.s S712, S712, 12\n\tvscl.p C710, C710, S712\n\tvtfm4.q C530, E600, C700\n\t"
       "vzero.q C500\n\tvzero.q C510\n\tvzero.q C520\n\tvmov.p C500, C710[y,x]\n\tvmov.p C510, C710[-x,y]\n\tvmov.s S522, S712");
    VF_LM("6", projection);
    VF("vmmul.q M400, M600, M500");
    VF_SM("4", out);
}
