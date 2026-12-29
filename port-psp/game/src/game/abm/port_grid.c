/* The sphere grid's many small things (the original's functions are in abm_25AEB0.c): links, nodes, the dots around them and the light on them go to
 * the renderer as vertices, all of a kind in one drawing, instead of a GIF packet for each. And what the grid leaves out when one zooms out, by the
 * player's setting "Sphere Grid LOD": at a quarter of the size a node has 8 pixels, and the five lines of a link lie on top of each other. */
#include "common.h"
#include "ffx/gs_regs.h"
#include "ffx/gs_prim.h"
#include "ffx/gs_env.h"
#include "ffx/model_draw.h"
#include "abm_vu0.h"
#include "ffx/particle_abm_ext.h"
#include "ffx/particle_light.h"
#include "ffx/particle_tables.h"
#include "gfx_face.h"

#define SCALE_X (480 / 512.0f) /* as in src/gfx_int.h */
#define SCALE_Y (272 / 416.0f)
#define PLANE_X 2048.0f /* the middle of the picture on the GS's plane */
#define PLANE_Y 2048.0f
#define ICONS 130
#define NODES 1024

extern u8 g_AbmapNodeHaloModel[];
extern u32 g_AbmapNodeMarkerLitColors[], g_AbmapNodeMarkerUnlitColors[];
extern s32 g_AbmapNodeMarkerPulseBright;
extern int gfx_lod_grid; /* 0 = off, 1 = high quality, 2 = medium, 3 = low */
typedef struct { u32 edge, core, glow, accent, unused10; } AbmLinkPalette;
extern AbmLinkPalette g_AbmapPlayerLinkPalettes[];
extern float eff_sin_t[];

/* ---------------------------------------------------------------- how much is left out */

/* 0 = nothing, 1, 2 = most. The zoom steps are 1, 0.5 and 0.25; between them the size changes smoothly. */
int port_grid_step(void)
{
    static const float from[4][2] = { { 0, 0 }, { 0.375f, 0 }, { 0.75f, 0.375f }, { 2, 0.75f } }; /* by the setting: smaller than this */
    const float *f = from[gfx_lod_grid & 3], size = lpamng->scale[0];

    return size < f[1] ? 2 : size < f[0];
}

/* The background's textures may be read from their smaller copies: that is less noise and a fraction of the GE's time */
int port_grid_far(void) { return gfx_lod_grid != 0; }

/* What the grid does without from a step on goes softly while the size changes: 128 = all is there */
static int left_of(int step)
{
    const int k = gfx_lod_grid - 3 + step; /* 0 = never, 1, 2 */
    const float size = lpamng->scale[0], gone = k == 2 ? 0.75f : 0.375f, left = (size - gone) * (k == 2 ? 512.0f : 1024.0f);

    return !gfx_lod_grid || k <= 0 ? 128 : left <= 0 ? 0 : left >= 128 ? 128 : (int)left;
}

/* The pattern that moves over the grid and shines through in the middle of the links: two pictures of the whole screen */
int port_grid_shine(void) { return left_of(2); }
void AbmapDrawGridMarks(void);
void port_grid_marks(void)
{
    if (port_grid_shine()) {
        gfx_far_textures(port_grid_far());
        AbmapDrawGridMarks();
        gfx_far_textures(0);
    }
}

/* ---------------------------------------------------------------- places and colors */

/* A point of the grid on the GS's plane: base + x * right + y * down, still times w */
typedef struct { float x, y, w; } Place;

static inline Place place_of(const float *m, float x, float y, float z)
{
    return (Place){ m[0] * x + m[4] * y + m[8] * z + m[12], m[1] * x + m[5] * y + m[9] * z + m[13], m[3] * x + m[7] * y + m[11] * z + m[15] };
}

static inline float sixteenth(float v) { return (float)(int)(v * 16.0f) * (1 / 16.0f); } /* as the GS has it */

static inline int beside(float x, float y, float margin) /* the picture; which sides */
{
    return (x < PLANE_X - 256 - margin) | (x > PLANE_X + 256 + margin) << 1 | (y < PLANE_Y - 208 - margin) << 2 | (y > PLANE_Y + 208 + margin) << 3;
}

