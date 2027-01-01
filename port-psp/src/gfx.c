/* DMA chains, VIF1 codes, GIF packets, the GS registers, and screen primitives (menus, effects) for the GE. */
#include "../game/include/gfx_face.h"
#include "gfx_int.h"
#include "launcher.h"
#include "lent.h"
#include "plan.h"
#include "ge_dump.h"
#include "shot.h"
#include "ui.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

struct GfxStats gfx_stats;
uint64_t gs[0x64];
uint32_t gs_version = 1, gs_textures, gs_blends;

#ifdef GFX_TRACE
FILE *gfx_trace;
#endif

void gfx_init(void)
{
    plan_init();
    ge_init();
    mem_init();
    gs[R_PRMODECONT] = 1;
}

void gfx_quiet(void) /* all that was begun is drawn: the memory does not change any more */
{
    ge_flush();
    ge_sync();
}

void gfx_forget(void)
{
    ge_flush();
    vu1_forget();
    ge_sync();
    text_forget();
    mem_forget();
}

/* ---------------------------------------------------------------- screen primitives */

typedef struct { float u, v; uint32_t c; float x, y, z; } Vertex;
typedef struct { float x, y, z, u, v, q; uint32_t c; int f; } Point; /* GS pixels; u, v in texels (times q if q is used) */

static Point s_points[3];
static int s_pointCount;
static Vertex *s_batch;
static int s_text, s_textSet; /* the batch has characters of text.c, with these palettes */
static int s_batchCount, s_batchPrim, s_batchCtx, s_batchState, s_batchSpace, s_batchAlpha, s_batchPasses;
#define BATCH 768
#define STRIPS 4 /* s_batchPrim: 0 = triangles, 1 = sprites, 2 = lines, 3 = points, or strips of s_batchStrip vertices */
static int s_batchStrip;
#define COLUMNS 32 /* the most sprites that are made of one */

static void flush(void)
{
    static const uint8_t type[5] = { GU_TRIANGLES, GU_SPRITES, GU_LINES, GU_POINTS, GU_TRIANGLE_STRIP };
    int pass, i;

    if (s_batchCount) {
        ge_alpha = s_batchAlpha;
        if (s_text) {
            ge_text = text_texture(s_textSet);
            gs_version++, gs_textures++;
        }
        s_batchPasses = ge_state(s_batchCtx, s_batchState);
        TRACE("  draw kind %d x %d prim %x passes %d frame %llx test %llx alpha %llx tex0 %llx zbuf %llx; %.1f %.1f %.1f uv %.1f %.1f c %08x .. %.1f %.1f uv %.1f %.1f\n",
              s_batchPrim, s_batchCount, s_batchState, s_batchPasses, (unsigned long long)gs[R_FRAME + s_batchCtx], (unsigned long long)gs[R_TEST + s_batchCtx],
              (unsigned long long)gs[R_ALPHA + s_batchCtx], (unsigned long long)gs[R_TEX0 + s_batchCtx], (unsigned long long)gs[R_ZBUF + s_batchCtx], s_batch[0].x,
              s_batch[0].y, s_batch[0].z, s_batch[0].u, s_batch[0].v, (unsigned)s_batch[0].c, s_batch[s_batchCount - 1].x, s_batch[s_batchCount - 1].y,
              s_batch[s_batchCount - 1].u, s_batch[s_batchCount - 1].v);
        if (s_batchPasses) {
            ge_vertices_end(s_batch, s_batch + s_batchCount);
            ge_set(G_LIGHTING, 0);
            ge_set(G_CULL, 0);
            if (ge_small) {
                ge_small_space();
            } else if (s_batchSpace) {
                ge_view(0, 0);
                ge_projection(0, vu1_depth[0], vu1_depth[1]);
                ge_setf(G_TEXTURE_SCALE, 1), ge_setf(G_TEXTURE_SCALE + 1, 1);
                ge_setf(G_TEXTURE_OFFSET, 0), ge_setf(G_TEXTURE_OFFSET + 1, 0);
            }
        }
        for (pass = 0; pass < s_batchPasses + (s_batchPasses ? ge_alphaPasses : 0); pass++) {
            if (pass >= s_batchPasses) {
                ge_alpha_pass(pass - s_batchPasses);
            } else if (pass) {
                ge_second_pass();
            }
            ge_draw(type[s_batchPrim], s_batchSpace || ge_small ? V_SPACE : V_FLAT, sizeof(Vertex), s_batchPrim == STRIPS ? s_batchStrip : s_batchCount, s_batch, 0);
            for (i = s_batchStrip; s_batchPrim == STRIPS && i < s_batchCount; i += s_batchStrip) { /* the GE goes on behind the last vertex */
                ge_put(G_PRIM, GU_TRIANGLE_STRIP << 16 | s_batchStrip);
            }
        }
        gfx_stats.vertices += s_batchCount;
        gfx_stats.prims++;
        if (s_text) {
            ge_text = 0;
            gs_version++, gs_textures++;
        }
    }
    s_batchCount = s_text = 0;
}

void ge_flush(void)
{
    if (s_batchCount) {
        flush();
    }
    s_text = 0;
}

static void put(const Point *p, uint32_t c, int textured, int fst)
{
    Vertex *v = s_batch + s_batchCount++;
    uint32_t a = c >> 24;
    float u = p->u, t = p->v;

    if (textured) {
        a = (a * ge_alphaScale >> 8) + ge_alphaAdd;
        if (!fst) {
            u /= p->q;
            t /= p->q;
        }
        u = u * ge_uv[0] + ge_uv[2];
        t = t * ge_uv[1] + ge_uv[3];
    }
    if (a > 0x80 && ge_bright) { /* the GE's alpha ends at 1 */
        uint32_t r = (c & 255) * a >> 7, g = (c >> 8 & 255) * a >> 7, b = (c >> 16 & 255) * a >> 7;

        c = (r > 255 ? 255 : r) | (g > 255 ? 255 : g) << 8 | (b > 255 ? 255 : b) << 16;
    }
    v->c = (c & 0xFFFFFF) | (a >= 0x80 ? 0xFF000000 : a << 25);
    if (s_batchSpace) {
        float w = 1 / p->q;

        v->u = textured ? u / ge_texture->w : 0;
        v->v = textured ? t / ge_texture->h : 0;
        v->x = p->x * w;
        v->y = p->y * w;
        v->z = w;
    } else {
        v->u = u;
        v->v = t;
        v->x = p->x * SCALE_X + SCALE_X / 2; /* see ge_projection */
        v->y = p->y * SCALE_Y + SCALE_Y / 2;
        v->z = p->z * gfx_depth_unit;
    }
}

/* the fog of a primitive that is not in the 3D view: only its color can get it */
static uint32_t fog_color(uint32_t c, int f, int textured)
{
    uint32_t to = textured ? 0 : (uint32_t)gs[R_FOGCOL];
    int r = (c & 255) * f + (to & 255) * (255 - f), g = (c >> 8 & 255) * f + (to >> 8 & 255) * (255 - f), b = (c >> 16 & 255) * f + (to >> 16 & 255) * (255 - f);

    return (c & 0xFF000000) | r / 255 | g / 255 << 8 | b / 255 << 16;
}

static inline float up(float x) /* ceilf */
{
    float r;

    __asm__("ceil.w.s %0, %1\n\tcvt.s.w %0, %0" : "=f"(r) : "f"(x));
    return r;
}

/* One axis of a textured sprite. The PS2 reads its texture at whole pixels, the last time one step before the end of the coordinates. The
 * PSP's pixels lie between those, the last one up to a step further: in a font there is the next character. So the sprite's edges go to the
 * PSP's pixels, and the middles of its first and last pixel read inside of what the PS2 reads. 0 = no pixel */
static int fit(float *x0, float *x1, float *u0, float *u1, float scale)
{
    const float one = 1 / scale, slope = (*u1 - *u0) / (*x1 - *x0), start = *u0 - *x0 * slope;
    const float lo = up(*x0), hi = up(*x1) - 1, from = up(*x0 * scale + scale / 2 - 0.5f), to = up(*x1 * scale + scale / 2 - 0.5f);
    float a = (from + 0.5f) * one - 0.5f, b = (to - 0.5f) * one - 0.5f, half;

    if (!(to > from)) {
        return 0;
    }
    a = a > hi ? hi : a, b = b > hi ? hi : b;
    a = a < lo ? lo : a, b = b < lo ? lo : b;
    half = to - from > 1 ? (b - a) / (to - from - 1) / 2 : 0;
    *u0 = start + (a - half) * slope, *u1 = start + (b + half) * slope;
    *x0 = from * one - 0.5f, *x1 = to * one - 0.5f;
    return 1;
}

/* Half of an upright rectangle (the menus' labels and icons are pairs of triangles)? Then its edges are fitted like a sprite's. 0 = no pixel */
#define LOWEST(a, b, c) ((a) < (b) ? (a) < (c) ? (a) : (c) : (b) < (c) ? (b) : (c))
#define HIGHEST(a, b, c) ((a) > (b) ? (a) > (c) ? (a) : (c) : (b) > (c) ? (b) : (c))
static int fit_half(Point *p)
{
    float x0 = LOWEST(p[0].x, p[1].x, p[2].x), x1 = HIGHEST(p[0].x, p[1].x, p[2].x), y0 = LOWEST(p[0].y, p[1].y, p[2].y), y1 = HIGHEST(p[0].y, p[1].y, p[2].y),
          u[2] = { -1, -1 }, v[2] = { -1, -1 }, l = x0, t = y0;
    int i;

    if (!(x1 > x0) || !(y1 > y0)) {
        return 1;
    }
    for (i = 0; i < 3; i++) {
        int right = p[i].x == x1, low = p[i].y == y1;

        if ((!right && p[i].x != x0) || (!low && p[i].y != y0) || (u[right] >= 0 && u[right] != p[i].u) || (v[low] >= 0 && v[low] != p[i].v)) {
            return 1;
        }
        u[right] = p[i].u, v[low] = p[i].v;
    }
    if (u[0] < 0 || u[1] < 0 || v[0] < 0 || v[1] < 0) {
        return 1;
    }
    if (!fit(&x0, &x1, &u[0], &u[1], SCALE_X) || !fit(&y0, &y1, &v[0], &v[1], SCALE_Y)) {
        return 0;
    }
    for (i = 0; i < 3; i++) {
        int right = p[i].x != l, low = p[i].y != t;

        p[i].x = right ? x1 : x0, p[i].y = low ? y1 : y0, p[i].u = u[right], p[i].v = v[low];
    }
    return 1;
}

typedef struct { int x, y, u, v; uint32_t z, c; } __attribute__((aligned(16))) Corner; /* x, y, u, v: 1/16 */

/* a character of the menus' fonts: from text.c. returns 0 if it is something else. corner: two, with one texel for each pixel */
static int character(int prim, const Corner *corner)
{
    const uint32_t color = corner[1].c;
    int ctx = prim >> 9 & 1, state = prim & 0x3F0, drawn;
    uint64_t tex0 = gs_tex0(ctx);
    TextSprite t;
    Vertex *v;

    drawn = text_sprite(&t, tex0, BITS(tex0, 37, 14) != BITS(gs[R_TEX0 + ctx], 37, 14) /* so the game does it for edges only */, corner[0].x, corner[0].y, corner[1].x, corner[1].y,
                        corner[0].u, corner[0].v, color);
    if (drawn <= 0) {
        return drawn;
    }
    if (s_batchCount + 2 > BATCH || (s_batchCount && (!s_text || s_batchCtx != ctx || s_batchState != state || (t.set >= 0 && s_textSet >= 0 && t.set != s_textSet)))) {
        ge_flush();
    }
    if (!s_batchCount) {
        s_text = 1, s_textSet = -1;
        s_batchPrim = 1, s_batchCtx = ctx, s_batchState = state, s_batchSpace = 0, s_batchAlpha = color >> 24;
        s_batch = ge_vertices(BATCH * sizeof(Vertex));
    }
    s_textSet = t.set >= 0 ? t.set : s_textSet;
    v = s_batch + s_batchCount;
    v[0].u = t.u, v[0].v = t.v, v[0].x = t.x, v[0].y = t.y;
    v[1].u = t.u + t.w, v[1].v = t.v + t.h, v[1].x = t.x + t.w, v[1].y = t.y + t.h;
    v[0].z = v[1].z = (float)corner[1].z * gfx_depth_unit;
    v[0].c = v[1].c = (t.color & 0xFFFFFF) | (t.color >> 24 >= 0x80 ? 0xFF000000 : t.color >> 24 << 25);
    s_batchCount += 2;
    ge_vertices_end(s_batch, s_batch + s_batchCount);
    return 1;
}

/* Room for one more primitive in a batch of its kind (0 = triangles, 1 = sprites, 2 = lines, 3 = points), alpha: of its color. 0 = nothing is drawn */
static int open_batch(int kind, int prim, int space, uint32_t alpha)
{
    int ctx = prim >> 9 & 1;

    if (s_text || s_batchCount + COLUMNS * 2 > BATCH || (s_batchCount && (s_batchPrim != kind || s_batchCtx != ctx || s_batchState != (prim & 0x3F0) || s_batchSpace != space || (ge_small && s_batchAlpha != (int)alpha)))) {
        ge_flush();
    }
    if (!s_batchCount) {
        s_batchPrim = kind;
        s_batchCtx = ctx;
        s_batchState = prim & 0x3F0;
        s_batchSpace = space;
        ge_alpha = s_batchAlpha = alpha;
        s_batchPasses = ge_state(ctx, prim); /* put() needs its results */
        s_batch = ge_vertices(BATCH * sizeof(Vertex));
        ge_vertices_end(s_batch, s_batch);
    }
    return s_batchPasses;
}

