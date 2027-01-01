/* The game's two VU1 programs as draw calls of the GE: figures (vu/vu1_prog1.vsm) and maps (vu/vu1_prog2.vsm of the decomp).
 * The packets fill vu1_mem as on the PS2; at the end of each batch its vertices go to the GE, which transforms and lights them.
 * The GE's view space here: (x - offset) * w, (y - offset) * w, w in GS pixels (see ge_projection). */
#include "gfx_int.h"
#include "../game/include/gfx_figure.h"
#include "../game/include/gfx_map.h"
#include "gfx_skin.h"
#include "dialog.h"
#include <math.h>
#include "plan.h"
#include <malloc.h>
#include <pspgu.h>
#include <pspkernel.h>
#include <stdlib.h>
#include <string.h>

int TkGetNowEventJumpId(void);

typedef struct { float x, y, z, w; } __attribute__((aligned(16))) Vec;

float vu1_depth[2];
static int s_program, s_entry;
static float s_near = 1;
static uint32_t s_keys;     /* numbers for ge_view */

static const Vec *vec(int at) { return (const Vec *)vu1_mem[at & 1023]; }

/* ---------------------------------------------------------------- shared */

/* the side that is drawn, as it turns on the screen: maps and the figures' strips clockwise, the figures' lists the other way */
enum { BOTH, CLOCKWISE, COUNTER };

static void cull(int side)
{
    ge_set(G_CULL, side != BOTH);
    if (side) {
        ge_set(G_FRONT, side == CLOCKWISE);
    }
}

static uint32_t channel(float v) { return v <= 0 ? 0 : v >= 255 ? 255 : (uint32_t)v; }
static uint32_t rgb(float r, float g, float b) { return channel(r) | channel(g) << 8 | channel(b) << 16; }

/* m: model -> GS screen, homogeneous, 4 columns; depth: see vu1_depth */
static void view_matrix(const Vec *m, uint64_t offset, ScePspFMatrix4 *v, float *depth)
{
    float ox = BITS(offset, 0, 16) / 16.0f, oy = BITS(offset, 32, 16) / 16.0f, ww = m[0].w * m[0].w + m[1].w * m[1].w + m[2].w * m[2].w;

    __asm__ volatile("ulv.q C100, 0(%0)\n\tulv.q C110, 16(%0)\n\tulv.q C120, 32(%0)\n\tulv.q C130, 48(%0)\n\tmtv %2, S000\n\tmtv %3, S001\n\t"
                     "vscl.q R200, R103, S000\n\tvscl.q R201, R103, S001\n\tvsub.q R100, R100, R200\n\tvsub.q R101, R101, R201\n\tvmov.q R102, R103\n\tvmov.q R103, R103[0,0,0,1]\n\t"
                     "usv.q C100, 0(%1)\n\tusv.q C110, 16(%1)\n\tusv.q C120, 32(%1)\n\tusv.q C130, 48(%1)" : : "r"(m), "r"(v), "r"(ox), "r"(oy) : "memory");
    if (ww > 0) {
        depth[0] = (m[0].z * m[0].w + m[1].z * m[1].w + m[2].z * m[2].w) / ww;
        depth[1] = m[3].z - depth[0] * m[3].w;
    }
}

/* The fog's part of the color is 1 - (255 + w * f->x) / 255, but not more than 1 - f->y / 255: that end the GE does not have. lo, hi: the nearest
 * and the farthest w of the drawing. */
static void fog(const Vec *f, float lo, float hi)
{
    static float s, overS; /* the slope is mostly the same, and divisions are slow */
    float slope = f->x, one = 255, over;

    if (!ge_fogged) {
        return;
    }
    if (!(slope < 0)) {
        ge_set(G_FOG, 0);
        return;
    }
    if (f->y > 0 && 255 + hi * slope < f->y) { /* a line between its ends */
        float a = 255 + lo * slope, down, along = hi - lo + 1;

        a = a > 255 ? 255 : a < f->y ? f->y : a;
        down = f->y - a;
        if (down > along * -0.0001f) {
            slope = -0.0001f, over = -10000;
        } else { /* down / along and along / down */
            over = 1 / (along * down);
            slope = down * down * over, over *= along * along;
        }
        one = a - lo * slope;
    } else {
        if (slope != s) {
            s = slope, overS = 1 / slope;
        }
        over = overS;
    }
    ge_set(G_FOG, 1);
    ge_set(G_FOG_COLOR, (uint32_t)gs[R_FOGCOL]);
    ge_setf(G_FOG_END, one * over);
    ge_setf(G_FOG_SLOPE, slope * (1 / 255.0f));
}

/* times: what the raw value 32768 is in textures, 0 = 2048 texels, -1 = 1024: the texture is half as large as the model thinks */
static float s_scale[4]; /* of the texture: width, height, left, top */

/* 1 / a power of two, which a texture's sizes are */
static inline float inverse(int size)
{
    union { uint32_t u; float f; } r = { (uint32_t)(127 - 31 + __builtin_clz(size)) << 23 };

    return r.f;
}

static void texture_scale(int ctx, int times)
{
    static uint32_t version, before = ~0u;
    float *v = s_scale;
    const Texture *t = ge_texture;

    if (!t) {
        return;
    }
    if (version != gs_version || before != (uint32_t)(times << 1 | ctx)) {
        int w = times > 0 ? times << BITS(gs[R_TEX0 + ctx], 26, 4) : 2048 >> -times, h = times > 0 ? times << BITS(gs[R_TEX0 + ctx], 30, 4) : w;

        const float a = inverse(t->w), b = inverse(t->h);

        v[0] = w * ge_uv[0] * a, v[1] = h * ge_uv[1] * b, v[2] = ge_uv[2] * a, v[3] = ge_uv[3] * b;
        version = gs_version, before = times << 1 | ctx;
    }
    ge_setf(G_TEXTURE_SCALE, v[0]);
    ge_setf(G_TEXTURE_SCALE + 1, v[1]);
    ge_setf(G_TEXTURE_OFFSET, v[2]);
    ge_setf(G_TEXTURE_OFFSET + 1, v[3]);
}

/* after texture_scale: the coordinates of all vertices by so much more */
static void texture_move(int u, int v)
{
    ge_setf(G_TEXTURE_OFFSET, s_scale[2] + u * s_scale[0] / 32768);
    ge_setf(G_TEXTURE_OFFSET + 1, s_scale[3] + v * s_scale[1] / 32768);
}

static void multiply(Vec *out, const Vec *a, const Vec *b) /* a * b, the vectors are columns */
{
    __asm__ volatile("lv.q C000, 0(%1)\n\tlv.q C010, 16(%1)\n\tlv.q C020, 32(%1)\n\tlv.q C030, 48(%1)\n\t"
                     "lv.q C100, 0(%2)\n\tlv.q C110, 16(%2)\n\tlv.q C120, 32(%2)\n\tlv.q C130, 48(%2)\n\tvmmul.q M200, M000, M100\n\t"
                     "sv.q C200, 0(%0)\n\tsv.q C210, 16(%0)\n\tsv.q C220, 32(%0)\n\tsv.q C230, 48(%0)" : : "r"(out), "r"(a), "r"(b) : "memory");
}

typedef struct { float x, y, z, w; } __attribute__((aligned(16))) Plane;

static struct {
    Vec screen[4], normal[4];
    int moved;                  /* the matrix is new */
    uint32_t key, offset[2];    /* offset: XYOFFSET that view was made with */
    ScePspFMatrix4 view;
    float depth[2];
    Plane edge[5], guard[5] __attribute__((aligned(16))); /* in the model's space: the picture's edges, and those of the area where the GE draws triangles */
    Plane edgeSize[5], guardSize[5]; /* without signs */
    float length[8] __attribute__((aligned(16))); /* of edge[1] to [4] and [0]; how near a triangle with a side of the length 1 has to be to reach out of the guards */
} s_map __attribute__((aligned(16)));

/* ---------------------------------------------------------------- figures */


/* What the port makes of a model when it is drawn for the first time: each different vertex once, and a list of commands with the corners as numbers of
 * these vertices, which the GE calls, for each run of parts that only differ in being strips or not. For a picture the CPU then only has to do with
 * the different vertices and with a few runs. */
typedef struct { uint8_t a[17]; int8_t mode, fix; uint8_t half; uint64_t tex0; } SourceTexture; /* ChrTextureInfo; mode, fix: the halves of ALPHA; half: see Ch_TextureReMapping */
static inline int figure_scale(const void *textures, int texture) { return texture >= 0 ? -((const SourceTexture *)textures + texture)->half : 0; }
/* Four vertices: what is the same in nearly each picture, in the order of FigureVertex. position: its number in the table, times 16 if the model is not wide */
typedef struct { int16_t uv[4][2], normal[4][2]; struct { uint16_t position; int16_t nz; } rest[4]; } __attribute__((aligned(16))) Four;
typedef struct Model {
    struct Model *next;
    const SourceModel *key;     /* 0 = not valid any more */
    uint32_t used;              /* frame */
    int bytes, count, wide, runs; /* count: of vertices, a multiple of 4 */
    Four *four;
    uint16_t *normal;           /* of each vertex, as the positions: for figures with normals of their own */
    const Figure *user, *asks;  /* whose normals are in four, 0 = those of the model; who else had the model last */
    int turned, asked, times;   /* the number of these normals; that of the other one, and how often it was the same */
    float middle[3], half[3];   /* of the box around the vertices, a little larger */
    FigureRun run[];
} Model;
#define MODELS 64
static Model *s_models[MODELS];
int model_bytes;             /* up to plan.models; the campfire needs 600 KB at once. They lie in the C library's heap (psp_main.c) */
/* those for which there was no memory: to try it again for each part would take a second for a picture */
static struct { const SourceModel *key; uint32_t frame; } s_failed[8];

typedef struct { int16_t u, v, nx, ny, nz, x, y, z; } FigureVertex; /* x, y, z: in the box */
#define FIGURE (GU_TEXTURE_16BIT | GU_NORMAL_16BIT | GU_VERTEX_16BIT | GU_INDEX_16BIT | GU_TRANSFORM_3D)

static struct {
    uint64_t offset;            /* the GS's, that belongs to the views */
    uint32_t key, shadowKey;
    ScePspFMatrix4 view, shadowView;
    float depth[2], shadowDepth[2], distance; /* distance: w of the origin */
    float material[4];
    int hidden, shadowHidden;   /* the picture shows nothing of it */
    const Model *model;
    const FigureVertex *vertices;
    const Skin *skin;           /* not 0 = the GE moves it: no model and vertices */
    const FigureRun *run;
    int runs;
    uint32_t round;             /* ge_round, for which they are */
} s_figure;

static uint32_t figure_alpha(float a)
{
    a = a * ge_alphaScale / 256 + ge_alphaAdd;
    return a >= 128 ? 255 : a <= 0 ? 0 : (uint32_t)(a * 2);
}

/* the registers that a map with changed colors uses otherwise, see tint_begin */
enum { G_VERTEX_COLOR = 0x53, G_EMISSIVE = 0x54, G_AMBIENT_ALPHA = 0x5D };

static void figure_lights(const GfxFigure *g)
{
    const float *m = s_figure.material, *a = g->colors[3];
    int i;

    ge_set(G_MATERIAL_ALPHA, figure_alpha(m[3]));
    for (i = 0; i < 3; i++) {
        const float *l = &g->light[0][i], *c = g->colors[i];
        float size;

        __asm__("sqrt.s %0, %1" : "=f"(size) : "f"(l[0] * l[0] + l[4] * l[4] + l[8] * l[8]));
        ge_set(G_LIGHT + i, size >= 1e-6f);
        if (size >= 1e-6f) {
            ge_setf(G_LIGHT_POSITION + i * 3, l[0]), ge_setf(G_LIGHT_POSITION + i * 3 + 1, l[4]), ge_setf(G_LIGHT_POSITION + i * 3 + 2, l[8]);
            ge_set(G_LIGHT_COLOR + i * 3, rgb(c[0] * size * m[0], c[1] * size * m[1], c[2] * size * m[2]));
        }
    }
    ge_set(G_AMBIENT, rgb(a[0] * m[0], a[1] * m[1], a[2] * m[2]));
}

/* ---- models */

/* Until the models have at most so many bytes: those go that were not used for the longest time, but none that the GE may still read. */
void drop_models(int most)
{
    for (;;) {
        Model **oldest = 0, **p, *m;
        uint32_t age = 1;
        int i;

        for (i = 0; i < MODELS; i++) {
            for (p = &s_models[i]; *p; p = &(*p)->next) {
                uint32_t its = ge_frame - (*p)->used;

                its = its > 1 && !(*p)->key ? ~0u : its;
                if (its > age) {
                    oldest = p, age = its;
                }
            }
        }
        if (!oldest || (model_bytes <= most && age != ~0u)) {
            return;
        }
        m = *oldest;
        *oldest = m->next;
        model_bytes -= m->bytes;
        free(m);
    }
}

/* the game has loaded models to this place: what was made of others there is not valid any more */
void gfx_new_models(const void *from, const void *to)
{
    Model *m;
    int i;

    for (i = 0; i < MODELS; i++) {
        for (m = s_models[i]; m; m = m->next) {
            if ((const void *)m->key >= from && (const void *)m->key < to) {
                m->key = 0;
            }
        }
    }
    skin_forget(from, to);
}

/* returns 0 without memory */
static Model *make_model(const Figure *f)
{
    const SourceModel *source = f->model;
    int corners = 0, strips = 0, count = 0, wide = source->positions > 4096 || source->normals > 4096, triangles = 0, bytes, i, k;
    SourceVertex *vertex;                   /* these four only live until the end of the function */
    uint16_t *head, *chain, *index, *to;    /* vertices with the same position: the last one, the one before it */
    uint32_t *list;
    Model *m;
    FigureRun *r;
    Block b;

    for (i = 0; i < source->parts; i++) {
        for (b = blocks(&source->part[i]); next_block(&b); ) {
            corners += b.count, strips += b.lengths;
        }
    }
    vertex = ge_vertices(corners * (sizeof *vertex + 4) + source->positions * 2);
    chain = (uint16_t *)(vertex + corners), index = chain + corners, head = index + corners;
    memset(head, 0xFF, source->positions * 2);
    for (i = 0, to = index; i < source->parts; i++) {
        for (b = blocks(&source->part[i]); next_block(&b); ) {
            for (k = 0; k < b.count; k++) {
                SourceVertex v = { number(b.vertex + k, 0), number(b.vertex + k, 1), b.vertex[k].u, b.vertex[k].v };
                unsigned at = head[v.position];

                while (at != 0xFFFF && memcmp(&vertex[at], &v, sizeof v)) {
                    at = chain[at];
                }
                if (at == 0xFFFF) {
                    at = count++;
                    vertex[at] = v;
                    chain[at] = head[v.position], head[v.position] = at;
                }
                *to++ = at;
            }
        }
    }
    bytes = sizeof *m + source->parts * (sizeof *m->run + 12) + strips * 4 + ((count + 3) & ~3) * (sizeof *m->four / 4 + 2) + 16 + corners * 2;
    drop_models(plan.models - bytes - skin_bytes);
    m = malloc(bytes);
    if (!m) {
        drop_models(0);
        m = malloc(bytes);
    }
    ge_vertices_end(vertex, vertex);
    if (!m) {
        gfx_note("no memory for a figure's model, bytes", bytes);
        return 0;
    }
    *m = (Model){ .key = source, .bytes = bytes, .count = (count + 3) & ~3, .wide = wide };
    m->four = (Four *)(((uintptr_t)&m->run[source->parts] + 15) & ~15);
    m->normal = (uint16_t *)&m->four[m->count / 4];
    for (i = 0; i < m->count; i++) {
        const SourceVertex *v = &vertex[i < count ? i : count - 1];
        const int16_t *n = source->normal[v->normal];
        const float size = 32768 / sqrtf(fmaxf((float)n[0] * n[0] + (float)n[1] * n[1] + (float)n[2] * n[2], 1e-30f));
        Four *four = &m->four[i / 4];
        int16_t to16[3];

        for (k = 0; k < 3; k++) {
            to16[k] = fminf(floorf(n[k] * size), 32767);
        }
        k = i & 3;
        four->uv[k][0] = v->u, four->uv[k][1] = v->v;
        four->normal[k][0] = to16[0], four->normal[k][1] = to16[1], four->rest[k].nz = to16[2];
        four->rest[k].position = v->position << (wide ? 0 : 4), m->normal[i] = v->normal << (wide ? 0 : 4);
    }
    list = (uint32_t *)&m->normal[m->count];
    to = memcpy(list + source->parts * 3 + strips, index, corners * 2);
    for (i = 0, r = m->run - 1; i < source->parts; i++) {
        const SourcePart *p = &source->part[i];

        if (i == 0 || ((p->flags ^ r->flags) & ~1) || p->material != r->material || p->texture != r->texture) {
            if (i) {
                *list++ = G_RETURN << 24;
            }
            r++;
            *r = (FigureRun){ p->flags, p->material, p->texture, 0, 0xFFFF, 0, list };
            *list++ = G_BASE << 24 | ((uint32_t)to >> 8 & 0xF0000);
            *list++ = G_IADDR << 24 | ((uint32_t)to & 0xFFFFFF);
            triangles = 0;
        }
        for (b = blocks(p); next_block(&b); ) {
            for (k = 0; k < b.count; k++) {
                run_reaches(r, b.vertex[k].u, b.vertex[k].v);
            }
            if (b.strips) {
                for (k = 0; k < b.lengths; k++) {
                    *list++ = G_PRIM << 24 | GU_TRIANGLE_STRIP << 16 | b.length[k];
                }
                triangles = 0;
            } else {
                if (triangles && triangles % 3 == 0 && triangles + b.count < 65536) {
                    list--;
                } else {
                    triangles = 0;
                }
                triangles += b.count;
                *list++ = G_PRIM << 24 | GU_TRIANGLES << 16 | triangles;
                for (k = 0; k + 2 < b.count; k += 3) { /* these turn the other way than the strips */
                    unsigned at = to[k + 1];

                    to[k + 1] = to[k + 2], to[k + 2] = at;
                }
            }
            for (k = 0; k < b.count; k++, to++) {
                r->lo = *to < r->lo ? *to : r->lo, r->hi = *to >= r->hi ? *to + 1 : r->hi;
            }
        }
    }
    if (r >= m->run) {
        *list = G_RETURN << 24;
    }
    m->runs = r + 1 - m->run;
    cache_out(m, bytes);
    model_bytes += bytes;
    i = (uint32_t)source >> 4 & (MODELS - 1);
    m->next = s_models[i], s_models[i] = m;
    return m;
}

/* the figure's own normals in the model */
static __attribute__((noinline)) void new_normals(Model *m, const Figure *f)
{
    int i;

    for (i = 0; i < m->count; i++) {
        const char *n = (const char *)f->normals + (m->normal[i] << (m->wide ? 4 : 0));
        Four *four = &m->four[i / 4];
        uint32_t xy, z;

        __asm__("lv.q C000, 0(%2)\n\tvf2in.t C000, C000, 31\n\tvi2s.q C010, C000\n\tmfv %0, S010\n\tmfv %1, S011" : "=r"(xy), "=r"(z) : "r"(n) : "memory");
        four->normal[i & 3][0] = xy, four->normal[i & 3][1] = xy >> 16, four->rest[i & 3].nz = z;
    }
    m->user = f->turned ? f : 0, m->turned = f->turned;
}

/* Has the model the figure's normals? If they stay as they are, it gets them; those that change in each picture come from the figure (make_vertices). */
static int its_normals(Model *m, const Figure *f)
{
    if (m->turned == f->turned && (m->user == f || !f->turned)) {
        return 1;
    }
    if (m->asks != f || m->asked != f->turned) {
        m->asks = f, m->asked = f->turned, m->times = 0;
        return 0;
    }
    if (++m->times < 4) {
        return 0;
    }
    new_normals(m, f);
    return 1;
}

static Model *find_model(const Figure *f)
{
    const SourceModel *source = f->model;
    Model *m = s_models[(uint32_t)source >> 4 & (MODELS - 1)];

    for (; m && m->key != source; m = m->next) {
    }
    if (!m) {
        int i = (uint32_t)source >> 4 & 7;

        if (s_failed[i].key != source || ge_frame - s_failed[i].frame >= 30) {
            m = make_model(f);
            if (!m) {
                s_failed[i].key = source, s_failed[i].frame = ge_frame;
            }
        }
    }
    if (m) {
        m->used = ge_frame;
    }
    return m;
}

/* ---- vertices */

/* The GE's vertices of the whole figure; lo, hi: the corners of the box around them. The loop makes four at a time, a line of the cache.
 * WHERE: what makes places in the memory from a wide model's numbers. M000: the four vertices, M100: positions, M200: the same in the box, M400, M500: the
 * smallest and the largest in four lanes, C600, C610, C620: offset, C700: scale. NORMALS: replaces those of the model by the figure's own, which M300 gets */
static const FigureVertex *make_vertices(const Model *m, const Figure *f, int own, float *lo, float *hi)
{
    FigureVertex *v = ge_lines(m->count * sizeof *v), *out = v;
    const Four *in = m->four, *end = in + m->count / 4;
    const uint16_t *normal = m->normal;
    float box[4][4] __attribute__((aligned(16)));
    int k;

    for (k = 0; k < 3; k++) {
        box[3][k] = 1 / m->half[k];
        box[k][0] = box[k][1] = box[k][2] = box[k][3] = 1 / 65536.0f - m->middle[k] / m->half[k];
    }
    box[3][3] = 1e30f;
#define OFFSETS
#define NUMBERS "sll $8, $8, 4\n\tsll $9, $9, 4\n\tsll $10, $10, 4\n\tsll $11, $11, 4\n\t"
#define THE_MODELS
#define ITS_OWN(WHERE) \
        "lhu $8, 0(%2)\n\tlhu $9, 2(%2)\n\tlhu $10, 4(%2)\n\tlhu $11, 6(%2)\n\t" WHERE \
        "addu $8, $8, %6\n\taddu $9, $9, %6\n\taddu $10, $10, %6\n\taddu $11, $11, %6\n\taddiu %2, %2, 8\n\t" \
        "lv.q C300, 0($8)\n\tlv.q C310, 0($9)\n\tlv.q C320, 0($10)\n\tlv.q C330, 0($11)\n\t" \
        "vf2in.t C300, C300, 31\n\tvf2in.t C310, C310, 31\n\tvf2in.t C320, C320, 31\n\tvf2in.t C330, C330, 31\n\t" \
        "vi2s.p S001, C300\n\tvi2s.p S011, C310\n\tvi2s.p S021, C320\n\tvi2s.p S031, C330\n\tvmov.q R200, R302\n\t"
#define VERTICES(WHERE, NORMALS) \
    __asm__ volatile( \
        "lv.q C600, 0(%5)\n\tlv.q C610, 16(%5)\n\tlv.q C620, 32(%5)\n\tlv.q C700, 48(%5)\n\t" \
        "vone.q C400\n\tvscl.q C400, C400, S703\n\tvmov.q C410, C400\n\tvmov.q C420, C400\n\tvneg.q C500, C400\n\tvmov.q C510, C500\n\tvmov.q C520, C500\n\t" \
        ".set push\n\t.set noreorder\n" \
        "1:\n\tcache 0x18, 0(%1)\n\t" /* the line will be written as a whole: no reading before it */ \
        "lhu $8, 32(%0)\n\tlhu $9, 36(%0)\n\tlhu $10, 40(%0)\n\tlhu $11, 44(%0)\n\t" WHERE \
        "addu $8, $8, %4\n\taddu $9, $9, %4\n\taddu $10, $10, %4\n\taddu $11, $11, %4\n\t" \
        "lv.q C100, 0($8)\n\tlv.q C110, 0($9)\n\tlv.q C120, 0($10)\n\tlv.q C130, 0($11)\n\t" \
        "lv.q R000, 0(%0)\n\tlv.q R001, 16(%0)\n\tlv.q R200, 32(%0)\n\t" NORMALS \
        "vmin.q C400, C400, R100\n\tvmax.q C500, C500, R100\n\tvscl.q R201, R100, S700\n\t" \
        "vmin.q C410, C410, R101\n\tvmax.q C510, C510, R101\n\tvscl.q R202, R101, S701\n\t" \
        "vmin.q C420, C420, R102\n\tvmax.q C520, C520, R102\n\tvscl.q R203, R102, S702\n\t" \
        "vadd.q R201, R201, C600\n\tvadd.q R202, R202, C610\n\tvadd.q R203, R203, C620\n\taddiu %0, %0, 48\n\t" \
        "vf2in.q R201, R201, 31\n\tvf2in.q R202, R202, 31\n\tvf2in.q R203, R203, 31\n\t" \
        "vi2s.q C002, C200\n\tvi2s.q C012, C210\n\tvi2s.q C022, C220\n\tvi2s.q C032, C230\n\t" /* nz, x and y, z */ \
        "sv.q C000, 0(%1)\n\tsv.q C010, 16(%1)\n\tsv.q C020, 32(%1)\n\tsv.q C030, 48(%1)\n\t" \
        "bne %0, %3, 1b\n\taddiu %1, %1, 64\n\t.set pop\n\t" \
        "vmin.t R400, R400, R401\n\tvmin.t R402, R402, R403\n\tvmax.t R500, R500, R501\n\tvmax.t R502, R502, R503\n\t" \
        "vmin.t R400, R400, R402\n\tvmax.t R500, R500, R502\n\tsv.q R400, 0(%5)\n\tsv.q R500, 16(%5)" \
        : "+r"(in), "+r"(out), "+r"(normal) : "r"(end), "r"(f->positions), "r"(box), "r"(f->normals) : "$8", "$9", "$10", "$11", "memory")

    if (own) {
        if (m->wide) {
            VERTICES(NUMBERS, ITS_OWN(NUMBERS));
        } else {
            VERTICES(OFFSETS, ITS_OWN(OFFSETS));
        }
    } else if (m->wide) {
        VERTICES(NUMBERS, THE_MODELS);
    } else {
        VERTICES(OFFSETS, THE_MODELS);
    }
    memcpy(lo, box[0], 12), memcpy(hi, box[1], 12);
    return v;
}

/* the matrix for positions in the box; returns whether the picture shows nothing of it */
static int box_view(ScePspFMatrix4 *v, const float *middle, const float *half)
{
    const float (*c)[4] = (const float (*)[4])v;
    float row[3]; /* x, y and w of the middle */
    ScePspFVector4 *axis = &v->x;
    int i;

    for (i = 0; i < 3; i++) {
        row[i] = c[0][i] * middle[0] + c[1][i] * middle[1] + c[2][i] * middle[2] + c[3][i];
    }
    for (i = 0; i < 3; i++) {
        axis[i].x *= half[i], axis[i].y *= half[i], axis[i].z *= half[i];
    }
    v->w.x = row[0], v->w.y = row[1], v->w.z = row[2];
    for (i = 0; i < 2; i++) { /* 0 <= x <= 512 w, 0 <= y <= 416 w */
        const float size = i ? 416 : 512;

        if (row[i] + fabsf(c[0][i]) + fabsf(c[1][i]) + fabsf(c[2][i]) < 0
            || row[2] * size - row[i] + fabsf(c[0][2] * size - c[0][i]) + fabsf(c[1][2] * size - c[1][i]) + fabsf(c[2][2] * size - c[2][i]) < 0) {
            return 1;
        }
    }
    return row[2] + fabsf(c[0][2]) + fabsf(c[1][2]) + fabsf(c[2][2]) <= 0;
}