/* The GE's color, as finish() in src/gfx.c makes it without fog */
static u32 color_for(const GfxFaces *f, u32 c)
{
    u32 a = c >> 24;

    if (f->textured) {
        a = (a * f->alphaScale >> 8) + f->alphaAdd;
    }
    if (a > 0x80 && f->bright) {
        u32 r = (c & 255) * a >> 7, g = (c >> 8 & 255) * a >> 7, b = (c >> 16 & 255) * a >> 7;

        c = (r > 255 ? 255 : r) | (g > 255 ? 255 : g) << 8 | (b > 255 ? 255 : b) << 16;
    }
    return (c & 0xFFFFFF) | (a >= 0x80 ? 0xFF000000 : a << 25);
}

static u32 product(u32 a, u32 b) /* 128 = 1 */
{
    u32 r = 0;
    int i;

    for (i = 0; i < 32; i += 8) {
        u32 v = (a >> i & 255) * (b >> i & 255) >> 7;

        r |= (v > 255 ? 255 : v) << i;
    }
    return r;
}

static void set_register(int number, u64 value)
{
    const u32 set[4] = { (u32)value, (u32)(value >> 32), number, 0 };

    gfx_registers(set, 1);
}

/* ---------------------------------------------------------------- links */

/* A link is five or seven lines of one pixel side by side, half a pixel from each other at the full size: AbmapDrawLink and AbmapDrawLinkStrip. The inner
 * ones and the middle, which comes last, have a depth that lets the moving pattern (AbmapDrawGridMarks) shine through: that is most of their light. Where
 * the pattern goes, its light at each end of a line goes to the line. */
#define MOST_LINES 7
static struct { GfxFaces f; int open, prim, drawn; float add[2], z[2]; } s_links;

static int links_open(int prim, u32 color)
{
    if (s_links.open) {
        gfx_faces_end(&s_links.f);
    }
    s_links.prim = prim;
    s_links.open = gfx_batch_begin(&s_links.f, GFX_LINES, 0, prim, color);
    s_links.add[0] = SCALE_X / 2 - s_links.f.at[0] * SCALE_X, s_links.add[1] = SCALE_Y / 2 - s_links.f.at[1] * SCALE_Y;
    s_links.z[0] = 0x1000 * gfx_depth_unit, s_links.z[1] = 0x3000 * gfx_depth_unit;
    return s_links.open;
}

void port_grid_links_end(void)
{
    if (s_links.open) {
        gfx_faces_end(&s_links.f);
    }
    s_links.open = 0;
    s_links.prim = -1;
}

typedef struct { float at[MOST_LINES][2]; int beside; u32 light; } Cut; /* the lines at one sample */

static struct { unsigned int known, colors[256]; int left; float at[2]; } s_shine; /* the pattern; 128 - port_grid_shine(); how far it has moved */
extern u8 g_AbmapGridShapeData[];

static void shine_now(void)
{
    s_shine.left = 128 - port_grid_shine();
    if (s_shine.left) {
        const u8 *shape = g_AbmapGridShapeData + *(const s16 *)(g_AbmapGridShapeData + 0x10);

        gfx_texture_colors(*(const u64 *)(shape + 0x10), &s_shine.known, s_shine.colors);
        s_shine.at[0] = (float)(lpamng->frameCounter & 0x1FF) * (1.0f / 256.0f) - 1.0f, s_shine.at[1] = 1.0f - s_shine.at[0]; /* as there, of both pictures */
    }
}

static inline u32 shine_at(float x, float y) /* twice on a cell of 256 units, the first of which begins at -2560, -2336 */
{
    const int u = (int)((x + 2560.0f) * (1 / 8.0f)), v = (int)((y + 2336.0f) * (1 / 8.0f)), a = (int)(s_shine.at[0] * 16.0f), b = (int)(s_shine.at[1] * 16.0f);
    const u32 one = s_shine.colors[(v + a & 15) << 4 | (u + a & 15)], two = s_shine.colors[(v + b + 8 & 15) << 4 | (u + b & 15)];
    const u32 sum = (one >> 1 & 0x7F7F7F) + (two >> 1 & 0x7F7F7F);

    return s_shine.left == 128 ? sum : ((sum & 0xFF00FF) * s_shine.left >> 7 & 0xFF00FF) | ((sum & 0xFF00) * s_shine.left >> 7 & 0xFF00);
}

static inline u32 brighter(u32 c, u32 light) /* the alpha stays */
{
    const u32 low = (c & 0x7F7F7F) + (light & 0x7F7F7F), high = (c ^ light) & 0x808080, over = ((c & light) | ((c | light) & low)) & 0x808080;

    return (c & 0xFF000000) | (low ^ high) | (over >> 7) * 255;
}