static void primitive(int prim, const Point *a, const Point *b, const Point *c) /* c: 0 = sprite, line or (without b) point */
{
    int kind = c ? 0 : !b ? 3 : (prim & 7) == 6 ? 1 : 2, ctx = prim >> 9 & 1, textured = prim >> 4 & 1, fst = prim >> 8 & 1, space = 0;
    uint32_t ca = a->c, cb = b ? b->c : ca, cc = c ? c->c : cb;

    if (textured && !fst && c) { /* perspective: the texture coordinates of a flat primitive have one q */
        float lo = a->q < b->q ? a->q : b->q, hi = a->q > b->q ? a->q : b->q;

        lo = c->q < lo ? c->q : lo;
        hi = c->q > hi ? c->q : hi;
        space = lo > 0 && hi > lo * 1.02f && vu1_depth[1] != 0;
    }
    if (kind == 1 && (prim & 0x130) == 0x110 && b->x - a->x == b->u - a->u && b->y - a->y == b->v - a->v) {
        const Corner corner[2] = { { a->x * 16, a->y * 16, a->u * 16, a->v * 16, 0, 0 }, { b->x * 16, b->y * 16, 0, 0, b->z, cb } };

        if (character(prim, corner)) {
            return;
        }
    }
    if (!open_batch(kind, prim, space, cc >> 24)) {
        return;
    }
    if (!(prim & 8) || kind == 1) {
        ca = cb = cc;
    }
    if (ge_fogged && (a->f & (b ? b->f : 255) & (c ? c->f : 255)) != 255) {
        if (textured && (gs[R_FOGCOL] & 0xFFFFFF)) {
            gfx_note("fog on a textured 2D primitive: only its darkening, ALPHA", BITS(gs[R_ALPHA + ctx], 0, 8));
        }
        ca = fog_color(ca, a->f, textured);
        cb = b ? fog_color(cb, b->f, textured) : cb;
        cc = c ? fog_color(cc, c->f, textured) : cb;
    }
    if (kind == 1) {
        Point l = *a, r = *b;
        float t;

        l.z = r.z;
        l.q = r.q;
        if (l.x > r.x) { /* the GE turns the texture of a sprite whose corners lie in another order */
            t = l.x, l.x = r.x, r.x = t;
            t = l.u, l.u = r.u, r.u = t;
        }
        if (l.y > r.y) {
            t = l.y, l.y = r.y, r.y = t;
            t = l.v, l.v = r.v, r.v = t;
        }
        if (textured && ge_texture->picture && r.x - l.x > 64 && r.x - l.x <= 64 * COLUMNS) { /* columns that fit the GE's texture cache */
            Point m = r;
            float du = (r.u - l.u) / (r.x - l.x), at = l.x, x = l.x, u = l.u;

            for (; at < r.x; at += 64) {
                l.x = at, l.u = u + (at - x) * du;
                m.x = at + 64 < r.x ? at + 64 : r.x;
                m.u = l.u + (m.x - at) * du;
                put(&l, cb, 1, fst);
                put(&m, cb, 1, fst);
            }
        } else if (!textured || ge_texture->picture || ge_small || (fit(&l.x, &r.x, &l.u, &r.u, SCALE_X) && fit(&l.y, &r.y, &l.v, &r.v, SCALE_Y))) {
            put(&l, cb, textured, fst);
            put(&r, cb, textured, fst);
        }
    } else if (c && textured && fst && !ge_texture->picture && !ge_small) {
        Point p[3] = { *a, *b, *c };

        if (fit_half(p)) {
            put(&p[0], ca, 1, 1);
            put(&p[1], cb, 1, 1);
            put(&p[2], cc, 1, 1);
        }
    } else {
        put(a, ca, textured, fst);
        if (b) {
            put(b, cb, textured, fst);
        }
        if (c) {
            put(c, cc, textured, fst);
        }
    }
    ge_vertices_end(s_batch, s_batch + s_batchCount);
}

static void vertex(uint32_t x, uint32_t y, uint32_t z, int f, int noDraw)
{
    int prim = BITS(gs[R_PRMODECONT], 0, 1) ? gs[R_PRIM] : (gs[R_PRIM] & 7) | (gs[R_PRMODE] & 0x7F8), ctx = prim >> 9 & 1, need;
    uint64_t offset = gs[R_XYOFFSET + ctx], tex0 = gs[R_TEX0 + ctx];
    Point *p = &s_points[s_pointCount];
    static const uint8_t count[8] = { 1, 2, 2, 3, 3, 3, 2, 9 };

    if (gfx_skip) {
        return;
    }
    p->x = ((int)x - (int)BITS(offset, 0, 16)) * (1 / 16.0f);
    p->y = ((int)y - (int)BITS(offset, 32, 16)) * (1 / 16.0f);
    p->z = z;
    p->f = f;
    p->c = (uint32_t)gs[R_RGBAQ];
    if (prim & 0x100) {
        p->u = BITS(gs[R_UV], 0, 14) * (1 / 16.0f);
        p->v = BITS(gs[R_UV], 16, 14) * (1 / 16.0f);
        p->q = 1;
    } else {
        union { uint64_t l; float f[2]; } st = { gs[R_ST] }, q = { gs[R_RGBAQ] };

        p->u = st.f[0] * (1 << BITS(tex0, 26, 4));
        p->v = st.f[1] * (1 << BITS(tex0, 30, 4));
        p->q = q.f[1];
    }
    need = count[prim & 7];
    if (++s_pointCount < need) {
        return;
    }
    switch (prim & 7) {
    case 0:
        if (!noDraw) {
            primitive(prim, &s_points[0], 0, 0);
        }
        s_pointCount = 0;
        break;
    case 1: case 6:
        if (!noDraw) {
            primitive(prim, &s_points[0], &s_points[1], 0);
        }
        s_pointCount = 0;
        break;
    case 2:
        if (!noDraw) {
            primitive(prim, &s_points[0], &s_points[1], 0);
        }
        s_points[0] = s_points[1];
        s_pointCount = 1;
        break;
    case 3:
        if (!noDraw) {
            primitive(prim, &s_points[0], &s_points[1], &s_points[2]);
        }
        s_pointCount = 0;
        break;
    case 4:
        if (!noDraw) {
            primitive(prim, &s_points[0], &s_points[1], &s_points[2]);
        }
        s_points[0] = s_points[1];
        s_points[1] = s_points[2];
        s_pointCount = 2;
        break;
    case 5:
        if (!noDraw) {
            primitive(prim, &s_points[0], &s_points[1], &s_points[2]);
        }
        s_points[1] = s_points[2];
        s_pointCount = 2;
        break;
    default:
        s_pointCount = 0;
    }
}

/* ---------------------------------------------------------------- palettes */

/* The GS draws with its own copy of the palettes: TEX0 names an address in each write, but copies the colors only if its last field (CLD) says so.
 * Kept here is where each 16 colors of the copy came from: bits 37 to 55 of that TEX0, and which 16 of the 256. */
static uint32_t s_colors[32], s_colorsBase[2], s_colorsAll, s_colorsOwn; /* bit n of s_colorsOwn: s_colors[n] counts, otherwise n is a part of s_colorsAll */
#define COLORS_SET 0x80000000

/* the effects' models, see gfx_face.h */
int gfx_faces_perspective(void) { return BITS(gs[R_PRMODECONT], 0, 1) ? vu1_depth[1] != 0 : -1; }

void gfx_depth_of(float z, float perW)
{
    static float kept[2];
    static int own;

    if (s_batchSpace) {
        ge_flush();
    }
    if (!own) {
        kept[0] = vu1_depth[0], kept[1] = vu1_depth[1];
    }
    own = z != 0 || perW != 0;
    if (!own) {
        vu1_depth[0] = kept[0], vu1_depth[1] = kept[1];
    } else {
        vu1_depth[0] = perW != 0 ? z : z + 0.25f / gfx_depth_unit; /* a quarter of the GE's step: it cuts off what is below the point */
        vu1_depth[1] = perW != 0 ? perW : 1e-6f;                   /* 0 means that no depth is known */
    }
}

/* what the state of the GS, as ge_state made it, means for the vertices of faces */
static void faces_now(GfxFaces *f, int ctx, int textured, int space)
{
    const uint64_t offset = gs[R_XYOFFSET + ctx], tex0 = gs[R_TEX0 + ctx];

    f->at[0] = BITS(offset, 0, 16) * (1 / 16.0f), f->at[1] = BITS(offset, 32, 16) * (1 / 16.0f);
    f->textured = textured, f->fogged = ge_fogged, f->bright = ge_bright;
    f->alphaScale = ge_alphaScale, f->alphaAdd = ge_alphaAdd;
    f->fogColor = textured ? 0 : (uint32_t)gs[R_FOGCOL];
    if (textured) {
        float w = space ? 1.0f / ge_texture->w : 1, h = space ? 1.0f / ge_texture->h : 1;

        f->uv[0] = (1 << BITS(tex0, 26, 4)) * (1 / 4096.0f) * ge_uv[0] * w, f->uv[1] = (1 << BITS(tex0, 30, 4)) * (1 / 4096.0f) * ge_uv[1] * h;
        f->uv[2] = ge_uv[2] * w, f->uv[3] = ge_uv[3] * h;
    }
}

static int begin_faces(GfxFaces *f, int kind, int prim, uint32_t color, int space)
{
    int ctx = prim >> 9 & 1, textured = prim >> 4 & 1;

    gs[R_PRIM] = prim;
    s_pointCount = 0;
    if (s_text || s_batchCount + GFX_MOST > BATCH || (s_batchCount && (s_batchPrim != kind || s_batchCtx != ctx || s_batchState != (prim & 0x3F0) || s_batchSpace != space || (ge_small && s_batchAlpha != (int)(color >> 24))))) {
        ge_flush();
    }
    if (!s_batchCount) {
        s_batchPrim = kind;
        s_batchCtx = ctx;
        s_batchState = prim & 0x3F0;
        s_batchSpace = space;
        ge_alpha = s_batchAlpha = color >> 24;
        s_batchPasses = ge_state(ctx, prim);
        s_batch = ge_vertices(BATCH * sizeof(Vertex));
        ge_vertices_end(s_batch, s_batch);
    }
    if (!s_batchPasses) {
        return 0;
    }
    f->out = (GfxVertex *)(s_batch + s_batchCount);
    f->end = (GfxVertex *)(s_batch + BATCH - 6);
    faces_now(f, ctx, textured, space);
    return 1;
}

int gfx_faces_begin(GfxFaces *f, unsigned long long tag, unsigned int color, int space) { return begin_faces(f, 0, BITS(tag, 47, 11), color, space); }

void gfx_faces_end(const GfxFaces *f)
{
    s_batchCount = (Vertex *)f->out - s_batch;
    ge_vertices_end(s_batch, f->out);
}

int gfx_lod_grid; /* of the sphere grid, see game/src/game/abm/port_grid.c */

int gfx_batch_begin(GfxFaces *f, int kind, int corners, int prim, unsigned int color)
{
    if (kind == STRIPS && s_batchStrip != corners) {
        ge_flush();
        s_batchStrip = corners;
    }
    return begin_faces(f, kind, prim, color, 0);
}

void gfx_far_textures(int on)
{
    if (ge_distant != on) {
        ge_flush();
        ge_distant = on;
    }
}

static uint32_t colors_from(int at)
{
    return s_colorsOwn >> at & 1 ? s_colors[at] : s_colorsAll && at < 16 ? s_colorsAll | at << 19 : 0;
}

static void load_colors(uint64_t tex0)
{
    uint32_t from = BITS(tex0, 37, 19) | COLORS_SET, base = BITS(tex0, 37, 14);
    int cld = BITS(tex0, 61, 3), psm = BITS(tex0, 20, 6), at = BITS(tex0, 56, 5);

    if (cld == 0 || cld > 5) {
        return;
    }
    if (cld >= 4 && s_colorsBase[cld - 4] == base) {
        return;
    }
    if (cld >= 2) {
        s_colorsBase[cld & 1] = base;
    }
    if (psm == T8 || psm == T8H) {
        if (s_colorsAll == from && !(s_colorsOwn & 0xFFFF)) {
            return;
        }
        if (!s_text) {
            ge_flush();
        }
        s_colorsAll = from;
        s_colorsOwn &= ~0xFFFFu;
    } else if (psm == T4 || psm == T4HL || psm == T4HH) {
        if (colors_from(at) == from) {
            return;
        }
        if (!s_text) {
            ge_flush();
        }
        s_colors[at] = from;
        s_colorsOwn |= 1u << at;
    } else {
        return;
    }
    gs_version++;
    gs_textures++;
}

/* TEX0 with the place of the colors that the GS has instead of the place that is named */
uint64_t gs_tex0(int ctx)
{
    uint64_t tex0 = gs[R_TEX0 + ctx];
    uint32_t from = colors_from(BITS(tex0, 56, 5));

    if (from & COLORS_SET) {
        tex0 = (tex0 & 0x1FFFFFFFFFULL) | (uint64_t)(from & 0xFFFFFF) << 37;
    }
    return tex0;
}

/* ---------------------------------------------------------------- GS registers and GIF packets */

static void write_register(int r, uint64_t v)
{
    if (r >= 0x64) {
        return;
    }
    switch (r) {
    case R_PRIM:
        gs[r] = v;
        s_pointCount = 0;
        return;
    case R_XYZF2: case R_XYZF3:
        vertex(BITS(v, 0, 16), BITS(v, 16, 16), BITS(v, 32, 24), BITS(v, 56, 8), r == R_XYZF3);
        return;
    case R_XYZ2: case R_XYZ3:
        vertex(BITS(v, 0, 16), BITS(v, 16, 16), v >> 32, BITS(gs[R_FOG], 56, 8), r == R_XYZ3);
        return;
    case R_RGBAQ: case R_ST: case R_UV: case R_FOG:
        gs[r] = v;
        return;
    case R_TRXDIR:
        ge_flush();
        gs[r] = v;
        gs_version++;
        mem_transfer_start();
        return;
    case R_TEXFLUSH:
        return;
    case R_TEX2: case R_TEX2 + 1: /* format and CLUT of TEX0 */
        r = r - R_TEX2 + R_TEX0;
        v = (gs[r] & 0x0000001FFC0FFFFFULL) | (v & ~0x0000001FFC0FFFFFULL);
        load_colors(v);
        break;
    case R_TEX0: case R_TEX0 + 1:
        load_colors(v);
        break;
    }
    if (gs[r] != v) {
        if (s_batchCount && r < R_BITBLTBUF && !(s_text && (r >> 1 == R_TEX0 >> 1 || r >> 1 == R_CLAMP >> 1 || r >> 1 == R_TEX1 >> 1))) {
            ge_flush();
        }
        if (r >> 1 == R_FRAME >> 1) {
            ge_target(v);
        }
        gs[r] = v;
        gs_version += r < R_BITBLTBUF;
        gs_textures += (r >= R_TEX0 && r <= R_CLAMP_2) || r >> 1 == R_TEX1 >> 1;
        gs_blends += r >> 1 == R_ALPHA >> 1;
        TRACE("  reg %02x = %016llx\n", r, (unsigned long long)v);
    }
}

/* the texture's registers for a drawing of the map: TEX0_2 twice if the first brings all colors, see gfx_vu1.c */
void gs_map(uint64_t first, uint64_t last, uint64_t clamp)
{
    if (first != last) {
        write_register(R_TEX0_2, first);
    }
    write_register(R_TEX0_2, last);
    if (gs[R_CLAMP_2] != clamp) {
        write_register(R_CLAMP_2, clamp);
    }
}

/* ALPHA_2, too: the drawings of the map look at it for each state, so that it does not count as a change for them */
void gs_map_alpha(uint32_t v)
{
    gs[R_ALPHA + 1] = (v & 0xFF) | (uint64_t)(v >> 8) << 32;
    gs_version++, gs_textures++;
    ge_next_whole();
}

void gs_write(int r, uint64_t v)
{
    write_register(r, v);
}

