/* The map's objects that yiRender_draw sorts by depth: what the picture shows of them goes to the renderer at once (gfx_map.h), the farthest first. The
 * checks are the game's; the VFPU does them, and what the second pass needs is kept side by side instead of in the nodes, which are all over the memory. */
#include "common.h"
#include "ffx/yi_map.h"
#include "vu0.h"
#include "gfx_map.h"

typedef struct { float depth; void *packet; u16 quadwords, before; u8 object, near, still, pad; } Seen; /* near: 1, 0x10 as in h30, 0x20 = packet is a cell for gfx_lod_draw */
#define SEEN_MAX 2048 /* as many nodes as there are */
#define BUCKETS 512
static Seen s_seen[SEEN_MAX + 2] __attribute__((aligned(64)));  /* before: the number of the one before it in the same bucket, 0 = none */

/* M000: the view, M100: what the numbers of C200 = |x|, |y|, z, radius have to be times to be negative outside, S230: how near is near */
static void tests(const YiRenderWork *s)
{
    const float x = g_YiFrustumNegCosX, y = g_YiFrustumNegCosY;
    const float m[4][4] __attribute__((aligned(16))) = { { 0, 0, 1, 1 }, { x, 0, -x * g_YiFrustumRatioX, 1 }, { 0, y, -y * g_YiFrustumRatioY, 1 }, { 0, 0, 0, 0 } };

    __asm__ volatile("lv.q C100, 0(%0)\n\tlv.q C110, 16(%0)\n\tlv.q C120, 32(%0)\n\tlv.q C130, 48(%0)\n\tmtv %1, S230\n\tmtv %2, S231"
                     : : "r"(m), "r"(s->f683A0 + 128.0f), "r"(s->scaleFactor[0]), "m"(m));
}

/* M000: from the object to the view */
static void view_of(const YiRenderWork *s, const YiDObj *e)
{
    __asm__ volatile("lv.q C000, 0(%0)\n\tlv.q C010, 16(%0)\n\tlv.q C020, 32(%0)\n\tlv.q C030, 48(%0)\n\t"
                     "ulv.q C200, 0(%1)\n\tulv.q C210, 16(%1)\n\tulv.q C220, 32(%1)\n\tulv.q C300, 48(%1)\n\tvmov.q C230, C300\n\t"
                     : : "r"(&s->cameraMatrix), "r"(&s->pkt67DA0.m) : "memory");
    __asm__ volatile("ulv.q C300, 0(%0)\n\tulv.q C310, 16(%0)\n\tulv.q C320, 32(%0)\n\tulv.q C330, 48(%0)\n\t"
                     "vmmul.q M400, M000, M300\n\tvmmul.q M000, M400, M200" : : "r"(&e->m10) : "memory");
    tests(s); /* C230 */
}

#ifdef EDGE_CHECK
static s32 s_out;
extern int edge_rejected;
#else
#define s_out 0
#endif

/* Is the ball in the picture? C200: its middle and 1, S213: its radius. depth: of its middle; far < 0: it reaches so near that triangles have to be cut */
static inline s32 ball_out(float *depth, s32 *far)
{
    s32 out;

    __asm__ volatile("vtfm4.q C300, E000, C200\n\tvmul.s S303, S213, S231\n\tvdot.t S310, C300, C300\n\t"
                     "vadd.s S311, S303, S230\n\tvabs.p C300, C300\n\tvmul.s S311, S311, S311\n\tvtfm4.q C320, M100, C300\n\tvsub.s S310, S310, S311\n\t"
                     "vmin.s S320, S320, S321\n\tvmin.s S320, S320, S322\n\tsv.s S302, 0(%2)\n\tmfv %1, S310\n\tmfv %0, S320" : "=r"(out), "=r"(*far) : "r"(depth) : "memory");
#ifdef EDGE_CHECK /* the renderer looks at these: src/gfx_edge_check.h */
    s_out = out < 0 ? 0x40 : 0, out = 0;
#endif
    return out;
}