/* where each figure's vertices were when it was drawn last */
static struct Place { const Figure *figure; const SourceModel *model; uint32_t frame; uint64_t offset; float middle[3], half[3]; } s_places[256];
static struct Place *place_of(const Figure *f) { return &s_places[((uintptr_t)f >> 4 ^ (uintptr_t)f >> 12) % 256]; }

#ifdef EDGE_CHECK
static const Figure *s_edgeFigure;
static int s_edgeAsk;
#endif

int gfx_figure_hidden(const void *figure, const void *screen)
{
    const Figure *f = figure;
    const struct Place *p = place_of(f);
    ScePspFMatrix4 view;
    float depth[2], half[3];
    int i;

#ifdef EDGE_CHECK
    if (!s_edgeAsk) {
        const Figure *const last = s_edgeFigure;

        s_edgeAsk = 1, i = gfx_figure_hidden(figure, screen), s_edgeAsk = 0; /* drawn with a mark */
        s_edgeFigure = i ? f : last == f ? 0 : last;
        return 0;
    }
#endif
    if (p->figure != f || p->model != f->model || ge_frame - p->frame > 8) { /* unknown, or time to look again: it moves its arms */
        return 0;
    }
    for (i = 0; i < 3; i++) {
        half[i] = p->half[i] * 1.5f;
    }
    view_matrix(screen, p->offset, &view, depth);
    return box_view(&view, p->middle, half);
}

static void stay_place(const Figure *f, const float *lo, const float *hi)
{
    struct Place *p = place_of(f);
    int k;

    p->figure = f, p->model = f->model, p->frame = ge_frame, p->offset = s_figure.offset;
    for (k = 0; k < 3; k++) {
        p->middle[k] = (lo[k] + hi[k]) / 2, p->half[k] = (hi[k] - lo[k]) / 2;
    }
}

/* one view of a figure that the GE moves: its vertices are 1/32768; returns whether the picture shows nothing of it */
static int skin_view(const float (*screen)[4], ScePspFMatrix4 *view, float *depth, const float *lo, const float *hi)
{
    ScePspFVector4 *axis = &view->x;
    ScePspFMatrix4 box;
    float middle[3], half[3];
    int k;

    view_matrix((const Vec *)screen, s_figure.offset, view, depth);
    for (k = 0; k < 3; k++) {
        middle[k] = (lo[k] + hi[k]) / 2, half[k] = (hi[k] - lo[k]) / 2;
    }
    box = *view;
    for (k = 0; k < 3; k++) {
        axis[k].x *= 32768, axis[k].y *= 32768, axis[k].z *= 32768;
    }
    return box_view(&box, middle, half);
}

