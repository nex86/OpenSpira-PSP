/* Part of gfx_vu1.c: what is far away has fewer details. When a map comes for the first time, the packets of its objects that stay where they are get
 * into cells, squares of the ground, and each cell gets a second form: all triangles with the same state in one stack, corners that are close to each other
 * joined to one, vegetation without the wind. A cell that is far enough away is drawn in that form, and nobody looks at its packets then: in the Mi'ihen
 * Highroad 900 stacks instead of 4000 parts, and two thirds of the triangles. Vegetation gets less with the distance and fades away at the end of it.
 * Corners that two cells have in common, or a cell and a packet that is not in one, stay in both forms: there are no gaps between near and far. */

int gfx_lod[LOD_KINDS]; /* off, the user's decision: all as on the PS2 */
int gfx_sight[2] = { 6, 6 };
const short gfx_sights[SIGHTS] = { 25, 50, 75, 100, 125, 150, 175, 200, 300, 400, 0 };

static float sight(int kind) { return gfx_sight[kind] == SIGHTS - 1 ? 1e30f : gfx_sights[gfx_sight[kind]]; }
float gfx_sight_figures(void) { return sight(1); }
float gfx_small_figures(void) { return gfx_lod[LOD_FIGURES] == 0 ? 0 : 1 + gfx_lod[LOD_FIGURES]; }
float gfx_stiff_figures(void) { return gfx_lod[LOD_FIGURES] == 0 ? 0 : gfx_lod[LOD_FIGURES] == 1 ? 24 : gfx_lod[LOD_FIGURES] == 2 ? 40 : 64; }

#define LOD_CELLS 250
#define LOD_LONGEST 25          /* a triangle with a longer side: the GE could leave it out near the edge of the picture */
#define LOD_WIDEST 30           /* half of a part's box */
#define LOD_MOST (1280 << 10)   /* bytes of vertices */
#define LOD_REST (1 << 20)      /* that stay free: for the system's dialogs and the modules of the WLAN */
/* by gfx_lod: where the first form begins; from three times of it on the second one. Distances for a view as wide as the usual one: a corner that moves by
 * 1 / 480 of its distance moves by a pixel. */
static const float s_lodFrom[4] = { 1e30f, 60, 32, 20 };
static const float s_lodGrid[2] = { 0.3f, 0.9f };

GfxMapLod gfx_map_lod;

static Stack *s_stacks;
static uint8_t *s_lodFade, *s_lodThin;      /* of each cell: how much of the vegetation's color is left, how much of it; 255 = all */
static struct { float near, far; } s_lodSeen[LOD_CELLS];
static uint8_t s_lodWas[LOD_CELLS];

static struct {
    const void *map;            /* 0 = there is none */
    uint32_t key, used, number; /* used: ge_frame; number: what the first packet has in word 9 */
    SceUID block, work, temporary;  /* what stays, two while it is made */
    const void *refused;        /* for this map there is none */
    uint32_t refusedKey;
} s_lod;

static void *lod_block(int size, int type, SceUID *id)
{
    *id = sceKernelAllocPartitionMemory(PSP_MEMORY_PARTITION_USER, "distant map", type, size + 64, NULL);
    return *id < 0 ? 0 : (void *)(((uintptr_t)sceKernelGetBlockHeadAddr(*id) + 63) & ~63);
}

static void lod_free(SceUID *id)
{
    if (*id > 0) {
        sceKernelFreePartitionMemory(*id);
    }
    *id = 0;
}

void gfx_lod_drop(void)
{
    if (!s_lod.map) {
        return;
    }
    vu1_late();
    ge_sync();                  /* the GE may still draw from it */
    lod_free(&s_lod.block);
    s_lod.map = 0;
    gfx_map_lod.cellCount = 0;
}

/* all lists go */
static void lod_lists_gone(int same)
{
    if (s_lod.map) {
        if (same) { /* the map needs more lists than there are; it would happen again */
            s_lod.refused = s_lod.map, s_lod.refusedKey = s_lod.key;
        }
        gfx_lod_drop();
    }
}

int gfx_lod_wanted(void) { return gfx_lod[LOD_MESH] || gfx_lod[LOD_VEGETATION] || gfx_sight[0] < SIGHTS - 1; }