/* does the renderer have the map's packets in cells? */
static int has_cells(const YiRenderWork *s)
{
    u32 key = s->w687B8;
    int i, count = 0, is;

    for (i = 0; i < (int)s->w687B8; i++) {
        const YiPacketNode *node = s->ent[i].head;

        key = key * 31 + s->ent[i].nodeCount;
        count += s->ent[i].nodeCount;
        if (node) {
            key = (key * 31 + (u32)node->packet) * 31 + node->qwc;
        }
    }
    is = gfx_lod_is(s, key);
    if (is < 0) {
        GfxMapPacket *const packets = gfx_lod_packets(count), *p = packets;

        for (i = 0; packets && i < (int)s->w687B8; i++) {
            const YiPacketNode *node;

            for (node = s->ent[i].head; node && p < packets + count; node = node->next, p++) {
                *p = (GfxMapPacket){ node->v00[0], node->v00[1], node->v00[2], ((const float *)node)[11], node->packet, node->w40, node->qwc, i, node->h36, node->h30 };
            }
        }
        is = gfx_lod_make(s, key, packets, p - packets);
    }
    return is;
}

/* only then its cells may have another form: it is where the map is and has the map's colors */
static int stays(const YiRenderWork *s, const YiDObj *e)
{
    static const float one[16] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 };

    return !memcmp(&e->m10, one, sizeof one) && (!(s->w67F20 & 0x40000) || (*(const u32 *)e->rgbaA0 == 0x80808080 && *(const u32 *)e->rgbaA4 == 0x80808080));
}