static inline int cut(Cut *c, const AbmLinkSample *s, int all, u32 lines, const float *screen, const float *clip)
{
    const Place p = place_of(screen, s->point.x, s->point.y, 0);
    float x, y, q;
    int k;

    if (p.w <= 0) {
        return 0;
    }
    q = 1 / p.w;
    x = p.x * q, y = p.y * q;
    if (!(x >= 0 && x <= 4096 && y >= 0 && y <= 4096)) {
        return 0;
    }
    c->beside = beside(x, y, 8);
    c->light = s_shine.left ? shine_at(s->point.x, s->point.y) : 0;
    x = sixteenth(x), y = sixteenth(y);
    for (k = 0; k < 2; k++) { /* to the right and to the left */
        const float *side = k ? &s->point.leftX : &s->point.rightX;
        float dx, dy;
        int i;

        if (!(lines & (k ? 0x2A : 0x15) & ((1 << (all - 1)) - 1))) {
            continue;
        }
        dx = (clip[0] * side[0] + clip[4] * side[1] + clip[12]) * q, dy = (clip[1] * side[0] + clip[5] * side[1] + clip[13]) * q;
        for (i = k; i < all - 1; i += 2, dx += dx, dy += dy) {
            if (lines >> i & 1) {
                c->at[i][0] = (x + sixteenth(dx)) * SCALE_X + s_links.add[0], c->at[i][1] = (y + sixteenth(dy)) * SCALE_Y + s_links.add[1];
            }
        }
    }
    c->at[all - 1][0] = x * SCALE_X + s_links.add[0], c->at[all - 1][1] = y * SCALE_Y + s_links.add[1];
    return 1;
}

void port_grid_links_begin(void)
{
    s_links.open = 0;
    s_links.prim = -1;
    if (!gfx_skip) {
        shine_now();
    }
}

/* all: 5 or 7 lines; colors: of each */
void port_grid_link(const int *colors, int all, int prim, const AbmLinkSample *s, int n)
{
    static const u8 kept[2][3] = { { 0x1F, 0x16, 0x12 }, { 0x7F, 0x72, 0x53 } }; /* the lines by port_grid_step */
    const float *screen = (const float *)lpamng->gridToScreen, *clip = (const float *)lpamng->gridToClip;
    const int less = port_grid_step(), stride = less + 1;
    const u32 lines = kept[all == 7][less];
    u32 c[MOST_LINES];
    Cut cuts[2], *was = &cuts[0], *now = &cuts[1];
    int i, k;

    if (gfx_skip || n < 2) {
        return;
    }
    if (s_links.prim != prim || !s_links.open) {
        if (!links_open(prim, colors[0])) {
            return;
        }
    }
    for (k = 0; k < all; k++) {
        c[k] = color_for(&s_links.f, colors[k]);
    }
    if (!cut(was, s, all, lines, screen, clip)) {
        return;
    }
    for (i = 0; i < n - 1; ) {
        Cut *other = was;

        i = i + stride < n - 1 ? i + stride : n - 1;
        if (!cut(now, s + i, all, lines, screen, clip)) {
            return;
        }
        if (!(was->beside & now->beside)) {
            GfxVertex *o;

            if (s_links.f.out + 2 * MOST_LINES > s_links.f.end + 6 && !links_open(prim, colors[0])) {
                return;
            }
            o = s_links.f.out;
            for (k = 0; k < all; k++) {
                if (lines >> k & 1) {
                    const int outer = k >= 2 && k < all - 1;
                    const float z = s_links.z[outer];

                    o[0].c = s_shine.left && !outer ? brighter(c[k], was->light) : c[k];
                    o[1].c = s_shine.left && !outer ? brighter(c[k], now->light) : c[k];
                    o[0].x = was->at[k][0], o[0].y = was->at[k][1], o[0].z = z;
                    o[1].x = now->at[k][0], o[1].y = now->at[k][1], o[1].z = z;
                    o += 2;
                }
            }
            s_links.f.out = o;
        }
        was = now, now = other;
    }
}

/* ---------------------------------------------------------------- nodes */

static s16 s_first[ICONS][3], s_next[2][NODES]; /* the visible nodes by what they look like: inactive, active, and the highlight on top */

