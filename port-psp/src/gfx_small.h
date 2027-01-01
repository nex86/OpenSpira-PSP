/* Smaller copies of a texture, each half as wide and high as the one before. The GE takes the one that fits the distance: far surfaces look the
 * same or calmer, and it reads much less from the memory that it shares with the CPU (room 243 with textures of 8 x 8: 40 instead of 55 ms).
 * Everything in the GE's swizzled layout, blocks of 16 bytes x 8 rows. Included by gfx_mem.c and tests/small_test.c. */
#include <string.h>
#define SMALLER 4 /* at most */

typedef struct { uint8_t *data; int w, h, stride; } Level; /* stride: bytes */

/* the k-th smaller one of a texture of which needW x needH pixels are there; returns its bytes */
static uint32_t level_of(int needW, int needH, int bits, int k, Level *l)
{
    l->w = needW >> k, l->h = needH >> k;
    l->stride = ((l->w * bits + 7) / 8 + 15) & ~15;
    return l->stride * ((l->h + 7) & ~7);
}

/* how many there can be, and the bytes for all of them */
static int levels_of(int needW, int needH, int bits, uint32_t *bytes)
{
    Level l;
    int k = 0;

    for (*bytes = 0; k < SMALLER && !(needW >> k & 1) && !(needH >> k & 1) && needW >> (k + 1) >= 8 && needH >> (k + 1) >= 8; k++) {
        *bytes += level_of(needW, needH, bits, k + 1, &l);
    }
    *bytes = (*bytes + 63) & ~63;
    return k;
}

/* Which of four colors is nearest to their middle, the first one of equals? key: how bright and how solid each color of the palette is. */
static inline unsigned middle_of(const uint8_t *key, unsigned a, unsigned b, unsigned c, unsigned d)
{
    const int k0 = key[a] * 4, k1 = key[b] * 4, k2 = key[c] * 4, k3 = key[d] * 4, sum = (k0 + k1 + k2 + k3) >> 2;
    int m, n; /* how far, and in the lowest two bits which one */

#define FAR(k, i) ((k - sum < 0 ? sum - k : k - sum) << 2 | (i))
    m = FAR(k0, 0), n = FAR(k1, 1), m = n < m ? n : m;
    n = FAR(k2, 2), m = n < m ? n : m;
    n = FAR(k3, 3), m = n < m ? n : m;
#undef FAR
    return (a | b << 8 | c << 16 | d << 24) >> (m & 3) * 8 & 255;
}

/* The parts of a figure lie as islands on one color. That must not get into them: half a face ends there, and a line would go down its middle. So that color, `bare`,
 * only stays where there is nothing else; if it is clear (holes in hair and cloth), also with one of four pixels. */
typedef struct { int color, clear; } Bare; /* color: its number in the palette, -1 = there is none */

static __attribute__((noinline)) unsigned not_bare(const uint8_t *key, const Bare *bare, unsigned a, unsigned b, unsigned c, unsigned d)
{
    const unsigned no = bare->color;
    const int n = (a == no) + (b == no) + (c == no) + (d == no);
    const unsigned other = a != no ? a : b != no ? b : c != no ? c : d;

    return n > (bare->clear ? 2 : 3) ? no : middle_of(key, a == no ? other : a, b == no ? other : b, c == no ? other : c, d == no ? other : d);
}

static inline __attribute__((always_inline)) unsigned smaller_of(const uint8_t *key, const Bare *bare, unsigned a, unsigned b, unsigned c, unsigned d)
{
    const int no = bare->color;

    return (int)a == no || (int)b == no || (int)c == no || (int)d == no ? not_bare(key, bare, a, b, c, d) : middle_of(key, a, b, c, d);
}

/* one pixel */
static inline __attribute__((always_inline)) uint8_t *level_at(const Level *l, int bits, int x, int y)
{
    const int b = x * bits >> 3;

    return l->data + (y >> 3) * l->stride * 8 + (b >> 4) * 128 + (y & 7) * 16 + (b & 15);
}

static inline __attribute__((always_inline)) unsigned level_pixel(const Level *l, int bits, int x, int y)
{
    const uint8_t *p = level_at(l, bits, x, y);

    return bits == 8 ? *p : bits == 4 ? *p >> (x & 1) * 4 & 15 : *(const uint16_t *)p;
}

static inline void put_level(const Level *l, int bits, int x, int y, unsigned v)
{
    uint8_t *p = level_at(l, bits, x, y);

    if (bits == 8) {
        *p = v;
    } else if (bits == 4) {
        *p = x & 1 ? (*p & 15) | v << 4 : (*p & 0xF0) | v;
    } else {
        *(uint16_t *)p = v;
    }
}

