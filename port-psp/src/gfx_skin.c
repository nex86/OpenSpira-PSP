/* Figures that the GE moves itself. The PS2's CPU skins the vertices of each figure anew for each picture (Apply_Envelope in ch_1074A8.c): each bone's
 * file has the places of its vertices as seen from the bone. In the pose of the file's own bones these are the places in the model's table, so one place
 * for each vertex is enough, and the GE can do the rest with its bone matrices: up to 8 for a draw, and each costs time for every corner. A model
 * therefore becomes batches of strips that get along with few bones; for a picture the CPU only makes the matrices.
 * Not for figures whose vertices something else reads or changes (port_skin in game/src/game/chr/port_figure.c); cloth is simulated by the CPU: its
 * loose vertices get their places in each picture. */
#include "gfx_int.h"
#include "gfx_skin.h"
#include "plan.h"
#include <malloc.h>
#include <math.h>
#include <string.h>

/* The start of a character's file (ChrHdr in include/ffx/types_chr.h). An envelope: what a bone moves in a model */
typedef struct { uint16_t bone, model, base, wide; const uint16_t *records; } Envelope;
typedef struct { uint16_t parent; int16_t turn[3], place[3], scale[3]; } RestBone; /* 1/100 degree; 4096 is 1 */
typedef struct { uint32_t w0; uint16_t version, models, envelopes, bones; uint32_t wC, model; const Envelope *envelope; uint32_t materials; const RestBone *rest; } SourceFile;
typedef struct { int16_t fixed, h2; float f4; const uint16_t *vertex; uint32_t wC[4]; int16_t all, h1E; uint32_t w20; } ClothGroup;
typedef struct { SourceModel model; uint16_t groups, h1A; const ClothGroup *group; } ClothModel;
_Static_assert(sizeof(RestBone) == 20 && sizeof(Envelope) == 12 && sizeof(ClothGroup) == 0x24 && sizeof(SourceModel) == 0x18, "the file's structures");

enum { STILL, LOOSE, BONES = 122, BATCHES = 512, NEVER = 1 << 30 }; /* the first two of the table do not move: vertices without a bone, and those of the cloth */
#define BONE_SIZE 128                       /* of ChrSlot, its matrix is at 64 */
#define SKINS 64
typedef struct { const SourceModel *key; float size; int corners; } Measure;
static Skin *s_skins[SKINS];
static Measure s_measures[256 + 7]; /* a model's place, and the seven behind it */
int skin_bytes;                             /* with model_bytes of gfx_vu1.c up to plan.models */
static struct { const char *key; uint32_t frame; } s_failed[64]; /* there may be memory for them later. frame 0: the GE can not move them */

/* ---------------------------------------------------------------- how a model becomes a skin */

typedef struct { uint8_t n, loose, bone[8]; uint16_t weight[8]; int16_t place[3]; } Influence; /* place: at rest */
typedef struct { uint32_t set[4]; uint16_t at, corners; uint8_t odd, single; int16_t next; } Piece; /* of a strip, or a triangle; odd: starts with the other direction */
typedef struct { uint32_t set[4]; int corners, bones, run; int16_t first, last; } Bunch;

/* The GE's time for a corner by the number of bones, in cycles of the CPU at 333 MHz: measured (tools/bench_draw.py). And that for what each batch and
 * each of its bones need, with the CPU's part */
static const int s_corner[9] = { 0, 14, 44, 63, 83, 103, 123, 144, 164 };
#define COST_BATCH 500
#define COST_BONE 110
#define COST_BATCH_FAR 1000 /* of the simpler forms: there the CPU's part is most of it */
#define COST_BONE_FAR 250
#define COST_COPY 30
#define COST_PIECE 25

static int bits(const uint32_t *set)
{
    int i, n = 0;

    for (i = 0; i < 4; i++) {
        uint32_t v = set[i];

        if (v) {
            v -= v >> 1 & 0x55555555;
            v = (v & 0x33333333) + (v >> 2 & 0x33333333);
            n += ((v + (v >> 4)) & 0x0F0F0F0F) * 0x01010101 >> 24;
        }
    }
    return n;
}

static int s_costBatch, s_costBone, s_costFar; /* far: 1 = the GE's time counts for a quarter, it waits for the CPU then */

static int cost(const uint32_t *set, int bones, int corners)
{
    return bones > 8 ? NEVER : s_costBatch + s_costBone * bones + (corners * (s_corner[bones] + (set[0] >> LOOSE & 1) * COST_COPY) >> s_costFar * 2);
}

static void multiply(float (*out)[4], const float (*a)[4], const float (*b)[4]) /* a * b, the vectors are columns, their w is not used */
{
    int i, k;

    for (i = 0; i < 4; i++) {
        for (k = 0; k < 3; k++) {
            out[i][k] = a[0][k] * b[i][0] + a[1][k] * b[i][1] + a[2][k] * b[i][2] + (i == 3 ? a[3][k] : 0);
        }
        out[i][3] = i == 3;
    }
}

static int invert(float (*out)[4], const float (*m)[4])
{
    float d = 0;
    int i, k;

    for (i = 0; i < 3; i++) {
        const int a = (i + 1) % 3, b = (i + 2) % 3;

        for (k = 0; k < 3; k++) {
            const int c = (k + 1) % 3, e = (k + 2) % 3;

            out[k][i] = m[a][c] * m[b][e] - m[a][e] * m[b][c];
        }
        d += m[i][0] * out[0][i];
    }
    if (!(fabsf(d) > 1e-4f)) {
        return 0;
    }
    for (i = 0; i < 3; i++) {
        for (k = 0; k < 3; k++) {
            out[i][k] /= d;
        }
        out[i][3] = 0;
    }
    for (k = 0; k < 3; k++) {
        out[3][k] = -(out[0][k] * m[3][0] + out[1][k] * m[3][1] + out[2][k] * m[3][2]);
    }
    out[3][3] = 1;
    return 1;
}

/* The bones as the file has them. Those that hide what hangs on them with the size 0 get 1: [0][3] is 1 for these and the ones that hang on them. Returns
 * 0 if the order is not that of the tree. */
static int rest_bones(float (*to)[4][4], const SourceFile *file)
{
    int i, k;

    for (i = 0; i < file->bones; i++) {
        const RestBone *b = &file->rest[i];
        float c[3], s[3], m[4][4], hidden = 0;

        for (k = 0; k < 3; k++) {
            const float angle = b->turn[k] * (3.14159265f / 18000);

            c[k] = cosf(angle), s[k] = sinf(angle);
        }
        m[0][0] = c[2] * c[1], m[0][1] = s[2] * c[1], m[0][2] = -s[1];
        m[1][0] = c[2] * s[1] * s[0] - s[2] * c[0], m[1][1] = s[2] * s[1] * s[0] + c[2] * c[0], m[1][2] = c[1] * s[0];
        m[2][0] = c[2] * s[1] * c[0] + s[2] * s[0], m[2][1] = s[2] * s[1] * c[0] - c[2] * s[0], m[2][2] = c[1] * c[0];
        for (k = 0; k < 3; k++) {
            const int scale = b->scale[k] / 4096; /* a whole number, as in chr.c */

            hidden = scale ? hidden : 1;
            m[k][0] *= scale ? scale : 1, m[k][1] *= scale ? scale : 1, m[k][2] *= scale ? scale : 1;
            m[3][k] = b->place[k];
        }
        if (b->parent == i) {
            memcpy(to[i], m, sizeof m);
        } else if (b->parent < i) {
            multiply(to[i], to[b->parent], m);
            hidden = to[b->parent][0][3] != 0 ? 1 : hidden;
        } else {
            return 0;
        }
        to[i][0][3] = hidden;
    }
    return 1;
}

