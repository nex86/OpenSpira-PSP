/* The effects' models (op_md_c.h): their transform and the faces that go straight to the GS, on the PSP's vector unit. */
#define PORT_MODEL /* op_md_c.h keeps its own versions, for the packets this file does not draw */
#include "common.h"
#include "op_md_c.h"
#include "gfx_face.h"
#include "ffx/gs_regs.h"

#define ALWAYS static inline __attribute__((always_inline))
#define SCALE_X (480 / 512.0f) /* as in src/gfx_int.h */
#define SCALE_Y (272 / 416.0f)

extern u32 ge_frame; /* counts the pictures */
extern OpChain10 g_OpModelOrderingTable[];
typedef struct { u32 v; } __attribute__((packed)) Word;
#define WORD(p) (((const Word *)(p))->v) /* from any address */

/* ---------------------------------------------------------------- vertices */

/* C110 = the point: s16[3], or a row whose w does not count */
#define POINT_S16(p) __asm__ volatile("mtv %0, S100\n\tmtv %1, S101\n\tvs2i.p C110, C100\n\tvi2f.q C110, C110, 16\n\tvone.s S113" : : "r"(WORD(p)), "r"((u32)*(const u16 *)((const u8 *)(p) + 4)))
#define POINT_ROW(p) __asm__ volatile("lv.q C110, 0(%0)\n\tvone.s S113" : : "r"(p))

/* What the transform found out about all vertices of a model, in a free word of the block that every drawer clears in front of it (see
 * MODEL_CLEAR_COUNTERS). A face is not looked at if the answer is known. */
enum { SEEN_NOTHING = 1, /* all are beyond the same side of the view */ SEEN_FLAT = 2 /* their distances are the same to 2 % */ };
#define SEEN(scratch) (*(u32 *)(scratch)->pad1E8)

/* The numbers that a box around vertices must keep to: its highest ones have to be from C420 to C430, its lowest ones from C620 to C630. Uses C300 to C320 */
ALWAYS void limits(const void *bounds)
{
    __asm__ volatile("lv.q C300, 0(%0)\n\tlv.s S310, 28(%0)\n\tlv.s S320, 44(%0)\n\tvabs.s S312, S303\n\tvabs.s S310, S310\n\tvabs.s S320, S320\n\tvcst.s S322, VFPU_HUGE\n\t"
                     "vmov.s S311, S310\n\tvmov.s S321, S320\n\tvsub.t C420, C300, C310\n\tvadd.t C630, C300, C310\n\tvadd.t C430, C300, C320\n\tvsub.t C620, C300, C320" : : "r"(bounds), "m"(*(const float (*)[12])bounds));
}

ALWAYS void one_vertex(const u8 *point, Vu0Vec *out, float *fogOut, int packed, int second, int fog)
{
    s32 w;

    if (packed) {
        POINT_S16(point);
    } else {
        POINT_ROW(point);
    }
    __asm__ volatile("vtfm4.q C200, E000, C110\n\tvrcp.s S630, S203\n\tmfv %0, S203" : "=r"(w));
    if (w <= 0) { /* as a float: behind the camera */
        __asm__ volatile("vzero.t C200\n\tvone.s S203");
    } else {
        if (fog) {
            __asm__ volatile("vmul.s S720, S203, S500\n\tvadd.s S720, S720, S501\n\tvmin.s S720, S720, S502\n\tvmax.s S720, S720, S720[0]\n\tvmul.s S720, S720, S503\n\t"
                             "vmul.s S721, S203, S510\n\tvadd.s S721, S721, S511\n\tvmin.s S721, S721, S511\n\tvmax.s S721, S721, S512\n\tsv.s S720, 8(%0)\n\tsv.s S721, 12(%0)" : : "r"(fogOut) : "memory");
        }
        __asm__ volatile("vscl.t C200, C200, S630\n\tvmov.s S203, S630");
        if (second) {
            __asm__ volatile("vtfm4.q C300, E400, C110\n\tvrcp.s S303, S303\n\tvmul.s S202, S302, S303");
        }
    }
    __asm__ volatile("vmin.q C600, C600, C200\n\tvmax.q C610, C610, C200\n\tsv.q C200, 0(%0)" : : "r"(out) : "memory");
}

/* M000: the matrix, M400: the second one, C500 and C510: the fog's numbers, C600 and C610: the box around the vertices so far.
 * Four at a time: M100: the points, M200: where they are, M300: the same by the second matrix. */
ALWAYS void vertices(const u8 *points, Vu0Vec *out, float *fogOut, int count, const int packed, const int second, const int fog)
{
    const int step = packed ? 6 : 16;

    for (; count >= 4; count -= 4, points += step * 4, out += 4, fogOut += 16) {
        s32 w;

        if (packed) {
            if ((uptr)points & 2) {
                __asm__ volatile("mtv %0, S700\n\tmtv %1, S701\n\tmtv %2, S702\n\tmtv %3, S703\n\tmtv %4, S710\n\tmtv %5, S711"
                                 : : "r"(WORD(points)), "r"(WORD(points + 4)), "r"(WORD(points + 8)), "r"(WORD(points + 12)), "r"(WORD(points + 16)), "r"(WORD(points + 20)));
            } else {
                __asm__ volatile("ulv.q C700, 0(%0)\n\tlv.s S710, 16(%0)\n\tlv.s S711, 20(%0)" : : "r"(points) : "memory");
            }
            __asm__ volatile("vs2i.p C720, C700\n\tvs2i.p C730, C702\n\tvs2i.p C710, C710\n\tvi2f.q C720, C720, 16\n\tvi2f.q C730, C730, 16\n\tvi2f.q C710, C710, 16\n\t"
                             "vmov.t C100, C720\n\tvmov.s S110, S723\n\tvmov.t C111, C730\n\tvmov.p C120, C732\n\tvmov.s S122, S710\n\tvmov.t C130, C711\n\tvone.q R103");
        } else {
            __asm__ volatile("lv.q C100, 0(%0)\n\tlv.q C110, 16(%0)\n\tlv.q C120, 32(%0)\n\tlv.q C130, 48(%0)\n\tvone.q R103" : : "r"(points) : "memory");
        }
        __asm__ volatile("vmmul.q M200, M000, M100\n\tvmin.p C620, R203, R223\n\tvmin.s S620, S620, S621\n\tvrcp.q C630, R203\n\tmfv %0, S620" : "=r"(w));
        if (__builtin_expect(w <= 0, 0)) {
            int i;

            for (i = 0; i < 4; i++) {
                one_vertex(points + i * step, out + i, fogOut + i * 4, packed, second, fog);
            }
            continue;
        }
        if (fog) {
            __asm__ volatile("vscl.q C720, R203, S500\n\tvscl.q C730, R203, S510\n\tvadd.q C720, C720, C500[y,y,y,y]\n\tvadd.q C730, C730, C510[y,y,y,y]\n\t"
                             "vmin.q C720, C720, C500[z,z,z,z]\n\tvmin.q C730, C730, C510[y,y,y,y]\n\tvmax.q C720, C720, C720[0,0,0,0]\n\tvmax.q C730, C730, C510[z,z,z,z]\n\tvscl.q C720, C720, S503\n\t"
                             "sv.s S720, 8(%0)\n\tsv.s S730, 12(%0)\n\tsv.s S721, 24(%0)\n\tsv.s S731, 28(%0)\n\tsv.s S722, 40(%0)\n\tsv.s S732, 44(%0)\n\tsv.s S723, 56(%0)\n\tsv.s S733, 60(%0)"
                             : : "r"(fogOut) : "memory");
        }
        __asm__ volatile("vscl.t C200, C200, S630\n\tvscl.t C210, C210, S631\n\tvscl.t C220, C220, S632\n\tvscl.t C230, C230, S633\n\tvmov.q R203, C630");
        if (second) {
            __asm__ volatile("vmmul.q M300, M400, M100\n\tvrcp.q C620, R303\n\tvmul.q R202, R302, C620");
        }
        __asm__ volatile("vmin.q C720, C200, C210\n\tvmax.q C730, C200, C210\n\tvmin.q C700, C220, C230\n\tvmax.q C710, C220, C230\n\t"
                         "vmin.q C600, C600, C720\n\tvmax.q C610, C610, C730\n\tvmin.q C600, C600, C700\n\tvmax.q C610, C610, C710\n\t"
                         "sv.q C200, 0(%0)\n\tsv.q C210, 16(%0)\n\tsv.q C220, 32(%0)\n\tsv.q C230, 48(%0)" : : "r"(out) : "memory");
    }
    for (; count > 0; count--, points += step, out++, fogOut += 4) {
        one_vertex(points, out, fogOut, packed, second, fog);
    }
}

/* Is a model beyond one side of the view as a whole? By the box around its points, a fifth of the time of the transform, which writes a row for each point. All corners
 * have to be behind the camera, or beyond the left or the upper side (where a point behind the camera counts, see one_vertex()), or in front of the camera and beyond
 * the right or the lower side. M000: the matrix; at least four points */
static int box_outside(const u8 *points, int count, int packed)
{
    const int step = packed ? 6 : 16;
    s32 before, behind;
    int i;

    __asm__ volatile("vcst.q C300, VFPU_HUGE\n\tvmov.q C310, C300\n\tvmov.q C320, C300\n\tvneg.q C400, C300\n\tvmov.q C410, C400\n\tvmov.q C420, C400");
    for (i = 0; i < count; i += 4) {
        const u8 *p = points + (i + 4 <= count ? i : count - 4) * step; /* the last ones once more */

        if (!packed) {
            __asm__ volatile("lv.q C100, 0(%0)\n\tlv.q C110, 16(%0)\n\tlv.q C120, 32(%0)\n\tlv.q C130, 48(%0)\n\tvmin.q C200, C100, C110\n\tvmax.q C210, C100, C110\n\t"
                             "vmin.q C220, C120, C130\n\tvmax.q C230, C120, C130\n\tvmin.q C300, C300, C200\n\tvmax.q C400, C400, C210\n\tvmin.q C300, C300, C220\n\tvmax.q C400, C400, C230"
                             : : "r"(p) : "memory");
            continue;
        }
        if ((uptr)p & 2) {
            __asm__ volatile("mtv %0, S700\n\tmtv %1, S701\n\tmtv %2, S702\n\tmtv %3, S703\n\tmtv %4, S710\n\tmtv %5, S711"
                             : : "r"(WORD(p)), "r"(WORD(p + 4)), "r"(WORD(p + 8)), "r"(WORD(p + 12)), "r"(WORD(p + 16)), "r"(WORD(p + 20)));
        } else {
            __asm__ volatile("ulv.q C700, 0(%0)\n\tlv.s S710, 16(%0)\n\tlv.s S711, 20(%0)" : : "r"(p) : "memory");
        }
        /* xyzx yzxy zxyz of four points: a smallest and a largest number for each of the twelve places */
        __asm__ volatile("vs2i.p C720, C700\n\tvs2i.p C730, C702\n\tvs2i.p C710, C710\n\tvi2f.q C720, C720, 16\n\tvi2f.q C730, C730, 16\n\tvi2f.q C710, C710, 16\n\t"
                         "vmin.q C300, C300, C720\n\tvmax.q C400, C400, C720\n\tvmin.q C310, C310, C730\n\tvmax.q C410, C410, C730\n\tvmin.q C320, C320, C710\n\tvmax.q C420, C420, C710");
    }
    if (packed) {
        __asm__ volatile("vmov.s S500, S303\n\tvmov.t C501, C310\n\tvmov.p C510, C312\n\tvmov.s S512, S320\n\tvmin.t C300, C300, C321\n\tvmin.t C500, C500, C510\n\tvmin.t C300, C300, C500\n\t"
                         "vmov.s S500, S403\n\tvmov.t C501, C410\n\tvmov.p C510, C412\n\tvmov.s S512, S420\n\tvmax.t C400, C400, C421\n\tvmax.t C500, C500, C510\n\tvmax.t C400, C400, C500");
    }
    __asm__ volatile("vmov.t C330, C300");
    limits(g_OpClipBounds.bounds);
    /* M100, M200: the corners (C700, C710: the box), M500, M600: times the matrix; C700: x - w * left, C710: y - w * top, C720, C730: right and bottom, C100: w */
    __asm__ volatile("vmov.t C700, C330\n\tvmov.t C710, C400\n\tvmov.q C100, C700\n\tvmov.q C110, C710\n\tvmov.q C120, C700\n\tvmov.q C130, C710\n\tvmov.s S111, S701\n\tvmov.s S121, S711\n\t"
                     "vmov.q R102, C700[z,z,z,z]\n\tvone.q R103\n\tvmmov.q M200, M100\n\tvmov.q R202, C710[z,z,z,z]\n\tvmmul.q M500, M000, M100\n\tvmmul.q M300, M000, M200\n\t"
                     "vscl.q C700, R503, S420\n\tvscl.q C110, R303, S420\n\tvscl.q C710, R503, S421\n\tvscl.q C120, R303, S421\n\t"
                     "vscl.q C720, R503, S630\n\tvscl.q C130, R303, S630\n\tvscl.q C730, R503, S631\n\tvscl.q C200, R303, S631\n\t"
                     "vsub.q C700, R500, C700\n\tvsub.q C110, R300, C110\n\tvsub.q C710, R501, C710\n\tvsub.q C120, R301, C120\n\t"
                     "vsub.q C720, R500, C720\n\tvsub.q C130, R300, C130\n\tvsub.q C730, R501, C730\n\tvsub.q C200, R301, C200\n\t"
                     "vmax.q C700, C700, C110\n\tvmax.q C710, C710, C120\n\tvmin.q C720, C720, C130\n\tvmin.q C730, C730, C200\n\tvmin.q C100, R503, R303\n\tvmax.q C110, R503, R303\n\t"
                     "vmax.p C700, C700, C702\n\tvmax.p C710, C710, C712\n\tvmin.p C720, C720, C722\n\tvmin.p C730, C730, C732\n\tvmin.p C100, C100, C102\n\tvmax.p C110, C110, C112\n\t"
                     "vmax.s S700, S700, S701\n\tvmax.s S710, S710, S711\n\tvmin.s S720, S720, S721\n\tvmin.s S730, S730, S731\n\tvmin.s S100, S100, S101\n\tvmax.s S110, S110, S111\n\t"
                     "vmin.s S700, S700, S710\n\tvmin.s S700, S700, S110\n\tvmax.s S720, S720, S730\n\tvmin.s S720, S720, S100\n\tmfv %0, S700\n\tmfv %1, S720" : "=r"(before), "=r"(behind));
    return before < 0 || behind > 0; /* as floats */
}

