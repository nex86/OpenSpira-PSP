/* Helpers of the decomp's src/game/particle/ke_vu0.h on the VFPU (see include/vu0_math.h beside this folder): ribbons, haze, vectors. */

/* new: whether x, y, w - 1, 4096 - x or 4096 - y of the point p is not above 0. Bit 2 = w is the reason. Uses C710, S720 */
#define KE_SCREEN_FLAGS(p, w) ({ VF("vfim.s S720, 4096\n\tvsub.p C710, C720[x,x], " p "\n\tvmin.p C710, C710, " p "\n\tvsub.s S712, " w ", S720[1]\n\t" \
    "vcmp.t LE, C710, C710[0,0,0]"); VF_CC() & 7; })

static inline int vu0m_screen_flags(Vu0Vec p)
{
    VF_LQ("C700", &p);
    return KE_SCREEN_FLAGS("C700", "S703") ? 0xC0 : 0;
}

static inline Vu0Vec vu0m_pack_xyzf(Vu0Vec p)
{
    VF_LQ("C700", &p);
    vu0m_pack_xyzf_c700();
    VF_SQ("C710", &p);
    return p;
}

static inline Vu0Vec vu0m_unit_xy(Vu0Vec v)
{
    VF_LQ("C700", &v);
    VF_RLEN2("S710", "C700");
    VF("vscl.p C700, C700, S710\n\tvzero.p C702");
    VF_SQ("C700", &v);
    return v;
}

static inline void vu0m_ribbon_step(Vu0Vec *color, Vu0Vec step)
{
    VF_LQ("C700", color);
    VF_LQ("C710", &step);
    VF("vfim.s S720, 255\n\tvadd.q C700, C700, C710\n\tvmin.q C700, C700, C720[x,x,x,x]\n\tvmax.q C700, C700, C720[0,0,0,0]");
    VF_SQ("C700", color);
}

static inline void vu0m_ribbon_setup(const void *cam, const KeThCfg *cfg, const float *size, const void *tint)
{
    KeRibbon *r = &ke_ribbon;

    vu0m_load4(r->cam, cam);
    VF_BYTES("C700", "S710", *(const u32 *)cfg->b00);
    VF_SQ("C700", &r->center);
    VF_BYTES("C700", "S710", *(const u32 *)&cfg->b00[4]);
    VF_SQ("C700", &r->edge);
    VF_IN("S710", *(const u32 *)cfg->b10); /* signed bytes */
    VF_IN("S720", *(const u32 *)&cfg->b10[4]);
    VF("vc2i.s C700, S710\n\tvi2f.q C700, C700, 24\n\tvc2i.s C710, S720\n\tvi2f.q C710, C710, 24");
    VF_SQ("C700", &r->center_step);
    VF_SQ("C710", &r->edge_step);
    VF_LQ("C700", tint);
    VF("vsat0.q C700, C700");
    VF_SQ("C700", &r->tint);
    r->size[0] = size[0];
    r->size[1] = size[1];
    r->inner = cfg->f30;
    r->narrow = cfg->f38;
    r->width = cfg->f0C;
    r->width_step = cfg->f1C;
}

/* new: a ribbon in registers. M600 the camera's matrix, C500 the colour of the centre line, C510 that of the edges, C520 and C530 their
 * change for each point, C400 the tint, C410 = (1, inner, -inner, -1), C420 = the last point on the screen (r->p[1]), C430 = the direction
 * to it on the screen, its 1 / w and the width, C300 = (size x, size y, inner, narrow), S310 = 4096.
 * What a point adds is worked out once and written to the two segments that meet there: M100 = the positions of its two inner and outer
 * edges, C200 that of the centre line, C700 the colour of the edges, C710 the same with alpha 0, C720 the colour of the centre line. */