/* a row, one byte for each pixel; a whole block of the layout at a time, so up to 31 more than there are */
static inline void level_row(const Level *l, int bits, int y, uint8_t *row)
{
    const uint32_t *p = (const uint32_t *)(l->data + (y >> 3) * l->stride * 8 + (y & 7) * 16);
    uint32_t *o = (uint32_t *)row;
    int i, n;

    for (n = l->stride >> 4; n > 0; n--, p += 32) {
        for (i = 0; i < 4; i++) {
            const uint32_t v = p[i], a = v & 0x0F0F0F0F, b = v >> 4 & 0x0F0F0F0F;

            if (bits == 8) {
                *o++ = v;
            } else {
                *o++ = (a & 255) | (b & 255) << 8 | (a & 0xFF00) << 8 | (b & 0xFF00) << 16;
                *o++ = (a >> 16 & 255) | (b >> 16 & 255) << 8 | (a >> 8 & 0xFF0000) | (b & 0xFF000000);
            }
        }
    }
}

/* The islands get one pixel larger, for the GE's filter reads half a pixel beside them. Not into a clear color: hair would get thick. */
static void grow_islands(const Level *l, int bits, const Bare *bare)
{
    static uint32_t rows[3][138]; /* as they were: the one above, this one, the one below */
    const unsigned no = bare->color;
    const uint32_t all = no * 0x01010101;
    uint8_t *up = (uint8_t *)(rows[0] + 1), *now = (uint8_t *)(rows[1] + 1), *low = (uint8_t *)(rows[2] + 1), *next;
    int x, y, i;

    if (bare->color < 0 || bare->clear || l->w > 512) {
        return;
    }
    memset(rows, no, sizeof rows);
    level_row(l, bits, 0, low);
    low[l->w] = no;
    for (y = 0; y < l->h; y++) {
        next = up, up = now, now = low, low = next;
        if (y + 1 < l->h) {
            level_row(l, bits, y + 1, low);
            low[l->w] = no;
        } else {
            memset(low, no, l->w);
        }
        for (x = 0; x < l->w; x += 4) {
            const uint32_t other = *(const uint32_t *)(now + x) ^ all;

            if (!((other - 0x01010101) & ~other & 0x80808080) /* none of the four is bare, or all around them is */
                || (!other && *(const uint32_t *)(up + x) == all && *(const uint32_t *)(low + x) == all && now[x - 1] == no && now[x + 4] == no)) {
                continue;
            }
            for (i = x; i < x + 4 && i < l->w; i++) {
                if (now[i] == no) {
                    const unsigned v = now[i - 1] != no ? now[i - 1] : now[i + 1] != no ? now[i + 1] : up[i] != no ? up[i] : low[i];

                    if (v != no) {
                        put_level(l, bits, i, y, v);
                    }
                }
            }
        }
    }
}

/* The borders of the smaller copies of the ground: next to it lies another texture, which goes on where this one ends. Each of their pixels is the one of the
 * large texture's border there that is nearest to the middle of them, so both sides of the seam look the same. to: its smaller ones, n of them */
static void make_borders(const Level *to, int n, const Level *whole, int bits, const uint32_t *colors)
{
    const int much = 1 << n; /* a piece of the border that is one pixel of the smallest one */
    int side, at, i, j, k;

    for (side = 0; side < 4; side++) {
        const int count = side < 2 ? whole->h : whole->w, last = (side < 2 ? whole->w : whole->h) - 1;

        for (at = 0; at + much <= count; at += much) {
            unsigned v[2 << SMALLER];
            uint32_t c[2 << SMALLER], rb[2 << SMALLER], ga[2 << SMALLER]; /* the sums of two channels */

            for (j = 0; j < much * 2; j++) { /* two rows of the border */
                const int along = at + (j >> 1), deep = side & 1 ? last - (j & 1) : j & 1;
                uint32_t e;

                v[j] = side < 2 ? level_pixel(whole, bits, deep, along) : level_pixel(whole, bits, along, deep);
                e = bits < 16 ? colors[v[j]] : (v[j] & 31) << 3 | (v[j] >> 5 & 31) << 11 | (v[j] >> 10 & 31) << 19 | (v[j] >> 15) * 0xFF000000u;
                c[j] = e;
                rb[j] = e & 0x00FF00FF, ga[j] = e >> 8 & 0x00FF00FF;
            }
            for (i = 0; i < much; i++) {
                rb[i] = rb[i * 2] + rb[i * 2 + 1], ga[i] = ga[i * 2] + ga[i * 2 + 1];
            }
            for (k = 1; k <= n; k++) {
                const Level *l = to + k - 1;

                for (i = 0; i < much >> k; i++) {
                    const int first = i << (k + 1), end = first + (2 << k), pixel = (at >> k) + i;
                    int r, g, b, a, best = 0x7FFFFFFF;
                    unsigned take = v[first];

                    rb[i] = rb[i * 2] + rb[i * 2 + 1], ga[i] = ga[i * 2] + ga[i * 2 + 1];
                    r = (rb[i] & 0xFFFF) >> (k + 1), g = (ga[i] & 0xFFFF) >> (k + 1), b = rb[i] >> (17 + k), a = ga[i] >> (17 + k);
                    for (j = first; j < end && best; j++) {
                        const int dr = (int)(c[j] & 255) - r, dg = (int)(c[j] >> 8 & 255) - g, db = (int)(c[j] >> 16 & 255) - b, da = (int)(c[j] >> 24) - a,
                                  far = dr * dr * 2 + dg * dg * 3 + db * db + da * da * 2;

                        if (far < best) {
                            best = far, take = v[j];
                        }
                    }
                    if (side < 2) {
                        put_level(l, bits, side ? l->w - 1 : 0, pixel, take);
                    } else {
                        put_level(l, bits, pixel, side & 1 ? l->h - 1 : 0, take);
                    }
                }
            }
        }
    }
}