static void no_box(SkinBone *b)
{
    int i;

    for (i = 0; i < 3; i++) {
        b->lo[i] = 32767, b->hi[i] = -32768;
    }
}

typedef struct { Influence *vertex; SkinBone *bone; int bones, wrong, hidden; float at[4][4], most; int64_t sums[4][7]; const SourceModel *model; } Making;

/* The vertex's place in the model's table. What is a little beyond 16 bits there is on the other side: 32768 is -32768; there: where the bone puts it */
static inline float in_table(const Making *k, unsigned vertex, int i, float there)
{
    const float place = k->model->position[vertex][i];

    return there - place > 32768 ? place + 65536 : place - there > 32768 ? place - 65536 : place;
}

static inline float there_of(const Making *k, const int16_t *r, int i) { return k->at[0][i] * r[0] + k->at[1][i] * r[1] + k->at[2][i] * r[2] + k->at[3][i]; }

/* the current bone moves the vertex: record is its place as seen from the bone, weight 1 is 10000 */
static void influence(Making *k, const uint16_t *record, unsigned vertex, int weight)
{
    const int16_t *r = (const int16_t *)record;
    SkinBone *bone = &k->bone[k->bones - 1];
    Influence *v;
    int i, at;

    if (vertex >= k->model->positions) {
        k->wrong++;
        return;
    }
    if (weight <= 0) {
        return;
    }
    v = &k->vertex[vertex];
    for (i = 0; i < 3; i++) {
        const float there = there_of(k, r, i);

        if (!v->n) {
            v->place[i] = fmaxf(-32768, fminf(32767, k->hidden ? there : in_table(k, vertex, i, there))); /* the table has the hidden ones in one point */
        }
        k->wrong += !(fabsf(there - v->place[i]) < 100);
        bone->lo[i] = v->place[i] < bone->lo[i] ? v->place[i] : bone->lo[i], bone->hi[i] = v->place[i] > bone->hi[i] ? v->place[i] : bone->hi[i];
    }
    for (i = 0, at = v->n; i < v->n; i++) {
        if (v->bone[i] == k->bones - 1) { /* twice */
            v->weight[i] += weight;
            return;
        }
        if (v->n == 8 && (at == 8 || v->weight[i] < v->weight[at])) {
            at = i;
        }
    }
    if (v->n == 8 && v->weight[at] >= weight) {
        return;
    }
    v->n += v->n < 8;
    v->bone[at] = k->bones - 1, v->weight[at] = weight;
}

/* the records of an envelope, described in src/game/main/sg_c.h of the decomp */
static void records(Making *k, const Envelope *e, void (*to)(Making *k, const uint16_t *record, unsigned vertex, int weight))
{
    const uint16_t *r = e->records;
    int add, count;

    for (count = r[0], r += 2; count > 0; count--, r += 4) {
        to(k, r, r[3], 10000);
    }
    for (add = 0; add < 2; add++) {
        if (e->wide) {
            for (count = *r++; count > 0; count--, r += 5) {
                to(k, r, r[3], r[4]);
            }
            continue;
        }
        while (r[0] != 0xFFFF) {
            const int page = r[1] * 256;

            count = r[0], r += 2;
            if (count == 0) {
                break;
            }
            for (; count > 0; count--, r += 4) {
                to(k, r, page + (r[3] >> 8), (r[3] & 0xFF) * 10000 / 255);
            }
        }
        r += 2;
    }
}

/* how far the model's table is from where the bone puts it */
static void measure(Making *k, const uint16_t *record, unsigned vertex, int weight)
{
    const int16_t *r = (const int16_t *)record;
    int i;

    (void)weight;
    for (i = 0; i < 3 && vertex < k->model->positions; i++) {
        const float there = there_of(k, r, i);

        k->most = fmaxf(k->most, fabsf(there - in_table(k, vertex, i, there)));
    }
}

/* sums for the matrix that is right for all: whole numbers, the PSP has no double */
static void add_up(Making *k, const uint16_t *record, unsigned vertex, int weight)
{
    const int16_t *r = (const int16_t *)record;
    const int v[4] = { r[0], r[1], r[2], 1 };
    int i, j;

    (void)weight;
    for (i = 0; i < 4 && vertex < k->model->positions; i++) {
        for (j = i; j < 4; j++) {
            k->sums[i][j] += v[i] * v[j];
        }
        for (j = 0; j < 3; j++) {
            k->sums[i][4 + j] += v[i] * (int)in_table(k, vertex, j, there_of(k, r, j));
        }
    }
}

/* Some files have a bone in another place than where it was when the model was made: the vertices show where. What they leave open is as in the file. */
static void fit(Making *k, const Envelope *e)
{
    double s[4][7], most;
    int i, j, l;

    memset(k->sums, 0, sizeof k->sums);
    records(k, e, add_up);
    if (k->sums[3][3] == 0) {
        return;
    }
    for (i = 0; i < 4; i++) {
        for (j = 0; j < 7; j++) {
            s[i][j] = j < i ? k->sums[j][i] : k->sums[i][j];
        }
    }
    for (i = 0, most = 1; i < 3; i++) { /* from their middle */
        for (j = i; j < 3; j++) {
            s[i][j] -= s[i][3] * s[j][3] / s[3][3], s[j][i] = s[i][j];
        }
        for (j = 4; j < 7; j++) {
            s[i][j] -= s[i][3] * s[3][j] / s[3][3];
        }
        most += s[i][i];
    }
    for (i = 0; i < 3; i++) {
        s[i][i] += most * 1e-5;
        for (j = 0; j < 3; j++) {
            s[i][4 + j] += most * 1e-5 * k->at[i][j];
        }
    }
    for (i = 0; i < 3; i++) { /* positive definite: no search for the largest */
        for (j = 0; j < 3; j++) {
            const double times = s[j][i] / s[i][i];

            for (l = i; l < 7 && j != i; l++) {
                s[j][l] -= l == 3 ? 0 : s[i][l] * times;
            }
        }
    }
    for (j = 0; j < 3; j++) {
        double place = s[3][4 + j];

        for (i = 0; i < 3; i++) {
            k->at[i][j] = s[i][4 + j] / s[i][i];
            place -= s[i][3] * k->at[i][j];
        }
        k->at[3][j] = place / s[3][3];
    }
}