static void prepare_skin(const GfxFigure *g, Skin *skin)
{
    const Figure *f = g->figure;
    float lo[3], hi[3];
    ProfMark pack = prof_begin();

    s_figure.skin = skin, s_figure.run = skin->run, s_figure.runs = skin->runs;
    skin_move(skin, f, g->bones);
    skin_box(skin, f, lo, hi);
    s_figure.hidden = skin_view(g->screen, &s_figure.view, s_figure.depth, lo, hi);
    s_figure.distance = s_figure.view.w.z;
    s_figure.key = ++s_keys;
    s_figure.shadowHidden = 1;
    if (g->how & FIGURE_SHADOW) {
        s_figure.shadowHidden = skin_view(g->shadow, &s_figure.shadowView, s_figure.shadowDepth, lo, hi);
        s_figure.shadowKey = ++s_keys;
    }
#ifdef EDGE_CHECK
    if (1) {
#else
    if (!s_figure.hidden || !s_figure.shadowHidden) {
#endif
        skin_send(skin, f);
    }
    s_figure.round = ge_round;
    stay_place(f, lo, hi);
    prof_end(PROF_PACK, pack);
}

/* Can the GE move this figure in this picture? Then it also moves the vertices that hold its cloth. bones: ChrSlot[]; cloth: the game moves the loose ones */
int gfx_skin(const void *figure, const void *file, int model, const void *bones, int cloth, int form)
{
    Skin *s = skin_of(figure, file, model, cloth, form);

    if (s && s->hanging) {
        s->keptFor = 0; /* a new step */
        skin_move(s, figure, bones);
        skin_hold(s, figure);
    }
    return s != 0;
}

/* a part of it is drawn a second time with a reflection, for which the CPU needs all vertices */
int gfx_figure_shines(const void *figure)
{
    const SourceModel *m = ((const Figure *)figure)->model;
    int i;

    for (i = 0; i < m->parts; i++) {
        if (m->part[i].flags & 8) {
            return 1;
        }
    }
    return 0;
}

/* the figure's vertices and its views; returns 0 without memory */
static int prepare_figure(const GfxFigure *g, int ctx)
{
    const Figure *f = g->figure;
    Skin *skin = g->moves ? skin_of(f, g->file, g->model, g->cloth, g->form) : 0;
    Model *m = skin ? 0 : find_model(f);
    float lo[3], hi[3];
    ProfMark pack;
    int k, out = 0, far = 1, own;

    s_figure.offset = gs[R_XYOFFSET + ctx];
    s_figure.model = m;
    s_figure.skin = 0;
    if (skin) {
        prepare_skin(g, skin);
        return 1;
    }
    if (!m || !f->positions || !f->normals) { /* not made for the CPU (port_memory.c) */
        return 0;
    }
    s_figure.run = m->run, s_figure.runs = m->runs;
    pack = prof_begin();
    prof_count[COUNT_PACKS]++;
    own = !its_normals(m, f);
    s_figure.vertices = make_vertices(m, f, own, lo, hi);
    for (k = 0; k < 3; k++) {
        out |= !(lo[k] >= m->middle[k] - m->half[k] && hi[k] <= m->middle[k] + m->half[k]);
        far &= (hi[k] - lo[k]) * 4 < m->half[k];
    }
    if (out) { /* seldom: once more, with a box that has the others of this model, too */
        for (k = 0; k < 3; k++) {
            float a = fminf(lo[k], m->middle[k] - m->half[k]), b = fmaxf(hi[k], m->middle[k] + m->half[k]);

            m->middle[k] = (a + b) / 2, m->half[k] = (b - a) * 0.6f + 1;
        }
        ge_vertices_end(s_figure.vertices, s_figure.vertices);
        prof_count[COUNT_REPACKS]++;
        s_figure.vertices = make_vertices(m, f, own, lo, hi);
    }
    prof_end(PROF_PACK, pack);
    s_figure.round = ge_round;
    stay_place(f, lo, hi);
    view_matrix((const Vec *)g->screen, s_figure.offset, &s_figure.view, s_figure.depth);
    s_figure.distance = s_figure.view.w.z;
    s_figure.hidden = box_view(&s_figure.view, m->middle, m->half);
    s_figure.key = ++s_keys;
    if (g->how & FIGURE_SHADOW) {
        view_matrix((const Vec *)g->shadow, s_figure.offset, &s_figure.shadowView, s_figure.shadowDepth);
        s_figure.shadowHidden = box_view(&s_figure.shadowView, m->middle, m->half);
        s_figure.shadowKey = ++s_keys;
    }
    if (far) { /* for the next picture: much too large means fewer steps between the places */
        for (k = 0; k < 3; k++) {
            m->middle[k] = (lo[k] + hi[k]) / 2, m->half[k] = (hi[k] - lo[k]) * 0.6f + 1;
        }
    }
    return 1;
}

static void draw_figure(const FigureRun *run, const FigureVertex *vertices, int passes)
{
    int pass;

    for (pass = 0; pass < passes; pass++) {
        if (pass) {
            ge_second_pass();
        }
        if (s_figure.skin) {
            skin_draw(s_figure.skin, run);
        } else {
            ge_draw_list(FIGURE, vertices, run->list);
        }
    }
    if (s_figure.skin) {
        return;
    }
    gfx_stats.prims++;
    gfx_stats.vertices += run->hi - run->lo;
}

/* The same vertices projected onto the ground, in one color. On the PS2 each second line of the picture stays free (SCANMSK), here the color covers
 * half; the stencil lets it cover each pixel once in a frame. */
static __attribute__((noinline)) void figure_shadow(const GfxFigure *g, const FigureRun *run)
{
    const int prim = g->how & FIGURE_SHADOW_TEXTURED ? 0x350 : 0x200, ctx = 1;
    int passes;

    ge_alpha = 0x80;
    ge_distant = ge_islands = 1;
    passes = ge_state(ctx, prim);
    ge_distant = ge_islands = 0;
    if (!passes) {
        return;
    }
    ge_view(&s_figure.shadowView, s_figure.shadowKey);
    ge_projection(0, s_figure.shadowDepth[0], s_figure.shadowDepth[1]);
    texture_scale(ctx, g->how & FIGURE_TEXTURED ? figure_scale(g->textures, run->texture) : 0);
    ge_set(G_LIGHTING, 0);
    ge_set(G_MATERIAL, g->shadowColor);
    ge_set(G_MATERIAL_ALPHA, 0xFF);
    cull(BOTH);
    if (g->how & FIGURE_SHADOW_HALF) {
        ge_set(G_BLEND, 1);
        ge_set(G_BLEND_FUNC, prim & 0x10 ? GU_SRC_ALPHA | GU_ONE_MINUS_SRC_ALPHA << 4 : GU_FIX | GU_FIX << 4);
        ge_set(G_BLEND_FUNC + 1, 0x808080);
        ge_set(G_BLEND_FUNC + 2, 0x7F7F7F);
        ge_set(G_MATERIAL_ALPHA, 0x80);
        ge_set(G_STENCIL_TEST, 1);
        ge_set(G_STENCIL_FUNC, GU_NOTEQUAL | (ge_frame % 255 + 1) << 8 | 0xFF0000);
        ge_set(G_STENCIL_OP, GU_KEEP | GU_KEEP << 8 | GU_REPLACE << 16);
        ge_set(G_MASK_ALPHA, 0);
    }
    draw_figure(run, s_figure.vertices, passes);
    ge_forget_state();
}

/* What Ch_PacketBuildSpecLight (chr_10EA50.c) makes of the camera and the model's matrix, at the places of VU1's memory: 29 color, 30 to 32 the axes of the
 * reflection, 33 the eye, 34 the direction of the look */
void Ch_PacketBuildSpecLight(void *packet);

/* The specular texture over the figure: its coordinates come from the reflected view vector, everything else from the figure's own vertices. */
static __attribute__((noinline)) void figure_reflection(const Figure *f, const FigureRun *run, int side)
{
    static uint32_t packet[35][4] __attribute__((aligned(16)));
    static uint32_t made;
    const uint32_t *c = packet[29];
    const int prim = 0x50, ctx = 0;
    const Model *m = s_figure.model;
    const int count = run->hi - run->lo, shift = m->wide ? 4 : 0;
    const char *positions = (const char *)f->positions, *normals = (const char *)f->normals;
    const FigureVertex *from = &s_figure.vertices[run->lo];
    FigureVertex *v, *o;
    int passes, i;

    if (made != s_figure.key) {
        made = s_figure.key;
        Ch_PacketBuildSpecLight(packet);
    }
    ge_alpha = c[3];
    ge_distant = ge_islands = 1;
    passes = ge_state(ctx, prim);
    ge_distant = ge_islands = 0;
    if (!passes) {
        return;
    }
    v = o = ge_lines(count * sizeof *v);
    /* C400: eye, C410: look, M500: axes, S420: 0.5 */
    __asm__ volatile("lv.q C400, 0(%0)\n\tlv.q C410, 0(%1)\n\tlv.q C500, 0(%2)\n\tlv.q C510, 16(%2)\n\tlv.q C520, 32(%2)\n\tvfim.s S420, 0.5\n\tvmov.s S421, S420"
                     : : "r"(packet[33]), "r"(packet[34]), "r"(packet[30]) : "memory");
    for (i = run->lo; i < run->hi; i++, from++, o++) {
        const char *p = positions + (m->four[i / 4].rest[i % 4].position << shift), *n = normals + (m->normal[i] << shift);

        if (!((uintptr_t)o & 63)) {
            __asm__ volatile("cache 0x18, 0(%0)" : : "r"(o) : "memory"); /* the line will be written as a whole: no reading before it */
        }
        __asm__ volatile("lv.q C000, 0(%1)\n\tlv.q C010, 0(%2)\n\tlv.q C030, 0(%3)\n\tvsub.t C000, C000, C400\n\tvdot.t S020, C000, C000\n\t"
                         "vdot.t S021, C010, C410\n\tvrsq.s S020, S020\n\tvmul.s S021, S021, S413\n\tvscl.t C000, C000, S020\n\tvscl.t C010, C010, S021\n\t"
                         "vsub.t C000, C000, C010\n\tvdot.t S010, R500, C000\n\tvdot.t S011, R501, C000\n\tvscl.p C010, C010, S403\n\tvadd.p C010, C010, C420\n\t"
                         "vf2in.p C010, C010, 31\n\tvi2s.p S030, C010\n\tsv.q C030, 0(%0)"
                         : : "r"(o), "r"(p), "r"(n), "r"(from) : "memory");
    }
    ge_view(&s_figure.view, s_figure.key);
    ge_projection(0, s_figure.depth[0], s_figure.depth[1]);
    texture_scale(ctx, 1);
    ge_set(G_LIGHTING, 0);
    ge_set(G_MATERIAL, c[0] | c[1] << 8 | c[2] << 16);
    ge_set(G_MATERIAL_ALPHA, figure_alpha(c[3]));
    cull(side);
    draw_figure(run, v - run->lo, passes);
}

/* whether a run's texture repeats */
static inline void figure_wrap(const GfxFigure *g, const FigureRun *r)
{
    const uint64_t tex0 = gs[R_TEX0 + 1], clamp = gs[R_CLAMP + 1];
    const int half = ((const SourceTexture *)g->textures + r->texture)->half, inside = (r->reach & 15) <= (int)BITS(tex0, 26, 4) + half && r->reach >> 4 <= (int)BITS(tex0, 30, 4) + half;

    ge_set(G_TEXTURE_WRAP, inside ? 0x101 : (BITS(clamp, 0, 2) == 1 || BITS(clamp, 0, 2) == 2) | (BITS(clamp, 2, 2) == 1 || BITS(clamp, 2, 2) == 2) << 8);
}

/* what the program for figures (vu/vu1_prog1.vsm) does with a model, see gfx_figure.h */
void gfx_figure(const GfxFigure *g)
{
    const Figure *f = g->figure;
    const int ctx = 1, prim = 0x240 | (g->how & FIGURE_FOG ? 0x20 : 0);
    const FigureRun *r, *end;
    int material = -1, texture = -1;

    ge_flush();
    ge_reserve(0); /* a list that is nearly full ends here */
    if (gfx_skip || !prepare_figure(g, ctx)) {
        return;
    }
    s_figure.material[3] = g->alpha;
#ifdef EDGE_CHECK
    EDGE_MARK(s_edgeFigure == f ? 2 : s_figure.hidden ? 1 : 0);
    s_figure.hidden = 0;
#endif
    for (r = s_figure.run, end = r + s_figure.runs; r < end; r++) {
        const int side = r->flags & 4 || g->how & FIGURE_BOTH_SIDES ? BOTH : CLOCKWISE, reflects = r->flags & 8 && g->how & FIGURE_REFLECTS && !s_figure.skin;

        if (r->texture != texture && g->how & FIGURE_TEXTURED) {
            const SourceTexture *t = (const SourceTexture *)g->textures + r->texture;

            texture = r->texture;
            gs_write(R_TEX0 + 1, t->tex0);
            gs_write(R_ALPHA + 1, (uint32_t)t->mode | (uint64_t)(uint32_t)t->fix << 32);
        }
        if (r->lo >= r->hi) {
            continue;
        }
        ge_reserve(reflects ? (r->hi - r->lo) * sizeof(FigureVertex) + 256 : 0);
        if (s_figure.round != ge_round) { /* the vertices are gone */
            prepare_figure(g, ctx);
        }
        TRACE("  figure %p run %d flags %x material %d tex0 %llx test %llx alpha %llx\n", f, (int)(r - s_figure.run), r->flags, r->material,
              (unsigned long long)gs[R_TEX0 + ctx], (unsigned long long)gs[R_TEST + ctx], (unsigned long long)gs[R_ALPHA + ctx]);
        if (!s_figure.hidden) {
            int passes;

            ge_alpha = g->alpha > 0 ? (int)g->alpha : 0;
            ge_distant = ge_islands = 1;
            passes = ge_state(ctx, prim | (r->flags & 2 && g->how & FIGURE_TEXTURED ? 0x110 : 0));
            ge_distant = ge_islands = 0;
            if (passes) {
                ge_view(&s_figure.view, s_figure.key);
                vu1_depth[0] = s_figure.depth[0], vu1_depth[1] = s_figure.depth[1];
                ge_projection(0, vu1_depth[0], vu1_depth[1]);
                fog(vec(38), s_figure.distance, s_figure.distance); /* of its origin: a figure is small. The setup packet has the fog (Ch_PacketBuildDrawSetup) */
                texture_scale(ctx, figure_scale(g->textures, texture));
                if (r->flags & 2 && g->how & FIGURE_TEXTURED) {
                    figure_wrap(g, r);
                }
                ge_set(G_LIGHTING, 1);
                ge_set(G_VERTEX_COLOR, 0);
                ge_set(G_EMISSIVE, 0);
                ge_set(G_AMBIENT_ALPHA, 0xFF);
                ge_set(G_MATERIAL, 0xFFFFFF);
                if (r->material != material) {
                    const uint8_t *c = (const uint8_t *)g->materials[r->material];

                    material = r->material;
                    s_figure.material[0] = c[4] * g->shade[0] * 2, s_figure.material[1] = c[5] * g->shade[1] * 2, s_figure.material[2] = c[6] * g->shade[2] * 2;
                    figure_lights(g);
                } else {
                    ge_set(G_MATERIAL_ALPHA, figure_alpha(g->alpha));
                }
                cull(side);
                draw_figure(r, s_figure.vertices, passes);
            }
        }
        if (g->how & FIGURE_SHADOW && !s_figure.shadowHidden) {
            figure_shadow(g, r);
        }
        if (reflects && !s_figure.hidden) {
            figure_reflection(f, r, side);
        }
    }
#ifdef EDGE_CHECK
    EDGE_MARK(0);
#endif
    skin_drawn();
}

static void texture_matrix(const float *m);

/* The mode of the texture's places by the matrix, from the normalized normal; the matrix for a place (1 + the turned normal) / 2 in the whole texture */
static void ice_matrix(int ctx, const float (*t)[4])
{
    const float w = 1.0f / ge_texture->w, h = 1.0f / ge_texture->h, u = (1 << BITS(gs[R_TEX0 + ctx], 26, 4)) * ge_uv[0] * w / 2, v = (1 << BITS(gs[R_TEX0 + ctx], 30, 4)) * ge_uv[1] * h / 2;
    const float m[12] = { t[0][0] * u, t[0][1] * v, 0, t[1][0] * u, t[1][1] * v, 0, t[2][0] * u, t[2][1] * v, 0, u + ge_uv[2] * w, v + ge_uv[3] * h, 1 };

    texture_matrix(m);
    ge_set(G_TEXTURE_FROM, 1 | 2 << 8);
}

/* a figure in ice, see gfx_figure.h */
void gfx_figure_ice(const GfxFigure *g, const GfxIce *ice)
{
    const int ctx = 0, prim = 0x50;
    const FigureRun *r, *end;
    int shines, texture = -1, i;

    ge_flush();
    ge_reserve(0);
    if (gfx_skip || !prepare_figure(g, ctx) || s_figure.hidden) {
        return;
    }
    for (i = 0; i < 3; i++) {
        s_figure.material[i] = 128;
    }
    s_figure.material[3] = g->alpha;
    for (shines = g->alpha <= 0; shines < (ice->alpha > 0 ? 2 : 1); shines++) {
        if (shines) {
            gs_write(R_TEX0 + ctx, ice->texture);
        }
        gs_write(R_ALPHA + ctx, (uint64_t)0x80 << 32 | (shines ? 0x48 : 0x44));
        for (r = s_figure.run, end = r + s_figure.runs; r < end; r++) {
            const float alpha = shines ? ice->alpha : g->alpha;
            int passes;

            if (r->lo >= r->hi) {
                continue;
            }
            if (!shines && r->texture != texture) {
                texture = r->texture;
                gs_write(R_TEX0 + ctx, ((const SourceTexture *)g->textures + texture)->tex0);
            }
            ge_reserve(0);
            if (s_figure.round != ge_round) { /* the vertices are gone */
                prepare_figure(g, ctx);
            }
            ge_alpha = (int)alpha;
            ge_distant = ge_islands = !shines;
            passes = ge_state(ctx, prim);
            ge_distant = ge_islands = 0;
            if (!passes || !ge_texture) {
                continue;
            }
            ge_view(&s_figure.view, s_figure.key);
            ge_projection(0, s_figure.depth[0], s_figure.depth[1]);
            cull(ice->front ? CLOCKWISE : COUNTER);
            ge_set(G_LIGHTING, !shines);
            if (shines) {
                ice_matrix(ctx, ice->turn);
                ge_set(G_MATERIAL, 0x808080);
                ge_set(G_MATERIAL_ALPHA, figure_alpha(alpha * ge_alphaScale / 256 + ge_alphaAdd));
            } else {
                texture_scale(ctx, figure_scale(g->textures, texture));
                ge_set(G_VERTEX_COLOR, 0);
                ge_set(G_EMISSIVE, 0);
                ge_set(G_AMBIENT_ALPHA, 0xFF);
                ge_set(G_MATERIAL, 0xFFFFFF);
                figure_lights(g);
            }
            draw_figure(r, s_figure.vertices, passes);
            ge_set(G_TEXTURE_FROM, 0);
        }
    }
    skin_drawn();
}

/* the models of the crystals */
typedef struct { uint32_t flags, groups, positions, normals; int16_t faces; } CrystalMesh;
typedef struct { int8_t flag, kind; int16_t count; uint32_t unused, tex0[2]; } CrystalGroup;
typedef struct { uint8_t color[3][4]; uint16_t position[3], pad, uv[3][2], normal[3], unused; } CrystalFace;
typedef struct { int16_t x, y, z; } Short3;
#define CRYSTAL_FACE 3 /* the kind of a group */
#define CRYSTAL_RUNS 32

/* as the GE reads them; n: a normal of 4096 */
typedef struct { float u, v; uint32_t c; Short3 p; int16_t none; } ThroughVertex;
typedef struct { uint16_t u, v; uint32_t c; Short3 p; int16_t none; } SkinVertex;
typedef struct { uint32_t c; Short3 n, p; } GlossVertex;

/* The original draws the three passes of a triangle, then the next triangle: a later one covers the earlier ones, whatever their depths. Here the first
 * pass of all of them leaves the depth of the last one, and the others are drawn where they have this depth. */
void gfx_crystals(const GfxCrystals *g)
{
    static struct { uint64_t tex0; int lo, hi; } runs[CRYSTAL_RUNS];
    const int ctx = 0, prim = 0x50;
    ThroughVertex *through, *a;
    SkinVertex *skin, *b;
    GlossVertex *gloss, *c;
    ScePspFMatrix4 view;
    ScePspFVector4 *axis = &view.x;
    float depth[2];
    const uint64_t test = gs[R_TEST + ctx], zbuf = gs[R_ZBUF + ctx];
    int i, j, k, corners = 0, count = 0, pass, most = 0;

    ge_flush();
    if (gfx_skip) {
        return;
    }
    for (i = 0; i < GFX_CRYSTALS; i++) {
        most += ((const CrystalMesh *)g->mesh[i])->faces * 3;
    }
    ge_reserve(most * (sizeof *a + sizeof *b + sizeof *c) + 256);
    through = a = ge_lines(most * sizeof *a), skin = b = ge_lines(most * sizeof *b), gloss = c = ge_lines(most * sizeof *c);
    for (i = 0; i < GFX_CRYSTALS; i++) {
        const CrystalMesh *mesh = g->mesh[i];
        const CrystalGroup *group = (const CrystalGroup *)((const char *)mesh + mesh->groups);
        const Short3 *positions = (const Short3 *)((const char *)mesh + mesh->positions), *normals = (const Short3 *)((const char *)mesh + mesh->normals);
        const float (*place)[4] = g->place[i];
        int left;

        for (left = mesh->faces; left > 0; left -= group->count, group = (const CrystalGroup *)((const CrystalFace *)(group + 1) + group->count)) {
            const CrystalFace *face = (const CrystalFace *)(group + 1);
            const uint64_t tex0 = (uint64_t)group->tex0[1] << 32 | group->tex0[0];

            if (group->kind != CRYSTAL_FACE) {
                continue;
            }
            if (!count || (runs[count - 1].tex0 != tex0 && count < CRYSTAL_RUNS)) {
                runs[count].tex0 = tex0, runs[count++].lo = corners;
            }
            for (j = 0; j < group->count; j++, face++) {
                for (k = 0; k < 3; k++, place++, a++, b++, c++) {
                    const uint8_t *color = face->color[k];
                    const uint32_t rgb = color[0] | color[1] << 8 | color[2] << 16;
                    const Short3 p = positions[face->position[k]];

                    a->u = (*place)[0], a->v = (*place)[1], a->c = rgb | 0xFF000000, a->p = p;
                    b->u = face->uv[k][0], b->v = face->uv[k][1], b->c = rgb | figure_alpha(color[3] * g->alpha >> 7) << 24, b->p = p;
                    c->c = rgb, c->n = normals[face->normal[k]], c->p = p;
                }
            }
            corners += group->count * 3;
            runs[count - 1].hi = corners;
        }
    }
    if (!corners) {
        return;
    }
    view_matrix((const Vec *)g->screen, gs[R_XYOFFSET + ctx], &view, depth);
    for (k = 0; k < 3; k++) {
        axis[k].x *= 32768, axis[k].y *= 32768, axis[k].z *= 32768;
    }
    s_keys++;
    gs_write(R_TEST + ctx, 0x3000D); /* alpha > 0, any depth */
    gs_write(R_ZBUF + ctx, 0x01000108);
    gs_write(R_CLAMP + ctx, ((const CrystalMesh *)g->mesh[0])->flags & 4 ? 0 : 5);
    gs_write(R_TEXA, (uint64_t)0x80 << 32 | 0x8080);
    for (pass = 0; pass < 3; pass++) {
        for (i = 0; i < (pass == 1 ? count : 1); i++) {
            const int lo = pass == 1 ? runs[i].lo : 0, n = (pass == 1 ? runs[i].hi : corners) - lo;

            gs_write(R_TEX0 + ctx, pass == 0 ? g->picture : pass == 1 ? runs[i].tex0 : g->shine);
            gs_write(R_ALPHA + ctx, (uint64_t)0x80 << 32 | (pass ? 0x48 : 0x64)); /* added; instead of the picture */
            ge_alpha = pass == 1 ? g->alpha : pass ? g->shineAlpha : 0x80;
            if (!ge_state(ctx, prim) || !ge_texture) {
                continue;
            }
            ge_view(&view, s_keys);
            ge_projection(0, depth[0], depth[1]);
            cull(BOTH);
            ge_set(G_LIGHTING, 0);
            if (pass == 0) { /* black is not drawn, but the depth is */
                ge_set(G_ALPHA_TEST, 0);
                ge_set(G_BLEND, 1);
                ge_set(G_BLEND_FUNC, GU_SRC_ALPHA | GU_ONE_MINUS_SRC_ALPHA << 4);
                texture_scale(ctx, 1);
                ge_draw(GU_TRIANGLES, GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_16BIT | GU_TRANSFORM_3D, sizeof *a, n, through, 0);
                continue;
            }
            ge_set(G_DEPTH_FUNC, GU_EQUAL);
            ge_set(G_DEPTH_MASK, 1);
            if (pass == 1) {
                texture_scale(ctx, 8);
                ge_draw(GU_TRIANGLES, GU_TEXTURE_16BIT | GU_COLOR_8888 | GU_VERTEX_16BIT | GU_TRANSFORM_3D, sizeof *b, n, skin + lo, 0);
                continue;
            }
            ice_matrix(ctx, g->turn);
            ge_set(G_LIGHTING, 1); /* no light is on: the vertex's color, and one alpha for all */
            for (k = 0; k < 3; k++) {
                ge_set(G_LIGHT + k, 0);
            }
            ge_set(G_VERTEX_COLOR, 1);
            ge_set(G_EMISSIVE, 0);
            ge_set(G_AMBIENT, 0xFFFFFF);
            ge_set(G_AMBIENT_ALPHA, figure_alpha(g->shineAlpha * ge_alphaScale / 256.0f + ge_alphaAdd));
            ge_draw(GU_TRIANGLES, GU_COLOR_8888 | GU_NORMAL_16BIT | GU_VERTEX_16BIT | GU_TRANSFORM_3D, sizeof *c, n, gloss, 0);
            ge_set(G_TEXTURE_FROM, 0);
        }
    }
    gs_write(R_TEST + ctx, test);
    gs_write(R_ZBUF + ctx, zbuf);
    gfx_stats.prims += 3;
    gfx_stats.vertices += corners * 3;
}

/* ---------------------------------------------------------------- maps */

typedef struct { int16_t u, v; uint32_t c; float x, y, z; } MapVertex;
#define MAP (GU_TEXTURE_16BIT | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D)

static void map_matrices(void)
{
    Vec m[4], screen[4];

    __asm__ volatile("lv.q C000, 0(%1)\n\tlv.q C010, 16(%1)\n\tlv.q C020, 32(%1)\n\tlv.q C030, 48(%1)\n\t"
                     "lv.q C100, 0(%2)\n\tlv.q C110, 16(%2)\n\tlv.q C120, 32(%2)\n\tlv.q C130, 48(%2)\n\tvmmul.q M200, M000, M100\n\t"
                     "lv.q C000, 0(%3)\n\tlv.q C010, 16(%3)\n\tlv.q C020, 32(%3)\n\tlv.q C030, 48(%3)\n\tvmmul.q M100, M000, M200\n\t"
                     "lv.q C000, 0(%4)\n\tlv.q C010, 16(%4)\n\tlv.q C020, 32(%4)\n\tlv.q C030, 48(%4)\n\tvmmul.q M200, M000, M100\n\t"
                     "sv.q C200, 0(%0)\n\tsv.q C210, 16(%0)\n\tsv.q C220, 32(%0)\n\tsv.q C230, 48(%0)"
                     : : "r"(screen), "r"(vec(0x14)), "r"(vec(0x10)), "r"(vec(0x0C)), "r"(vec(0x08)) : "memory");
    if (memcmp(screen, s_map.screen, sizeof screen)) { /* many objects have the same */
        memcpy(s_map.screen, screen, sizeof screen);
        s_map.moved = 1;
    }
    if (s_entry == 2) { /* reflection: normals to view space, then the texture's matrix */
        multiply(m, vec(0x0C), vec(0x14));
        multiply(s_map.normal, vec(0x20), m);
    } else if (s_entry == 4) { /* lights */
        memcpy(m, vec(0x14), 48);
        m[3].x = m[3].y = m[3].z = 0;
        m[3].w = 1;
        multiply(s_map.normal, vec(0x18), m);
    }
}

typedef struct { float p[4], c[4], t[4]; } __attribute__((aligned(16))) ClipVertex; /* place and 1; color; place in the texture */

static int clip(ClipVertex *out, const ClipVertex *in, int n, const Plane *plane)
{
    int i, m = 0;
    float d[12];

    __asm__ volatile("lv.q C100, 0(%0)" : : "r"(plane), "m"(*plane));
    for (i = 0; i < n; i++) {
        __asm__ volatile("lv.q C000, 0(%1)\n\tvdot.q S010, C100, C000\n\tsv.s S010, %0" : "=m"(d[i]) : "r"(&in[i]), "m"(in[i]));
    }
    for (i = 0; i < n; i++) {
        const int next = i + 1 < n ? i + 1 : 0;

        if (d[i] >= 0) {
            out[m++] = in[i];
        }
        if ((d[i] >= 0) != (d[next] >= 0)) { /* a + (b - a) * da / (da - db) */
            __asm__ volatile("lv.s S130, %4\n\tlv.s S131, %5\n\tlv.q C000, 0(%1)\n\tlv.q C010, 16(%1)\n\tlv.q C020, 32(%1)\n\tvsub.s S131, S130, S131\n\t"
                             "lv.q C100, 0(%2)\n\tlv.q C110, 16(%2)\n\tlv.q C120, 32(%2)\n\tvdiv.s S130, S130, S131\n\t"
                             "vsub.q C100, C100, C000\n\tvsub.q C110, C110, C010\n\tvsub.q C120, C120, C020\n\t"
                             "vscl.q C100, C100, S130\n\tvscl.q C110, C110, S130\n\tvscl.q C120, C120, S130\n\t"
                             "vadd.q C000, C000, C100\n\tvadd.q C010, C010, C110\n\tvadd.q C020, C020, C120\n\t"
                             "sv.q C000, 0(%3)\n\tsv.q C010, 16(%3)\n\tsv.q C020, 32(%3)"
                             : "=m"(out[m]) : "r"(&in[i]), "r"(&in[next]), "r"(&out[m]), "m"(d[i]), "m"(d[next]), "m"(in[i]), "m"(in[next]));
            m++;
        }
    }
    return m;
}

/* the picture shows nothing of the triangle: outside of an edge, or its back */
static int hidden(const MapVertex *v, int side)
{
    int out;
    int turn; /* the bits of a float */

    /* the places against the four edges: which are negative for all three? */
    __asm__ volatile("lv.s S000, 8(%1)\n\tlv.s S001, 12(%1)\n\tlv.s S002, 16(%1)\n\tvone.s S003\n\tlv.s S010, 28(%1)\n\tlv.s S011, 32(%1)\n\tlv.s S012, 36(%1)\n\tvone.s S013\n\t"
                     "lv.s S020, 48(%1)\n\tlv.s S021, 52(%1)\n\tlv.s S022, 56(%1)\n\tvone.s S023\n\t"
                     "lv.q C100, 16(%2)\n\tlv.q C110, 32(%2)\n\tlv.q C120, 48(%2)\n\tlv.q C130, 64(%2)\n\t"
                     "vtfm4.q C200, M100, C000\n\tvtfm4.q C210, M100, C010\n\tvtfm4.q C220, M100, C020\n\tvmax.q C200, C200, C210\n\tvmax.q C200, C200, C220\n\t"
                     "vi2c.q S230, C200\n\tmfv %0, S230" : "=r"(out) : "r"(v), "r"(s_map.edge), "m"(v[0]), "m"(v[1]), "m"(v[2]));
    if (out & 0x80808080) {
        return 1;
    }
    if (side == BOTH) {
        return 0;
    }
    __asm__ volatile("lv.q C100, 0(%1)\n\tlv.q C110, 16(%1)\n\tlv.q C120, 32(%1)\n\tlv.q C130, 48(%1)\n\t"
                     "vtfm4.q C200, E100, C000\n\tvtfm4.q C210, E100, C010\n\tvtfm4.q C220, E100, C020\n\t"
                     "vcrsp.t C000, C210, C220\n\tvdot.t S010, C200, C000\n\tmfv %0, S010" : "=r"(turn) : "r"(&s_map.view));
    return turn <= 0;
}

#define POLYGON 8 /* 3 corners, 5 cuts */
#define CUT_MOST ((POLYGON - 2) * 3)

/* cuts a triangle at the planes (bits as in vertices_out); returns the number of vertices of the triangles that are left */
static int cut(MapVertex *o, const MapVertex *p, unsigned planes)
{
    ClipVertex a[2][POLYGON + 4];
    MapVertex done[POLYGON + 4];
    int i, k, n = 3, now = 0;

    for (i = 0; i < 3; i++) {
        __asm__ volatile("lv.s S000, 8(%1)\n\tlv.s S001, 12(%1)\n\tlv.s S002, 16(%1)\n\tvone.s S003\n\tlv.s S010, 4(%1)\n\tlv.s S020, 0(%1)\n\tvzero.p C022\n\t"
                         "vuc2ifs.s C010, S010\n\tvs2i.s C020, S020\n\tvi2f.q C010, C010, 23\n\tvi2f.p C020, C020, 16\n\t"
                         "sv.q C000, 0(%2)\n\tsv.q C010, 16(%2)\n\tsv.q C020, 32(%2)" : "=m"(a[0][i]) : "r"(p + i), "r"(&a[0][i]), "m"(p[i]));
    }
    for (k = 0; k < 5 && n; k++) {
        if (planes >> (k ? k * 8 - 1 : 0) & 1) {
            n = clip(a[!now], a[now], n, &s_map.guard[k]);
            now = !now;
        }
    }
    if (n < 3) {
        return 0;
    }
    for (i = 0; i < n; i++) {
        __asm__ volatile("lv.q C000, 0(%1)\n\tlv.q C010, 16(%1)\n\tlv.q C020, 32(%1)\n\tvf2iz.q C010, C010, 23\n\tvf2iz.p C020, C020, 16\n\t"
                         "vi2uc.q S010, C010\n\tvi2s.p S020, C020\n\t"
                         "sv.s S020, 0(%2)\n\tsv.s S010, 4(%2)\n\tsv.s S000, 8(%2)\n\tsv.s S001, 12(%2)\n\tsv.s S002, 16(%2)"
                         : "=m"(done[i]) : "r"(&a[now][i]), "r"(&done[i]), "m"(a[now][i]));
    }
    for (i = 1; i + 1 < n; i++, o += 3) {
        o[0] = done[0], o[1] = done[i], o[2] = done[i + 1];
    }
    return (n - 2) * 3;
}

static void planes(void)
{
    static const float inside[4] = { 1.001f / 1800, 1.001f / (1800 - 512), 1.001f / 1800, 1.001f / (1800 - 416) };
    const float far = 1800;
    int i;

    /* R100, R101, R102: x, y and w of a point. The edges w - near, x, 512 * w - x, y, 416 * w - y are C200..C230 and C300, the guards w - near,
     * far * w + x, far * w - x, far * w + y, far * w - y the first of these and C310, C320, C330, C000 */
    __asm__ volatile("ulv.q C100, 0(%0)\n\tulv.q C110, 16(%0)\n\tulv.q C120, 32(%0)\n\tulv.q C130, 48(%0)\n\t"
                     "mtv %3, S010\n\tmtv %4, S011\n\tvfim.s S012, 512\n\tvfim.s S013, 416\n\t"
                     "vmov.q C200, R102\n\tvsub.s S203, S203, S010\n\tvmov.q C210, R100\n\tvscl.q C220, R102, S012\n\tvmov.q C230, R101\n\tvscl.q C300, R102, S013\n\t"
                     "vscl.q C020, R102, S011\n\tvsub.q C220, C220, C210\n\tvsub.q C300, C300, C230\n\t"
                     "vadd.q C310, C020, C210\n\tvsub.q C320, C020, C210\n\tvadd.q C330, C020, C230\n\tvsub.q C000, C020, C230\n\t"
                     "sv.q C200, 0(%1)\n\tsv.q C210, 16(%1)\n\tsv.q C220, 32(%1)\n\tsv.q C230, 48(%1)\n\tsv.q C300, 64(%1)\n\t"
                     "sv.q C200, 0(%2)\n\tsv.q C310, 16(%2)\n\tsv.q C320, 32(%2)\n\tsv.q C330, 48(%2)\n\tsv.q C000, 64(%2)"
                     : : "r"(&s_map.view), "r"(s_map.edge), "r"(s_map.guard), "r"(s_near), "r"(far) : "memory");
    for (i = 0; i < 5; i++) { /* a box around c with the half size e reaches from n * c + w - |n| * e to n * c + w + |n| * e */
        __asm__ volatile("lv.q C010, 0(%0)\n\tlv.q C020, 0(%1)\n\tvdot.t S030, C010, C010\n\tvmov.q C010, C010[|x|,|y|,|z|,0]\n\tvmov.q C020, C020[|x|,|y|,|z|,0]\n\t"
                         "vsqrt.s S030, S030\n\tsv.q C010, 0(%2)\n\tsv.q C020, 0(%3)\n\tsv.s S030, 0(%4)"
                         : : "r"(&s_map.edge[i]), "r"(&s_map.guard[i]), "r"(&s_map.edgeSize[i]), "r"(&s_map.guardSize[i]), "r"(&s_map.length[(i + 4) % 5]) : "memory");
    }
    /* A point of the picture has at least so much * w of each guard between it and the outside, and along a side of the length l that is at most
     * l * the length of the guard. */
    __asm__ volatile("ulv.q C010, 0(%1)\n\tvdot.t S020, C310, C310\n\tvdot.t S021, C320, C320\n\tvdot.t S022, C330, C330\n\tvdot.t S023, C000, C000\n\t"
                     "vsqrt.q C020, C020\n\tvmul.q C020, C020, C010\n\tvmax.p C020, C020, C022\n\tvmax.s S020, S020, S021\n\tsv.s S020, 0(%0)"
                     : : "r"(&s_map.length[5]), "r"(inside) : "memory");
}

static void matrices_changed(void)
{
    const uint32_t *offset = (const uint32_t *)&gs[R_XYOFFSET];

    if (s_map.moved || offset[0] != s_map.offset[0] || offset[1] != s_map.offset[1]) {
        s_map.moved = 0;
        s_map.offset[0] = offset[0], s_map.offset[1] = offset[1];
        view_matrix(s_map.screen, gs[R_XYOFFSET], &s_map.view, s_map.depth); /* both contexts have the same offset */
        s_near = s_map.depth[1] / (16777216.0f - s_map.depth[0]);
        s_near = s_near > 0.01f ? s_near : 0.01f;
        planes();
        s_map.key = ++s_keys;
    }
    vu1_depth[0] = s_map.depth[0], vu1_depth[1] = s_map.depth[1];
}

/* What is around the vertices: the middle, half of the size. */
typedef struct { float x, y, z, sx, sy, sz; } Box;

static Box box_of(const float *lo, const float *hi)
{
    return (Box){ (lo[0] + hi[0]) / 2, (lo[1] + hi[1]) / 2, (lo[2] + hi[2]) / 2, (hi[0] - lo[0]) / 2, (hi[1] - lo[1]) / 2, (hi[2] - lo[2]) / 2 };
}

/* 1 = nothing of the box is in the picture. depth: the nearest and farthest w */
static int outside(const Box *b, float *depth)
{
    int r;

    __asm__ volatile(
        "lv.s S000, 0(%1)\n\tlv.s S001, 4(%1)\n\tlv.s S002, 8(%1)\n\tvone.s S003\n\t"
        "lv.s S010, 12(%1)\n\tlv.s S011, 16(%1)\n\tlv.s S012, 20(%1)\n\tvzero.s S013\n\t"
        "lv.q C100, 16(%2)\n\tlv.q C110, 32(%2)\n\tlv.q C120, 48(%2)\n\tlv.q C130, 64(%2)\n\t"
        "lv.q C200, 16(%3)\n\tlv.q C210, 32(%3)\n\tlv.q C220, 48(%3)\n\tlv.q C230, 64(%3)\n\t"
        "lv.q C300, 0(%2)\n\tlv.q C310, 0(%3)\n\t"
        "vdot.q S020, C100, C000\n\tvdot.q S021, C110, C000\n\tvdot.q S022, C120, C000\n\tvdot.q S023, C130, C000\n\t"
        "vdot.q S030, C200, C010\n\tvdot.q S031, C210, C010\n\tvdot.q S032, C220, C010\n\tvdot.q S033, C230, C010\n\t"
        "vdot.q S320, C300, C000\n\tvdot.q S321, C310, C010\n\t"
        "vadd.q C020, C020, C030\n\tvsub.s S330, S320, S321\n\tvadd.s S331, S320, S321\n\t"
        "mfv %0, S020\n\tmfv $8, S021\n\tmfv $9, S022\n\tor %0, %0, $8\n\tmfv $8, S023\n\tor %0, %0, $9\n\tmfv $9, S331\n\tor %0, %0, $8\n\tor %0, %0, $9\n\t"
        "sv.s S330, 0(%4)\n\tsv.s S331, 4(%4)"
        : "=&r"(r) : "r"(b), "r"(s_map.edge), "r"(s_map.edgeSize), "r"(depth) : "$8", "$9", "memory");
    depth[0] += s_near, depth[1] += s_near;
    return r < 0;
}

/* a bit for each plane of the GE's area that goes through the box or has it behind */
static unsigned reaches_out(const Box *b)
{
    unsigned r;

    __asm__ volatile(
        "lv.s S000, 0(%1)\n\tlv.s S001, 4(%1)\n\tlv.s S002, 8(%1)\n\tvone.s S003\n\t"
        "lv.s S010, 12(%1)\n\tlv.s S011, 16(%1)\n\tlv.s S012, 20(%1)\n\tvzero.s S013\n\t"
        "lv.q C100, 16(%2)\n\tlv.q C110, 32(%2)\n\tlv.q C120, 48(%2)\n\tlv.q C130, 64(%2)\n\t"
        "lv.q C200, 16(%3)\n\tlv.q C210, 32(%3)\n\tlv.q C220, 48(%3)\n\tlv.q C230, 64(%3)\n\t"
        "lv.q C300, 0(%2)\n\tlv.q C310, 0(%3)\n\t"
        "vdot.q S020, C100, C000\n\tvdot.q S021, C110, C000\n\tvdot.q S022, C120, C000\n\tvdot.q S023, C130, C000\n\t"
        "vdot.q S030, C200, C010\n\tvdot.q S031, C210, C010\n\tvdot.q S032, C220, C010\n\tvdot.q S033, C230, C010\n\t"
        "vdot.q S320, C300, C000\n\tvdot.q S321, C310, C010\n\t"
        "vsub.q C020, C020, C030\n\tvsub.s S330, S320, S321\n\t"
        "mfv %0, S330\n\tsrl %0, %0, 31\n\t"
        "mfv $8, S020\n\tsrl $8, $8, 31\n\tins %0, $8, 1, 1\n\tmfv $8, S021\n\tsrl $8, $8, 31\n\tins %0, $8, 2, 1\n\t"
        "mfv $8, S022\n\tsrl $8, $8, 31\n\tins %0, $8, 3, 1\n\tmfv $8, S023\n\tsrl $8, $8, 31\n\tins %0, $8, 4, 1"
        : "=&r"(r) : "r"(b), "r"(s_map.guard), "r"(s_map.guardSize) : "$8", "memory");
    return r;
}

/* the same for each vertex: bit 0 = the near plane, bits 7, 15, 23, 31 = the sides (the signs of the distances) */
static void vertices_out(uint32_t *code, const MapVertex *v, int n)
{
    __asm__ volatile("lv.q C100, 16(%0)\n\tlv.q C110, 32(%0)\n\tlv.q C120, 48(%0)\n\tlv.q C130, 64(%0)\n\tlv.q C300, 0(%0)\n\tvone.s S003" : : "r"(s_map.guard) : "memory");
    for (; n > 0; n--, v++, code++) {
        uint32_t sides, near;

        __asm__ volatile("lv.s S000, 8(%2)\n\tlv.s S001, 12(%2)\n\tlv.s S002, 16(%2)\n\tvtfm4.q C020, M100, C000\n\tvdot.q S320, C300, C000\n\t"
                         "vi2c.q S330, C020\n\tmfv %1, S320\n\tmfv %0, S330" : "=r"(sides), "=r"(near) : "r"(v), "m"(*v));
        *code = (sides & 0x80808080) | near >> 31;
    }
}

/* copied: the vertices lie in memory that is used again */
static int s_moveU, s_moveV; /* added to the texture coordinates */
static int s_tint; /* the colors change: 1 = by the GE, and the colors for it; 2 = by the CPU, only for the map's lists: the GE can not take anything away */
static uint32_t s_tintScale, s_tintAlpha, s_tintAdd;

/* Reflections: the place in the texture comes from the vertex's normal, turned to the view. The GE does it with its texture matrix. */
typedef struct { uint32_t c; int8_t n[4]; float x, y, z; } ShineVertex; /* normals * 127 */
#define SHINE (GU_COLOR_8888 | GU_NORMAL_8BIT | GU_VERTEX_32BITF | GU_TRANSFORM_3D)
static int s_shine; /* the vertices are such */

static void texture_matrix(const float *m)
{
    static float now[12];
    int i;

    if (memcmp(now, m, sizeof now)) {
        memcpy(now, m, sizeof now);
        ge_put(G_TEXTURE_MATRIX, 0);
        for (i = 0; i < 12; i++) {
            union { float f; uint32_t u; } value = { m[i] };

            ge_put(G_TEXTURE_MATRIX + 1, value.u >> 8);
        }
    }
}

static void shine_matrix(int ctx)
{
    const Vec *r = s_map.normal;
    float w = 1.0f / ge_texture->w, h = 1.0f / ge_texture->h, u = (1 << BITS(gs[R_TEX0 + ctx], 26, 4)) * ge_uv[0] * w / 2, v = (1 << BITS(gs[R_TEX0 + ctx], 30, 4)) * ge_uv[1] * h / 2;
    const float unit = 128 / 127.0f; /* the GE takes the normal's bytes as 1 / 128 */
    float m[12] = { r[0].x * u * unit, r[0].z * v * unit, 0, r[1].x * u * unit, r[1].z * v * unit, 0, r[2].x * u * unit, r[2].z * v * unit, 0, u + ge_uv[2] * w, v + ge_uv[3] * h, 1 };

    texture_matrix(m);
}

/* a triangle of them as other vertices, for the CPU's cuts */
static const MapVertex *shine_plain(const MapVertex *v)
{
    static MapVertex o[3];
    const ShineVertex *p = (const ShineVertex *)v;
    const Vec *r = s_map.normal;
    int i;

    for (i = 0; i < 3; i++, p++) {
        float x = p->n[0] / 127.0f, y = p->n[1] / 127.0f, z = p->n[2] / 127.0f;

        o[i] = (MapVertex){ (int16_t)((r[0].x * x + r[1].x * y + r[2].x * z + 1) * 2048), (int16_t)((r[0].z * x + r[1].z * y + r[2].z * z + 1) * 2048), p->c, p->x, p->y, p->z };
    }
    return o;
}

static struct { float depth[2]; unsigned out; int passes; } s_now; /* the batch that is drawn: nearest and farthest w, reaches_out, ge_state */

/* The GE's state for a batch that is in the picture, color: of its first vertex. Returns 0 if nothing is drawn. Memory for vertices only after this:
 * a texture's upload can begin the list anew. There is room for the batch's own ones, the index and the cut triangles. */
static int map_begin(const Box *box, int prim, uint32_t color)
{
    s_now.out = reaches_out(box);
    ge_flush();
    ge_alpha = s_tint ? (color >> 24) * s_tintAlpha / 510 : color >> 25;
    ge_distant = 1;
    s_now.passes = ge_state(prim >> 9 & 1, prim);
    ge_distant = 0;
    if (!s_now.passes) {
        return 0;
    }
    ge_reserve(3 * 128 * (2 + sizeof(MapVertex)) + 128 * CUT_MOST * sizeof(MapVertex) + 256);
    return 1;
}

/* Memory for a batch's vertices of this picture, at most 128, all of which are written: the cache does not read their lines before it. There is
 * room for whole groups of four. */
static MapVertex *map_vertices(int n)
{
    const int bytes = ((n + 3) & ~3) * sizeof(MapVertex);
    char *first = ge_lines(bytes), *line;

    for (line = first; line < first + bytes; line += 64) {
        __asm__ volatile("cache 0x18, 0(%0)" : : "r"(line) : "memory");
    }
    return (MapVertex *)first;
}

/* after map_begin */
static void draw_map(const MapVertex *v, int n, int prim)
{
    int ctx = prim >> 9 & 1, side = vu1_mem[4][0] >> 15 & 1 ? CLOCKWISE : BOTH, i, k, pass, passes = s_now.passes, whole = n, cuts = 0;
    const unsigned out = s_now.out;
    const float *depth = s_now.depth;
    uint16_t *index = 0;
    MapVertex *extra = 0;

    if (out) { /* the GE drops triangles that reach out of its area */
        static uint32_t code[3 * 128];
        static uint16_t rest[128];
        int count = 0;

        vertices_out(code, v, n);
        index = ge_vertices(n * 2);
        for (i = 0, whole = 0; i < n; i += 3) {
            if (!(code[i] | code[i + 1] | code[i + 2])) {
                index[whole] = i, index[whole + 1] = i + 1, index[whole + 2] = i + 2;
                whole += 3;
            } else if (!(code[i] & code[i + 1] & code[i + 2]) && !hidden(v + i, side)) {
                rest[count++] = i;
            }
        }
        if (count) {
            extra = ge_vertices(count * CUT_MOST * sizeof *extra);
            for (i = 0; i < count; i++) {
                k = rest[i];
                cuts += cut(extra + cuts, s_shine ? shine_plain(v + k) : v + k, code[k] | code[k + 1] | code[k + 2]);
            }
            ge_vertices_end(extra, extra + cuts);
        }
        if (!whole && !cuts) {
            return;
        }
    }
    ge_view(&s_map.view, s_map.key);
    ge_projection(1, s_map.depth[0], s_map.depth[1]);
    if (ge_fogged) {
        fog(vec(3), depth[0] > 0 ? depth[0] : 0, depth[1]);
    }
    texture_scale(ctx, 8);
    if ((s_moveU | s_moveV) && ge_texture) {
        texture_move(s_moveU, s_moveV);
    }
    ge_set(G_LIGHTING, s_tint);
    if (s_tint) { /* no light is on: color = emissive + ambient light * the vertex's color */
        for (i = 0; i < 3; i++) {
            ge_set(G_LIGHT + i, 0);
        }
        ge_set(G_VERTEX_COLOR, 1);
        ge_set(G_EMISSIVE, s_tintAdd);
        ge_set(G_AMBIENT, s_tintScale);
        ge_set(G_AMBIENT_ALPHA, s_tintAlpha);
    }
    cull(side);
    if (ge_alphaScale != 256 || ge_alphaAdd) {
        gfx_note("alpha of a map's texture, TEXA", (uint32_t)gs[R_TEXA]);
    }
    for (pass = 0; pass < passes; pass++) {
        if (pass) {
            ge_second_pass();
        }
        if (whole && s_shine) {
            if (ge_texture) {
                shine_matrix(ctx);
                ge_set(G_TEXTURE_FROM, 1 | 3 << 8); /* by the matrix, from the normal */
            }
            ge_draw(GU_TRIANGLES, index ? SHINE | GU_INDEX_16BIT : SHINE, sizeof *v, whole, v, index);
            ge_set(G_TEXTURE_FROM, 0);
        } else if (whole) {
            ge_draw(GU_TRIANGLES, index ? MAP | GU_INDEX_16BIT : MAP, sizeof *v, whole, v, index);
        }
        if (cuts) {
            ge_draw(GU_TRIANGLES, MAP, sizeof *v, cuts, extra, 0);
        }
    }
    gfx_stats.prims++;
    gfx_stats.vertices += whole + cuts;
}

/* ---- static batches: a triangle list whose data the game never touches. The first time the packet's planes of colors, texture coordinates
 * and positions become the GE's vertices at the same place, so that later the GE reads them itself:
 *   packet:  6C0A8000, header (10 quadwords); 6Ennxxxx, n colors; 20000000, mask, 75nnxxxx, n UVs; 20000000, mask, 78nnxxxx, n positions; 17000000
 *   after:   the same up to the header;       7Fwwwwnn, box (6 floats), n vertices of 20 bytes; w: words up to the next batch
 *   (the game itself gets the old form from vu1_batch_vertices)
 * Many batches have only some triangles, and only the first ones of a node bring GS registers. So those behind the first one that are alike move
 * together: 2000 drawings of a room become 600. */
#define DONE 0x7F000000
#define DONE_MOVES 0x7D000000 /* the same, and behind the vertices how far the texture moves: two int16, or SCROLLS */
#define SCROLLS INT16_MIN      /* both: as far as the constants say */
#define DONE_COLORS 0x7C000000 /* the same, and behind the vertices n other colors: the light goes from one to the other */
#define DONE_PLACES 0x7A000000 /* the same, and behind the vertices how far each one's place in the texture moves: n times two int16 */
#define DONE_PLAIN 0x79000000 /* as the first form, and the packet brings no GS registers */
#define DONE_BLEND 0x77000000 /* two colors for each vertex, which the GE goes between: see BlendPlace. No code of the VIF */
#define DONE_SHINE 0x7B000000 /* reflections (entry 2): the packet has 78nnxxxx, n normals instead of the UVs; ShineVertex */
static int s_normals;         /* 1 while such packets are converted */
#define POSITIONS(n) (s_normals ? (n) * 4 + 5 : (n) * 2 + 7) /* behind the header */

/* All corners of the map lie on one grid, also those of the batches with whole numbers (place_unit). Else a corner is not at the same place in two batches,
 * and between them single pixels show what is behind: dark dots in the lights of the airship. */
#define MAP_GRID 256

static inline void on_grid(float *to, const uint32_t *from)
{
    __asm__ volatile("lv.s S000, 0(%1)\n\tlv.s S001, 4(%1)\n\tlv.s S002, 8(%1)\n\tvf2in.t C000, C000, 8\n\tvi2f.t C000, C000, 8\n\tsv.s S000, 0(%0)\n\tsv.s S001, 4(%0)\n\tsv.s S002, 8(%0)"
                     : : "r"(to), "r"(from) : "memory");
}

static void convert(uint32_t *p, int n)
{
    static struct { uint32_t c, uv; float p[3]; } v[3 * 128];
    const uint32_t *c = p + 1, *uv = c + n + 3, *q = p + POSITIONS(n);
    int i, k;

    for (i = 0; i < n; i++) {
        uint32_t a = c[i] >> 24, color = (c[i] & 0xFFFFFF) | (a >= 0x80 ? 0xFF000000 : a << 25);

        if (s_normals) {
            const float *normal = (const float *)uv + i * 3;
            int8_t *b = (int8_t *)&v[i].c;

            for (k = 0; k < 3; k++) {
                float x = normal[k] * 127;

                b[k] = x > 127 ? 127 : x < -127 ? -127 : (int)(x + (x < 0 ? -0.5f : 0.5f));
            }
            b[3] = 0;
            v[i].uv = color;
        } else {
            v[i].uv = uv[i];
            v[i].c = color;
        }
        on_grid(v[i].p, q + i * 3);
    }
    for (i = 0, p += 7; i < n; i++, p += 5) {
        p[0] = v[i].uv;
        p[1] = v[i].c;
        memcpy(p + 2, v[i].p, 12);
    }
}

/* a batch as it comes from the disc; returns its words, 0 = something else */
static int original(const uint32_t *p, int words)
{
    const uint32_t *d = p + 40;
    unsigned n = p[0] * 3, morph = p[4];
    int total = s_normals ? 40 + 6 + n * 7 : morph == 1 ? 40 + 11 + n * 8 : morph == 4 ? 40 + 9 + n * 6 : morph == 3 ? 40 + 11 + n * 6 : 40 + 8 + n * 5;

    if (s_normals) {
        return n == 0 || n > 255 || p[1] != 10 || morph || words < total || d[0] != (0x6E00C00Au | n << 16) || d[n + 1] != 0x20000000 || d[n + 3] >> 16 != (0x7800u | n)
                       || d[n * 4 + 4] >> 16 != (0x7800u | n) || p[total - 1] != 0x17000000 ? 0 : total;
    }
    if (n == 0 || n > 255 || p[1] != 10 || morph > 5 || morph == 2 || words < total || d[0] != (0x6E00C00Au | n << 16) || d[n + 1] != 0x20000000
        || d[n + 3] >> 16 != (0x7500u | n) || d[n * 2 + 4] != 0x20000000 || d[n * 2 + 6] >> 16 != (0x7800u | n) || p[total - 1] != 0x17000000
        || (morph && morph != 5 && d[n * 5 + (morph == 4 ? 7 : 9)] >> 16 != ((morph == 1 ? 0x7800u : morph == 4 ? 0x6E00u : 0x7500u) | n))) {
        return 0;
    }
    return total;
}

/* Batches with two UVs for each vertex are textures that move: all vertices by the same. Returns 0 if this one is not such a batch. */
static int uniform(const uint32_t *p, int16_t *by)
{
    int n = p[0] * 3, i;
    const int16_t *a = (const int16_t *)(p + 40 + n + 4), *b = (const int16_t *)(p + 40 + n * 5 + 10);
    int u = b[0] - a[0], v = b[1] - a[1];

    for (i = 2; i < n * 2; i += 2) {
        if (b[i] - a[i] != u || b[i + 1] - a[i + 1] != v) {
            return 0;
        }
    }
    by[0] = u, by[1] = v;
    return 1;
}

#define TOGETHER 255 /* vertices */
static uint32_t s_from[8 * 256]; /* what is written again at the same place */

/* the lowest and highest corner of an original batch, returns the longest side */
static float bounds(const uint32_t *p, float *lo, float *hi)
{
    int n = p[0] * 3, i, k;
    const float *q = (const float *)p + 40 + POSITIONS(n);
    float longest = 0;

    for (k = 0; k < 3; k++) {
        lo[k] = hi[k] = q[k];
        for (i = k + 3; i < n * 3; i += 3) {
            lo[k] = q[i] < lo[k] ? q[i] : lo[k];
            hi[k] = q[i] > hi[k] ? q[i] : hi[k];
        }
        longest = hi[k] - lo[k] > longest ? hi[k] - lo[k] : longest;
    }
    return longest;
}

static uint32_t s_other[256]; /* the second colors or the ways in the texture while batches move together */

/* returns whether one differs from the first */
static int other_colors(uint32_t *to, const uint32_t *p, int n)
{
    const uint32_t *c = p + 41, *q = p + 40 + n * 5 + 8;
    int i, differ = 0;

    for (i = 0; i < n; i++) {
        uint32_t a = q[i] >> 24;

        differ |= q[i] != c[i];
        to[i] = (q[i] & 0xFFFFFF) | (a >= 0x80 ? 0xFF000000 : a << 25);
    }
    return differ;
}

/* the ways between a batch's two places in the texture */
static void other_places(uint32_t *to, const uint32_t *p, int n)
{
    const uint32_t *a = p + 40 + n + 4, *b = p + 40 + n * 5 + 10;
    int i;

    for (i = 0; i < n; i++) {
        const int16_t *k = (const int16_t *)&a[i], *q = (const int16_t *)&b[i];
        int u = q[0] - k[0], v = q[1] - k[1];

        if (u != (int16_t)u || v != (int16_t)v) {
            gfx_note("a long way in the texture of a map batch", u);
        }
        to[i] = (u & 0xFFFF) | (uint32_t)v << 16;
    }
}

/* A batch between two sets of colors. The GE can go from one to the other, if it gets both as whole vertices next to each other; so they have to be small:
 *   after:   77wwwwnn; BlendPlace (7 words); n pairs of BlendVertex
 * The colors have 5 or 6 bits for what lies between the least and the greatest of the batch; the light's settings make the real ones of it. */
typedef struct { float at[3]; uint16_t half[3], unit; uint8_t least[3], alpha, range[3], otherAlpha; } BlendPlace; /* half its box; unit: 1 / it = that of a place */
typedef struct { uint32_t uv; uint16_t c; int16_t p[3]; } BlendVertex;
#define BLEND (GU_TEXTURE_16BIT | GU_COLOR_5650 | GU_VERTEX_16BIT | GU_VERTICES(2) | GU_TRANSFORM_3D)
#define BLEND_PLACE(d) ((const BlendPlace *)((d) + 1))
#define BLEND_OF(d) ((const BlendVertex *)((d) + 8))

/* The unit for places up to `half` from the middle, and a middle that the GE's short floats have exactly: so what two batches share stays at one place. */
static float place_unit(const float *lo, const float *hi, float *at)
{
    float unit = 1.0f / MAP_GRID, half = 0;
    int k;

    for (k = 0; k < 3; k++) {
        half = (hi[k] - lo[k]) / 2 > half ? (hi[k] - lo[k]) / 2 : half;
    }
    for (; half > 32000 * unit; unit *= 2) {
    }
    for (k = 0; k < 3; k++) {
        const float step = unit * 256;

        at[k] = floorf((lo[k] + hi[k]) / 2 / step + 0.5f) * step;
    }
    return unit;
}

/* d: a batch with n MapVertex, behind them their other colors. Returns 0 if it stays that: the GE has only one alpha for all of them. */
static int convert_blend(uint32_t *d, int n, const float *lo, const float *hi)
{
    const MapVertex *v = (const MapVertex *)s_from;
    const uint8_t (*other)[4] = (const uint8_t (*)[4])(v + n);
    BlendPlace *place = (BlendPlace *)(d + 1);
    BlendVertex *o = (BlendVertex *)(d + 8);
    int least[3] = { 255, 255, 255 }, most[3] = { 0, 0, 0 }, i, k, set;
    float unit, middle[3];

    memcpy(s_from, d + 7, n * 24);
    for (i = 0; i < n; i++) {
        const uint8_t *c = (const uint8_t *)&v[i].c, *e = other[i];

        if (c[3] != ((const uint8_t *)&v[0].c)[3] || e[3] != other[0][3]) {
            return 0;
        }
        for (k = 0; k < 3; k++) {
            least[k] = c[k] < least[k] ? c[k] : least[k], least[k] = e[k] < least[k] ? e[k] : least[k];
            most[k] = c[k] > most[k] ? c[k] : most[k], most[k] = e[k] > most[k] ? e[k] : most[k];
        }
    }
    unit = place_unit(lo, hi, middle);
    if (unit > 1) {
        return 0;
    }
    memcpy(place->at, middle, 12);
    place->unit = (int)(1 / unit);
    for (k = 0; k < 3; k++) {
        const float a = place->at[k] - lo[k], b = hi[k] - place->at[k];

        place->half[k] = (int)((a > b ? a : b) / unit) + 1;
        place->least[k] = least[k], place->range[k] = most[k] - least[k];
    }
    place->alpha = v[0].c >> 24, place->otherAlpha = other[0][3];
    for (i = 0; i < n; i++, o += 2) {
        for (k = 0; k < 3; k++) {
            o[0].p[k] = o[1].p[k] = (int)floorf(((&v[i].x)[k] - place->at[k]) / unit + 0.5f);
        }
        for (set = 0; set < 2; set++) {
            const uint8_t *c = set ? other[i] : (const uint8_t *)&v[i].c;
            unsigned q[3];

            for (k = 0; k < 3; k++) {
                const int range = place->range[k], steps = k == 1 ? 63 : 31;

                q[k] = range ? ((c[k] - least[k]) * steps * 2 + range) / (range * 2) : 0;
            }
            o[set].uv = (uint16_t)v[i].u | (uint32_t)(uint16_t)v[i].v << 16;
            o[set].c = q[0] | q[1] << 5 | q[2] << 11;
        }
    }
    return 1;
}

/* its vertices from `at` on, for what the CPU does with them. weight: 0 to 1 */
static void blended(MapVertex *o, const uint32_t *d, int at, int count, float weight)
{
    const BlendPlace *m = BLEND_PLACE(d);
    const BlendVertex *v = BLEND_OF(d) + at * 2, *end = v + count * 2;
    const uint32_t w = (uint32_t)(weight * 256 + 0.5f), alpha = (m->alpha * (256 - w) + m->otherAlpha * w) >> 8;
    const float unit = 1.0f / m->unit;

    __asm__ volatile("lv.s S120, 0(%0)\n\tlv.s S121, 4(%0)\n\tlv.s S122, 8(%0)\n\tmtv %1, S131" : : "r"(m), "r"(unit), "m"(*m));
    for (; v < end; v += 2, o++) {
        const uint32_t a = v[0].c, b = v[1].c;
        const uint32_t red = (a & 31) * (256 - w) + (b & 31) * w, green = (a >> 5 & 63) * (256 - w) + (b >> 5 & 63) * w, blue = (a >> 11) * (256 - w) + (b >> 11) * w;

        o->u = v->uv, o->v = v->uv >> 16;
        o->c = (m->least[0] + (m->range[0] * red + 3968) / 7936) | (m->least[1] + (m->range[1] * green + 8064) / 16128) << 8
             | (m->least[2] + (m->range[2] * blue + 3968) / 7936) << 16 | alpha << 24;
        __asm__ volatile("mtv %1, S000\n\tmtv %2, S001\n\tvs2i.p C000, C000\n\tvi2f.t C000, C000, 16\n\tvscl.t C000, C000, S131\n\tvadd.t C000, C000, C120\n\t"
                         "sv.s S000, 8(%0)\n\tsv.s S001, 12(%0)\n\tsv.s S002, 16(%0)"
                         : : "r"(o), "r"((uint16_t)v->p[0] | (uint32_t)(uint16_t)v->p[1] << 16), "r"((int)v->p[2]) : "memory");
    }
}

static Box blend_box(const uint32_t *d)
{
    const BlendPlace *m = BLEND_PLACE(d);
    const float unit = 1.0f / m->unit;

    return (Box){ m->at[0], m->at[1], m->at[2], m->half[0] * unit, m->half[1] * unit, m->half[2] * unit };
}

/* how many GS registers does the batch bring? Some only have a zero for PRIM, which nobody reads. */
static int registers_of(const uint32_t *p) { return p[8] == 1 && !(p[12] | p[13] | p[14]) ? 0 : p[8]; }

/* total: the first batch's words. The others lie behind it, each after its VIF code. */
static void convert_alike(uint32_t *p, int total, int words, const int16_t *by)
{
    const int places = p[4] == 3 && !by;
    uint32_t *d = p + 40, *next = p + total + 1;
    int n = p[0] * 3, k, colors = p[4] == 4, differ = colors && other_colors(s_other, p, n);
    float lo[3], hi[3], size = bounds(p, lo, hi);
    Box b;

    if (places) {
        other_places(s_other, p, n);
    }
    convert(d, n);
    while (total + 1 + 48 < words && next[-1] == 0x6C0A8000 && next[0] * 3 + n <= TOGETHER && next[4] == p[4] && !registers_of(next) && next[33] == p[33]) {
        int more = original(next, words - total - 1), count = next[0] * 3, far = 0;
        float l[3], h[3], own;

        if (!more) {
            break;
        }
        if (by && p[4] == 3) {
            int16_t its[2];

            if (!uniform(next, its) || its[0] != by[0] || its[1] != by[1]) {
                break;
            }
        }
        own = bounds(next, l, h);
        size = own > size ? own : size;
        for (k = 0; k < 3; k++) {
            l[k] = l[k] < lo[k] ? l[k] : lo[k], h[k] = h[k] > hi[k] ? h[k] : hi[k];
            far |= h[k] - l[k] > size * 2.5f;
        }
        if (far) { /* large boxes are in the picture more often */
            break;
        }
        if (colors) {
            differ |= other_colors(s_other + n, next, count);
        } else if (places) {
            other_places(s_other + n, next, count);
        }
        convert(next + 40, count);
        memmove(d + 7 + n * 5, next + 47, count * 20);
        memcpy(lo, l, 12), memcpy(hi, h, 12);
        n += count;
        total += 1 + more;
        next += 1 + more;
    }
    b = box_of(lo, hi);
    memcpy(d + 1, &b, 24);
    d[0] = (s_normals ? DONE_SHINE : by ? DONE_MOVES : places ? DONE_PLACES : differ ? DONE_COLORS : registers_of(p) ? DONE : DONE_PLAIN) | total << 8 | n;
    if (differ || places) {
        memcpy(d + 7 + n * 5, s_other, n * 4);
    }
    if (by) {
        memcpy(d + 7 + n * 5, by, 4);
    }
    if (differ && convert_blend(d, n, lo, hi)) {
        d[0] = DONE_BLEND | total << 8 | n;
        cache_out(d, 32 + n * 24);
        return;
    }
    cache_out(d, 28 + n * 20);
}

/* The same for a batch with two positions for each vertex, which vegetation in the wind has. The GE goes from one to the other itself: it wants both as whole
 * vertices, next to each other, and with positions of 16 bits these have the size of the packet's data:
 *   packet:  6Ennxxxx, n colors; 20000000, mask, 75nnxxxx, n UVs; 20000000, mask, 78nnxxxx, n positions; 20000000, mask, 78nnxxxx, n positions; 17000000
 *   after:   7E0000nn; MorphPlace (10 words); n pairs of MorphVertex */
#define DONE_MORPH 0x7E000000
typedef struct { float lo[3], hi[3], at[3], unit; } MorphPlace; /* the corners of its box; position = at + unit * that of the vertex */
typedef struct { uint32_t uv, c; int16_t p[4]; } MorphVertex;
#define MORPH (GU_TEXTURE_16BIT | GU_COLOR_8888 | GU_VERTEX_16BIT | GU_VERTICES(2) | GU_TRANSFORM_3D)
#define MORPH_OF(d) ((const MorphVertex *)((d) + 11))
#define PLACE_OF(d) ((const MorphPlace *)((d) + 1))

static void convert_morph(uint32_t *d, int n)
{
    const uint32_t *from = s_from;
    const float *q = (const float *)from + n * 2 + 7, *r = q + n * 3 + 3;
    MorphPlace *m = (MorphPlace *)(d + 1);
    MorphVertex *v = (MorphVertex *)(d + 11);
    int i, k;

    memcpy(s_from, d, (n * 8 + 10) * 4);
    d[0] = DONE_MORPH | n;
    for (k = 0; k < 3; k++) {
        float lo = 1e30f, hi = -1e30f;

        for (i = k; i < n * 3; i += 3) {
            float a = q[i] < r[i] ? q[i] : r[i], b = q[i] < r[i] ? r[i] : q[i];

            lo = a < lo ? a : lo, hi = b > hi ? b : hi;
        }
        m->lo[k] = lo, m->hi[k] = hi;
    }
    m->unit = place_unit(m->lo, m->hi, m->at);
    for (i = 0; i < n; i++, v += 2) {
        uint32_t c = from[1 + i], a = c >> 24;

        v[0].uv = v[1].uv = from[n + 4 + i];
        v[0].c = v[1].c = (c & 0xFFFFFF) | (a >= 0x80 ? 0xFF000000 : a << 25);
        for (k = 0; k < 3; k++) {
            v[0].p[k] = (int)floorf((q[i * 3 + k] - m->at[k]) / m->unit + 0.5f), v[1].p[k] = (int)floorf((r[i * 3 + k] - m->at[k]) / m->unit + 0.5f);
        }
        v[0].p[3] = v[1].p[3] = 0;
    }
    cache_out(d, 44 + n * 32);
}

/* its vertices from `at` on, between their two places, for what the CPU does with them */
static void between(MapVertex *o, const uint32_t *d, int at, int count, float weight)
{
    const MorphPlace *m = PLACE_OF(d);
    const MorphVertex *v = MORPH_OF(d) + at * 2, *end = v + count * 2;

    __asm__ volatile("mtv %1, S130\n\tlv.s S120, 24(%0)\n\tlv.s S121, 28(%0)\n\tlv.s S122, 32(%0)\n\tlv.s S131, 36(%0)" : : "r"(m), "r"(weight), "m"(*m));
    for (; v < end; v += 2, o++) {
        o->u = v->uv, o->v = v->uv >> 16, o->c = v->c;
        __asm__ volatile("lv.s S000, 8(%2)\n\tlv.s S001, 12(%2)\n\tlv.s S010, 24(%2)\n\tlv.s S011, 28(%2)\n\tvs2i.p C000, C000\n\tvs2i.p C010, C010\n\t"
                         "vi2f.t C000, C000, 16\n\tvi2f.t C010, C010, 16\n\tvsub.t C010, C010, C000\n\tvscl.t C010, C010, S130\n\tvadd.t C000, C000, C010\n\t"
                         "vscl.t C000, C000, S131\n\tvadd.t C000, C000, C120\n\tsv.s S000, 8(%1)\n\tsv.s S001, 12(%1)\n\tsv.s S002, 16(%1)"
                         : "=m"(*o) : "r"(o), "r"(v), "m"(v[0]), "m"(v[1]));
    }
}

/* makes a batch the GE's vertices, if it is not yet; returns its words, 0 = something else */
static int converted(uint32_t *p, int words)
{
    uint32_t *d = p + 40;
    int16_t by[2] = { SCROLLS, SCROLLS };

    if (words < 45) {
        return 0;
    }
    if ((d[0] >> 24 < DONE_PLAIN >> 24 || d[0] >> 24 > DONE >> 24) && d[0] >> 24 != DONE_BLEND >> 24) {
        int total;

        s_normals = s_entry == 2;
        total = s_entry == 0 || s_entry == 2 ? original(p, words) : 0;
        if (!total) {
            return 0;
        }
        if (p[4] == 1) {
            convert_morph(d, p[0] * 3);
        } else {
            convert_alike(p, total, words, p[4] == 5 || (p[4] == 3 && uniform(p, by)) ? by : 0);
        }
    }
    return d[0] >> 24 == DONE_MORPH >> 24 ? 40 + 11 + (d[0] & 0xFF) * 8 : d[0] >> 8 & 0xFFFF;
}

static MapVertex s_mapVertices[3 * 128];

#include "gfx_map_short.h"

/* During many battle effects the whole map gets other colors: color * vector 6 + vector 7. The GE does it if nothing gets lighter than its
 * lights can (1 = done). */
static int tint_begin(void)
{
    const Vec *s = vec(6), *b = vec(7);

    s_tint = s->x >= 0 && s->y >= 0 && s->z >= 0 && s->w >= 0 && s->x <= 1 && s->y <= 1 && s->z <= 1 && s->w <= 1 && b->x >= 0 && b->y >= 0 && b->z >= 0 &&
             b->x < 256 && b->y < 256 && b->z < 256 && b->w == 0;
    if (s_tint) {
        s_tintScale = (uint32_t)(s->x * 255 + 0.5f) | (uint32_t)(s->y * 255 + 0.5f) << 8 | (uint32_t)(s->z * 255 + 0.5f) << 16;
        s_tintAlpha = (uint32_t)(s->w * 255 + 0.5f);
        s_tintAdd = (uint32_t)b->x | (uint32_t)b->y << 8 | (uint32_t)b->z << 16;
        s_tint = s_tintScale != 0xFFFFFF || s_tintAlpha != 0xFF || s_tintAdd; /* nothing changes: as without it */
        return 1;
    }
    return 0;
}

/* the same by the CPU */
static void tint(MapVertex *o, const MapVertex *v, int n)
{
    static const float unit = 255.0f / 256 * (1 + 1.0f / (1 << 20)); /* see mix_colors */
    const MapVertex *end = v + n;

    __asm__ volatile("ulv.q C020, 0(%0)\n\tulv.q C030, 0(%1)\n\tmtv %2, S010\n\tvscl.q C020, C020, S010\n\tvadd.s S033, S033, S033" /* alpha is doubled already */
                     : : "r"(vec(6)), "r"(vec(7)), "r"(unit) : "memory");
    for (; v < end; o++, v++) {
        *o = *v;
        __asm__ volatile("lv.s S010, 4(%0)\n\tvuc2ifs.s C010, S010\n\tvi2f.q C010, C010, 23\n\tvmul.q C010, C010, C020\n\tvadd.q C010, C010, C030\n\t"
                         "vf2iz.q C010, C010, 23\n\tvi2uc.q S010, C010\n\tsv.s S010, 4(%0)" : : "r"(o) : "memory");
    }
}

/* The same for four at a time, as in mix_colors below. by: the factor, what is added */
static void tint_four(MapVertex *to, const MapVertex *v, int n, const float *by)
{
    static const float unit = 255.0f / 256 * (1 + 1.0f / (1 << 20));
    const MapVertex *end = v + n;

    __asm__ volatile("lv.q C300, 0(%0)\n\tlv.q C310, 16(%0)\n\tmtv %1, S320\n\tvscl.q C300, C300, S320\n\tvadd.s S313, S313, S313" : : "r"(by), "r"(unit) : "memory");
    for (; v < end; to += 4, v += 4) {
        __asm__ volatile("ulv.q C000, 0(%1)\n\tulv.q C010, 16(%1)\n\tulv.q C020, 32(%1)\n\tulv.q C030, 48(%1)\n\tulv.q C100, 64(%1)\n\t"
                         "vuc2ifs.s C200, S001\n\tvuc2ifs.s C210, S012\n\tvuc2ifs.s C220, S023\n\tvuc2ifs.s C230, S100\n\t"
                         "vi2f.q C200, C200, 23\n\tvi2f.q C210, C210, 23\n\tvi2f.q C220, C220, 23\n\tvi2f.q C230, C230, 23\n\t"
                         "vmul.q C200, C200, C300\n\tvmul.q C210, C210, C300\n\tvmul.q C220, C220, C300\n\tvmul.q C230, C230, C300\n\t"
                         "vadd.q C200, C200, C310\n\tvadd.q C210, C210, C310\n\tvadd.q C220, C220, C310\n\tvadd.q C230, C230, C310\n\t"
                         "vf2iz.q C200, C200, 23\n\tvf2iz.q C210, C210, 23\n\tvf2iz.q C220, C220, 23\n\tvf2iz.q C230, C230, 23\n\t"
                         "vi2uc.q S001, C200\n\tvi2uc.q S012, C210\n\tvi2uc.q S023, C220\n\tvi2uc.q S100, C230\n\t"
                         "sv.q C000, 0(%0)\n\tsv.q C010, 16(%0)\n\tsv.q C020, 32(%0)\n\tsv.q C030, 48(%0)\n\tsv.q C100, 64(%0)"
                         : : "r"(to), "r"(v) : "memory");
    }
}

/* to: the vertices with colors between their own and the others; weight: 0 to 256. Four at a time, see map_vertices: they are 5 quadwords, their colors
 * in S001, S012, S023 and S100. */
static void mix_colors(MapVertex *to, const MapVertex *v, const uint32_t *other, int n, uint32_t weight)
{
    static const float unit = 255.0f / 256 / 256 * (1 + 1.0f / (1 << 20)); /* vuc2ifs makes 256 of 255; a little more, or whole numbers are cut to the one below */
    const uint32_t *end = other + n;

    __asm__ volatile("mtv %0, S130\n\tmtv %1, S131" : : "r"((256 - weight) * unit), "r"(weight * unit));
    for (; other < end; to += 4, v += 4, other += 4) {
        __asm__ volatile("ulv.q C000, 0(%1)\n\tulv.q C010, 16(%1)\n\tulv.q C020, 32(%1)\n\tulv.q C030, 48(%1)\n\tulv.q C100, 64(%1)\n\tulv.q C110, 0(%2)\n\t"
                         "vuc2ifs.s C200, S001\n\tvuc2ifs.s C210, S012\n\tvuc2ifs.s C220, S023\n\tvuc2ifs.s C230, S100\n\t"
                         "vuc2ifs.s C300, S110\n\tvuc2ifs.s C310, S111\n\tvuc2ifs.s C320, S112\n\tvuc2ifs.s C330, S113\n\t"
                         "vi2f.q C200, C200, 23\n\tvi2f.q C210, C210, 23\n\tvi2f.q C220, C220, 23\n\tvi2f.q C230, C230, 23\n\t"
                         "vi2f.q C300, C300, 23\n\tvi2f.q C310, C310, 23\n\tvi2f.q C320, C320, 23\n\tvi2f.q C330, C330, 23\n\t"
                         "vscl.q C200, C200, S130\n\tvscl.q C210, C210, S130\n\tvscl.q C220, C220, S130\n\tvscl.q C230, C230, S130\n\t"
                         "vscl.q C300, C300, S131\n\tvscl.q C310, C310, S131\n\tvscl.q C320, C320, S131\n\tvscl.q C330, C330, S131\n\t"
                         "vadd.q C200, C200, C300\n\tvadd.q C210, C210, C310\n\tvadd.q C220, C220, C320\n\tvadd.q C230, C230, C330\n\t"
                         "vf2iz.q C200, C200, 23\n\tvf2iz.q C210, C210, 23\n\tvf2iz.q C220, C220, 23\n\tvf2iz.q C230, C230, 23\n\t"
                         "vi2uc.q S001, C200\n\tvi2uc.q S012, C210\n\tvi2uc.q S023, C220\n\tvi2uc.q S100, C230\n\t"
                         "sv.q C000, 0(%0)\n\tsv.q C010, 16(%0)\n\tsv.q C020, 32(%0)\n\tsv.q C030, 48(%0)\n\tsv.q C100, 64(%0)"
                         : : "r"(to), "r"(v), "r"(other) : "memory");
    }
}

/* to: the vertices moved in the texture by weight * their ways, four at a time, see map_vertices */
static void move_places(MapVertex *to, const MapVertex *v, const uint32_t *way, int n, float weight)
{
    const uint32_t *end = way + n;

    __asm__ volatile("mtv %0, S130" : : "r"(weight));
    for (; way < end; v += 4, to += 4, way += 4) {
        const uint32_t *p = (const uint32_t *)v;
        uint32_t *o = (uint32_t *)to, a = p[0], b = p[5], c = p[10], d = p[15], da, db, dc, dd;

#define BOTH_HALVES(x, y) ((((x) & 0x7FFF7FFF) + ((y) & 0x7FFF7FFF)) ^ (((x) ^ (y)) & 0x80008000))
        __asm__ volatile("ulv.q C200, 0(%4)\n\tulv.q C000, 0(%5)\n\tulv.q C010, 16(%5)\n\tvs2i.p C210, C200\n\tvs2i.p C220, C202\n\t"
                         "ulv.q C020, 32(%5)\n\tvi2f.q C210, C210, 16\n\tvi2f.q C220, C220, 16\n\tulv.q C030, 48(%5)\n\tulv.q C100, 64(%5)\n\t"
                         "vscl.q C210, C210, S130\n\tvscl.q C220, C220, S130\n\tsv.q C000, 0(%6)\n\tsv.q C010, 16(%6)\n\t"
                         "vf2iz.q C210, C210, 0\n\tvf2iz.q C220, C220, 0\n\tvi2f.q C210, C210, 0\n\tvi2f.q C220, C220, 0\n\t"
                         "vf2iz.q C210, C210, 16\n\tvf2iz.q C220, C220, 16\n\tsv.q C020, 32(%6)\n\tsv.q C030, 48(%6)\n\t"
                         "vi2s.q C200, C210\n\tvi2s.q C202, C220\n\tsv.q C100, 64(%6)\n\tmfv %0, S200\n\tmfv %1, S201\n\tmfv %2, S202\n\tmfv %3, S203"
                         : "=&r"(da), "=&r"(db), "=&r"(dc), "=&r"(dd) : "r"(way), "r"(p), "r"(o) : "memory");
        o[0] = BOTH_HALVES(a, da), o[5] = BOTH_HALVES(b, db), o[10] = BOTH_HALVES(c, dc), o[15] = BOTH_HALVES(d, dd);
#undef BOTH_HALVES
    }
}

/* Most of a map's batches bring nothing but vertices. Those that follow each other go to the GE in one short loop, with the planes in the VFPU:
 * M100, C300 edges, M200, C310 their sizes, M400, M500 the same of the area that the GE can draw. q: the first one's VIF code, words: up to the
 * packet's end, ready: the GE is as the last batch with this PRIM needs it. Returns the words used; *batches: + the batches. */
static int plain_batches(const uint32_t *q, int words, int ready, int prim, int *batches)
{
    const uint32_t *from = q, *const end = q + words - 48;
    const Vec *f = vec(3);
    int loaded = 0, bent = 1, drawn = 0, vertices = 0;

    for (; q <= end && q[0] == 0x6C0A8000 && q[41] >> 24 == DONE_PLAIN >> 24; q += 1 + (q[41] >> 8 & 0xFFFF), ++*batches) {
        const uint32_t *d = q + 41;
        uint32_t out, area, near, far;

        if (!loaded) {
            loaded = 1;
            __asm__ volatile("lv.q C300, 0(%0)\n\tlv.q C100, 16(%0)\n\tlv.q C110, 32(%0)\n\tlv.q C120, 48(%0)\n\tlv.q C130, 64(%0)\n\t"
                             "lv.q C310, 0(%1)\n\tlv.q C200, 16(%1)\n\tlv.q C210, 32(%1)\n\tlv.q C220, 48(%1)\n\tlv.q C230, 64(%1)\n\t"
                             "lv.q C400, 16(%2)\n\tlv.q C410, 32(%2)\n\tlv.q C420, 48(%2)\n\tlv.q C430, 64(%2)\n\t"
                             "lv.q C500, 16(%3)\n\tlv.q C510, 32(%3)\n\tlv.q C520, 48(%3)\n\tlv.q C530, 64(%3)\n\tvone.s S003\n\tvzero.s S013"
                             : : "r"(s_map.edge), "r"(s_map.edgeSize), "r"(s_map.guard), "r"(s_map.guardSize) : "memory");
        }
        __asm__ volatile("lv.s S000, 4(%4)\n\tlv.s S001, 8(%4)\n\tlv.s S002, 12(%4)\n\tlv.s S010, 16(%4)\n\tlv.s S011, 20(%4)\n\tlv.s S012, 24(%4)\n\t"
                         "vtfm4.q C020, M100, C000\n\tvtfm4.q C030, M200, C010\n\tvtfm4.q C600, M400, C000\n\tvtfm4.q C610, M500, C010\n\t"
                         "vdot.q S320, C300, C000\n\tvdot.q S321, C310, C010\n\tvadd.q C020, C020, C030\n\tvsub.q C600, C600, C610\n\t"
                         "vsub.s S330, S320, S321\n\tvadd.s S331, S320, S321\n\tvi2c.q S620, C020\n\tvi2c.q S621, C600\n\t"
                         "mfv %0, S620\n\tmfv %1, S621\n\tmfv %2, S330\n\tmfv %3, S331"
                         : "=&r"(out), "=&r"(area), "=&r"(near), "=&r"(far) : "r"(d), "m"(*(const uint32_t (*)[7])d));
        if ((out & 0x80808080) | far >> 31) {
            continue;
        }
        if (!ready || (area & 0x80808080) | near >> 31 || (int)(q[34] >> 15 & 0x7FF) != prim) {
            prim = q[34] >> 15 & 0x7FF;
            outside((const Box *)(d + 1), s_now.depth);
            if ((ready = map_begin((const Box *)(d + 1), prim, d[8]))) {
                draw_map((const MapVertex *)(d + 7), d[0] & 0xFF, prim);
                ready = s_now.passes == 1;
            }
            loaded = 0, bent = 1;
            continue;
        }
        if (ge_fogged && f->x < 0) { /* the same for all batches, except for those that reach its end */
            union { uint32_t u; float f; } lo = { near }, hi = { far };
            int now = f->y > 0 && 255 + (hi.f + s_near) * f->x < f->y;

            if (now | bent) {
                fog(f, lo.f + s_near > 0 ? lo.f + s_near : 0, hi.f + s_near);
            }
            bent = now;
        }
        if (!(++drawn & 255)) {
            ge_reserve(0);
        }
        ge_draw(GU_TRIANGLES, MAP, sizeof(MapVertex), d[0] & 0xFF, d + 7, 0);
        vertices += d[0] & 0xFF;
    }
    gfx_stats.prims += drawn;
    gfx_stats.vertices += vertices;
    return q - from;
}

/* how far a texture has moved that moves as a whole */
static inline void way_of(const int16_t *by, float weight, int *u, int *v)
{
    if (by[0] == SCROLLS && by[1] == SCROLLS) {
        *u = (int)(vec(5)->w * 16), *v = (int)(vec(5)->z * 16);
    } else {
        *u = (int)(by[0] * weight), *v = (int)(by[1] * weight);
    }
}

static inline float clamped(float weight) { return weight <= 0 ? 0 : weight >= 1 ? 1 : weight; }

/* A batch whose header is p and its vertices, converted, d; total: its words. words: up to the packet's end behind p, if more such batches may follow. copied: the
 * vertices are in memory that is used again. Returns the words used */
static int static_batch(const uint32_t *p, const uint32_t *d, int total, int words, int copied, int *batches)
{
    int n;

    if (s_entry != (d[0] >> 24 == DONE_SHINE >> 24 ? 2 : 0)) {
        gfx_note("static map batch with another entry", s_entry);
    }
    n = d[0] & 0xFF;
    if (p[8]) {
        gfx_run_header((uint32_t *)p + 8, 5);
    }
    matrices_changed();
    if (d[0] >> 24 != DONE_MORPH >> 24 && d[0] >> 24 != DONE_BLEND >> 24) {
        const MapVertex *v = (const MapVertex *)(d + 7);
        const Box *around = (const Box *)(d + 1);
        const int prim = p[33] >> 15 & 0x7FF;
        const uint32_t *other = (const uint32_t *)(v + n);
        MapVertex first[4] __attribute__((aligned(16))); /* mix_colors writes four */
        int weight = 0, tinted = 0, places = d[0] >> 24 == DONE_PLACES >> 24;

        if (gfx_skip) {
            return total;
        }
        if (outside(around, s_now.depth)) {
            return total + (s_entry == 0 && !vu1_mem[5][1] ? plain_batches(p + total, words - total, 0, prim, batches) : 0);
        }
        if (d[0] >> 24 == DONE_SHINE >> 24) {
            if (map_begin(around, prim, ((const ShineVertex *)v)->c)) {
                if (copied) {
                    v = memcpy(map_vertices(n), v, n * sizeof *v);
                }
                s_shine = 1;
                draw_map(v, n, prim);
                s_shine = 0;
            }
            return total;
        }
        if (d[0] >> 24 == DONE_MOVES >> 24) {
            const int16_t *by = (const int16_t *)(v + n);

            way_of(by, vec(5)->w, &s_moveU, &s_moveV);
        } else if (d[0] >> 24 == DONE_COLORS >> 24) {
            float w = vec(5)->w * 256;

            weight = w <= 0 ? 0 : w >= 256 ? 256 : (int)(w + 0.5f);
        }
        if (vu1_mem[5][1]) {
            tinted = !tint_begin();
        }
        first[0] = *v;
        if (weight) {
            mix_colors(first, v, other, 1, weight);
        }
        if (tinted) {
            tint(first, first, 1);
        }
        if (map_begin(around, prim, first[0].c)) {
            if (weight || tinted || places || copied) {
                MapVertex *o = map_vertices(n);

                if (copied) {
                    memcpy(o, v, n * sizeof *v);
                    v = o;
                }
                if (weight) {
                    mix_colors(o, v, other, n, weight);
                    v = o;
                }
                if (places) {
                    move_places(o, v, other, n, vec(5)->w);
                    v = o;
                }
                if (tinted) {
                    tint(o, v, n);
                    v = o;
                }
            }
            draw_map(v, n, prim);
            tinted |= s_tint | s_moveU | s_moveV | (s_now.passes != 1);
        } else {
            tinted = 1;
        }
        s_tint = s_moveU = s_moveV = 0;
        if (s_entry == 0 && !vu1_mem[5][1]) {
            total += plain_batches(p + total, words - total, !tinted, prim, batches);
        }
    } else {
        const int blend = d[0] >> 24 == DONE_BLEND >> 24;
        const float weight = blend ? clamped(vec(5)->w) : vec(5)->w;
        const float more = 1 + 2 * (weight > 1 ? weight - 1 : weight < 0 ? -weight : 0);
        const int prim = p[33] >> 15 & 0x7FF;
        int tinted;
        MapVertex *v, first;
        Box box = blend ? blend_box(d) : box_of(PLACE_OF(d)->lo, PLACE_OF(d)->hi);

        /* Between the two positions, which are both in the box; wind has weights beyond them, by which it is larger. */
        box.sx *= more, box.sy *= more, box.sz *= more;
        if (gfx_skip || outside(&box, s_now.depth)) {
            return total;
        }
        tinted = vu1_mem[5][1] && !tint_begin();
        if (blend) {
            blended(&first, d, 0, 1, weight);
        } else {
            first.c = MORPH_OF(d)->c;
        }
        if (tinted) {
            tint(&first, &first, 1);
        }
        if (!map_begin(&box, prim, first.c)) {
            s_tint = 0;
            return total;
        }
        v = map_vertices(n);
        (blend ? blended : between)(v, d, 0, n, weight);
        if (tinted) {
            tint(v, v, n);
        }
        draw_map(v, n, prim);
        s_tint = 0;
    }
    return total;
}

/* p: the packet behind its first VIF code, words: up to its end. Returns the words used, 0 = not such a batch; *batches: how many these were */
int vu1_static_batch(uint32_t *p, int words, int *batches)
{
    int total;

    *batches = 1;
    if (s_program != 2 || !(total = converted(p, words))) {
        return 0;
    }
    return static_batch(p, p + 40, total, words, 0, batches);
}

/* the same for one in the short form, q: its first word. Returns the words used */
int vu1_short_batch(const uint32_t *q)
{
    static struct { uint32_t code; Box box; MapVertex v[256]; } all;
    uint32_t p[40];
    const uint32_t *d = short_header(q, p);
    const int words = q[0] & 0xFFFF, form = short_form(q);
    int batches;

    if (s_program != 2) {
        gfx_note("a short batch of the map for another program", s_program);
        return words;
    }
    if (form != OLD) {
        const Small s = small_of(q, d);

        all.code = (form == SMALL_MOVES ? DONE_MOVES : form == SMALL_SHINE ? DONE_SHINE : DONE) | s.n;
        if (!gfx_skip) {
            all.box = small_box(&s);
            small_vertices(all.v, s.v, s.index, 0, s.at, s.n);
            if (form == SMALL_MOVES) {
                memcpy(all.v + s.n, s.by, 4);
            }
        }
        d = &all.code;
    }
    static_batch(p, d, words, words, form != OLD, &batches);
    return words;
}

/* see vu1_batch_vertices. q: the short batch of which d is a part, s: its vertices if they are small */
static int batch_vertices(const uint32_t *d, const uint32_t *q, const Small *s, int at, uint32_t (*to)[4], int *words)
{
    const int n = s ? s->n : (int)(d[0] & 0xFF), kind = s ? 0 : d[0] >> 24, morph = kind == DONE_MORPH >> 24, blend = kind == DONE_BLEND >> 24;
    const int shine = s ? short_form(q) == SMALL_SHINE : kind == DONE_SHINE >> 24;
    const int count = n - at > 63 ? 63 : n - at;
    int i, k;

    *words = at + count < n ? 0 : q ? (int)(q[0] & 0xFFFF) : morph ? 11 + n * 8 : (int)(d[0] >> 8 & 0xFFFF) - 40;
    for (i = 0; i < count; i++) {
        const uint32_t *v = d + 7 + (at + i) * 5; /* a MapVertex, if it is not small */
        MapVertex between_two;
        uint32_t uv, c;

        if (s) {
            small_vertices(&between_two, s->v, s->index, at + i, s->at, 1);
            v = (const uint32_t *)&between_two;
        } else if (morph | blend) {
            (blend ? blended : between)(&between_two, d, at + i, 1, 0);
            v = (const uint32_t *)&between_two;
        }
        uv = shine ? 0 : v[0], c = shine ? v[0] : v[1];

        for (k = 0; k < 4; k++) {
            to[i][k] = c >> k * 8 & 0xFF;
        }
        to[i][3] = (to[i][3] + 1) >> 1; /* 255 was 128 or more */
        to[count + i][0] = uv & 0xFFFF;
        to[count + i][1] = uv >> 16;
        memcpy(to[count * 2 + i], v + 2, 12);
    }
    return count;
}

/* The game reads the map's packets, too: a battle effect that breaks the ground cuts out a piece (yiExecVIFpacket). For a batch that is already
 * converted this writes what the VU would have behind the header: quadwords with the colors, the texture coordinates and the positions, of at
 * most 21 triangles (the game takes no more at once) from vertex `at` on. d: the batch's first word behind the header, or that of a short batch, whose
 * header is written, too; words: up to the next batch, 0 = this one has more vertices. Returns the vertices written */
int vu1_batch_vertices(const uint32_t *d, int at, uint32_t (*to)[4], int *words)
{
    const uint32_t *q = is_short(d[0]) ? d : 0;
    const int small = q && short_form(q) != OLD;
    Small s;

    if (q) {
        d = short_header(q, to[-10]);
        if (small) {
            s = small_of(q, d);
        }
    }
    return batch_vertices(d, q, small ? &s : 0, at, to, words);
}

/* ---- the packets of the map's objects as lists. A packet of the map (YiPacketNode of the game) is a head and its batches one after the other, the
 * same in each picture. The first time it comes, its batches are converted (above) and become a list of items, 32 bytes each: what is around the
 * vertices, where they are, and which state of the GS they need. Later the CPU goes through the lists only; it does not read the packets again.
 * The packet's word 9 is a NOP: it gets the number of its list. A new map at the same place has a 0 there. */
typedef struct {
    float x, y, z;              /* the middle of the box */
    uint32_t at;                /* vertices << 24 | place / 4, without the 0x08000000 of the main memory */
    float sx, sy, sz;           /* half of its size */
    uint32_t what;              /* first cluster << 18 | number of the middle << 12, 0 = the vertices are not small | state << 3 | kind */
} __attribute__((aligned(16))) Item;
enum { AS_IT_IS, WITH_MOVES, WITH_COLORS, WITH_PLACES, WITH_MORPH, WITH_BLEND }; /* kinds; from WITH_MORPH on: pairs of vertices */
#define PLACE(item) ((MapVertex *)(0x08000000 | ((item)->at << 2 & 0x3FFFFFC)))
#define COUNT(item) ((int)((item)->at >> 24))
#define STATE_OF(item) ((item)->what >> 3 & 511)
#define MIDDLE_OF(item) ((int)((item)->what >> 12 & 63))
#define FIRST_CLUSTER(item) ((item)->what >> 18)
#define INDEX_OF(item) (s_middles[MIDDLE_OF(item)][3] ? (const uint8_t *)PLACE(item) - INDEX_BYTES(COUNT(item)) : 0) /* of small vertices */

/* the ball around up to 16 triangles of an item, one after the other. The lower half of r holds the number of its vertices and that of its details, 0 = it has
 * none: they are made when it comes near to the camera. */
typedef struct { float x, y, z; union { float r; uint32_t u; } r; } __attribute__((aligned(16))) Cluster;
#define CLUSTER 48 /* vertices */
#define OF_CLUSTER(c) ((int)((c)->r.u & 63))
#define DETAIL(c) ((c)->r.u >> 6 & 1023)
/* the balls around its triangles: from the middle of the cluster to theirs, radius; all in hundredths of the cluster's radius */
typedef struct { int8_t v[4]; } Ball;
typedef struct { Ball of[CLUSTER / 3]; } __attribute__((aligned(64))) Detail;

/* What the GE needs for one setting of the texture's registers and PRIM: the commands that differ between the map's drawings. epoch: good as long
 * as only textures have changed since; others: good if these are the other registers and its texture is still there, see set_state */
typedef struct {
    uint64_t first, last, clamp;    /* TEX0_2 that brings the colors, TEX0_2, CLAMP_2 */
    uint32_t alpha;                 /* ALPHA_2: its first byte, the constant in the second; NO_ALPHA = the packets do not bring it */
    uint32_t epoch, gone, blended;  /* blended: ALPHA_2 */
    uint32_t others;                /* others_now(), 0 = not to be used in another picture */
    uint64_t tex0;                  /* as gs_tex0 gave it */
    TextureNow now;
    float scale[4];                 /* as s_scale */
    uint16_t prim;
    uint8_t given;                  /* 7 = the packets bring TEX0_2 and CLAMP_2; without a texture they need not */
    uint8_t draw, fogged, filter;   /* draw: as the enum below; filter: that of TEX1_2 */
    uint8_t texture, colors, all;   /* the commands up to: the texture, its palette, the end */
    uint32_t w[34];
} State;
enum { NOTHING, READY, OLD_WAY }; /* as ge_map says */
#define NO_ALPHA 0x10000
#define ALPHA_OF(v) (((uint32_t)(v) & 0xFF) | (uint32_t)((v) >> 32 & 0xFF) << 8)

typedef struct {
    const uint32_t *packet;
    uint32_t first;
    uint16_t count, last;           /* items, the state behind the last one */
    uint8_t loads, morphs;          /* loads: some states bring 16 colors only, so all count for what the GS has afterwards */
    uint8_t oneSided, other;        /* other: the register that it brings is not s_head */
} Node;

#define NODES 1536
#define ITEMS 6144
#define CLUSTERS 10240
#define STATES 512
#define DETAILS 1024
_Static_assert(STATES <= 512 && CLUSTERS <= 1 << 14, "Item.what");
static int16_t s_middles[MIDDLES + 1][4]; /* from 1 on, as they are in the batches */
static int s_middleCount;
static const Item *s_unpacked; /* see item_vertices */
typedef struct { float longest; int16_t by[2]; } More; /* the longest side of its triangles, for WITH_MOVES the way */
static Item *s_items;
static Cluster *s_clusters;
static State *s_states;
static Node *s_nodes;
static More *s_more;
static Detail *s_details;
static uint16_t s_detailOf[DETAILS]; /* the cluster */
static int s_detailNext;
static int16_t s_stateNext[STATES], s_stateFirst[64];
static int s_nodeCount, s_itemCount, s_clusterCount, s_stateCount;
static uint32_t s_dropped;          /* ge_frame */
static uint32_t s_refused;          /* what packets without a list have in word 9: they get another chance when all are dropped */
static int s_room = -1;
static const State *s_state;        /* the GE has this one */
#define NO_LIST 0xF00000

/* for each state: 1 = drawings with it may wait (see vu1_late), 2 = they have fog, 8 = they are blended */
static uint8_t s_mayWait[STATES];

static void lod_lists_gone(int same); /* gfx_lod.h */
static int s_keepLists;
static uint32_t s_lists; /* how often they were dropped */
#define WANTED 256
typedef struct { uint8_t *from, *to, *end; } FastBlock;
#define FAST_BLOCKS 48
static struct Fasts {
    FastBlock block[FAST_BLOCKS];
    uint16_t wanted[WANTED];    /* items that were drawn with an index */
    uint8_t drawn[ITEMS];       /* ge_frame when an item was drawn last, its low bits */
} *s_fasts;                     /* gfx_map_fast.h: 0 = it has no memory */
static int s_wantedCount;

static void drop_nodes(void)
{
    vu1_late();
    lod_lists_gone(s_room == TkGetNowEventJumpId());
    memset(s_mayWait, 0, sizeof s_mayWait);
    if (s_nodeCount) {
        host_log("map: %d packets, %d parts, %d balls, %d states of room %d\n", s_nodeCount, s_itemCount, s_clusterCount, s_stateCount, s_room);
    }
    s_refused = NO_LIST | ((s_refused + 1) & 0xFFFF);
    s_nodeCount = s_itemCount = s_clusterCount = s_stateCount = s_middleCount = 0;
    s_unpacked = 0;
    s_state = 0;
    s_lists++;
    s_dropped = ge_frame;
    memset(s_stateFirst, 0xFF, sizeof s_stateFirst);
}

void vu1_forget(void) /* all lists; between two pictures */
{
    gfx_lod_drop();
    drop_nodes();
    s_figure.round = 0;
}

/* does the drawing with this TEX0 get its colors from a load that one of both does? */
static int brings_colors(uint64_t first, uint64_t last)
{
    int psm = BITS(last, 20, 6), wide = psm == T8 || psm == T8H, small = psm == T4 || psm == T4HL || psm == T4HH, i;

    for (i = 0; i < 2; i++) {
        uint64_t t = i ? first : last;
        int cld = BITS(t, 61, 3), from = BITS(t, 20, 6);

        if (cld >= 4) { /* depends on what was loaded before */
            return 0;
        }
        if (cld && ((from == T8 || from == T8H) ? BITS(last, 56, 5) < 16 : small && BITS(t, 56, 5) == BITS(last, 56, 5) && (from == T4 || from == T4HL || from == T4HH))) {
            return 1;
        }
    }
    return !wide && !small;
}

/* the state behind a batch's n registers; before: the one that was there, -1 = unknown. Returns -1 if it can not be told */
static int state_of(const uint32_t *p, int n, int prim, int before)
{
    uint64_t first = 0, last = 0, clamp = 0;
    uint32_t alpha = NO_ALPHA;
    int i, given = 0, came = 0, hash;
    State *s;

    if (before >= 0) {
        first = s_states[before].first, last = s_states[before].last, clamp = s_states[before].clamp, alpha = s_states[before].alpha, given = s_states[before].given;
    }
    for (i = 0; i < n; i++, p += 4) {
        uint64_t v = p[0] | (uint64_t)p[1] << 32;

        if (p[2] == R_TEX0_2) {
            first = came ? first : v;
            last = v;
            came = 1, given |= 3;
        } else if (p[2] == R_CLAMP_2) {
            clamp = v;
            given |= 4;
        } else if (p[2] == R_ALPHA + 1) {
            alpha = ALPHA_OF(v);
        } else if (p[2] != R_PRIM || v) {
            return -1;
        }
    }
    if (!(prim & 0x200) || (prim & 0x10 && (given != 7 || !brings_colors(first, last)))) {
        return -1;
    }
    hash = ((uint32_t)last ^ (uint32_t)(last >> 32) ^ (uint32_t)clamp >> 2 ^ alpha ^ prim) * 0x9E3779B1u >> 26;
    for (i = s_stateFirst[hash]; i >= 0; i = s_stateNext[i]) {
        s = &s_states[i];
        if (s->first == first && s->last == last && s->clamp == clamp && s->alpha == alpha && s->prim == prim && s->given == given) {
            return i;
        }
    }
    if (s_stateCount == STATES) {
        return -1;
    }
    i = s_stateCount++;
    s_states[i] = (State){ .first = first, .last = last, .clamp = clamp, .alpha = alpha, .prim = prim, .given = given };
    s_stateNext[i] = s_stateFirst[hash], s_stateFirst[hash] = i;
    return i;
}

/* the middle of the box around some vertices, q: the other places of a morph, 0 = none */
static void middle(float *c, const float *p, const float *q, int stride, int n)
{
    float lo[3] = { 1e30f, 1e30f, 1e30f }, hi[3] = { -1e30f, -1e30f, -1e30f };
    int i, k;

    for (; p; p = q, q = 0) {
        for (i = 0; i < n * stride; i += stride) {
            for (k = 0; k < 3; k++) {
                lo[k] = p[i + k] < lo[k] ? p[i + k] : lo[k], hi[k] = p[i + k] > hi[k] ? p[i + k] : hi[k];
            }
        }
    }
    c[0] = (lo[0] + hi[0]) / 2, c[1] = (lo[1] + hi[1]) / 2, c[2] = (lo[2] + hi[2]) / 2;
}

/* how far the farthest of them is from c */
static float farthest(const float *c, const float *p, const float *q, int stride, int n)
{
    float most = 0;
    int i;

    for (; p; p = q, q = 0) {
        for (i = 0; i < n * stride; i += stride) {
            float x = p[i] - c[0], y = p[i + 1] - c[1], z = p[i + 2] - c[2], d = x * x + y * y + z * z;

            most = d > most ? d : most;
        }
    }
    return sqrtf(most) * 1.0002f + 1e-6f;
}

/* the places of an item's vertices from `at` on; returns the floats from one to the next. *q: the other places of a morph, at most a cluster */
static int places(const Item *item, int at, int count, const float **p, const float **q)
{
    if (MIDDLE_OF(item)) {
        static MapVertex unpacked[CLUSTER];

        small_vertices(unpacked, (const SmallVertex *)PLACE(item), INDEX_OF(item), at, s_middles[MIDDLE_OF(item)], count);
        *p = &unpacked[0].x, *q = 0;
    } else if ((item->what & 7) == WITH_MORPH) {
        static MapVertex both[2][CLUSTER];

        between(both[0], (const uint32_t *)PLACE(item) - 7, at, count, 0);
        between(both[1], (const uint32_t *)PLACE(item) - 7, at, count, 1);
        *p = &both[0][0].x, *q = &both[1][0].x;
    } else if ((item->what & 7) == WITH_BLEND) {
        static MapVertex unpacked[CLUSTER];

        blended(unpacked, (const uint32_t *)PLACE(item) - 7, at, count, 0);
        *p = &unpacked[0].x, *q = 0;
    } else {
        *p = &PLACE(item)[at].x, *q = 0;
    }
    return 5;
}

/* at: its first vertex. Details of another cluster have to go for them. */
static __attribute__((noinline)) void make_details(Cluster *c, const Item *item, int at)
{
    const float *p, *q;
    const int stride = places(item, at, OF_CLUSTER(c), &p, &q), number = s_detailNext + 1;
    Ball *b = s_details[number].of;
    Cluster *old = &s_clusters[s_detailOf[number]];
    float unit;
    int i, k;

    s_detailNext = number % (DETAILS - 1);
    if (DETAIL(old) == (unsigned)number) {
        old->r.u &= ~(1023u << 6);
    }
    s_detailOf[number] = c - s_clusters;
    c->r.u |= number << 6;
    unit = c->r.r * 0.01f;
    for (i = 0; i < OF_CLUSTER(c); i += 3, b++, p += stride * 3, q = q ? q + stride * 3 : 0) {
        float m[3], r;

        middle(m, p, q, stride, 3);
        for (k = 0; k < 3; k++) {
            float v = (m[k] - (&c->x)[k]) / unit;

            b->v[k] = (int)(v + (v < 0 ? -0.5f : 0.5f));
            m[k] = (&c->x)[k] + b->v[k] * unit;
        }
        r = farthest(m, p, q, stride, 3) / unit + 1;
        if (r < 127) {
            b->v[3] = (int)r;
        } else { /* as large as the cluster */
            *b = (Ball){ { 0, 0, 0, 102 } };
        }
    }
}

/* the vertices of an item that is no pairs; those of a small one stay until the next one */
static const MapVertex *item_vertices(const Item *item)
{
    static MapVertex unpacked[256];

    if (!MIDDLE_OF(item)) {
        return PLACE(item);
    }
    if (item == s_unpacked) {
        return unpacked;
    }
    s_unpacked = item;
    small_vertices(unpacked, (const SmallVertex *)PLACE(item), INDEX_OF(item), 0, s_middles[MIDDLE_OF(item)], COUNT(item));
    return unpacked;
}

/* the number of a middle, 0 = there are too many */
static int middle_number(const int16_t *at)
{
    int i;

    for (i = s_middleCount; i > 0; i--) {
        if (!memcmp(s_middles[i], at, sizeof *s_middles)) {
            return i;
        }
    }
    if (s_middleCount == MIDDLES) {
        return 0;
    }
    memcpy(s_middles[++s_middleCount], at, sizeof *s_middles);
    return s_middleCount;
}

static float longest_side(const float *v, int stride, int n)
{
    float most = 0;
    int i, k;

    for (i = 0; i < n; i += 3, v += stride * 3) {
        for (k = 0; k < 3; k++) {
            const float *a = v + stride * k, *b = v + stride * (k < 2 ? k + 1 : 0);
            float x = a[0] - b[0], y = a[1] - b[1], z = a[2] - b[2], d = x * x + y * y + z * z;

            most = d > most ? d : most;
        }
    }
    return sqrtf(most) * 1.0001f;
}

/* Returns 0 if there is something in the packet that has to go the old way, -1 if there is no room */
static int make_items(Node *node, uint32_t *p, int words)
{
    static const uint32_t start[] = { 0x11000000, 0x01000101, 0x14000000, 0x05000000, 0x30000000 };
    int at = 22, state = -1;

    if (memcmp(p, start, sizeof start) || p[10] || (p[11] & ~(1u << 24)) != 0x50000002 || p[12] != 0x8001 || p[13] != 0x10000000 || p[14] != 14 || p[18] >= R_BITBLTBUF
        || p[20] != 0x70010004) {
        return 0;
    }
    while (at < words) {
        uint32_t head[40], *b = p + at + 1;
        const uint32_t *d = b + 40;
        int total, n, kind, i, number = 0;
        Small small = { 0 };
        Item *item;

        if (!p[at] || p[at] == 0x11000000) {
            at++;
            continue;
        }
        if (is_short(p[at])) {
            d = short_header(p + at, head), b = head;
            total = (p[at] & 0xFFFF) - 1;
            if (short_form(p + at) != OLD) {
                small = small_of(p + at, d);
                number = middle_number(small.at);
                if (!number) {
                    return -1;
                }
            }
        } else if (p[at] != 0x6C0A8000 || !(total = converted(b, words - at - 1))) {
            return 0;
        }
        kind = number ? short_form(p + at) == SMALL_MOVES ? WITH_MOVES : AS_IT_IS
             : d[0] >> 24 == DONE_MOVES >> 24 ? WITH_MOVES : d[0] >> 24 == DONE_COLORS >> 24 ? WITH_COLORS : d[0] >> 24 == DONE_PLACES >> 24 ? WITH_PLACES
             : d[0] >> 24 == DONE_MORPH >> 24 ? WITH_MORPH : d[0] >> 24 == DONE_BLEND >> 24 ? WITH_BLEND : AS_IT_IS;
        n = number ? small.n : (int)(d[0] & 0xFF);
        if ((!number && d[0] >> 24 == DONE_SHINE >> 24) || !n || (registers_of(b) && (b[8] > 4 || b[9] != 0x10000000 || b[10] != 14))) {
            return 0;
        }
        state = state_of(b + 12, registers_of(b), b[33] >> 15 & 0x7FF, state);
        if (state < 0) {
            return s_stateCount == STATES ? -1 : 0;
        }
        if (s_itemCount == ITEMS || s_clusterCount + TOGETHER / CLUSTER + 1 > CLUSTERS) {
            return -1;
        }
        node->loads |= registers_of(b) && BITS(s_states[state].first, 20, 6) != T8 && BITS(s_states[state].first, 61, 3);
        item = &s_items[s_itemCount];
        if (number) {
            const Box box = small_box(&small);

            memcpy(item, &box, 12), memcpy(&item->sx, &box.sx, 12);
            s_more[s_itemCount].longest = 0;
            if (kind == WITH_MOVES) {
                memcpy(s_more[s_itemCount].by, small.by, 4);
            }
        } else if (kind >= WITH_MORPH) {
            Box box = kind == WITH_BLEND ? blend_box(d) : box_of(PLACE_OF(d)->lo, PLACE_OF(d)->hi);

            memcpy(item, &box, 12), memcpy(&item->sx, &box.sx, 12);
            s_more[s_itemCount].longest = 0;
            node->morphs |= kind == WITH_MORPH;
        } else {
            memcpy(item, d + 1, 12), memcpy(&item->sx, d + 4, 12);
            s_more[s_itemCount].longest = longest_side((const float *)d + 9, 5, n);
            if (kind == WITH_MOVES) {
                memcpy(s_more[s_itemCount].by, d + 7 + n * 5, 4);
            }
        }
        item->at = (uint32_t)n << 24 | ((number ? (uint32_t)small.v : (uint32_t)(d + 7)) >> 2 & 0xFFFFFF);
        item->what = (uint32_t)s_clusterCount << 18 | number << 12 | state << 3 | kind;
        {
            for (i = 0; i < n; i += CLUSTER) {
                const int count = n - i < CLUSTER ? n - i : CLUSTER;
                Cluster *c = &s_clusters[s_clusterCount++];
                const float *a, *o;
                const int stride = places(item, i, count, &a, &o);

                if (kind >= WITH_MORPH || number) {
                    const float side = fmaxf(longest_side(a, stride, count), o ? longest_side(o, stride, count) : 0);

                    s_more[s_itemCount].longest = fmaxf(side, s_more[s_itemCount].longest);
                }
                middle(&c->x, a, o, stride, count);
                c->r.r = farthest(&c->x, a, o, stride, count);
                c->r.u = ((c->r.u + 0xFFFF) & ~0xFFFF) | count;
            }
        }
        s_itemCount++, node->count++;
        node->last = state;
        at += 1 + total;
    }
    return node->count != 0;
}

/* When there is no room all lists are dropped: some are of places that the camera left. One picture that needs more than there is goes the old way. */
static uint32_t s_head[4];

static __attribute__((noinline)) Node *make_node(uint32_t *p, int words)
{
    Node *node;
    int made = 0;

    if (!s_nodeCount || TkGetNowEventJumpId() != s_room) { /* those of the last map */
        drop_nodes();
        s_room = TkGetNowEventJumpId();
    }
    if (p[9] == s_refused) {
        return 0;
    }
    for (;;) {
        const int items = s_itemCount, clusters = s_clusterCount;

        if (s_nodeCount < NODES) {
            node = &s_nodes[s_nodeCount];
            *node = (Node){ .packet = p, .first = items };
            made = make_items(node, p, words);
            if (made > 0) {
                if (!s_nodeCount) {
                    memcpy(s_head, p + 16, sizeof s_head);
                }
                node->oneSided = p[21] >> 15 & 1, node->other = memcmp(s_head, p + 16, sizeof s_head) != 0;
                p[9] = ++s_nodeCount;
                return node;
            }
            s_itemCount = items, s_clusterCount = clusters;
        } else {
            made = -1;
        }
        if (made < 0 && s_keepLists) {
            return 0;
        }
        if (!made || !s_nodeCount || ge_frame - s_dropped < 60) {
            break;
        }
        drop_nodes();
    }
    p[9] = s_refused;
    gfx_note(made ? "no room for the list of a map's packet, words" : "a map's packet that is no list, words", words);
    return 0;
}

#include "gfx_map_fast.h"

/* ---- drawing them: first what is in the picture, in the VFPU without anything else in between, then the GE's commands */

typedef struct { const Item *item; uint32_t edge; float near, far; } Seen; /* edge: 0 = all of it is in the picture; near, far: from the near plane */
typedef struct { uint8_t seen, first, count; uint16_t cut; } Range; /* cut: a bit for each triangle that may have to be cut */
#define AT_ONCE 64

/* The items from i to end whose boxes are in the picture. M100, C300: the edges, M200, C310: their sizes */
static int items_seen(const Item *i, const Item *end, const Plane *size, Seen *to)
{
    Seen *o = to;

    __asm__ volatile(
        "lv.q C300, 0(%3)\n\tlv.q C100, 16(%3)\n\tlv.q C110, 32(%3)\n\tlv.q C120, 48(%3)\n\tlv.q C130, 64(%3)\n\t"
        "lv.q C310, 0(%4)\n\tlv.q C200, 16(%4)\n\tlv.q C210, 32(%4)\n\tlv.q C220, 48(%4)\n\tlv.q C230, 64(%4)\n\tli $12, 0x80808080\n"
        "1:\n\tlv.q C000, 0(%0)\n\tlv.q C010, 16(%0)\n\t"
        "vhtfm4.q C020, M100, C000\n\tvhtfm4.q C030, M200, C010\n\tvhdp.q S320, C000, C300\n\tvhdp.q S321, C010, C310\n\t"
        "vadd.q C000, C020, C030\n\tvsub.q C010, C020, C030\n\tvadd.s S331, S320, S321\n\tvsub.s S330, S320, S321\n\t"
        "vi2c.q S322, C000\n\tvi2c.q S323, C010\n\taddiu %0, %0, 32\n\t"
        "mfv $8, S322\n\tmfv $9, S331\n\tmfv $10, S323\n\tmfv $11, S330\n\t"
        "and $8, $8, $12\n\tsrl $9, $9, 31\n\tor $8, $8, $9\n\tbnez $8, 2f\n\t"
        "and $10, $10, $12\n\tsrl $11, $11, 31\n\tor $10, $10, $11\n\taddiu $9, %0, -32\n\t"
        "sw $9, 0(%1)\n\tsw $10, 4(%1)\n\tsv.s S330, 8(%1)\n\tsv.s S331, 12(%1)\n\taddiu %1, %1, 16\n"
        "2:\n\tbne %0, %2, 1b"
        : "+r"(i), "+r"(o) : "r"(end), "r"(s_map.edge), "r"(size) : "$8", "$9", "$10", "$11", "$12", "memory");
    return o - to;
}

/* A bit for each triangle of a cluster that is in the picture and so near to the camera that it may reach out of the area of the GE. After the look at
 * the cluster in clusters_seen. M400: four balls, M500: from the edges, C600: from the near plane, C610, C620: what the cluster's middle has of both, all in
 * the unit of the balls. */
static unsigned triangles_near(const Cluster *c)
{
    const Ball *b = s_details[DETAIL(c)].of;
    const int n = OF_CLUSTER(c) / 3;
    unsigned found = 0;
    int i;

    __asm__ volatile("vmul.s S630, S003, S333\n\tvone.q C610\n\tvrcp.s S630, S630\n\tvmul.s S631, S320, S630\n\tvscl.q C620, C020, S630\n\t"
                     "vscl.q C610, C610, S631" : : : "memory");
    for (i = 0; i < n; i += 4, b += 4) {
        uint32_t out, near;

        __asm__ volatile("lv.q C600, 0(%2)\n\tvc2i.s C400, S600\n\tvc2i.s C410, S601\n\tvc2i.s C420, S602\n\tvc2i.s C430, S603\n\t"
                         "vi2f.q C400, C400, 24\n\tvi2f.q C410, C410, 24\n\tvi2f.q C420, C420, 24\n\tvi2f.q C430, C430, 24\n\t"
                         "vtfm4.q C500, M200, C400\n\tvtfm4.q C510, M200, C410\n\tvtfm4.q C520, M200, C420\n\tvtfm4.q C530, M200, C430\n\t"
                         "vtfm4.q C600, M400, C310\n\tvadd.q C500, C500, C620\n\tvadd.q C510, C510, C620\n\tvadd.q C520, C520, C620\n\t"
                         "vadd.q C530, C530, C620\n\tvadd.q C600, C600, C610\n\tvmin.q R500, R500, R501\n\tvmin.q R502, R502, R503\n\t"
                         "vi2c.q S632, C600\n\tvmin.q R500, R500, R502\n\tmfv %1, S632\n\tvi2c.q S633, R500\n\tmfv %0, S633"
                         : "=r"(out), "=&r"(near) : "r"(b), "m"(*(const Ball (*)[4])b));
        near &= ~out & 0x80808080;
        if (near) {
            found |= (near >> 7) * 0x01020408 >> 24 << i; /* the four signs next to each other */
        }
    }
    return found & ((1u << n) - 1);
}

/* The parts of the items that are in the picture. The GE leaves out a triangle that reaches out of its area. One that is also in the picture has a side
 * that is long and near to the camera (s_map.length); that is looked for in the clusters, then in their triangles.
 * M200: the edges with their lengths, C310: the near plane with less than its length by twice the reach, C330: length of the near plane, how near for the
 * item's longest side, 2 * the reach, the unit of Ball */
static void load_clusters(const float *length)
{
    const float unit = 0.01f;

    __asm__ volatile("vmmov.q M200, M100\n\tvmov.q C310, C300\n\tlv.s S203, 0(%0)\n\tlv.s S213, 4(%0)\n\tlv.s S223, 8(%0)\n\tlv.s S233, 12(%0)\n\t"
                     "lv.s S330, 16(%0)\n\tlv.s S332, 20(%0)\n\tmtv %1, S333\n\tvadd.s S332, S332, S332\n\tvadd.s S313, S330, S332\n\tvneg.s S313, S313"
                     : : "r"(length), "r"(unit) : "memory");
}

static int clusters_seen(const Seen *seen, int count, const float *length, Range *to)
{
    Range *o = to;
    int k, loaded = 0;

    for (k = 0; k < count; k++) {
        const Item *item = seen[k].item;
        const int n = COUNT(item);
        Cluster *c = &s_clusters[FIRST_CLUSTER(item)];
        int at, more, joins = 0;

        if (!seen[k].edge) {
            *o++ = (Range){ k, 0, n, 0 };
            continue;
        }
        if (!loaded) {
            loaded = 1;
            load_clusters(length);
        }
        __asm__ volatile("mtv %0, S331" : : "r"(s_more[item - s_items].longest * length[5]));
        for (at = 0; at < n; at += more, c++) {
            uint32_t out, far, near;
            unsigned cut = 0;

            __asm__ volatile("lv.q C000, 0(%3)\n\tvhtfm4.q C020, M100, C000\n\tvscl.q C030, R203, S003\n\tvhdp.q S320, C000, C300\n\tvmul.s S321, S003, S330\n\t"
                             "vmul.s S322, S003, S332\n\tvadd.q C030, C020, C030\n\tvmin.s S322, S322, S331\n\tvadd.s S323, S320, S321\n\tvsub.s S321, S320, S321\n\t"
                             "vi2c.q S010, C030\n\tvsub.s S321, S321, S322\n\tmfv %0, S010\n\tmfv %1, S323\n\tmfv %2, S321"
                             : "=&r"(out), "=&r"(far), "=&r"(near) : "r"(c), "m"(*c));
            more = OF_CLUSTER(c);
            if ((out & 0x80808080) | far >> 31) {
                joins = 0;
                continue;
            }
            if (near >> 31) {
                if (!DETAIL(c)) {
                    make_details(c, item, at); /* needs the VFPU's registers: this cluster once more */
                    __asm__ volatile("lv.q C300, 0(%0)\n\tlv.q C100, 16(%0)\n\tlv.q C110, 32(%0)\n\tlv.q C120, 48(%0)\n\tlv.q C130, 64(%0)" : : "r"(s_map.edge) : "memory");
                    load_clusters(length);
                    __asm__ volatile("mtv %0, S331" : : "r"(s_more[item - s_items].longest * length[5]));
                    more = 0, c--;
                    continue;
                }
                cut = triangles_near(c);
            }
            if (joins && !cut) {
                o[-1].count += more;
            } else {
                *o++ = (Range){ k, at, more, cut };
            }
            joins = !cut;
        }
    }
    return o - to;
}

/* what ge_map and texture_scale have set, as commands */
static void take_state(State *s)
{
    static const uint8_t others[] = { G_TEXTURE_WRAP, G_TEXTURE_FILTER, G_TEXTURE_SCALE, G_TEXTURE_SCALE + 1, G_TEXTURE_OFFSET, G_TEXTURE_OFFSET + 1, /* with a texture */
                                      G_TEXTURE, G_TEXTURE_FUNC, G_BLEND, G_BLEND_FUNC, G_BLEND_FUNC + 1, G_BLEND_FUNC + 2 };
    const int levels = ge_now[G_TEXTURE_MODE] >> 16;
    uint32_t *o = s->w;
    unsigned i;

#define TAKE(command) *o++ = (uint32_t)(command) << 24 | ge_now[command]
    if (ge_texture) {
        TAKE(G_TEXTURE_AT), TAKE(G_TEXTURE_WIDTH), TAKE(G_TEXTURE_MODE), TAKE(G_TEXTURE_FORMAT), TAKE(G_TEXTURE_SIZE);
        for (i = 1; (int)i <= levels; i++) {
            TAKE(G_TEXTURE_AT + i), TAKE(G_TEXTURE_WIDTH + i), TAKE(G_TEXTURE_SIZE + i);
        }
        if (levels) {
            TAKE(G_TEXTURE_LEVEL);
        }
    }
    s->texture = o - s->w;
    if (ge_texture && ge_texture->clut) {
        TAKE(G_CLUT), TAKE(G_CLUT + 1), TAKE(G_CLUT_FORMAT);
        *o++ = G_CLUT_LOAD << 24 | (ge_texture->format == GU_PSM_T4 ? 2 : 32);
    }
    s->colors = o - s->w;
    for (i = ge_texture ? 0 : 6; i < (ge_now[G_BLEND] ? sizeof others : sizeof others - 3); i++) {
        TAKE(others[i]);
    }
    s->all = o - s->w;
#undef TAKE
}

/* is what the GE was given for it the first time still right? */
/* the GS registers as the packets write them */
static void write_state(const State *s)
{
    if (s->given == 7) {
        gs_map(s->first, s->last, s->clamp);
    }
    if (s->alpha != NO_ALPHA && s->alpha != ALPHA_OF(gs[R_ALPHA + 1])) {
        gs_map_alpha(s->alpha);
    }
}

/* the registers besides the texture's and ALPHA on which it depends what ge_map does; not 0 */
static uint32_t others_now(void)
{
    static const uint8_t reg[] = { R_TEST + 1, R_ZBUF + 1, R_FBA + 1, R_PABE, R_COLCLAMP, R_DTHE, R_TEXA, R_TEXCLUT };
    static uint32_t epoch, others;
    unsigned i;

    if (epoch != gs_version - gs_textures || !others) {
        others = (uint32_t)(gs[R_FRAME + 1] >> 24) ^ prof_textures << 29; /* not where the picture is: ge_map_stays */
        for (i = 0; i < sizeof reg; i++) {
            const uint64_t v = gs[reg[i]];

            others = (others << 7 | others >> 25) ^ (uint32_t)v;
            others = others * 0x9E3779B1u ^ (uint32_t)(v >> 32);
        }
        others |= 1;
        epoch = gs_version - gs_textures;
    }
    return others;
}

/* the state's texture; it counts as used in this picture then */
static int still_there(const State *s)
{
    TextureNow now;
    float at[2];

    if (!(s->prim & 0x10)) {
        return 1;
    }
    if (BITS(s->tex0, 0, 14) < 0x2E00 && ge_picture(s->tex0, at)) {
        return 0;
    }
    ge_distant = 1;
    mem_texture_now(s->tex0, s->clamp, &now);
    ge_distant = 0;
    return !memcmp(&now, &s->now, sizeof now);
}

/* ALPHA_2 is that of an earlier packet */
static inline int inherits(const State *s) { return s->alpha == NO_ALPHA && s->prim & 0x40; }

/* The GE's state for the next drawings. The first time ge_map finds it out, from the GS's registers; later its commands are sent again, and the registers
 * may stay as they are: vu1_late gives them what they have to have in the end. A texture is looked up once in a picture at least: that says that it is needed */
static void set_state(State *s)
{
    const uint32_t epoch = gs_version - gs_textures;

    s_state = s;
    if (s->draw == READY && ge_map_stays() && s->filter == BITS(gs[R_TEX1 + 1], 5, 1) && (!inherits(s) || s->blended == ALPHA_OF(gs[R_ALPHA + 1]))
        && ((s->epoch == epoch && s->gone == mem_gone) || (s->others == others_now() && still_there(s)))) {
        const uint32_t *w = s->w, *end = w + s->texture;
        uint32_t *o = ge_at;

        s->epoch = epoch, s->gone = mem_gone;
        if (s->alpha != NO_ALPHA && s->alpha != ALPHA_OF(gs[R_ALPHA + 1])) {
            gs_map_alpha(s->alpha); /* for those that inherit it */
        }
        if (w < end && (ge_now[G_TEXTURE_AT] != (w[0] & 0xFFFFFF) || ge_now[G_TEXTURE_WIDTH] != (w[1] & 0xFFFFFF) || ge_now[G_TEXTURE_MODE] != (w[2] & 0xFFFFFF))) {
            for (; w < end; w++) {
                ge_now[*w >> 24] = *w & 0xFFFFFF, *o++ = *w;
            }
            *o++ = G_TEXTURE_FLUSH << 24;
        }
        w = end, end = s->w + s->colors;
        if (w < end && (ge_now[G_CLUT] != (w[0] & 0xFFFFFF) || ge_now[G_CLUT + 1] != (w[1] & 0xFFFFFF))) {
            for (; w < end; w++) {
                ge_now[*w >> 24] = *w & 0xFFFFFF, *o++ = *w;
            }
        }
        for (w = end, end = s->w + s->all; w < end; w++) {
            if (ge_now[*w >> 24] != (*w & 0xFFFFFF)) {
                ge_now[*w >> 24] = *w & 0xFFFFFF, *o++ = *w;
            }
        }
        ge_at = o;
        return;
    }
    write_state(s);
    if (ge_map_stays() && s->draw != READY && s->epoch == epoch && s->gone == mem_gone) {
        return;
    }
    s->draw = ge_map(s->prim);
    s->fogged = s->prim >> 5 & 1, s->filter = BITS(gs[R_TEX1 + 1], 5, 1);
    s->epoch = gs_version - gs_textures, s->gone = mem_gone, s->blended = ALPHA_OF(gs[R_ALPHA + 1]);
    s->others = 0;
    s_mayWait[s - s_states] = s->prim >> 3 & 8;
    if (s->draw == READY) {
        if (ge_alphaScale != 256 || ge_alphaAdd) {
            gfx_note("alpha of a map's texture, TEXA", (uint32_t)gs[R_TEXA]);
        }
        texture_scale(1, 8);
        memcpy(s->scale, s_scale, sizeof s->scale);
        take_state(s);
        if (!inherits(s)) {
            s->others = others_now();
            s_mayWait[s - s_states] |= 1 | s->fogged << 1;
            if (s->prim & 0x10) {
                s->tex0 = gs_tex0(1);
                ge_distant = 1;
                mem_texture_now(s->tex0, s->clamp, &s->now);
                ge_distant = 0;
            }
        } else {
            gfx_note("a drawing of the map with the ALPHA of another one, PRIM", s->prim);
        }
    }
}

static inline void put_triangles(const MapVertex *v, int n)
{
    ge_set(G_BASE, (uint32_t)v >> 8 & 0xF0000);
    ge_put(G_VADDR, (uint32_t)v);
    ge_put(G_PRIM, GU_TRIANGLES << 16 | n);
}

/* What the vertices of the next drawing are: 0 = the map's own, the highest bit = small ones, as in SMALL_AT but for the address; others: as in Late. */
static uint32_t s_placed;
static void place(uint32_t at, uint32_t wind);
static void tint_state(void);

/* A part of an item of small vertices in 32 bits, see Late: where they are, the number of their middle, whether there is an index; its first vertex, its vertices,
 * those of the item */
#define WITH_INDEX 0x40000000
#define SMALL_AT(item) (0x80000000 | (uint32_t)s_middles[MIDDLE_OF(item)][3] << 30 | (uint32_t)MIDDLE_OF(item) << 24 | ((item)->at & 0xFFFFFF))
#define SMALL_PART(first, count, n) ((first) / CLUSTER | (count) / 3 << 3 | (INDEX_BYTES(n) / 4 - 1) << 10)
#define IS_SMALL(at) ((at) >> 31)
#define SMALL_VERTICES(at) ((const SmallVertex *)(0x08000000 | ((at) << 2 & 0x3FFFFFC)))
#define SMALL_INDEX(at, part) ((at) & WITH_INDEX ? (const uint8_t *)SMALL_VERTICES(at) - (((part) >> 10) + 1) * 4 : 0)
#define SMALL_FIRST(part) ((int)((part) & 7) * CLUSTER)
#define SMALL_COUNT(part) ((int)((part) >> 3 & 127) * 3)
#define SMALL_MIDDLE(at) ((at) >> 24 & 63)

static __attribute__((noinline)) void placed_small(uint32_t now)
{
    const uint32_t data = (uint32_t)(G_WORLD + 1) << 24;
    const int16_t *at = s_middles[SMALL_MIDDLE(now)];
    union { float f; uint32_t u; } size = { 32768 / MAP_GRID }, x = { at[0] }, y = { at[1] }, z = { at[2] };
    uint32_t *o;

    ge_set(G_VTYPE, now & WITH_INDEX ? SMALL_TYPE | GU_INDEX_8BIT : SMALL_TYPE);
    if (IS_SMALL(s_placed)) {
        o = ge_at;
        *o++ = (uint32_t)G_WORLD << 24 | 9;
    } else {
        if ((s_placed & 3) == 2) { /* the lights are for colors that change */
            tint_state();
        }
        o = ge_at;
        o[0] = (uint32_t)G_WORLD << 24;
        o[1] = data | size.u >> 8, o[2] = data, o[3] = data, o[4] = data, o[5] = data | size.u >> 8, o[6] = data, o[7] = data, o[8] = data, o[9] = data | size.u >> 8;
        o += 10;
    }
    o[0] = data | x.u >> 8, o[1] = data | y.u >> 8, o[2] = data | z.u >> 8;
    ge_at = o + 3;
    s_placed = now;
}

static inline void place_small(uint32_t at)
{
    at &= 0xFF000000;
    if (at != s_placed) {
        placed_small(at);
    }
}

/* index: 0 = there is none */
static inline void put_small(const SmallVertex *v, const uint8_t *index, int first, int n)
{
    if (index) {
        index += first;
        ge_set(G_BASE, (uint32_t)index >> 8 & 0xF0000);
        ge_put(G_IADDR, (uint32_t)index);
    } else {
        v += first;
    }
    ge_set(G_BASE, (uint32_t)v >> 8 & 0xF0000);
    ge_put(G_VADDR, (uint32_t)v);
    ge_put(G_PRIM, GU_TRIANGLES << 16 | n);
}

/* A part of an item with triangles that may reach from the picture out of the area of the GE, which leaves them out then: those that do are cut. All others
 * it can have as they are: what it leaves out or cuts at the near plane is not in the picture. near: a bit for each triangle to look at */
static __attribute__((noinline)) void put_cut(const MapVertex *v, int n, unsigned near, int side)
{
    struct { uint32_t planes; int at; } found[CLUSTER / 3];
    int i, k, count = 0, whole = 0, cuts = 0;

    for (i = 0; near; i += 3, near >>= 1) {
        uint32_t c[3];

        if (near & 1) {
            vertices_out(c, v + i, 3);
            if ((c[0] | c[1] | c[2]) && !(c[0] & c[1] & c[2]) && !hidden(v + i, side)) {
                found[count].planes = c[0] | c[1] | c[2], found[count++].at = i;
            }
        }
    }
    if (count) {
        uint16_t *index;
        MapVertex *extra;

        ge_reserve(n * 2 + count * CUT_MOST * sizeof *extra + 64);
        index = ge_vertices(n * 2);
        for (i = k = 0; i < n; i += 3) {
            if (k < count && found[k].at == i) {
                k++;
            } else {
                index[whole] = i, index[whole + 1] = i + 1, index[whole + 2] = i + 2;
                whole += 3;
            }
        }
        extra = ge_vertices(count * CUT_MOST * sizeof *extra);
        for (i = 0; i < count; i++) {
            cuts += cut(extra + cuts, v + found[i].at, found[i].planes);
        }
        ge_vertices_end(extra, extra + cuts);
        if (whole) {
            ge_set(G_VTYPE, MAP | GU_INDEX_16BIT);
            ge_set(G_BASE, (uint32_t)index >> 8 & 0xF0000);
            ge_put(G_IADDR, (uint32_t)index);
            put_triangles(v, whole);
            ge_set(G_VTYPE, MAP);
        }
        if (cuts) {
            put_triangles(extra, cuts);
        }
    } else {
        put_triangles(v, n);
    }
}

/* the same for small vertices */
static __attribute__((noinline)) void put_cut_small(uint32_t at, uint32_t part, unsigned near, int side)
{
    static struct { MapVertex v[3]; uint32_t planes; int at; } found[CLUSTER / 3];
    const SmallVertex *v = SMALL_VERTICES(at);
    const uint8_t *index = SMALL_INDEX(at, part);
    const int first = SMALL_FIRST(part), n = SMALL_COUNT(part), number = SMALL_MIDDLE(at);
    int i, j, k, count = 0, whole = 0, cuts = 0;

    for (i = 0; near; i += 3, near >>= 1) {
        uint32_t c[3];

        if (near & 1) {
            small_vertices(found[count].v, v, index, first + i, s_middles[number], 3);
            vertices_out(c, found[count].v, 3);
            if ((c[0] | c[1] | c[2]) && !(c[0] & c[1] & c[2]) && !hidden(found[count].v, side)) {
                found[count].planes = c[0] | c[1] | c[2], found[count++].at = i;
            }
        }
    }
    if (count) {
        uint8_t *rest;
        MapVertex *extra;

        ge_reserve(n + count * CUT_MOST * sizeof *extra + 64);
        rest = ge_vertices(n);
        for (i = k = 0; i < n; i += 3) {
            if (k < count && found[k].at == i) {
                k++;
            } else {
                for (j = first + i; j < first + i + 3; j++) {
                    rest[whole++] = index ? index[j] : j;
                }
            }
        }
        extra = ge_vertices(count * CUT_MOST * sizeof *extra);
        for (i = 0; i < count; i++) {
            cuts += cut(extra + cuts, found[i].v, found[i].planes);
        }
        ge_vertices_end(extra, extra + cuts);
        if (whole) {
            place_small(at | WITH_INDEX);
            put_small(v, rest, 0, whole);
        }
        if (cuts) {
            place(0, 0);
            put_triangles(extra, cuts);
        }
    } else {
        place_small(at);
        put_small(v, index, first, n);
    }
}

/* the vertices that are different in each picture, for a part of an item */
static __attribute__((noinline)) const MapVertex *made_vertices(const Item *item, const Range *r, float weight)
{
    const MapVertex *v = PLACE(item);
    const uint32_t *other = (const uint32_t *)(v + COUNT(item)) + r->first;
    MapVertex *o;

    if ((item->what & 7) == WITH_COLORS) {
        weight = weight <= 0 ? 0 : weight >= 1 ? 256 : (int)(weight * 256 + 0.5f);
        if (weight == 0) {
            return v + r->first;
        }
    }
    ge_reserve(((r->count + 3) & ~3) * sizeof *o + 256 + (r->cut ? r->count * (2 + CUT_MOST / 3 * sizeof *o) : 0)); /* with what put_cut makes for these */
    o = map_vertices(r->count);
    switch (item->what & 7) {
    case WITH_COLORS: mix_colors(o, v + r->first, other, r->count, (uint32_t)weight); break;
    case WITH_PLACES: move_places(o, v + r->first, other, r->count, weight); break;
    case WITH_MORPH: between(o, (const uint32_t *)v - 7, r->first, r->count, weight); break;
    case WITH_BLEND: blended(o, (const uint32_t *)v - 7, r->first, r->count, clamped(weight)); break;
    }
    return o;
}

/* no light is on: color = emissive + ambient light * the vertex's color */
static void only_ambient(uint32_t add, uint32_t scale, uint32_t alpha)
{
    int i;

    ge_set(G_LIGHTING, 1);
    for (i = 0; i < 3; i++) {
        ge_set(G_LIGHT + i, 0);
    }
    ge_set(G_VERTEX_COLOR, 1);
    ge_set(G_EMISSIVE, add);
    ge_set(G_AMBIENT, scale);
    ge_set(G_AMBIENT_ALPHA, alpha);
}

static void tint_state(void)
{
    if (s_tint == 1) {
        only_ambient(s_tintAdd, s_tintScale, s_tintAlpha);
    } else {
        ge_set(G_LIGHTING, 0);
    }
}

/* The colors of all that waits, and of the last packet: s_tint, the factor, what is added. What goes the old way uses s_tint, too */
static int s_lateTint, s_lateChanges; /* s_lateChanges: there are a factor and an addition, which may be 1 and 0 */
static uint32_t s_lateTinted[8] __attribute__((aligned(16)));

/* s_lateTint from VU1's memory */
static void late_tint(void)
{
    s_lateTint = s_tint = 0;
    s_lateChanges = vu1_mem[5][1] != 0;
    if (s_lateChanges) {
        s_lateTint = s_tint = tint_begin() ? s_tint : 2;
        memcpy(s_lateTinted, vec(6), 16), memcpy(s_lateTinted + 4, vec(7), 16);
    }
}

/* the vertices as s_tint == 2 has them. more: bytes that are needed for the same drawing */
static const MapVertex *tinted(const MapVertex *v, int n, int more)
{
    MapVertex *o;

    ge_reserve(((n + 3) & ~3) * sizeof *o + 256 + more);
    o = map_vertices(n);
    tint_four(o, v, n, (const float *)s_lateTinted);
    return o;
}

/* the same for small ones; they become vertices like the others */
static const MapVertex *tinted_small(uint32_t at, uint32_t part, int more)
{
    const int n = SMALL_COUNT(part);
    MapVertex *o;

    ge_reserve(((n + 3) & ~3) * sizeof *o + 256 + more);
    o = map_vertices(n);
    small_vertices(o, SMALL_VERTICES(at), SMALL_INDEX(at, part), SMALL_FIRST(part), s_middles[SMALL_MIDDLE(at)], n);
    tint_four(o, o, n, (const float *)s_lateTinted);
    return o;
}

/* what all batches of a packet have in common */
static void node_state(int side)
{
    ge_view(&s_map.view, s_map.key);
    ge_projection(1, s_map.depth[0], s_map.depth[1]);
    if (!s_placed) { /* small vertices stay from one packet to the next */
        ge_set(G_VTYPE, MAP);
    }
    tint_state();
    cull(side);
}

/* Pairs of vertices: where their batch is, + 1: it moves in the wind, + 2: its colors change */
#define PAIRS_OF(item) ((uint32_t)PLACE(item) - ((item->what & 7) == WITH_BLEND ? 26 : 27))
#define BATCH_OF(pairs) ((const uint32_t *)((pairs) & ~3u))

static inline const MapVertex *pair_at(uint32_t pairs, int number)
{
    return pairs & 1 ? (const MapVertex *)(MORPH_OF(BATCH_OF(pairs)) + number * 2) : (const MapVertex *)(BLEND_OF(BATCH_OF(pairs)) + number * 2);
}

/* the colors of a batch that has 0 for its least and 255 for its greatest one */
static void blend_colors(const BlendPlace *m, float weight)
{
    uint32_t add = 0, scale = 0, alpha = (uint32_t)(m->alpha + (m->otherAlpha - m->alpha) * weight + 0.5f);
    int k;

    for (k = 0; k < 3; k++) {
        uint32_t least = m->least[k], range = m->range[k];

        if (s_tint == 1) {
            const uint32_t factor = s_tintScale >> k * 8 & 0xFF;

            least = (least * factor + 127) / 255 + (s_tintAdd >> k * 8 & 0xFF), range = (range * factor + 127) / 255;
            least = least > 255 ? 255 : least;
        }
        add |= least << k * 8, scale |= range << k * 8;
    }
    only_ambient(add, scale, s_tint == 1 ? alpha * s_tintAlpha / 255 : alpha);
}

/* From now on the GE goes from one vertex to the other for this batch: weight 0 = the first. Its short floats have what place_unit chose exactly. */
static void pairs_begin(uint32_t pairs, float weight)
{
    const uint32_t *d = BATCH_OF(pairs);
    const float *at = pairs & 1 ? PLACE_OF(d)->at : BLEND_PLACE(d)->at;
    union { float f; uint32_t u; } size = { pairs & 1 ? PLACE_OF(d)->unit * 32768 : 32768.0f / BLEND_PLACE(d)->unit }, x = { at[0] }, y = { at[1] }, z = { at[2] };
    const uint32_t number = (uint32_t)(G_WORLD + 1) << 24;
    uint32_t *o;

    if (pairs & 1) {
        ge_set(G_VTYPE, MORPH);
    } else {
        ge_set(G_VTYPE, BLEND);
        weight = clamped(weight);
        blend_colors(BLEND_PLACE(d), weight);
    }
    weight = (int)(weight * 32768 + 0.5f) * (1 / 32768.0f); /* the GE's short floats have this and 1 - this exactly: else the sum is not 1, and all corners move */
    ge_setf(G_MORPH, 1 - weight);
    ge_setf(G_MORPH + 1, weight);
    o = ge_at;
    o[0] = (uint32_t)G_WORLD << 24;
    o[1] = number | size.u >> 8, o[2] = number, o[3] = number, o[4] = number, o[5] = number | size.u >> 8, o[6] = number, o[7] = number, o[8] = number;
    o[9] = number | size.u >> 8, o[10] = number | x.u >> 8, o[11] = number | y.u >> 8, o[12] = number | z.u >> 8;
    ge_at = o + 13;
}

static void pairs_end(uint32_t pairs)
{
    const uint32_t number = (uint32_t)(G_WORLD + 1) << 24, one = number | 0x3F8000;
    uint32_t *o;

    if (pairs & 2) {
        tint_state();
    }
    ge_set(G_VTYPE, MAP);
    o = ge_at;
    o[0] = (uint32_t)G_WORLD << 24;
    o[1] = one, o[2] = number, o[3] = number, o[4] = number, o[5] = one, o[6] = number, o[7] = number, o[8] = number, o[9] = one, o[10] = number, o[11] = number, o[12] = number;
    ge_at = o + 13;
}

/* one that ge_map gives back, as the packet has it */
static __attribute__((noinline)) void draw_old_way(const Node *node, const Item *item)
{
    const uint32_t *q = node->packet + 22;
    int i = item - &s_items[node->first], batches;

    for (;;) {
        if (!*q || *q == 0x11000000) {
            q++;
        } else if (i-- == 0) {
            break;
        } else {
            q += is_short(*q) ? *q & 0xFFFF : 1 + (q[41] >> 24 == DONE_MORPH >> 24 ? 51 + (q[41] & 0xFF) * 8 : q[41] >> 8 & 0xFFFF);
        }
    }
    if (is_short(*q)) {
        vu1_short_batch(q);
    } else {
        vu1_static_batch((uint32_t *)q + 1, (item->what & 7) == WITH_MORPH ? 51 + COUNT(item) * 8 : (int)(q[41] >> 8 & 0xFFFF), &batches);
    }
}

static void draw_items(const Node *node, const Seen *seen, const Range *r, const Range *end, int side, float weight)
{
    const Vec *f = vec(3);
    int moved = 0, bent = 1, vertices = 0; /* bent: the fog may be set for other distances */

    gfx_stats.prims += end - r;
    while (r < end) {
        const int k = r->seen;
        const Item *item = seen[k].item;
        const int kind = item->what & 7;
        State *s = &s_states[STATE_OF(item)];

        if (s != s_state) {
            set_state(s);
        }
        if (s->draw != READY) {
            if (s->draw == OLD_WAY) {
                place(0, 0);
                ge_drawn();
                draw_old_way(node, item);
                s_tint = s_lateTint; /* the batch has switched it off */
                node_state(side);
                s_state = 0, bent = 1;
            }
            for (; r < end && r->seen == k; r++) {
            }
            continue;
        }
        if (!s->fogged) {
            ge_set(G_FOG, 0);
            bent = 1;
        } else { /* the same for all batches, except for those that reach its end */
            const int now = f->y > 0 && 255 + (seen[k].far + s_near) * f->x < f->y;

            if (now | bent) {
                ge_fogged = 1;
                fog(f, seen[k].near + s_near > 0 ? seen[k].near + s_near : 0, seen[k].far + s_near);
            }
            bent = now;
        }
        if (kind == WITH_MOVES) {
            int u, v;

            way_of(s_more[item - s_items].by, weight, &u, &v);
            ge_setf(G_TEXTURE_OFFSET, s->scale[2] + u * s->scale[0] / 32768);
            ge_setf(G_TEXTURE_OFFSET + 1, s->scale[3] + v * s->scale[1] / 32768);
            moved = 1;
        } else if (moved) {
            ge_setf(G_TEXTURE_OFFSET, s->scale[2]);
            ge_setf(G_TEXTURE_OFFSET + 1, s->scale[3]);
            moved = 0;
        }
        if (MIDDLE_OF(item)) {
            const uint32_t at = SMALL_AT(item);

            for (; r < end && r->seen == k; r++) {
                const uint32_t part = SMALL_PART(r->first, r->count, COUNT(item));

                if (s_tint == 2) {
                    const MapVertex *v = tinted_small(at, part, r->cut ? r->count * (2 + CUT_MOST / 3 * sizeof *v) : 0);

                    place(0, 0);
                    if (r->cut) {
                        put_cut(v, r->count, r->cut, side);
                    } else {
                        put_triangles(v, r->count);
                    }
                } else if (r->cut) {
                    put_cut_small(at, part, r->cut, side);
                } else {
                    place_small(at);
                    put_small(SMALL_VERTICES(at), SMALL_INDEX(at, part), r->first, r->count);
                }
                vertices += r->count;
            }
            continue;
        }
        if (s_placed) {
            place(0, 0);
        }
        if (kind >= WITH_MORPH && s_tint != 2) {
            const uint32_t pairs = PAIRS_OF(item);
            int begun = 0;

            for (; r < end && r->seen == k; r++) {
                if (!r->cut) {
                    if (!begun) {
                        pairs_begin(pairs, weight);
                        begun = 1;
                    }
                    put_triangles(pair_at(pairs, r->first), r->count);
                } else {
                    const MapVertex *o;

                    if (begun) {
                        pairs_end(pairs);
                        begun = 0;
                    }
                    o = made_vertices(item, r, weight);
                    put_cut(o, r->count, r->cut, side);
                }
                vertices += r->count;
            }
            if (begun) {
                pairs_end(pairs);
            }
            continue;
        }
        for (; r < end && r->seen == k; r++) {
            const MapVertex *v = kind <= WITH_MOVES ? PLACE(item) + r->first : made_vertices(item, r, weight);

            if (s_tint == 2) {
                v = tinted(v, r->count, r->cut ? r->count * (2 + CUT_MOST / 3 * sizeof *v) : 0);
            }
            if (r->cut) {
                put_cut(v, r->count, r->cut, side);
            } else {
                put_triangles(v, r->count);
            }
            vertices += r->count;
        }
    }
    if (moved) {
        s_state = 0;
    }
    gfx_stats.vertices += vertices;
}

/* ---- what waits. The packets come in the order of the map's objects, and each of them would set its textures again: 2400 times in a picture of the
 * Mi'ihen Highroad, for 170 different states. So what is not blended waits until anything else is to be drawn or a matrix changes, and then goes out state
 * by state. */
typedef struct { uint32_t at; union { struct { uint8_t first, count; }; uint16_t triangles; }; uint16_t next; } Late; /* at: the vertices, or as PAIRS_OF, or
 * as SMALL_AT, and triangles as SMALL_PART, or + 3: a stack of gfx_lod.h, triangles + 0x8000 if its colors have an alpha. next: number + 1 | s_wind's << 12 */
#define LATE 4095
static Late *s_late;
static uint16_t s_lateOf[STATES][4][2];     /* first, last; for each side, without and with the fog at its end */
static uint16_t s_lateStates[STATES];       /* in the order they came */
static int s_lateCount, s_lateStateCount, s_lateGiven = -1; /* the state that the packets leave to the GS's registers */
/* What is blended waits, too, and comes after all the rest, in the order of the packets. fog: 0 = that of all, 1 = behind its end, others: s_overFog */
typedef struct { uint32_t at; union { struct { uint8_t first, count; }; uint16_t triangles; }; uint8_t wind, fog; uint16_t state, side; } Over; /* wind: for a stack how much of
 * it is there, 255 = all */
#define OVER 1024
static Over *s_over;
static struct { float near, far; } s_overFog[64];
static int s_overCount, s_overFogs;

void vu1_lists(void *memory) /* VU1_LISTS bytes */
{
    _Static_assert(DETAILS * sizeof(Detail) + ITEMS * (sizeof(Item) + sizeof(More)) + CLUSTERS * sizeof(Cluster) + STATES * sizeof(State) + NODES * sizeof(Node) + LATE * sizeof(Late) + OVER * sizeof(Over) <= VU1_LISTS, "VU1_LISTS");
    s_details = memory;
    s_items = (Item *)(s_details + DETAILS);
    s_clusters = (Cluster *)(s_items + ITEMS);
    s_states = (State *)(s_clusters + CLUSTERS);
    s_nodes = (Node *)(s_states + STATES);
    s_more = (More *)(s_nodes + NODES);
    s_late = (Late *)(s_more + ITEMS); /* these two are empty between two pictures */
    s_over = (Over *)(s_late + LATE);
}

static Vec s_lateFog;
static float s_winds[16], s_wind;            /* how far the wind has moved the vegetation: all that there were lately, the packet's */
static int s_windCount, s_windAt;
int vu1_waits, vu1_changed = 1; /* there is something for vu1_late to do; VU1's memory or the GE's state is not as the last packet of the map left it */

/* The distant parts of the map: stacks of triangles in one unit and with one middle for the whole map, see gfx_lod.h */
typedef struct { uint32_t uv; uint16_t c; int16_t p[3]; } LodVertex;
typedef struct { uint32_t uv, c; int16_t p[3], end; } LodWide;
#define LOD (GU_TEXTURE_16BIT | GU_COLOR_5650 | GU_VERTEX_16BIT | GU_TRANSFORM_3D)
#define LOD_WIDE (GU_TEXTURE_16BIT | GU_COLOR_8888 | GU_VERTEX_16BIT | GU_TRANSFORM_3D)
#define LOD_WIDE_KIND 2
typedef struct { uint32_t at[2]; uint16_t count[2], state, step; uint8_t side, kind; } Stack; /* its two forms; kind: 1 = vegetation, + LOD_WIDE_KIND */
#define LOD_STACKS 2048
static float s_lodAt[3], s_lodSize;

static uint32_t s_placedWind;

/* for the next drawing, at: as in Late but for small vertices (place_small), 0 = the map's own; wind: for a stack whether its colors have an alpha */
static void place(uint32_t at, uint32_t wind)
{
    if ((at & 3) == 3) {
        const uint32_t number = (uint32_t)(G_WORLD + 1) << 24;
        union { float f; uint32_t u; } size = { s_lodSize }, x = { s_lodAt[0] }, y = { s_lodAt[1] }, z = { s_lodAt[2] };
        uint32_t *o;

        ge_set(G_VTYPE, wind ? LOD_WIDE : LOD);
        if ((s_placed & 3) != 3) {
            if ((s_placed & 3) == 2) { /* the lights are for colors that change */
                tint_state();
            }
            o = ge_at;
            o[0] = (uint32_t)G_WORLD << 24;
            o[1] = number | size.u >> 8, o[2] = number, o[3] = number, o[4] = number, o[5] = number | size.u >> 8, o[6] = number, o[7] = number, o[8] = number;
            o[9] = number | size.u >> 8, o[10] = number | x.u >> 8, o[11] = number | y.u >> 8, o[12] = number | z.u >> 8;
            ge_at = o + 13;
        }
        s_placed = 3;
    } else if (at & 3) {
        if (at != s_placed || wind != s_placedWind) {
            if ((s_placed & 3) == 2 && !(at & 2)) {
                tint_state();
            }
            pairs_begin(at, s_winds[wind]);
            s_placed = at, s_placedWind = wind;
        }
    } else if (s_placed) {
        pairs_end((s_placed & 3) == 3 ? 0 : s_placed);
        s_placed = 0;
    }
}

static inline int put_stack(uint32_t at, uint32_t triangles)
{
    const int n = (triangles & 0x7FFF) * 3;

    place(at, triangles >> 15);
    ge_set(G_BASE, at >> 8 & 0xF0000);
    ge_put(G_VADDR, at & ~3);
    ge_put(G_PRIM, GU_TRIANGLES << 16 | n);
    return n;
}

/* A stack that is on its way out: part/255 of it. What is blended has less alpha, and the test for it asks for less; the others get blended by a constant. */
static int put_fading(const State *s, uint32_t at, uint32_t triangles, int part)
{
    int n;

    if (s->prim & 0x40) {
        const uint32_t test = ge_now[G_ALPHA_FUNC];

        if (s_tint) {
            only_ambient(s_tintAdd, s_tintScale, s_tintAlpha * part / 255);
        } else {
            only_ambient(0, 0xFFFFFF, part);
        }
        ge_set(G_ALPHA_FUNC, (test & 0xFF00FF) | ((test >> 8 & 0xFF) * part / 255) << 8);
        n = put_stack(at, triangles);
        ge_set(G_ALPHA_FUNC, test);
        tint_state();
    } else {
        ge_set(G_BLEND, 1);
        ge_set(G_BLEND_FUNC, GU_FIX | GU_FIX << 4);
        ge_set(G_BLEND_FUNC + 1, part * 0x10101);
        ge_set(G_BLEND_FUNC + 2, (255 - part) * 0x10101);
        n = put_stack(at, triangles);
        ge_set(G_BLEND, 0);
    }
    return n;
}

/* the vertices of WITH_MORPH and WITH_BLEND by the CPU */
static const MapVertex *pair_vertices(uint32_t pairs, int first, int count, float weight)
{
    MapVertex *o;

    ge_reserve(((count + 3) & ~3) * sizeof *o + 256);
    o = map_vertices(count);
    if (pairs & 1) {
        between(o, BATCH_OF(pairs), first, count, weight);
    } else {
        blended(o, BATCH_OF(pairs), first, count, clamped(weight));
    }
    return o;
}

/* triangles that have waited: of Late, Over */
static inline int put_late(uint32_t at, uint32_t part, int first, int count, uint32_t wind)
{
    if (IS_SMALL(at)) {
        count = SMALL_COUNT(part);
        if (s_tint == 2) {
            const MapVertex *v = tinted_small(at, part, 0);

            place(0, 0);
            put_triangles(v, count);
        } else {
            place_small(at);
            put_small(SMALL_VERTICES(at), SMALL_INDEX(at, part), SMALL_FIRST(part), count);
        }
    } else if (s_tint == 2) {
        put_triangles(tinted(at & 3 ? pair_vertices(at, first, count, s_winds[wind]) : (const MapVertex *)at + first, count, 0), count);
    } else {
        place(at, wind);
        put_triangles(at & 3 ? pair_at(at, first) : (const MapVertex *)at + first, count);
    }
    return count;
}

static inline void late_state(State *s)
{
    if (s != s_state) {
        set_state(s);
        if (s->draw != READY) {
            gfx_note("a state of the map that is not ready any more", s->prim);
        }
    }
}

static __attribute__((noinline)) void late_over(void)
{
    const Vec *f = &s_lateFog;
    const float end = f->x < 0 ? (f->y - 255) / f->x + 1 : 0;
    const Over *l = s_over, *last = l + s_overCount;
    int bent = -1, vertices = 0;

    ge_reserve(0);
    for (; l < last; l++) {
        State *s = &s_states[l->state];

        late_state(s);
        if (s->draw != READY) {
            continue;
        }
        cull(l->side ? CLOCKWISE : BOTH);
        if (!s->fogged) {
            ge_set(G_FOG, 0);
            bent = -1;
        } else if (bent != l->fog) {
            bent = l->fog;
            ge_fogged = 1;
            fog(f, bent == 0 ? 0 : bent == 1 ? end : s_overFog[bent - 2].near, bent == 0 ? 0 : bent == 1 ? end + 1 : s_overFog[bent - 2].far);
        }
        if (!IS_SMALL(l->at) && (l->at & 3) == 3) {
            vertices += l->wind == 255 ? put_stack(l->at, l->triangles) : put_fading(s, l->at, l->triangles, l->wind);
        } else {
            vertices += put_late(l->at, l->triangles, l->first, l->count, l->wind);
        }
        if (!((l - s_over) & 63)) {
            ge_drawn();
            ge_reserve(0);
        }
    }
    place(0, 0);
    ge_drawn();
    gfx_stats.prims += s_overCount;
    gfx_stats.vertices += vertices;
    s_overCount = s_overFogs = 0;
}

static __attribute__((noinline)) void late_draw(void)
{
    const Vec *f = &s_lateFog;
    const float end = f->x < 0 ? (f->y - 255) / f->x + 1 : 0;
    int i, way, vertices = 0, done = 0;
    const int was = s_tint;

    s_tint = s_lateTint;
    ge_reserve(0);
    node_state(BOTH);
    if (!ge_map_stays()) {
        s_state = 0;
    }
    for (i = 0; i < s_lateStateCount; i++) {
        const int n = s_lateStates[i];
        State *s = &s_states[n];

        for (way = 0; way < 4; way++) {
            int at = s_lateOf[n][way][0];

            if (!at) {
                continue;
            }
            s_lateOf[n][way][0] = 0;
            late_state(s);
            if (s->draw != READY) {
                continue;
            }
            cull(way & 1 ? CLOCKWISE : BOTH);
            if (!s->fogged) {
                ge_set(G_FOG, 0);
            } else {
                ge_fogged = 1;
                fog(f, way & 2 ? end : 0, way & 2 ? end + 1 : 0);
            }
            while (at) {
                const Late *l = &s_late[at - 1];

                if (!IS_SMALL(l->at) && (l->at & 3) == 3) {
                    vertices += put_stack(l->at, l->triangles);
                } else {
                    vertices += put_late(l->at, l->triangles, l->first, l->count, l->next >> 12);
                }
                at = l->next & 4095;
                if (!(++done & 63)) {
                    ge_drawn();
                    ge_reserve(0);
                }
            }
        }
    }
    place(0, 0);
    ge_drawn();
    gfx_stats.prims += s_lateCount;
    gfx_stats.vertices += vertices;
    s_lateCount = s_lateStateCount = 0;
    if (s_overCount) {
        late_over();
    }
    s_tint = was;
}

/* before anything else than the map's packets draws, changes the GS's registers or runs a program */
void vu1_late(void)
{
    vu1_waits = 0, vu1_changed = 1;
    if (s_lateCount | s_overCount) {
        late_draw();
    }
    if (s_placed) {
        ge_reserve(0);
        place(0, 0);
    }
    s_state = 0;
    if (s_lateGiven >= 0) {
        write_state(&s_states[s_lateGiven]);
        s_lateGiven = -1;
    }
}

/* way: + 1 = only the front of its triangles, + 2 = behind the end of the fog */
static inline void late_add(int state, int way, Late late)
{
    uint16_t (*all)[2] = s_lateOf[state], *of = all[way];

    if (s_lateCount == LATE) {
        late_draw();
    }
    s_late[s_lateCount++] = late;
    if (!(all[0][0] | all[1][0] | all[2][0] | all[3][0])) {
        s_lateStates[s_lateStateCount++] = state;
    }
    if (of[0]) {
        s_late[of[1] - 1].next |= s_lateCount;
    } else {
        of[0] = s_lateCount;
    }
    of[1] = s_lateCount;
}

/* takes what may wait out of the ranges and returns how many are left */
static int wait_for_others(const Seen *seen, Range *r, int count, int side)
{
    const Vec *f = vec(3);
    const Range *end = r + count;
    Range *o = r, *from = r;
    int blended = 0;

    while (r < end) {
        const int k = r->seen;
        const Item *item = seen[k].item;
        const int kind = item->what & 7, n = STATE_OF(item), may = s_mayWait[n];
        const float near = seen[k].near > 0 ? seen[k].near : 0;
        const int small = MIDDLE_OF(item);
        const uint32_t at = small ? SMALL_AT(item) : kind >= WITH_MORPH ? PAIRS_OF(item) : (uint32_t)PLACE(item);
        int way = side == CLOCKWISE, bent = 0;

        if (s_fasts) {
            s_fasts->drawn[item - s_items] = ge_frame;
            if (small && at & WITH_INDEX && s_wantedCount < WANTED) {
                s_fasts->wanted[s_wantedCount++] = item - s_items;
            }
        }

        if (!(may & 1) || (kind != AS_IT_IS && kind < WITH_MORPH)) {
            way = -1;
        } else if (may & 2 && f->y > 0 && 255 + (seen[k].far + s_near) * f->x < f->y) {
            if (255 + (near + s_near) * f->x < f->y) {
                way |= 2, bent = 1;
            } else if (may & 8) {
                bent = s_overFogs + 2;
                if (s_overFogs == 64) {
                    way = -1;
                } else {
                    s_overFog[s_overFogs].near = near + s_near, s_overFog[s_overFogs++].far = seen[k].far + s_near;
                }
            } else {
                way = -1;
            }
        }
        for (; r < end && r->seen == k; r++) {
            uint32_t part;

            if (way < 0 || r->cut) {
                blended |= may | (s_states[n].prim >> 3 & 8);
                *o++ = *r;
                continue;
            }
            part = small ? SMALL_PART(r->first, r->count, COUNT(item)) : r->first | r->count << 8; /* as first and count */
            if (may & 8) {
                if (s_overCount == OVER) {
                    late_draw();
                    bent = bent > 1 ? 0 : bent; /* its fog is gone: that of all does for once */
                }
                s_over[s_overCount++] = (Over){ .at = at, .triangles = part, .wind = s_windAt, .fog = bent, .state = n, .side = side == CLOCKWISE };
                continue;
            }
            late_add(n, way, (Late){ .at = at, .triangles = part, .next = s_windAt << 12 });
        }
    }
    if (blended & 8 && s_lateCount | s_overCount) { /* over what is behind them */
        late_draw();
    }
    return o - from;
}

static const Plane *s_size;
static const float *s_length;

/* another wind, or another view with it: how large the vegetation is then */
static __attribute__((noinline)) void node_wind(float weight)
{
    s_size = s_map.edgeSize, s_length = s_map.length;
    if (!(weight >= 0 && weight <= 1)) { /* wind: beyond the two places, by which all is larger */
        static struct { Plane size[5]; float length[8]; } large __attribute__((aligned(16)));
        const float more = 1 + 2 * (weight > 1 ? weight - 1 : -weight);
        int i;

        for (i = 0; i < 5; i++) {
            const Plane *e = &s_map.edgeSize[i];

            large.size[i] = (Plane){ e->x * more, e->y * more, e->z * more, 0 };
        }
        for (i = 0; i < 6; i++) {
            large.length[i] = s_map.length[i] * more;
        }
        s_size = large.size, s_length = large.length;
    }
    s_wind = weight;
    for (s_windAt = 0; s_windAt < s_windCount && s_winds[s_windAt] != weight; s_windAt++) {
    }
    if (s_windAt == s_windCount) {
        if (s_windCount == 16) {
            if (s_lateCount | s_overCount) {
                late_draw();
            }
            s_windCount = s_windAt = 0;
        }
        s_winds[s_windCount++] = weight;
    }
}

/* for a packet after anything else than another packet of the map */
static __attribute__((noinline)) void node_begin(const uint32_t *p)
{
    const float weight = vec(5)->w;
    const uint32_t *offset = (const uint32_t *)&gs[R_XYOFFSET];

    if (vu1_waits && (s_lateChanges != (vu1_mem[5][1] != 0) || (s_lateChanges && (memcmp(s_lateTinted, vec(6), 16) || memcmp(s_lateTinted + 4, vec(7), 16))) ||
                      memcmp(&s_lateFog, vec(3), sizeof s_lateFog))) {
        vu1_late();
    }
    late_tint();
    map_matrices();
    if (vu1_waits && (s_map.moved || offset[0] != s_map.offset[0] || offset[1] != s_map.offset[1])) {
        vu1_late(); /* s_map still has the last view */
    }
    gfx_run_header(p + 12, 2);
    ge_flush();
    matrices_changed();
    s_wind = weight + 1; /* any other */
    s_lateFog = *vec(3);
    vu1_changed = 0;
}

/* p: a packet of the map, see s_nodes. Returns 0 if it has to go the old way */
#ifdef EDGE_CHECK
int edge_rejected;

/* the triangles of the items that are not in the ranges */
static void edge_items(const Item *from, const Item *end, const Seen *seen, int count, const Range *ranges, int side)
{
    const ScePspFMatrix4 *m = &s_map.view;
    const float share = vec(5)->w;
    int i, k, c;

    for (; from < end && EDGE_NOW; from++) {
        const float *p, *q;
        int stride = 0;

        for (k = 0; k < count && seen[k].item != from; k++) {
        }
        for (i = 0; i < COUNT(from); i += 3) {
            const Range *r = ranges;
            float v[3][3];

            if (i % CLUSTER == 0) {
                stride = places(from, i, COUNT(from) - i < CLUSTER ? COUNT(from) - i : CLUSTER, &p, &q);
            }

            if (k < count) {
                for (; r->count && !(r->seen == k && i >= r->first && i < r->first + r->count); r++) {
                }
                if (r->count) {
                    continue;
                }
            }
            for (c = 0; c < 3; c++) {
                const float *a = p + (i % CLUSTER + c) * stride, *b = q ? q + (i % CLUSTER + c) * stride : a;
                const float x = a[0] + (b[0] - a[0]) * share, y = a[1] + (b[1] - a[1]) * share, z = a[2] + (b[2] - a[2]) * share;

                v[c][0] = m->x.x * x + m->y.x * y + m->z.x * z + m->w.x;
                v[c][1] = m->x.y * x + m->y.y * y + m->z.y * z + m->w.y;
                v[c][2] = m->x.z * x + m->y.z * y + m->z.z * z + m->w.z;
            }
            edge_missing(edge_rejected ? edge_rejected : k < count ? 4 : 3, (const float (*)[3])v, s_near, side, from->what);
        }
    }
}
#endif

int vu1_node(uint32_t *p, int quadwords)
{
    static Seen seen[AT_ONCE];
    static Range ranges[AT_ONCE * (TOGETHER / CLUSTER + 1) + 1];
    static int other;
    const uint32_t number = p[9] - 1;
    const Node *node;
    const Item *item, *end;
    int started = 0, side;

    if (s_program != 2 || gfx_skip) {
        return 0;
    }
    s_entry = 0;
    node = number < (uint32_t)s_nodeCount && s_nodes[number].packet == p ? &s_nodes[number] : make_node(p, quadwords * 4);
    if (!node) {
        return 0;
    }
    if (node->other | other) {
        other = node->other;
        vu1_late();
    }
    side = node->oneSided ? CLOCKWISE : BOTH;
    if (vu1_changed) {
        node_begin(p);
    }
    s_tint = 0;
    if (vec(5)->w != s_wind) {
        node_wind(vec(5)->w);
    }
#ifdef EDGE_CHECK
    if (edge_rejected) {
        edge_items(&s_items[node->first], &s_items[node->first] + node->count, 0, 0, 0, side);
        return 1;
    }
#endif
    s_tint = s_lateTint;
    for (item = &s_items[node->first], end = item + node->count; item < end; item += AT_ONCE) {
        int count = items_seen(item, end - item > AT_ONCE ? item + AT_ONCE : end, node->morphs ? s_size : s_map.edgeSize, seen);

        count = count ? clusters_seen(seen, count, node->morphs ? s_length : s_map.length, ranges) : 0;
#ifdef EDGE_CHECK
        {
            const int found = items_seen(item, end - item > AT_ONCE ? item + AT_ONCE : end, node->morphs ? s_size : s_map.edgeSize, seen);

            ranges[count] = (Range){ 0, 0, 0, 0 };
            edge_items(item, end - item > AT_ONCE ? item + AT_ONCE : end, seen, found, ranges, side);
        }
#endif
        if (count) {
            count = wait_for_others(seen, ranges, count, side);
        }
        if (!count) {
            continue;
        }
        ge_reserve(0);
        if (!started) {
            started = 1;
            node_state(side);
            if (!ge_map_stays()) {
                s_state = 0;
            }
        }
        draw_items(node, seen, ranges, ranges + count, side, vec(5)->w);
        ge_drawn();
    }
    s_tint = 0;
    if (node->loads) {
        for (item = &s_items[node->first]; item < end; item++) {
            write_state(&s_states[STATE_OF(item)]);
        }
    } else {
        s_lateGiven = node->last;
    }
    vu1_waits = 1;
    return 1;
}

#include "gfx_lod.h"

static __attribute__((noinline)) void map_batch(void)
{
    const uint32_t *head = vu1_mem[vu1_top & 1023];
    int triangles = head[0] & 0xFFFF, n = triangles * 3, morph = vu1_mem[(vu1_top + 1) & 1023][0] & 0xFFFF;
    int colors = vu1_top + (head[1] & 0xFFFF), uvs = colors + n, positions = uvs + n, more = positions + n, i, prim;
    const Vec *scroll = vec(5);
    const int moveU = morph == 5 ? (int)(scroll->w * 16) : 0, moveV = morph == 5 ? (int)(scroll->z * 16) : 0;
    MapVertex *v = s_mapVertices;
    Box around;

    if (triangles == 0 || n > 3 * 128) {
        gfx_note("triangles of a map batch", triangles);
        return;
    }
    gfx_run_header(vu1_mem[(vu1_top + 2) & 1023], 5);
    if (gfx_skip) {
        return;
    }
    prim = vu1_mem[(vu1_top + 8) & 1023][1] >> 15 & 0x7FF;
    /* S300: weight, C310 and C320: a factor of the colors and what is added, M200: the normals' matrix, M100: the lights' colors, C330 and S301 to
     * S303: the least and the greatest place */
    __asm__ volatile("lv.s S300, 12(%0)\n\tlv.q C310, 0(%1)\n\tlv.q C320, 0(%2)\n\tulv.q C200, 0(%3)\n\tulv.q C210, 16(%3)\n\tulv.q C220, 32(%3)\n\t"
                     "lv.q C100, 0(%4)\n\tlv.q C110, 16(%4)\n\tlv.q C120, 32(%4)\n\tlv.q C130, 48(%4)\n\tvcst.s S330, VFPU_HUGE\n\tvmov.t C330, C330[x,x,x]\n\tvmov.t C301, C330[-x,-x,-x]"
                     : : "r"(scroll), "r"(vec(6)), "r"(vec(7)), "r"(s_map.normal), "r"(vec(0x1C)) : "memory");
    for (i = 0; i < n; i++, v++) {
        const uint32_t *c = vu1_mem[(colors + i) & 1023], *t = vu1_mem[(uvs + i) & 1023], *q = vu1_mem[(more + i) & 1023];
        int tu, tv;

        __asm__ volatile("lv.q C000, 0(%0)" : : "r"(vec(positions + i)) : "memory");
        if (morph == 1) {
            __asm__ volatile("lv.q C010, 0(%0)\n\tvsub.t C010, C010, C000\n\tvscl.t C010, C010, S300\n\tvadd.t C000, C000, C010" : : "r"(q) : "memory");
        }
        __asm__ volatile("vmin.t C330, C330, C000\n\tvmax.t C301, C301, C000\n\tsv.s S000, 8(%0)\n\tsv.s S001, 12(%0)\n\tsv.s S002, 16(%0)" : : "r"(v) : "memory");
        if (s_entry == 2) { /* texture coordinates from the normal */
            __asm__ volatile("lv.q C010, 0(%2)\n\tvtfm3.t C020, E200, C010\n\tvadd.t C020, C020, C020[1,1,1]\n\tvf2iz.t C020, C020, 11\n\tmfv %0, S020\n\tmfv %1, S022"
                             : "=r"(tu), "=r"(tv) : "r"(t) : "memory");
        } else if (morph == 3) {
            __asm__ volatile("lv.q C010, 0(%2)\n\tlv.q C020, 0(%3)\n\tvi2f.p C010, C010, 0\n\tvi2f.p C020, C020, 0\n\tvsub.p C020, C020, C010\n\tvscl.p C020, C020, S300\n\t"
                             "vf2iz.p C020, C020, 0\n\tmfv %0, S020\n\tmfv %1, S021" : "=r"(tu), "=r"(tv) : "r"(t), "r"(q) : "memory");
            tu += (int)t[0], tv += (int)t[1];
        } else {
            tu = (int)t[0] + moveU, tv = (int)t[1] + moveV;
        }
        v->u = (int16_t)tu, v->v = (int16_t)tv;
        __asm__ volatile("lv.q C010, 0(%0)\n\tvi2f.q C010, C010, 0" : : "r"(c) : "memory");
        if (s_entry == 4) {
            __asm__ volatile("lv.q C020, 0(%0)\n\tvtfm3.t C030, E200, C020\n\tvmax.t C030, C030, C030[0,0,0]\n\tvone.s S033\n\tvtfm4.q C020, E100, C030\n\tvmul.q C010, C010, C020"
                             : : "r"(q) : "memory");
        } else if (morph == 4) {
            __asm__ volatile("lv.q C020, 0(%0)\n\tvi2f.q C020, C020, 0\n\tvsub.q C020, C020, C010\n\tvscl.q C020, C020, S300\n\tvadd.q C010, C010, C020" : : "r"(q) : "memory");
        }
        if (vu1_mem[5][1] && s_entry != 2) {
            __asm__ volatile("vfim.s S020, 255\n\tvmin.q C010, C010, C020[x,x,x,x]\n\tvmax.q C010, C010, C010[0,0,0,0]\n\tvf2iz.q C010, C010, 0\n\tvi2f.q C010, C010, 0\n\t"
                             "vmul.q C010, C010, C310\n\tvadd.q C010, C010, C320");
        }
        /* alpha is twice as large for the GE: 0x80 and more is 0xFF */
        __asm__ volatile("vf2iz.q C010, C010, 0\n\tvi2f.q C010, C010, 0\n\tvadd.s S013, S013, S013\n\tvf2iz.q C010, C010, 23\n\tvi2uc.q S010, C010\n\tsv.s S010, 4(%0)" : : "r"(v) : "memory");
    }
    __asm__ volatile("vfim.s S000, 0.5\n\tvadd.t C010, C330, C301\n\tvsub.t C020, C301, C330\n\tvscl.t C010, C010, S000\n\tvscl.t C020, C020, S000\n\t"
                     "sv.s S010, 0(%0)\n\tsv.s S011, 4(%0)\n\tsv.s S012, 8(%0)\n\tsv.s S020, 12(%0)\n\tsv.s S021, 16(%0)\n\tsv.s S022, 20(%0)" : : "r"(&around) : "memory");
    matrices_changed();
#ifdef GFX_TRACE
    {
        const MapVertex *t = s_mapVertices;
        const ScePspFMatrix4 *m = &s_map.view;
        int ctx = prim >> 9 & 1;
        float w = m->x.z * t->x + m->y.z * t->y + m->z.z * t->z + m->w.z;

        TRACE("  map %d entry %d morph %d prim %x tex0 %llx test %llx alpha %llx: %.1f %.1f %.1f -> %.1f %.1f w %.1f uv %d %d c %08x cull %x depth %.1f %.1f\n", triangles, s_entry,
              morph, prim, (unsigned long long)gs[R_TEX0 + ctx], (unsigned long long)gs[R_TEST + ctx], (unsigned long long)gs[R_ALPHA + ctx], t->x, t->y, t->z,
              (m->x.x * t->x + m->y.x * t->y + m->z.x * t->z + m->w.x) / w, (m->x.y * t->x + m->y.y * t->y + m->z.y * t->z + m->w.y) / w, w, t->u, t->v, (unsigned)t->c,
              (unsigned)vu1_mem[4][0], vu1_depth[0], vu1_depth[1]);
    }
#endif
    if (!outside(&around, s_now.depth) && map_begin(&around, prim, s_mapVertices[0].c)) {
        draw_map(memcpy(ge_vertices(n * sizeof *v), s_mapVertices, n * sizeof *v), n, prim);
    }
}

/* ---------------------------------------------------------------- program control */

void vu1_program(int at, const uint32_t *code, int instructions)
{
    (void)instructions;
    if (at == 0) { /* the first instruction: LQ = figures, B = maps */
        s_program = code[0] >> 25 == 0 ? 1 : code[0] >> 25 == 0x20 ? 2 : 0;
        if (!s_program) {
            host_log("unknown VU1 program: %08x %08x\n", (unsigned)code[0], (unsigned)code[1]);
        }
    }
}

void vu1_call(int address)
{
    if (s_program == 2) {
        s_entry = address;
        if (address <= 4) {
            map_matrices();
        } else if (address == 14) {
            gfx_run_header(vu1_mem[vu1_top & 1023], 1024);
        }
    } else {
        gfx_note("entry without a VU1 program", address);
    }
}

void vu1_continue(void)
{
    if (s_program == 2) {
        if (s_entry <= 4) {
            map_batch();
        } else if (s_entry == 14) {
            gfx_run_header(vu1_mem[vu1_top & 1023], 1024);
        }
    } else {
        gfx_note("batch without a VU1 program", s_entry);
    }
}
