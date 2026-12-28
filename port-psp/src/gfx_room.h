/* Where the textures lie in the two memories that they have, the GE's and the main one. Each is a ring: a new texture takes the place behind the
 * last one, and what lies there is forgotten. The textures of a ring are a list in the order of their addresses, so that a place is found in one
 * way around the ring, without a look at every texture. Included by gfx_mem.c and tests/room_test.c. */

typedef struct {
    uint8_t *base;
    uint32_t size, pos;     /* pos: where the next texture goes */
    int16_t first, last;    /* the textures with the lowest and the highest address, -1 = none */
    int16_t next;           /* the first one that ends behind pos */
} Ring;

static int16_t s_left[TEXTURES], s_right[TEXTURES]; /* the neighbours in the ring */
static uint8_t s_ringOf[TEXTURES];                  /* 0 = in none, 1 + number of the ring */
static Ring s_ring[2];                              /* the main memory, the GE's memory */
enum { RING_MAIN, RING_GE };

static void ring_start(Ring *r, uint8_t *base, uint32_t size)
{
    *r = (Ring){ base, size, 0, -1, -1, -1 };
}

/* a texture is forgotten: its place stays empty until the ring comes along */
static void ring_leave(int i)
{
    Ring *r;

    if (!s_ringOf[i])
        return;
    r = &s_ring[s_ringOf[i] - 1];
    s_ringOf[i] = 0;
    if (s_left[i] >= 0)
        s_right[s_left[i]] = s_right[i];
    else
        r->first = s_right[i];
    if (s_right[i] >= 0)
        s_left[s_right[i]] = s_left[i];
    else
        r->last = s_left[i];
    if (r->next == i)
        r->next = s_right[i];
}

static int stays(int i, uint32_t keep); /* is the texture still needed at its place? keep: as in the call of ring_place */
static void leaves(int i);              /* it has to go; calls ring_leave() */

/* A place for texture n with s_textures[n].size bytes, between those that stay; 0 = there is no room */
static uint8_t *ring_place(int ring, int n, uint32_t keep)
{
    Ring *r = &s_ring[ring];
    const uint32_t size = s_textures[n].size;
    uint32_t pos = r->pos, from = 0;
    int i = r->next, k, wrapped = 0; /* i: the first texture that ends behind pos */

    if (size > r->size)
        return 0;
    for (;;) {
        if (pos + size > r->size) {
            if (wrapped++)
                return 0;
            pos = 0;
            i = r->first;
        }
        for (k = i; k >= 0; k = s_right[k]) {
            from = (uint32_t)(s_textures[k].data - r->base);
            if (from >= pos + size) {
                k = -1;
                break;
            }
            if (stays(k, keep))
                break;
        }
        if (k < 0)
            break;
        pos = from + s_textures[k].size;
        i = s_right[k];
    }
    while (i >= 0 && (uint32_t)(s_textures[i].data - r->base) < pos + size) {
        k = i;
        i = s_right[i];
        leaves(k);
    }
    s_right[n] = i;
    s_left[n] = i >= 0 ? s_left[i] : r->last;
    if (i >= 0)
        s_left[i] = n;
    else
        r->last = n;
    if (s_left[n] >= 0)
        s_right[s_left[n]] = n;
    else
        r->first = n;
    s_ringOf[n] = ring + 1;
    r->pos = pos + size;
    r->next = i;
    return r->base + pos;
}