void gfx_upload(uint64_t to, uint64_t place, uint64_t size, const void *data, int quadwords)
{
    gfx_sends++;
    gs[R_BITBLTBUF] = to, gs[R_TRXPOS] = place, gs[R_TRXREG] = size;
    write_register(R_TRXDIR, 0);
    mem_transfer(data, quadwords);
}

typedef struct { uint64_t registers; int loops, format, count, at, end, vertices; float q; } GifPath;
static GifPath s_path[4];

/* a packet of vertices only, without a register that lasts */
static int only_vertices(uint64_t registers, int count)
{
    int i, found = 0;

    for (i = 0; i < count; i++) {
        int r = registers >> i * 4 & 15;

        if (r == 0 || (r > 5 && r != 10 && r < 12) || r == 14) {
            return 0;
        }
        found |= r == 4 || r == 5 || r == 12 || r == 13;
    }
    return found;
}

/* What one round of a packet's registers holds: settings (A+D, TEX0, CLAMP), then corners with S, T, Q and a color, each with or without its own.
 * q: the ST whose Q counts. The GS keeps it until the next RGBAQ, so corners without a color of their own have the Q of the one before, whatever is in their ST. */
typedef struct { uint64_t registers; uint8_t count, settings, corners, ok, quad; struct { uint8_t st, q, color, place; } at[8]; } Shape;

static const Shape *find_shape(uint64_t registers, int count)
{
    static Shape shapes[8];
    static int next;
    Shape *s = shapes;
    int i, st = 255, q = 255, color = 255;

    for (i = 0; i < 8; i++, s++) {
        if (s->count == count && (uint32_t)s->registers == (uint32_t)registers && (uint32_t)(s->registers >> 32) == (uint32_t)(registers >> 32)) {
            return s;
        }
    }
    s = &shapes[next++ & 7];
    s->registers = registers;
    s->count = count, s->settings = s->corners = 0, s->ok = 1;
    for (i = 0; i < count; i++) {
        switch ((uint32_t)(registers >> i * 4) & 15) {
        case 1: color = i, q = st; break;
        case 2: st = i; break;
        case 4: case 5:
            if (color == 255 || s->corners == 8 || (st != 255 && q == 255)) {
                s->ok = 0;
            } else {
                s->at[s->corners].st = st, s->at[s->corners].q = q, s->at[s->corners].color = color, s->at[s->corners++].place = i;
            }
            break;
        case 6: case 7: case 8: case 9: case 14:
            s->ok &= st == 255 && color == 255 && s->corners == 0;
            s->settings++;
            break;
        default: s->ok = 0;
        }
    }
    s->ok &= s->corners != 0 || s->settings == count;
    s->quad = s->ok && s->corners == 4 && count == s->settings + 12;
    for (i = 0; i < 4 && s->quad; i++) { /* ST, RGBAQ, XYZF2 for each corner */
        s->quad = s->at[i].st == s->settings + i * 3 && s->at[i].color == s->at[i].st + 1 && s->at[i].place == s->at[i].st + 2 && ((uint32_t)(registers >> s->at[i].place * 4) & 15) == 4;
    }
    return s;
}

static inline uint32_t finish(const GfxFaces *f, uint32_t c, int fog) /* see put() */
{
    uint32_t a = c >> 24;

    c &= 0xFFFFFF;
    if (f->fogged && fog != 255) {
        c = fog_color(c, fog, f->textured);
    }
    if (f->textured) {
        a = (a * f->alphaScale >> 8) + f->alphaAdd;
    }
    if (a > 0x80 && f->bright) {
        uint32_t r = (c & 255) * a >> 7, g = (c >> 8 & 255) * a >> 7, b = (c >> 16 & 255) * a >> 7;

        c = (r > 255 ? 255 : r) | (g > 255 ? 255 : g) << 8 | (b > 255 ? 255 : b) << 16;
    }
    return c | (a >= 0x80 ? 0xFF000000 : a << 25);
}

typedef struct { float scale[4], add[4], uv[4]; } __attribute__((aligned(16))) Places; /* the vertices from the corners */

static void face_places(Places *p, const GfxFaces *f, int space)
{
    *p = (Places){ { SCALE_X, SCALE_Y, gfx_depth_unit, 0 }, { SCALE_X / 2 - f->at[0] * SCALE_X, SCALE_Y / 2 - f->at[1] * SCALE_Y, 0, 0 }, { 0, 0, 0, 0 } };
    if (f->textured) {
        memcpy(p->uv, f->uv, 16);
    }
    if (space) {
        p->add[0] = -f->at[0], p->add[1] = -f->at[1];
    }
}

/* C700, C710, C720 */
static inline void load_places(const Places *p)
{
    __asm__ volatile("lv.q C700, 0(%0)\n\tlv.q C710, 16(%0)\n\tlv.q C720, 32(%0)" : : "r"(p) : "memory");
}

static inline uint32_t packed(const uint32_t *c) { return (c[0] & 255) | (c[1] & 255) << 8 | (c[2] & 255) << 16 | c[3] << 24; }

/* the four corners of a strip, see Shape.quad. After load_places; without perspective */
static inline void quad(GfxFaces *f, const uint32_t *q, int smooth)
{
    Vertex *v = (Vertex *)f->out;
    uint32_t c[4], from = 0, last = 0;
    int i, fog = 0;

    for (i = 0; i < 4; i++, q += 12) { /* most have one color */
        const uint32_t is = packed(q + 4);
        const int far = q[11] >> 4 & 255;

        if (i == 0 || is != from || far != fog) {
            from = is, fog = far;
            last = finish(f, is, far);
        }
        c[i] = last;
    }
    q -= 48;
#define FOUR(a, b, c, d) a "\n\t" b "\n\t" c "\n\t" d "\n\t"
#define PLACED(column, o) "sv.s S0" column "0, " o "(%0)\n\tsv.s S0" column "1, 4+" o "(%0)\n\tsv.s S2" column "0, 12+" o "(%0)\n\tsv.s S2" column "1, 16+" o "(%0)\n\tsv.s S1" column "2, 20+" o "(%0)\n\t"
    __asm__ volatile(FOUR("lv.q C000, 0(%1)", "lv.q C010, 48(%1)", "lv.q C020, 96(%1)", "lv.q C030, 144(%1)") "vrcp.q C200, R002\n\t"
                     FOUR("lv.q C100, 32(%1)", "lv.q C110, 80(%1)", "lv.q C120, 128(%1)", "lv.q C130, 176(%1)")
                     FOUR("vscl.p C000, C000, S200", "vscl.p C010, C010, S201", "vscl.p C020, C020, S202", "vscl.p C030, C030, S203")
                     FOUR("vmul.p C000, C000, C720", "vmul.p C010, C010, C720", "vmul.p C020, C020, C720", "vmul.p C030, C030, C720")
                     FOUR("vus2i.p C200, C100", "vus2i.p C210, C110", "vus2i.p C220, C120", "vus2i.p C230, C130") /* the lower halves of x and y */
                     FOUR("vadd.p C000, C000, C722", "vadd.p C010, C010, C722", "vadd.p C020, C020, C722", "vadd.p C030, C030, C722")
                     FOUR("vi2f.q C200, C200, 19", "vi2f.q C210, C210, 19", "vi2f.q C220, C220, 19", "vi2f.q C230, C230, 19")
                     FOUR("mtv %2, S102", "mtv %3, S112", "mtv %4, S122", "mtv %5, S132") "vi2f.q R102, R102, 0\n\t" FOUR("vmov.s S201, S202", "vmov.s S211, S212", "vmov.s S221, S222", "vmov.s S231, S232") "vscl.q R102, R102, S702\n\t"
                     FOUR("vmul.p C200, C200, C700", "vmul.p C210, C210, C700", "vmul.p C220, C220, C700", "vmul.p C230, C230, C700")
                     FOUR("vadd.p C200, C200, C710", "vadd.p C210, C210, C710", "vadd.p C220, C220, C710", "vadd.p C230, C230, C710")
                     PLACED("0", "0") PLACED("1", "24") PLACED("2", "48") PLACED("1", "72") PLACED("2", "96") PLACED("3", "120")
                     : : "r"(v), "r"(q), "r"(BITS(q[10], 4, 24)), "r"(BITS(q[22], 4, 24)), "r"(BITS(q[34], 4, 24)), "r"(BITS(q[46], 4, 24)) : "memory");
    v[0].c = smooth ? c[0] : c[2], v[1].c = smooth ? c[1] : c[2], v[2].c = c[2];
    v[3].c = smooth ? c[1] : c[3], v[4].c = smooth ? c[2] : c[3], v[5].c = c[3];
    f->out += 6;
}

/* One round of sprites with S, T and Q. A sprite's two corners go through fit() for x and y at once. */
static void sprites(const GifPath *g, const Shape *s, const uint32_t *q, int prim)
{
    static const float same[20] __attribute__((aligned(16))) = { SCALE_X, SCALE_Y, SCALE_X, SCALE_Y, SCALE_X / 2, SCALE_Y / 2, SCALE_X / 2, SCALE_Y / 2, 0.5f, 0.5f, -0.5f, -0.5f,
                                                                 1 / SCALE_X, 1 / SCALE_Y, 1 / SCALE_X, 1 / SCALE_Y, 0.5f, 0.5f, 0.5f, 0.5f };
    const int ctx = prim >> 9 & 1;
    const uint64_t offset = gs[R_XYOFFSET + ctx], tex0 = gs[R_TEX0 + ctx];
    const int x = BITS(offset, 0, 16), y = BITS(offset, 32, 16);
    const float w = 1 << BITS(tex0, 26, 4), h = 1 << BITS(tex0, 30, 4);
    int k;

    for (k = 0; k < s->corners; k += 2) {
        const uint32_t *at[2] = { q + s->at[k].place * 4, q + s->at[k + 1].place * 4 }, *st[2] = { q + s->at[k].st * 4, q + s->at[k + 1].st * 4 };
        const int fogged = ((uint32_t)(g->registers >> s->at[k + 1].place * 4) & 15) == 4;
        const int fog = fogged ? (int)(at[1][3] >> 4 & 255) : (int)BITS(gs[R_FOG], 56, 8);
        const uint32_t z = fogged ? at[1][2] >> 4 & 0xFFFFFF : at[1][2];
        uint32_t c = packed(q + s->at[k + 1].color * 4);
        float last[4] __attribute__((aligned(16)));
        GfxFaces f;
        Vertex *v;
        int more;

        if (s->at[k + 1].q != s->at[k + 1].st) {
            memcpy(last, st[1], 8);
            last[2] = ((const float *)q)[s->at[k + 1].q * 4 + 2], last[3] = 0;
            st[1] = (const uint32_t *)last;
        }
        if (at[1][3] >> 15 & 1 || !open_batch(1, prim, 0, c >> 24)) {
            continue;
        }
        if (ge_texture->picture || ge_small) {
            Point p[2];
            int i;

            for (i = 0; i < 2; i++) {
                const float *from = (const float *)st[i];

                p[i] = (Point){ ((int)(at[i][0] & 0xFFFF) - x) * (1 / 16.0f), ((int)(at[i][1] & 0xFFFF) - y) * (1 / 16.0f), z, from[0] * w, from[1] * h, from[2], c, fog };
            }
            primitive(prim, &p[0], &p[1], 0);
            continue;
        }
        f.textured = 1, f.fogged = ge_fogged, f.bright = ge_bright, f.alphaScale = ge_alphaScale, f.alphaAdd = ge_alphaAdd;
        c = finish(&f, c, fog);
        v = s_batch + s_batchCount;
        /* C000: the corners, C010, C020: their S, T, Q; C500 to C530, C600: same, C610: the texture's size, C612, C620: the place in the GE's texture */
        __asm__ volatile("mtv %1, S000\n\tmtv %2, S001\n\tmtv %3, S002\n\tmtv %4, S003\n\tlv.q C010, 0(%5)\n\tlv.q C020, 0(%6)\n\tvi2f.q C000, C000, 4\n\tmtv %7, S610\n\tmtv %8, S611\n\t"
                         "lv.q C500, 0(%9)\n\tlv.q C510, 16(%9)\n\tlv.q C520, 32(%9)\n\tlv.q C530, 48(%9)\n\tlv.q C600, 64(%9)\n\tulv.q C620, 0(%10)\n\t"
                         "vmul.p C010, C010, C610\n\tvmul.p C020, C020, C610\n\tvsub.p C100, C002, C000\n\tvsub.p C102, C020, C010\n\tvone.q C230\n\t"
                         "vrcp.p C100, C100\n\tvmin.p C200, C000, C002\n\tvmax.p C202, C000, C002\n\tvmul.p C100, C102, C100\n\t" /* the way in the texture for a pixel */
                         "vf2iu.q C210, C200, 0\n\tvmul.q C220, C200, C500\n\tvmul.p C102, C000, C100\n\tvi2f.q C210, C210, 0\n\tvadd.q C220, C220, C510\n\t"
                         "vsub.p C102, C010, C102\n\tvsub.p C212, C212, C230\n\tvsub.q C220, C220, C600\n\tvf2iu.q C220, C220, 0\n\tvi2f.q C220, C220, 0\n\t" /* the PSP's pixels */
                         "vsub.p C110, C222, C220\n\tvadd.q C300, C220, C520\n\tvmin.s S112, S110, S111\n\tvmul.q C300, C300, C530\n\tvsub.p C110, C110, C230\n\tmfv %0, S112\n\t"
                         "vsub.q C300, C300, C600\n\tvmax.p C110, C110, C230\n\tvmin.p C300, C300, C212\n\tvmin.p C302, C302, C212\n\tvrcp.p C110, C110\n\tvmax.p C300, C300, C210\n\t"
                         "vmax.p C302, C302, C210\n\tvscl.p C110, C110, S600\n\tvsub.p C112, C302, C300\n\tvmul.p C110, C110, C112\n\tvrcp.s S022, S022\n\t"
                         "vsub.p C300, C300, C110\n\tvadd.p C302, C302, C110\n\tvscl.p C620, C620, S022\n\tvmul.p C300, C300, C100\n\tvmul.p C302, C302, C100\n\t"
                         "vadd.p C300, C300, C102\n\tvadd.p C302, C302, C102\n\tvmul.p C300, C300, C620\n\tvmul.p C302, C302, C620\n\tvadd.p C300, C300, C622\n\tvadd.p C302, C302, C622"
                         : "=r"(more) : "r"((int)(at[0][0] & 0xFFFF) - x), "r"((int)(at[0][1] & 0xFFFF) - y), "r"((int)(at[1][0] & 0xFFFF) - x), "r"((int)(at[1][1] & 0xFFFF) - y),
                           "r"(st[0]), "r"(st[1]), "r"(w), "r"(h), "r"(same), "r"(ge_uv) : "memory");
        if (more <= 0) { /* no pixel */
            continue;
        }
        __asm__ volatile("sv.s S300, 0(%0)\n\tsv.s S301, 4(%0)\n\tsv.s S220, 12(%0)\n\tsv.s S221, 16(%0)\n\tsv.s S302, 24(%0)\n\tsv.s S303, 28(%0)\n\tsv.s S222, 36(%0)\n\tsv.s S223, 40(%0)"
                         : : "r"(v) : "memory");
        v[0].c = v[1].c = c;
        v[0].z = v[1].z = z * gfx_depth_unit;
        s_batchCount += 2;
        ge_vertices_end(s_batch, v + 2);
    }
}

