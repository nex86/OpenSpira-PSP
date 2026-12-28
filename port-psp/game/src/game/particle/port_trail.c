/* Copies of a shape along the way of a particle: the drawers of the "trails" (KeShpTrail, pppKeShpTailX, 2X) and "tails" (KeShpRibbon, pppKeShpTail3X), which
 * the decomp has six times with the same loop. The way is a ring of the last positions; the copies lie at a fixed distance on it, their colors and sizes
 * fade. The loop's numbers stay in memory from one copy to the next, not in the PS2's vector registers, so nothing is saved around op_shape_draw. */
#include "common.h"
#include "vu0.h"
#include "ffx/particle_prog_ext.h"
#include "ffx/particle_tables.h"
#include "ffx/particle_vector.h"
#include "ffx/particle_light.h"
#include "ffx/particle_work_ext.h"
#include "ffx/particle_entry.h"
#include "particle_trail.h"
#include "particle_tail.h"

typedef struct {
    Vec4 color, colorStep;          /* of the next copy; so much less for each one after it */
    Vec4 axis[2];                   /* a shape's x and y in the view */
    const Vec4 *points;
    int at, last;                   /* the newest position in the ring, the ring's last place */
    int copies;                     /* after the first one; -1 = no end but the ring's */
    int first;                      /* the first one is drawn */
    float scale, scaleStep, spacing, spacingStep;
    float w[2];                     /* the axes' fourth numbers, which the game takes from the copy before */
    const OpShapePacket *shape;     /* 0: each copy has a picture, size and angle by chance: */
    const ShapeAnimation *animation;
    u32 time, seed;
    float variation;
    int roll;
    ShapeDrawParams draw;
} Trail;

/* color - end, a part for each of n copies */
static void colors(Trail *t, const Vec4 *end, int n)
{
    VF_LQ("C700", &t->color);
    VF_LQ("C710", end);
    VF_IN("S720", (float)n);
    VF_INV("S720", "S720");
    VF("vsub.q C700, C700, C710\n\tvscl.q C700, C700, S720");
    VF_CLAMP4("C700", "C710");
    VF_SQ("C700", &t->colorStep);
}

static void sizes(Trail *t, float start, float end, float spacing, int n, int relative)
{
    t->scale = start;
    t->scaleStep = (start - end) / (float)n;
    t->spacing = spacing;
    t->spacingStep = spacing * (relative ? t->scaleStep / start : t->scaleStep);
    t->copies = spacing == 0.0f ? -1 : n;
}

static void draw_as(Trail *t, int flags, void *secondMatrix)
{
    t->draw.flags = flags;
    t->draw.params.p0 = t->draw.params.p1 = t->draw.params.otIndex = t->draw.params.depthBias = 0;
    t->draw.field18 = 0;
    t->draw.secondMatrix = secondMatrix;
}

static void trail(Trail *t)
{
    Vec4 out[4] __attribute__((aligned(16)));
    const Vec4 *points = t->points, *from = points + t->at, *to;
    const int start = t->at, last = t->last;
    int idx = start == last ? 0 : start + 1, n = t->copies, i;
    float step = t->spacing, rest = step, scale = t->scale, along = 0.0f, left, length;
    u32 seed = t->seed;

    to = points + idx;
    left = length = vu0m_distance(from, to);
    out[0].w = t->w[0], out[1].w = t->w[1];
    t->draw.matrix = out;
    if (!t->first) {
        goto next;
    }
    for (;;) {
        const OpShapePacket *shape = t->shape;
        float size = scale;
        u8 *rgba = SHAPE_RGBA(t->draw);

        if (!shape) {
            const ShapeAnimation *a = t->animation;

            seed = (seed * 0x80D + 7) & 0xFFFF;
            shape = shapePacketAt((void *)a, a->frames[((t->time + seed) / (int)a->frames[0].duration) % (int)a->packetCount].offset);
            size = scale * (1.0f - (float)seed / 65535.0f * t->variation);
        }
        /* M400: the axes, nothing, the place in the view; M000: the same on the screen */
        VF_LQ("C400", &t->axis[0]);
        VF_LQ("C410", &t->axis[1]);
        VF_IN("S700", size);
        VF_LQ("C710", from);
        VF_LQ("C720", to);
        VF_IN("S702", along);
        VF_LM("6", g_pppWorldViewMatrix);
        VF_LM("5", g_pppScreenMatrix);
        VF_LQ("C730", &t->color);
        VF("vscl.t C400, C400, S700\n\tvscl.t C410, C410, S700\n\tvsub.q C720, C720, C710\n\tvscl.q C720, C720, S702\n\tvadd.q C710, C710, C720\n\t"
           "vf2iz.q C730, C730, 0\n\tvzero.q C420\n\tvtfm4.q C430, E600, C710");
        VF_LS("S403", &out[0].w);
        VF_LS("S413", &out[1].w);
        if (t->roll) {
            VF_LS("S700", &eff_sin_t[seed >> 4]);
            VF_LS("S701", &eff_sin_t[((seed + 0x4000) >> 4) & 0xFFF]);
            VF("vscl.q C600, C400, S701\n\tvscl.q C610, C410, S700\n\tvscl.q C620, C410, S701\n\tvscl.q C630, C400, S700\n\tvadd.q C400, C600, C610\n\tvsub.q C410, C620, C630");
        }
        VF("vmmul.q M000, M500, M400");
        __asm__ volatile("sv.q C000, 0(%1)\n\tsv.q C010, 16(%1)\n\tsv.q C020, 32(%1)\n\tsv.q C030, 48(%1)" : "=m"(out) : "r"(out));
        for (i = 0; i < 4; i++) { /* the lowest byte of each, as the game does it */
            s32 c = i == 0 ? VF_OUTI("S730") : i == 1 ? VF_OUTI("S731") : i == 2 ? VF_OUTI("S732") : VF_OUTI("S733");

            rgba[i] = (u8)c;
        }
        t->draw.packet = g_pppPacketPtr;
        g_pppPacketPtr = op_shape_draw((OpShapePacket *)shape, &t->draw);
    next:
        if (n == 0) {
            break;
        }
        vu0m_sub(&t->color, &t->color, &t->colorStep, 4);
        step -= t->spacingStep;
        scale -= t->scaleStep;
        if (step <= 0.0f) {
            break;
        }
        while (!(step <= left)) { /* the next piece of the way */
            if (idx++ == last) {
                idx = 0;
            }
            if (idx == start) {
                goto done;
            }
            from = to, to = points + idx;
            rest -= length;
            length = vu0m_distance(from, to);
            left += length;
        }
        along = rest / length;
        rest += step;
        left -= step;
        n--;
    }
done:
    t->w[0] = out[0].w, t->w[1] = out[1].w;
}