/* One quad of a node's picture for all nodes that have it */
static void quad_of_nodes(const OpShapePacket *shape, int number, int node, const s16 *next, u32 color)
{
    const float *m = (const float *)lpamng->gridToScreen;
    const s16 *corner = shape->vertices + number * 12, *uv = corner + 8;
    const u8 *look = (const u8 *)shape + shape->attrOffset + number * 8;
    const u32 rgba = product(look[0] | look[1] << 8 | look[2] << 16 | (u32)look[3] << 24, color);
    float right[4], down[4], w[4], add[2], u[4], v[4], z = 0;
    GfxFaces f;
    u32 c = 0;
    int k, open = 0;

    set_register(GS_REG_TEX0_1, (u64)shape->tex0.value + ((u64)look[7] << 37));
    set_register(GS_REG_ALPHA_1, look[4] | (u64)look[5] << 32);
    for (k = 0; k < 4; k++) { /* of the corners from the node's middle, times w */
        const float x = corner[k * 2] * (1 / 16.0f), y = corner[k * 2 + 1] * (1 / 16.0f);

        right[k] = m[0] * x + m[4] * y, down[k] = m[1] * x + m[5] * y, w[k] = m[3] * x + m[7] * y;
    }
    for (; node >= 0; node = next[node]) {
        const AbmNode *n = &lpamng->nodes[node];
        const Place p = place_of(m, n->x, n->y, n->z);
        float at[4][2];
        int out = 15;
        GfxVertex *o;

        if (p.w + w[0] <= 0 || p.w + w[1] <= 0 || p.w + w[2] <= 0 || p.w + w[3] <= 0) {
            continue;
        }
        for (k = 0; k < 4; k++) {
            const float q = 1 / (p.w + w[k]);

            at[k][0] = (p.x + right[k]) * q, at[k][1] = (p.y + down[k]) * q;
            out &= beside(at[k][0], at[k][1], 0);
        }
        if (out) {
            continue;
        }
        if (!open || f.out > f.end) {
            if (open) {
                gfx_faces_end(&f);
            }
            if (!gfx_batch_begin(&f, GFX_STRIPS, 4, GS_PRIM_TRIANGLE_STRIP | GS_PRIM_TEXTURED | GS_PRIM_BLEND, rgba)) {
                return;
            }
            open = 1;
            c = color_for(&f, rgba);
            add[0] = SCALE_X / 2 - f.at[0] * SCALE_X, add[1] = SCALE_Y / 2 - f.at[1] * SCALE_Y, z = 16384 * gfx_depth_unit;
            for (k = 0; k < 4; k++) {
                u[k] = (uv[0] + (k & 1 ? uv[2] : 0)) * f.uv[0] + f.uv[2], v[k] = (uv[1] + (k & 2 ? uv[3] : 0)) * f.uv[1] + f.uv[3];
            }
        }
        for (o = f.out, k = 0; k < 4; k++, o++) {
            o->u = u[k], o->v = v[k], o->c = c;
            o->x = sixteenth(at[k][0]) * SCALE_X + add[0], o->y = sixteenth(at[k][1]) * SCALE_Y + add[1], o->z = z;
        }
        f.out = o;
    }
    if (open) {
        gfx_faces_end(&f);
    }
}

static void nodes_of_a_kind(OpShapePacket *shape, int node, const s16 *next, u32 color, ShapeDrawParams *draw, float *view)
{
    int i;

    if ((shape->flags & 8) && /* quads */ ((u64)shape->tex0.value >> 30 & 15) <= 9) {
        for (i = 0; i < shape->count; i++) {
            quad_of_nodes(shape, i, node, next, color);
        }
        return;
    }
    for (; node >= 0; node = next[node]) { /* sprites, and textures that the GE does not read in one piece */
        float model[16] __attribute__((aligned(16)));
        u8 *mat = lpamng->gridToScreen;

        MMI_ZERO_MAT4(model);
        model[0] = model[5] = model[10] = 1.0f;
        VU0_ABM_PACK_XYZ1(&model[12], &lpamng->nodes[node]);
        VU0_ABM_MUL_MATRIX(view, mat, model);
        draw->color = color;
        op_shape_draw(shape, draw);
    }
}