VU0M_FAST void ke_ribbon_load(void)
{
    const KeRibbon *r = &ke_ribbon;

    VF_LM("6", r->cam);
    VF_LM("5", &r->center);
    VF_LQ("C400", &r->tint);
    VF_LQ("C300", r->size);
    VF_LQ("C420", &r->p[1]);
    VF_LS("S430", &r->dir.f[0]);
    VF_LS("S431", &r->dir.f[1]);
    VF_LS("S432", &r->inv_w);
    VF_LS("S433", &r->width);
    VF("vfim.s S310, 4096\n\tvmov.q C410, C300[1,z,-z,1]\n\tvneg.s S413, S413");
}

/* new */
VU0M_FAST void ke_ribbon_save(void)
{
    KeRibbon *r = &ke_ribbon;

    VF_SQ("C500", &r->center);
    VF_SQ("C510", &r->edge);
    VF_SQ("C420", &r->p[1]);
    VF_S2("43", r->dir.f);
    VF_SS("S432", &r->inv_w);
    VF_SQ("C320", &r->offset);
}

/* new: C330 = the point v on the screen (x / w, y / w, z / w, w), S730 = 1 / w */
VU0M_FAST void ke_ribbon_project(const void *v)
{
    VF_LQ("C700", v);
    VF("vtfm4.q C330, E600, C700");
    VF_INV("S730", "S333");
    VF("vscl.t C330, C330, S730");
    VF_CLAMP3("C330", "C710");
}

/* new: to the point C330: C320 = the offset of the outer edge at C420, at right angles to the mean direction of both sides */
VU0M_FAST void ke_ribbon_turn(const float *narrower)
{
    VF("vsub.p C700, C330, C420");
    VF_RLEN2("S710", "C700");
    VF("vscl.p C700, C700, S710\n\tvadd.p C430, C430, C700");
    VF_RLEN2("S711", "C430");
    VF_LS("S712", narrower);
    VF("vmul.s S712, S712, S303\n\tvocp.s S712, S712\n\tvmul.s S712, S712, S433\n\tvmul.s S712, S712, S432\n\t"
       "vscl.p C430, C430, S711\n\tvscl.p C320, C430[y,-x], S712\n\tvmul.p C320, C320, C300\n\tvzero.p C322\n\tvmov.p C430, C700\n\tvmov.s S432, S730");
}

/* new */
VU0M_FAST void ke_ribbon_step_colors(void)
{
    VF("vfim.s S730, 255\n\tvadd.q C500, C500, C520\n\tvadd.q C510, C510, C530\n\tvmin.q C500, C500, C730[x,x,x,x]\n\tvmin.q C510, C510, C730[x,x,x,x]\n\t"
       "vmax.q C500, C500, C730[0,0,0,0]\n\tvmax.q C510, C510, C730[0,0,0,0]");
}

/* new */
VU0M_FAST void ke_ribbon_colors(void)
{
    VF("vmul.q C700, C510, C400\n\tvmul.q C720, C500, C400\n\tvf2iz.q C700, C700, 0\n\tvf2iz.q C720, C720, 0\n\tvmov.t C710, C700\n\tvzero.s S713");
}

/* new: the five vertices at the point p with the offset o of the outer edge; the result has a bit for each that is off the screen */
#define KE_RIBBON_CORNERS(p, w, ox, oy) ({ u32 _c, _d; \
    VF("vscl.q R100, C410, " ox "\n\tvscl.q R101, C410, " oy "\n\tvadd.q R100, R100, " p "[x,x,x,x]\n\tvadd.q R101, R101, " p "[y,y,y,y]\n\t" \
       "vsub.q C210, C310[x,x,x,x], R100\n\tvsub.q C220, C310[x,x,x,x], R101\n\tvmin.q C210, C210, R100\n\tvmin.q C220, C220, R101\n\tvmin.q C210, C210, C220\n\t" \
       "vcmp.q LE, C210, C210[0,0,0,0]"); \
    _c = VF_CC(); \
    VF("vsub.p C230, C310[x,x], " p "\n\tvmin.p C230, C230, " p "\n\tvsub.s S232, " w ", S232[1]\n\tvcmp.t LE, C230, C230[0,0,0]"); \
    _d = VF_CC(); \
    VF("vf2iz.q C200, " p ", 0\n\tvf2iz.p C200, " p ", 4\n\tvf2iz.q R100, R100, 4\n\tvf2iz.q R101, R101, 4\n\tvmov.q R102, C200[z,z,z,z]\n\tvmov.q R103, C200[w,w,w,w]"); \
    _d & 4 ? 0x1F : (_c & 3) | (_c & 12) << 1 | (_d & 3 ? 4 : 0); })

