/* The short form of the map's packets: made once while the room loads (game/src/game/yi/port_map.c). It takes a quarter less memory, and the GE reads its vertices
 * sooner. A batch is
 *   SHORT | the packet's word 4 << 20 | GS registers << 16 | words of all of it;  PRIM | form << 11 | vertices << 16 | different vertices, 0 = no index << 24
 *   with registers: their numbers, a byte each; the value of each one, but for a 0 in PRIM
 *   form OLD: what is behind the header in gfx_vu1.c (DONE...)
 *   form SMALL, SMALL_MOVES: the middle, 3 int16 and whether there is an index; how far the texture moves (SMALL_MOVES only); the index, a byte for each
 *   vertex, then the different vertices; or only all vertices
 *   form SMALL_SHINE: as SMALL, of reflections (entry 2): a vertex has its color and then its normal, as in ShineVertex
 * Small places have the grid of all others (MAP_GRID) around the middle, and a few middles do for a whole map: the GE needs a matrix for each. What lies too far
 * away from one keeps the old form. The index takes a tenth less again, but the GE needs 53 cycles more for a vertex with one: it is only for
 * tests and for a memory that is too small otherwise. */
#define SHORT ((uint32_t)MAP_SHORT << 24)
enum { OLD, SMALL, SMALL_MOVES, SMALL_SHINE };
typedef struct { uint32_t uv, c; int16_t p[3], end; } SmallVertex;
#define SMALL_TYPE (GU_TEXTURE_16BIT | GU_COLOR_8888 | GU_VERTEX_16BIT | GU_TRANSFORM_3D)
#define MIDDLES 63
#define INDEX_BYTES(n) (((n) + 3) & ~3)
int gfx_map_short;     /* 0 = the packets stay as they are, as on a PSP with 64 MB, 1 = without an index, 2 = with one */

static inline int is_short(uint32_t code) { return code >> 24 == SHORT >> 24; }
static inline int short_form(const uint32_t *q) { return q[1] >> 11 & 3; }
static inline int short_count(const uint32_t *q) { return q[1] >> 16 & 0xFF; }

/* what is behind the registers; p: gets the ten quadwords of the header as the packet had them, without what nobody reads */
static const uint32_t *short_header(const uint32_t *q, uint32_t *p)
{
    const int registers = q[0] >> 16 & 7, triangles = short_count(q) / 3;
    const uint32_t *from = q + 2;
    uint32_t numbers;
    int i;

    memset(p, 0, 160);
    p[0] = triangles, p[1] = 10, p[4] = q[0] >> 20 & 7;
    p[32] = 0x8000 | triangles, p[33] = 0x90004000 | (q[1] & 0x7FF) << 15, p[34] = 0x12412412, p[35] = 4;
    if (registers) {
        p[8] = registers, p[9] = 0x10000000, p[10] = 14;
        numbers = *from++;
        for (i = 0; i < registers; i++, numbers >>= 8) {
            p[14 + i * 4] = numbers & 0xFF;
            if (numbers & 0xFF) {
                p[12 + i * 4] = from[0], p[13 + i * 4] = from[1];
                from += 2;
            }
        }
    }
    return from;
}

typedef struct { const uint8_t *index; const SmallVertex *v; const int16_t *at, *by; int n, different; } Small;

/* d: what is behind the registers of batch q */
static Small small_of(const uint32_t *q, const uint32_t *d)
{
    const int n = short_count(q), moves = short_form(q) == SMALL_MOVES, different = q[1] >> 24;
    const uint8_t *index = (const uint8_t *)(d + 2 + moves);

    return (Small){ different ? index : 0, (const SmallVertex *)(index + (different ? INDEX_BYTES(n) : 0)), (const int16_t *)d, (const int16_t *)(d + 2), n, different ? different : n };
}