static int influences(Making *k, const SourceFile *file, int model, float (*rest)[4][4])
{
    SkinBone *bone;
    int i, l;

    for (i = 0; i < file->envelopes; i++) {
        const Envelope *e = &file->envelope[i];
        float back[4][4];

        if (e->model != model) {
            continue;
        }
        if (k->bones == BONES || e->bone >= file->bones || e->base >= file->bones || !invert(back, rest[e->base])) {
            return 0;
        }
        multiply(k->at, back, rest[e->bone]);
        k->hidden = rest[e->bone][0][3] != 0;
        if (!k->hidden) {
            k->most = 0;
            records(k, e, measure);
            if (k->most > 16) {
                fit(k, e);
            }
        }
        if (!invert(back, k->at)) {
            return 0;
        }
        bone = &k->bone[k->bones++];
        for (l = 0; l < 4; l++) {
            memcpy(bone->back[l], back[l], sizeof bone->back[l]);
        }
        bone->number[0] = e->bone, bone->number[1] = e->base;
        no_box(bone);
        records(k, e, influence);
        if (k->wrong) {
            return 0;
        }
    }
    return 1;
}

/* the weights in 1/128, together 1, in the order of the bones: the same vertex in two batches comes to the same place then */
static void round_weights(Influence *v)
{
    int i, k, sum = 0, left = 128, n;

    for (i = 1; i < v->n; i++) {
        for (k = i; k > 0 && v->bone[k - 1] > v->bone[k]; k--) {
            const int bone = v->bone[k], weight = v->weight[k];

            v->bone[k] = v->bone[k - 1], v->weight[k] = v->weight[k - 1], v->bone[k - 1] = bone, v->weight[k - 1] = weight;
        }
    }
    for (i = 0; i < v->n; i++) {
        sum += v->weight[i];
    }
    for (i = n = 0; i < v->n; i++) {
        const int parts = sum ? v->weight[i] * 128 / sum : 0;

        left -= parts;
        if (parts) {
            v->bone[n] = v->bone[i], v->weight[n++] = parts;
        }
    }
    for (i = k = 0; i < n; i++) {
        k = v->weight[i] > v->weight[k] ? i : k;
    }
    if (n) {
        v->weight[k] += left;
    } else {
        n = 1, v->bone[0] = STILL, v->weight[0] = 128;
    }
    v->n = n;
}

static inline int with(uint32_t *set, const Influence *v, int n) /* the set with the vertex's bones; returns their number */
{
    int i;

    for (i = 0; i < v->n; i++) {
        const uint32_t bit = 1u << (v->bone[i] & 31);
        uint32_t *w = &set[v->bone[i] >> 5];

        n += !(*w & bit);
        *w |= bit;
    }
    return n;
}

/* a triangle with more than 8 bones: the smallest weights go */
static void at_most_8(Influence *vertex, const SourceVertex *c)
{
    for (;;) {
        uint32_t set[4] = { 0 };
        Influence *least = 0;
        int i, k, at = 0, n = 0;

        for (i = 0; i < 3; i++) {
            Influence *v = &vertex[c[i].position];

            n = with(set, v, n);
            for (k = 0; k < v->n && v->n > 1; k++) {
                if (!least || v->weight[k] < least->weight[at]) {
                    least = v, at = k;
                }
            }
        }
        if (n <= 8 || !least) {
            return;
        }
        least->n--;
        for (; at < least->n; at++) {
            least->bone[at] = least->bone[at + 1], least->weight[at] = least->weight[at + 1];
        }
        round_weights(least);
    }
}

/* cuts a strip where that saves time; odd: 1 = it is the rest of one, from a triangle with the other direction on; returns the pieces */
static int cut_strip(Piece *to, const Influence *vertex, const SourceVertex *c, int at, int corners, int odd)
{
    static int best[256], end[256];
    int t, e, pieces = 0;

    if (corners < 3) {
        return 0;
    }
    best[corners - 2] = 0;
    for (t = corners - 3; t >= 0; t--) {
        uint32_t set[4] = { 0 };
        int n = with(set, &vertex[c[t + 1].position], with(set, &vertex[c[t].position], 0));

        best[t] = NEVER;
        for (e = t; e < corners - 2; e++) {
            int all;

            n = with(set, &vertex[c[e + 2].position], n);
            if (n > 8) {
                break;
            }
            all = (e - t + 3 + ((t + odd) & 1)) * s_corner[n] + COST_PIECE + best[e + 1];
            if (all < best[t]) {
                best[t] = all, end[t] = e;
            }
        }
        if (best[t] == NEVER) {
            return -1;
        }
    }
    for (t = 0; t < corners - 2; t = end[t] + 1) {
        Piece *p = &to[pieces++];
        int k, n = 0;

        *p = (Piece){ .at = at + t, .corners = end[t] - t + 3, .odd = (t + odd) & 1, .next = -1 };
        for (k = 0; k < p->corners; k++) {
            n = with(p->set, &vertex[c[t + k].position], n);
        }
    }
    return pieces;
}

/* puts the pieces with the same bones together, and then more of them as long as that saves time; returns the bunches */
static int bunches(Bunch *to, int room, Piece *piece, int first, int end, int run)
{
    int n = 0, i, k;

    for (i = first; i < end; i++) {
        Piece *p = &piece[i];

        for (k = 0; k < n && memcmp(to[k].set, p->set, sizeof p->set); k++) {
        }
        if (k == n) {
            if (n == room) {
                return -1;
            }
            to[n] = (Bunch){ .bones = bits(p->set), .run = run, .first = -1 };
            memcpy(to[n++].set, p->set, sizeof p->set);
        }
        to[k].corners += p->corners + p->odd;
        if (to[k].first < 0) {
            to[k].first = i;
        } else {
            piece[to[k].last].next = i;
        }
        to[k].last = i;
    }
    for (;;) {
        int least = -1, partner = -1, saves = 0, bones = 0;
        uint32_t set[4];

        for (i = 0; i < n; i++) { /* the smallest that was not looked at yet */
            if (to[i].run >= 0 && (least < 0 || to[i].corners < to[least].corners)) {
                least = i;
            }
        }
        if (least < 0) {
            break;
        }
        for (i = 0; i < n; i++) {
            int own, together;

            if (i == least) {
                continue;
            }
            for (k = 0; k < 4; k++) {
                set[k] = to[i].set[k] | to[least].set[k];
            }
            bones = bits(set);
            if (bones > 8) {
                continue;
            }
            own = cost(to[i].set, to[i].bones, to[i].corners) + cost(to[least].set, to[least].bones, to[least].corners);
            together = cost(set, bones, to[i].corners + to[least].corners);
            if (own - together > saves) {
                saves = own - together, partner = i;
            }
        }
        if (partner < 0) {
            to[least].run = ~to[least].run; /* it stays */
            continue;
        }
        for (k = 0; k < 4; k++) {
            to[partner].set[k] |= to[least].set[k];
        }
        to[partner].bones = bits(to[partner].set), to[partner].corners += to[least].corners;
        to[partner].run = run;
        piece[to[partner].last].next = to[least].first, to[partner].last = to[least].last;
        to[least] = to[--n];
    }
    for (i = 0; i < n; i++) {
        to[i].run = run;
    }
    return n;
}

static int vertex_size(int bones) { return (bones > 1 ? (bones + 1) & ~1 : 0) + 14; }