/* AbmapDrawNodesEamap */
void port_grid_nodes(void)
{
    float view[16] __attribute__((aligned(16))), depth[16] __attribute__((aligned(16)));
    const AbmWork *w = lpamng;
    const GsEnvPacket *env = &g_GsEnvInitPacket;
    const int player = 1 << w->currentPlayer & 255, shown = w->nodeHighlightShown == 1;
    ShapeDrawParams draw;
    int glow = (eff_sin_t[((w->pulseFrame << 11) - 0x4000 & 0xFFFF) >> 4] + 1.0f) * 24.0f + 128.0f, i, k;
    u32 c = g_AbmapPlayerLinkPalettes[w->currentPlayer].core;

    if (gfx_skip) {
        return;
    }
    if (w->fadeFrame < 16) {
        glow = glow * w->fadeFrame / 16;
    }
    MMI_ABM_COLOR_SCALE_BY(glow, c);
    __builtin_memset(s_first, -1, sizeof s_first);
    for (i = w->nodeCount - 1; i >= 0; i--) {
        const AbmNode *n = &w->nodes[i];

        if (n->parameterId < ICONS && w->visibleCells[n->cell] != 0) {
            s16 *first = s_first[n->parameterId];

            k = (n->activatedBy & player) != 0;
            s_next[0][i] = first[k], first[k] = i;
            if (shown && (n->selectionFlags & 2)) {
                s_next[1][i] = first[2], first[2] = i;
            }
        }
    }
    __builtin_memset(&draw, 0, sizeof draw);
    MMI_ZERO_MAT4(depth);
    depth[14] = 16384.0f, depth[15] = 1.0f;
    draw.matrix = view, draw.secondMatrix = depth, draw.flags = 0x14; /* at once; by the alpha alone, at any depth */
    set_register(GS_REG_CLAMP_1, 5);
    set_register(GS_REG_TEST_1, 0x3000D);
    set_register(GS_REG_ZBUF_1, gsEnvData(&env->zbuf));
    for (k = 0; k < 3; k++) {
        for (i = 0; i < ICONS; i++) {
            if (s_first[i][k] >= 0) {
                const AbmNodeIcon *icon = &w->icons[i];

                nodes_of_a_kind(k == 0 ? icon->inactive : k == 1 ? icon->active : icon->highlight, s_first[i][k], s_next[k == 2],
                                k == 0 ? 0x80252424 : k == 1 ? 0x80606060 : (u32)glow, &draw, view);
            }
        }
    }
    set_register(GS_REG_TEST_1, gsEnvData(&env->test));
    set_register(GS_REG_ZBUF_1, gsEnvData(&env->zbuf));
}

/* ---------------------------------------------------------------- the light on the nodes near the cursor */

/* The model is a dome of 61 points and 60 faces, 28 pixels wide at the full size. Here it is with 25 and 36, and as a hexagon with 7 and 6; its points and
 * normals come from the game's. */
#define LIT_FACE 28 /* bytes of a triangle with normals: three colors, three points, three normals, each three with a fourth number */
typedef struct { u8 data[32 + 16 + 36 * LIT_FACE + 16 + 25 * 6 + 2 + 25 * 6 + 2] __attribute__((aligned(16))); } SmallDome;

static const u8 s_rim[12] = { 3, 4, 5, 6, 7, 8, 9, 10, 11, 1, 0, 2 }, s_ring[12] = { 40, 50, 49, 48, 47, 46, 45, 44, 43, 42, 41, 39 }; /* in a circle */
#define DOME_TOP 60