int gfx_lod_is(const void *map, unsigned int key)
{
    key ^= (unsigned)TkGetNowEventJumpId() << 20;
    if (dialog_open) {
        return 0;
    }
    if (s_lod.map) {
        if (s_lod.map == map && s_lod.key == key && ((const uint32_t *)gfx_map_lod.packets[0].packet)[9] == s_lod.number) {
            s_lod.used = ge_frame;
            return 1;
        }
        if (s_lod.map != map && ge_frame - s_lod.used < 30) { /* two at once: the first one keeps it */
            return 0;
        }
        gfx_lod_drop();
    }
    return s_lod.refused == map && s_lod.refusedKey == key ? 0 : -1;
}

/* ---- making it */

typedef struct { int16_t p[3]; uint16_t cell; } Corner; /* cell: the only one that has it, or MANY */
#define MANY 0xFFFF
#define NONE 0xFFFF
#define HASH 0x8000

static struct {
    GfxMapPacket *packets;      /* in the order of the cells */
    const Node **nodes;
    GfxMapCell cells[LOD_CELLS];
    Item boxes[LOD_CELLS];
    int cellCount, stackCount, cornerCount, cornersMost, triangles;
    int found[LOD_CELLS];       /* triangles of each that are no vegetation */
    float at[3], unit;
    Corner *corners;
    uint16_t *hash, *next, *join[2], *of; /* join: the corner instead of it; of: three for each triangle that is no vegetation, in the order of the cells */
    Stack *stacks;
} s_make;

/* 0 = it stays as it is, 1 = ground, 2 = with vegetation */
static int lod_kind(const Node *node)
{
    int i, vegetation = 0;

    if (!node || node->other) {
        return 0;
    }
    for (i = node->first; i < (int)(node->first + node->count); i++) {
        const Item *item = &s_items[i];
        const int kind = item->what & 7;

        if ((kind != AS_IT_IS && kind != WITH_MORPH) || inherits(&s_states[item->what >> 3 & 0x1FFF]) || s_more[i].longest > LOD_LONGEST
            || item->sx > LOD_WIDEST || item->sy > LOD_WIDEST || item->sz > LOD_WIDEST) {
            return 0;
        }
        vegetation |= kind == WITH_MORPH;
    }
    return 1 + vegetation;
}

typedef struct { uint8_t pass, object, kind; int16_t x, z; } CellKey;

/* Sorts the packets into cells: from -> s_make.packets. Returns 0 if there are too many cells */
static int lod_cells(const GfxMapPacket *from, const Node **nodes, int count, float size, uint16_t *cellOf)
{
    static CellKey keys[LOD_CELLS];
    static uint8_t order[LOD_CELLS];
    int i, k, n = 0, at;

    memset(s_make.cells, 0, sizeof s_make.cells);
    for (i = 0; i < count; i++) {
        const int kind = from[i].near & 0x10 ? 0 : lod_kind(nodes[i]);
        const CellKey key = { from[i].pass, from[i].object, kind, kind ? (int)floorf(from[i].x / size) : 0, kind ? (int)floorf(from[i].z / size) : 0 };

        for (k = 0; k < n && memcmp(&keys[k], &key, sizeof key); k++) {
        }
        if (k == n) {
            if (n == LOD_CELLS) {
                return 0;
            }
            keys[n++] = key;
        }
        cellOf[i] = k;
    }
    for (i = 0; i < n; i++) { /* by pass and object */
        for (k = i; k > 0 && (keys[order[k - 1]].pass > keys[i].pass || (keys[order[k - 1]].pass == keys[i].pass && keys[order[k - 1]].object > keys[i].object)); k--) {
            order[k] = order[k - 1];
        }
        order[k] = i;
    }
    for (i = at = 0; i < n; i++) {
        GfxMapCell *c = &s_make.cells[i];

        c->pass = keys[order[i]].pass, c->object = keys[order[i]].object, c->lod = keys[order[i]].kind;
        c->first = at;
        for (k = 0; k < count; k++) {
            if (cellOf[k] == order[i]) {
                s_make.nodes[at] = nodes[k];
                s_make.packets[at++] = from[k];
                c->drawn += from[k].drawn;
            }
        }
        c->count = at - c->first;
    }
    s_make.cellCount = n;
    return 1;
}

