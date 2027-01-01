/* For a PSP-1000. A large map's vertices have an index there, which saves memory (gfx_map_short.h), but the GE takes twice as long for them: 25 ms instead of 13
 * in room 104. What the game leaves free for the moment (game/src/game/port_store.c) gets the vertices of the parts that are in the picture once more, in the
 * order of the triangles and without an index. Only the item knows: it has the place of these then, and a middle that says that there is no index. When the
 * game needs its memory, or others are in the picture, the items get back what they had. The tables lie in the first block: without one this costs nothing. */

typedef struct { uint32_t item, at, what, unused; } Fast; /* before an item's vertices: what it had */
#define FAST_ONCE 2048 /* vertices for each picture */
#define FAST_REST 32 /* pictures in which nothing of a block was drawn: another can have it */
static int s_fastCount, s_fastNow, s_fastLook; /* the block that is being filled; the next one to look at */
static uint32_t s_fastLists; /* s_lists when they were made */

static inline Fast *fast_next(Fast *f) { return (Fast *)((SmallVertex *)(f + 1) + (f->at >> 24)); }

static void fast_back(FastBlock *b)
{
    Fast *f;

    for (f = (Fast *)b->from; (uint8_t *)f < b->to; f = fast_next(f)) {
        s_items[f->item].at = f->at, s_items[f->item].what = f->what;
    }
    b->to = b->from;
    s_unpacked = 0;
}

static int has_index(void)
{
    int i;

    for (i = s_middleCount; i > 0 && !s_middles[i][3]; i--) {
    }
    return i;
}

/* The items that were drawn with an index, at the end of a picture. block: new memory, or 0. Returns 1 = there is no room for them, 2 = the lists were dropped:
 * vu1_fast_drop, then from the start */
int vu1_fast(void *block, int bytes)
{
    int made = 0;

    if (s_fastLists != s_lists) {
        if (s_fasts) {
            return 2;
        }
        s_fastLists = s_lists;
    }
    if (block) {
        uint8_t *from = (uint8_t *)(((uintptr_t)block + 63) & ~63);

        if (!s_fasts) {
            s_fasts = (struct Fasts *)from;
            memset(s_fasts->drawn, 0, sizeof s_fasts->drawn);
            from += (sizeof *s_fasts + 63) & ~63;
        }
        s_fastNow = s_fastCount;
        s_fasts->block[s_fastCount++] = (FastBlock){ from, from, (uint8_t *)block + bytes };
    }
    if (!s_fasts) {
        return has_index() != 0;
    }
    for (; s_wantedCount > 0 && made < FAST_ONCE; s_wantedCount--) {
        const int number = s_fasts->wanted[s_wantedCount - 1];
        Item *item = &s_items[number];
        const int n = COUNT(item), middle = MIDDLE_OF(item);
        const int16_t at[4] = { s_middles[middle][0], s_middles[middle][1], s_middles[middle][2], 0 };
        const SmallVertex *v = (const SmallVertex *)PLACE(item);
        FastBlock *const b = &s_fasts->block[s_fastNow];
        const uint8_t *index;
        SmallVertex *o;
        Fast *f;
        int plain, i;

        if (!middle || !s_middles[middle][3]) {
            continue;
        }
        if (b->end - b->to < (int)(sizeof *f + n * sizeof *o)) {
            return 1;
        }
        plain = middle_number(at);
        if (!plain) { /* there are too many */
            continue;
        }
        f = (Fast *)b->to, o = (SmallVertex *)(f + 1);
        index = INDEX_OF(item);
        for (i = 0; i < n; i++) {
            o[i] = v[index[i]];
        }
        *f = (Fast){ number, item->at, item->what, 0 };
        b->to = (uint8_t *)(o + n);
        cache_out(f, b->to - (uint8_t *)f);
        item->at = (item->at & 0xFF000000) | ((uint32_t)o >> 2 & 0xFFFFFF);
        item->what = (item->what & ~(63u << 12)) | plain << 12;
        made += n;
    }
    s_wantedCount = 0;
    return 0;
}

/* There is no more memory: looks at one block, and takes it if nothing in it was drawn lately (so the GE has done with it, too). 0 = there are no blocks */
int vu1_fast_turn(void)
{
    s_wantedCount = 0;
    if (s_fasts && s_fastLists == s_lists) {
        FastBlock *const b = &s_fasts->block[s_fastLook];
        const Fast *f;

        for (f = (const Fast *)b->from; (const uint8_t *)f < b->to; f = fast_next((Fast *)f)) {
            if ((uint8_t)(ge_frame - s_fasts->drawn[f->item]) < FAST_REST) {
                break;
            }
        }
        if ((const uint8_t *)f >= b->to && s_fastLook != s_fastNow) {
            fast_back(b);
            s_fastNow = s_fastLook;
        }
        s_fastLook = (s_fastLook + 1) % s_fastCount;
    }
    return s_fastCount;
}

/* all the memory goes back: nobody reads it after that */
void vu1_fast_drop(void)
{
    int i;

    vu1_late();
    for (i = 0; i < s_fastCount && s_fastLists == s_lists; i++) {
        fast_back(&s_fasts->block[i]);
    }
    s_fasts = 0;
    s_fastCount = s_fastNow = s_fastLook = s_wantedCount = 0;
    gfx_quiet();
}