void port_model_transform(const OmdH *omd, OpMdDrawReq *req, ModelRenderScratch *scratch, int packed, const Vu0Vec *fog)
{
    const u8 *points = (const u8 *)req->geometry.points;
    Vu0Vec *out = (Vu0Vec *)scratch->vertices;
    float *fogOut = (float *)scratch->fog;
    const int count = (u16)omd->vc, second = req->secondMatrix != 0;
    s32 beyond, flat;
    u8 *line;

    __asm__ volatile("ulv.q C000, 0(%0)\n\tulv.q C010, 16(%0)\n\tulv.q C020, 32(%0)\n\tulv.q C030, 48(%0)" : : "r"(req->matrix) : "memory");
    if (!second) {
        req->secondMatrix = req->matrix;
    }
    if (count >= 12 && box_outside(points, count, packed)) {
        SEEN(scratch) = SEEN_NOTHING; /* no drawer reads the rows then */
        return;
    }
    for (line = (u8 *)(((uptr)out + 63) & ~63); line + 64 <= (u8 *)(out + count); line += 64) {
        __asm__ volatile("cache 0x18, 0(%0)" : : "r"(line) : "memory"); /* the line will be written as a whole: no reading before it */
    }
    __asm__ volatile("vcst.q C600, VFPU_HUGE\n\tvcst.q C610, VFPU_HUGE\n\tvneg.q C610, C610");
    if (second) {
        __asm__ volatile("ulv.q C400, 0(%0)\n\tulv.q C410, 16(%0)\n\tulv.q C420, 32(%0)\n\tulv.q C430, 48(%0)" : : "r"(req->secondMatrix) : "memory");
    }
    if (fog != 0) {
        const float *value = fog[req->flags & MODEL_REQ_FOG_VALUE ? 1 : 3].f, *scale = fog[req->flags & MODEL_REQ_FOG_SCALE ? 2 : 4].f;
        const float c[8] __attribute__((aligned(16))) = { scale[0], scale[2], scale[3], 1.0f / 128.0f, value[0], value[3], value[1], 0 };

        __asm__ volatile("lv.q C500, 0(%0)\n\tlv.q C510, 16(%0)" : : "r"(c), "m"(c));
        vertices(points, out, fogOut, count, packed, second, 1);
    } else if (packed && !second) {
        vertices(points, out, fogOut, count, 1, 0, 0);
    } else {
        vertices(points, out, fogOut, count, packed, second, 0);
    }
    limits(g_OpClipBounds.bounds);
    __asm__ volatile("vsub.p C100, C610, C420\n\tvsub.p C110, C630, C600\n\tvfim.s S220, 1.01953125\n\tvmin.p C100, C100, C110\n\tvmul.s S220, S603, S220\n\t"
                     "vmin.s S100, S100, S101\n\tvsub.s S220, S220, S613\n\tmfv %0, S100\n\tmfv %1, S220" : "=r"(beyond), "=r"(flat));
    SEEN(scratch) = count > 0 ? (beyond < 0 ? SEEN_NOTHING : 0) | (flat >= 0 ? SEEN_FLAT : 0) : 0;
}

/* one vertex for the drawers that cut (opMdTransformClip): matrices in vu0_regs */
void port_model_clip_vertex(const void *point, int packed, void *screen, void *raw, void *clip)
{
    float w;

    if (packed) {
        POINT_S16(point);
    } else {
        POINT_ROW(point);
    }
    __asm__ volatile(
        "lv.q C000, 0(%1)\n\tlv.q C010, 16(%1)\n\tlv.q C020, 32(%1)\n\tlv.q C030, 48(%1)\n\t"
        "lv.q C400, 64(%1)\n\tlv.q C410, 80(%1)\n\tlv.q C420, 96(%1)\n\tlv.q C430, 112(%1)\n\t"
        "vtfm4.q C120, E400, C110\n\tvtfm4.q C500, E000, C110\n\tsv.q C110, 0(%2)\n\tvrcp.s S130, S123\n\tsv.q C500, 0(%3)\n\tmfv %0, S123"
        : "=r"(w) : "r"(&vu0_regs.vf[20]), "r"(raw), "r"(clip) : "memory");
    if (!(w > 0.0f)) {
        vu0m_unit_w(screen);
        return;
    }
    __asm__ volatile("vscl.t C120, C120, S130\n\tlv.s S131, 0(%1)\n\tvadd.s S122, S122, S131\n\tvmov.s S123, S130\n\tsv.q C120, 0(%0)"
                     : : "r"(screen), "r"(&vu0_regs.vf[19]) : "memory");
}

/* ---------------------------------------------------------------- faces */

/* C600 and C610: the colors' factor and what is added; C620: the middle of the view, C630: half its size, C720: the size of the GS's area, C320: 1.
 * C700 and C710: the same for the places of the vertices on the screen. */
static void constants(const ModelRenderScratch *scratch, const float *place)
{
    const Vu0Vec *bounds = &vu0_regs.vf[27];
    float inner = __builtin_fabsf(bounds[1].f[3]), outer = __builtin_fabsf(bounds[2].f[3]);
    float size[8] __attribute__((aligned(16))) = { inner, inner, __builtin_fabsf(bounds[0].f[3]), 0, outer, outer, 0, 0 };
    static const float unit = 255.0f / 256 * (1 + 1.0f / (1 << 20)); /* vuc2ifs makes 256 of 255; a little more, or 128 becomes 127.99999 and is cut to 127 */

    __asm__ volatile(
        "ulv.q C600, 0(%0)\n\tlv.s S730, 0(%5)\n\tvscl.q C600, C600, S730\n\tulv.q C610, 0(%1)\n\tlv.q C620, 0(%2)\n\tlv.q C630, 0(%3)\n\tlv.q C720, 16(%3)\n\t"
        "lv.q C700, 0(%4)\n\tlv.q C710, 16(%4)\n\tvone.t C320"
        : : "r"(&scratch->state.shading.color), "r"(&scratch->state.shading.specular), "r"(bounds), "r"(size), "r"(place), "r"(&unit) : "memory");
}

ALWAYS void load(const Vu0Vec *const *p, int corners)
{
    __asm__ volatile("lv.q C000, 0(%0)\n\tlv.q C010, 0(%1)\n\tlv.q C020, 0(%2)" : : "r"(p[0]), "r"(p[1]), "r"(p[2]) : "memory");
    if (corners == 4) {
        __asm__ volatile("lv.q C030, 0(%0)" : : "r"(p[3]) : "memory");
    }
}

/* the box around the corners: lowest in C200, highest in C210, from the middle of the view */
ALWAYS void box(int corners)
{
    if (corners == 4) {
        __asm__ volatile("vmin.t C200, C000, C010\n\tvmax.t C210, C000, C010\n\tvmin.t C220, C020, C030\n\tvmax.t C230, C020, C030\n\t"
                         "vmin.t C200, C200, C220\n\tvmax.t C210, C210, C230\n\tvsub.t C200, C200, C620\n\tvsub.t C210, C210, C620");
    } else {
        __asm__ volatile("vmin.t C200, C000, C010\n\tvmax.t C210, C000, C010\n\tvmin.t C200, C200, C020\n\tvmax.t C210, C210, C020\n\t"
                         "vsub.t C200, C200, C620\n\tvsub.t C210, C210, C620");
    }
}

/* as opMdOutside */
ALWAYS int outside(void)
{
    s32 r;

    __asm__ volatile("vadd.t C220, C210, C630\n\tvsub.t C230, C630, C200\n\tvsub.p C300, C720, C210\n\tvadd.p C310, C720, C200\n\t"
                     "vmin.t C220, C220, C230\n\tvmin.p C300, C300, C310\n\tvmin.p C300, C300, C220\n\tvmin.s S300, S300, S301\n\tvmin.s S300, S300, S222\n\tmfv %0, S300"
                     : "=r"(r));
    return r < 0;
}

/* a corner is outside of the view: the face is cut */
ALWAYS int crosses(void)
{
    s32 r;

    __asm__ volatile("vadd.t C220, C200, C630\n\tvsub.t C230, C630, C210\n\tvmin.t C220, C220, C230\n\tvmin.s S220, S220, S221\n\tvmin.s S220, S220, S222\n\tmfv %0, S220" : "=r"(r));
    return r < 0;
}

/* A face that crosses the edges: is it in front of the eye and small enough that the GE can cut it itself, as it does with all that leaves the picture?
 * After crosses(). */
ALWAYS int fits(int corners)
{
    s32 r;

    __asm__ volatile("vadd.p C220, C720, C200\n\tvsub.p C230, C720, C210\n\tvmin.p C220, C220, C230\n\tvadd.s S222, S632, S202\n\tvsub.s S232, S632, S212\n\t"
                     "vmin.s S220, S220, S221\n\tvmin.s S222, S222, S232\n\tvmin.s S220, S220, S222\n\tvmin.s S221, S003, S013\n\tvmin.s S221, S221, S023");
    if (corners == 4) {
        __asm__ volatile("vmin.s S221, S221, S033");
    }
    __asm__ volatile("vmin.s S220, S220, S221\n\tmfv %0, S220" : "=r"(r)); /* 1 / w is never 0 */
    return r > 0;
}

/* as opMdSameSideOut. Uses M000 to M200 */
ALWAYS int same_side(const Vu0Vec *clip, const u16 *v, int corners)
{
    s32 r;

    __asm__ volatile("lv.q C000, 0(%0)\n\tlv.q C010, 0(%1)\n\tlv.q C020, 0(%2)\n\tvabs.s S003, S003\n\tvabs.s S013, S013\n\tvabs.s S023, S023\n\t"
                     "vscl.t C100, C320, S003\n\tvsub.t C200, C100, C000\n\tvadd.t C210, C100, C000\n\t"
                     "vscl.t C100, C320, S013\n\tvsub.t C220, C100, C010\n\tvadd.t C230, C100, C010\n\tvmax.t C200, C200, C220\n\tvmax.t C210, C210, C230\n\t"
                     "vscl.t C100, C320, S023\n\tvsub.t C220, C100, C020\n\tvadd.t C230, C100, C020\n\tvmax.t C200, C200, C220\n\tvmax.t C210, C210, C230"
                     : : "r"(clip + v[0]), "r"(clip + v[1]), "r"(clip + v[2]) : "memory");
    if (corners == 4) {
        __asm__ volatile("lv.q C030, 0(%0)\n\tvabs.s S033, S033\n\tvscl.t C100, C320, S033\n\tvsub.t C220, C100, C030\n\tvadd.t C230, C100, C030\n\t"
                         "vmax.t C200, C200, C220\n\tvmax.t C210, C210, C230" : : "r"(clip + v[3]) : "memory");
    }
    __asm__ volatile("vmin.t C200, C200, C210\n\tvmin.s S200, S200, S201\n\tvmin.s S200, S200, S202\n\tmfv %0, S200" : "=r"(r));
    return r < 0;
}

/* as opMdFaceColor, 8 bits for each part, in S120 */
ALWAYS void color_part(u32 color, const Vu0Vec *light, const float *scale)
{
    __asm__ volatile("mtv %0, S120\n\tvuc2ifs.s C120, S120\n\tvi2f.q C120, C120, 23" : : "r"(color));
    if (light) {
        __asm__ volatile("lv.q C130, 0(%0)\n\tvmul.t C120, C120, C130" : : "r"(light) : "memory");
    }
    __asm__ volatile("vmul.q C120, C120, C600");
    if (scale) {
        __asm__ volatile("lv.s S130, 0(%0)\n\tvscl.q C120, C120, S130" : : "r"(scale) : "memory");
    }
    __asm__ volatile("vadd.q C120, C120, C610\n\tvf2iz.q C120, C120, 23\n\tvi2uc.q S120, C120");
}

ALWAYS u32 color_of(u32 color, const Vu0Vec *light, const float *scale)
{
    u32 c;

    color_part(color, light, scale);
    __asm__ volatile("mfv %0, S120" : "=r"(c));
    return c >> 24 ? c : c | 1 << 24;
}

/* For FINISH and what follows it. C500: the texture's scale and what is added; C510: the scroll, 128, 1 for colors brighter than the texture;
 * C520: the factors of the fog and of alpha, each with what is added; S530: 256, S531: 256 / 255, S532: a fog of 255 as a factor, C330: the fog's color */
static void finish_constants(const GfxFaces *f, const s32 *scroll)
{
    static const float unit = 255.0f / 256 * (1 + 1.0f / (1 << 20)); /* see constants() */
    const int textured = f->textured;
    const u32 to = f->fogColor;
    const float c[20] __attribute__((aligned(16))) = {
        textured ? f->uv[0] : 0, textured ? f->uv[1] : 0, textured ? f->uv[2] : 0, textured ? f->uv[3] : 0,
        (float)scroll[0], (float)scroll[1], 128, f->bright ? 1 : 0,
        f->fogged ? unit / 255 : 0, f->fogged ? 0 : unit, (textured ? f->alphaScale : 256) * unit / 256, textured ? (float)f->alphaAdd : 0,
        256, 256 / 255.0f, unit, 0,
        (to & 255) * (256 / 255.0f), (to >> 8 & 255) * (256 / 255.0f), (to >> 16 & 255) * (256 / 255.0f), 0 };

    __asm__ volatile("lv.q C500, 0(%0)\n\tlv.q C510, 16(%0)\n\tlv.q C520, 32(%0)\n\tlv.q C530, 48(%0)\n\tlv.q C330, 64(%0)" : : "r"(c), "m"(c));
}
/* The color in S120 as put() in gfx.c makes the GE's from it, to the same byte: alpha at least 1, the fog (S130, a whole number from 0 to 255), the
 * texture's alpha, and brighter if alpha is above 128. FOG: what the fog adds, which is nothing with a texture. */
#define FINISH(FOG) \
    "vuc2ifs.s C120, S120\n\tvi2f.q C120, C120, 23\n\tvmax.s S123, S123, S531\n\tvmul.s S130, S130, S520\n\tvadd.s S130, S130, S521\n\t" \
    "vscl.t C120, C120, S130\n\tvmul.s S123, S123, S522\n\t" FOG "vf2iz.q C120, C120, 0\n\tvi2f.q C120, C120, 0\n\tvadd.s S123, S123, S523\n\t" \
    "vmul.s S131, S123, S513\n\tvmax.s S131, S131, S512\n\tvscl.t C120, C120, S131\n\tvmul.s S123, S123, S530\n\tvf2iz.q C120, C120, 16\n\t" \
    "vi2uc.q S120, C120"
#define FOG_COLOR "vsub.s S131, S532, S130\n\tvscl.t C100, C330, S131\n\tvadd.t C120, C120, C100\n\t"

/* The same for four corners, side by side so that no step waits for the one before: M100: the colors, a byte's 255 being 256, C210: the fogs.
 * The results are in C300. Uses C200 to C230. */