/* A strip of n corners without a texture, RGBAQ and XYZ2 in turn, as the bands of lightning are. 0 = not with these settings */
static int strip(const uint32_t *p, int n, int prim)
{
    static float now[16] __attribute__((aligned(16))); /* C700 to C730, from the settings of the batch */
    uint32_t others = 0;
    uint8_t *line, *end;
    Vertex *v;
    int i;

    for (i = 0; i < n; i++) {
        others |= p[i * 8 + 6] >> 16 | (i > 1 ? p[i * 8 + 7] : 0);
    }
    if (others & 0x8000 || n > BATCH) { /* some are not drawn */
        return 0;
    }
    if (s_text || !s_batchCount || s_batchPrim != STRIPS || s_batchStrip != n || s_batchCount + n > BATCH || s_batchCtx != (prim >> 9 & 1) || s_batchState != (prim & 0x3F0) || s_batchSpace) {
        GfxFaces f;

        ge_flush();
        if (!begin_faces(&f, STRIPS, prim, p[2 * 8 + 3] << 24, 0)) {
            return 1;
        }
        if (f.fogged) {
            return 0;
        }
        s_batchStrip = n;
        now[0] = SCALE_X, now[1] = SCALE_Y, now[2] = gfx_depth_unit, now[3] = 1;
        now[4] = SCALE_X / 2 - f.at[0] * SCALE_X, now[5] = SCALE_Y / 2 - f.at[1] * SCALE_Y, now[6] = f.bright ? 1 / 128.0f : 0;
        now[8] = now[9] = now[10] = 1, now[11] = 2; /* see finish() */
        now[12] = now[13] = now[14] = now[15] = 255;
    }
    v = s_batch + s_batchCount;
    s_batchCount += n;
    end = (uint8_t *)(s_batch + BATCH);
    for (line = (uint8_t *)(((uint32_t)v + 63) & ~63); line < (uint8_t *)(v + n) && line + 64 <= end; line += 64) { /* not read before they are written */
        __asm__ volatile("cache 0x18, 0(%0)" : : "r"(line) : "memory");
    }
    __asm__ volatile("lv.q C700, 0(%0)\n\tlv.q C710, 16(%0)\n\tlv.q C720, 32(%0)\n\tlv.q C730, 48(%0)" : : "r"(now) : "memory");
#define BOTH(a, b) a "\n\t" b "\n\t"
#define TWO(from, to) \
    __asm__ volatile(BOTH("lv.q C000, 0(%1)", "lv.q C100, 32(%1)") BOTH("lv.q C010, 16(%1)", "lv.q C110, 48(%1)") BOTH("vi2f.q C000, C000, 0", "vi2f.q C100, C100, 0") \
                     BOTH("vus2i.p C020, C010", "vus2i.p C120, C110") BOTH("vmul.s S030, S003, S712", "vmul.s S130, S103, S712") BOTH("vi2f.q C020, C020, 19", "vi2f.q C120, C120, 19") \
                     BOTH("vmax.s S030, S030, S703", "vmax.s S130, S130, S703") BOTH("vmov.s S021, S022", "vmov.s S121, S122") BOTH("vmul.q C000, C000, C720", "vmul.q C100, C100, C720") \
                     BOTH("vi2f.s S022, S012, 0", "vi2f.s S122, S112, 0") BOTH("vscl.t C000, C000, S030", "vscl.t C100, C100, S130") BOTH("vmul.t C020, C020, C700", "vmul.t C120, C120, C700") \
                     BOTH("vmin.q C000, C000, C730", "vmin.q C100, C100, C730") BOTH("vadd.p C020, C020, C710", "vadd.p C120, C120, C710") BOTH("vf2iz.q C000, C000, 23", "vf2iz.q C100, C100, 23") \
                     BOTH("vi2uc.q S000, C000", "vi2uc.q S100, C100") \
                     "sv.s S000, 8(%0)\n\tsv.s S020, 12(%0)\n\tsv.s S021, 16(%0)\n\tsv.s S022, 20(%0)\n\tsv.s S100, 32(%0)\n\tsv.s S120, 36(%0)\n\tsv.s S121, 40(%0)\n\tsv.s S122, 44(%0)" \
                     : : "r"(to), "r"(from) : "memory"); \
    (to)[0].u = (to)[0].v = (to)[1].u = (to)[1].v = 0
    for (i = 0; i + 1 < n; i += 2, p += 16) {
        TWO(p, v + i);
    }
    if (n & 1) {
        uint32_t one[16] __attribute__((aligned(16)));
        Vertex to[2];

        memcpy(one, p, 32), memcpy(one + 8, p, 32);
        TWO(one, to);
        v[i] = to[0];
    }
    ge_vertices_end(s_batch, v + n);
    return 1;
}

/* Four corners of a strip that are a rectangle with a picture of the GE's, as the blur of whole pictures: a sprite, which goes through the picture in columns.
 * Two large triangles take some ms, for they need another part of the picture in each line. Returns 0 if it is something else. */
static int whole_picture(const GifPath *g, const Shape *s, const uint32_t *q, int prim)
{
    const int ctx = prim >> 9 & 1;
    const uint64_t offset = gs[R_XYOFFSET + ctx], tex0 = gs[R_TEX0 + ctx];
    const float w = 1 << BITS(tex0, 26, 4), h = 1 << BITS(tex0, 30, 4);
    Point c[4];
    int k;

    if (BITS(tex0, 0, 14) >= 0x2E00) {
        return 0;
    }
    for (k = 0; k < 4; k++) {
        const uint32_t *at = q + s->at[k].place * 4;
        const float *st = (const float *)(q + s->at[k].st * 4);
        const int fogged = ((uint32_t)(g->registers >> s->at[k].place * 4) & 15) == 4;

        c[k] = (Point){ ((int)(at[0] & 0xFFFF) - (int)BITS(offset, 0, 16)) * (1 / 16.0f), ((int)(at[1] & 0xFFFF) - (int)BITS(offset, 32, 16)) * (1 / 16.0f),
                        fogged ? at[2] >> 4 & 0xFFFFFF : at[2], st[0] * w, st[1] * h, ((const float *)q)[s->at[k].q * 4 + 2], packed(q + s->at[k].color * 4),
                        fogged ? at[3] >> 4 & 255 : (int)BITS(gs[R_FOG], 56, 8) };
        if ((at[3] >> 15 & 1) != (k < 2) || c[k].q != c[0].q || c[k].c != c[0].c || c[k].f != c[0].f || c[k].z != c[0].z) {
            return 0;
        }
    }
    if (c[0].x != c[2].x || c[1].x != c[3].x || c[0].y != c[1].y || c[2].y != c[3].y || c[0].u != c[2].u || c[1].u != c[3].u || c[0].v != c[1].v || c[2].v != c[3].v) {
        return 0;
    }
    prim = (prim & ~7) | 6;
    if (open_batch(1, prim, 0, c[0].c >> 24) && !ge_texture->picture) {
        return 0;
    }
    primitive(prim, &c[0], &c[3], 0);
    return 1;
}

/* whole triangles, strips and sprites of a packed packet, without the registers in between. Returns the number of rounds it did */
static int rounds(const GifPath *g, const uint32_t *p, int prims)
{
    const Shape *s = find_shape(g->registers, g->count);
    GfxFaces f;
    Vertex old[3];
    int loop = 0, i, k, step = g->count * 4, together, prim, type, textured, smooth, fogged;

    if (!s->ok || (s->corners && (!prims || !BITS(gs[R_PRMODECONT], 0, 1) || s_pointCount))) {
        return 0;
    }
    together = s->settings ? 1 : g->loops; /* rounds without a change of the settings */
    for (; loop < g->loops; loop += together, p += step * together) {
        float lo = 3e38f, hi = -1;
        int space = 0, have = 0, open = 0, half = s->corners != 0 && ((uint32_t)(g->registers >> s->at[0].place * 4) & 15) == 4;

        for (i = 0; i < s->settings; i++) {
            const uint32_t *q = p + i * 4, *is;
            int r = (uint32_t)(g->registers >> i * 4) & 15;

            r = r == 14 ? (int)(q[2] & 0x7F) : r;
            if (r < 0x64) {
                is = (const uint32_t *)&gs[r];
                if (is[0] != q[0] || is[1] != q[1] || r == R_PRIM || r == R_TRXDIR || (r >= R_TEX0 && r <= R_TEX0_2) || r >> 1 == R_TEX2 >> 1) {
                    write_register(r, q[0] | (uint64_t)q[1] << 32);
                }
            }
        }
        if (!s->corners || gfx_skip) {
            continue;
        }
        prim = gs[R_PRIM], type = prim & 7, textured = prim >> 4 & 1, smooth = prim >> 3 & 1;
        if (type == 6 && textured && !(prim & 0x100) && !(s->corners & 1) && s->at[0].st != 255) {
            for (i = 0; i < together; i++) {
                sprites(g, s, p + i * step, prim);
            }
            continue;
        }
        if ((type != 3 && type != 4) || (textured && (prim & 0x100 || s->at[0].st == 255))) {
            return loop;
        }
        if (type == 4 && smooth && !textured && step == 8 && ((uint32_t)g->registers & 255) == 0x51 && together >= 3 && strip(p, together, prim)) {
            continue;
        }
        if (textured && type == 4 && s->corners == 4 && together == 1 && whole_picture(g, s, p, prim)) {
            continue;
        }
        if (textured && vu1_depth[1] != 0) {
            for (i = 0; i < together; i++) {
                for (k = 0; k < s->corners; k++) {
                    float q = *(const float *)&p[i * step + s->at[k].q * 4 + 2];

                    lo = q < lo ? q : lo, hi = q > hi ? q : hi;
                }
            }
            space = lo > 0 && (hi > lo * 1.02f || (hi > lo && s_batchCount && s_batchSpace));
        }
        if (s->quad && type == 4 && textured && !space) {
            Places places;

            for (i = 0; i < together; i++) { /* the first two corners draw nothing */
                const uint32_t *q = p + i * step + s->settings * 4;

                if (!(q[11] & q[23] & ~q[35] & ~q[47] & 0x8000)) {
                    break;
                }
            }
            if (i == together) {
                for (i = 0; i < together; i++) {
                    const uint32_t *q = p + i * step + s->settings * 4;

                    if (!open || f.out > f.end) {
                        if (open) {
                            gfx_faces_end(&f);
                        }
                        open = gfx_faces_begin(&f, (uint64_t)prim << 47, q[31], 0);
                        if (!open) {
                            break;
                        }
                        face_places(&places, &f, 0);
                        places.uv[0] *= 4096, places.uv[1] *= 4096;
                        load_places(&places);
                    }
                    quad(&f, q, smooth);
                }
                goto next;
            }
        }
        for (i = 0; i < together; i++) {
            const uint32_t *q = p + i * step;

            for (k = 0; k < s->corners; k++) {
                const uint32_t *at = q + s->at[k].place * 4, *color = q + s->at[k].color * 4;
                Vertex *v = &old[have];
                int fog = 255;
                float x, y;

                if (!open || f.out > f.end) {
                    if (open) {
                        gfx_faces_end(&f);
                    }
                    if (!gfx_faces_begin(&f, (uint64_t)prim << 47, (q + s->at[s->corners > 2 ? 2 : k].color * 4)[3] << 24, space)) {
                        goto next;
                    }
                    open = 1;
                    fogged = f.fogged;
                    f.uv[0] *= 4096, f.uv[1] *= 4096;
                }
                if (fogged) {
                    fog = half ? at[3] >> 4 & 255 : (int)BITS(gs[R_FOG], 56, 8);
                }
                v->c = finish(&f, (color[0] & 255) | (color[1] & 255) << 8 | (color[2] & 255) << 16 | color[3] << 24, fog);
                x = (int)(at[0] & 0xFFFF) * (1 / 16.0f) - f.at[0], y = (int)(at[1] & 0xFFFF) * (1 / 16.0f) - f.at[1];
                if (textured) {
                    const float *st = (const float *)(q + s->at[k].st * 4);
                    float w = 1 / ((const float *)q)[s->at[k].q * 4 + 2];

                    v->u = st[0] * w * f.uv[0] + f.uv[2];
                    v->v = st[1] * w * f.uv[1] + f.uv[3];
                    if (space) {
                        v->x = x * w, v->y = y * w, v->z = w;
                    }
                } else {
                    v->u = v->v = 0;
                }
                if (!space) {
                    v->x = x * SCALE_X + SCALE_X / 2, v->y = y * SCALE_Y + SCALE_Y / 2;
                    v->z = (float)(int)(half ? at[2] >> 4 & 0xFFFFFF : at[2] & 0x7FFFFFFF) * gfx_depth_unit;
                }
                if (++have == 3) {
                    if (!(at[3] >> 15 & 1)) {
                        Vertex *out = (Vertex *)f.out;

                        out[0] = old[0], out[1] = old[1], out[2] = old[2];
                        if (!smooth) {
                            out[0].c = out[1].c = out[2].c;
                        }
                        f.out += 3;
                    }
                    if (type == 4) {
                        old[0] = old[1], old[1] = old[2];
                        have = 2;
                    } else {
                        have = 0;
                    }
                }
            }
        }
    next:
        if (open) {
            gfx_faces_end(&f);
        }
    }
    return g->loops;
}

/* a face of the ordering table, see gfx_face.h */
static inline void face(GfxFaces *f, const GfxCorner *corner, int corners, int space, int smooth)
{
    Vertex *v = (Vertex *)f->out;
    int i;

    for (i = 0; i < corners; i++, corner++) {
        Vertex *to = v + (i == 3 ? 5 : i);

        __asm__ volatile("lv.q C000, 0(%0)\n\tlv.q C010, 16(%0)\n\tvmul.p C010, C010, C720\n\tvadd.p C010, C010, C722" : : "r"(corner) : "memory");
        if (space) {
            __asm__ volatile("vrcp.s S003, S003\n\tvadd.p C000, C000, C710\n\tvscl.p C000, C000, S003\n\tvmov.s S002, S003");
        } else {
            __asm__ volatile("vmul.t C000, C000, C700\n\tvadd.t C000, C000, C710");
        }
        __asm__ volatile("sv.s S010, 0(%0)\n\tsv.s S011, 4(%0)\n\tsv.s S000, 12(%0)\n\tsv.s S001, 16(%0)\n\tsv.s S002, 20(%0)" : : "r"(to) : "memory");
        to->c = finish(f, corner->c, corner->fog);
    }
    if (corners == 4) {
        v[3] = v[1], v[4] = v[2];
    }
    if (!smooth) {
        for (i = 0; i < corners * 2 - 2 - (corners == 3); i += 3) {
            v[i].c = v[i + 1].c = v[i + 2].c;
        }
    }
    f->out += corners == 4 ? 6 : 3;
}