/* from number `first` on; index: 0 = there is none */
static void small_vertices(MapVertex *o, const SmallVertex *v, const uint8_t *index, int first, const int16_t *at, int count)
{
    const Vec middle = { at[0], at[1], at[2], 0 };

    __asm__ volatile("lv.q C730, 0(%0)" : : "r"(&middle) : "memory");
    for (count += first; first < count; first++, o++) {
        const SmallVertex *from = v + (index ? index[first] : first);
        const uint32_t uv = from->uv, c = from->c;

        ((uint32_t *)o)[0] = uv, o->c = c;
        __asm__ volatile("lv.s S710, 8(%0)\n\tlv.s S711, 12(%0)\n\tvs2i.p C720, C710\n\tvi2f.t C720, C720, 24\n\tvadd.t C720, C720, C730\n\t"
                         "sv.s S720, 8(%1)\n\tsv.s S721, 12(%1)\n\tsv.s S722, 16(%1)" : : "r"(from), "r"(o) : "memory");
    }
}
_Static_assert(MAP_GRID == 1 << 8, "the 24 of vi2f and vf2iz");

static Box small_box(const Small *s)
{
    const float unit = 1.0f / MAP_GRID;
    int lo[3] = { 32767, 32767, 32767 }, hi[3] = { -32768, -32768, -32768 }, i, k;
    float a[3], b[3];

    for (i = 0; i < s->different; i++) {
        for (k = 0; k < 3; k++) {
            const int p = s->v[i].p[k];

            lo[k] = p < lo[k] ? p : lo[k], hi[k] = p > hi[k] ? p : hi[k];
        }
    }
    for (k = 0; k < 3; k++) {
        a[k] = s->at[k] + lo[k] * unit, b[k] = s->at[k] + hi[k] * unit;
    }
    return box_of(a, b);
}

/* ---- making it */

static int16_t s_packMiddles[MIDDLES][3];
static int s_packCount;
static uint32_t s_packWords[4]; /* for the log: before, after; vertices, different ones */
static uint32_t s_packStart;

/* A middle for places from lo to hi, one that is used already if there is one. Returns 0 if it is too large */
static const int16_t *pack_middle(const int *lo, const int *hi)
{
    static const int steps[] = { 128, 1 };
    int i, k, try;

    for (i = 0; i < s_packCount; i++) {
        for (k = 0; k < 3 && hi[k] - s_packMiddles[i][k] * MAP_GRID <= 32767 && lo[k] - s_packMiddles[i][k] * MAP_GRID >= -32767; k++) {
        }
        if (k == 3) {
            return s_packMiddles[i];
        }
    }
    for (try = 0; try < 2 && s_packCount < MIDDLES; try++) {
        for (k = 0; k < 3; k++) {
            const int step = steps[try], at = (int)floorf((lo[k] + hi[k]) * 0.5f / (step * MAP_GRID) + 0.5f) * step;

            if (at > 32767 || at < -32767 || hi[k] - at * MAP_GRID > 32767 || lo[k] - at * MAP_GRID < -32767) {
                break;
            }
            s_packMiddles[s_packCount][k] = at;
        }
        if (k == 3) {
            return s_packMiddles[s_packCount++];
        }
    }
    return 0;
}

/* the numbers of n vertices' different ones; number: where these are. Returns how many */
static int pack_index(const MapVertex *v, int n, uint8_t *of, uint8_t *number)
{
    static uint8_t first[256], next[256];
    int i, k, count = 0;

    memset(first, 0xFF, sizeof first); /* 255 = none: there are 255 vertices at most, and the last one's number is 254 */
    for (i = 0; i < n; i++) {
        const uint32_t *w = (const uint32_t *)&v[i];
        const unsigned hash = (w[0] * 31 ^ w[1] ^ w[2] * 7 ^ w[3] * 13 ^ w[4]) * 0x9E3779B1u >> 24;

        for (k = first[hash]; k != 255 && memcmp(&v[number[k]], w, sizeof *v); k = next[k]) {
        }
        if (k == 255) {
            k = count++;
            number[k] = i;
            next[k] = first[hash], first[hash] = k;
        }
        of[i] = k;
    }
    return count;
}

/* d: a batch of n MapVertex. Returns the end of its small form from `to` on, 0 = it does not fit. to lies so far before d that it never gets to a vertex
 * that is still to be read, but for the index: for that they are copied */