#define FOUR(a, b, c, d) a "\n\t" b "\n\t" c "\n\t" d "\n\t"
#define EACH(op, end) FOUR(op " C100, C100" end, op " C110, C110" end, op " C120, C120" end, op " C130, C130" end)
#define EACH_BY(op, by) FOUR(op " C100, C100, S" by "0", op " C110, C110, S" by "1", op " C120, C120, S" by "2", op " C130, C130, S" by "3")
#define EACH_PACK FOUR("vi2uc.q S300, C100", "vi2uc.q S301, C110", "vi2uc.q S302, C120", "vi2uc.q S303, C130")
#define EACH_UNPACK FOUR("vuc2ifs.s C100, S300", "vuc2ifs.s C110, S301", "vuc2ifs.s C120, S302", "vuc2ifs.s C130, S303") EACH("vi2f.q", ", 23")
ALWAYS void finish_four(int textured)
{
    __asm__ volatile("vmax.q R103, R103, C530[y,y,y,y]\n\tvscl.q C210, C210, S520\n\tvscl.q R103, R103, S522\n\tvadd.q C210, C210, C520[y,y,y,y]\n\t" EACH_BY("vscl.t", "21"));
    if (!textured) {
        __asm__ volatile("vmov.q C220, C530[z,z,z,z]\n\tvsub.q C220, C220, C210\n\tvscl.t C200, C330, S220\n\tvscl.t C210, C330, S221\n\tvscl.t C230, C330, S222\n\t"
                         "vscl.t C220, C330, S223\n\tvadd.t C100, C100, C200\n\tvadd.t C110, C110, C210\n\tvadd.t C120, C120, C230\n\tvadd.t C130, C130, C220");
    }
    __asm__ volatile(EACH("vf2iz.q", ", 0") EACH("vi2f.q", ", 0") "vadd.q R103, R103, C520[w,w,w,w]\n\tvscl.q C220, R103, S513\n\tvscl.q R103, R103, S530\n\t"
                     "vmax.q C220, C220, C510[z,z,z,z]\n\t" EACH_BY("vscl.t", "22") EACH("vf2iz.q", ", 16") EACH_PACK);
}

/* the places of M000 for the vertices; with perspective: (x, y, 1) * w. Uses C200 */
ALWAYS void places(int space)
{
    if (space) {
        __asm__ volatile("vrcp.q C200, R003\n\t" FOUR("vadd.p C000, C000, C710", "vadd.p C010, C010, C710", "vadd.p C020, C020, C710", "vadd.p C030, C030, C710")
                         FOUR("vscl.p C000, C000, S200", "vscl.p C010, C010, S201", "vscl.p C020, C020, S202", "vscl.p C030, C030, S203") "vmov.q R002, C200");
    } else {
        __asm__ volatile(FOUR("vmul.t C000, C000, C700", "vmul.t C010, C010, C700", "vmul.t C020, C020, C700", "vmul.t C030, C030, C700")
                         FOUR("vadd.t C000, C000, C710", "vadd.t C010, C010, C710", "vadd.t C020, C020, C710", "vadd.t C030, C030, C710"));
    }
}
#define STORE_PLACE(x, y, z, o) __asm__ volatile("sv.s " x ", 12(%0)\n\tsv.s " y ", 16(%0)\n\tsv.s " z ", 20(%0)" : : "r"(o) : "memory")
#define STORE_FRONT(u, v, c, o) __asm__ volatile("sv.s " u ", 0(%0)\n\tsv.s " v ", 4(%0)\n\tsv.s " c ", 8(%0)" : : "r"(o) : "memory")

/* A corner of a face that crosses the edges of the view. */
typedef struct { Vu0Vec clip, view, color, uv; u32 out, unused[3]; } Corner; /* out: see SIDES */
#define CUT_CORNERS (4 + 5) /* each of the five sides adds one at most */
#define FAN_CORNERS (CUT_CORNERS + 3) /* in groups of four */
/* The sides that a corner is beyond: bit 0 = z < -|w|, 7 and 15 = x to the left and right, 23 and 31 = y; the four are the clip space's numbers */
#define SIDES(x, y, z, w) "vabs.s S303, " w "\n\tvadd.s S300, " x ", S303\n\tvsub.s S301, S303, " x "\n\tvadd.s S302, " y ", S303\n\tvsub.s S303, S303, " y "\n\t" \
                                  "vabs.s S311, " w "\n\tvadd.s S311, " z ", S311\n\tvi2c.q S310, C300\n\t"
ALWAYS u32 sides_of(void) /* after SIDES */
{
    u32 around, near;

    __asm__ volatile("mfv %0, S310\n\tmfv %1, S311" : "=r"(around), "=r"(near));
    return (around & 0x80808080) | near >> 31;
}

/* The part of a face inside of the view, as opMdWriteClipped does it, but without a packet: a fan of the returned number of corners, on the screen.
 * scratch->clip and scratch->vertices hold the vertices in clip space and before the transform by modelMatrix. Uses M000 to M200. */
static int cut(const ModelRenderScratch *scratch, const OpMdFace *face, int form, GfxCorner *to)
{
    static const struct { s8 axis, side; u8 bit; } cuts[] = { { 2, -1, 0 }, { 0, -1, 7 }, { 0, 1, 15 }, { 1, -1, 23 }, { 1, 1, 31 } };
    const s32 *scroll = scratch->state.shading.uvScroll;
    const Vu0Vec *table = (form & MD_ENV) == MD_ENV ? *(const Vu0Vec *const *)((const u8 *)scratch + MD_ENV_TABLE) : 0;
    Corner corner[4 + 5 * 2] __attribute__((aligned(16))); /* a side cuts two edges */
    const Corner *polygon[2][CUT_CORNERS + 1];
    int n = form & MD_QUAD ? 4 : 3, used = n, now = 0, i, k;
    u32 sides = 0;

    __asm__ volatile("mtv %0, S400\n\tmtv %1, S401\n\tvi2f.p C400, C400, 0\n\tvfim.s S410, 255.0" : : "r"(scroll[0]), "r"(scroll[1]));
    for (k = 0; k < n; k++) {
        /* a quad is a strip: its corners go around in the order 0, 1, 3, 2 */
        const int from = n == 4 && k >= 2 ? 5 - k : k;
        Corner *c = &corner[k];

        polygon[0][k] = c;
        __asm__ volatile("lv.q C000, 0(%1)\n\tlv.q C010, 0(%2)\n\tsv.q C000, 0(%0)\n\tsv.q C010, 16(%0)\n\t" SIDES("S000", "S001", "S002", "S003")
                         : : "r"(c), "r"((const Vu0Vec *)scratch->clip + face->v[from]), "r"((const Vu0Vec *)scratch->vertices + face->v[from]) : "memory");
        if (form & MD_PRIM_COLOR) {
            __asm__ volatile("ulv.q C020, 0(%0)" : : "r"(&scratch->adTag));
        } else {
            __asm__ volatile("mtv %0, S020\n\tvuc2ifs.s C020, S020\n\tvi2f.q C020, C020, 23" : : "r"(form & MD_FLAT ? 0x80808080U : face->color[from]));
        }
        c->out = sides_of() | (c->clip.f[3] < 0) << 8;
        sides |= c->out;
        __asm__ volatile("vmul.q C020, C020, C600\n\tvadd.q C020, C020, C610\n\tvmin.q C020, C020, C410[x,x,x,x]\n\t"
                         "vmax.q C020, C020, C020[0,0,0,1]\n\tsv.q C020, 32(%0)" : : "r"(c) : "memory");
        if (table) {
            const Vu0Vec *uv = &table[face->n[from == 3 ? 2 : from]]; /* the original gives the fourth corner of a quad the coordinates of the third */

            __asm__ volatile("ulv.q C030, 0(%1)\n\tvi2f.p C030, C030, 0\n\tvadd.p C030, C030, C400\n\tvzero.p C032\n\tsv.q C030, 48(%0)" : : "r"(c), "r"(uv) : "memory");
        } else if (form & MD_TEX) {
            __asm__ volatile("mtv %1, S030\n\tvzero.p C032\n\tvus2i.s C030, S030\n\tvi2f.p C030, C030, 15\n\tvadd.p C030, C030, C400\n\tsv.q C030, 48(%0)"
                             : : "r"(c), "r"(face->uv[from]) : "memory");
        } else {
            __asm__ volatile("vzero.q C030\n\tsv.q C030, 48(%0)" : : "r"(c) : "memory");
        }
    }
    sides = sides >> 8 & 1 ? 0x80808081 : sides; /* a side that all corners are within cuts nothing, if none is behind the eye */
    for (k = 0; k < 5 && n > 0; k++) {
        const int axis = cuts[k].axis;
        const float side = cuts[k].side;
        const Corner **out = polygon[now ^ 1], *const *in = polygon[now];
        int m = 0;

        const int bit = cuts[k].bit;

        if (!(sides >> bit & 1)) {
            continue;
        }
        for (i = 0; i < n; i++) {
            const Corner *a = in[i], *b = in[i + 1 < n ? i + 1 : 0];
            const int aOut = a->out >> bit & 1, bOut = b->out >> bit & 1;

            if (!aOut) {
                out[m++] = a;
            }
            if (aOut != bOut) {
                /* S200 = |da / (db - da)|, da = x - side * w of a, db that of b */
                __asm__ volatile("lv.s S200, 0(%0)\n\tlv.s S201, 12(%1)\n\tlv.s S210, 0(%2)\n\tlv.s S211, 12(%3)\n\tmtv %4, S220\n\tvscl.p R201, R201, S220\n\tvsub.p R200, R200, R201\n\t"
                                 "vsub.s S210, S210, S200\n\tvdiv.s S200, S200, S210\n\tvabs.s S200, S200\n\tvcst.s S210, VFPU_HUGE\n\tvmin.s S200, S200, S210"
                                 : : "r"(&a->clip.f[axis]), "r"(a), "r"(&b->clip.f[axis]), "r"(b), "r"(side) : "memory");
                __asm__ volatile("lv.q C000, 0(%1)\n\tlv.q C010, 16(%1)\n\tlv.q C020, 32(%1)\n\tlv.q C030, 48(%1)\n\t"
                                 "lv.q C100, 0(%2)\n\tlv.q C110, 16(%2)\n\tlv.q C120, 32(%2)\n\tlv.q C130, 48(%2)\n\t"
                                 "vsub.q C100, C100, C000\n\tvsub.q C110, C110, C010\n\tvsub.q C120, C120, C020\n\tvsub.q C130, C130, C030\n\t"
                                 "vmscl.q M100, M100, S200\n\t"
                                 "vadd.q C100, C100, C000\n\tvadd.q C110, C110, C010\n\tvadd.q C120, C120, C020\n\tvadd.q C130, C130, C030\n\t"
                                 "sv.q C100, 0(%0)\n\tsv.q C110, 16(%0)\n\tsv.q C120, 32(%0)\n\tsv.q C130, 48(%0)\n\t" SIDES("S100", "S101", "S102", "S103")
                                 : : "r"(&corner[used]), "r"(a), "r"(b) : "memory");
                corner[used].out = sides_of();
                out[m++] = &corner[used++];
            }
        }
        n = m;
        now ^= 1;
    }
    __asm__ volatile("ulv.q C000, 0(%0)\n\tulv.q C010, 16(%0)\n\tulv.q C020, 32(%0)\n\tulv.q C030, 48(%0)" : : "r"(&scratch->modelMatrix));
    for (k = 0; k < n; k++, to++) {
        __asm__ volatile("lv.q C100, 16(%1)\n\tvtfm4.q C110, E000, C100\n\tlv.q C120, 32(%1)\n\tvrcp.s S130, S113\n\tvf2iz.q C120, C120, 23\n\tlv.q C200, 48(%1)\n\t"
                         "vscl.t C110, C110, S130\n\tvi2uc.q S202, C120\n\tvmov.s S113, S130\n\tsv.q C200, 16(%0)\n\tsv.q C110, 0(%0)"
                         : : "r"(to), "r"(polygon[now][k]) : "memory");
    }
    return n;
}

/* the fan as triangles at f->out. There is room for whole groups of four corners. */
static void fan(GfxFaces *f, const GfxCorner *corner, int n, int space, int smooth)
{
    struct { GfxVertex v; float unused[2]; } v[FAN_CORNERS] __attribute__((aligned(16)));
    GfxVertex *o = f->out;
    int k;

    for (k = 0; k < n; k += 4) {
        const GfxCorner *c = &corner[k];

        __asm__ volatile("lv.q C000, 0(%0)\n\tlv.q C010, 32(%0)\n\tlv.q C020, 64(%0)\n\tlv.q C030, 96(%0)" : : "r"(c) : "memory");
        places(space);
        __asm__ volatile("lv.s S300, 24(%0)\n\tlv.s S301, 56(%0)\n\tlv.s S302, 88(%0)\n\tlv.s S303, 120(%0)\n\t" EACH_UNPACK "vzero.q C210" : : "r"(c) : "memory");
        finish_four(0);
        __asm__ volatile("lv.q C100, 16(%1)\n\tlv.q C110, 48(%1)\n\tlv.q C120, 80(%1)\n\tlv.q C130, 112(%1)\n\t"
                         FOUR("vmul.p C100, C100, C500", "vmul.p C110, C110, C500", "vmul.p C120, C120, C500", "vmul.p C130, C130, C500")
                         FOUR("vadd.p C100, C100, C502", "vadd.p C110, C110, C502", "vadd.p C120, C120, C502", "vadd.p C130, C130, C502") "vmov.q R103, R000\n\t"
                         "sv.q C100, 0(%0)\n\tsv.s S300, 8(%0)\n\tsv.s S001, 16(%0)\n\tsv.s S002, 20(%0)\n\tsv.q C110, 32(%0)\n\tsv.s S301, 40(%0)\n\tsv.s S011, 48(%0)\n\tsv.s S012, 52(%0)\n\t"
                         "sv.q C120, 64(%0)\n\tsv.s S302, 72(%0)\n\tsv.s S021, 80(%0)\n\tsv.s S022, 84(%0)\n\tsv.q C130, 96(%0)\n\tsv.s S303, 104(%0)\n\tsv.s S031, 112(%0)\n\tsv.s S032, 116(%0)"
                         : : "r"(&v[k]), "r"(c) : "memory");
    }
    __asm__ volatile("lv.q C000, 0(%0)\n\tlv.q C010, 16(%0)" : : "r"(v) : "memory");
    for (k = 2; k < n; k++, o += 3) {
        __asm__ volatile("lv.q C020, 0(%1)\n\tlv.q C030, 16(%1)\n\tlv.q C100, 32(%1)\n\tlv.q C110, 48(%1)\n\tusv.q C000, 0(%0)\n\tsv.s S010, 16(%0)\n\tsv.s S011, 20(%0)\n\t"
                         "usv.q C020, 24(%0)\n\tsv.s S030, 40(%0)\n\tsv.s S031, 44(%0)\n\tusv.q C100, 48(%0)\n\tsv.s S110, 64(%0)\n\tsv.s S111, 68(%0)" : : "r"(o), "r"(&v[k - 1]) : "memory");
        if (!smooth) {
            o[0].c = o[1].c = o[2].c;
        }
    }
    f->out = o;
}