/* GFX_FACES */
static void group_of_faces(const uint32_t *p)
{
    const int prim = p[1] & 0xFFFF, corners = p[1] >> 16, smooth = prim >> 3 & 1;
    const int space = prim & 0x10 && vu1_depth[1] != 0 && (p[3] & GFX_DEEP || (p[3] & GFX_ANY_DEPTH && s_batchCount && s_batchSpace));
    const GfxCorner *corner = (const GfxCorner *)(p + 4), *end = corner + corners * p[2];
    GfxFaces f;
    Places places;
    int open = 0;

    if (gfx_skip) {
        return;
    }
    for (; corner < end; corner += corners) {
        if (!open || f.out > f.end) {
            if (open) {
                gfx_faces_end(&f);
            }
            if (!gfx_faces_begin(&f, (uint64_t)prim << 47, corner[2].c, space)) {
                return;
            }
            open = 1;
            face_places(&places, &f, space);
            load_places(&places);
        }
        face(&f, corner, corners, space, smooth);
    }
    if (open) {
        gfx_faces_end(&f);
    }
}

/* What the colors need was with settings like these the last time: gfx_links_known */
typedef struct { uint32_t key[2]; float at[2]; int textured, fogged, alphaScale, alphaAdd, bright; uint32_t fogColor; } Known;
static Known s_known[128];

static Known *known_of(const GfxSettings *s, uint32_t *key)
{
    const uint32_t *w = (const uint32_t *)s, *end = w + 8;
    uint32_t a = 0, b = 0;

    for (; w < end; w++) {
        a = (a ^ *w) * 0x9E3779B1u;
        a ^= a >> 15;
        b = (b << 5 | b >> 27) + *w;
    }
    key[0] = a, key[1] = b | 1; /* 0 = none */
    return &s_known[a >> 7 & 127];
}

static void remember(const GfxSettings *s, const GfxFaces *f)
{
    uint32_t key[2];
    Known *k = known_of(s, key);

    *k = (Known){ { key[0], key[1] }, { f->at[0], f->at[1] }, f->textured, f->fogged, f->alphaScale, f->alphaAdd, f->bright, f->fogColor };
}

int gfx_links_known(const GfxSettings *s, GfxFaces *f)
{
    uint32_t key[2];
    const Known *k = known_of(s, key);

    if (k->key[0] != key[0] || k->key[1] != key[1]) {
        return 0;
    }
    f->at[0] = k->at[0], f->at[1] = k->at[1], f->textured = k->textured, f->fogged = k->fogged;
    f->alphaScale = k->alphaScale, f->alphaAdd = k->alphaAdd, f->bright = k->bright, f->fogColor = k->fogColor;
    return 1;
}

void *gfx_links_room(int bytes) { return ge_vertices_late(bytes); }
void gfx_links_written(const void *from, int bytes) { cache_out(from, bytes); }

static void sorted_face(const uint32_t *p)
{
    static GfxFaces f;
    static const GfxSettings *last;
    static const Vertex *batch;
    static uint32_t version;
    static int count;
    static Places places;
    const GfxSettings *s = (const GfxSettings *)p[1];
    const GfxCorner *corner = (const GfxCorner *)(p + 4);
    int corners = p[2], going = s == last && version == gs_version && s_batchCount == count && s_batch == batch, i, space = 0;

    if (gfx_skip) {
        return;
    }
    if (s->prim & 0x10 && vu1_depth[1] != 0) {
        float lo = corner[0].q, hi = lo;

        for (i = 1; i < corners; i++) {
            float q = corner[i].q;

            lo = q < lo ? q : lo, hi = q > hi ? q : hi;
        }
        space = lo > 0 && ((going && s_batchSpace) || hi > lo * 1.02f);
    }
    if (!going || f.out > f.end || space != s_batchSpace) {
        for (i = 0; i < 3; i++) {
            if (s->reg[i]) {
                write_register(s->reg[i], s->value[i][0] | (uint64_t)s->value[i][1] << 32);
            }
        }
        last = 0;
        if (!gfx_faces_begin(&f, (uint64_t)s->prim << 47, corner[2].c, space)) {
            return;
        }
        last = s, version = gs_version, batch = s_batch;
        remember(s, &f);
        face_places(&places, &f, space);
    }
    load_places(&places);
    face(&f, corner, corners, space, s->prim >> 3 & 1);
    gfx_faces_end(&f);
    count = s_batchCount;
}

/* n quadwords of a value and its register each. Most of them say what the register has already. */
static void write_registers(const uint32_t *p, int n)
{
    static const uint32_t acts[4] = { 1 << R_PRIM | 1 << R_XYZF2 | 1 << R_XYZ2 | 1 << R_TEX0 | 1 << R_TEX0_2 | 1 << R_XYZF3 | 1 << R_XYZ3 | 1 << R_TEX2 | 1 << (R_TEX2 + 1),
                                      0, 1 << (R_TRXDIR - 64), 0 }; /* these do something with the same value, too */
    const uint32_t *end = p + n * 4;

    for (; p < end; p += 4) {
        int r = p[2] & 0x7F;

        if (r >= 0x64 || (((const uint32_t *)&gs[r])[0] == p[0] && ((const uint32_t *)&gs[r])[1] == p[1] && !(acts[r >> 5] >> (r & 31) & 1))) {
            continue;
        }
        write_register(r, p[0] | (uint64_t)p[1] << 32);
    }
}

int gfx_texture_colors(unsigned long long tex0, unsigned int *known, unsigned int *colors)
{
    const Texture *t;
    int bits, across, down, i, k, x, y;

    write_register(R_TEX0, tex0); /* it brings the palette */
    t = mem_texture(gs_tex0(0), 0);
    if (*known == t->serial) {
        return 0;
    }
    *known = t->serial;
    bits = t->format == GU_PSM_T4 ? 4 : t->format == GU_PSM_T8 ? 8 : t->format == GU_PSM_8888 ? 32 : 16;
    across = t->w / 16, down = t->h / 16;
    for (i = 0; i < 256; i++) {
        uint32_t sum[3] = { 0, 0, 0 };

        for (y = (i >> 4) * down; y < ((i >> 4) + 1) * down; y++) {
            for (x = (i & 15) * across; x < ((i & 15) + 1) * across; x++) {
                const int at = x * bits >> 3;
                const uint8_t *p = t->data + (y >> 3) * (t->stride * bits & ~7) + (at >> 4) * 128 + (y & 7) * 16 + (at & 15);
                uint32_t c = bits == 4 ? t->clut[*p >> (x & 1) * 4 & 15] : bits == 8 ? t->clut[*p] : bits == 32 ? *(const uint32_t *)p : *(const uint16_t *)p;

                if (bits == 16) {
                    c = (c & 31) << 3 | (c >> 5 & 31) << 11 | (c >> 10 & 31) << 19;
                }
                for (k = 0; k < 3; k++) {
                    sum[k] += c >> k * 8 & 255;
                }
            }
        }
        k = across * down ? across * down : 1;
        colors[i] = sum[0] / k | sum[1] / k << 8 | sum[2] / k << 16;
    }
    return 1;
}

void gfx_registers(const unsigned int *writes, int n) { write_registers((const uint32_t *)writes, n); }

/* ---------------------------------------------------------------- the menus' packets */

/* as fit(), of both axes at once. out: x0, y0, x1, y1, u0, v0, u1, v1 for the GE. 0 = no pixel */
static __attribute__((noinline)) int fit_both(float *out, const Corner *a, const Corner *b)
{
    static const float same[20] __attribute__((aligned(16))) = { SCALE_X, SCALE_Y, SCALE_X, SCALE_Y, SCALE_X / 2, SCALE_Y / 2, SCALE_X / 2, SCALE_Y / 2, 0.5f, 0.5f, -0.5f, -0.5f,
                                                                 1 / SCALE_X, 1 / SCALE_Y, 1 / SCALE_X, 1 / SCALE_Y, 0.5f, 0.5f, 0.5f, 0.5f };
    int more;

    __asm__ volatile("lv.q C000, 0(%2)\n\tlv.q C010, 0(%3)\n\tlv.q C500, 0(%4)\n\tvi2f.q C000, C000, 4\n\tvi2f.q C010, C010, 4\n\tlv.q C510, 16(%4)\n\tlv.q C520, 32(%4)\n\t"
                     "vmov.p C020, C012\n\tvmov.p C012, C002\n\tvmov.p C002, C010\n\tvmov.p C010, C012\n\tlv.q C530, 48(%4)\n\tlv.q C600, 64(%4)\n\tulv.q C620, 0(%5)\n\t"
                     "vsub.p C100, C002, C000\n\tvsub.p C102, C020, C010\n\tvone.q C230\n\t"
                     "vrcp.p C100, C100\n\tvmin.p C200, C000, C002\n\tvmax.p C202, C000, C002\n\tvmul.p C100, C102, C100\n\t" /* the way in the texture for a pixel */
                     "vf2iu.q C210, C200, 0\n\tvmul.q C220, C200, C500\n\tvmul.p C102, C000, C100\n\tvi2f.q C210, C210, 0\n\tvadd.q C220, C220, C510\n\t"
                     "vsub.p C102, C010, C102\n\tvsub.p C212, C212, C230\n\tvsub.q C220, C220, C600\n\tvf2iu.q C220, C220, 0\n\tvi2f.q C220, C220, 0\n\t" /* the PSP's pixels */
                     "vsub.p C110, C222, C220\n\tvadd.q C300, C220, C520\n\tvmin.s S112, S110, S111\n\tvmul.q C300, C300, C530\n\tvsub.p C110, C110, C230\n\tmfv %0, S112\n\t"
                     "vsub.q C300, C300, C600\n\tvmax.p C110, C110, C230\n\tvmin.p C300, C300, C212\n\tvmin.p C302, C302, C212\n\tvrcp.p C110, C110\n\tvmax.p C300, C300, C210\n\t"
                     "vmax.p C302, C302, C210\n\tvscl.p C110, C110, S600\n\tvsub.p C112, C302, C300\n\tvmul.p C110, C110, C112\n\t"
                     "vsub.p C300, C300, C110\n\tvadd.p C302, C302, C110\n\tvmul.p C300, C300, C100\n\tvmul.p C302, C302, C100\n\t"
                     "vadd.p C300, C300, C102\n\tvadd.p C302, C302, C102\n\tvmul.p C300, C300, C620\n\tvmul.p C302, C302, C620\n\tvadd.p C300, C300, C622\n\tvadd.p C302, C302, C622\n\t"
                     "sv.q C220, 0(%1)\n\tsv.q C300, 16(%1)"
                     : "=r"(more) : "r"(out), "r"(a), "r"(b), "r"(same), "r"(ge_uv) : "memory");
    return more > 0; /* a float: not negative and not 0 */
}

/* four corners of a strip as in the menus' labels and icons: a rectangle, the second corner beside the first or below it */
static inline int upright(const Corner *c)
{
    const int turned = c[0].x == c[1].x;
    const Corner *side = c + 1 + turned, *below = c + 2 - turned, *end = c + 3;

    return c->x == below->x && side->x == end->x && c->y == side->y && below->y == end->y && c->x != end->x && c->y != end->y && c->u == below->u && side->u == end->u &&
           c->v == side->v && below->v == end->v;
}

/* the general way, for what seldom comes */
static void with_points(int prim, const Corner *corner, int n, int noDraw)
{
    Point p[4];
    int i;

    for (i = 0; i < n; i++) {
        p[i] = (Point){ corner[i].x * (1 / 16.0f), corner[i].y * (1 / 16.0f), corner[i].z, corner[i].u * (1 / 16.0f), corner[i].v * (1 / 16.0f), 1, corner[i].c, 255 };
    }
    if (!(noDraw >> (n == 4) & 1)) {
        primitive(prim, &p[0], &p[1], n > 2 ? &p[2] : 0);
    }
    if (n == 4 && !(noDraw & 1)) {
        primitive(prim, &p[1], &p[2], &p[3]);
    }
}

/* what one round of such a packet holds: settings, then the corners of one primitive, each with its texels and mostly a color somewhere before it */
typedef struct {
    uint32_t low, high;                 /* the packet's registers, 4 bits each */
    uint16_t prim;
    uint8_t count, rounds;              /* registers in a loop, rounds in them; 0 = it is something else */
    uint8_t need, settings, size;       /* corners of a primitive, settings before them, quadwords of a round */
    uint8_t color[4], uv[4], place[4];  /* bytes from the start of the round, 255 = none */
    uint8_t wide;                       /* XYZ2: z has 32 bits */
} Flat;

static __attribute__((noinline)) void read_flat(Flat *s, const uint32_t *tag, int count, int prim)
{
    static const uint8_t needs[8] = { 0, 2, 0, 3, 4, 0, 2, 0 };
    const uint64_t all = tag[2] | (uint64_t)tag[3] << 32, half = (1ULL << count * 2) - 1;
    const int need = needs[prim & 7];
    int i, n = count, color = 255, uv = 255, corners = 0, place = 0;

    s->low = tag[2], s->high = tag[3], s->prim = prim, s->count = count, s->need = need, s->rounds = 1, s->settings = 0;
    for (i = 0; i < n; i++) {
        corners += (all >> i * 4 & 14) == 4;
    }
    if (corners == need * 2 && count % 2 == 0 && (all & half) == (all >> count * 2 & half)) {
        s->rounds = 2, n = count / 2;
    }
    s->size = n;
    for (corners = i = 0; i < n; i++) {
        const int r = all >> i * 4 & 15;

        if (r == 1) {
            color = i * 16;
        } else if (r == 3) {
            uv = i * 16;
        } else if ((r == 4 || r == 5) && corners < need && (!corners || r == place)) {
            place = r;
            s->color[corners] = color, s->uv[corners] = uv, s->place[corners++] = i * 16;
        } else if (r == 14 && !corners && color == 255 && uv == 255) {
            s->settings++;
        } else {
            break;
        }
    }
    s->wide = place == 5;
    if (i < n || !need || corners != need || s->place[need - 1] != (n - 1) * 16 || prim & 0x20 || (prim & 0x10 && (!(prim & 0x100) || s->uv[0] == 255))) {
        s->rounds = 0;
    }
}