static OmdH *small_dome(int less)
{
    static SmallDome s_domes[2];
    static const OmdH *s_from[2];
    const OmdH *whole = (const OmdH *)g_AbmapNodeHaloModel;
    OmdH *to = (OmdH *)s_domes[less - 1].data;
    const s16 *points = (const s16 *)((const u8 *)whole + whole->va), *normals = (const s16 *)((const u8 *)whole + whole->na);
    const int around = less == 1 ? 12 : 6, faces = less == 1 ? 36 : 6;
    u8 from[25], *face;
    s16 *p;
    int i, k, n = 0;

    if (s_from[less - 1] == whole) {
        return to;
    }
    if (whole->vc != 61 || whole->nc != 61 || omdPrimitives((OmdH *)whole)->ptype != OMD_G3L) {
        return (OmdH *)whole;
    }
    from[n++] = DOME_TOP;
    for (i = 0; i < 12 && less == 1; i++) {
        from[n++] = s_ring[i];
    }
    for (i = 0; i < 12; i += 12 / around) {
        from[n++] = s_rim[i];
    }
    __builtin_memset(to, 0, sizeof s_domes[0]);
    __builtin_memcpy(to, whole, 32);
    to->pa = 32, to->pc = faces, to->vc = to->nc = n;
    to->prim[0] = whole->prim[0], to->prim[0].pc = faces;
    face = (u8 *)&to->prim[0] + sizeof(OmdPrimH);
    for (i = 0; i < faces; i++, face += LIT_FACE) {
        const int a = i % around, b = (a + 1) % around;
        u32 *color = (u32 *)face;
        u16 *corner = (u16 *)(face + 12);

        color[0] = color[1] = color[2] = 0x807F7F7F;
        if (i < around) {
            corner[0] = 1 + a, corner[1] = 1 + b, corner[2] = 0;
        } else if (i < around * 2) {
            corner[0] = 13 + a, corner[1] = 13 + b, corner[2] = 1 + a;
        } else {
            corner[0] = 1 + a, corner[1] = 13 + b, corner[2] = 1 + b;
        }
        for (k = 0; k < 3; k++) {
            corner[4 + k] = corner[k];
        }
    }
    __builtin_memset(face, 0, 16);
    ((OmdPrimH *)face)->flag = ((OmdPrimH *)face)->ptype = -1;
    p = (s16 *)(face + 16);
    to->va = (u8 *)p - (u8 *)to;
    for (i = 0; i < n; i++, p += 3) {
        __builtin_memcpy(p, points + from[i] * 3, 6);
    }
    p++;
    to->na = (u8 *)p - (u8 *)to;
    for (i = 0; i < n; i++, p += 3) {
        __builtin_memcpy(p, normals + from[i] * 3, 6);
    }
    s_from[less - 1] = whole;
    return to;
}

static void lights(void)
{
    float model[16] __attribute__((aligned(16))), view[16] __attribute__((aligned(16))), depth[16] __attribute__((aligned(16)));
    AbmWork *w = lpamng;
    const float radius = w->lightRadius;
    const int less = port_grid_step();
    OmdH *dome = less ? small_dome(less) : (OmdH *)g_AbmapNodeHaloModel;
    OpMdDrawReq param;
    int i;

    __builtin_memset(&param, 0, sizeof param);
    MMI_ZERO_MAT4(depth);
    depth[14] = 16896.0f, depth[15] = 1.0f;
    param.workBuffer = (void *)EE_ADDR(0x01F00000);
    param.matrix = view, param.secondMatrix = depth, param.localMatrix = model;
    param.lightPositions = w->lightPositions, param.lightColors = w->lightColors;
    param.flags = 0x44;
    param.drawId = 0x48;
    for (i = 0; i < w->nodeCount; i++) {
        const AbmNode *n = &w->nodes[i];

        if (n->parameterId < ICONS && w->visibleCells[n->cell] != 0) {
            const float x = n->x - w->lightPositions[0].x, y = n->y - w->lightPositions[0].y, z = n->z - w->lightPositions[0].z, far = x * x + y * y + z * z;

            if (far < radius * radius) {
                int d = (int)(__builtin_sqrtf(far) * (65536.0f / radius)); /* full up to half of the radius, then less */

                if (d >= 0x4000 || (d = 0x14000 - (d << 2)) <= 0xFFFF) {
                    u8 *mat = w->gridToScreen;

                    d = (0x60 * (0x10000 - d)) >> 16 & 255;
                    param.color.packed = 0x808080 | (u32)(d >> 1) << 24;
                    param.lightLevel = d;
                    MMI_ZERO_MAT4(model);
                    model[0] = model[5] = model[10] = w->icons[n->parameterId].scale;
                    VU0_ABM_PACK_XYZ1(&model[12], n);
                    VU0_ABM_MUL_MATRIX(view, mat, model);
                    op1_md_draw(dome, &param);
                }
            }
        }
    }
}

/* ---------------------------------------------------------------- the dots of the characters around a node */

/* Which characters have been on a node. The model is a pyramid of one color, from above two triangles. lit: those who have, bright and in front of all;
 * the others are dark and behind the nodes. */