/* room for faces at f->out, the first one of this color; the place on the screen for all */
static int begin(GfxFaces *f, u64 tag, u32 color, int space, int form, const ModelRenderScratch *scratch, float *place)
{
    if (!gfx_faces_begin(f, tag, color, space)) {
        return 0;
    }
    if (space) {
        place[4] = -f->at[0], place[5] = -f->at[1];
    } else {
        place[0] = SCALE_X, place[1] = SCALE_Y, place[2] = gfx_depth_unit;
        place[4] = SCALE_X / 2 - f->at[0] * SCALE_X, place[5] = SCALE_Y / 2 - f->at[1] * SCALE_Y;
        place[6] = (form & MD_ENV) == MD_ENV ? 4 : 0;
    }
    constants(scratch, place);
    finish_constants(f, scratch->state.shading.uvScroll);
    return 1;
}

/* The faces of every form, also those that cross the edges of the view */
static const u8 *draw(const u8 *record, s32 count, ModelRenderScratch *scratch, const u8 *vtx, const Vu0Vec *rows, const int form, const int clipped, int perspective)
{
    const int corners = form & MD_QUAD ? 4 : 3, textured = form & MD_TEX, colored = !(form & (MD_FLAT | MD_PRIM_COLOR)), lit = (form & MD_LIT) == MD_LIT;
    const Vu0Vec *table = (form & MD_ENV) == MD_ENV ? *(const Vu0Vec *const *)((const u8 *)scratch + MD_ENV_TABLE) : 0;
    u64 tag = scratch->primitiveTag.control;
    int cull = scratch->state.request.flags & MODEL_REQ_CULL_BACK, smooth = tag >> 50 & 1, open = 0, space = 0, nothing = 0, drawn = 0, known = 0, k;
    float place[8] __attribute__((aligned(16)));
    u32 lastColor = 0, lastResult = 0, single = 0x80808080;
    GfxFaces f;

    __builtin_memset(place, 0, sizeof place);
    f.textured = 0;
    if (form & MD_PRIM_COLOR) {
        const float *c = (const float *)&scratch->adTag;

        single = (u32)c[0] | (u32)c[1] << 8 | (u32)c[2] << 16 | (u32)c[3] << 24;
    }
    constants(scratch, place);
    for (; count > 0; count--) {
        OpMdFace face;
        const Vu0Vec *p[4];
        GfxVertex *o;

        record = opMdReadFace(record, form, &face);
        for (k = 0; k < corners; k++) {
            p[k] = (const Vu0Vec *)(vtx + face.v[k] * (form & MD_WIDE_VERTEX ? 0x20 : 0x10));
        }
        if (cull) {
            float side = ((p[0]->f[0] - p[1]->f[0]) * (p[2]->f[1] - p[1]->f[1]) - (p[2]->f[0] - p[1]->f[0]) * (p[0]->f[1] - p[1]->f[1])) * 16.0f;

            if (form & MD_CLOCKWISE ? side < 1.0f : side > -1.0f) {
                continue;
            }
        }
        if (clipped && same_side((const Vu0Vec *)scratch->clip, face.v, corners)) {
            continue;
        }
        load(p, corners);
        box(corners);
        if (clipped) {
            if (crosses() && !fits(corners)) {
                GfxCorner corner[FAN_CORNERS] __attribute__((aligned(16)));
                int n = cut(scratch, &face, form, corner);

                drawn += n;
                if (n < 3 || nothing) {
                    continue;
                }
                if (textured && perspective && !space) {
                    float lo = corner[0].q, hi = lo;

                    for (k = 1; k < n; k++) {
                        lo = corner[k].q < lo ? corner[k].q : lo, hi = corner[k].q > hi ? corner[k].q : hi;
                    }
                    if (lo > 0 && hi > lo * 1.02f) {
                        space = 1;
                        if (open) {
                            gfx_faces_end(&f);
                            open = 0;
                        }
                    }
                }
                if (!open || f.out + (n - 2) * 3 > f.end + 6) {
                    if (open) {
                        gfx_faces_end(&f);
                    }
                    open = begin(&f, tag, corner[2].c, space, form, scratch, place);
                    known = 0;
                    if (!open) {
                        nothing = 1;
                        continue;
                    }
                }
                fan(&f, corner, n, space, smooth);
                continue;
            }
        } else if (outside()) {
            continue;
        }
        drawn += clipped ? corners : 1;
        if (nothing) {
            continue;
        }
        if (textured && perspective && !space) {
            float lo = p[0]->f[3], hi = lo;

            for (k = 1; k < corners; k++) {
                float q = p[k]->f[3];

                lo = q < lo ? q : lo, hi = q > hi ? q : hi;
            }
            if (lo > 0 && hi > lo * 1.02f) {
                space = 1;
                if (open) {
                    gfx_faces_end(&f);
                    open = 0;
                }
            }
        }
        if (!open || f.out > f.end) {
            if (open) {
                gfx_faces_end(&f);
            }
            open = begin(&f, tag, color_of(colored ? face.color[2] : single, lit ? &rows[face.n[2]] : 0, form & MD_FOG ? &rows[face.v[2]].f[2] : 0), space, form, scratch, place);
            known = 0;
            if (!open) {
                nothing = 1;
                continue;
            }
            load(p, corners);
        }
        o = f.out;
        places(space);
        STORE_PLACE("S000", "S001", "S002", o);
        STORE_PLACE("S010", "S011", "S012", o + 1);
        STORE_PLACE("S020", "S021", "S022", o + 2);
        if (corners == 4) {
            STORE_PLACE("S010", "S011", "S012", o + 3);
            STORE_PLACE("S020", "S021", "S022", o + 4);
            STORE_PLACE("S030", "S031", "S032", o + 5);
        }
        for (k = 0; k < corners; k++) {
            GfxVertex *to = o + (k == 3 ? 5 : k);
            const int from = smooth || k == 3 ? k : 2;
            const u32 word = colored ? face.color[from] : single;

            if (lit || form & (MD_FOG | MD_WIDE_VERTEX) || word != lastColor || !known) {
                color_part(word, lit ? &rows[face.n[from]] : 0, form & MD_FOG ? &rows[face.v[from]].f[2] : 0);
                if (form & MD_FOG) {
                    __asm__ volatile("lv.s S130, 12(%0)\n\tvf2iz.s S130, S130, 0\n\tvi2f.s S130, S130, 0" : : "r"(&rows[face.v[k]]) : "memory"); /* 0 to 255, see op_fog_param_set */
                } else if (form & MD_WIDE_VERTEX) {
                    __asm__ volatile("mtv %0, S130\n\tvi2f.s S130, S130, 0" : : "r"(p[k][1].i[3] >> 4 & 255));
                } else {
                    __asm__ volatile("vzero.s S130");
                }
                if (textured) {
                    __asm__ volatile(FINISH("") "\n\tsv.s S120, 0(%0)" : : "r"(&to->c) : "memory");
                } else {
                    __asm__ volatile(FINISH(FOG_COLOR) "\n\tsv.s S120, 0(%0)" : : "r"(&to->c) : "memory");
                }
                lastColor = word, lastResult = to->c, known = 1;
            } else {
                to->c = lastResult;
            }
            if (table) {
                __asm__ volatile("lv.q C130, 0(%0)\n\tvi2f.p C130, C130, 0" : : "r"(&table[face.n[k == 3 ? 2 : k]]) : "memory");
            } else if (textured) {
                __asm__ volatile("mtv %0, S130\n\tvs2i.p C130, C130\n\tvi2f.p C130, C130, 16" : : "r"(face.uv[k]));
            }
            if (textured) {
                __asm__ volatile("vadd.p C130, C130, C510\n\tvmul.p C130, C130, C500\n\tvadd.p C130, C130, C502\n\tsv.s S130, 0(%0)\n\tsv.s S131, 4(%0)" : : "r"(to) : "memory");
            } else {
                to->u = to->v = 0;
            }
        }
        if (corners == 4) {
            for (k = 1; k < 3; k++) {
                o[k + 2].u = o[k].u, o[k + 2].v = o[k].v, o[k + 2].c = o[k].c;
            }
            if (!smooth) {
                o[3].c = o[4].c = o[5].c;
            }
            f.out = o + 6;
        } else {
            f.out = o + 3;
        }
    }
    if (open) {
        gfx_faces_end(&f);
    }
    *opMdDrawnCount(scratch, form) += drawn;
    return record;
}

/* ---------------------------------------------------------------- faces that are seen */

/* Where a record has what, by the form (MD_QUAD | MD_TEX | MD_NORMAL): its size, the vertices' numbers, the places in the texture, the normals' numbers */
typedef struct { u8 size, v, uv, n; } Record;
static const Record records[8] = {
    { sizeof(OmdG3), 12 }, { sizeof(OmdG4), 16 }, { sizeof(OmdGT3), 12, 20 }, { sizeof(OmdGT4), 16, 24 },
    { sizeof(OmdG3L), 12, 0, 20 }, { sizeof(OmdG4L), 16, 0, 24 }, { sizeof(OmdGT3L), 12, 20, 32 }, { sizeof(OmdGT4L), 16, 24, 40 } };

static int record_size(int form)
{
    return form & MD_FLAT ? sizeof(OmdFlatTriangle) : (form & (MD_FACE20 | MD_QUAD | MD_TEX | MD_NORMAL)) == MD_FACE20 ? sizeof(OmdTriangle20) : records[form & 7].size;
}

#define FACES 64 /* so many are looked at at once */
#define FORMS (MD_QUAD | MD_TEX | MD_LIT | MD_FOG) /* of the faces that these functions know; all have a color for each corner */

/* The faces from *at to end that turn their front to the view and are not outside of it: as opMdBackFace and opMdOutside. Stops at the end or when list
 * is full, *at is the next face then. deep: at the first one whose corners' distances differ by more than 2 % its number in the list is written there,
 * if it is not 0. After limits(). Uses M000 to C320, S703, S713 and S723. */
static int seen_faces(const u8 **list, const u8 **at, const u8 *end, const ModelRenderScratch *scratch, const Vu0Vec *vtx, int form, int *deep)
{
    const Record *r = &records[form & 7];
    const int last = r->v + (form & MD_QUAD ? 6 : 4), size = r->size, cull = (scratch->state.request.flags & MODEL_REQ_CULL_BACK) != 0;
    const u8 *record = *at;
    int n = 0, watch = deep != 0;

    __asm__ volatile("mtv %0, S703\n\tmtv %1, S713\n\tmtv %2, S723" : : "r"(cull ? -16.0f : 0.0f), "r"(cull ? -1.0f : 0.0f), "r"(1.02f));
    for (; record != end && n < FACES; record += size) {
        const u16 *v = (const u16 *)(record + r->v);
        s32 no;

        __asm__ volatile("lv.q C000, 0(%1)\n\tlv.q C010, 0(%2)\n\tlv.q C020, 0(%3)\n\tlv.q C030, 0(%4)\n\tvsub.p C100, C000, C010\n\tvsub.p C110, C020, C010\n\t"
                         "vmin.q C200, C000, C010\n\tvmax.q C210, C000, C010\n\tvmin.q C220, C020, C030\n\tvmax.q C230, C020, C030\n\tvdet.p S120, C100, C110\n\t"
                         "vmin.q C200, C200, C220\n\tvmax.q C210, C210, C230\n\tvsub.t C300, C210, C420\n\tvsub.t C310, C430, C210\n\tvmul.s S120, S120, S703\n\t"
                         "vsub.t C320, C200, C620\n\tvsub.t C220, C630, C200\n\tvmin.t C300, C300, C310\n\tvadd.s S120, S120, S713\n\tvmin.t C320, C320, C220\n\t"
                         "vmin.t C300, C300, C320\n\tvmin.s S301, S301, S302\n\tvmin.s S300, S300, S120\n\tvmin.s S300, S300, S301\n\tmfv %0, S300"
                         : "=r"(no) : "r"(vtx + v[0]), "r"(vtx + v[1]), "r"(vtx + v[2]), "r"(vtx + *(const u16 *)(record + last)) : "memory");
        if (no < 0) {
            continue;
        }
        if (watch) {
            s32 more;

            __asm__ volatile("vmul.s S300, S203, S723\n\tvsub.s S300, S213, S300\n\tvmin.s S300, S300, S203\n\tmfv %0, S300" : "=r"(more));
            if (more > 0) {
                watch = 0;
                *deep = n;
            }
        }
        list[n++] = record;
    }
    *at = record;
    return n;
}

/* The view's own edges for inner_faces: C420 lowest, C430 highest. S723: how far beyond them the GE can cut faces itself */
static void inner_limits(void)
{
    const Vu0Vec *bounds = &vu0_regs.vf[27];
    const float inner = __builtin_fabsf(bounds[1].f[3]), depth = __builtin_fabsf(bounds[0].f[3]);
    const float half[4] __attribute__((aligned(16))) = { inner, inner, depth, 0 };

    __asm__ volatile("lv.q C100, 0(%0)\n\tlv.q C110, 0(%1)\n\tvsub.t C420, C100, C110\n\tvadd.t C430, C100, C110\n\tmtv %3, S723"
                     : : "r"(bounds), "r"(half), "m"(half), "r"(__builtin_fabsf(bounds[2].f[3]) - inner) : "memory");
}

/* As seen_faces for faces that may cross the edges of the view: it stops at the first one that the GE cannot cut itself, *crossing is that one then. After
 * constants() and inner_limits(). Uses M000 to C310, S703 and S713. */