/* a register in it that is not a setting: gif() goes on in the middle of the packet. rounds: those that are left, i: in the round */
static __attribute__((noinline, cold)) void leave_flat(GifPath *g, const Flat *s, const uint32_t *tag, int rounds, int i)
{
    const int loops = tag[0] & 0x7FFF;

    rounds = loops * s->rounds - rounds;
    g->registers = tag[2] | (uint64_t)tag[3] << 32, g->count = s->count, g->format = 0, g->vertices = 0;
    g->loops = loops - rounds / s->rounds, g->at = rounds % s->rounds * s->size + i;
}

/* what the last corners left in the GS; Q is 1 without ST */
static inline void keep_last(const uint32_t *color, uint32_t now, const uint32_t *texel)
{
    if (color) {
        gs[R_RGBAQ] = now | (uint64_t)0x3F800000 << 32;
    }
    if (texel) {
        gs[R_UV] = (texel[0] & 0x3FFF) | (texel[1] & 0x3FFF) << 16;
    }
}

/* Lines, sprites, triangles and strips of 4 corners without a texture or with whole texels (UV), without fog, and settings: all menus and texts.
 * As many whole packets as follow each other. Returns the place behind them; what it does not know it leaves for gif(). */
static __attribute__((noinline)) const uint32_t *flat(GifPath *g, const uint32_t *p, const uint32_t *end)
{
    static Flat shapes[32];
    const uint32_t *color = 0, *texel = 0; /* the last ones */
    Corner corner[4];
    uint32_t last = 0, c = 0, now = gs[R_RGBAQ];
    int x0 = 0, y0 = 0, prim = -1, known = 0; /* known: the batch is open for prim, and f is filled */
    Flat *s = shapes;
    GfxFaces f;

    f.fogged = 0;
    while (p < end && (uint32_t)gs[R_PRMODECONT] & 1) {
        const uint32_t *tag = p;
        const int count = tag[1] >> 28 ? tag[1] >> 28 : 16, is = tag[1] >> 15 & 0x7FF;
        int rounds = tag[0] & 0x7FFF, need;

        if (tag[1] >> 26 & 3 || rounds * count >= (end - p) / 4) {
            break;
        }
        if (!(tag[1] >> 14 & 1)) { /* without PRIM: settings, or not from here */
            if (count > 7 || (tag[2] ^ 0xEEEEEEE) << (32 - count * 4)) {
                break;
            }
            keep_last(color, now, texel);
            write_registers(p + 4, rounds * count);
            color = texel = 0, now = gs[R_RGBAQ];
            p += rounds * count * 4 + 4;
            g->end = tag[0] >> 15 & 1;
            prim = -1;
            continue;
        }
        if (s->low != tag[2] || s->high != tag[3] || s->prim != is || s->count != count) { /* mostly it is as the one before */
            s = &shapes[((tag[2] ^ tag[3] * 5) + is * 16 + count) * 0x27D4EB2F >> 27];
            __asm__("" : "+r"(s)); /* not computed again each time */
            if (s->low != tag[2] || s->high != tag[3] || s->prim != is || s->count != count) {
                read_flat(s, tag, count, is);
            }
        }
        rounds *= s->rounds, need = s->need;
        if (!rounds || (need == 4 && rounds != 1)) {
            break;
        }
        gs[R_PRIM] = is;
        s_pointCount = 0;
        if (is != prim) {
            const uint32_t *offset = (const uint32_t *)&gs[R_XYOFFSET + (is >> 9 & 1)];

            prim = is, known = 0;
            x0 = offset[0] & 0xFFFF, y0 = offset[1] & 0xFFFF;
        }
        p += 4;
        do {
            Corner *at;
            Vertex *to;
            int i, noDraw = 0, first;

            for (i = 0; i < s->settings; i++) {
                const uint32_t *q = p + i * 4, *has;
                const int r = q[2] & 0x7F;

                if (r >= 0x64) {
                    continue;
                }
                has = (const uint32_t *)&gs[r];
                if (r < 6 || (r > 9 && r < 14) || r == R_PRMODECONT || r == R_PRMODE) { /* not a setting: gif() goes on in the middle of the packet */
                    leave_flat(g, s, tag, rounds, i);
                    p = q;
                    goto done;
                }
                if (has[0] != q[0] || has[1] != q[1] || r == R_TRXDIR || (r >= R_TEX0 && r <= R_TEX0_2) || r >> 1 == R_TEX2 >> 1) {
                    write_register(r, q[0] | (uint64_t)q[1] << 32);
                    known = 0;
                    if (r == R_XYOFFSET + (prim >> 9 & 1)) {
                        x0 = q[0] & 0xFFFF, y0 = q[1] & 0xFFFF;
                    }
                }
            }
            for (i = 0, at = corner; i < need; i++, at++) {
                const uint32_t *place = (const uint32_t *)((const char *)p + s->place[i]);

                if (s->color[i] != 255) {
                    color = (const uint32_t *)((const char *)p + s->color[i]);
                    now = (color[0] & 255) | (color[1] & 255) << 8 | (color[2] & 255) << 16 | color[3] << 24;
                }
                at->c = now;
                at->x = (int)(place[0] & 0xFFFF) - x0, at->y = (int)(place[1] & 0xFFFF) - y0, at->z = place[2] >> 4 & 0xFFFFFF;
                if (s->wide) {
                    at->z = place[2] >> 31 ? 0x7FFFFFFF : place[2];
                }
                noDraw = noDraw << 1 | (place[3] >> 15 & 1);
                if (prim & 0x10) {
                    texel = (const uint32_t *)((const char *)p + s->uv[i]);
                    at->u = texel[0] & 0x3FFF, at->v = texel[1] & 0x3FFF;
                }
            }
            p += s->size * 4;
            if (gfx_skip) {
                continue;
            }
            if ((prim & 0x17) == 0x16 && !(noDraw & 1) && corner[1].x - corner[0].x == corner[1].u - corner[0].u && corner[1].y - corner[0].y == corner[1].v - corner[0].v &&
                character(prim, corner)) {
                known = 0;
                continue;
            }
            first = need == 4 ? 2 : need - 1; /* the first corner that draws */
            if (!known || s_batchCount + COLUMNS * 2 > BATCH) {
                if (!open_batch(need > 2 ? 0 : (prim & 7) == 6 ? 1 : 2, prim, 0, corner[first].c >> 24)) {
                    continue;
                }
                f.textured = prim >> 4 & 1, f.bright = ge_bright, f.alphaScale = ge_alphaScale, f.alphaAdd = ge_alphaAdd;
                known = 1, last = corner[0].c, c = finish(&f, last, 255);
            }
            if (noDraw & (need == 4 ? 3 : 1) || ((prim & 0x10) && (ge_texture->picture || ge_small || (need == 2 ? (prim & 7) != 6 : need == 3 || !upright(corner))))) {
                with_points(prim, corner, need, noDraw);
                known = 0;
                continue;
            }
            for (at = corner; at < corner + need; at++) {
                if (at->c != last) {
                    last = at->c, c = finish(&f, last, 255);
                }
                at->c = c;
            }
            if (!(prim & 8) || (prim & 7) == 6) { /* one color for a primitive */
                for (i = 0; i < first; i++) {
                    corner[i].c = corner[first].c;
                }
            }
            to = s_batch + s_batchCount;
            if (prim & 0x10) {
                float fitted[8] __attribute__((aligned(16)));
                const int turned = corner[0].x == corner[1].x, right = corner[need - 1].x < corner[0].x ? 0 : 2, low = corner[need - 1].y < corner[0].y ? 0 : 2;

                if (!fit_both(fitted, corner, corner + need - 1)) {
                    continue;
                }
                for (i = 0; i < need; i++) {
                    const int x = need == 2 ? i * 2 : (turned ? i >> 1 : i & 1) ? right : 2 - right, y = need == 2 ? i * 2 : (turned ? i & 1 : i >> 1) ? low : 2 - low;
                    Vertex *o = to + (i == 3 ? 5 : i);

                    o->u = fitted[4 + x], o->v = fitted[5 + y], o->c = corner[i].c, o->x = fitted[x], o->y = fitted[1 + y];
                    o->z = (float)(int)corner[need == 2 ? 1 : i].z * gfx_depth_unit;
                }
            } else {
                if ((prim & 7) == 6) { /* upper left, lower right */
                    if (corner[1].x < corner[0].x) {
                        i = corner[0].x, corner[0].x = corner[1].x, corner[1].x = i;
                    }
                    if (corner[1].y < corner[0].y) {
                        i = corner[0].y, corner[0].y = corner[1].y, corner[1].y = i;
                    }
                    corner[0].z = corner[1].z;
                }
                for (i = 0; i < need; i++) {
                    Vertex *o = to + (i == 3 ? 5 : i);

                    o->u = o->v = 0, o->c = corner[i].c;
                    o->x = corner[i].x * (1 / 16.0f) * SCALE_X + SCALE_X / 2, o->y = corner[i].y * (1 / 16.0f) * SCALE_Y + SCALE_Y / 2, o->z = (float)(int)corner[i].z * gfx_depth_unit;
                }
            }
            if (need == 4) {
                to[3] = to[1], to[4] = to[2];
                if (!(prim & 8)) {
                    to[3].c = to[4].c = to[5].c;
                }
            }
            s_batchCount += need == 4 ? 6 : (prim & 0x17) == 6 && !ge_small ? ge_columns(to) : need;
        } while (--rounds);
        g->end = tag[0] >> 15 & 1;
    }
done:
    if (s_batchCount) {
        ge_vertices_end(s_batch, s_batch + s_batchCount);
    }
    g->q = 1;
    keep_last(color, now, texel);
    return p;
}

#define ADDRESS(p) ((const uint32_t *)((p) & 0x0FFFFFF0)) /* without the scratchpad bit and the EE's uncached areas */

unsigned int gfx_buckets[(GFX_BUCKETS + 31) / 32], gfx_table = GFX_NO_TABLE; /* see gfx_face.h */

/* the same tag, or the next one with packets (or the end) if it is an empty entry of the ordering tables */
static inline const uint32_t *next_used(const uint32_t *tag)
{
    uint32_t i = ((uint32_t)tag - gfx_table) >> 4, word = i >> 5, bits;

    if (i >= GFX_BUCKETS) {
        return tag;
    }
    for (bits = gfx_buckets[word] & ~0u << (i & 31); !bits; bits = gfx_buckets[++word]) {
    }
    return (const uint32_t *)(gfx_table + (word * 32 + __builtin_ctz(bits)) * 16);
}

/* the next tag that is no empty entry */
static inline const uint32_t *behind(const uint32_t *tag, uint32_t *empty)
{
    for (tag = next_used(ADDRESS(tag[1])); GFX_IS_EMPTY(tag[0]); tag = next_used(ADDRESS(tag[1]))) {
        ++*empty;
    }
    return tag;
}

static GeMade s_made[40]; /* the states of settings that were drawn before in this picture: GfxSettings.space >> 8 is the number + 1 */

/* the registers that a link's settings are made of, without a batch that waits. 1 = the state depends on nothing else */
static inline int link_registers(const GfxSettings *s)
{
    const int prim = s->prim, ctx = prim >> 9 & 1;
    int i, has = 0;

    for (i = 0; i < 3; i++) {
        const int r = s->reg[i];
        const unsigned int *v = s->value[i];
        uint32_t *is = (uint32_t *)&gs[r];

        if (r == R_TEX0 + ctx || r == R_CLAMP + ctx || r == R_ALPHA + ctx) {
            if (r == R_TEX0 + ctx) {
                const uint32_t loads = v[1] >> 29, psm = v[0] >> 20 & 63;

                if (loads) {
                    load_colors(v[0] | (uint64_t)v[1] << 32);
                }
                has |= loads == 1 || !(psm == T8 || psm == T4 || psm == T8H || psm == T4HL || psm == T4HH) ? 1 : 0;
            } else {
                has |= r == R_CLAMP + ctx ? 2 : 4;
            }
            if (is[0] != v[0] || is[1] != v[1]) {
                is[0] = v[0], is[1] = v[1];
                gs_version++;
                *(r == R_ALPHA + ctx ? &gs_blends : &gs_textures) += 1;
            }
        } else if (r) {
            write_register(r, v[0] | (uint64_t)v[1] << 32);
        }
    }
    return (has | (prim & 0x10 ? 0 : 3) | (prim & 0x40 ? 0 : 4)) == 7;
}

/* the whole way to the GE's state for them; returns the passes */
static __attribute__((noinline)) int link_state(GfxSettings *s, int alone)
{
    static int next;
    const int prim = s->prim, ctx = prim >> 9 & 1, textured = prim >> 4 & 1, passes = ge_state(ctx, prim & 0x3F0);
    GfxFaces f;

    if (!passes) {
        return 0;
    }
    faces_now(&f, ctx, textured, 1);
    if (!(s->space & 2)) { /* once is enough */
        s->space |= 2;
        remember(s, &f);
    }
    if (textured) { /* 32768 more in the vertices are 1 */
        const float one = s->space & 4 ? 8192 : 32768, u = f.uv[0] * one, v = f.uv[1] * one;

        ge_setf(G_TEXTURE_SCALE, u), ge_setf(G_TEXTURE_SCALE + 1, v);
        ge_setf(G_TEXTURE_OFFSET, s->scroll[0] * f.uv[0] + f.uv[2] - u), ge_setf(G_TEXTURE_OFFSET + 1, s->scroll[1] * f.uv[1] + f.uv[3] - v);
    }
    if (alone) {
        const int k = s->space >> 8 ? (s->space >> 8) - 1 : next++ % (int)(sizeof s_made / sizeof *s_made);

        s->space = (s->space & 255) | (k + 1) << 8;
        ge_remember(&s_made[k], s);
    }
    return passes;
}