/* what is around the cells; how many triangles there are to join */
static void lod_boxes(void)
{
    float all[2][3] = { { 1e30f, 1e30f, 1e30f }, { -1e30f, -1e30f, -1e30f } };
    int c, i, j, k;

    s_make.triangles = 0;
    for (c = 0; c < s_make.cellCount; c++) {
        const GfxMapCell *cell = &s_make.cells[c];
        float lo[3] = { 1e30f, 1e30f, 1e30f }, hi[3] = { -1e30f, -1e30f, -1e30f };
        Box box;

        s_make.found[c] = 0;
        if (!cell->lod) {
            continue;
        }
        for (i = cell->first; i < cell->first + cell->count; i++) {
            for (j = s_make.nodes[i]->first; j < (int)(s_make.nodes[i]->first + s_make.nodes[i]->count); j++) {
                const Item *item = &s_items[j];
                const float *middle = &item->x, *half = &item->sx;

                for (k = 0; k < 3; k++) {
                    lo[k] = fminf(lo[k], middle[k] - half[k]), hi[k] = fmaxf(hi[k], middle[k] + half[k]);
                }
                if ((item->what & 7) == AS_IT_IS) {
                    s_make.found[c] += COUNT(item) / 3;
                }
            }
        }
        s_make.triangles += s_make.found[c];
        box = box_of(lo, hi);
        memcpy(&s_make.boxes[c].x, &box.x, 12), memcpy(&s_make.boxes[c].sx, &box.sx, 12);
        for (k = 0; k < 3; k++) {
            all[0][k] = fminf(all[0][k], lo[k]), all[1][k] = fmaxf(all[1][k], hi[k]);
        }
    }
    s_make.unit = place_unit(all[0], all[1], s_make.at);
}

static inline void lod_place(int16_t *to, const float *p)
{
    int k;

    for (k = 0; k < 3; k++) {
        const float v = (p[k] - s_make.at[k]) / s_make.unit;

        to[k] = (int)(v + (v < 0 ? -0.5f : 0.5f));
    }
}

static inline unsigned hash_of(int x, int y, int z) { return ((unsigned)x * 73856093u ^ (unsigned)y * 19349663u ^ (unsigned)z * 83492791u) * 0x9E3779B1u >> 17; }

/* the number of the corner at p, cell: whose it is, MANY = only if it is there. */
static int lod_corner(const float *p, int cell)
{
    int16_t at[3];
    unsigned hash, i;
    Corner *c;

    lod_place(at, p);
    hash = hash_of(at[0], at[1], at[2]);
    for (i = s_make.hash[hash]; i != NONE; i = s_make.next[i]) {
        c = &s_make.corners[i];
        if (c->p[0] == at[0] && c->p[1] == at[1] && c->p[2] == at[2]) {
            c->cell = c->cell == cell ? cell : MANY;
            return i;
        }
    }
    if (cell == MANY || s_make.cornerCount == s_make.cornersMost) {
        return -1;
    }
    i = s_make.cornerCount++;
    s_make.corners[i] = (Corner){ { at[0], at[1], at[2] }, cell };
    s_make.next[i] = s_make.hash[hash], s_make.hash[hash] = i;
    return i;
}

/* finds the corners of the ground's triangles. Returns 0 if there are too many */
static int lod_corners(void)
{
    uint16_t *of = s_make.of;
    int c, i, j, k;

    memset(s_make.hash, 0xFF, HASH * 2);
    s_make.cornerCount = 0;
    for (c = 0; c < s_make.cellCount; c++) {
        const GfxMapCell *cell = &s_make.cells[c];

        for (i = cell->first; cell->lod && i < cell->first + cell->count; i++) {
            for (j = s_make.nodes[i]->first; j < (int)(s_make.nodes[i]->first + s_make.nodes[i]->count); j++) {
                const Item *item = &s_items[j];
                const MapVertex *v = PLACE(item);

                for (k = 0; (item->what & 7) == AS_IT_IS && k < COUNT(item); k++) {
                    int n = lod_corner(&v[k].x, c);

                    if (n < 0) {
                        return 0;
                    }
                    *of++ = n;
                }
            }
        }
    }
    for (c = 0; c < s_make.cellCount; c++) { /* those of the others */
        const GfxMapCell *cell = &s_make.cells[c];

        for (i = cell->first; !cell->lod && i < cell->first + cell->count; i++) {
            const Node *node = s_make.nodes[i];

            for (j = node ? node->first : 0; node && j < (int)(node->first + node->count); j++) {
                const Item *item = &s_items[j];
                int at, n;

                for (at = 0; at < COUNT(item); at += CLUSTER) {
                    const float *p, *q;
                    const int count = COUNT(item) - at < CLUSTER ? COUNT(item) - at : CLUSTER, stride = places(item, at, count, &p, &q);

                    for (n = 0; n < count; n++) {
                        lod_corner(p + n * stride, MANY);
                    }
                }
            }
        }
    }
    return 1;
}