static int inner_faces(const u8 **list, const u8 **at, const u8 *end, const ModelRenderScratch *scratch, const Vu0Vec *vtx, int form, int *deep, const u8 **crossing)
{
    const Record *r = &records[form & 7];
    const int corners = form & MD_QUAD ? 4 : 3, last = r->v + corners * 2 - 2, size = r->size, cull = (scratch->state.request.flags & MODEL_REQ_CULL_BACK) != 0;
    const u8 *record = *at;
    int n = 0, watch = deep != 0;

    *crossing = 0;
    __asm__ volatile("mtv %0, S703\n\tmtv %1, S713" : : "r"(cull ? -16.0f : 0.0f), "r"(cull ? -1.0f : 0.0f));
    for (; record != end && n < FACES; record += size) {
        const u16 *v = (const u16 *)(record + r->v);
        s32 back, out;

        __asm__ volatile("lv.q C000, 0(%2)\n\tlv.q C010, 0(%3)\n\tlv.q C020, 0(%4)\n\tlv.q C030, 0(%5)\n\tvsub.p C100, C000, C010\n\tvsub.p C110, C020, C010\n\t"
                         "vmin.q C200, C000, C010\n\tvmax.q C210, C000, C010\n\tvmin.q C220, C020, C030\n\tvmax.q C230, C020, C030\n\tvdet.p S120, C100, C110\n\t"
                         "vmin.q C200, C200, C220\n\tvmax.q C210, C210, C230\n\tvsub.t C300, C200, C420\n\tvsub.t C310, C430, C210\n\tvmul.s S120, S120, S703\n\t"
                         "vmin.t C300, C300, C310\n\tvadd.s S120, S120, S713\n\tvmin.s S300, S300, S301\n\tvmin.s S300, S300, S302\n\tmfv %0, S120\n\tmfv %1, S300"
                         : "=&r"(back), "=r"(out) : "r"(vtx + v[0]), "r"(vtx + v[1]), "r"(vtx + v[2]), "r"(vtx + *(const u16 *)(record + last)) : "memory");
        if (back < 0) {
            continue;
        }
        if (out < 0) {
            s32 fits, beyond;

            /* C200 and C210: the lowest and the highest; S203: the lowest 1 / w. C320 stays for same_side */
            __asm__ volatile("vsub.t C300, C200, C420\n\tvsub.t C220, C210, C420\n\tvsub.t C230, C430, C200\n\tvmin.p C300, C300, C310\n\tvmin.s S302, S302, S312\n\t"
                             "vmin.t C220, C220, C230\n\tvmin.s S300, S300, S301\n\tvmin.s S302, S302, S203\n\tvmin.s S220, S220, S221\n\tvadd.s S300, S300, S723\n\t"
                             "vmin.s S220, S220, S222\n\tvmin.s S300, S300, S302\n\tmfv %1, S220\n\tmfv %0, S300" : "=&r"(fits), "=r"(beyond));
            if (fits > 0) {
                if (beyond < 0) {
                    continue;
                }
            } else {
                if (same_side((const Vu0Vec *)scratch->clip, v, corners)) {
                    continue;
                }
                *crossing = record;
                record += size;
                break;
            }
        }
        if (watch) {
            s32 more;

            __asm__ volatile("mtv %1, S300\n\tvmul.s S300, S203, S300\n\tvsub.s S300, S213, S300\n\tvmin.s S300, S300, S203\n\tmfv %0, S300" : "=r"(more) : "r"(1.02f));
            if (more > 0) {
                watch = 0;
                *deep = n;
            }
        }
        list[n++] = record;
    }
    *at = record;
    return n;
}

/* ---------------------------------------------------------------- faces for the GE */

/* What draw_NNN need besides C500 to C530, C600, C610, C700 and C710: C400 and C410: the texture's scale and what is added to it, the scroll too, both
 * for two corners. After constants(), whose numbers for the edges of the view are not needed. */
static void texture_constants(const GfxFaces *f, const s32 *scroll)
{
    const float u = f->uv[0], v = f->uv[1];
    const float c[8] __attribute__((aligned(16))) = { u, v, u, v, scroll[0] * u + f->uv[2], scroll[1] * v + f->uv[3], scroll[0] * u + f->uv[2], scroll[1] * v + f->uv[3] };

    __asm__ volatile("lv.q C400, 0(%0)\n\tlv.q C410, 16(%0)" : : "r"(c), "m"(c));
}

/* The four corners' colors in C300, before the renderer's part; alpha is at least 1. color: as in the record; row: the fog's or the lights' */
ALWAYS void colors_of(const void *color, const Vu0Vec *const *row, const int form)
{
    __asm__ volatile("ulv.q C300, 0(%0)\n\t" EACH_UNPACK : : "r"(color) : "memory");
    if ((form & MD_LIT) == MD_LIT) {
        __asm__ volatile("lv.q C200, 0(%0)\n\tlv.q C210, 0(%1)\n\tlv.q C220, 0(%2)\n\tlv.q C230, 0(%3)\n\t"
                         FOUR("vmul.t C100, C100, C200", "vmul.t C110, C110, C210", "vmul.t C120, C120, C220", "vmul.t C130, C130, C230")
                         : : "r"(row[0]), "r"(row[1]), "r"(row[2]), "r"(row[3]) : "memory");
    }
    __asm__ volatile(EACH("vmul.q", ", C600"));
    if (form & MD_FOG) {
        __asm__ volatile("lv.s S200, 8(%0)\n\tlv.s S201, 8(%1)\n\tlv.s S202, 8(%2)\n\tlv.s S203, 8(%3)\n\t" EACH_BY("vscl.q", "20")
                         : : "r"(row[0]), "r"(row[1]), "r"(row[2]), "r"(row[3]) : "memory");
    }
    __asm__ volatile(EACH("vadd.q", ", C610") "vmax.q R103, R103, R103[1,1,1,1]\n\t" EACH("vf2iz.q", ", 23") EACH_PACK);
}

/* n faces of the list to o. They have room there; whole lines of the cache up to limit are not read before they are written. */
ALWAYS u8 *faces(u8 *o, const u8 *limit, const u8 *const *list, int n, const Vu0Vec *vtx, const Vu0Vec *rows, const int form, const int space)
{
    const int quad = form & MD_QUAD, corners = quad ? 4 : 3, varies = (form & MD_FOG) || (form & MD_LIT) == MD_LIT;
    const int v = quad ? 16 : 12, uv = quad ? 24 : 20, normals = form & MD_TEX ? (quad ? 40 : 32) : uv;
    u8 *line = (u8 *)(((uptr)o + 63) & ~(uptr)63);
    u32 last[4] = { 0, 0, 0, 0 };
    int known = 0;

    for (; n > 0; n--) {
        const u8 *record = *list++;
        const u16 *at = (const u16 *)(record + v);
        const u32 *color = (const u32 *)record;

        for (; line < o + (quad ? 144 : 72) && line + 64 <= limit; line += 64) {
            __asm__ volatile("cache 0x18, 0(%0)" : : "r"(line) : "memory");
        }
        __asm__ volatile("lv.q C000, 0(%0)\n\tlv.q C010, 0(%1)\n\tlv.q C020, 0(%2)\n\tlv.q C030, 0(%3)" : : "r"(vtx + at[0]), "r"(vtx + at[1]), "r"(vtx + at[2]), "r"(vtx + at[corners - 1]) : "memory");
        places(space);
        if (varies) {
            const u16 *from = form & MD_FOG ? at : (const u16 *)(record + normals);
            const Vu0Vec *row[4] = { rows + from[0], rows + from[1], rows + from[2], rows + from[corners - 1] };

            colors_of(color, row, form);
            __asm__ volatile(EACH_UNPACK);
            if (form & MD_FOG) {
                __asm__ volatile("lv.s S210, 12(%0)\n\tlv.s S211, 12(%1)\n\tlv.s S212, 12(%2)\n\tlv.s S213, 12(%3)\n\tvf2iz.q C210, C210, 0\n\tvi2f.q C210, C210, 0" /* 0 to 255, see op_fog_param_set */
                                 : : "r"(row[0]), "r"(row[1]), "r"(row[2]), "r"(row[3]) : "memory");
            } else {
                __asm__ volatile("vzero.q C210");
            }
            finish_four(form & MD_TEX);
        } else if (!known || color[0] != last[0] || color[1] != last[1] || color[2] != last[2] || (quad && color[3] != last[3])) {
            known = 1;
            last[0] = color[0], last[1] = color[1], last[2] = color[2], last[3] = color[3];
            colors_of(color, 0, form);
            __asm__ volatile(EACH_UNPACK "vzero.q C210");
            finish_four(form & MD_TEX);
        }
        /* M100: u, v, color and x of each corner */
        if (form & MD_TEX) {
            __asm__ volatile("ulv.q C220, 0(%0)\n\tvs2i.p C200, C220\n\tvs2i.p C210, C222\n\tvi2f.q C200, C200, 16\n\tvi2f.q C210, C210, 16\n\tvmul.q C200, C200, C400\n\tvmul.q C210, C210, C400\n\t"
                             "vadd.q C200, C200, C410\n\tvadd.q C210, C210, C410\n\tvmov.q R102, C300\n\tvmov.q R103, R000\n\tvmov.p C100, C200\n\tvmov.p C110, C202\n\tvmov.p C120, C210\n\tvmov.p C130, C212"
                             : : "r"(record + uv) : "memory");
        } else {
            __asm__ volatile("vmzero.q M100\n\tvmov.q R102, C300\n\tvmov.q R103, R000");
        }
        __asm__ volatile("usv.q C100, 0(%0)\n\tsv.s S001, 16(%0)\n\tsv.s S002, 20(%0)\n\tusv.q C110, 24(%0)\n\tsv.s S011, 40(%0)\n\tsv.s S012, 44(%0)\n\t"
                         "usv.q C120, 48(%0)\n\tsv.s S021, 64(%0)\n\tsv.s S022, 68(%0)" : : "r"(o) : "memory");
        if (quad) {
            __asm__ volatile("usv.q C110, 72(%0)\n\tsv.s S011, 88(%0)\n\tsv.s S012, 92(%0)\n\tusv.q C120, 96(%0)\n\tsv.s S021, 112(%0)\n\tsv.s S022, 116(%0)\n\t"
                             "usv.q C130, 120(%0)\n\tsv.s S031, 136(%0)\n\tsv.s S032, 140(%0)" : : "r"(o) : "memory");
        }
        o += quad ? 6 * sizeof(GfxVertex) : 3 * sizeof(GfxVertex);
    }
    return o;
}

typedef u8 *Faces(u8 *o, const u8 *limit, const u8 *const *list, int n, const Vu0Vec *vtx, const Vu0Vec *rows, int space);
#define FACES_OF(name, form) \
    static u8 *name(u8 *o, const u8 *limit, const u8 *const *list, int n, const Vu0Vec *vtx, const Vu0Vec *rows, int space) { return faces(o, limit, list, n, vtx, rows, form, space); }
FACES_OF(faces_3, 0) FACES_OF(faces_4, MD_QUAD) FACES_OF(faces_t3, MD_TEX) FACES_OF(faces_t4, MD_TEX | MD_QUAD)
FACES_OF(faces_f3, MD_FOG) FACES_OF(faces_f4, MD_FOG | MD_QUAD) FACES_OF(faces_ft3, MD_FOG | MD_TEX) FACES_OF(faces_ft4, MD_FOG | MD_TEX | MD_QUAD)
FACES_OF(faces_l3, MD_LIT) FACES_OF(faces_l4, MD_LIT | MD_QUAD) FACES_OF(faces_lt3, MD_LIT | MD_TEX) FACES_OF(faces_lt4, MD_LIT | MD_TEX | MD_QUAD)
static Faces *const faces_by[3][4] = { { faces_3, faces_4, faces_t3, faces_t4 }, { faces_f3, faces_f4, faces_ft3, faces_ft4 }, { faces_l3, faces_l4, faces_lt3, faces_lt4 } };

/* All faces of a group whose corners are smooth and have colors of their own. clipped: some may cross the edges of the view */
static void group(const u8 *record, const u8 *end, ModelRenderScratch *scratch, const Vu0Vec *vtx, const Vu0Vec *rows, const int form, int perspective, int clipped)
{
    Faces *const draw = faces_by[form & MD_FOG ? 1 : (form & MD_LIT) == MD_LIT ? 2 : 0][form & 3];
    const int size = (form & MD_QUAD ? 6 : 3) * sizeof(GfxVertex);
    const u64 tag = scratch->primitiveTag.control;
    const u8 *list[FACES];
    float place[8] __attribute__((aligned(16))) = { 0 };
    int open = 0, space = 0, drawn = 0, nothing = 0;
    GfxFaces f;

    f.textured = 0;
    if (clipped) {
        constants(scratch, place); /* for same_side and cut */
        inner_limits();
    } else {
        limits(&vu0_regs.vf[27]);
    }
    while (record != end) {
        const u8 *crossing = 0;
        int deep = FACES, n, i = 0;

        if (clipped) {
            n = inner_faces(list, &record, end, scratch, vtx, form, form & MD_TEX && perspective && !space ? &deep : 0, &crossing);
            drawn += n * (form & MD_QUAD ? 4 : 3);
        } else {
            n = seen_faces(list, &record, end, scratch, vtx, form, form & MD_TEX && perspective && !space && !(SEEN(scratch) & SEEN_FLAT) ? &deep : 0);
            drawn += n;
        }
        while (i < n && !nothing) {
            int more;

            if (i == deep) {
                space = 1;
                if (open) {
                    gfx_faces_end(&f);
                    open = 0;
                }
            }
            if (!open || f.out > f.end) {
                const u8 *first = list[i];
                const u16 *v = (const u16 *)(first + records[form & 7].v), *normals = (const u16 *)(first + records[form & 7].n);

                if (open) {
                    gfx_faces_end(&f);
                }
                constants(scratch, place);
                open = begin(&f, tag, color_of(((const u32 *)first)[2], (form & MD_LIT) == MD_LIT ? &rows[normals[2]] : 0, form & MD_FOG ? &rows[v[2]].f[2] : 0), space, form, scratch, place);
                if (!open) {
                    nothing = 1;
                    break;
                }
                texture_constants(&f, scratch->state.shading.uvScroll);
                if (!clipped) {
                    limits(&vu0_regs.vf[27]);
                }
            }
            more = ((u8 *)f.end - (u8 *)f.out) / size + 1;
            more = more < n - i ? more : n - i;
            more = i < deep && deep - i < more ? deep - i : more;
            f.out = (GfxVertex *)draw((u8 *)f.out, (const u8 *)(f.end + 6), list + i, more, vtx, rows, space);
            i += more;
        }
        if (crossing) {
            GfxCorner corner[FAN_CORNERS] __attribute__((aligned(16)));
            OpMdFace face;
            int k;

            opMdReadFace(crossing, form, &face);
            n = cut(scratch, &face, form, corner);
            inner_limits(); /* cut has used C400 to C430 */
            drawn += n;
            if (n >= 3 && !nothing) {
                if (form & MD_TEX && perspective && !space) {
                    float lo = corner[0].q, hi = lo;

                    for (k = 1; k < n; k++) {
                        lo = corner[k].q < lo ? corner[k].q : lo, hi = corner[k].q > hi ? corner[k].q : hi;
                    }
                    if (lo > 0 && hi > lo * 1.02f) {
                        space = 1;
                        if (open) {
                            gfx_faces_end(&f);
                            open = 0;
                        }
                    }
                }
                if (!open || f.out + (n - 2) * 3 > f.end + 6) {
                    if (open) {
                        gfx_faces_end(&f);
                    }
                    open = begin(&f, tag, corner[2].c, space, form, scratch, place);
                    nothing = !open;
                }
                if (open) {
                    fan(&f, corner, n, space, 1);
                }
            }
            if (open) {
                texture_constants(&f, scratch->state.shading.uvScroll);
            }
        }
    }
    if (open) {
        gfx_faces_end(&f);
    }
    *opMdDrawnCount(scratch, form) += drawn;
}