/* one corner; returns whether its place changes */
static int put_corner(uint8_t *o, int bones, const uint8_t *slot, const SourceModel *m, const SourceVertex *c, const Influence *v)
{
    const int16_t *n = m->normal[c->normal];
    const float size = 127 / sqrtf(fmaxf((float)n[0] * n[0] + (float)n[1] * n[1] + (float)n[2] * n[2], 1e-30f));
    int i;

    if (bones > 1) {
        memset(o, 0, (bones + 1) & ~1);
        for (i = 0; i < v->n; i++) {
            o[slot[v->bone[i]]] = v->weight[i];
        }
        o += (bones + 1) & ~1;
    }
    ((int16_t *)o)[0] = c->u, ((int16_t *)o)[1] = c->v;
    for (i = 0; i < 3; i++) {
        ((int8_t *)o)[4 + i] = (int)floorf(n[i] * size + 0.5f);
        ((int16_t *)o)[4 + i] = v->place[i];
    }
    o[7] = 0;
    return v->loose;
}

/* until all of them have at most so many bytes: those go that were not used for the longest time, but none that the GE may still read */
static void drop_skins(int most)
{
    for (;;) {
        Skin **oldest = 0, **p, *s;
        uint32_t age = 1;
        int i;

        for (i = 0; i < SKINS; i++) {
            for (p = &s_skins[i]; *p; p = &(*p)->next) {
                uint32_t its = ge_frame - (*p)->used;

                its = its > 1 && !(*p)->key ? ~0u : its;
                if (its > age) {
                    oldest = p, age = its;
                }
            }
        }
        if (!oldest || (skin_bytes <= most && age != ~0u)) {
            return;
        }
        s = *oldest;
        *oldest = s->next;
        skin_bytes -= s->bytes;
        free(s);
    }
}

void skin_forget(const void *from, const void *to)
{
    Skin *s;
    int i;

    for (i = 0; i < SKINS; i++) {
        for (s = s_skins[i]; s; s = s->next) {
            if ((const void *)s->key >= from && (const void *)s->key < to) {
                s->key = 0;
            }
        }
    }
    memset(s_failed, 0, sizeof s_failed);
    memset(s_measures, 0, sizeof s_measures);
}

/* the parts of the memory that lives until the end of make_skin */
typedef struct { SourceVertex *corner; Influence *vertex; const uint16_t *same; Piece *piece; Bunch *bunch; FigureRun *run; Making make; int corners, runs, bunches; } Work;

static int flat(const SourceVertex *c) { return c[0].position == c[1].position || c[1].position == c[2].position || c[0].position == c[2].position; }

/* corners, pieces and bunches of all parts; returns 0 if that is not possible */
static int cut_parts(Work *w, const SourceModel *m)
{
    int i, k, pieces = 0, start = 0;
    Block b;

    for (i = 0; i < m->parts; i++) {
        const SourcePart *p = &m->part[i];
        FigureRun *r = &w->run[w->runs - 1];

        if (i == 0 || ((p->flags ^ r->flags) & ~1) || p->material != r->material || p->texture != r->texture) {
            if (i) {
                k = bunches(w->bunch + w->bunches, BATCHES - w->bunches, w->piece, start, pieces, w->runs - 1);
                if (k < 0) {
                    return 0;
                }
                w->bunches += k, r->hi = w->bunches, start = pieces;
            }
            w->run[w->runs++] = (FigureRun){ p->flags, p->material, p->texture, 0, w->bunches, w->bunches, 0 };
        }
        for (b = blocks(p); next_block(&b); ) {
            SourceVertex *c = &w->corner[w->corners];
            int at = 0, strip;

            for (k = 0; k < b.count; k++) {
                c[k] = (SourceVertex){ number(b.vertex + k, 0), number(b.vertex + k, 1), b.vertex[k].u, b.vertex[k].v };
                if (c[k].position >= m->positions || c[k].normal >= m->normals) {
                    return 0;
                }
                c[k].position = w->same ? w->same[c[k].position] : c[k].position;
                run_reaches(&w->run[w->runs - 1], c[k].u, c[k].v);
            }
            if (!b.strips) {
                for (k = 0; k + 2 < b.count; k += 3) { /* these turn the other way than the strips */
                    Piece *piece = &w->piece[pieces++];
                    SourceVertex other = c[k + 1];

                    if (w->same && flat(c + k)) {
                        pieces--;
                        continue;
                    }
                    c[k + 1] = c[k + 2], c[k + 2] = other;
                    at_most_8(w->vertex, c + k);
                    *piece = (Piece){ .at = w->corners + k, .corners = 3, .single = 1, .next = -1 };
                    with(piece->set, &w->vertex[c[k].position], 0), with(piece->set, &w->vertex[c[k + 1].position], 0), with(piece->set, &w->vertex[c[k + 2].position], 0);
                }
            } else {
                for (strip = 0; strip < b.lengths; at += b.length[strip++]) {
                    for (k = 0; k + 2 < b.length[strip]; k++) {
                        at_most_8(w->vertex, c + at + k);
                    }
                }
                for (strip = at = 0; strip < b.lengths; at += b.length[strip++]) {
                    int from = 0, end = b.length[strip];

                    while (from + 2 < end) { /* the parts between triangles that are only lines */
                        int to = from;

                        while (to + 2 < end && !(w->same && flat(c + at + to))) {
                            to++;
                        }
                        k = to > from ? cut_strip(w->piece + pieces, w->vertex, c + at + from, w->corners + at + from, to - from + 2, from & 1) : 0;
                        if (k < 0) {
                            return 0;
                        }
                        pieces += k, from = to + 1;
                    }
                }
            }
            w->corners += b.count;
        }
    }
    if (w->runs) {
        k = bunches(w->bunch + w->bunches, BATCHES - w->bunches, w->piece, start, pieces, w->runs - 1);
        if (k < 0) {
            return 0;
        }
        w->bunches += k, w->run[w->runs - 1].hi = w->bunches;
    }
    return 1;
}

static Measure *measure_of(const SourceModel *m)
{
    static float from[3], to[3];
    Measure *const first = &s_measures[((uint32_t)m >> 3 ^ (uint32_t)m >> 11) & 255], *s = first;
    int i, k;
    Block b;

    for (; s < first + 8 && s->key; s++) {
        if (s->key == m) {
            return s;
        }
    }
    s = s < first + 8 ? s : first;
    *s = (Measure){ .key = m };
    for (k = 0; k < 3; k++) {
        from[k] = 1e30f, to[k] = -1e30f;
    }
    for (i = 0; i < m->positions; i++) {
        for (k = 0; k < 3; k++) {
            from[k] = fminf(from[k], m->position[i][k]), to[k] = fmaxf(to[k], m->position[i][k]);
        }
    }
    for (k = 0; k < 3 && m->positions; k++) {
        s->size = fmaxf(s->size, to[k] - from[k]);
    }
    for (i = 0; i < m->parts; i++) {
        for (b = blocks(&m->part[i]); next_block(&b); ) {
            s->corners += b.count;
        }
    }
    return s;
}

/* its longest side, in the figure's own units */
float gfx_figure_size(const void *figure) { return measure_of(((const Figure *)figure)->model)->size; }

/* which form is enough for a figure that is so many of the PSP's pixels large? 0 = the model as it is, 1, 2: see simpler(); was: the last one, so that it
 * does not go to and fro */