/* All corners in a cube of a grid become one of them, but those that others need stay. */
static void lod_join(uint16_t *join, float grid)
{
    const float times = s_make.unit / grid;
    const int most = (int)(grid / s_make.unit) + 1;
    int i, way;

    memset(s_make.hash, 0xFF, HASH * 2);
    for (way = 0; way < 2; way++) {
        for (i = 0; i < s_make.cornerCount; i++) {
            const Corner *c = &s_make.corners[i];
            unsigned hash, at;

            if ((c->cell == MANY) != !way) {
                continue;
            }
            hash = hash_of((int)((c->p[0] + 32768) * times), (int)((c->p[1] + 32768) * times), (int)((c->p[2] + 32768) * times));
            for (at = s_make.hash[hash]; way && at != NONE; at = s_make.next[at]) {
                const Corner *o = &s_make.corners[at];

                if (abs(o->p[0] - c->p[0]) <= most && abs(o->p[1] - c->p[1]) <= most && abs(o->p[2] - c->p[2]) <= most) {
                    break;
                }
            }
            if (way && at != NONE) {
                join[i] = at;
            } else {
                join[i] = i;
                s_make.next[i] = s_make.hash[hash], s_make.hash[hash] = i;
            }
        }
    }
}

static int lod_stack(const GfxMapCell *cell, const Item *item, int side, int kind)
{
    const int state = item->what >> 3 & 0x1FFF;
    int i;

    for (i = cell->stack; i < s_make.stackCount; i++) {
        if (s_make.stacks[i].state == state && s_make.stacks[i].side == side && s_make.stacks[i].kind == kind) {
            return i;
        }
    }
    if (i == LOD_STACKS) {
        return -1;
    }
    s_make.stacks[s_make.stackCount++] = (Stack){ .state = state, .side = side, .kind = kind };
    return i;
}

/* does the item need the alpha of its colors? */
static int lod_wide(const Item *item)
{
    const uint32_t *c = (item->what & 7) == WITH_MORPH ? &MORPH_OF((const uint32_t *)PLACE(item) - 7)->c : &PLACE(item)->c;
    const int step = (item->what & 7) == WITH_MORPH ? sizeof(MorphVertex) / 2 : sizeof(MapVertex) / 4;
    int i;

    for (i = 0; i < COUNT(item); i++, c += step) {
        if (*c < 0xFF000000) {
            return LOD_WIDE_KIND;
        }
    }
    return 0;
}

static inline int joined(const uint16_t *join, const uint16_t *of) { return join[of[0]] == join[of[1]] || join[of[1]] == join[of[2]] || join[of[0]] == join[of[2]]; }

static void lod_put(uint8_t *to, int wide, uint32_t uv, uint32_t c, const int16_t *p)
{
    if (wide) {
        LodWide *v = (LodWide *)to;

        v->uv = uv, v->c = c;
        memcpy(v->p, p, 6), v->end = 0;
    } else {
        LodVertex *v = (LodVertex *)to;
        const uint32_t r = c & 0xFF, g = c >> 8 & 0xFF, b = c >> 16 & 0xFF;

        v->uv = uv, v->c = (r * 31 + 127) / 255 | (g * 63 + 127) / 255 << 5 | (b * 31 + 127) / 255 << 11;
        memcpy(v->p, p, 6);
    }
}