/* ---------------------------------------------------------------- trails */

static void trail_of(Trail *t, ScriptWork *base, const ParticleTrail *w, u32 id)
{
    const float *scale = ppvMng->pose.scale;

    t->points = w->points;
    t->at = w->cur;
    t->last = w->count - 1;
    t->animation = DISC_PTR(ShapeAnimation, g_PppCurrentHeapMgr->tbl[id]);
    t->shape = shapePacketAt((void *)t->animation, t->animation->frames[w->frame].offset);
    t->w[0] = t->w[1] = 0.0f;
    t->roll = 0;
    vu0m_scale(&t->axis[0], (const Vec4 *)base->m10, scale[0], 3);
    vu0m_scale(&t->axis[1], (const Vec4 *)base->m10 + 1, scale[1], 3);
}

static void trail_by_color(ScriptWork *base, ParticleTrailKey *ev, T6_PrEnt *ctx, int flags, void *secondMatrix)
{
    const s16 *c = SLOT_WORK(s16, base, ctx, 1);
    ParticleTrail *w = SLOT_WORK(ParticleTrail, base, ctx, 0);
    const int n = ev->copies - 1;
    Vec4 end;
    Trail t;
    int i;

    for (i = 0; i < 4; i++) {
        (&t.color.x)[i] = (c[i] * ppvMng->scale[i]) >> 19;
        (&end.x)[i] = (ev->color[i] * ppvMng->scale[i]) >> 19;
    }
    colors(&t, &end, n);
    trail_of(&t, base, w, ev->id);
    sizes(&t, 1.0f, ev->endScale, ev->spacing, n, 0);
    t.first = 1;
    draw_as(&t, flags, secondMatrix);
    trail(&t);
    particleTrailAdvanceFrame(w, &ev->rate, &t.animation->frames[w->frame], t.animation);
}

static void trail_by_gradient(ScriptWork *base, ParticleGradientKey *ev, T6_PrEnt *ctx, int flags, void *secondMatrix)
{
    const float alpha = SLOT_WORK(s16, base, ctx, 1)[3] * (1.0f / 16384.0f);
    ParticleTrail *w = SLOT_WORK(ParticleTrail, base, ctx, 0);
    const int n = ev->copies - 1;
    Vec4 end;
    Trail t;
    int i;

    for (i = 0; i < 4; i++) {
        (&t.color.x)[i] = (ev->startColor[i] * ppvMng->scale[i]) >> 12;
        (&end.x)[i] = (ev->endColor[i] * ppvMng->scale[i]) >> 12;
    }
    t.color.w *= alpha, end.w *= alpha;
    colors(&t, &end, n);
    trail_of(&t, base, w, ev->id);
    sizes(&t, ev->startScale, ev->endScale, ev->spacing, n, 1);
    t.first = ev->drawFirst;
    draw_as(&t, flags, secondMatrix);
    trail(&t);
    particleTrailAdvanceFrame(w, &ev->rate, &t.animation->frames[w->frame], t.animation);
}