/* GFX_LINK: all of them that follow each other in the ordering tables; those with the same settings at once. Returns the tag behind them */
static const uint32_t *links(const uint32_t *tag, uint32_t *empty)
{
    int space = -1, faces = 0, corners = 0;

    if (gfx_skip) {
        return behind(tag, empty);
    }
    ge_flush();
    s_pointCount = 0;
    do {
        GfxSettings *s = (GfxSettings *)tag[3];
        const uint32_t *t = tag;
        int pass, passes = 1, alone;

        if (s->frame != ge_frame) {
            gfx_note("faces of another picture", ge_frame - s->frame);
            tag = behind(tag, empty);
            continue;
        }
        alone = link_registers(s);
        gs[R_PRIM] = s->prim;
        ge_alpha = tag[0] & GFX_LINK_OPAQUE ? 0x80 : 0;
        if (!(s->space >> 8) || !ge_again(&s_made[(s->space >> 8) - 1], s)) {
            passes = link_state(s, alone);
        }
#ifdef GE_CHECK
        else { /* the same as by the whole way? */
            static uint32_t was[256], again;
            const Texture *t2 = ge_texture;
            const int values[5] = { ge_alphaScale, ge_alphaAdd, ge_bright, ge_fogged, alone };
            int k;

            memcpy(was, ge_now, sizeof was);
            ge_forget_state();
            link_state(s, 0);
            for (k = 0; k < 256; k++) {
                if (was[k] != ge_now[k] && was[k] != ~0u) {
                    host_log("links: command %02x was %06x, is %06x\n", k, (unsigned)was[k], (unsigned)ge_now[k]);
                }
            }
            if (t2 != ge_texture || values[0] != ge_alphaScale || values[1] != ge_alphaAdd || values[2] != ge_bright || values[3] != ge_fogged || !alone) {
                host_log("links: another texture or alpha\n");
            }
            if (!(++again & 255)) {
                host_log("links: %u states again\n", (unsigned)again);
            }
        }
#endif
        if (ge_small) {
            gfx_note("faces of a table for a small picture, FRAME", (uint32_t)gs[R_FRAME]);
            passes = 0;
        }
        if (passes && space != (s->space & 1)) {
            space = s->space & 1;
            ge_set(G_LIGHTING, 0);
            ge_set(G_CULL, 0);
            ge_view(0, 0);
            if (space) {
                ge_projection(0, vu1_depth[0], vu1_depth[1]);
            } else {
                ge_flat();
            }
            ge_set(G_VTYPE, GU_TEXTURE_16BIT | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D);
        }
        for (pass = 0; pass < passes || !pass; pass++) {
            if (pass) {
                ge_second_pass();
            }
            t = tag;
            do {
                if (passes) {
                    const int n = t[0] & GFX_LINK_QUAD ? 4 : 3;

                    ge_set(G_BASE, t[2] >> 8 & 0xF0000);
                    ge_put(G_VADDR, t[2]);
                    ge_put(G_PRIM, GU_TRIANGLE_STRIP << 16 | n);
                    corners += n;
                    if (!(++faces & 127)) {
                        ge_drawn();
                        ge_reserve(0);
                    }
                }
                t = behind(t, empty);
            } while (GFX_IS_LINK(t[0]) && t[3] == tag[3]);
        }
        gfx_stats.prims += passes != 0;
        tag = t;
    } while (GFX_IS_LINK(tag[0]));
    ge_drawn();
    gfx_stats.vertices += corners;
    return tag;
}

/* GFX_SHAPES: all such packets that follow each other in the ordering tables. Returns the tag behind them */
static const uint32_t *shapes(const uint32_t *tag, uint32_t *empty)
{
    const GfxShape *last = 0;
    uint32_t c = 0;
    GfxFaces f;
    Places places;
    int open = 0, prim = 0, hides = 0;

    do {
        const GfxShape *s = (const GfxShape *)(tag + 16), *end = s + tag[6];

        for (; s < end && !gfx_skip; s++) {
            Vertex *v;

            if (!last || last->tex0[0] != s->tex0[0] || last->tex0[1] != s->tex0[1] || last->alpha[0] != s->alpha[0] || last->alpha[1] != s->alpha[1] || prim != (int)tag[5]
                || (open && f.out > f.end)) {
                const uint32_t set[12] = { 5, 0, R_CLAMP, 0, s->tex0[0], s->tex0[1], R_TEX0, 0, s->alpha[0], s->alpha[1], R_ALPHA };
                const int same = open && last && last->tex0[0] == s->tex0[0] && last->tex0[1] == s->tex0[1] && prim == (int)tag[5]; /* often two ways to blend take turns */

                if (open) {
                    gfx_faces_end(&f);
                }
                write_registers(same ? set + 8 : set, same ? 1 : 3);
                prim = tag[5];
                if (s_batchStrip != 4) {
                    ge_flush();
                    s_batchStrip = 4;
                }
                open = begin_faces(&f, STRIPS, prim, s->c, 0);
                if (open) {
                    if (!same) {
                        face_places(&places, &f, 0);
                        places.uv[0] *= 4096, places.uv[1] *= 4096;
                    }
                    load_places(&places);
                    __asm__ volatile("vmov.p C702, C700\n\tvmov.p C712, C710\n\tvmov.p C730, C722\n\tvmov.p C732, C722\n\tvmov.p C722, C720");
                }
                last = 0;
                /* with no alpha nothing of it passes the test: sparks and smoke that come or go */
                hides = s_batchPasses == 1 && !ge_alphaPasses && ge_now[G_ALPHA_TEST] == 1 && (ge_now[G_ALPHA_FUNC] & 255) == GU_GREATER
                    && (!f.textured || (ge_now[G_TEXTURE_FUNC] & 255) == GU_TFX_MODULATE);
            }
            if (!open) {
                continue;
            }
            if (!last || last->c != s->c || last->fog != s->fog) {
                c = finish(&f, s->c, s->fog);
            }
            last = s;
            if (hides && !(c >> 24)) {
                continue;
            }
            v = (Vertex *)f.out;
            __asm__ volatile("lv.q C000, 16(%1)\n\tlv.q C100, 32(%1)\n\tvmul.q C000, C000, C720\n\tvus2i.p C200, C100\n\tvus2i.p C210, C102\n\tvadd.q C000, C000, C730\n\t"
                             "vi2f.q C200, C200, 19\n\tvi2f.q C210, C210, 19\n\tlv.q C010, 48(%1)\n\tvmul.q C200, C200, C700\n\tvmul.q C210, C210, C700\n\t"
                             "vadd.q C200, C200, C710\n\tvadd.q C210, C210, C710\n\t"
                             "sv.s S000, 0(%0)\n\tsv.s S001, 4(%0)\n\tsw %2, 8(%0)\n\tsv.s S200, 12(%0)\n\tsv.s S201, 16(%0)\n\tsv.s S010, 20(%0)\n\t"
                             "sv.s S002, 24(%0)\n\tsv.s S001, 28(%0)\n\tsw %2, 32(%0)\n\tsv.s S202, 36(%0)\n\tsv.s S203, 40(%0)\n\tsv.s S011, 44(%0)\n\t"
                             "sv.s S000, 48(%0)\n\tsv.s S003, 52(%0)\n\tsw %2, 56(%0)\n\tsv.s S210, 60(%0)\n\tsv.s S211, 64(%0)\n\tsv.s S012, 68(%0)\n\t"
                             "sv.s S002, 72(%0)\n\tsv.s S003, 76(%0)\n\tsw %2, 80(%0)\n\tsv.s S212, 84(%0)\n\tsv.s S213, 88(%0)\n\tsv.s S013, 92(%0)"
                             : : "r"(v), "r"(s), "r"(c) : "memory");
            f.out += 4;
        }
        tag = behind(tag, empty);
    } while (tag[4] == GFX_SHAPES && tag[0] >> 28 == 2);
    if (open) {
        gfx_faces_end(&f);
    }
    return tag;
}

static void gif(GifPath *g, const uint32_t *p, int n)
{
    while (n > 0) {
        if (g->loops == 0) { /* tag */
            uint64_t low = p[0] | (uint64_t)p[1] << 32;

            if (p[0] == GFX_FACE || p[0] == GFX_FACES) {
                int size = 1 + p[2] * 2;

                if (p[0] == GFX_FACE) {
                    sorted_face(p);
                } else {
                    size = 1 + (p[1] >> 16) * p[2] * 2;
                    group_of_faces(p);
                }
                p += size * 4;
                n -= size;
                continue;
            }
            if (n > 1 && p[1] >> 14 & 1 && (p[1] >> 15 & 0x110) != 0x10) { /* PRIM without a texture or with whole texels */
                const uint32_t *to = flat(g, p, p + n * 4);

                if (to != p) {
                    n -= (to - p) / 4;
                    p = to;
                    continue;
                }
            }
            g->loops = p[0] & 0x7FFF;
            g->end = p[0] >> 15 & 1;
            g->format = p[1] >> 26 & 3;
            g->count = p[1] >> 28 ? p[1] >> 28 : 16;
            g->registers = p[2] | (uint64_t)p[3] << 32;
            g->at = 0;
            g->q = 1;
            g->vertices = gfx_skip && g->format < 2 && only_vertices(g->registers, g->count);
            if (p[1] >> 14 & 1 && g->format == 0) {
                write_register(R_PRIM, BITS(low, 47, 11));
            }
            TRACE(" gif %d x %d format %d regs %llx prim %x\n", g->loops, g->count, g->format, (unsigned long long)g->registers, BITS(low, 47, 11));
            p += 4;
            n--;
            if (g->format == 0 && g->count == 1 && (p[-2] & 15) == 14 && g->loops <= n) {
                write_registers(p, g->loops);
                p += g->loops * 4;
                n -= g->loops;
                g->loops = 0;
            } else if (g->format == 0 && g->loops * g->count <= n && !g->vertices) {
                int done = rounds(g, p, p[-3] >> 14 & 1);

                g->loops -= done;
                p += done * g->count * 4;
                n -= done * g->count;
            }
            continue;
        }
        if (g->format >= 2) {
            int k = n < g->loops ? n : g->loops;

            mem_transfer(p, k);
            p += k * 4;
            n -= k;
            g->loops -= k;
            continue;
        }
        if (g->vertices) { /* nothing of this step is drawn */
            int left = g->loops * g->count - g->at, words = g->format ? (left + 1) / 2 : left;

            if (words <= n) {
                p += words * 4;
                n -= words;
                g->loops = 0;
                continue;
            }
        }
        if (g->format == 1) {
            int i;

            for (i = 0; i < 4 && g->loops; i += 2) {
                write_register((g->registers >> g->at * 4) & 15, p[i] | (uint64_t)p[i + 1] << 32);
                if (++g->at == g->count) {
                    g->at = 0;
                    g->loops--;
                }
            }
            p += 4;
            n--;
            continue;
        }
        switch ((uint32_t)(g->registers >> g->at * 4) & 15) {
        case 0: write_register(R_PRIM, p[0] & 0x7FF); break;
        case 1: {
            union { float f; uint32_t u; } q = { g->q };
            gs[R_RGBAQ] = (p[0] & 255) | (p[1] & 255) << 8 | (p[2] & 255) << 16 | (uint32_t)p[3] << 24 | (uint64_t)q.u << 32;
            break;
        }
        case 2:
            gs[R_ST] = p[0] | (uint64_t)p[1] << 32;
            g->q = *(const float *)&p[2];
            break;
        case 3: gs[R_UV] = (p[0] & 0x3FFF) | (p[1] & 0x3FFF) << 16; break;
        case 4: vertex(p[0] & 0xFFFF, p[1] & 0xFFFF, p[2] >> 4 & 0xFFFFFF, p[3] >> 4 & 255, p[3] >> 15 & 1); break;
        case 5: vertex(p[0] & 0xFFFF, p[1] & 0xFFFF, p[2], BITS(gs[R_FOG], 56, 8), p[3] >> 15 & 1); break;
        case 10: gs[R_FOG] = (uint64_t)(p[3] >> 4 & 255) << 56; break;
        case 14: write_register(p[2] & 0x7F, p[0] | (uint64_t)p[1] << 32); break;
        case 15: break;
        default: write_register((g->registers >> g->at * 4) & 15, p[0] | (uint64_t)p[1] << 32);
        }
        if (++g->at == g->count) {
            g->at = 0;
            g->loops--;
        }
        p += 4;
        n--;
    }
}

/* ---------------------------------------------------------------- VIF1 */

uint32_t vu1_mem[1024][4] __attribute__((aligned(64)));
int vu1_top;

static struct {
    int cl, wl, base, offset, tops, buffer, mode, mask;
    uint32_t row[4], col[4];
    int command, left;                                   /* words that the command still needs */
    int address, vectors, components, bits, isSigned, masked, cycle, carried; /* UNPACK */
    int programAt;
    uint32_t carry[4];
} s_vif;

static void unpack_vector(const uint8_t *p)
{
    uint32_t v[4], *d = vu1_mem[s_vif.address & 1023];
    int i, n = s_vif.components;

    if (s_vif.bits == 5) { /* V4-5 */
        int c = *(const uint16_t *)p;

        v[0] = (c & 31) << 3, v[1] = (c >> 5 & 31) << 3, v[2] = (c >> 10 & 31) << 3, v[3] = c >> 15 << 7;
    } else {
        for (i = 0; i < n; i++) {
            v[i] = s_vif.bits == 32 ? ((const uint32_t *)p)[i]
                 : s_vif.bits == 16 ? s_vif.isSigned ? (uint32_t)((const int16_t *)p)[i] : ((const uint16_t *)p)[i]
                                    : s_vif.isSigned ? (uint32_t)((const int8_t *)p)[i] : p[i];
        }
        if (n == 1) {
            v[1] = v[2] = v[3] = v[0];
        } else if (n == 2) {
            v[2] = v[0], v[3] = v[1]; /* what the hardware leaves there */
        } else if (n == 3) {
            v[3] = 0;
        }
    }
    if (s_vif.masked || s_vif.mode) {
        int m = s_vif.masked ? s_vif.mask >> (s_vif.cycle < 3 ? s_vif.cycle : 3) * 8 : 0;

        for (i = 0; i < 4; i++, m >>= 2) {
            switch (m & 3) {
            case 0: d[i] = s_vif.mode ? v[i] + s_vif.row[i] : v[i]; if (s_vif.mode == 2) s_vif.row[i] = d[i]; break;
            case 1: d[i] = s_vif.row[i]; break;
            case 2: d[i] = s_vif.col[s_vif.cycle < 3 ? s_vif.cycle : 3]; break;
            }
        }
    } else {
        d[0] = v[0], d[1] = v[1], d[2] = v[2], d[3] = v[3];
    }
    s_vif.address++;
    if (++s_vif.cycle >= s_vif.wl) { /* CL >= WL: skipping write */
        s_vif.cycle = 0;
        s_vif.address += s_vif.cl - s_vif.wl;
    }
}

/* data of an UNPACK; vectors can lie across two parts of the chain */
static void unpack(const uint32_t *p, int words)
{
    int size = s_vif.bits == 5 ? 2 : s_vif.bits * s_vif.components / 8, bytes = words * 4;
    const uint8_t *b = (const uint8_t *)p;

    if (s_vif.carried) {
        int k = size - s_vif.carried;

        k = k > bytes ? bytes : k;
        memcpy((uint8_t *)s_vif.carry + s_vif.carried, b, k);
        s_vif.carried += k;
        b += k;
        bytes -= k;
        if (s_vif.carried < size) {
            return;
        }
        s_vif.carried = 0;
        if (s_vif.vectors) {
            s_vif.vectors--;
            unpack_vector((uint8_t *)s_vif.carry);
        }
    }
    if (size == 16 && !s_vif.masked && !s_vif.mode && s_vif.cl == s_vif.wl) {
        int k = bytes / 16;

        k = k > s_vif.vectors ? s_vif.vectors : k;
        while (k > 0) {
            int at = s_vif.address & 1023, m = k < 1024 - at ? k : 1024 - at;

            memcpy(vu1_mem[at], b, m * 16);
            s_vif.address += m;
            s_vif.vectors -= m;
            b += m * 16;
            bytes -= m * 16;
            k -= m;
        }
    }
    for (; bytes >= size && s_vif.vectors; b += size, bytes -= size, s_vif.vectors--) {
        unpack_vector(b);
    }
    if (s_vif.vectors && bytes) {
        memcpy(s_vif.carry, b, bytes);
        s_vif.carried = bytes;
    }
}

