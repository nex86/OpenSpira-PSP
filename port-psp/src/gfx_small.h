/* Smaller copies of a texture, each half as wide and high as the one before. The GE takes the one that fits the distance: far surfaces look the
 * same or calmer, and it reads much less from the memory that it shares with the CPU (room 243 with textures of 8 x 8: 40 instead of 55 ms).
 * Everything in the GE's swizzled layout, blocks of 16 bytes x 8 rows. Included by gfx_mem.c and tests/small_test.c. */
#define SMALLER 4 /* at most */

typedef struct { uint8_t *data; int w, h, stride; } Level; /* stride: bytes */

/* the k-th smaller one of a texture of which needW x needH pixels are there; returns its bytes */
static uint32_t level_of(int needW, int needH, int bits, int k, Level *l)
{
    l->w = needW >> k, l->h = needH >> k;
    l->stride = (l->w * bits / 8 + 15) & ~15;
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

/* Which of four colors is nearest to their middle? key: how bright and how solid each color of the palette is. */
static inline unsigned middle_of(const uint8_t *key, unsigned a, unsigned b, unsigned c, unsigned d)
{
    int k[4], sum, best, far, i;
    unsigned take = a;

    if (a == b && c == d && a == c) {
        return a;
    }
    k[0] = key[a], k[1] = key[b], k[2] = key[c], k[3] = key[d];
    sum = k[0] + k[1] + k[2] + k[3];
    best = k[0] * 4 - sum, best = best < 0 ? -best : best;
    for (i = 1; i < 4; i++) {
        far = k[i] * 4 - sum, far = far < 0 ? -far : far;
        if (far < best) {
            best = far, take = i == 1 ? b : i == 2 ? c : d;
        }
    }
    return take;
}

/* makes `to` from `from`, which is twice as large. bits: 4, 8 or 16 */
static void make_smaller(const Level *to, const Level *from, int bits, const uint8_t *key)
{
    const int bytes = (to->w * bits + 7) / 8;
    int x, y;

    for (y = 0; y < to->h; y++) {
        uint8_t *o = to->data + (y >> 3) * to->stride * 8 + (y & 7) * 16;
        const uint8_t *p = from->data + (y >> 2) * from->stride * 8 + (y * 2 & 7) * 16; /* two rows of a block */

        for (x = 0; x < bytes;) {
            if (bits == 8) {
                *o++ = middle_of(key, p[0], p[1], p[16], p[17]);
                x++;
            } else if (bits == 4) {
                *o++ = middle_of(key, p[0] & 15, p[0] >> 4, p[16] & 15, p[16] >> 4) | middle_of(key, p[1] & 15, p[1] >> 4, p[17] & 15, p[17] >> 4) << 4;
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