static uint32_t *pack_small(uint32_t *to, const uint32_t *d, int n, int moves, int *different)
{
    static uint8_t number[256], of[256];
    const MapVertex *v = (const MapVertex *)(d + 7);
    const int16_t *middle;
    const uint32_t by = d[7 + n * 5];
    Vec least, most, at;
    int lo[3], hi[3], i, k, count = 0;
    SmallVertex *o;

    __asm__ volatile("lv.s S710, 8(%0)\n\tlv.s S711, 12(%0)\n\tlv.s S712, 16(%0)\n\tvmov.t C720, C710" : : "r"(v) : "memory");
    for (i = 1; i < n; i++) {
        __asm__ volatile("lv.s S730, 8(%0)\n\tlv.s S731, 12(%0)\n\tlv.s S732, 16(%0)\n\tvmin.t C710, C710, C730\n\tvmax.t C720, C720, C730" : : "r"(v + i) : "memory");
    }
    __asm__ volatile("sv.q C710, 0(%0)\n\tsv.q C720, 0(%1)" : : "r"(&least), "r"(&most) : "memory");
    for (k = 0; k < 3; k++) {
        const float a = (&least.x)[k], b = (&most.x)[k];

        if (!(a > -65536 && b < 65536)) {
            return 0;
        }
        lo[k] = (int)(a * MAP_GRID), hi[k] = (int)(b * MAP_GRID);
    }
    middle = pack_middle(lo, hi);
    if (!middle) {
        return 0;
    }
    at = (Vec){ middle[0], middle[1], middle[2], 0 };
    if (gfx_map_short > 1) {
        v = memcpy(s_from, v, n * sizeof *v);
        *different = count = pack_index(v, n, of, number);
    }
    to[0] = (uint16_t)middle[0] | (uint32_t)(uint16_t)middle[1] << 16, to[1] = (uint16_t)middle[2] | (count != 0) << 16;
    to += 2;
    if (moves) {
        *to++ = by;
    }
    if (count) {
        memset(of + n, 0, INDEX_BYTES(n) - n);
        memcpy(to, of, INDEX_BYTES(n));
        to += INDEX_BYTES(n) / 4;
        n = count;
    }
    __asm__ volatile("lv.q C710, 0(%0)\n\tvzero.s S723" : : "r"(&at) : "memory");
    for (i = 0, o = (SmallVertex *)to; i < n; i++, o++) {
        const MapVertex *from = count ? &v[number[i]] : &v[i];
        const uint32_t uv = *(const uint32_t *)from, c = from->c;

        __asm__ volatile("lv.s S730, 8(%0)\n\tlv.s S731, 12(%0)\n\tlv.s S732, 16(%0)\n\tvsub.t C730, C730, C710\n\tvf2iz.t C720, C730, 24\n\tvi2s.q C730, C720\n\t"
                         "sv.s S730, 8(%1)\n\tsv.s S731, 12(%1)" : : "r"(from), "r"(o) : "memory");
        o->uv = uv, o->c = c;
    }
    return (uint32_t *)o;
}

static int old_words(const uint32_t *d)
{
    const int n = d[0] & 0xFF, kind = d[0] >> 24;

    return kind == DONE_MORPH >> 24 ? 11 + n * 8 : kind == DONE_BLEND >> 24 ? 8 + n * 6
         : 7 + n * 5 + (kind == DONE_COLORS >> 24 || kind == DONE_PLACES >> 24 ? n : kind == DONE_MOVES >> 24 ? 1 : 0);
}