/* the draw flags of the keys that have some */
#define FLAGS(ev) (0x80 | ((ev)->flag800 ? 0x800 : 0) | ((ev)->flag400 ? 0x400 : 0))
#define SECOND(has) ((has) ? SLOT_WORK(void, base, ctx, 3) : 0)

void KeShpTrail_Draw(ScriptWork *base, ParticleTrailKey *ev, T6_PrEnt *ctx)
{
    if (ev->id != 0xFFFF) {
        trail_by_color(base, ev, ctx, 0x80, 0);
    }
}

void pppKeShpTailXDraw(ScriptWork *base, ParticleTrailKey *ev, T6_PrEnt *ctx)
{
    if (ev->id != 0xFFFF) {
        trail_by_color(base, ev, ctx, FLAGS(ev), SECOND(ev->secondMatrix));
    }
}

void KeShpTrailGrad_Draw(ScriptWork *base, ParticleGradientKey *ev, T6_PrEnt *ctx)
{
    if (ev->id != 0xFFFF) {
        trail_by_gradient(base, ev, ctx, 0x80, 0);
    }
}

void pppKeShpTail2XDraw(ScriptWork *base, ParticleGradientKey *ev, T6_PrEnt *ctx)
{
    if (ev->id != 0xFFFF) {
        trail_by_gradient(base, ev, ctx, FLAGS(ev), SECOND(ev->secondMatrix));
    }
}

/* ---------------------------------------------------------------- tails */

/* t->color and end are set, without the alpha of slot 1 */
static void tail(Trail *t, ScriptWork *base, const TailKey *ev, T6_PrEnt *ctx, Vec4 *end)
{
    const TailWork *w = SLOT_WORK(TailWork, base, ctx, 0);
    const float alpha = SLOT_WORK(s16, base, ctx, 1)[3] * (1.0f / 16384.0f), *scale = ppvMng->pose.scale;
    const int n = ev->count - 1;

    t->color.w *= alpha, end->w *= alpha;
    colors(t, end, n);
    sizes(t, ev->startScale, ev->endScale, ev->spacing, n, 1);
    vu0m_scale(&t->axis[0], (const Vec4 *)base->m10, scale[0], 3);
    vu0m_scale(&t->axis[1], (const Vec4 *)base->m10 + 1, scale[1], 3);
    t->points = w->points;
    t->at = w->index;
    t->last = TAIL_POINTS - 1;
    t->first = ev->drawFirst;
    t->shape = 0;
    t->animation = DISC_PTR(ShapeAnimation, g_PppCurrentHeapMgr->tbl[ev->animation]);
    t->time = w->time;
    t->seed = w->seed;
    t->variation = ev->scaleVariation;
    t->roll = ev->randomRoll;
    t->w[0] = vu0_regs.vf[2].f[3], t->w[1] = vu0_regs.vf[3].f[3];
    trail(t);
    vu0_regs.vf[2].f[3] = t->w[0], vu0_regs.vf[3].f[3] = t->w[1];
}

void KeShpRibbon_Draw(ScriptWork *base, TailKey *ev, T6_PrEnt *ctx)
{
    TailWork *w = SLOT_WORK(TailWork, base, ctx, 0);
    Vec4 end;
    Trail t;
    int i;

    if (g_pppUpdatePaused != 0 || ev->animation == 0xFFFF) {
        return;
    }
    for (i = 0; i < 4; i++) {
        (&t.color.x)[i] = ((s16)w->colors.start[i] * ppvMng->scale[i]) * (1.0f / 524288.0f);
        (&end.x)[i] = ((s16)w->colors.end[i] * ppvMng->scale[i]) * (1.0f / 524288.0f);
    }
    draw_as(&t, 0x80, 0);
    tail(&t, base, ev, ctx, &end);
    w->time += ev->rate;
}

void pppKeShpTail3XDraw(ScriptWork *base, TailMatrixKey *ev, T6_PrEnt *ctx)
{
    TailWork *w = SLOT_WORK(TailWork, base, ctx, 0);
    Vec4 end;
    Trail t;
    int i;

    if (ev->tail.animation == 0xFFFF) {
        return;
    }
    for (i = 0; i < 4; i++) {
        (&t.color.x)[i] = ((s16)w->colors.start[i] * ppvMng->scale[i]) >> 19;
        (&end.x)[i] = ((s16)w->colors.end[i] * ppvMng->scale[i]) >> 19;
    }
    draw_as(&t, 0x80 | (ev->enable800 ? 0x800 : 0) | (ev->enable400 ? 0x400 : 0), SECOND(ev->useSlot3));
    tail(&t, base, &ev->tail, ctx, &end);
    if (g_pppUpdatePaused == 0) {
        w->time += ev->tail.rate;
    }
}