/* to: 0 = counts the triangles of all stacks for both forms, otherwise it writes them. Returns 0 if there are too many stacks */
static int lod_triangles(uint8_t *to, int forms)
{
    static uint16_t done[LOD_STACKS][2];
    const uint16_t *of = s_make.of;
    int c, i, j, k, form, n;

    memset(done, 0, sizeof done);
    if (!to) {
        s_make.stackCount = 0;
    }
    for (c = 0; c < s_make.cellCount; c++) {
        GfxMapCell *cell = &s_make.cells[c];

        if (!to) {
            cell->stack = s_make.stackCount;
        }
        if (cell->unused) { /* it stays as it is */
            of += s_make.found[c] * 3;
            cell->stacks = 0;
            continue;
        }
        for (i = cell->first; cell->lod && i < cell->first + cell->count; i++) {
            const Node *node = s_make.nodes[i];

            for (j = node->first; j < (int)(node->first + node->count); j++) {
                const Item *item = &s_items[j];
                const int vegetation = (item->what & 7) == WITH_MORPH, wide = lod_wide(item), at = lod_stack(cell, item, node->oneSided, vegetation | wide);
                const int size = wide ? sizeof(LodWide) : sizeof(LodVertex), triangles = COUNT(item) / 3;
                Stack *s;

                if (at < 0) {
                    return 0;
                }
                s = &s_make.stacks[at];
                if (vegetation) {
                    const uint32_t *d = (const uint32_t *)PLACE(item) - 7;
                    const MorphPlace *m = PLACE_OF(d);
                    const MorphVertex *v = MORPH_OF(d);
                    const int pairs = s->count[0] / 2; /* of triangles: a leaf is mostly two */

                    if (!to) {
                        s->count[0] += triangles;
                        continue;
                    }
                    for (n = 0; n < triangles; n++) {
                        int number = done[at][0]++;

                        if (number < pairs * 2) { /* so that the first part of the stack is thin everywhere */
                            number = (int)((uint32_t)(number >> 1) * s->step % pairs) * 2 | (number & 1);
                        }
                        for (k = 0; k < 3; k++, v += 2) {
                            float p[3];
                            int16_t place[3];
                            int a;

                            for (a = 0; a < 3; a++) {
                                p[a] = m->at[a] + (v[0].p[a] + v[1].p[a]) * 0.5f * m->unit;
                            }
                            lod_place(place, p);
                            lod_put((uint8_t *)s->at[0] + (number * 3 + k) * size, wide, v->uv, v->c, place);
                        }
                    }
                } else {
                    const MapVertex *v = PLACE(item);

                    for (n = 0; n < triangles; n++, v += 3, of += 3) {
                        for (form = 0; form < forms; form++) {
                            if (joined(s_make.join[form], of)) {
                                continue;
                            }
                            if (!to) {
                                s->count[form]++;
                                continue;
                            }
                            if (form && s->at[1] == s->at[0]) {
                                continue;
                            }
                            for (k = 0; k < 3; k++) {
                                lod_put((uint8_t *)s->at[form] + (done[at][form] * 3 + k) * size, wide, (uint16_t)v[k].u | (uint32_t)(uint16_t)v[k].v << 16, v[k].c,
                                        s_make.corners[s_make.join[form][of[k]]].p);
                            }
                            done[at][form]++;
                        }
                    }
                }
            }
        }
        if (!to) {
            cell->stacks = s_make.stackCount - cell->stack;
        }
    }
    return 1;
}

/* Cells whose packets are not many more than their stacks stay as they are: it costs the CPU as much. Returns how many, vegetation not */
static int lod_worthless(void)
{
    int c, i, n = 0;

    for (c = 0; c < s_make.cellCount; c++) {
        GfxMapCell *cell = &s_make.cells[c];
        int items = 0, less = s_make.found[c];

        if (cell->lod != 1) {
            continue;
        }
        for (i = cell->first; i < cell->first + cell->count; i++) {
            items += s_make.nodes[i]->count;
        }
        for (i = cell->stack; i < cell->stack + cell->stacks; i++) {
            less -= s_make.stacks[i].count[0];
        }
        cell->unused = items - cell->stacks + less / 40 < items * 0.35f; /* 40 triangles: the GE needs as long as the CPU for one of the items, and has more time */
        n += cell->unused;
    }
    return n;
}

/* gives the stacks their places from `to` on; returns the bytes */
static int lod_layout(uint32_t to, int forms)
{
    uint32_t at = to;
    int i, form;

    for (i = 0; i < s_make.stackCount; i++) {
        Stack *s = &s_make.stacks[i];
        const int size = s->kind & LOD_WIDE_KIND ? sizeof(LodWide) : sizeof(LodVertex), pairs = s->count[0] / 2;

        for (form = 0; form < 2; form++) {
            if (form && (forms < 2 || s->kind & 1 || s->count[1] * 8 > s->count[0] * 7)) { /* not worth a second one */
                s->at[1] = s->at[0], s->count[1] = s->count[0];
                continue;
            }
            s->at[form] = at;
            at += s->count[form] * 3 * size;
        }
        /* a number that has no divisor in common with the pairs, about 0.618 of them */
        for (s->step = pairs * 5 / 8 + 1; pairs > 1; s->step++) {
            int a = pairs, b = s->step;

            while (b) {
                const int c = a % b;

                a = b, b = c;
            }
            if (a == 1) {
                break;
            }
        }
    }
    return at - to;
}