/* ---------------------------------------------------------------- faces for the ordering table */

/* One face as corners, to o. *last: the record whose colors are in C300 or 0. For M400 see texture_constants: here the scroll alone. S423 and S433 get the
 * lowest and the highest of 1 / w. */
static GfxCorner *corners_of(GfxCorner *o, const u8 *record, const Vu0Vec *vtx, const Vu0Vec *rows, int form, const u8 **last)
{
    const Record *r = &records[form & 7];
    const int end = form & MD_QUAD ? 3 : 2;
    const u16 *at = (const u16 *)(record + r->v);
    const u32 *color = (const u32 *)record, *old = (const u32 *)*last;

    __asm__ volatile("lv.q C000, 0(%0)\n\tlv.q C010, 0(%1)\n\tlv.q C020, 0(%2)\n\tlv.q C030, 0(%3)\n\tvmin.p C200, R003, R023\n\tvmax.p C202, R003, R023\n\t"
                     "vmin.s S200, S200, S201\n\tvmax.s S202, S202, S203\n\tvmin.s S423, S423, S200\n\tvmax.s S433, S433, S202"
                     : : "r"(vtx + at[0]), "r"(vtx + at[1]), "r"(vtx + at[2]), "r"(vtx + at[end]) : "memory");
    if ((form & MD_LIT) == MD_LIT || form & MD_FOG) {
        const u16 *from = form & MD_FOG ? at : (const u16 *)(record + r->n);
        const Vu0Vec *row[4] = { rows + from[0], rows + from[1], rows + from[2], rows + from[end] };

        if (form & MD_FOG) {
            colors_of(color, row, MD_FOG);
            __asm__ volatile("lv.s S310, 12(%0)\n\tlv.s S311, 12(%1)\n\tlv.s S312, 12(%2)\n\tlv.s S313, 12(%3)\n\tvf2iz.q C310, C310, 0" /* 0 to 255, see op_fog_param_set */
                             : : "r"(row[0]), "r"(row[1]), "r"(row[2]), "r"(row[3]) : "memory");
        } else {
            colors_of(color, row, MD_LIT);
            __asm__ volatile("vzero.q C310");
        }
    } else if (old == 0 || color[0] != old[0] || color[1] != old[1] || color[2] != old[2] || (end == 3 && color[3] != old[3])) {
        *last = record;
        colors_of(color, 0, 0);
        __asm__ volatile("vzero.q C310");
    }
    if (form & MD_TEX) {
        __asm__ volatile("ulv.q C220, 0(%0)\n\tvs2i.p C200, C220\n\tvs2i.p C210, C222\n\tvi2f.q C200, C200, 16\n\tvi2f.q C210, C210, 16\n\tvadd.q C200, C200, C410\n\tvadd.q C210, C210, C410\n\t"
                         "vmov.p C100, C200\n\tvmov.p C110, C202\n\tvmov.p C120, C210\n\tvmov.p C130, C212" : : "r"(record + r->uv) : "memory");
    } else {
        __asm__ volatile("vmzero.q M100");
    }
    __asm__ volatile("vmov.q R102, C300\n\tvmov.q R103, C310\n\tsv.q C000, 0(%0)\n\tsv.q C100, 16(%0)\n\tsv.q C010, 32(%0)\n\tsv.q C110, 48(%0)\n\tsv.q C020, 64(%0)\n\tsv.q C120, 80(%0)" : : "r"(o) : "memory");
    if (end == 3) {
        __asm__ volatile("sv.q C030, 96(%0)\n\tsv.q C130, 112(%0)" : : "r"(o) : "memory");
    }
    return o + end + 1;
}

/* C600 to C630, C410, C420, C430 for the two above */
static void corner_constants(const ModelRenderScratch *scratch)
{
    static const float none[8] __attribute__((aligned(16))) = { 0 };

    constants(scratch, none);
    limits(&vu0_regs.vf[27]);
    __asm__ volatile("mtv %0, S410\n\tmtv %1, S411\n\tvi2f.p C410, C410, 0\n\tvmov.p C412, C410\n\tvcst.s S423, VFPU_HUGE\n\tvfim.s S433, -1" : : "r"(scratch->state.shading.uvScroll[0]), "r"(scratch->state.shading.uvScroll[1]));
}

/* The same as whole vertices for the GE, see GFX_LINK: n faces to o, their quadwords for the ordering table to packet. After link_constants. S720: from the sum of the
 * corners' depths to the bucket */
ALWAYS void linked(u8 *o, u32 *packet, const u8 *const *list, int n, const Vu0Vec *vtx, const Vu0Vec *rows, const GfxSettings *settings, void *table, const int form)
{
    const int quad = form & MD_QUAD, corners = quad ? 4 : 3, varies = (form & MD_FOG) || (form & MD_LIT) == MD_LIT, size = quad ? 80 : 64, space = settings->space;
    const int v = quad ? 16 : 12, uv = quad ? 24 : 20, normals = form & MD_TEX ? (quad ? 40 : 32) : uv;
    u8 *line = o;
    u32 last[4] = { 0, 0, 0, 0 }, tag = 0;

    for (; n > 0; n--, o += size, packet += 4) {
        const u8 *record = *list++;
        const u16 *at = (const u16 *)(record + v);
        const u32 *color = (const u32 *)record;
        s32 bucket;

        for (; line < o + size; line += 64) {
            __asm__ volatile("cache 0x18, 0(%0)" : : "r"(line) : "memory");
        }
        __asm__ volatile("lv.q C000, 0(%0)\n\tlv.q C010, 0(%1)\n\tlv.q C020, 0(%2)\n\tlv.q C030, 0(%3)" : : "r"(vtx + at[0]), "r"(vtx + at[1]), "r"(vtx + at[2]), "r"(vtx + at[corners - 1]) : "memory");
        if (quad) {
            __asm__ volatile("vfad.q S220, R002\n\tvmul.s S220, S220, S720\n\tvf2iz.s S220, S220, 0\n\tmfv %0, S220" : "=r"(bucket));
        } else {
            __asm__ volatile("vfad.t S220, R002\n\tvmul.s S220, S220, S720\n\tvf2iz.s S220, S220, 0\n\tmfv %0, S220" : "=r"(bucket));
        }
        places(space);
        if (varies || !tag || color[0] != last[0] || color[1] != last[1] || color[2] != last[2] || (quad && color[3] != last[3])) {
            s32 third;

            if (varies) {
                const u16 *from = form & MD_FOG ? at : (const u16 *)(record + normals);
                const Vu0Vec *row[4] = { rows + from[0], rows + from[1], rows + from[2], rows + from[corners - 1] };

                colors_of(color, row, form);
                __asm__ volatile("mfv %0, S302\n\t" EACH_UNPACK : "=r"(third));
                if (form & MD_FOG) {
                    __asm__ volatile("lv.s S210, 12(%0)\n\tlv.s S211, 12(%1)\n\tlv.s S212, 12(%2)\n\tlv.s S213, 12(%3)\n\tvf2iz.q C210, C210, 0\n\tvi2f.q C210, C210, 0" /* 0 to 255, see op_fog_param_set */
                                     : : "r"(row[0]), "r"(row[1]), "r"(row[2]), "r"(row[3]) : "memory");
                } else {
                    __asm__ volatile("vzero.q C210");
                }
            } else {
                last[0] = color[0], last[1] = color[1], last[2] = color[2], last[3] = color[3];
                colors_of(color, 0, form);
                __asm__ volatile("mfv %0, S302\n\t" EACH_UNPACK "vzero.q C210" : "=r"(third));
            }
            finish_four(form & MD_TEX);
            tag = 0x20000000 | GFX_LINK | (quad ? GFX_LINK_QUAD : 0) | (third < 0 ? GFX_LINK_OPAQUE : 0);
        }
        /* C100 to C130 and C200: u v, color, x, y, z of one corner after the other; u v come behind */
        __asm__ volatile("vmov.s S101, S300\n\tvmov.p C102, C000\n\tvmov.s S110, S002\n\tvmov.s S112, S301\n\tvmov.s S113, S010\n\tvmov.s S120, S011\n\tvmov.s S121, S012\n\t"
                         "vmov.s S123, S302\n\tvmov.t C130, C020\n\tsv.q C100, 0(%0)\n\tsv.q C110, 16(%0)\n\tsv.q C120, 32(%0)\n\tsv.q C130, 48(%0)" : : "r"(o) : "memory");
        if (quad) {
            __asm__ volatile("vmov.s S200, S303\n\tvmov.t C201, C030\n\tsv.q C200, 64(%0)" : : "r"(o) : "memory");
        }
        if (form & MD_TEX) {
            const u8 *from = record + uv;
            u32 *to = (u32 *)o;

            to[0] = WORD(from) ^ 0x80008000, to[5] = WORD(from + 4) ^ 0x80008000, to[10] = WORD(from + 8) ^ 0x80008000;
            if (quad) {
                to[15] = WORD(from + 12) ^ 0x80008000;
            }
        }
        packet[0] = tag, packet[2] = (u32)(uptr)o, packet[3] = (u32)(uptr)settings;
        opMdLinkPacket(opMdBucket(table, bucket), packet, packet);
    }
}

typedef void Linked(u8 *o, u32 *packet, const u8 *const *list, int n, const Vu0Vec *vtx, const Vu0Vec *rows, const GfxSettings *settings, void *table);
#define LINKED_OF(name, form) \
    static void name(u8 *o, u32 *packet, const u8 *const *list, int n, const Vu0Vec *vtx, const Vu0Vec *rows, const GfxSettings *s, void *table) { linked(o, packet, list, n, vtx, rows, s, table, form); }
LINKED_OF(linked_3, 0) LINKED_OF(linked_4, MD_QUAD) LINKED_OF(linked_t3, MD_TEX) LINKED_OF(linked_t4, MD_TEX | MD_QUAD)
LINKED_OF(linked_f3, MD_FOG) LINKED_OF(linked_f4, MD_FOG | MD_QUAD) LINKED_OF(linked_ft3, MD_FOG | MD_TEX) LINKED_OF(linked_ft4, MD_FOG | MD_TEX | MD_QUAD)
LINKED_OF(linked_l3, MD_LIT) LINKED_OF(linked_l4, MD_LIT | MD_QUAD) LINKED_OF(linked_lt3, MD_LIT | MD_TEX) LINKED_OF(linked_lt4, MD_LIT | MD_TEX | MD_QUAD)
static Linked *const linked_by[3][4] = { { linked_3, linked_4, linked_t3, linked_t4 }, { linked_f3, linked_f4, linked_ft3, linked_ft4 }, { linked_l3, linked_l4, linked_lt3, linked_lt4 } };

/* what linked() needs besides C600 and C610, whose numbers corner_constants has loaded: C330, C500 to C530, C700, C710, S720 */
static void link_constants(const GfxFaces *f, int space, float perBucket)
{
    static const s32 still[2];
    const float place[8] __attribute__((aligned(16))) = { SCALE_X, SCALE_Y, gfx_depth_unit, 0, space ? -f->at[0] : SCALE_X / 2 - f->at[0] * SCALE_X,
                                                          space ? -f->at[1] : SCALE_Y / 2 - f->at[1] * SCALE_Y, 0, 0 };

    finish_constants(f, still);
    __asm__ volatile("lv.q C700, 0(%0)\n\tlv.q C710, 16(%0)\n\tmtv %1, S720" : : "r"(place), "r"(perBucket), "m"(place));
}

/* the drawer opMdDrawSorted: every face lies in the ordering table at its own depth */
const u8 *port_model_sort(const void *prim, s32 count, void *spr, const void *vtx, const void *rows, int form)
{
    ModelRenderScratch *scratch = spr;
    const int corners = form & MD_QUAD ? 4 : 3, textured = form & MD_TEX ? 1 : 0, size = record_size(form);
    const u8 *record = prim, *end = record + count * size, *list[FACES];
    u8 *packet = scratch->state.request.packet;
    const u64 tag = scratch->primitiveTag.control;
    const int type = tag >> 47 & 0x7FF;
    const float perBucket = 16.0f / MD_BUCKET_DEPTH / corners;
    static GfxSettings *before; /* those of the last model */
    Linked *link = 0;
    GfxSettings *settings = 0;
    int drawn = 0, i, k;

    if (count <= 0) {
        return prim;
    }
    opMdSetPacketSize(scratch, 2);
    if (gfx_skip || SEEN(scratch) & SEEN_NOTHING) {
        return end;
    }
    if (gfx_faces_perspective() < 0 || !(tag >> 46 & 1) || (type & 7) != corners || (type >> 4 & 1) != textured || (type & 0x110) == 0x110 || form & ~FORMS
        || opMdTagRegisters(&scratch->primitiveTag) != 2 + textured + corners * (2 + textured)) {
        return opMdDrawSorted(prim, count, spr, vtx, rows, form);
    }
    corner_constants(scratch);
    while (record != end) {
        const int n = seen_faces(list, &record, end, scratch, vtx, form, 0);
        const u8 *last = 0;

        if (n != 0 && !settings) {
            const u32 *from[3] = { (const u32 *)&MODEL_DRAW(spr)->blend, (const u32 *)&MODEL_FULL(spr)->clamp, textured ? (const u32 *)&MODEL_DRAW(spr)->tex0 : 0 };

            GfxSettings now;
            GfxFaces f;

            __builtin_memset(&now, 0, sizeof now);
            now.prim = type, now.frame = ge_frame;
            now.scroll[0] = scratch->state.shading.uvScroll[0], now.scroll[1] = scratch->state.shading.uvScroll[1];
            now.space = textured && gfx_faces_perspective() > 0 && !(SEEN(scratch) & SEEN_FLAT);
            for (k = 0; k < 3; k++) {
                now.reg[k] = from[k] ? from[k][2] & 0x7F : 0;
                if (now.reg[k]) {
                    now.value[k][0] = from[k][0], now.value[k][1] = from[k][1];
                }
            }
            if (before && __builtin_memcmp(before, &now, sizeof now) == 0) { /* of this picture, too */
                settings = before;
            } else {
                settings = before = (GfxSettings *)packet;
                *settings = now;
                packet += sizeof *settings;
            }
            if (tag >> 50 & 1 && gfx_links_known(settings, &f)) { /* smooth */
                link = linked_by[form & MD_FOG ? 1 : (form & MD_LIT) == MD_LIT ? 2 : 0][form & 3];
                link_constants(&f, now.space, perBucket);
            }
        }
        if (link && n) {
            const int bytes = n * (form & MD_QUAD ? 80 : 64);
            u8 *o = gfx_links_room(bytes);

            if (o) {
                link(o, (u32 *)packet, list, n, vtx, rows, settings, scratch->orderingTable);
                gfx_links_written(o, bytes);
                packet += n * 16;
                drawn += n;
                continue;
            }
        }
        drawn += n;
        for (i = 0; i < n; i++) {
            const u16 *v = (const u16 *)(list[i] + records[form & 7].v);
            u32 *head = (u32 *)packet;
            float depth = 0;

            for (k = 0; k < corners; k++) {
                depth += ((const Vu0Vec *)vtx)[v[k]].f[2];
            }
            head[0] = 2 << 28 | (1 + corners * 2);
            head[4] = GFX_FACE, head[5] = (u32)(uptr)settings, head[6] = corners;
            opMdLinkPacket(opMdBucket(scratch->orderingTable, vu0m_ftoi(depth * perBucket)), packet, packet);
            packet = (u8 *)corners_of((GfxCorner *)(packet + 0x20), list[i], vtx, rows, form, &last);
        }
    }
    scratch->state.request.packet = packet;
    *opMdDrawnCount(scratch, form) += drawn;
    return end;
}