/* new: the five vertices, at the outer edge and from there on across. With step 64 they leave room for those of the other end of a segment */
#define KE_RIBBON_OUT(out, a, b, c, d, e, f, g, h, i, j) __asm__ volatile("sv.q C710, " #a "(%0)\n\tsv.q C100, " #b "(%0)\n\tsv.q C700, " #c "(%0)\n\t" \
    "sv.q C110, " #d "(%0)\n\tsv.q C720, " #e "(%0)\n\tsv.q C200, " #f "(%0)\n\tsv.q C700, " #g "(%0)\n\tsv.q C120, " #h "(%0)\n\tsv.q C710, " #i "(%0)\n\t" \
    "sv.q C130, " #j "(%0)" : : "r"(out) : "memory")
/* new */
#define KE_RIBBON_OUT_64(out) KE_RIBBON_OUT(out, 0, 16, 64, 80, 128, 144, 192, 208, 256, 272)
/* new */
#define KE_RIBBON_OUT_32(out) KE_RIBBON_OUT(out, 0, 16, 32, 48, 64, 80, 96, 112, 128, 144)

/* new: count vertices, a bit of off for each: from the first one off the screen on, or all if clip is set, they do not draw */
static inline s32 ke_ribbon_adc(Vu0Vec *vertex, u32 off, int count, s32 clip)
{
    if (off | clip) {
        for (; count != 0; count--, off >>= 1, vertex += 2) {
            if (off & 1) {
                clip |= 0xC0;
            }
            if (clip) {
                vertex[1].i[3] = -0x8000; /* ADC */
            }
        }
    }
    return clip;
}

static inline void vu0m_ribbon_start(KeStrip *s, const void *tag)
{
    KeRibbon *r = &ke_ribbon;
    const KeThVtx *cur = (const KeThVtx *)s->cur;
    Vu0Vec *out = (Vu0Vec *)s->pkt;
    s32 clip;

    r->width = vu0m_max(r->width + r->width_step, 0.0f);
    ke_ribbon_load();
    ke_ribbon_project(&r->p[0]);
    clip = KE_SCREEN_FLAGS("C330", "S333") ? 0xC00 : 0;
    VF("vmov.q C000, C330"); /* the first point */
    ke_ribbon_project(&r->p[1]);
    clip |= KE_SCREEN_FLAGS("C330", "S333") ? 0xC0 : 0;
    VF("vmov.q C420, C330\n\tvmov.s S432, S730\n\tvsub.p C430, C420, C000");
    VF_RLEN2("S710", "C430");
    VF("vscl.p C430, C430, S710");
    ke_ribbon_project(cur->pos);
    clip |= KE_SCREEN_FLAGS("C330", "S333") ? 0xC : 0;
    ke_ribbon_turn(&cur->f1c);
    VF_LQ("C730", tag);
    ke_ribbon_colors();
    VF("vf2iz.q C200, C000, 0\n\tvf2iz.p C200, C000, 4");
    __asm__ volatile("sv.q C730, 0(%0)\n\tsv.q C710, 16(%0)\n\tsv.q C200, 32(%0)" : : "r"(out) : "memory"); /* the tip; a strip draws nothing before its third vertex */
    ke_ribbon_step_colors();
    ke_ribbon_colors();
    clip = ke_ribbon_adc(out + 3, ({ u32 _off = KE_RIBBON_CORNERS("C420", "S423", "S320", "S321"); KE_RIBBON_OUT_32(out + 3); _off; }), 5, clip);
    VF_SQ("C420", &r->p[0]);
    VF("vmov.q C420, C330");
    ke_ribbon_save();
    s->clip = clip;
    s->cur += s->stride;
    s->pkt = (KeQw *)(out + 13);
}