GfxMapPacket *gfx_lod_packets(int count)
{
    lod_free(&s_lod.temporary);
    return lod_block(count * sizeof(GfxMapPacket), PSP_SMEM_High, &s_lod.temporary);
}

/* packets: those of all objects of the map, from gfx_lod_packets. Returns 1 if gfx_map_lod has them in cells now */
int gfx_lod_make(const void *map, unsigned int key, const GfxMapPacket *packets, int count)
{
    static const float s_grids[][2] = { { 0.3f, 0.9f }, { 0.5f, 0 }, { 0.8f, 0 } };
    uint32_t time[5];
    int i, bytes = 0, free = sceKernelMaxFreeMemSize(), forms = 0, made = 0, same = 0, try, all;
    const Node **nodes;
    uint16_t *cellOf;
    uint8_t *work, *to;
    SceUID lists = 0;

    key ^= (unsigned)TkGetNowEventJumpId() << 20;
    s_lod.refused = map, s_lod.refusedKey = key; /* so it is if anything fails */
    if (!packets || !count) {
        goto out;
    }
    vu1_late();
    ge_sync();
    time[0] = sceKernelGetSystemTimeLow();
    nodes = lod_block(count * (sizeof *nodes * 2 + 2 + sizeof(GfxMapPacket)) + LOD_STACKS * sizeof(Stack) + 192, PSP_SMEM_High, &lists);
    if (!nodes) {
        goto out;
    }
    s_make.packets = (GfxMapPacket *)(((uintptr_t)(nodes + count) + 63) & ~63);
    s_make.nodes = (const Node **)(s_make.packets + count);
    s_make.stacks = (Stack *)(s_make.nodes + count);
    cellOf = (uint16_t *)(s_make.stacks + LOD_STACKS);
    s_keepLists = 1;
    for (i = 0; i < count; i++) {
        uint32_t *p = packets[i].packet;
        const uint32_t number = p[9] - 1;

        nodes[i] = number < (uint32_t)s_nodeCount && s_nodes[number].packet == p ? &s_nodes[number] : make_node(p, packets[i].quadwords * 4);
    }
    s_keepLists = 0;
    if (!lod_cells(packets, nodes, count, 40, cellOf) && !lod_cells(packets, nodes, count, 80, cellOf)) {
        goto out;
    }
    lod_boxes();
    time[1] = sceKernelGetSystemTimeLow();
    s_make.cornersMost = s_make.triangles * 3 / 2 < 60000 ? s_make.triangles * 3 / 2 + 16 : 60000;
    work = lod_block(HASH * 2 + s_make.cornersMost * (sizeof(Corner) + 6) + s_make.triangles * 6 + 64, PSP_SMEM_High, &s_lod.work);
    if (!work) {
        goto out;
    }
    s_make.corners = (Corner *)work;
    s_make.hash = (uint16_t *)(s_make.corners + s_make.cornersMost);
    s_make.next = s_make.hash + HASH, s_make.join[0] = s_make.next + s_make.cornersMost, s_make.join[1] = s_make.join[0] + s_make.cornersMost;
    s_make.of = s_make.join[1] + s_make.cornersMost;
    if (!lod_corners()) {
        goto out;
    }
    time[2] = sceKernelGetSystemTimeLow();
    for (try = 0; try < (int)(sizeof s_grids / sizeof *s_grids) && !made; try++) {
        int rest;

        forms = s_grids[try][1] > 0 ? 2 : 1;
        for (i = 0; i < forms; i++) {
            lod_join(s_make.join[i], s_grids[try][i]);
        }
        time[3] = sceKernelGetSystemTimeLow();
        for (i = 0; i < s_make.cellCount; i++) { /* another grid, other stacks */
            s_make.cells[i].unused = 0;
        }
        if (!lod_triangles(0, forms)) {
            goto out;
        }
        same = lod_worthless();
        if (same && !lod_triangles(0, forms)) {
            goto out;
        }
        if (!s_make.stackCount) {
            break;
        }
        rest = count * sizeof(GfxMapPacket) + s_make.cellCount * (sizeof(Item) + sizeof(GfxMapCell) + 4) + s_make.stackCount * sizeof(Stack) + 64;
        bytes = lod_layout(0, forms);
        if (bytes > LOD_MOST || free - rest - bytes < LOD_REST || !(to = lod_block(rest + bytes, PSP_SMEM_Low, &s_lod.block))) {
            continue;
        }
        gfx_map_lod.packets = memcpy(to, s_make.packets, count * sizeof(GfxMapPacket));
        to += count * sizeof(GfxMapPacket);
        gfx_map_lod.boxes = memcpy(to, s_make.boxes, s_make.cellCount * sizeof(Item));
        to += s_make.cellCount * sizeof(Item);
        for (i = 0; i < s_make.cellCount; i++) {
            s_make.cells[i].lod = s_make.cells[i].unused ? 0 : s_make.cells[i].lod;
        }
        gfx_map_lod.cells = memcpy(to, s_make.cells, s_make.cellCount * sizeof(GfxMapCell));
        to += s_make.cellCount * sizeof(GfxMapCell);
        s_stacks = (Stack *)to;
        to += s_make.stackCount * sizeof(Stack);
        gfx_map_lod.how = to, gfx_map_lod.still = to + s_make.cellCount, s_lodFade = to + s_make.cellCount * 2, s_lodThin = to + s_make.cellCount * 3;
        memset(to, 0, s_make.cellCount * 4);
        to = (uint8_t *)(((uintptr_t)to + s_make.cellCount * 4 + 15) & ~15);
        lod_layout((uint32_t)to, forms);
        lod_triangles(to, forms);
        cache_out(to, bytes);
        memcpy(s_stacks, s_make.stacks, s_make.stackCount * sizeof(Stack));
        memcpy(s_lodAt, s_make.at, sizeof s_lodAt), s_lodSize = s_make.unit * 32768;
        gfx_map_lod.cellCount = s_make.cellCount;
        s_lod.map = map, s_lod.key = key, s_lod.used = ge_frame, s_lod.number = ((const uint32_t *)gfx_map_lod.packets[0].packet)[9];
        s_lod.refused = 0;
        made = 1;
    }
    for (i = all = 0; i < s_make.cellCount; i++) {
        all += s_make.cells[i].lod && !s_make.cells[i].unused;
    }
    host_log("distant map: room %d, %d packets, %d of %d cells, %d triangles with %d corners, %d stacks, %d KB; ms: lists %d, corners %d, joining %d, writing %d%s\n", TkGetNowEventJumpId(), count, all, s_make.cellCount,
             s_make.triangles, s_make.cornerCount, s_make.stackCount, bytes >> 10, (int)(time[1] - time[0]) / 1000, (int)(time[2] - time[1]) / 1000, (int)(time[3] - time[2]) / 1000,
             (int)(sceKernelGetSystemTimeLow() - time[3]) / 1000, made ? "" : s_make.stackCount ? ", no room" : ", not worth it");
out:
    s_keepLists = 0;
    lod_free(&s_lod.work), lod_free(&lists), lod_free(&s_lod.temporary);
    return made;
}