/* the drawer opMdDrawOne8: all faces of the model at one depth. Its bookkeeping stays (opMdOne8ClosePrimitive, OP_MD_FLUSH_ONE8_OT), the group of faces
 * has the form GFX_FACES */
const u8 *port_model_one8(const void *prim, s32 count, void *spr, const void *vtx, const void *rows, int form)
{
    ModelRenderScratch *scratch = spr;
    const int corners = form & MD_QUAD ? 4 : 3, textured = form & MD_TEX ? 1 : 0, type = scratch->primitiveTag.control >> 47 & 0x7FF;
    const u8 *record = prim, *end = record + count * record_size(form), *list[FACES];
    u8 *packet = scratch->state.request.packet;
    int drawn = 0, i;
    GfxCorner *o;
    u32 *head;

    if (gfx_faces_perspective() < 0 || !(scratch->primitiveTag.control >> 46 & 1) || (type & 7) != corners || (type >> 4 & 1) != textured || (type & 0x110) == 0x110
        || opMdTagRegisters(&scratch->primitiveTag) != corners * (2 + textured) || form & ~(MD_FOG | MD_QUAD | MD_TEX)
        || packet - scratch->dmaStart + count * corners * (s32)sizeof(GfxCorner) >= MD_ONE8_CHAIN_LIMIT - 0x100) {
        opMdDrawOne8(prim, SEEN(scratch) & SEEN_NOTHING ? 0 : count, spr, vtx, rows, form);
        return end;
    }
    if (textured) {
        vu0m_copy(packet, &scratch->adTag);
        vu0m_copy(packet + 0x10, &MODEL_DRAW(scratch)->tex0);
        packet += 0x20;
    }
    scratch->primitiveStart = packet;
    head = (u32 *)packet;
    o = (GfxCorner *)(packet + 0x10);
    if (!(SEEN(scratch) & SEEN_NOTHING)) {
        corner_constants(scratch);
        while (record != end) {
            const int n = seen_faces(list, &record, end, scratch, vtx, form, 0);
            const u8 *last = 0;

            drawn += n;
            for (i = 0; i < n; i++) {
                o = corners_of(o, list[i], vtx, rows, form, &last);
            }
        }
    }
    if (drawn) {
        const float lo = VF_OUT("S423"), hi = VF_OUT("S433");

        head[0] = GFX_FACES, head[1] = (u32)type | (u32)corners << 16, head[2] = drawn;
        head[3] = textured && lo > 0 && hi > lo ? hi > lo * 1.02f ? GFX_DEEP | GFX_ANY_DEPTH : GFX_ANY_DEPTH : 0;
        packet = (u8 *)o;
    }
    scratch->packetQwords = 1, scratch->packetBytes = 16;
    scratch->state.request.packet = packet;
    *opMdDrawnCount(scratch, form) += drawn;
    return end;
}

/* the drawers opMdDrawDirect and opMdDrawClipped */
const u8 *port_model_draw(const void *prim, s32 count, void *spr, const void *vtx, const void *rows, int form, int clipped)
{
    ModelRenderScratch *scratch = spr;
    const u64 tag = scratch->primitiveTag.control;
    const int type = tag >> 47 & 0x7FF;
    const u8 *end = (const u8 *)prim + count * record_size(form);
    int perspective;

    if (count <= 0) {
        return prim;
    }
    opMdSetPacketSize(scratch, 2);
    if (gfx_skip || SEEN(scratch) & SEEN_NOTHING) {
        return end;
    }
    perspective = gfx_faces_perspective();
    /* PRIM comes from the tag, triangles or strips, with S, T and Q */
    if (perspective < 0 || !(tag >> 46 & 1) || (type & 7) != (form & MD_QUAD ? 4 : 3) || (type >> 4 & 1) != (form & MD_TEX ? 1 : 0) || (type & 0x110) == 0x110) {
        return clipped ? opMdDrawClipped(prim, count, spr, vtx, form) : opMdDrawDirect(prim, count, spr, vtx, rows, form);
    }
    if (form & ~FORMS || !(tag >> 50 & 1)) {
        return draw(prim, count, scratch, vtx, rows, form, clipped, perspective);
    }
    group(prim, end, scratch, vtx, rows, form, perspective, clipped);
    return end;
}

/* ---------------------------------------------------------------- shapes */

/* 1 = the shape's packet has the form GFX_SHAPES */
int port_shape_direct(const OpShapePacket *shape, const ShapeDrawParams *draw)
{
    return shape->flags & 8 /* quads */ && !(draw->flags & (4 | 8 | 0x10)) /* not at once, without a state of its own */ && gfx_faces_perspective() >= 0;
}

/* The effects' own texture has 576 lines (TH = 10), and the GE knows 512 at most: TEX0 for a part of it that has the shape's lines, from a page's first
 * one on. uv: 4096 = the whole texture, at: the same for the part */
static u64 part_of_tall(u64 tex0, const s16 *uv, s16 *at)
{
    const int psm = tex0 >> 20 & 63, wide = tex0 >> 14 & 63, high = 1 << (tex0 >> 30 & 15);
    const int bits = psm == 0x14 ? 4 : psm == 0x13 ? 8 : (psm & 7) == 2 ? 16 : 32, page = bits == 4 ? 128 : bits == 32 ? 32 : 64;
    const int v = uv[1] * high / 4096, lines = uv[3] * high / 4096, top = lines < 0 ? v + lines : v, low = lines < 0 ? v : v + lines;
    const int first = low <= 512 ? 0 : (top >= 512 ? 512 : top) & -page;
    int size = low <= 512 ? 9 : 6;

    while (size < 9 && first + (1 << size) < low) {
        size++;
    }
    at[0] = uv[0], at[2] = uv[2];
    at[1] = (uv[1] * high - first * 4096) >> size, at[3] = uv[3] * high >> size;
    return (tex0 & ~((u64)15 << 30)) + ((u64)size << 30) + first / page * (bits <= 8 ? wide / 2 : wide) * 32;
}

/* as opShapeTransform in op_shape_vu0.h, where it says what lies in the packets. M400: the matrix, M500: the one for the depth, M100: a shape's
 * corners (a sprite's second one three times), M000: those on the screen, C600: the color, C620, C630, C720: see constants(),
 * C700: the color's factors, C320 and C330: how it and the fog depend on w */
u8 *port_shape_transform(const OpShapePacket *shape, const ShapeDrawParams *draw, const s16 *verts, const u8 *attrs, u8 *out, u32 *drawn, int corners, const Vu0Vec *fog)
{
    const Vu0Vec *bounds = &vu0_regs.vf[12];
    const int quad = corners == 4, step = corners * 2 + 4;
    const float inner = __builtin_fabsf(bounds[1].f[3]), outer = __builtin_fabsf(bounds[2].f[3]);
    const float size[8] __attribute__((aligned(16))) = { inner, inner, __builtin_fabsf(bounds[0].f[3]), 0, outer, outer, 0, 0 };
    const u64 whole = (u64)shape->tex0.value + (((u64)(u16)draw->params.p1 << 37) | (u16)draw->params.p0);
    const int direct = port_shape_direct(shape, draw), tall = (whole >> 30 & 15) > 9;
    u64 tex0 = whole;
    u32 last = 0, count = 0;
    s32 word = 0;
    int i;

    *drawn = 0;
    if (gfx_skip) {
        return out;
    }
    if (fog != 0) {
        __asm__ volatile("ulv.q C320, 0(%0)\n\tulv.q C330, 0(%1)" : : "r"(&fog[draw->flags & 0x400 ? 2 : 4]), "r"(&fog[draw->flags & 0x800 ? 1 : 3]) : "memory");
    }
    __asm__ volatile("mtv %0, S700\n\tvfim.s S710, 128\n\tvrcp.s S711, S710\n\tvc2i.s C700, S700\n\tvi2f.q C700, C700, 24\n\tvadd.q C700, C700, C710[x,x,x,x]\n\tvscl.q C700, C700, S711"
                     : : "r"(draw->color ^ 0x80808080));
    __asm__ volatile("ulv.q C400, 0(%0)\n\tulv.q C410, 16(%0)\n\tulv.q C420, 32(%0)\n\tulv.q C430, 48(%0)\n\tulv.q C620, 0(%1)\n\tlv.q C630, 0(%2)\n\tlv.q C720, 16(%2)\n\t"
                     "vzero.q R102\n\tvone.q R103\n\tvzero.q C600" : : "r"(draw->matrix), "r"(bounds), "r"(size) : "memory");
    if (draw->secondMatrix != 0) {
        __asm__ volatile("ulv.q C500, 0(%0)\n\tulv.q C510, 16(%0)\n\tulv.q C520, 32(%0)\n\tulv.q C530, 48(%0)" : : "r"(draw->secondMatrix) : "memory");
    }
    for (i = shape->count; i > 0; i--, verts += step, attrs += 8) {
        const s16 *second = verts + 2, *third = quad ? verts + 4 : second, *fourth = quad ? verts + 6 : second;
        const u32 rgba = *(const u32 *)attrs;
        const s16 *uv = verts + corners * 2;
        s16 part[4] __attribute__((aligned(4)));
        s32 w[4];
        u32 *head;

        __asm__ volatile("lv.s S100, 0(%4)\n\tlv.s S110, 0(%5)\n\tlv.s S120, 0(%6)\n\tlv.s S130, 0(%7)\n\t"
                         "vs2i.s C100, S100\n\tvs2i.s C110, S110\n\tvs2i.s C120, S120\n\tvs2i.s C130, S130\n\t"
                         "vi2f.p C100, C100, 20\n\tvi2f.p C110, C110, 20\n\tvi2f.p C120, C120, 20\n\tvi2f.p C130, C130, 20\n\t"
                         "vmmul.q M000, M400, M100\n\tmfv %0, S003\n\tmfv %1, S013\n\tmfv %2, S023\n\tmfv %3, S033"
                         : "=r"(w[0]), "=r"(w[1]), "=r"(w[2]), "=r"(w[3]) : "r"(verts), "r"(second), "r"(third), "r"(fourth) : "memory");
        if (w[0] <= 0 || (quad && (w[1] <= 0 || w[2] <= 0 || w[3] <= 0))) { /* as the floats: behind the camera */
            continue;
        }
        __asm__ volatile("vrcp.q C200, R003\n\tvscl.t C000, C000, S200\n\tvscl.t C010, C010, S201\n\tvscl.t C020, C020, S202\n\tvscl.t C030, C030, S203");
        /* The z comes from the second projection. The original uses the one of the first corner for both corners of a sprite, and the first projection
         * for the last corner of a quad. */
        if (draw->secondMatrix != 0) {
            __asm__ volatile("vmmul.q M200, M500, M100\n\tvrcp.q C300, R203\n\tvmul.q C310, R202, C300");
            if (quad) {
                __asm__ volatile("vmov.t R002, C310");
            } else {
                __asm__ volatile("vmov.q R002, C310[x,x,x,x]");
            }
        } else if (fog != 0 && !quad) {
            __asm__ volatile("vmov.q R002, R002[x,x,x,x]");
        }
        box(4);
        if (outside()) {
            continue;
        }
        if (rgba != last) {
            last = rgba;
            __asm__ volatile("mtv %0, S600\n\tvc2i.s C600, S600\n\tvi2f.q C600, C600, 24\n\tvadd.q C600, C600, C710[x,x,x,x]\n\tvmul.q C600, C600, C700" : : "r"(rgba ^ 0x80808080));
        }
        if (fog != 0) {
            /* w * x + z, not more than w, not less than 0, / 128; w * x + w, not more than w, not less than y */
            __asm__ volatile("vmul.s S300, S003, S320\n\tvadd.s S300, S300, S322\n\tvmin.s S300, S300, S323\n\tvmax.s S300, S300, S300[0]\n\tvmul.s S300, S300, S711\n\tvscl.q C610, C600, S300\n\t"
                             "vmul.s S301, S003, S330\n\tvadd.s S301, S301, S333\n\tvmin.s S301, S301, S333\n\tvmax.s S301, S301, S331\n\tvf2iz.s S301, S301, 4\n\tmfv %0, S301" : "=r"(word));
        } else {
            __asm__ volatile("vmov.q C610, C600");
        }
        head = (u32 *)out;
        if (tall) {
            tex0 = part_of_tall(whole, uv, part);
            uv = part;
        }
        if (direct) {
            GfxShape *o = (GfxShape *)out;
            s32 c[4], z[4];

            o->tex0[0] = (u32)tex0, o->tex0[1] = (u32)(tex0 >> 32) + ((u32)attrs[7] << 5), o->alpha[0] = attrs[4], o->alpha[1] = attrs[5];
            /* the same numbers as below. C220, C230: x and y of the corners */
            __asm__ volatile("lv.s S300, 0(%8)\n\tlv.s S301, 4(%8)\n\tvs2i.p C310, C300\n\tvi2f.q C310, C310, 28\n\tvf2iz.q C610, C610, 0\n\t"
                             "vf2iz.q C200, R002, 4\n\tvmov.p C220, C000\n\tvmov.p C222, C010\n\tvmov.p C230, C020\n\tvmov.p C232, C030\n\t"
                             "vadd.p C312, C312, C310\n\tvf2iz.q C220, C220, 19\n\tvf2iz.q C230, C230, 19\n\tsv.q C310, 16(%9)\n\tvi2us.q C210, C220\n\tvi2us.q C212, C230\n\t"
                             "mfv %0, S200\n\tmfv %1, S201\n\tmfv %2, S202\n\tmfv %3, S203\n\tmfv %4, S610\n\tmfv %5, S611\n\tmfv %6, S612\n\tmfv %7, S613"
                             : "=r"(z[0]), "=r"(z[1]), "=r"(z[2]), "=r"(z[3]), "=r"(c[0]), "=r"(c[1]), "=r"(c[2]), "=r"(c[3]) : "r"(uv), "r"(o) : "memory");
            o->sort = z[3];
            __asm__ volatile("mtv %0, S200\n\tmtv %1, S201\n\tmtv %2, S202\n\tmtv %3, S203\n\tvi2f.q C200, C200, 0\n\tsv.q C210, 32(%4)\n\tmtv %5, S210\n\tvscl.q C200, C200, S210\n\tsv.q C200, 48(%4)"
                             : : "r"(z[0] >> 4 & 0xFFFFFF), "r"(z[1] >> 4 & 0xFFFFFF), "r"(z[2] >> 4 & 0xFFFFFF), "r"(z[3] >> 4 & 0xFFFFFF), "r"(o), "r"(gfx_depth_unit) : "memory");
            o->c = (c[0] & 255) | (c[1] & 255) << 8 | (c[2] & 255) << 16 | (u32)c[3] << 24, o->fog = word >> 4 & 255;
            out += sizeof *o;
            count++;
            continue;
        }
        head[0] = (u32)tex0, head[1] = (u32)(tex0 >> 32) + ((u32)attrs[7] << 5), head[2] = head[3] = 0;
        head[4] = attrs[4], head[5] = attrs[5], head[6] = GS_REG_ALPHA_1, head[7] = 0;
        /* M200: the texture coordinates of a quad's corners */
        __asm__ volatile("lv.s S300, 0(%0)\n\tlv.s S301, 4(%0)\n\tvs2i.p C310, C300\n\tvi2f.q C310, C310, 28\n\tvf2iz.q C610, C610, 0\n\t"
                         "vmov.q C200, C310[x,y,1,0]\n\tvf2iz.t C000, C000, 4\n\tvf2iz.t C010, C010, 4\n\tvmov.q C210, C200\n\tvadd.s S210, S310, S312\n\t"
                         "vmov.q C220, C200\n\tvadd.s S221, S311, S313\n\tvmov.q C230, C210\n\tvmov.s S231, S221"
                         : : "r"(uv) : "memory");
        if (quad) {
            __asm__ volatile("vf2iz.t C020, C020, 4\n\tvf2iz.t C030, C030, 4\n\tmtv %1, S003\n\tmtv %1, S013\n\tmtv %2, S023\n\tmtv %2, S033\n\t"
                             "sv.q C200, 0x20(%0)\n\tsv.q C610, 0x30(%0)\n\tsv.q C000, 0x40(%0)\n\tsv.q C210, 0x50(%0)\n\tsv.q C610, 0x60(%0)\n\tsv.q C010, 0x70(%0)\n\t"
                             "sv.q C220, 0x80(%0)\n\tsv.q C610, 0x90(%0)\n\tsv.q C020, 0xA0(%0)\n\tsv.q C230, 0xB0(%0)\n\tsv.q C610, 0xC0(%0)\n\tsv.q C030, 0xD0(%0)"
                             : : "r"(out), "r"(word | MD_NO_KICK), "r"(word) : "memory");
            out += 0xE0;
        } else {
            __asm__ volatile("mtv %1, S003\n\tmtv %1, S013\n\tsv.q C200, 0x20(%0)\n\tsv.q C610, 0x30(%0)\n\tsv.q C000, 0x40(%0)\n\tsv.q C230, 0x50(%0)\n\tsv.q C010, 0x60(%0)"
                             : : "r"(out), "r"(word) : "memory");
            out += 0x70;
        }
        count++;
    }
    *drawn = count;
    return out;
}