int gfx_figure_form(const void *figure, float pixels, int was)
{
    static const float s_from[4][2] = { { 0, 0 }, { 24, 10 }, { 40, 16 }, { 64, 26 } };
    const float *from = s_from[gfx_lod[LOD_FIGURES]];

    if (pixels >= from[0] * (was ? 1.08f : 1) || measure_of(((const Figure *)figure)->model)->corners < 90) {
        return 0;
    }
    return pixels < from[1] * (was == 2 ? 1.08f : 1) ? 2 : 1;
}

/* The forms for far away: the vertices in a cube of a grid become the first one of them, each hangs on one bone only, and a bone with little on it gives that to
 * the one that it hangs on itself. A figure of 30 bones and 700 corners then needs 5 batches instead of 25. same: for each vertex the one that is there
 * instead; room for two numbers for each and 512 more. Cloth that the game moves keeps all of its vertices */
static void simpler(Making *k, const SourceFile *file, uint16_t *same, int form)
{
    const int count = k->model->positions;
    const float grid = fmaxf(measure_of(k->model)->size / (form == 1 ? 24 : 13), 1), little = measure_of(k->model)->size * (form == 1 ? 0.15f : 0.27f);
    uint16_t *next = same + count, *head = next + count;
    uint8_t to[BONES], now[BONES];
    int i, b, c, n;

    memset(head, 0xFF, 512 * 2);
    for (i = 0; i < k->bones; i++) {
        no_box(&k->bone[i]), to[i] = i;
    }
    for (i = 0; i < count; i++) {
        Influence *v = &k->vertex[i];
        const int x = (int)floorf(v->place[0] / grid), y = (int)floorf(v->place[1] / grid), z = (int)floorf(v->place[2] / grid);
        uint16_t *first = &head[((unsigned)x * 73856093u ^ (unsigned)y * 19349663u ^ (unsigned)z * 83492791u) * 0x9E3779B1u >> 23];
        SkinBone *bone;
        unsigned at;

        if (v->loose) {
            same[i] = i;
            continue;
        }
        for (at = *first; at != 0xFFFF; at = next[at]) {
            const int16_t *p = k->vertex[at].place;

            if ((int)floorf(p[0] / grid) == x && (int)floorf(p[1] / grid) == y && (int)floorf(p[2] / grid) == z) {
                break;
            }
        }
        same[i] = at;
        if (at != 0xFFFF) {
            continue;
        }
        same[i] = i, next[i] = *first, *first = i;
        for (c = b = 0; c < v->n; c++) {
            b = v->weight[c] > v->weight[b] ? c : b;
        }
        v->bone[0] = v->bone[b], v->weight[0] = 128, v->n = 1;
        bone = &k->bone[v->bone[0]];
        for (c = 0; c < 3; c++) {
            bone->lo[c] = v->place[c] < bone->lo[c] ? v->place[c] : bone->lo[c], bone->hi[c] = v->place[c] > bone->hi[c] ? v->place[c] : bone->hi[c];
        }
    }
    for (n = file->bones - 1; n > 0; n--) { /* those that hang on others come behind them */
        for (i = 2; i < k->bones; i++) {
            SkinBone *bone = &k->bone[i], *other = 0;

            if (bone->number[0] != n || bone->lo[0] > bone->hi[0]
                || fmaxf(bone->hi[0] - bone->lo[0], fmaxf(bone->hi[1] - bone->lo[1], bone->hi[2] - bone->lo[2])) >= little) {
                continue;
            }
            for (b = n; !other && file->rest[b].parent < b; ) {
                b = file->rest[b].parent;
                for (c = 2; c < k->bones; c++) {
                    if (k->bone[c].number[0] == b && k->bone[c].number[1] == bone->number[1] && k->bone[c].lo[0] <= k->bone[c].hi[0]) {
                        other = &k->bone[c], to[i] = c;
                        break;
                    }
                }
            }
            for (c = 0; other && c < 3; c++) {
                other->lo[c] = bone->lo[c] < other->lo[c] ? bone->lo[c] : other->lo[c], other->hi[c] = bone->hi[c] > other->hi[c] ? bone->hi[c] : other->hi[c];
            }
            if (other) {
                no_box(bone);
            }
        }
    }
    for (i = n = 2; i < k->bones; i++) { /* without the empty ones */
        if (k->bone[i].lo[0] <= k->bone[i].hi[0]) {
            now[i] = n, k->bone[n++] = k->bone[i];
        }
    }
    for (i = 0; i < count; i++) {
        Influence *v = &k->vertex[i];

        if (same[i] == i && v->bone[0] >= 2) {
            for (b = v->bone[0]; to[b] != b; b = to[b]) {
            }
            v->bone[0] = now[b];
        }
    }
    for (i = 0; i < count; i++) { /* the others are not drawn, but cloth may hang on them */
        Influence *v = &k->vertex[i], *first = &k->vertex[same[i]];

        if (first != v) {
            v->n = 1, v->bone[0] = first->bone[0], v->weight[0] = 128;
        }
    }
    k->bones = n;
}

static int s_noMemory; /* why make_skin has failed */