void port_map_objects(YiRenderWork *s, int v, u32 *constants)
{
    const GfxMapCell *cell = 0, *cells = 0;
    u16 *const bucket = (u16 *)g_YiRenderSortBuckets;
    const u32 mask = s->w67F24;
    Seen *o = s_seen;
    int i, last, special = 0;
    float lo = 3.402823466e+38f, hi = -3.402823466e+38f, scale;
    u32 drawn = 0;

    tests(s);
    if (gfx_lod_wanted() && has_cells(s)) {
        cell = gfx_map_lod.cells, cells = cell + gfx_map_lod.cellCount;
        for (; cell < cells && cell->pass != v; cell++) {
        }
    }
    for (i = 0; i < (int)s->w687B8; i++) {
        const YiDObj *e = &s->ent[i];
        const YiPacketNode *node = e->head;
        const int hidden = e->h82 == 1 || !(mask >> (e->h84 & 31) & 1) || !node;

        if (cells) {
            const GfxMapCell *const first = cell;

            for (; cell < cells && cell->object == i && cell->pass == v; cell++) {
            }
            if (!hidden && cell > first) {
                const int whole = stays(s, e);

                if (whole) {
                    constants[0] = 0, constants[2] = *(const u32 *)&e->f98[1], constants[3] = *(const u32 *)&e->f98[0];
                    gfx_lod_see(e, constants, first - gfx_map_lod.cells, cell - gfx_map_lod.cells);
                }
                view_of(s, e);
                for (const GfxMapCell *c = first; c < cell; c++) {
                    const int number = c - gfx_map_lod.cells, how = whole && c->lod ? gfx_map_lod.how[number] : 1;
                    const GfxMapPacket *p = gfx_map_lod.packets + c->first, *const end = p + c->count;

                    if (how == 0 || o == s_seen + SEEN_MAX) {
                        continue;
                    }
                    if (how > 1) {
                        o++;
                        __asm__ volatile("lv.s S200, 0(%1)\n\tlv.s S201, 4(%1)\n\tlv.s S202, 8(%1)\n\tvone.s S203\n\tvtfm4.q C300, E000, C200\n\tsv.s S302, 0(%0)"
                                         : : "r"(&o->depth), "r"((const char *)gfx_map_lod.boxes + number * 32) : "memory");
                        lo = o->depth < lo ? o->depth : lo, hi = o->depth > hi ? o->depth : hi;
                        o->packet = (void *)number, o->object = i, o->near = 0x20;
                        drawn += c->drawn;
                        continue;
                    }
                    for (; p < end; p++) {
                        s32 far;

                        __asm__ volatile("lv.q C200, 0(%0)\n\tvmov.s S213, S203\n\tvone.s S203" : : "r"(p), "m"(*p));
                        if (ball_out(&o[1].depth, &far) < 0 || o == s_seen + SEEN_MAX) {
                            continue;
                        }
                        o++;
                        lo = o->depth < lo ? o->depth : lo, hi = o->depth > hi ? o->depth : hi;
                        o->packet = p->packet, o->quadwords = p->quadwords, o->object = i, o->near = (far < 0 && p->near & 8) | (p->near & 0x10) | s_out;
                        o->still = whole && c->lod ? gfx_map_lod.still[number] : 0;
                        drawn += p->drawn;
                    }
                }
            }
            continue;
        }
        if (hidden) {
            continue;
        }
        view_of(s, e);
        do {
            s32 far;

            if (node->h36 != v) {
                continue;
            }
            __asm__ volatile("lv.q C200, 0(%0)\n\tlv.s S213, 44(%0)" : : "r"(node), "m"(*node));
            if (ball_out(&o[1].depth, &far) < 0 || o == s_seen + SEEN_MAX) {
                continue;
            }
            o++;
            lo = o->depth < lo ? o->depth : lo, hi = o->depth > hi ? o->depth : hi;
            o->packet = node->packet, o->quadwords = node->qwc, o->object = node->dobj, o->near = (far < 0 && node->h30 & 8) | (node->h30 & 0x10) | s_out, o->still = 0;
            drawn += node->w40;
        } while ((node = node->next) != 0);
    }
    s->w67F2C += drawn, s->w67F30 += o - s_seen;
    if (o == s_seen) {
        return;
    }
    memset(bucket, 0, BUCKETS * sizeof *bucket);
    scale = hi > lo ? BUCKETS / (hi - lo) : 0;
    for (i = 1; i <= o - s_seen; i++) {
        Seen *n = &s_seen[i];

        if (n->near & 0x10) {
            n->before = special, special = i;
        } else {
            int k = (int)((n->depth - lo) * scale);

            k = k >= BUCKETS ? BUCKETS - 1 : k;
            n->before = bucket[k], bucket[k] = i;
        }
    }
    gfx_map_begin();
    for (i = BUCKETS, last = -1; i >= 0; i--) {
        int at;

        if (i == 0) { /* these come last */
            if (s->w67F20 & 0x400) {
                break;
            }
            at = special, last = -1;
        } else {
            at = bucket[i - 1];
        }
        for (; at; at = s_seen[at].before) {
            const Seen *n = &s_seen[at];

            if (last != n->object) {
                const YiDObj *e = &s->ent[last = n->object];

                if (i) {
                    constants[2] = *(const u32 *)&e->f98[1];
                }
                constants[3] = *(const u32 *)&e->f98[0];
                gfx_map_matrix(e);
                if (i && s->w67F20 & 0x40000) {
                    const float add[4] = { e->rgbaA0[0] - 128.0f, e->rgbaA0[1] - 128.0f, e->rgbaA0[2] - 128.0f, e->rgbaA0[3] - 128.0f };
                    const float times[4] = { e->rgbaA4[0] / 128.0f, e->rgbaA4[1] / 128.0f, e->rgbaA4[2] / 128.0f, e->rgbaA4[3] / 128.0f };

                    gfx_map_tint(add, times);
                }
            }
            if (n->near & 0x20) {
                gfx_lod_draw((int)n->packet);
                continue;
            }
            constants[0] = n->near & 1 ? 0xFFFF : 0;
#ifdef EDGE_CHECK
            edge_rejected = n->near & 0x40 ? 5 : 0;
#endif
            if (n->still) { /* on the way to a form that the wind does not move */
                const u32 wind = constants[3];
                const float less = 0.5f + (*(const float *)&wind - 0.5f) * (4 - n->still) * 0.25f;

                constants[3] = *(const u32 *)&less;
                gfx_map_object(n->packet, n->quadwords, constants);
                constants[3] = wind;
                continue;
            }
            gfx_map_object(n->packet, n->quadwords, constants);
        }
    }
#ifdef EDGE_CHECK
    edge_rejected = 0;
#endif
    gfx_map_end();
}