/* ---- drawing it */

/* How the cells of this pass are to be drawn: gfx_map_lod.how, 0 = not in the picture, 1 = their packets, 2, 3 = one of the other forms. first, end: the cells;
 * matrix, constants: of their object */
void gfx_lod_see(const void *matrix, const unsigned int constants[4], int first, int end)
{
    static Seen seen[LOD_CELLS];
    const Item *boxes = (const Item *)gfx_map_lod.boxes;
    uint8_t *how = gfx_map_lod.how;
    float scale, wide;
    int i, n;

    gfx_map_matrix(matrix);
    memcpy(vu1_mem[5], constants, 16);
    s_entry = 0;
    if (s_program != 2 || gfx_skip) {
        memset(how + first, 1, end - first);
        return;
    }
    node_begin(gfx_map_lod.packets[gfx_map_lod.cells[first].first].packet);
    s_tint = 0;
    if (s_lateTint == 2) { /* only the packets' vertices can get other colors by the CPU */
        memset(how + first, 1, end - first);
        return;
    }
    vu1_waits = 1;
    memset(how + first, 0x80, end - first);
    wide = s_map.length[0] / s_map.length[4];
    wide = wide * wide - 65536 > 1 ? sqrtf(wide * wide - 65536) : 1;
    scale = 512 / (wide * s_map.length[4]);
    n = items_seen(boxes + first, boxes + end, s_map.edgeSize, seen);
    for (i = 0; i < n; i++) {
        const int c = seen[i].item - boxes, vegetation = gfx_map_lod.cells[c].lod == 2, set = gfx_lod[vegetation ? LOD_VEGETATION : LOD_MESH];
        const float end = vegetation ? sight(0) : 1e30f, from = fminf(s_lodFrom[set], end * 0.8f), away = (seen[i].near + s_near) * scale;
        int still = 0;

        s_lodSeen[c].near = seen[i].near, s_lodSeen[c].far = seen[i].far;
        if (away < (s_lodWas[c] ? from * 0.96f : from)) {
            s_lodWas[c] = 0;
            how[c] = 1;
            if (vegetation && away > from * 0.7f) { /* the wind gets weaker */
                still = 1 + (int)((away / from - 0.7f) * 10);
                still = still > 3 ? 3 : still;
            }
        } else {
            s_lodWas[c] = 1;
            how[c] = away < from * 3 || !set ? 2 : 3;
            if (vegetation) {
                const float past = (away - end * 0.8f) / (end * 0.2f), left = set ? from * 1.5f / away : 1;

                s_lodFade[c] = past <= 0 ? 255 : past >= 1 ? 0 : (int)(255 * (1 - past));
                s_lodThin[c] = left > 1 ? 255 : left < 0.25f ? 64 : (int)(255 * left);
            } else {
                s_lodFade[c] = s_lodThin[c] = 255;
            }
        }
        gfx_map_lod.still[c] = still;
    }
#ifdef EDGE_CHECK
    edge_rejected = 6;
    for (i = first; i < end; i++) {
        const GfxMapPacket *p = gfx_map_lod.packets + gfx_map_lod.cells[i].first, *const last = p + gfx_map_lod.cells[i].count;

        for (; gfx_map_lod.cells[i].lod && how[i] == 0x80 && p < last; p++) {
            vu1_node((uint32_t *)p->packet, p->quadwords);
        }
    }
    edge_rejected = 0;
#endif
    for (i = first; i < end; i++) {
        how[i] = how[i] == 0x80 ? 0 : how[i];
    }
}