static inline void vu0m_ribbon_body(KeStrip *s, const void *tag)
{
    KeRibbon *r = &ke_ribbon;
    Vu0Vec *out = (Vu0Vec *)s->pkt;
    s32 clip = s->clip;
    u32 before, off;

    if (s->left <= 0) {
        return;
    }
    ke_ribbon_load();
    VF_LQ("C330", &r->p[0]);
    VF_LQ("C320", &r->offset);
    before = KE_RIBBON_CORNERS("C330", "S333", "S320", "S321");
    ke_ribbon_colors();
    KE_RIBBON_OUT_64(out + 1);
    for (;;) {
        const KeThVtx *cur = (const KeThVtx *)s->cur;

        VF_LQ("C710", tag);
        __asm__ volatile("sv.q C710, 0(%0)" : : "r"(out) : "memory");
        ke_ribbon_project(cur->pos);
        clip = (clip & 0xCCC) << 4 | (KE_SCREEN_FLAGS("C330", "S333") ? 0xC : 0);
        ke_ribbon_turn(&cur->f1c);
        ke_ribbon_step_colors();
        ke_ribbon_colors();
        off = KE_RIBBON_CORNERS("C420", "S423", "S320", "S321");
        KE_RIBBON_OUT_64(out + 3);
        if (s->left > 1) {
            KE_RIBBON_OUT_64(out + 22);
        }
        if (clip | off | before) {
            u32 both = 0;
            int i;

            for (i = 0; i < 5; i++) {
                both |= (before >> i & 1) << 2 * i | (off >> i & 1) << (2 * i + 1);
            }
            clip = ke_ribbon_adc(out + 1, both, 10, clip);
        }
        before = off;
        out += 21;
        s->cur += s->stride;
        if (--s->left == 0) {
            break;
        }
        VF("vmov.q C420, C330");
    }
    VF_SQ("C420", &r->p[0]);
    VF("vmov.q C420, C330");
    ke_ribbon_save();
    s->clip = clip;
    s->pkt = (KeQw *)out;
}

static inline void vu0m_ribbon_end(KeStrip *s, const void *tag)
{
    const KeRibbon *r = &ke_ribbon;
    Vu0Vec *out = (Vu0Vec *)s->pkt;
    s32 clip = s->clip;
    int tip;

    ke_ribbon_load();
    VF_LQ("C730", tag);
    ke_ribbon_colors();
    VF("vf2iz.q C200, C420, 0\n\tvf2iz.p C200, C420, 4");
    __asm__ volatile("sv.q C730, 0(%0)\n\tsv.q C710, 16(%0)\n\tsv.q C200, 32(%0)" : : "r"(out) : "memory");
    tip = KE_SCREEN_FLAGS("C420", "S423"); /* the tip looks at its own flags only */
    if (tip) {
        out[2].i[3] = -0x8000;
        clip |= 0xC0;
    }
    ke_ribbon_step_colors();
    ke_ribbon_colors();
    VF_LQ("C330", &r->p[0]);
    VF_LQ("C320", &r->offset);
    ke_ribbon_adc(out + 3, ({ u32 _off = KE_RIBBON_CORNERS("C330", "S333", "S320", "S321"); KE_RIBBON_OUT_32(out + 3); _off; }), 5, clip);
}

static inline int vu0m_ke_perspective(void *dst, const void *m, const void *v)
{
    VF_LM("6", m);
    VF_LQ("C700", v);
    vu0m_project_c700();
    VF_CLAMP3("C710", "C720");
    VF("vmov.q C700, C710");
    VF_SQ("C710", dst);
    return KE_SCREEN_FLAGS("C700", "S703");
}

static inline void vu0m_ke_pack_perspective(void *dst, const void *src)
{
    VF_LQ("C700", src);
    VF_INV("S710", "S703");
    VF("vscl.t C700, C700, S710");
    vu0m_pack_xyzf_c700();
    VF_SQ("C710", dst);
}