static Skin *make_skin(const Figure *f, const SourceFile *file, int model, int cloth, int form)
{
    const SourceModel *m = f->model;
    const ClothModel *hung = (const ClothModel *)m;
    int corners = 0, i, k, bytes, loose = 0, hanging = 0, vertices = 0, words = 0, looseCorners = 0;
    float (*rest)[4][4];
    uint8_t *temporary, *o;
    uint32_t *list;
    uint16_t (*change)[2], *looseVertex;
    SkinBatch *batch;
    SkinPlace *hold;
    Work w;
    Skin *s;
    Block b;

    if (cloth && file->version >= 0x831 && file->version < 0x1314) { /* these files' models have no cloth */
        return 0;
    }
    for (i = 0; i < m->parts; i++) {
        for (b = blocks(&m->part[i]); next_block(&b); ) {
            corners += b.count;
        }
    }
    bytes = file->bones * sizeof *rest + BONES * sizeof *w.make.bone + corners * (sizeof *w.corner + sizeof *w.piece) + m->positions * sizeof *w.vertex + BATCHES * sizeof *w.bunch
          + m->parts * sizeof *w.run + (form ? m->positions * 4 + 1024 : 0) + 128;
    if (bytes > 1200 << 10 || bytes > plan.vertices - (64 << 10)) {
        return 0;
    }
    if (bytes + 16 > ge_most()) { /* another picture may have room */
        s_noMemory = 1;
        return 0;
    }
    temporary = ge_vertices(bytes);
    memset(&w, 0, sizeof w);
    rest = (void *)temporary;
    w.make.bone = (SkinBone *)(((uintptr_t)(rest + file->bones) + 63) & ~63), w.bunch = (Bunch *)(w.make.bone + BONES), w.run = (FigureRun *)(w.bunch + BATCHES);
    w.piece = (Piece *)(w.run + m->parts), w.corner = (SourceVertex *)(w.piece + corners), w.vertex = (Influence *)(w.corner + corners);
    memset(w.vertex, 0, m->positions * sizeof *w.vertex);
    w.make.vertex = w.vertex, w.make.model = m, w.make.bones = 2;
    no_box(&w.make.bone[STILL]), no_box(&w.make.bone[LOOSE]);
    s = 0;
    if (!rest_bones(rest, file) || !influences(&w.make, file, model, rest)) {
        gfx_note("a figure that only the CPU can move, model", model);
        goto end;
    }
    if (cloth) {
        for (i = 0; i < hung->groups; i++) {
            const ClothGroup *g = &hung->group[i];

            for (k = g->fixed; k < g->all; k++) {
                Influence *v = &w.vertex[g->vertex[k]];

                if (g->vertex[k] >= m->positions) {
                    goto end;
                }
                loose += !v->loose;
                *v = (Influence){ .n = 1, .loose = 1, .bone = { LOOSE }, .weight = { 128 } };
            }
        }
    }
    if (form && (file->version < 0x831 || file->version >= 0x1314)) { /* cloth that nobody moves: what has no bone hangs on that of the nearest vertex */
        for (i = 0; i < hung->groups; i++) {
            for (k = hung->group[i].fixed; k < hung->group[i].all; k++) {
                const unsigned number = hung->group[i].vertex[k];
                Influence *v = &w.vertex[number < m->positions ? number : 0];
                const int16_t *p = m->position[number < m->positions ? number : 0];
                float nearest = 1e30f;
                int from = -1, n;

                for (n = 0; n < m->positions && !v->n; n++) {
                    const float x = m->position[n][0] - p[0], y = m->position[n][1] - p[1], z = m->position[n][2] - p[2], far = x * x + y * y + z * z;

                    if (w.vertex[n].n && far < nearest) {
                        nearest = far, from = n;
                    }
                }
                if (from >= 0) {
                    *v = w.vertex[from];
                    memcpy(v->place, p, sizeof v->place);
                }
            }
        }
    }
    for (i = 0; i < m->positions; i++) {
        if (!w.vertex[i].loose) {
            if (!w.vertex[i].n) { /* it stays where it is */
                for (k = 0; k < 3; k++) {
                    SkinBone *still = &w.make.bone[STILL];

                    w.vertex[i].place[k] = m->position[i][k];
                    still->lo[k] = m->position[i][k] < still->lo[k] ? m->position[i][k] : still->lo[k], still->hi[k] = m->position[i][k] > still->hi[k] ? m->position[i][k] : still->hi[k];
                }
            }
            round_weights(&w.vertex[i]);
        }
    }
    if (form) {
        w.same = (uint16_t *)(w.vertex + m->positions);
        simpler(&w.make, file, (uint16_t *)w.same, form);
    }
    s_costBatch = form ? COST_BATCH_FAR : COST_BATCH, s_costBone = form ? COST_BONE_FAR : COST_BONE, s_costFar = form != 0;
    if (!cut_parts(&w, m)) {
        gfx_note("a figure with too many batches, model", model);
        goto end;
    }
    for (i = 0; i < w.bunches; i++) {
        const Bunch *u = &w.bunch[i];
        int single = 0;

        vertices += (u->corners * vertex_size(u->bones) + 15) & ~15;
        for (k = u->first; k >= 0; k = w.piece[k].next) {
            const Piece *p = &w.piece[k];
            int c;

            words += !p->single, single |= p->single;
            if (u->set[0] >> LOOSE & 1) {
                for (c = 0; c < p->corners; c++) {
                    looseCorners += w.vertex[w.corner[p->at + c].position].loose * (c == 0 ? 1 + p->odd : 1);
                }
            }
        }
        words += single + 1;
    }
    for (i = 0; cloth && i < hung->groups; i++) {
        hanging += hung->group[i].fixed > 0 ? hung->group[i].fixed : 0;
    }
    bytes = sizeof *s + w.runs * sizeof *s->run + 64 + w.make.bones * sizeof *s->bone + (hanging ? (w.make.bones + 1) * sizeof *s->kept : 0) + w.bunches * sizeof *s->batch + hanging * sizeof *s->hold
          + loose * 2 + looseCorners * 4 + words * 4 + 32 + vertices;
    drop_skins(plan.models - bytes - model_bytes);
    s = memalign(64, bytes);
    if (!s) {
        drop_skins(0), drop_models(0);
        s = memalign(64, bytes);
    }
    if (!s) {
        gfx_note("no memory for a figure's model, bytes", bytes);
        s_noMemory = 1;
        goto end;
    }
    *s = (Skin){ .key = m, .cloth = cloth, .form = form, .bytes = bytes, .bones = w.make.bones, .batches = w.bunches, .runs = w.runs };
    memcpy(s->run, w.run, w.runs * sizeof *w.run);
    s->bone = memcpy((void *)(((uintptr_t)&s->run[w.runs] + 63) & ~63), w.make.bone, s->bones * sizeof *s->bone);
    s->kept = (SkinMatrix *)(s->bone + s->bones);
    batch = (SkinBatch *)(s->kept + (hanging ? s->bones + 1 : 0)), s->batch = batch;
    hold = (SkinPlace *)(batch + w.bunches), s->hold = hold;
    looseVertex = (uint16_t *)(((uintptr_t)(hold + hanging) + 1) & ~1), s->looseVertex = looseVertex;
    change = (void *)(looseVertex + loose);
    list = (uint32_t *)(((uintptr_t)(change + looseCorners) + 3) & ~3);
    o = (uint8_t *)(((uintptr_t)(list + words) + 15) & ~15);
    for (i = 0; cloth && i < hung->groups; i++) {
        for (k = 0; k < hung->group[i].fixed; k++) {
            const unsigned vertex = hung->group[i].vertex[k];
            const Influence *v = &w.vertex[vertex < m->positions ? vertex : 0];
            int n;

            if (v->loose) {
                continue; /* it belongs to another cloth */
            }
            *hold = (SkinPlace){ .vertex = vertex, .bones = v->n, .place = { v->place[0], v->place[1], v->place[2] } };
            for (n = 0; n < v->n; n++) {
                hold->bone[n] = v->bone[n], hold->weight[n] = v->weight[n];
            }
            hold++, s->hanging++;
        }
    }
    for (i = 0; i < m->positions && loose; i++) {
        if (w.vertex[i].loose) {
            looseVertex[s->loose++] = i;
        }
    }
    for (i = 0; i < w.bunches; i++, batch++) {
        const Bunch *u = &w.bunch[i];
        const int size = vertex_size(u->bones);
        uint8_t slot[128], *start = o;
        int single, c, triangles = 0;

        *batch = (SkinBatch){ .bones = u->bones, .size = size, .corners = u->corners, .vertices = o, .list = list, .loose = (const void *)change,
                              .type = GU_TEXTURE_16BIT | GU_NORMAL_8BIT | GU_VERTEX_16BIT | GU_TRANSFORM_3D | (u->bones > 1 ? GU_WEIGHT_8BIT | GU_WEIGHTS(u->bones) : 0) };
        for (k = c = 0; k < s->bones; k++) {
            if (u->set[k >> 5] >> (k & 31) & 1) {
                batch->bone[c] = k, slot[k] = c++;
            }
        }
        for (single = 0; single < 2; single++) { /* strips, then triangles */
            for (k = u->first; k >= 0; k = w.piece[k].next) {
                const Piece *p = &w.piece[k];

                if (p->single != single) {
                    continue;
                }
                for (c = -p->odd; c < p->corners; c++, o += size) {
                    const SourceVertex *corner = &w.corner[p->at + (c < 0 ? 0 : c)];

                    if (put_corner(o, u->bones, slot, m, corner, &w.vertex[corner->position])) {
                        (*change)[0] = (o - start) / size, (*change)[1] = corner->position;
                        change++, batch->looseCorners++;
                    }
                }
                if (single) {
                    triangles += 3;
                } else {
                    *list++ = G_PRIM << 24 | GU_TRIANGLE_STRIP << 16 | (p->corners + p->odd);
                }
            }
        }
        if (triangles) {
            *list++ = G_PRIM << 24 | GU_TRIANGLES << 16 | triangles;
        }
        *list++ = G_RETURN << 24;
        o = start + (((o - start) + 15) & ~15);
        s->room += (2 + 3 * u->bones) * 16 + (batch->looseCorners ? (batch->corners * size + 15) & ~15 : 0);
    }
    if (o > (uint8_t *)s + bytes) {
        gfx_note("a figure's skin is larger than its memory", o - (uint8_t *)s - bytes);
    }
    cache_out(s, bytes);
    skin_bytes += bytes;
    i = (uint32_t)m >> 4 & (SKINS - 1);
    s->next = s_skins[i], s_skins[i] = s;
end:
    ge_vertices_end(temporary, temporary);
    return s;
}