/* a cell in its other form */
void gfx_lod_draw(int number)
{
    const GfxMapCell *cell = &gfx_map_lod.cells[number];
    const int form = gfx_map_lod.how[number] - 2;
    const Stack *s = &s_stacks[cell->stack], *end = s + cell->stacks;
    const Vec *f;
    const float near = s_lodSeen[number].near > 0 ? s_lodSeen[number].near : 0, far = s_lodSeen[number].far;
    int bent = 0, last = -1;

    if (vu1_changed) {
        node_begin(gfx_map_lod.packets[cell->first].packet);
    }
    s_tint = s_lateTint;
    f = vec(3);
    if (f->y > 0 && 255 + (far + s_near) * f->x < f->y) {
        bent = 1;
        if (255 + (near + s_near) * f->x >= f->y) {
            if (s_overFogs == 64) {
                late_draw();
            }
            bent = s_overFogs + 2;
            s_overFog[s_overFogs].near = near + s_near, s_overFog[s_overFogs++].far = far + s_near;
        }
    }
    vu1_waits = 1;
    for (; s < end; s++) {
        const int n = s->state, vegetation = s->kind & 1, fade = vegetation ? s_lodFade[number] : 255, may0 = s_mayWait[n];
        int count = vegetation && s_lodThin[number] < 255 ? ((s->count[0] * s_lodThin[number] + 255) >> 9) * 2 : s->count[form], may = may0, bending;

        if (!count || !fade) {
            continue;
        }
        if (!(may & 1)) { /* nobody has drawn with it yet, or it can not wait */
            ge_reserve(0);
            node_state(BOTH);
            if (!ge_map_stays()) {
                s_state = 0;
            }
            set_state(&s_states[n]);
            ge_drawn();
            may = s_mayWait[n];
            if (!(may & 1)) {
                if (s_states[n].draw != NOTHING) {
                    gfx_note("a distant part of the map with a state that can not wait, PRIM", s_states[n].prim);
                }
                continue;
            }
        }
        last = n;
        bending = may & 2 ? bent : 0;
        count |= s->kind & LOD_WIDE_KIND ? 0x8000 : 0;
        if (may & 8 || fade < 255 || bending > 1) {
            if (s_overCount == OVER) {
                late_draw();
                bent = bent > 1 ? 0 : bent, bending = bending > 1 ? 0 : bending;
            }
            s_over[s_overCount++] = (Over){ .at = s->at[form] | 3, .triangles = count, .wind = fade, .fog = bending, .state = n, .side = s->side };
        } else {
            late_add(n, s->side | bending << 1, (Late){ .at = s->at[form] | 3, .triangles = count });
        }
    }
    if (last >= 0) {
        s_lateGiven = last;
    }
    s_tint = 0;
}