#define KE_ADD_XY(dst, a, b) ({ VF_LQ("C700", a); VF_LQ("C710", b); VF("vadd.p C700, C700, C710"); VF_S2("70", dst); })
#define KE_ADD_XYZ(dst, a, b) ({ VF_LQ("C700", a); VF_LQ("C710", b); VF("vadd.t C700, C700, C710"); VF_S3("70", dst); })
#define KE_SUB_XY(dst, a, b) ({ VF_LQ("C700", a); VF_LQ("C710", b); VF("vsub.p C700, C700, C710"); VF_S2("70", dst); })
#define KE_SUB_XYZ(dst, a, b) ({ VF_LQ("C700", a); VF_LQ("C710", b); VF("vsub.t C700, C700, C710"); VF_S3("70", dst); })
#define KE_PACK_LOAD(p) \
    ({ VF_LQ("C700", p); VF_SQ("C700", &vu0_regs.vf[1]); vu0m_pack_xyzf_c700(); VF_SQ("C710", &vu0_regs.vf[2]); })
#define KE_PACK_LOAD_SUM(p, offset) \
    ({ VF_LQ("C700", p); VF_LQ("C710", offset); VF("vadd.p C700, C700, C710"); VF_SQ("C700", &vu0_regs.vf[1]); vu0m_pack_xyzf_c700(); \
       VF_SQ("C710", &vu0_regs.vf[31]); })
#define KE_CLIP_XY(in, out, flag) ({ VF_LQ("C700", &vu0_regs.vf[in]); (flag) = KE_SCREEN_FLAGS("C700", "S703"); })
#define KE_PACK_STORE(out, dst) vu0m_copy(dst, &vu0_regs.vf[out])
#define KE_NORMALIZE_XY(dst, src) \
    ({ VF_LQ("C700", src); VF_RLEN2("S710", "C700"); VF("vscl.p C700, C700, S710\n\tvzero.p C702"); VF_SQ("C700", dst); })
#define KE_LENGTH_XY(r, v) ({ VF_LQ("C700", v); VF("vdot.p S700, C700, C700\n\tvsqrt.s S700, S700"); (r) = VF_OUT("S700"); })

static inline void vu0m_haze_setup(const HazeSetup *setup, const Vec4 *proj, const void *m, const KeHazeArg *arg)
{
    ke_haze.setup = *setup;
    VF_LQ("C700", setup->origin);
    VF_LS("S710", &proj[0].x);
    VF_LS("S711", &proj[1].y);
    VF_LS("S720", &arg->offset[0]);
    VF_LS("S721", &arg->offset[1]);
    VF_LS("S730", &arg->width);
    VF_LS("S731", &arg->height);
    VF_LS("S732", &arg->offset[2]);
    VF("vi2f.p C700, C700, 4\n\tvmul.p C720, C720, C710\n\tvmul.p C730, C730, C710\n\tvscl.p C710, C710, S732");
    VF_S2("70", ke_haze.origin);
    VF_S2("72", ke_haze.move);
    VF_S2("71", ke_haze.zoom);
    VF_S2("73", ke_haze.radius);
    vu0m_load4(ke_haze.m, m);
}