/* file: the character's, model: which one of it; cloth: the game moves its loose vertices. Returns 0 if the CPU has to move the figure */
Skin *skin_of(const Figure *f, const void *file, int model, int cloth, int form)
{
    static uint32_t made;
    const SourceModel *source = f->model;
    Skin *s = s_skins[(uint32_t)source >> 4 & (SKINS - 1)], *other = 0;

    for (; s && (s->key != source || s->cloth != cloth || s->form != form); s = s->next) {
        other = s->key == source && s->cloth == cloth ? s : other;
    }
    if (!s && other && made == ge_frame) { /* only one in a picture: it takes some ms */
        s = other;
    }
    if (!s) {
        const char *key = (const char *)source + form;
        const int i = ((uint32_t)source >> 3) + form & 63;

        made = ge_frame;
        if (s_failed[i].key != key || (s_failed[i].frame && ge_frame - s_failed[i].frame >= 300)) {
            s_noMemory = 0;
            s = make_skin(f, file, model, cloth, form);
            if (!s) {
                s_failed[i].key = key, s_failed[i].frame = s_noMemory ? ge_frame : 0;
            }
        }
    }
    if (s) {
        s->used = ge_frame;
    }
    return s;
}

/* ---------------------------------------------------------------- a picture */

static SkinMatrix s_matrices[BONES + 1];                            /* rest -> now, in the figure's space; the place in 1/32768, as the GE has the vertices */
static SkinMatrix *s_moved = s_matrices;                            /* these, or those that a skin keeps. Behind the last one: the box */
static uint32_t s_words[BONES][12] __attribute__((aligned(16)));    /* the same as commands */
static struct { const uint32_t *bones; const uint8_t *vertices; } s_sent[BATCHES];
static int s_world;                                                 /* the GE's world matrix is that of a bone */
static uint32_t s_still[14] __attribute__((aligned(64)));           /* commands: it is none */

/* a bone's matrix from memory to four columns */
#define LOAD(to, from) "lv.q C" #to "00, 0(" from ")\n\tlv.q C" #to "10, 16(" from ")\n\tlv.q C" #to "20, 32(" from ")\n\tlv.q C" #to "30, 48(" from ")\n\t"

/* M500: from the world to the bone that the figure hangs on (sceVu0InversMatrix), S730: 1/32768, C700 and C710: the box */
void skin_move(Skin *s, const Figure *f, const void *bones)
{
    const char *from = bones;
    int i, base = -1;

    s_moved = s->hanging ? s->kept : s_matrices;
    if (s->hanging) {
        if (s->keptFor == f && s->keptFrame == ge_frame) {
            return;
        }
        s->keptFor = f, s->keptFrame = ge_frame;
    }
    memset(s_moved, 0, 2 * sizeof *s_moved);
    for (i = 0; i < 2; i++) {
        s_moved[i].m[0][0] = s_moved[i].m[1][1] = s_moved[i].m[2][2] = s_moved[i].m[3][3] = 1;
    }
    {   /* what does not move */
        const SkinBone *b = &s->bone[STILL];
        const int some = b->lo[0] <= b->hi[0];
        const float box[8] __attribute__((aligned(16))) = { some ? b->lo[0] : 1e30f, some ? b->lo[1] : 1e30f, some ? b->lo[2] : 1e30f, 0, some ? b->hi[0] : -1e30f, some ? b->hi[1] : -1e30f, some ? b->hi[2] : -1e30f, 0 };

        __asm__ volatile("mtv %0, S730\n\tlv.q C700, 0(%1)\n\tlv.q C710, 16(%1)" : : "r"(1 / 32768.0f), "r"(box), "m"(box));
    }
    for (i = 2; i < s->bones; i++) {
        const SkinBone *b = &s->bone[i];
        const char *now = from + b->number[0] * BONE_SIZE + 64;

        if (b->number[1] != base) {
            base = b->number[1];
            __asm__ volatile(LOAD(0, "%0") "vmmov.t M500, E000\n\tvtfm3.t C530, M000, C030\n\tvneg.t C530, C530\n\tvzero.t R503\n\tvone.s S533"
                             : : "r"(from + base * BONE_SIZE + 64));
        }
        /* M100: back, which has three numbers for each column; C300 to C312: its box */
        __asm__ volatile(LOAD(0, "%1") "lv.q C100, 0(%2)\n\tlv.q C300, 16(%2)\n\tlv.q C320, 32(%2)\n\tlv.q C330, 48(%2)\n\t"
                         "vmov.s S110, S103\n\tvmov.s S111, S300\n\tvmov.s S112, S301\n\tvmov.p C120, C302\n\tvmov.s S122, S320\n\tvmov.t C130, C321\n\tvzero.t R103\n\tvone.s S133\n\t"
                         "vmmul.q M200, M500, M000\n\tvmmul.q M600, M200, M100\n\t"
                         "vs2i.p C400, C330\n\tvs2i.s C410, S332\n\tvi2f.q C400, C400, 16\n\tvi2f.p C410, C410, 16\n\t" /* C400: x y z X, C410: Y Z */
                         "vmov.t C300, C400\n\tvmov.s S310, S403\n\tvmov.s S311, S410\n\tvmov.s S312, S411\n\tvone.s S303\n\tvzero.s S313\n\t"
                         "vadd.t C320, C300, C310\n\tvsub.t C330, C310, C300\n\tvfim.s S401, 0.5\n\tvscl.t C300, C320, S401\n\tvscl.t C310, C330, S401\n\t"
                         "vtfm4.q C320, E600, C300\n\tvabs.q C400, C600\n\tvabs.q C410, C610\n\tvabs.q C420, C620\n\tvtfm3.t C330, E400, C310\n\t"
                         "vsub.t C300, C320, C330\n\tvmin.t C700, C700, C300\n\tvadd.t C300, C320, C330\n\tvmax.t C710, C710, C300\n\t"
                         "vscl.t C630, C630, S730\n\tsv.q C600, 0(%0)\n\tsv.q C610, 16(%0)\n\tsv.q C620, 32(%0)\n\tsv.q C630, 48(%0)"
                         : : "r"(&s_moved[i]), "r"(now), "r"(b) : "memory");
    }
    __asm__ volatile("sv.q C700, 0(%0)\n\tsv.q C710, 16(%0)" : : "r"(&s_moved[s->bones]) : "memory");
}