/* ---------------------------------------------------------------- the picture behind a model, bent */

/* What pppRefract_BuildPackets gets (Req6630) */
typedef struct {
    u64 offset, tex0;
    const Vu0Vec *projection, *view;
    u8 *packet;
    const u8 *model;
    float strength;
    s32 steeper;
    u64 scissor;
    const float *color, *color2;
    s32 cache, read, caches; /* the places in the texture are written there once, 3 quadwords for each triangle, and read from then on */
    const u8 *points;
} Refraction;
typedef struct { float x, y, z; u32 uv; float inside, unused, depth, w; } Bent; /* a vertex as the GE gets it; inside > 0: the GS can draw it */

/* Each vertex of the model once, C700 to C730, M400, C500 to C530 as below */
static void bend(Bent *o, const u8 *points, int n, int space, int steeper)
{
    for (; n > 0; n--, points += 6, o++) {
        POINT_S16(points);
        __asm__ volatile("vtfm4.q C200, E400, C110\n\tvscl.q C300, C510, S202\n\tvmov.q C310, C500\n\tvmul.p C310, C500, C200\n\tvadd.q C300, C300, C310\n\t" /* before the division */
                         "vrcp.s S313, S303\n\tvsub.t C210, C200, C430\n\tvdot.t S213, C210, C210\n\tvscl.t C300, C300, S313\n\tvadd.s S203, S503, S313\n\t" /* C300: on the screen, S203: q */
                         "vrsq.s S213, S213\n\tvsub.p C320, C520, C300\n\tvmin.p C320, C320, C300\n\tvsub.s S322, S303, S320[1]\n\tvmin.s S320, S320, S321\n\tvscl.t C210, C210, S213\n\t"
                         "vmin.s S320, S320, S322");
        if (steeper) {
            __asm__ volatile("vscl.p C210, C210, S212");
        }
        __asm__ volatile("vmul.p C210, C210, C530\n\tvscl.p C210, C210, S203\n\tvadd.p C210, C210, C300\n\tvsub.p C210, C210, C532\n\tvscl.p C210, C210, S720\n\t" /* + 2048 texels are in C532 */
                         "vmin.p C210, C210, C730\n\tvmax.p C210, C210, C732\n\tvf2iz.p C210, C210, 15\n\tvi2us.p S330, C210\n\tvmov.t C310, C300");
        if (space) {
            __asm__ volatile("vrcp.s S312, S203\n\tvadd.p C310, C310, C710\n\tvscl.p C310, C310, S312");
        } else {
            __asm__ volatile("vmul.t C310, C310, C700\n\tvadd.t C310, C310, C710");
        }
        __asm__ volatile("vmov.s S313, S330\n\tvmov.s S300, S320\n\tsv.q C310, 0(%0)\n\tsv.q C300, 16(%0)" : : "r"(o) : "memory");
    }
}

extern void gfx_note(const char *what, unsigned long value);

/* the drawer pppRefract_BuildPackets, with links; 0 = it has to be the other one */
int port_refract(void *request)
{
    enum { TRIANGLE = 0x14, MOST = 1024 };
    Refraction *r = request;
    const u8 *points = r->points ? r->points : r->model + *(const s32 *)(r->model + 8), *group, *tri;
    GfxSettings *settings = (GfxSettings *)r->packet;
    u32 *packet = (u32 *)(settings + 1);
    const int perspective = gfx_faces_perspective();
    const float at[2] = { (r->offset & 0xFFFF) * (1 / 16.0f), (r->offset >> 32 & 0xFFFF) * (1 / 16.0f) };
    struct { const u8 *tri; Vu0Vec *place; } *list;
    Vu0Vec *place = (Vu0Vec *)r->cache;
    const int writes = r->caches && !r->read;
    u32 most = 0, last[3] = { 0, 0, 0 }, c[3] = { 0, 0, 0 };
    int count = 0, seen = 0, i, k;
    Bent *bent;
    u8 *o, *line;

    if (perspective < 0 || (writes && gfx_skip)) {
        return 0;
    }
    for (group = r->model + *(const s32 *)(r->model + 4); group[1] == 0; group = tri) {
        for (tri = group + 0x10, k = *(const s16 *)(group + 2); k > 0; k--, tri += TRIANGLE) {
            const u16 *v = (const u16 *)(tri + 0xC);

            most = v[0] > most ? v[0] : most, most = v[1] > most ? v[1] : most, most = v[2] > most ? v[2] : most;
            count++;
        }
    }
    if (gfx_skip || count == 0) {
        r->cache += count * 0x30;
        return 1;
    }
    if (count > MOST || most >= (u32)count * 4) { /* the room is that of the other one's packets */
        gfx_note("refraction the long way, triangles", count << 16 | most);
        return 0;
    }
    bent = (Bent *)(packet + count * 4);
    list = (void *)(bent + most + 1);

    __builtin_memset(settings, 0, sizeof *settings);
    settings->prim = 0x5B, settings->frame = ge_frame;
    settings->space = 4 | (perspective > 0);
    settings->reg[0] = 0x06, settings->reg[1] = 0x42, settings->reg[2] = 0x08; /* TEX0_1, ALPHA_1, CLAMP_1 */
    __builtin_memcpy(settings->value[0], &r->tex0, 8);
    settings->value[1][0] = 0x44;
    {
        const u32 x = (u32)r->scissor, y = (u32)(r->scissor >> 32);
        const u64 clamp = 0xAULL | (u64)(x & 0x7FF) << 4 | (u64)((x >> 16 & 0x7FF) - 1) << 14 | (u64)(y & 0x7FF) << 24 | (u64)((y >> 16 & 0x7FF) - 1) << 34;

        __builtin_memcpy(settings->value[2], &clamp, 8);
    }
    {
        const Vu0Vec *p = r->projection;
        const float n[36] __attribute__((aligned(16))) = {
            p[0].f[0], p[1].f[1], p[3].f[2], p[3].f[3], /* C500 */
            p[2].f[0], p[2].f[1], p[2].f[2], p[2].f[3],
            4096, 4096, 0, 0,
            p[0].f[0] * r->strength, p[1].f[1] * r->strength, at[0] - 0.5f - 2048, at[1] - 0.5f - 2048, /* two textures more than there is: no sign */
            SCALE_X, SCALE_Y, gfx_depth_unit, 0, /* C700 */
            perspective > 0 ? -at[0] : SCALE_X / 2 - at[0] * SCALE_X, perspective > 0 ? -at[1] : SCALE_Y / 2 - at[1] * SCALE_Y, 0, 0,
            16, 0, 65535, 16384,
            32768 + ((r->scissor >> 16 & 0x7FF) - 0.5f) * 16, 32768 + ((r->scissor >> 48 & 0x7FF) - 0.5f) * 16, 32768, 32768 }; /* CLAMP_1, which the GE does not have: behind the picture is other memory */

        __asm__ volatile("lv.q C500, 0(%0)\n\tlv.q C510, 16(%0)\n\tlv.q C520, 32(%0)\n\tlv.q C530, 48(%0)\n\tlv.q C700, 64(%0)\n\tlv.q C710, 80(%0)\n\tlv.q C720, 96(%0)\n\tlv.q C730, 112(%0)\n\t"
                         "ulv.q C400, 0(%1)\n\tulv.q C410, 16(%1)\n\tulv.q C420, 32(%1)\n\tulv.q C430, 48(%1)" : : "r"(n), "r"(r->view) : "memory");
    }
    bend(bent, points, most + 1, perspective > 0, r->steeper);
    for (group = r->model + *(const s32 *)(r->model + 4); group[1] == 0; group = tri) {
        for (tri = group + 0x10, k = *(const s16 *)(group + 2); k > 0; k--, tri += TRIANGLE, place += 3) {
            const u16 *v = (const u16 *)(tri + 0xC);

            if (bent[v[0]].inside > 0 && bent[v[1]].inside > 0 && bent[v[2]].inside > 0) {
                list[seen].tri = tri, list[seen++].place = place;
            }
        }
    }
    if (seen == 0) {
        r->cache += count * 0x30;
        return 1;
    }
    o = gfx_links_room(seen * 64);
    if (!o) {
        return 0;
    }
    for (line = o; line < o + seen * 64; line += 64) {
        __asm__ volatile("cache 0x18, 0(%0)" : : "r"(line) : "memory");
    }
    for (i = 0, line = o; i < seen; i++, line += 64, packet += 4) {
        const u8 *t = list[i].tri;
        const u16 *v = (const u16 *)(t + 0xC);
        const Bent *b[3] = { &bent[v[0]], &bent[v[1]], &bent[v[2]] };
        GfxLinked *to = (GfxLinked *)line;
        const u32 *color = (const u32 *)t;
        float depth = b[0]->depth < b[1]->depth ? b[0]->depth : b[1]->depth;

        if (i == 0 || color[0] != last[0] || color[1] != last[1] || color[2] != last[2]) {
            last[0] = color[0], last[1] = color[1], last[2] = color[2];
            for (k = 0; k < 3; k++) {
                const u8 *from = t + k * 4;
                const u32 a = (s32)(from[3] * r->color[3]) & 255;

                c[k] = ((s32)(from[0] * r->color[0]) & 255) | ((s32)(from[1] * r->color[1]) & 255) << 8 | ((s32)(from[2] * r->color[2]) & 255) << 16 | (a >= 0x80 ? 255 : a << 1) << 24;
            }
        }
        for (k = 0; k < 3; k++) {
            if (r->caches && !writes) {
                __asm__ volatile("lv.q C210, 0(%0)\n\tvscl.p C210, C210, S723\n\tvadd.p C210, C210, C732\n\tvmin.p C210, C210, C730\n\tvmax.p C210, C210, C732\n\tvf2iz.p C210, C210, 15\n\tvi2us.p S330, C210\n\t"
                                 "sv.s S330, 0(%1)" : : "r"(list[i].place + k), "r"(&to[k].u) : "memory");
            } else {
                *(u32 *)&to[k].u = b[k]->uv;
                if (writes) { /* 1 = the whole texture */
                    list[i].place[k].f[0] = ((s32)(b[k]->uv & 0xFFFF) - 32768) * (1 / 16384.0f), list[i].place[k].f[1] = ((s32)(b[k]->uv >> 16) - 32768) * (1 / 16384.0f);
                    list[i].place[k].f[2] = 1;
                }
            }
            to[k].c = c[k], to[k].x = b[k]->x, to[k].y = b[k]->y, to[k].z = b[k]->z;
        }
        depth = b[2]->depth < depth ? b[2]->depth : depth;
        packet[0] = 0x20000000 | GFX_LINK | (c[2] >> 24 == 255 ? GFX_LINK_OPAQUE : 0), packet[2] = (u32)(uptr)line, packet[3] = (u32)(uptr)settings;
        opMdLinkPacket(opMdBucket(g_OpModelOrderingTable, (s32)(depth * 16) / MD_BUCKET_DEPTH), packet, packet);
    }
    gfx_links_written(o, seen * 64);
    r->packet = (u8 *)packet;
    r->cache += count * 0x30;
    return 1;
}