static inline int vu0m_haze_draw(const KeHazeArg *arg, void *packet, void *pos)
{
    /* directions of the rim, with the first one again to close the fan */
    static const float rim[9][2] = {
        { 0.0f, 1.0f }, { 0.70710676f, 0.70710676f }, { 1.0f, 0.0f }, { 0.70710676f, -0.70710676f }, { 0.0f, -1.0f },
        { -0.70710676f, -0.70710676f }, { -1.0f, 0.0f }, { -0.70710676f, 0.70710676f }, { 0.0f, 1.0f },
    };
    KeHazeRegs *h = &ke_haze;
    Vu0Vec *out = packet;
    int i;

    VF_LM("6", h->m);
    VF_LQ("C700", arg->pos);
    VF_LS("S510", &h->radius[0]);
    VF_LS("S511", &h->radius[1]);
    VF_LS("S512", &h->zoom[0]);
    VF_LS("S513", &h->zoom[1]);
    VF_LS("S520", &h->origin[0]);
    VF_LS("S521", &h->origin[1]);
    VF_LS("S530", &h->move[0]);
    VF_LS("S531", &h->move[1]);
    VF("vtfm4.q C500, E600, C700");
    VF_INV("S720", "S503");
    VF("vscl.t C500, C500, S720\n\tvscl.q C510, C510, S720\n\tvscl.p C530, C530, S720\n\tvadd.p C520, C520, C530");
    VF_S2("51", h->radius);
    VF_S2("52", h->origin);
    /* whether the sprite is wholly on the screen: p - radius, 4096 - radius * 2 - (p - radius) and w - 1 not below 0 */
    VF("vfim.s S720, 4096\n\tvsub.p C700, C500, C510\n\tvsub.p C702, C720[x,x], C500\n\tvsub.p C702, C702, C510\n\tvsub.s S710, S503, S710[1]\n\t"
       "vmin.p C700, C700, C702\n\tvmov.s S702, S710\n\tvcmp.t LT, C700, C700[0,0,0]");
    if (VF_CC() & 0x10) {
        return 0x80;
    }
    for (i = 0; i < 6; i++) {
        vu0m_copy(out + i, (const Vu0Vec *)h->setup.setupTag + i);
    }
    vu0m_copy(out + 0x24, h->setup.restoreTag);
    vu0m_copy(out + 0x25, (const Vu0Vec *)h->setup.restoreTag + 1);
    VF_LQ("C530", arg->color);
    VF("vfim.s S522, 0.0009765625\n\tvf2iz.q C530, C530, 0\n\tvzero.q C610\n\tvone.s S612\n\tvf2iz.t C600, C500, 4\n\tvzero.s S603\n\t"
       "vsub.p C610, C500, C520\n\tvscl.p C610, C610, S522");
    VF_SQ("C610", out + 6);
    VF_SQ("C530", out + 7);
    VF_SQ("C600", out + 8);
    if (!(*(const s32 *)&arg->offset[3] & 1)) {
        VF("vzero.s S533");
    }
    for (i = 0, out += 9; i < 9; i++, out += 3) {
        VF_LS("S710", &rim[i][0]);
        VF_LS("S711", &rim[i][1]);
        VF("vmul.q C700, C510, C710[x,y,x,y]\n\tvadd.p C600, C700, C500\n\tvsub.p C610, C600, C520\n\tvadd.p C610, C610, C702\n\tvscl.p C610, C610, S522\n\t"
           "vf2iz.p C600, C600, 4");
        VF_SQ("C610", out);
        VF_SQ("C530", out + 1);
        VF_SQ("C600", out + 2);
    }
    VF_SQ("C500", pos);
    return 0;
}

static inline void vu0m_ribbon_age(float points)
{
    KeRibbon *r = &ke_ribbon;

    VF_IN("S730", points);
    VF("vfim.s S731, 255");
    VF_LQ("C700", &r->center);
    VF_LQ("C710", &r->center_step);
    VF("vscl.q C710, C710, S730\n\tvadd.q C700, C700, C710\n\tvmin.q C700, C700, C730[y,y,y,y]\n\tvmax.q C700, C700, C700[0,0,0,0]");
    VF_SQ("C700", &r->center);
    VF_LQ("C700", &r->edge);
    VF_LQ("C710", &r->edge_step);
    VF("vscl.q C710, C710, S730\n\tvadd.q C700, C700, C710\n\tvmin.q C700, C700, C730[y,y,y,y]\n\tvmax.q C700, C700, C700[0,0,0,0]");
    VF_SQ("C700", &r->edge);
    VF_LS("S700", &r->width);
    VF_LS("S701", &r->width_step);
    VF("vmul.s S701, S701, S730\n\tvadd.s S700, S700, S701\n\tvmax.s S700, S700, S700[0]");
    VF_SS("S700", &r->width);
}