/* The color that a figure's islands lie on: by far the most frequent one. colors: the palette */
static void find_bare(Bare *bare, const Level *l, int bits, const uint32_t *colors)
{
    static uint16_t count[256];
    const int bytes = l->stride * l->h, step = bits == 8 ? 5 : 3;
    int i, most = 0, next = -1, all = 0;

    bare->color = -1, bare->clear = 0;
    memset(count, 0, sizeof count);
    for (i = 0; i < bytes; i += step, all++) {
        count[bits == 8 ? l->data[i] : l->data[i] & 15]++;
    }
    for (i = 1; i < 1 << bits; i++) {
        if (count[i] > count[most]) {
            next = most, most = i;
        } else if (next < 0 || count[i] > count[next]) {
            next = i;
        }
    }
    if (count[most] * 32 > all && count[most] > count[next] * 2) {
        bare->color = most, bare->clear = !(colors[most] >> 24);
    }
}

/* makes `to` from `from`, which is twice as large. bits: 4, 8 or 16 */
static void make_smaller(const Level *to, const Level *from, int bits, const uint8_t *key, const Bare *bare)
{
    const int bytes = (to->w * bits + 7) / 8;
    int x, y;

    for (y = 0; y < to->h; y++) {
        uint8_t *o = to->data + (y >> 3) * to->stride * 8 + (y & 7) * 16;
        const uint8_t *p = from->data + (y >> 2) * from->stride * 8 + (y * 2 & 7) * 16; /* two rows of a block */

        for (x = 0; x < bytes;) {
            if (bits < 16) { /* most of a texture is of one color for some pixels */
                const unsigned a = *(const uint16_t *)p, b = *(const uint16_t *)(p + 16);

                if (a == b && a == (bits == 8 ? (a & 255) * 0x0101 : (a & 15) * 0x1111)) {
                    *o++ = a;
                } else if (bits == 8) {
                    *o++ = smaller_of(key, bare, a & 255, a >> 8, b & 255, b >> 8);
                } else {
                    *o++ = smaller_of(key, bare, a & 15, a >> 4 & 15, b & 15, b >> 4 & 15) | smaller_of(key, bare, a >> 8 & 15, a >> 12, b >> 8 & 15, b >> 12) << 4;
                }
                x++;
            } else {
                const uint16_t *q = (const uint16_t *)p;
                uint32_t a = q[0], b = q[1], c = q[8], d = q[9], solid = (a >> 15) + (b >> 15) + (c >> 15) + (d >> 15), sum;

#define SPREAD(v) (((v) | (v) << 16) & 0x03E07C1F)
                sum = SPREAD(a) + SPREAD(b) + SPREAD(c) + SPREAD(d) + 0x00400802;
                sum = sum >> 2 & 0x03E07C1F;
                *(uint16_t *)o = (sum | sum >> 16) & 0x7FFF;
                *(uint16_t *)o |= solid >= 2 ? 0x8000 : 0;
#undef SPREAD
                o += 2, x += 2;
            }
            p += bits == 16 ? 4 : 2;
            if (!(x & 7)) { /* 16 bytes of the larger one */
                p += 112;
            }
            if (!(x & 15)) {
                o += 112;
            }
        }
    }
}

/* key for a palette of the GE's colors */
static __attribute__((unused)) void make_key(uint8_t *key, const uint32_t *colors, int n)
{
    int i;

    for (i = 0; i < n; i++) {
        uint32_t c = colors[i];

        key[i] = ((c & 255) * 2 + (c >> 8 & 255) * 3 + (c >> 16 & 255) + (c >> 24) * 2) >> 3;
    }
}