void skin_box(const Skin *s, const Figure *f, float *lo, float *hi)
{
    float (*box)[4] = s_moved[s->bones].m;

    if (s->loose) {
        const uint16_t *v = s->looseVertex, *end = v + s->loose;

        __asm__ volatile("lv.q C700, 0(%0)\n\tlv.q C710, 16(%0)" : : "r"(box));
        for (; v < end; v++) {
            __asm__ volatile("lv.q C000, 0(%0)\n\tvmin.t C700, C700, C000\n\tvmax.t C710, C710, C000" : : "r"(f->positions[*v]));
        }
        __asm__ volatile("sv.q C700, 32(%0)\n\tsv.q C710, 48(%0)" : : "r"(box) : "memory");
        box += 2;
    }
    memcpy(lo, box[0], 12), memcpy(hi, box[1], 12);
}

void skin_hold(const Skin *s, const Figure *f)
{
    const SkinPlace *h = s->hold, *end = h + s->hanging;
    int i;

    __asm__ volatile("mtv %0, S730\n\tmtv %1, S731" : : "r"(1 / 128.0f), "r"(32768.0f));
    for (; h < end; h++) {
        __asm__ volatile("mtv %0, S100\n\tmtv %1, S101\n\tvs2i.p C110, C100\n\tvi2f.q C110, C110, 16\n\tvzero.q C200\n\tvone.s S203"
                         : : "r"(*(const uint32_t *)h->place), "r"((uint32_t)(uint16_t)h->place[2]));
        for (i = 0; i < h->bones; i++) {
            __asm__ volatile(LOAD(0, "%0") "vscl.t C030, C030, S731\n\tmtv %1, S120\n\tvi2f.s S120, S120, 0\n\tvmul.s S120, S120, S730\n\t"
                             "vhtfm4.q C210, E000, C110\n\tvscl.t C210, C210, S120\n\tvadd.t C200, C200, C210"
                             : : "r"(&s_moved[h->bone[i]]), "r"((int)h->weight[i]));
        }
        __asm__ volatile("sv.q C200, 0(%0)" : : "r"((void *)f->positions[h->vertex]) : "memory");
    }
}

void skin_send(const Skin *s, const Figure *f)
{
    uint8_t *o = ge_lines(s->room), *line = o, *limit = o + (s->room & ~63);
    const SkinBatch *b = s->batch, *end = b + s->batches;
    int i, k, c;

#define ROOM(bytes) /* the cache's lines for so many bytes, without reading them */ \
    for (; line < o + (bytes) && line < limit; line += 64) { \
        __asm__ volatile("cache 0x18, 0(%0)" : : "r"(line) : "memory"); \
    }
    for (i = 0; i < s->bones; i++) { /* the three rows of each column, without their lowest 8 bits */
        const uint32_t *m = (const uint32_t *)s_moved[i].m;
        uint32_t *w = s_words[i];

        for (k = 0; k < 4; k++, m += 4, w += 3) {
            w[0] = m[0] >> 8 | (uint32_t)G_BONE_DATA << 24, w[1] = m[1] >> 8 | (uint32_t)G_BONE_DATA << 24, w[2] = m[2] >> 8 | (uint32_t)G_BONE_DATA << 24;
        }
    }
    for (i = 0; b < end; b++, i++) {
        const int bones = b->bones;
        uint32_t *w = (uint32_t *)o;

        ROOM((2 + 3 * bones) * 16);
        s_sent[i].bones = w + 3, s_sent[i].vertices = b->vertices;
        w[0] = w[1] = w[2] = 0; /* nothing: for the alignment */
        if (bones == 1) {
            const uint32_t *m = s_words[b->bone[0]];

            *(w += 3) = (uint32_t)G_WORLD << 24, w++;
            for (k = 0; k < 12; k++) {
                *w++ = *m++ | (uint32_t)(G_WORLD + 1) << 24; /* has the bits of G_BONE_DATA */
            }
        } else {
            *(w += 3) = (uint32_t)G_BONE << 24, w++;
            for (k = 0; k < bones; k++, w += 12) {
                __asm__ volatile("lv.q C000, 0(%1)\n\tlv.q C010, 16(%1)\n\tlv.q C020, 32(%1)\n\tsv.q C000, 0(%0)\n\tsv.q C010, 16(%0)\n\tsv.q C020, 32(%0)"
                                 : : "r"(w), "r"(s_words[b->bone[k]]) : "memory");
            }
        }
        *w = (uint32_t)G_RETURN << 24;
        o = (uint8_t *)(w + 4);
        if (b->looseCorners) {
            const int bytes = (b->corners * b->size + 15) & ~15;

            s_sent[i].vertices = o;
            ROOM(bytes);
            for (c = 0; c < bytes; c += 16) {
                __asm__ volatile("lv.q C000, 0(%1)\n\tsv.q C000, 0(%0)" : : "r"(o + c), "r"(b->vertices + c) : "memory");
            }
            for (c = 0; c < b->looseCorners; c++) {
                int16_t *to = (int16_t *)(o + (b->loose[c][0] + 1) * b->size) - 3;
                uint32_t xy, z;

                __asm__ volatile("lv.q C000, 0(%2)\n\tvf2in.t C000, C000, 16\n\tvi2s.q C010, C000\n\tmfv %0, S010\n\tmfv %1, S011" : "=r"(xy), "=r"(z) : "r"(f->positions[b->loose[c][1]]));
                to[0] = xy, to[1] = xy >> 16, to[2] = z;
            }
            o += bytes;
        }
    }
#undef ROOM
}

static void still_world(void)
{
    if (s_world) {
        ge_call(s_still);
        s_world = 0;
    }
}

void skin_draw(const Skin *s, const FigureRun *run)
{
    int i;

    if (!s_still[0]) {
        for (i = 0; i < 12; i++) {
            s_still[i + 1] = (uint32_t)(G_WORLD + 1) << 24 | (i % 4 == 0 ? 0x3F8000 : 0);
        }
        s_still[0] = (uint32_t)G_WORLD << 24, s_still[13] = (uint32_t)G_RETURN << 24;
        cache_out(s_still, sizeof s_still);
    }
    for (i = run->lo; i < run->hi; i++) {
        const SkinBatch *b = &s->batch[i];

        if (b->bones > 1 || b->bone[0] <= LOOSE) {
            still_world();
        }
        if (b->bones > 1 || b->bone[0] > LOOSE) {
            s_world = b->bones == 1;
            ge_call(s_sent[i].bones);
        }
        ge_set(G_VTYPE, b->type);
        ge_set(G_BASE, (uint32_t)s_sent[i].vertices >> 8 & 0xF0000);
        ge_put(G_VADDR, (uint32_t)s_sent[i].vertices);
        ge_call(b->list);
        gfx_stats.vertices += b->corners;
    }
    gfx_stats.prims += run->hi - run->lo;
}

/* after a figure's last one */
void skin_drawn(void)
{
    still_world();
}