static inline void copy_quadwords(void *to, const void *from, int n)
{
    const char *p = from, *end = p + n * 16;
    char *o = to;

    if ((uintptr_t)p & 15) {
        memcpy(to, from, n * 16);
        return;
    }
    for (; p < end; p += 16, o += 16) {
        __asm__ volatile("lv.q C000, 0(%0)\n\tsv.q C000, 0(%1)" : : "r"(p), "r"(o) : "memory");
    }
}

static void start_program(void)
{
    vu1_top = s_vif.tops;
    s_vif.buffer ^= 1;
    s_vif.tops = s_vif.base + (s_vif.buffer ? s_vif.offset : 0);
}

#define BEFORE_OTHERS() do { if (vu1_waits) vu1_late(); } while (0) /* see gfx_vu1.c */

extern unsigned char g_YiRenderWork[]; /* the map renderer's work: its palettes' packet begins with it */

static void vif(const uint32_t *p, int n)
{
    while (n > 0) {
        uint32_t code;
        int command, immediate, number;

        if (s_vif.left) {
            int k = n < s_vif.left ? n : s_vif.left;

            vu1_changed = 1;
            if (s_vif.command < 0x60 && s_vif.command != 0x20 && s_vif.command != 0x30 && s_vif.command != 0x31) {
                BEFORE_OTHERS();
            }
            if (s_vif.command >= 0x60) {
                unpack(p, k);
            } else if (s_vif.command == 0x50 || s_vif.command == 0x51) {
                if (k != 72 * 0x460 / 4 || p != (const uint32_t *)(g_YiRenderWork + 0x10) || s_path[2].loops || !mem_map_colors(p)) {
                    gif(&s_path[2], p, k >> 2);
                }
            } else if (s_vif.command == 0x4A) {
                vu1_program(s_vif.programAt, p, k >> 1);
                s_vif.programAt += k >> 1;
            } else {
                int i;

                for (i = 0; i < k; i++) {
                    if (s_vif.command == 0x20) {
                        s_vif.mask = p[i];
                    } else {
                        (s_vif.command == 0x30 ? s_vif.row : s_vif.col)[4 - s_vif.left + i] = p[i];
                    }
                }
            }
            s_vif.left -= k;
            p += k;
            n -= k;
            continue;
        }
        code = *p++;
        n--;
        if (!code) { /* NOP */
            continue;
        }
        command = code >> 24 & 0x7F;
        immediate = code & 0xFFFF;
        number = code >> 16 & 0xFF;
        s_vif.command = command;
        if (code == 0x6C0A8000) {
            int batches, used;

            BEFORE_OTHERS();
            vu1_changed = 1;
            used = vu1_static_batch((uint32_t *)p, n, &batches);

            if (used) {
                p += used;
                n -= used;
                start_program();
                if (!(batches & 1)) { /* it turns between two places */
                    start_program();
                }
                continue;
            }
        }
        if (code >> 24 == MAP_SHORT) {
            BEFORE_OTHERS();
            vu1_changed = 1;
            n -= (code & 0xFFFF) - 1;
            p += vu1_short_batch(p - 1) - 1;
            start_program();
            continue;
        }
        if (command == 0x6C && number && number * 4 <= n && !s_vif.mode && s_vif.cl == s_vif.wl) { /* UNPACK of whole quadwords that are all here */
            int at = (immediate & 1023) + (immediate >> 15 ? s_vif.tops : 0);

            if (at + number <= 1024) {
                copy_quadwords(vu1_mem[at], p, number);
                vu1_changed = 1;
                s_vif.carried = 0;
                p += number * 4;
                n -= number * 4;
                continue;
            }
        } else if (command == 0x50 && immediate && immediate * 4 <= n) { /* DIRECT, the same */
            BEFORE_OTHERS();
            gif(&s_path[2], p, immediate);
            p += immediate * 4;
            n -= immediate * 4;
            continue;
        }
        TRACE("vif %08x at %p\n", (unsigned)code, p - 1);
        switch (command) {
        case 0x00: case 0x07: case 0x10: case 0x11: case 0x13: case 0x04: break; /* NOP, MARK, FLUSH*, ITOP */
        case 0x06: break; /* MSKPATH3 */
        case 0x01: s_vif.cl = immediate & 255, s_vif.wl = immediate >> 8; break;
        case 0x02: s_vif.offset = immediate & 1023, s_vif.buffer = 0, s_vif.tops = s_vif.base; break;
        case 0x03: s_vif.base = immediate & 1023; break;
        case 0x05: s_vif.mode = immediate & 3; break;
        case 0x14: case 0x15: BEFORE_OTHERS(); start_program(); vu1_call(immediate); break;
        case 0x17: BEFORE_OTHERS(); start_program(); vu1_continue(); break;
        case 0x20: s_vif.left = 1; break;
        case 0x30: case 0x31: s_vif.left = 4; break;
        case 0x4A: s_vif.left = (number ? number : 256) * 2; s_vif.programAt = immediate; break;
        case 0x50: case 0x51: s_vif.left = (immediate ? immediate : 65536) * 4; break;
        default:
            if (command >= 0x60) {
                int vl = command & 3, components = (command >> 2 & 3) + 1, size;

                s_vif.bits = vl == 0 ? 32 : vl == 1 ? 16 : vl == 2 ? 8 : 5;
                s_vif.components = components;
                s_vif.vectors = number ? number : 256;
                s_vif.isSigned = !(immediate >> 14 & 1);
                s_vif.masked = command >> 4 & 1;
                s_vif.address = (immediate & 1023) + (immediate >> 15 ? s_vif.tops : 0);
                s_vif.cycle = s_vif.carried = 0;
                size = s_vif.bits == 5 ? 16 : s_vif.bits * components;
                s_vif.left = (s_vif.vectors * size + 31) / 32;
            } else {
                gfx_note("VIF code", code);
            }
        }
    }
}

/* ---------------------------------------------------------------- DMA */

void gfx_data(int channel, const void *data, int quadwords)
{
    gfx_sends++;
    gfx_stats.gifPackets++;
    TRACE("%s data %p, %d\n", channel == 1 ? "VIF" : "GIF", data, quadwords);
    if (channel == 1) {
        vif(data, quadwords * 4);
    } else {
        gif(&s_path[3], data, quadwords);
    }
}

typedef struct { const uint32_t *next; const uint32_t *stack[2]; int depth; } Chain;

/* one of a DMA tag: a whole packet of the map goes to vu1_node */
static inline void packet(const uint32_t *data, int quadwords)
{
    if (quadwords > 5 && data[0] == 0x11000000 && data[2] == 0x14000000 && !s_vif.left && vu1_node((uint32_t *)data, quadwords)) { /* its VIF codes: */
        s_vif.cl = s_vif.wl = 1, s_vif.mode = 0;
        s_vif.row[0] = data[5], s_vif.row[1] = data[6], s_vif.row[2] = data[7], s_vif.row[3] = data[8];
        start_program();
    } else {
        vif(data, quadwords * 4);
    }
}

/* one tag and its data; 0 = that was the end */
static int step(Chain *c, int channel, int tte)
{
    const uint32_t *tag = c->next, *data = tag + 4, *next;
    int quadwords = tag[0] & 0xFFFF, id = tag[0] >> 28 & 7, more = 1;

    next = data + quadwords * 4;
    switch (id) {
    case 0: data = ADDRESS(tag[1]); next = tag + 4; more = 0; break;                       /* refe */
    case 1: break;                                                                          /* cnt */
    case 2: next = ADDRESS(tag[1]); break;                                                  /* next */
    case 3: case 4: data = ADDRESS(tag[1]); next = tag + 4; break;                          /* ref, refs */
    case 5: c->stack[c->depth++ & 1] = next; next = ADDRESS(tag[1]); break;                 /* call */
    case 6: if (c->depth) next = c->stack[--c->depth & 1]; else more = 0; break;            /* ret */
    case 7: more = 0; break;                                                                /* end */
    }
    gfx_stats.tags++;
    TRACE("tag %d at %p: %d from %p\n", id, tag, quadwords, data);
    if (channel == 1) {
        if (tte && (tag[2] | tag[3] | s_vif.left)) { /* nearly always two NOPs */
            vif(tag + 2, 2);
        }
        packet(data, quadwords);
    } else {
        gif(&s_path[3], data, quadwords);
    }
    c->next = next;
    return more;
}

void gfx_chain(int channel, const void *tag, int tte)
{
    Chain c = { tag, { 0, 0 }, 0 };
    uint32_t empty = 0;

    gfx_sends++;
    do { /* the game sorts its packets with a table of 4096 tags: most of them only lead to the next one */
        c.next = next_used(c.next);
        while (GFX_IS_EMPTY(c.next[0]) && (!tte || !(c.next[2] | c.next[3] | s_vif.left))) {
            c.next = next_used(ADDRESS(c.next[1]));
            empty++;
        }
        while (channel != 1 && c.next[0] >> 28 == 2) {
            if (GFX_IS_LINK(c.next[0])) {
                c.next = links(c.next, &empty);
            } else if (c.next[4] == GFX_SHAPES) {
                c.next = shapes(c.next, &empty);
            } else {
                break;
            }
        }
    } while (step(&c, channel, tte));
    prof_count[COUNT_EMPTY] += empty;
    BEFORE_OTHERS();
}

/* The figures' chain comes in pieces. A tag's data lies behind it or somewhere else, so each piece is complete. */
void gfx_mfifo(uintptr_t packet, int quadwords)
{
    Chain c = { (const uint32_t *)packet, { 0, 0 }, 0 };
    const uint32_t *end = c.next + quadwords * 4;

    gfx_sends++;
    gfx_stats.vif++;
    while (c.next >= (const uint32_t *)packet && c.next < end) {
        if (!step(&c, 1, 1)) {
            break;
        }
    }
    BEFORE_OTHERS();
}

/* ---- the map's objects without a chain, see game/include/gfx_map.h */
void gfx_map_begin(void)
{
    gfx_sends++;
    gfx_stats.vif++;
}

void gfx_map_matrix(const void *data)
{
    vif(data, 20);
}

void gfx_map_tint(const float add[4], const float scale[4])
{
    memcpy(vu1_mem[6], scale, 16), memcpy(vu1_mem[7], add, 16);
    vu1_changed = 1;
}

void gfx_map_object(void *data, unsigned quadwords, const unsigned constants[4])
{
    memcpy(vu1_mem[5], constants, 16);
    packet(data, quadwords);
}

void gfx_map_end(void)
{
    BEFORE_OTHERS();
}

void gfx_mfifo_reset(void) {}

void gfx_store(const uint64_t *registers, void *destination) { ge_flush(); mem_store(registers, destination); }

/* ---------------------------------------------------------------- frames */

void gfx_idle(int state) /* the game waits for the next frame's time: 1 = from now on, 2 = only for the next blank, 0 = no more */
{
    static ProfMark since;
    static uint32_t start;

    if (state == 1) {
        since = prof_begin();
        start = host_time_us();
        prof_idling = 1;
        lent_rest(1);
    } else if (state == 0) {
        lent_rest(0);
        prof_idling = 0;
        prof_end(PROF_IDLE, since);
        gfx_stats.idleTime += host_time_us() - start;
    } else {
        ge_show_next();
    }
}

int gfx_drawn = 1;

void gfx_display(uint64_t pmode, uint64_t dispfb, uint64_t display, uint64_t bgcolor)
{
    static struct GfxStats last;
    static uint32_t reported;
    uint32_t now;
    ProfMark wait;

    (void)pmode; (void)display; (void)bgcolor;
    ge_flush();
    ge_kick();
    mem_frame();
    wait = prof_begin();
    if (!ge_goes_on()) {
        ge_sync();
    }
    gfx_stats.waitTime += prof_end(PROF_GE_WAIT, wait);
    if (gfx_drawn) {
        ge_show(BITS(dispfb, 0, 9) * 32);
    } else {
        ge_show_nothing();
    }
#ifdef EDGE_CHECK
    edge_depth();
#endif
    ge_frame++;
    ge_depth_next();
#ifdef EDGE_CHECK
    edge_report();
#endif
    ge_late_over();
    gs_version++;
    prof_frame();
    osd_step(gfx_drawn);
    shot_step();
    ge_dump_step();
    gfx_drawn = 1;
    debug_frame();
    launcher_frame();
#ifdef GFX_TRACE
    if (gfx_trace) {
        fclose(gfx_trace);
        gfx_trace = 0;
        host_log("trace written\n");
    }
    if (debug_trace) {
        char path[280];

        snprintf(path, sizeof path, "%sgfx.txt", host_dir());
        gfx_trace = fopen(path, "w");
    }
#endif
    gfx_stats.frames++;
    now = host_time_us();
    if (gfx_stats.frames - last.frames >= 60 || now - reported > 4000000) {
        uint32_t n = gfx_stats.frames - last.frames;

#define EACH(field) (unsigned)((gfx_stats.field - last.field) / n)
        host_log("frame %u: %u us (idle %u, uploads %u, textures %u, GE wait %u), each: %u tags, %u draws, %u vertices, %u uploads (%u KB), %u textures (%u KB), "
                 "%u unknown\n", (unsigned)gfx_stats.frames, (unsigned)((now - reported) / n), EACH(idleTime), EACH(uploadTime), EACH(textureTime), EACH(waitTime),
                 EACH(tags), EACH(prims), EACH(vertices), EACH(uploads), EACH(uploadBytes) >> 10, EACH(textures), EACH(textureBytes) >> 10,
                 (unsigned)(gfx_stats.unknown - last.unknown));
#undef EACH
        last = gfx_stats;
        reported = now;
    }
}

/* a GIF packet in VU1's memory (XGKICK): up to its end tag, or the first quadwords of one */
void gfx_run_header(const uint32_t *tag, int quadwords)
{
    GifPath *g = &s_path[1];
    int whole = quadwords > 512;

    if (tag[1] >> 14 == 1 << 14 && (tag[2] & 15) == 14 && (int)(tag[0] & 0x7FFF) + 1 == quadwords) { /* only registers with their numbers */
        write_registers(tag + 4, tag[0] & 0x7FFF);
        g->loops = 0;
        return;
    }
    g->loops = 0;
    if (!whole) {
        gif(g, tag, quadwords);
        g->loops = 0;
        return;
    }
    do {
        gif(g, tag, 1);
        tag = vu1_mem[((tag - vu1_mem[0]) / 4 + 1) & 1023];
    } while (--quadwords > 0 && !(g->loops == 0 && g->end));
}