static void dots(int lit, int alpha)
{
    const AbmWork *w = lpamng;
    const float *m = (const float *)w->gridToScreen, half = 4196 * 0.0008f, z = (lit ? 28928 : 12544) * gfx_depth_unit;
    const float across[3] = { m[0] * half, m[1] * half, m[3] * half }, along[3] = { m[4] * half, m[5] * half, m[7] * half };
    float add[2] = { 0, 0 };
    GfxFaces f;
    u32 dark[7];
    int i, j, k, open = 0;

    set_register(GS_REG_ALPHA_1, 0x64 | (u64)alpha << 32);
    set_register(GS_REG_ZBUF_1, gsEnvData(lit ? &g_OpMdGsEnvPacket.zbuf : &g_GsEnvInitPacket.zbuf));
    for (i = 0; i < w->nodeCount; i++) {
        const AbmNode *n = &w->nodes[i];
        const AbmNodeIcon *icon;
        int mask, bright = 0;
        Place middle;

        if (n->parameterId >= ICONS || w->visibleCells[n->cell] == 0) {
            continue;
        }
        icon = &w->icons[n->parameterId];
        mask = n->activatedBy & w->joinedMask;
        if (icon->offsets[0].x == 0x1000 || (lit ? mask == 0 : (mask & 0x7F) == 0x7F)) {
            continue;
        }
        middle = place_of(m, n->x, n->y, 0);
        if (middle.w <= 0 || beside(middle.x / middle.w, middle.y / middle.w, 64)) {
            continue;
        }
        if (lit) {
            const int now = w->frameCounter << 11;

            bright = (int)((float)g_AbmapNodeMarkerPulseBright * (eff_sin_t[((u32)(now + n->reversedIndex) >> 4) & 0xFFF] * 0.15f)) + 0x60 + (0x60 >> 3);
        }
        for (j = 0; j < 7; j++) {
            const AbmOffset *at = &icon->offsets[j];
            GfxVertex *o;
            float x[4], y[4];
            Place p;
            u32 c;

            if ((mask >> j & 1) != lit) {
                continue;
            }
            p = (Place){ middle.x + m[0] * at->x + m[4] * at->y, middle.y + m[1] * at->x + m[5] * at->y, middle.w + m[3] * at->x + m[7] * at->y };
            for (k = 0; k < 4; k++) { /* up, left, right, down */
                const float s = k == 0 || k == 1 ? -1 : 1, *way = k == 0 || k == 3 ? along : across, q = 1 / (p.w + s * way[2]);

                x[k] = (p.x + s * way[0]) * q, y[k] = (p.y + s * way[1]) * q;
            }
            if (!open || f.out > f.end) {
                if (open) {
                    gfx_faces_end(&f);
                }
                if (!gfx_batch_begin(&f, GFX_STRIPS, 4, GS_PRIM_TRIANGLE_STRIP | GS_PRIM_GOURAUD | GS_PRIM_BLEND, 0x80000000)) {
                    return;
                }
                if (!open) {
                    for (k = 0; k < 7; k++) {
                        dark[k] = color_for(&f, product(0x807F7F7F, g_AbmapNodeMarkerUnlitColors[k]));
                    }
                }
                open = 1;
                add[0] = SCALE_X / 2 - f.at[0] * SCALE_X, add[1] = SCALE_Y / 2 - f.at[1] * SCALE_Y;
            }
            c = dark[j];
            if (lit) {
                int color = bright;

                MMI_ABM_COLOR_SCALE_BY(color, g_AbmapNodeMarkerLitColors[j]);
                c = color_for(&f, product(0x807F7F7F, ((u32)color & 0xFFFFFF) | 0x80000000));
            }
            for (o = f.out, k = 0; k < 4; k++, o++) {
                o->c = c, o->x = x[k] * SCALE_X + add[0], o->y = y[k] * SCALE_Y + add[1], o->z = z;
            }
            f.out = o;
        }
    }
    if (open) {
        gfx_faces_end(&f);
    }
}

/* AbmapDrawNodeHalos */
void port_grid_halos(void)
{
    const float size = lpamng->scale[0];
    const int alpha = size >= 0.5f ? 0x80 : size <= 0.375f ? 0 : (int)((size - 0.375f) * 8.0f * 128.0f);
    const int dark = alpha * left_of(2) >> 7;

    if (gfx_skip) {
        return;
    }
    gfx_depth_of(16896, 0);
    lights();
    if (dark) {
        gfx_depth_of(12544, 0);
        dots(0, dark);
    }
    if (alpha) {
        gfx_depth_of(28928, 0);
        dots(1, alpha);
    }
}