/* b: a batch behind its first VIF code, already converted. Returns the end of its short form from `to` on, which is before b; 0 = it has none */
static uint32_t *pack_batch(uint32_t *to, const uint32_t *b)
{
    const uint32_t *d = b + 40;
    const int n = d[0] & 0xFF, kind = d[0] >> 24, registers = registers_of(b), prim = b[33] >> 15 & 0x7FF, morph = b[4];
    const int small = kind == DONE >> 24 || kind == DONE_PLAIN >> 24 || kind == DONE_MOVES >> 24 || kind == DONE_SHINE >> 24;
    uint32_t *o = to + 2, *end = 0, numbers = 0;
    int i, different = 0;

    if (!n || n % 3 || registers > 4 || (registers && (b[9] != 0x10000000 || b[10] != 14))) {
        return 0;
    }
    for (i = 0; i < registers; i++) {
        const uint32_t *r = b + 12 + i * 4;

        if (r[2] > 0xFF || (!r[2] && (r[0] | r[1]))) {
            return 0;
        }
        numbers |= r[2] << i * 8;
    }
    if (registers) { /* never more than what is read: 3 words from word 1 on, and the first register is in word 12 */
        *o++ = numbers;
        for (i = 0; i < registers; i++) {
            if (b[14 + i * 4]) {
                const uint32_t lo = b[12 + i * 4], hi = b[13 + i * 4];

                *o++ = lo, *o++ = hi;
            }
        }
    }
    if (small) {
        end = pack_small(o, d, n, kind == DONE_MOVES >> 24, &different);
    }
    to[1] = prim | (uint32_t)(!end ? OLD : kind == DONE_MOVES >> 24 ? SMALL_MOVES : kind == DONE_SHINE >> 24 ? SMALL_SHINE : SMALL) << 11 | n << 16 | (uint32_t)different << 24;
    if (!end) {
        const int words = old_words(d);

        memmove(o, d, words * 4);
        end = o + words;
    }
    to[0] = SHORT | morph << 20 | registers << 16 | (end - to);
    s_packWords[2] += n, s_packWords[3] += different ? different : n;
    return end;
}

int gfx_map_little(void) { return host_small() || gfx_map_short > 1; }

int gfx_map_pack_begin(void) /* 0 = the packets stay as they are */
{
    s_packCount = 0, s_packStart = sceKernelGetSystemTimeLow();
    memset(s_packWords, 0, sizeof s_packWords);
    return gfx_map_short;
}

void gfx_map_pack_end(void)
{
    host_log("map: packets %u -> %u KB, %u of %u vertices, %d middles, %u ms\n", (unsigned)s_packWords[0] >> 8, (unsigned)s_packWords[1] >> 8, (unsigned)s_packWords[3],
             (unsigned)s_packWords[2], s_packCount, (unsigned)(sceKernelGetSystemTimeLow() - s_packStart) / 1000);
}

/* A packet moves to `to`, which is not behind it, and gets shorter there. Returns its quadwords. */
int gfx_map_pack(void *to, void *packet, int quadwords)
{
    uint32_t *p = packet, *o = to, *from = p, *const end = p + quadwords * 4;
    const int entry = s_entry, shine = p[0] == 0x11000000 && p[1] == 0x14000002 && p[2] == 0x01000101;
    const int head = (shine || (p[0] == 0x11000000 && (p[1] == 0x14000000 || p[2] == 0x14000000))) && p[3] == 0x05000000 && p[4] == 0x30000000;
    int last = 0;

    while (head && from < end && from <= p + 22 && *from != 0x6C0A8000) { /* the first batch is at word 22 or, without registers before it, 11 */
        from++;
    }
    if (!head || quadwords < 6 || from > p + 22 || from == end) { /* goes another way */
        memmove(to, packet, quadwords * 16);
        return quadwords;
    }
    memmove(o, p, (from - p) * 4);
    o += from - p;
    s_entry = shine ? 2 : 0;
    while (from < end) {
        uint32_t *done = 0;
        int total = 0;

        if (!*from || *from == 0x11000000) {
            last |= *from++ != 0;
            continue;
        }
        if (*from == 0x6C0A8000 && (total = converted(from + 1, end - from - 1))) {
            done = pack_batch(o, from + 1);
        }
        if (!done) { /* the rest as it is */
            memmove(o, from, (end - from) * 4);
            o += end - from;
            last = 0;
            break;
        }
        o = done;
        from += 1 + total;
    }
    s_entry = entry;
    if (last) {
        *o++ = 0x11000000;
    }
    while ((o - (uint32_t *)to) & 3) {
        *o++ = 0;
    }
    cache_out(to, (o - (uint32_t *)to) * 4);
    s_packWords[0] += quadwords * 4, s_packWords[1] += o - (uint32_t *)to;
    return (o - (uint32_t *)to) >> 2;
}
