/* The GS's 4 MB of memory in its own layout, transfers into it, and textures in the GE's layout.
 * Pages of 8 KB hold 32 blocks of 256 bytes; the formats differ in the order of the blocks in the page and of the pixels in the block.
 * A block is always two of the GE's 16 x 8 byte blocks, so a texture is decoded block by block with one table for each format. */
#include "gfx_int.h"
#include "ge_dump.h"
#include "crash.h"
#include "lent.h"
#include "swap.h"
#include "ee_mem.h"
#include "plan.h"
#include <stdlib.h>
#include <pspsysmem.h>
#include <pspkernel.h>
#include <pspgu.h>
#include <stdio.h>
#include <string.h>

#define SELDOM __attribute__((noinline, cold)) /* not between what runs for each upload and each drawing */
#define BLOCKS 0x4000
#define PAGES (BLOCKS / 32)
static uint8_t *s_mem;                      /* 4 MB, in the order of the blocks; less if s_compact, see block_mem() */
/* What lies in each block, as a number made from the upload that filled it: the same data again gives the same number, so the textures
 * that the game sends anew in each frame are decoded once. The low 24 and the high 8 bits of the words have their own (T8H, T4HL, T4HH). */
enum { LOW, HIGH };
#define NEXT 0x01000193u
static uint32_t s_number[2][BLOCKS];
/* The same for the whole page: of its blocks' numbers, or, if one upload filled it, that upload's number for the page, from which its blocks' follow
 * (whole: a bit for each half; then s_number does not count). made: a bit for each half, the number is right.
 * step: the last upload that changed a part of the page and is not in the blocks' numbers yet (s_pageSteps), 0 = they are right. */
typedef struct { uint32_t number[2], changed; uint16_t step; uint8_t whole, made; } Page; /* changed: s_changes after the last change */
static Page s_page[PAGES] __attribute__((aligned(64)));
static uint32_t s_in[BLOCKS];               /* what s_mem has in the block, as state() was then: uploads wait in the main memory until somebody reads them */
#ifdef MEM_TRACE
static int s_raw;                           /* the test in gfx_mem_test.h works: s_mem is its memory, where nothing waits */
static uint8_t *s_ref;                      /* that memory */
static void test_init(void);
static void test_upload(const uint8_t *src, int quadwords);
static void test_copy(int base, int width, int psm, int x0, int y0);
static void test_blocks(void);
static void test_colors(const uint32_t *colors, uint64_t tex0);
#else
#define s_raw 0
#endif
static uint32_t s_unique, s_changes = 1;

/* The ring of decoded textures: its size is in plan.c */
#define TEXTURES 512
static uint32_t s_arenaSize;
static uint8_t *s_vram;                     /* the 2 MB that only PSP-2000 and later have: what the GE reads there does not keep the CPU from the main memory */
#define VRAM_USED 0x64000
static uint32_t s_vramSize = (2 << 20) - VRAM_USED;
#define VRAM_END 0x1DC000                   /* of what the pictures take (KEPT_PLACE in gfx_ge.c) */
static Texture s_textures[TEXTURES];
static void forget(Texture *t);
#include "gfx_room.h"
#include "gfx_small.h"

#define CLUTS 256
static int16_t s_clutFirst[256], s_clutNext[CLUTS]; /* found by version and key */
static struct { uint32_t key, version; } s_clutKey[CLUTS];
static struct { uint32_t used, turn; } s_clutNow[CLUTS + 1] __attribute__((aligned(64))); /* used: frame; turn: a new number for each palette that gets this place */

/* Palettes of 16 colors by the numbers of the block that they lie in: found without reading them, so that uploads of palettes, hundreds in
 * a picture, need no copy. */
#define SMALL 512
static struct Small { uint32_t low, high, key, texa, turn; int index; } s_small[SMALL];
static uint32_t (*s_clut)[256];
static int s_clutRing;
#define CHAINS 512
static int16_t s_hash[CHAINS], s_next[TEXTURES]; /* found by version, form and region */
static uint32_t s_alike[TEXTURES];  /* of each texture: a number for its form and size */
static uint32_t s_movingOf[TEXTURES]; /* and what s_moving had for it */
static int s_textureRing;

static uint8_t s_pixel32[64], s_pixel16[128], s_pixel8[256];    /* pixel in the block (row by row) -> element in the block */
static uint16_t s_pixel4[512];
static uint8_t s_block32[32], s_block16[32], s_block16s[32], s_place32[32], s_place16[32], s_place16s[32]; /* block (row by row) -> number in the page, and back */

/* pageW/H in blocks; x, y, px, py: the four sizes as shifts; place: number in the page -> block (row by row) */
typedef struct { uint8_t bits, blockW, blockH, pageW, pageH, x, y, px, py; const uint8_t *order, *place; const uint32_t *columns, *rows; } Layout;

/* the blocks of a page, a bit for each, in the first n columns or rows */
static uint32_t s_columns32[9], s_rows32[5], s_columns16[5], s_rows16[9], s_columns16s[5], s_rows16s[9];

static int bit(int v, int b) { return v >> b & 1; }

static const Layout *layout(int psm)
{
    static const Layout ct32 = { 32, 8, 8, 8, 4, 3, 3, 3, 2, s_block32, s_place32, s_columns32, s_rows32 }, ct16 = { 16, 16, 8, 4, 8, 4, 3, 2, 3, s_block16, s_place16, s_columns16, s_rows16 },
                        ct16s = { 16, 16, 8, 4, 8, 4, 3, 2, 3, s_block16s, s_place16s, s_columns16s, s_rows16s }, t8 = { 8, 16, 16, 8, 4, 4, 4, 3, 2, s_block32, s_place32, s_columns32, s_rows32 },
                        t4 = { 4, 32, 16, 4, 8, 5, 4, 2, 3, s_block16, s_place16, s_columns16, s_rows16 };

    switch (psm) {
    case CT16: return &ct16;
    case CT16S: return &ct16s;
    case T8: return &t8;
    case T4: return &t4;
    default: return &ct32; /* CT32, CT24, T8H, T4HL, T4HH; depth is not kept */
    }
}

/* ---- the compact form of the GS memory, for a PSP-1000. Where the game's two pictures and the depth lie (THIN), only bits 24 to 31 of the words ever come from the
 * main memory (T8H, T4HL, T4HH: textures in the unused bytes); what is drawn there is in the GE's memory. Of these pages only those bits are kept, 2 KB a page: they
 * are thin. Should anything else come into one, it gets one of a few whole pages. */
#define THIN(page) ((page) < 0x1A00 / 32 || ((page) >= 0x2100 / 32 && (page) < 0x2E00 / 32))
#define THIN_PAGES ((0x1A00 + 0x2E00 - 0x2100) / 32)
#define WHOLE_PAGES 4
static int s_compact;
static uint8_t *s_pageAt[PAGES], s_thin[PAGES]; /* only if s_compact: where the page is, and is it thin? */
static uint8_t *s_wholePages;
/* With the swap file some of the pages that are not thin lie in the memory that the system lends (lent.h): the textures there have less, the game has more. They cannot
 * be made again, so for a dialog and a standby they go to the swap file. */
#define LENT_PAGES 64
static uint8_t *s_lentPages;                /* 0 = none */
static int16_t s_wholeOf[WHOLE_PAGES];      /* the page that has it, -1 = none */
static uint32_t s_wholeCount;               /* how often a page became whole */

static uint8_t *thin_place(int page) { return s_mem + (page < 0x1A00 / 32 ? page : page - (0x2100 - 0x1A00) / 32) * 2048; }
static inline int is_thin(int b) { return s_compact && s_thin[b >> 5]; }
static inline uint8_t *thin_block(int b) { return s_pageAt[b >> 5] + (b & 31) * 64; } /* a byte for each word */

static SELDOM void compact_init(void)
{
    const int thin = THIN_PAGES * 2048;
    int i, n = 0, lent = 0, size;

    s_lentPages = swap_on() ? lent_memory(LENT_PAGES * 8192) : 0;
    if (s_lentPages) {
        memset(s_lentPages, 0, LENT_PAGES * 8192);
        lent = LENT_PAGES;
        plan.ring -= LENT_PAGES * 8192;
    }
    size = thin + (PAGES - THIN_PAGES + WHOLE_PAGES - lent) * 8192;
    s_mem = plan_memory("GS memory", size, PLAN_STAYS);
    memset(s_mem, 0, size);
    for (i = 0; i < PAGES; i++) {
        s_thin[i] = THIN(i);
        s_pageAt[i] = s_thin[i] ? thin_place(i) : n < lent ? s_lentPages + n * 8192 : s_mem + thin + (n - lent) * 8192;
        n += !s_thin[i];
    }
    s_wholePages = s_mem + thin + (n - lent) * 8192;
    memset(s_wholeOf, -1, sizeof s_wholeOf);
    s_compact = 1;
}

int mem_lent(void) { return s_lentPages != 0; }

/* the lent memory goes (1) and is there again (0); nobody draws. kept: lent.c has all of it in the swap file, and here it is back */
SELDOM void mem_lent_keep(int on, int kept)
{
    int i;

    if (!s_lentPages || kept) {
        return;
    }
    if (on) {
        gfx_quiet();
        swap_put(SWAP_PAGES, s_lentPages, LENT_PAGES * 8192);
    } else if (swap_get(SWAP_PAGES, s_lentPages, LENT_PAGES * 8192) < 0) { /* lost: who wants one of these blocks looks for its upload again */
        memset(s_lentPages, 0, LENT_PAGES * 8192);
        for (i = 0; i < PAGES * 32; i++) {
            if (s_pageAt[i >> 5] >= s_lentPages && s_pageAt[i >> 5] < s_lentPages + LENT_PAGES * 8192) {
                s_in[i] = ~s_in[i] | 1;
            }
        }
    }
}

/* the block of a thin page as it would be in a whole one; good until the next call */
static SELDOM uint8_t *thick(int b)
{
    static uint32_t block[64] __attribute__((aligned(64)));
    const uint8_t *from = thin_block(b);
    int i;

    for (i = 0; i < 64; i++) {
        block[i] = (uint32_t)from[i] << 24;
    }
    return (uint8_t *)block;
}

/* The block's 256 bytes. Who changes them calls block_done() afterwards, before another block */
static inline uint8_t *block_mem(int b) { return !s_compact ? s_mem + b * 256 : s_thin[b >> 5] ? thick(b) : s_pageAt[b >> 5] + (b & 31) * 256; }

/* A thin page becomes a whole one, in place of the one that did so longest ago: that loses its low bits. They are only needed until the game draws over them, and the
 * blocks count as not there (s_in), so that whoever wants them looks for the upload again. */
static SELDOM void make_whole(int page)
{
    const int i = s_wholeCount++ % WHOLE_PAGES, old = s_wholeOf[i];
    uint8_t *place = s_wholePages + i * 8192;
    int k;

    if (s_wholeCount <= 16 || !(s_wholeCount & (s_wholeCount - 1))) {
        host_log("GS memory: page %x gets low bits; %u so far%s\n", page, (unsigned)s_wholeCount, old < 0 ? "" : ", more than there is room for");
    }
    if (old >= 0) {
        s_pageAt[old] = thin_place(old), s_thin[old] = 1;
        for (k = 0; k < 8192 / 4; k++) {
            const uint32_t v = ((const uint32_t *)place)[k];

            s_pageAt[old][k] = v >> 24;
            if (v & 0xFFFFFF) {
                s_in[old * 32 + k / 64] = ~s_in[old * 32 + k / 64] | 1;
            }
        }
    }
    for (k = 0; k < 8192 / 4; k++) {
        ((uint32_t *)place)[k] = (uint32_t)s_pageAt[page][k] << 24;
    }
    s_wholeOf[i] = page;
    s_pageAt[page] = place, s_thin[page] = 0;
}

static SELDOM void thin_done(int b, const uint8_t *block)
{
    const uint32_t *from = (const uint32_t *)block;
    uint8_t *to = thin_block(b);
    uint32_t low = 0;
    int i;

    for (i = 0; i < 64; i++) {
        low |= from[i] << 8;
    }
    if (low) {
        make_whole(b >> 5);
        memcpy(s_pageAt[b >> 5] + (b & 31) * 256, block, 256);
        return;
    }
    for (i = 0; i < 64; i++) {
        to[i] = from[i] >> 24;
    }
}

static inline void block_done(int b, const uint8_t *block)
{
    if (is_thin(b)) {
        thin_done(b, block);
    }
}

/* bits 24 to 31 of one of its words */
static inline uint8_t *high_byte(int b, int word) { return is_thin(b) ? thin_block(b) + word : block_mem(b) + word * 4 + 3; }

void mem_init(void)
{
    int x, y, free;

    if (plan.thin) {
        compact_init();
    } else {
        s_mem = crash_extra();
        s_mem = s_mem ? s_mem : plan_memory("GS memory", 4 << 20, PLAN_STAYS);
        memset(s_mem, 0, 4 << 20);
    }
    s_clut = plan_memory("palettes", CLUTS * 1024, PLAN_AGAIN);
    vu1_lists(plan_memory("lists of the map", VU1_LISTS, PLAN_AGAIN));
    text_memory(plan_memory("letters", TEXT_MEMORY, PLAN_AGAIN));
    s_vram = plan_small & PLAN_VRAM ? 0 : crash_vram();
    if (s_vram) { /* the first of them are the end of a third picture, which begins in what is left of the other 2 MB (gfx_ge.c) */
        ge_third(VRAM_END);
        s_vram += VRAM_USED;
    }
    s_arenaSize = plan.ring;
#ifdef MEM_TRACE
    if (!s_vram && !(plan_small & PLAN_VRAM)) { /* an emulator: something in its place, for the test */
        s_vram = plan_memory("instead of the GE's memory", s_vramSize, PLAN_AGAIN);
    }
    test_init();
#endif
    if (plan.ringMost) {
        if (s_vram) {
            s_arenaSize -= s_vramSize & ~0xFFFF; /* these textures lie there */
        }
        free = (int)sceKernelMaxFreeMemSize() - plan.rest;
        if (free > (int)s_arenaSize) {
            s_arenaSize = (free < plan.ringMost ? free : plan.ringMost) & ~0xFFFF;
        }
    }
    ring_start(&s_ring[RING_MAIN], plan_memory("textures", s_arenaSize, PLAN_AGAIN), s_arenaSize);
    if (!s_vram) { /* 144 KB are left behind the pictures */
        s_vram = (uint8_t *)0x04000000 + VRAM_END, s_vramSize = 0x200000 - VRAM_END;
    }
    ring_start(&s_ring[RING_GE], s_vram, s_vramSize);
    memset(s_hash, -1, sizeof s_hash);
    memset(s_clutFirst, -1, sizeof s_clutFirst);
    for (y = 0; y < 8; y++) {
        for (x = 0; x < 8; x++) {
            s_pixel32[y * 8 + x] = (y >> 1) * 16 + (bit(x, 0) | bit(y, 0) << 1 | bit(x, 1) << 2 | bit(x, 2) << 3);
        }
        for (x = 0; x < 16; x++) {
            s_pixel16[y * 16 + x] = ((y >> 1) * 16 + (bit(x, 0) | bit(y, 0) << 1 | bit(x, 1) << 2 | bit(x, 2) << 3)) * 2 + bit(x, 3);
        }
    }
    for (y = 0; y < 16; y++) {
        int column = y >> 2, turn = (bit(y, 1) ^ (column & 1)) << 2;

        for (x = 0; x < 32; x++) {
            int p = (x & 7) ^ turn, word = column * 16 + (bit(p, 0) | bit(y, 0) << 1 | bit(p, 1) << 2 | bit(p, 2) << 3);

            if (x < 16) {
                s_pixel8[y * 16 + x] = word * 4 + (bit(x, 3) << 1 | bit(y, 1));
            }
            s_pixel4[y * 32 + x] = word * 8 + ((x >> 3) << 1 | bit(y, 1));
        }
    }
    for (y = 0; y < 4; y++) {
        for (x = 0; x < 8; x++) {
            s_block32[y * 8 + x] = bit(x, 0) | bit(y, 0) << 1 | bit(x, 1) << 2 | bit(y, 1) << 3 | bit(x, 2) << 4;
        }
    }
    for (y = 0; y < 8; y++) {
        for (x = 0; x < 4; x++) {
            s_block16[y * 4 + x] = bit(y, 0) | bit(x, 0) << 1 | bit(y, 1) << 2 | bit(x, 1) << 3 | bit(y, 2) << 4;
            s_block16s[y * 4 + x] = bit(y, 0) | bit(x, 0) << 1 | bit(y, 2) << 2 | bit(y, 1) << 3 | bit(x, 1) << 4;
        }
    }
    for (x = 0; x < 32; x++) {
        s_place32[s_block32[x]] = s_place16[s_block16[x]] = s_place16s[s_block16s[x]] = x;
        s_columns32[x % 8 + 1] |= 1u << s_block32[x], s_rows32[x / 8 + 1] |= 1u << s_block32[x];
        s_columns16[x % 4 + 1] |= 1u << s_block16[x], s_rows16[x / 4 + 1] |= 1u << s_block16[x];
        s_columns16s[x % 4 + 1] |= 1u << s_block16s[x], s_rows16s[x / 4 + 1] |= 1u << s_block16s[x];
    }
    for (x = 1; x <= 8; x++) {
        s_columns32[x] |= s_columns32[x - 1], s_rows16[x] |= s_rows16[x - 1], s_rows16s[x] |= s_rows16s[x - 1];
    }
    for (x = 1; x <= 4; x++) {
        s_rows32[x] |= s_rows32[x - 1], s_columns16[x] |= s_columns16[x - 1], s_columns16s[x] |= s_columns16s[x - 1];
    }
}

/* the block that holds pixel x, y */
static inline int block_at(const Layout *l, int base, int width, int bx, int by)
{
    int pageW = l->bits <= 8 ? width >> 1 : width; /* pages in a row: 8- and 4-bit pages are 128 pixels wide */

    return (base + ((by >> l->py) * pageW + (bx >> l->px)) * 32 + l->order[(by & (l->pageH - 1)) << l->px | (bx & (l->pageW - 1))]) & (BLOCKS - 1);
}

void mem_other_16(int psm, int other, int *x, int *y)
{
    const uint8_t *o = layout(other)->order;
    int n = layout(psm)->order[*y % 64 / 8 * 4 + *x % 64 / 16], i;

    for (i = 0; o[i] != n; i++) {
    }
    *x += i % 4 * 16 - *x % 64 / 16 * 16;
    *y += i / 4 * 8 - *y % 64 / 8 * 8;
}

/* ---------------------------------------------------------------- transfers */

/* TRXPOS, BITBLTBUF, TRXREG as they were at TRXDIR; at, total: pixels, row: of the next piece. The others only after transfer_registers() */
static struct { uint32_t to, xy, size; int at, total, row, psm, base, width, x, y, w, h; const Layout *l; } s_t;

/* returns 0 if the pixel had this value already */
static inline int put_pixel(int x, int y, const uint8_t *src, int i)
{
    const Layout *l = s_t.l;
    const int at = block_at(l, s_t.base, s_t.width, x / l->blockW, y / l->blockH), high = s_t.psm == T8H || s_t.psm == T4HL || s_t.psm == T4HH;
    uint8_t *b = high ? 0 : block_mem(at), *to;
    int in = y % l->blockH * l->blockW + x % l->blockW, n = 0;
    uint32_t old = 0, now = 0;

    switch (s_t.psm) {
    case CT32: case CT24:
        n = s_t.psm == CT32 ? 4 : 3;
        to = b + s_pixel32[in] * 4;
        break;
    case CT16: case CT16S:
        n = 2;
        to = b + s_pixel16[in] * 2;
        break;
    case T4:
        n = s_pixel4[in];
        now = (src[i >> 1] >> (i & 1) * 4 & 15) << (n & 1) * 4 | (b[n >> 1] & (n & 1 ? 0x0F : 0xF0));
        old = b[n >> 1];
        b[n >> 1] = now;
        block_done(at, b);
        return old != now;
    case T4HL: case T4HH:
        to = high_byte(at, s_pixel32[in]);
        old = *to;
        now = src[i >> 1] >> (i & 1) * 4 & 15;
        *to = now = s_t.psm == T4HH ? (old & 0x0F) | now << 4 : (old & 0xF0) | now;
        return old != now;
    case T8: case T8H:
        n = 1;
        to = high ? high_byte(at, s_pixel32[in]) : b + s_pixel8[in];
        break;
    default:
        return 0;
    }
    memcpy(&old, to, n);
    memcpy(&now, src + i * n, n);
    memcpy(to, &now, n);
    if (!high) {
        block_done(at, b);
    }
    return old != now;
}

static inline uint32_t mix(uint32_t h, uint32_t v) { h = (h ^ v) * 0x9E3779B1u; return h ^ h >> 15; }

typedef struct { int psm, base, width, x, y, w, h; const Layout *l; } Area;

/* 8 x 8 pixels; b: the highest byte of the first word, step: from one word to the next */
static inline __attribute__((always_inline)) int put_high_block(uint8_t *b, const int step, const uint8_t *from, int stride, int wide, int up, int keep)
{
    const uint8_t *place = s_pixel32, *end;
    int row, changed = 0;

    for (row = 0; row < 8; row++, from += stride) {
        const uint8_t *s = from;

        if (wide) {
            for (end = place + 8; place < end; place++) {
                int was = b[*place * step], is = *s++;

                b[*place * step] = is;
                changed |= was ^ is;
            }
            continue;
        }
        for (end = place + 8; place < end; place += 2, s++) {
            uint8_t *to = b + place[0] * step, *next = b + place[1] * step;
            int was = *to, is = (*s & 15) << up | (was & keep);

            *to = is;
            changed |= was ^ is;
            was = *next, is = *s >> 4 << up | (was & keep);
            *next = is;
            changed |= was ^ is;
        }
    }
    return changed;
}

/* whole blocks of T8H, T4HL or T4HH; returns 0 if all pixels had these values already */
static int put_high(const Area *a, const uint8_t *src)
{
    const int wide = a->psm == T8H, stride = wide ? a->w : a->w / 2, up = a->psm == T4HH ? 4 : 0, keep = 0xF0 >> up;
    int x, y, changed = 0;

    for (y = 0; y < a->h; y += 8, src += 8 * stride) {
        for (x = 0; x < a->w; x += 8) {
            const int b = block_at(a->l, a->base, a->width, (a->x + x) >> 3, (a->y + y) >> 3);
            const uint8_t *from = src + (wide ? x : x / 2);

            changed |= is_thin(b) ? put_high_block(thin_block(b), 1, from, stride, wide, up, keep) : put_high_block(block_mem(b) + 3, 4, from, stride, wide, up, keep);
        }
    }
    return changed;
}
typedef struct { int lo, hi; } Range; /* blocks, whole pages behind the base */

static Range range(const Layout *l, int base, int width, int x, int y, int w, int h)
{
    int pageW = l->bits <= 8 ? width >> 1 : width, wide = l->x + l->px, high = l->y + l->py;
    Range r = { base + ((y >> high) * pageW + (x >> wide)) * 32, base + (((y + h - 1) >> high) * pageW + ((x + w - 1) >> wide)) * 32 + 31 };

    if (r.hi >= BLOCKS) { /* goes on at the start */
        r.lo = 0, r.hi = BLOCKS - 1;
    }
    return r;
}

/* the same, but exactly for a few blocks of one page */
static Range blocks_of(const Layout *l, int base, int width, int x, int y, int w, int h)
{
    int x0 = x >> l->x, x1 = (x + w - 1) >> l->x, y0 = y >> l->y, y1 = (y + h - 1) >> l->y, bx, by;
    Range r = range(l, base, width, x, y, w, h), few;

    if ((x1 - x0 + 1) * (y1 - y0 + 1) > 8 || x0 >> l->px != x1 >> l->px || y0 >> l->py != y1 >> l->py) {
        return r;
    }
    few = (Range){ BLOCKS, -1 };
    for (by = y0; by <= y1; by++) {
        for (bx = x0; bx <= x1; bx++) {
            int b = block_at(l, base, width, bx, by);

            few.lo = b < few.lo ? b : few.lo, few.hi = b > few.hi ? b : few.hi;
        }
    }
    return few;
}

static void blocks_now(int page);

/* What a page was at the end of a frame, as long as nobody has given its blocks other numbers since. When the same uploads have come again, and the
 * blocks whose pixels are in s_mem (a bit for each) still have them there, nothing is left to do at the end of the next frame. */
static struct Kept { uint32_t number[2], in, valid; } s_kept[PAGES] __attribute__((aligned(64)));

/* of a block in a page whose blocks' numbers are right (blocks_now) */
static inline uint32_t number(int half, int b)
{
    const Page *p = &s_page[b >> 5];

    return p->whole >> half & 1 ? p->number[half] + (b & 31) * NEXT : s_number[half][b];
}

static inline uint32_t state(int b)
{
    uint32_t low = number(LOW, b), high = number(HIGH, b);

    return low == high ? low : mix(low, high);
}

static void page_pieces(int half, int page) /* its blocks get numbers of their own */
{
    Page *p = &s_page[page];
    uint32_t v = p->number[half], *n = s_number[half] + page * 32, *end = n + 32;

    if (p->whole >> half & 1) {
        for (; n < end; n++, v += NEXT) {
            *n = v;
        }
        p->whole &= ~(1 << half);
        p->made |= 1 << half;
    }
}

/* 0 = it had this number already */
static inline int set_number(int b, uint32_t v, int low, int high)
{
    int page = b >> 5, changed = 0;

    if (s_page[page].step) {
        blocks_now(page);
    }
    if (low && number(LOW, b) != v) {
        page_pieces(LOW, page);
        s_number[LOW][b] = v;
        changed = 1;
    }
    if (high && number(HIGH, b) != v) {
        page_pieces(HIGH, page);
        s_number[HIGH][b] = v;
        changed |= 2;
    }
    if (changed) {
        s_page[page].made &= ~changed;
        s_page[page].changed = s_changes + 1;
        s_kept[page].valid = 0;
    }
    return changed;
}

/* of all blocks of the page together */
static uint32_t page_number(int page, int half)
{
    Page *p = &s_page[page];

    if (!((p->whole | p->made) >> half & 1)) {
        const uint32_t *n = s_number[half] + page * 32, *end = n + 32;
        uint32_t v = 0;

        for (; n < end; n++) {
            v = mix(v, *n);
        }
        p->number[half] = v;
        p->made |= 1 << half;
    }
    return p->number[half];
}

/* all blocks that the area touches; test: changes nothing. 0 = they had this number already */
static int mark(const Area *a, uint32_t id, int test)
{
    const Layout *l = a->l;
    int bx, by, changed = 0, n = 0, low = a->psm < T8H || a->psm >= Z32, high = a->psm != CT24;

    for (by = a->y >> l->y; by <= (a->y + a->h - 1) >> l->y; by++) {
        for (bx = a->x >> l->x; bx <= (a->x + a->w - 1) >> l->x; bx++, n++) {
            int b = block_at(l, a->base, a->width, bx, by);
            uint32_t v = id + n * NEXT;

            if (!test) {
                changed |= set_number(b, v, low, high);
            } else if ((low && number(LOW, b) != v) || (high && number(HIGH, b) != v)) {
                return 1;
            }
        }
    }
    s_changes += changed;
    return changed;
}

/* what the area's blocks have now is in s_mem */
static void area_is_in(const Area *a)
{
    const Layout *l = a->l;
    int bx, by;

    for (by = a->y >> l->y; by <= (a->y + a->h - 1) >> l->y; by++) {
        for (bx = a->x >> l->x; bx <= (a->x + a->w - 1) >> l->x; bx++) {
            int b = block_at(l, a->base, a->width, bx, by);

            s_in[b] = state(b);
        }
    }
}

/* what the registers say */
static void transfer_registers(void)
{
    s_t.psm = BITS(s_t.to, 24, 6);
    s_t.base = BITS(s_t.to, 0, 14);
    s_t.width = BITS(s_t.to, 16, 6);
    s_t.x = BITS(s_t.xy, 0, 11);
    s_t.y = BITS(s_t.xy, 16, 11);
    s_t.w = BITS(s_t.size, 0, 12);
    s_t.h = BITS(s_t.size, 16, 12);
    s_t.l = layout(s_t.psm);
}

static void copy_local(void);

void mem_transfer_start(void)
{
    const uint32_t *place = (const uint32_t *)&gs[R_TRXPOS], *size = (const uint32_t *)&gs[R_TRXREG];
    const int direction = BITS(gs[R_TRXDIR], 0, 2);

    if (ge_sideWaits) {
        ge_sides_out(0, BLOCKS);
    }
    s_t.to = ((const uint32_t *)&gs[R_BITBLTBUF])[1] & 0x3F3F3FFF;
    s_t.xy = place[1] & 0x07FF07FF; /* TRXPOS has the target in its upper half, TRXREG the width in the lower one */
    s_t.size = (size[0] & 0xFFF) | (size[1] & 0xFFF) << 16;
    s_t.at = s_t.row = 0;
    s_t.total = direction == 0 ? (size[0] & 0xFFF) * (size[1] & 0xFFF) : 0;
    if (direction == 2) {
        transfer_registers();
        copy_local();
    } else if (direction == 1) {
        gfx_note("GS -> main memory by a packet, block", BITS(gs[R_BITBLTBUF], 0, 14));
    }
}

/* 4 x 4 bytes: a's bytes become the first ones of a, b, c, d */
#define TURN(a, b, c, d) do { \
        uint32_t t0 = (a & 0x00FF00FF) | (b & 0x00FF00FF) << 8, t1 = (a >> 8 & 0x00FF00FF) | (b & 0xFF00FF00); \
        uint32_t t2 = (c & 0x00FF00FF) | (d & 0x00FF00FF) << 8, t3 = (c >> 8 & 0x00FF00FF) | (d & 0xFF00FF00); \
        a = (t0 & 0xFFFF) | t2 << 16, b = (t1 & 0xFFFF) | t3 << 16, c = t0 >> 16 | (t2 & 0xFFFF0000), d = t1 >> 16 | (t3 & 0xFFFF0000); \
    } while (0)

/* one whole block from the main memory */
static void copy_block(int psm, uint8_t *b, const uint8_t *from, int stride)
{
    int x, y;

    switch (layout(psm)->bits) {
    case 32:
        for (y = 0; y < 8; y += 2, b += 64, from += stride * 2) { /* two rows are a column of 64 bytes */
            const uint32_t *p = (const uint32_t *)from, *q = (const uint32_t *)(from + stride);
            uint32_t *d = (uint32_t *)b;

            d[0] = p[0], d[1] = p[1], d[4] = p[2], d[5] = p[3], d[8] = p[4], d[9] = p[5], d[12] = p[6], d[13] = p[7];
            d[2] = q[0], d[3] = q[1], d[6] = q[2], d[7] = q[3], d[10] = q[4], d[11] = q[5], d[14] = q[6], d[15] = q[7];
        }
        break;
    case 16:
        for (y = 0; y < 8; y++, from += stride) {
            for (x = 0; x < 16; x++) {
                ((uint16_t *)b)[s_pixel16[y * 16 + x]] = ((const uint16_t *)from)[x];
            }
        }
        break;
    case 8:
        if (((uintptr_t)from | stride) & 3) {
            for (y = 0; y < 16; y++, from += stride) {
                const uint8_t *to = s_pixel8 + y * 16;

                for (x = 0; x < 16; x += 4) {
                    b[to[x]] = from[x], b[to[x + 1]] = from[x + 1], b[to[x + 2]] = from[x + 2], b[to[x + 3]] = from[x + 3];
                }
            }
            break;
        }
        for (y = 0; y < 16; y++) { /* the words of a row hold its pixels and those of the second row after it */
            const uint32_t *p = (const uint32_t *)(from + y * stride), *q = (const uint32_t *)(from + (y + 2) * stride);
            uint32_t *d = (uint32_t *)b + (y >> 2) * 16 + (y & 1) * 2;
            int turn = y >> 2 & 1;

            if (y & 2) {
                continue;
            }
            for (x = 0; x < 2; x++, d += 8) {
                uint32_t a0 = p[x ^ turn], a1 = q[x ^ turn ^ 1], a2 = p[(x ^ turn) + 2], a3 = q[(x ^ turn ^ 1) + 2];

                TURN(a0, a1, a2, a3);
                d[0] = a0, d[1] = a1, d[4] = a2, d[5] = a3;
            }
        }
        break;
    default:
        if (((uintptr_t)from | stride) & 3) {
            memset(b, 0, 256);
            for (y = 0; y < 16; y++, from += stride) {
                for (x = 0; x < 32; x++) {
                    int to = s_pixel4[y * 32 + x];

                    b[to >> 1] |= (from[x >> 1] >> (x & 1) * 4 & 15) << (to & 1) * 4;
                }
            }
            break;
        }
        for (y = 0; y < 16; y++) {
            const uint32_t *p = (const uint32_t *)(from + y * stride), *q = (const uint32_t *)(from + (y + 2) * stride);
            uint32_t *d = (uint32_t *)b + (y >> 2) * 16 + (y & 1) * 2, e[4], o[4];
            int turn = (y >> 2 & 1) * 2;

            if (y & 2) {
                continue;
            }
            e[0] = p[0], e[1] = p[1], e[2] = p[2], e[3] = p[3], o[0] = q[0], o[1] = q[1], o[2] = q[2], o[3] = q[3];
            TURN(e[0], e[1], e[2], e[3]); /* now each word has pixels of two words of the block */
            TURN(o[0], o[1], o[2], o[3]);
            for (x = 0; x < 4; x++, d += 4) {
                uint32_t v = e[x ^ turn], w = o[x ^ turn ^ 2];

                d[0] = (v & 0x0F0F0F0F) | (w & 0x0F0F0F0F) << 4, d[1] = (v >> 4 & 0x0F0F0F0F) | (w & 0xF0F0F0F0);
            }
        }
    }
}

/* The pixels of an upload in a block that it fills only in part. returns 0 if they were there already */
static uint32_t copy_part(const Area *a, const uint8_t *src, int stride, uint8_t *b, int bx, int by)
{
    const Layout *l = a->l;
    int left = bx << l->x, top = by << l->y, x, y;
    int x0 = left > a->x ? left : a->x, x1 = left + l->blockW < a->x + a->w ? left + l->blockW : a->x + a->w;
    int y0 = top > a->y ? top : a->y, y1 = top + l->blockH < a->y + a->h ? top + l->blockH : a->y + a->h;
    uint32_t changed = 0, v;

    for (y = y0; y < y1; y++) {
        const uint8_t *from = src + (y - a->y) * stride;
        int in = (y - top) * l->blockW - left;

        if (l->bits == 8) { /* the figures' eyes and mouths, many in each frame */
            const uint8_t *to = s_pixel8 + in + x0, *end = to + (x1 - x0);

            for (from += x0 - a->x; to < end; to++, from++) {
                changed |= b[*to] ^ *from;
                b[*to] = *from;
            }
            continue;
        }
        for (x = x0; x < x1; x++) {
            int i = x - a->x, n;

            switch (l->bits) {
            case 32:
                n = s_pixel32[in + x];
                changed |= ((uint32_t *)b)[n] ^ ((const uint32_t *)from)[i];
                ((uint32_t *)b)[n] = ((const uint32_t *)from)[i];
                break;
            case 16:
                n = s_pixel16[in + x];
                changed |= ((uint16_t *)b)[n] ^ ((const uint16_t *)from)[i];
                ((uint16_t *)b)[n] = ((const uint16_t *)from)[i];
                break;
            default:
                n = s_pixel4[in + x];
                v = (from[i >> 1] >> (i & 1) * 4 & 15) << (n & 1) * 4 | (b[n >> 1] & (n & 1 ? 0x0F : 0xF0));
                changed |= b[n >> 1] ^ v;
                b[n >> 1] = v;
            }
        }
    }
    return changed;
}

/* turned by 5 bits: otherwise the same change of the highest bits in many words, as in a palette that fades, is lost */
#define ADD(v) (h = (h >> 5 | h << 27) + (v), sum += h)

static uint32_t content(const uint8_t *data, int bytes)
{
    const uint32_t *p = (const uint32_t *)data, *end = p + (bytes >> 2);
    uint32_t h = bytes, sum = 0;

    for (; p + 8 <= end; p += 8) {
        ADD(p[0]), ADD(p[1]), ADD(p[2]), ADD(p[3]), ADD(p[4]), ADD(p[5]), ADD(p[6]), ADD(p[7]);
    }
    for (; p < end; p++) {
        ADD(*p);
    }
    return mix(mix(0, h), sum) | 1;
}

/* The data of an upload, larger than PIECE: in eight parts, each with its own sum. Of more than WHOLE only samples are read, and the place
 * counts as well. */
#define PIECE 1024
#define WHOLE 8192

static uint32_t data_part(const uint8_t *data, int bytes, int part)
{
    const uint32_t *p = (const uint32_t *)data, *end = p + (bytes >> 2);
    uint32_t h = bytes, sum = 0;

    if (bytes > WHOLE) {
        for (p += part * 61; p < end; p += 61 * 8) {
            h = mix(h, *p);
        }
        return part ? h : mix(h, end[-1]);
    }
    for (p += part * 16; p + 16 <= end; p += 16 * 8) { /* a line of the cache */
        ADD(p[0]), ADD(p[1]), ADD(p[2]), ADD(p[3]), ADD(p[4]), ADD(p[5]), ADD(p[6]), ADD(p[7]);
        ADD(p[8]), ADD(p[9]), ADD(p[10]), ADD(p[11]), ADD(p[12]), ADD(p[13]), ADD(p[14]), ADD(p[15]);
    }
    for (; p < end; p++) { /* the last ones, of the part that begins there */
        ADD(*p);
    }
    return mix(h, sum);
}

/* The uploads of the last time, of whole rows in one of the formats that fill the words. Nearly all of them come again in each frame, in the
 * same order: then the first 64 bytes, a look at the data and its pages are all that is needed. */
typedef struct {
    const uint8_t *data;
    uint32_t to, xy, size;  /* registers: base, width, format; place; width, height */
    uint32_t piece;         /* quadwords | the first row << 16. 0 = nothing finds it any more: free, or other data are there now */
    uint32_t id, check;     /* id: the numbers of its blocks follow from it */
    uint32_t frame;         /* the last one that it came in */
    uint32_t sure;          /* gfx_sends when the data were read last: nothing else has run since */
    int pixels;
    int16_t count, all;     /* in how many frames in a row (one of 8 is enough), and in how many at all: with the same data */
    uint16_t next;          /* the one that came after it */
    int16_t listed;         /* its place in s_waiting, -1 = none */
    uint16_t lo, hi;        /* blocks that it may touch */
    uint16_t page;          /* of the base, if that is at the start of one */
    uint8_t pageW;          /* pages in a row of the buffer */
    uint8_t pages : 1;      /* 0 = few whole blocks or no page's start: block by block */
    uint8_t low : 1;        /* where pictures may be */
    uint8_t palette : 1;    /* 256 colors: four blocks of one page, one behind the other */
    uint8_t lasting;        /* the data have been there for long */
    uint8_t hasty;          /* they changed once before they were read: copied at once from then on, as long as they change */
    uint8_t stays;          /* they can wait where they are */
    uint8_t round;          /* s_round of the last time */
    int16_t rowsIn;         /* rows of pixels */
    int16_t link;           /* of the same hash */
    /* ---- 64 bytes. For data of more than PIECE bytes: the sums of the parts; the frame when one was read; steady: how often in a row they were
     * the same; again: how often they came back after a pause and still were (the pictures of an animated texture take turns); turn: the part
     * that is read next */
    uint32_t part[8], read;
    uint8_t steady, again, turn;
    uint8_t px0, px1, py0, py1, wx0, wx1, wy0, wy1; /* pages that it touches, and those of them that it fills */
    int16_t left, top;      /* in's first block, as a's first is 0, 0 */
    int16_t columns, rows;  /* in: blocks */
    int bytes;
    /* ---- 128 bytes */
    Area a, in;             /* all of it, and the whole blocks in it: in.w = 0 if there are none */
    int stride;
} Upload;
#define UPLOADS 640
static Upload s_upload[UPLOADS] __attribute__((aligned(64))); /* 0 = none */
static int16_t s_uploadHash[256];
static uint16_t s_last;     /* the upload before */
uint32_t gfx_sends;

/* Those of this frame whose data nobody has read yet. Most are replaced before its end, and their textures are decoded already: these are
 * never copied. What is there at the end is copied (mem_frame), because the game may change its data then. Only what comes again and again
 * waits: the memory of other data may be used for something else at once. */
#define WAITING 480
static struct { uint16_t upload, lo, hi; } s_waiting[WAITING];
static int s_waitingCount;
static uint8_t s_round;     /* grows with mem_frame */

/* Parts of blocks that wait: block b was in this state before the upload came, and after it in the other */
#define STEPS 4096
static struct Step { uint32_t was, is; int16_t b, upload; uint16_t before; } s_steps[STEPS]; /* before: the step that led to was, 0 = whole blocks did */
static uint16_t s_step[BLOCKS]; /* the last one of the block, if that is of this frame and its "is" the block's state */
static int s_stepCount = 1;

/* what a block becomes by a part of an upload: found by its state before and the upload, at four places */
#define PARTS 4096
static struct Part { uint32_t key, is; } s_parts[PARTS];
static uint32_t s_partTurn;

/* The same for whole pages: what one becomes by an upload that touches a part of it. Then its blocks' numbers can wait until somebody asks for
 * them; most pages are overwritten before. */
static uint32_t s_turnedCount;
static struct Turned { uint32_t key, number[2], used; } s_turned[1024] __attribute__((aligned(64)));
#define PAGE_STEPS 1024
#define MOST_STEPS 250 /* of a page */
static struct PageStep { uint32_t was[2]; int16_t upload; uint16_t before, page; uint8_t px, py, whole, n; } s_pageSteps[PAGE_STEPS]; /* n: so many wait */
static int s_pageStepCount = 1;

/* the number that an upload gives to a page that it fills, the k-th that it touches */
static inline uint32_t page_id(uint32_t id, int k) { return mix(id, k + 1); }

/* where the block lies in the upload's area, in blocks from its first one; 0 = not in it */
static inline int find_block(const Upload *u, int b, int *bx, int *by)
{
    const Layout *l = u->a.l;
    int at = (b - u->a.base) & (BLOCKS - 1), pageW = l->bits <= 8 ? u->a.width >> 1 : u->a.width, k = l->place[at & 31], page = at >> 5, row;

    if (b < u->lo || b > u->hi) {
        return 0;
    }
    row = pageW ? page / pageW : 0;
    *bx = (page - row * pageW) * l->pageW + (k & (l->pageW - 1)) - (u->a.x >> l->x);
    *by = row * l->pageH + (k >> l->px) - (u->a.y >> l->y);
    return *bx >= 0 && *by >= 0 && *bx <= (u->a.x % l->blockW + u->a.w - 1) >> l->x && *by <= (u->a.y % l->blockH + u->a.h - 1) >> l->y;
}

/* the block's pixels in the main memory, if the upload fills it whole and this is its state; else 0 */
static const uint8_t *source(const Upload *u, int b, uint32_t is)
{
    const Layout *l = u->a.l;
    int bx, by, px, py;
    uint32_t id;

    if (!u->in.w || !find_block(u, b, &bx, &by) || (bx -= u->left) < 0 || (by -= u->top) < 0 || bx >= u->columns || by >= u->rows) {
        return 0;
    }
    px = ((u->in.x >> l->x) + bx) >> l->px, py = ((u->in.y >> l->y) + by) >> l->py;
    if (u->pages && px >= u->wx0 && px < u->wx1 && py >= u->wy0 && py < u->wy1) {
        id = page_id(u->id, (py - u->py0) * (u->px1 - u->px0) + px - u->px0) + (b & 31) * NEXT;
    } else {
        id = u->id + (by * u->columns + bx) * NEXT;
    }
    return id == is ? u->data + ((by << l->y) + u->in.y - u->a.y) * u->stride + ((bx << l->x) + u->in.x - u->a.x) * l->bits / 8 : 0;
}

/* Are the data those that came the last time? Most of the large ones are the same in each frame for minutes, and to read them all costs more than
 * to draw with them: so when a place had the same data STEADY times, only one part is read in each frame, in turn; and all of them as soon as one
 * has changed. Also when they come again in the same frame: a new room sends other data from the same place then. */
#define STEADY 24
static int same_data(Upload *u)
{
    uint32_t v, all;
    int i, same, recent;

    if (u->sure == gfx_sends) {
        return 1;
    }
    u->sure = gfx_sends;
    if ((u->piece & 0xFFFF) <= PIECE / 16) {
        v = content(u->data, (u->piece & 0xFFFF) * 16);
        same = v == u->check;
        u->check = v;
        return same;
    }
    same = ge_frame - u->read < 3600;
    recent = ge_frame - u->read < 8;
    if (same && (u->again >= 3 || (recent && u->steady >= STEADY))) {
        i = u->turn++ & 7;
        if (data_part(u->data, u->bytes, i) == u->part[i]) {
            u->read = ge_frame;
            return 1;
        }
    }
    for (i = 0, all = u->bytes; i < 8; i++) {
        v = data_part(u->data, u->bytes, i);
        same &= v == u->part[i];
        u->part[i] = v;
        all = mix(all, v);
    }
    u->again = !same ? 0 : u->again + (!recent && u->again < 3);
    u->steady = !same || !recent ? 0 : u->steady + (u->read != ge_frame && u->steady < STEADY);
    u->read = ge_frame;
    same = u->check == (all | 1);
    u->check = all | 1;
    return same;
}

static inline int16_t *upload_place(const Upload *u) { return &s_uploadHash[mix((uintptr_t)u->data ^ u->to, u->xy ^ u->size ^ u->piece) % 256]; }

static void upload_known(Upload *u)
{
    int16_t *p = upload_place(u);

    u->link = *p;
    *p = u - s_upload;
}

static void upload_forget(Upload *u) /* nothing finds it any more */
{
    int16_t *p = upload_place(u);

    for (; *p != u - s_upload; p = &s_upload[*p].link) {
    }
    *p = u->link;
    u->piece = 0;
}

static Upload *new_upload(void)
{
    static uint32_t turn;
    Upload *u, *best = 0;
    int i;

    for (i = 0; i < UPLOADS; i++) { /* one of the next ones that was not there for a while; more than WAITING are not in use */
        u = &s_upload[1 + turn++ % (UPLOADS - 1)];
        if (u->piece && ge_frame - u->frame <= 90) {
            if (u->listed < 0 && (!best || ge_frame - u->frame > ge_frame - best->frame)) {
                best = u;
            }
            if (i < 64 || !best) {
                continue;
            }
            u = best;
        } else if (u->pixels && u->listed >= 0) {
            continue;
        }
        break;
    }
    if (u->piece) {
        upload_forget(u);
    }
    return u;
}

static const uint8_t *s_hasty[32]; /* places whose data changed before they were read */
static int s_hastyCount;

/* are the data still those that came? */
static int unchanged(Upload *u)
{
    static int told;

    if (u->piece && same_data(u)) {
        return 1;
    }
    if (told++ < 8) {
        host_log("texture data for block %x changed before it was read\n", u->a.base);
    }
    s_hasty[s_hastyCount++ % 32] = u->data;
    if (u->piece) {
        upload_forget(u);
    }
    return 0;
}

/* the waiting upload that filled the whole block with this, and where the block's pixels are */
static Upload *waiting(int b, uint32_t is, const uint8_t **pixels)
{
    static int last;
    int i;

    if (last < s_waitingCount && (*pixels = source(&s_upload[s_waiting[last].upload], b, is)) != 0) {
        return &s_upload[s_waiting[last].upload];
    }
    for (i = s_waitingCount - 1; i >= 0; i--) {
        if (b >= s_waiting[i].lo && b <= s_waiting[i].hi && (*pixels = source(&s_upload[s_waiting[i].upload], b, is)) != 0) {
            last = i;
            return &s_upload[s_waiting[i].upload];
        }
    }
    return 0;
}

/* the same, if the data are still there */
static const uint8_t *find_source(int b, uint32_t is, Upload **from)
{
    const uint8_t *data;
    Upload *u = waiting(b, is, &data);

    if (!u || !unchanged(u)) {
        return 0;
    }
    *from = u;
    return data;
}

/* the step that led to this state of the block, 0 = none */
static inline int step_to(int b, uint32_t is)
{
    int i = s_step[b];

    return i < s_stepCount && s_steps[i].b == b && s_steps[i].is == is ? i : 0; /* step 0 has no such number */
}

static int s_lost;

/* The block's data are gone. It gets a new number, so that they are not taken for there when they come again. */
static void lose(int b)
{
    s_lost++;
    s_changes += !!set_number(b, mix(0xA5A5, ++s_unique), 1, 1);
    s_in[b] = state(b);
}

/* brings what waits for this block to s_mem; its page's blocks have their numbers */
static void settle(int b)
{
    uint32_t is = state(b), was = is;
    uint16_t list[32];
    uint8_t *pixels;
    int n = 0, i, bx, by;

    if (s_in[b] == is || s_raw) {
        return;
    }
    for (i = step_to(b, is); i && s_in[b] != was; i = s_steps[i].before) {
        list[n++] = i;
        was = s_steps[i].was;
    }
    if (s_in[b] != was) {
        Upload *u;
        const uint8_t *from = find_source(b, was, &u);

        if (!from) {
            lose(b);
            return;
        }
        pixels = block_mem(b);
        copy_block(u->a.psm, pixels, from, u->stride);
        block_done(b, pixels);
    }
    while (n > 0) {
        Upload *u = &s_upload[s_steps[list[--n]].upload];

        if (!unchanged(u) || !find_block(u, b, &bx, &by)) {
            lose(b);
            return;
        }
        pixels = block_mem(b);
        copy_part(&u->a, u->data, u->stride, pixels, bx + (u->a.x >> u->a.l->x), by + (u->a.y >> u->a.l->y));
        block_done(b, pixels);
    }
    s_in[b] = is;
}

/* before anybody looks at the numbers of these blocks */
static void need(Range r)
{
    int page;

    for (page = r.lo >> 5; page <= r.hi >> 5; page++) {
        if (s_page[page & (PAGES - 1)].step) {
            blocks_now(page & (PAGES - 1));
        }
    }
}

/* before the blocks of the range are read or changed in part */
static void settle_range(Range r)
{
    int b;

    need(r);
    for (b = r.lo; b <= r.hi; b++) {
        settle(b & (BLOCKS - 1));
    }
}

/* the block's state changes by a part of an upload that waits; 0 = that cannot be written down */
static int add_step(int b, uint32_t was, uint32_t is, int upload)
{
    int before = s_in[b] == was ? 0 : step_to(b, was), n, i;

    for (n = 0, i = before; i; i = s_steps[i].before) {
        n++;
    }
    if (n >= 31 || s_stepCount == STEPS) {
        return 0;
    }
    s_steps[s_stepCount] = (struct Step){ was, is, b, upload, before };
    s_step[b] = s_stepCount++;
    return 1;
}

/* a block that the upload fills in part; bx, by: in the page. waits: the upload waits; else its data are copied now */
static int part(Upload *u, int waits, int b, int bx, int by)
{
    uint32_t was, key, is;
    struct Part *set, *p = 0;
    uint8_t *pixels;
    int single, i, lost;

    if (s_page[b >> 5].step) {
        blocks_now(b >> 5);
    }
    was = state(b), key = mix(mix(was, u->id), b);
    single = number(LOW, b) == number(HIGH, b);
    set = &s_parts[key % (PARTS / 4) * 4];
    for (i = 0; single && i < 4; i++) {
        if (set[i].key == key) {
            p = &set[i];
            if (p->is == was || (waits && add_step(b, was, p->is, u - s_upload))) {
                return set_number(b, p->is, 1, 1);
            }
        }
    }
    lost = s_lost;
    settle(b);
    if (waits && !unchanged(u)) { /* it waited in s_pageSteps */
        lose(b);
        return 3;
    }
    if (s_lost != lost) {
        was = state(b), p = 0, single = 0;
    }
    pixels = block_mem(b);
    is = !copy_part(&u->a, u->data, u->stride, pixels, bx, by) ? was : p ? p->is : content(pixels, 256);
    block_done(b, pixels);
    if (single && !p) {
        set[s_partTurn++ % 4] = (struct Part){ key, is };
    }
    s_in[b] = is;
    return is != was && set_number(b, is, 1, 1);
}

/* the blocks of one page that the upload touches (px, py: in the buffer), but does not fill all */
static int apply_page(Upload *u, int px, int py, int waits)
{
    const Layout *l = u->a.l;
    const int x0 = u->a.x >> l->x, y0 = u->a.y >> l->y, x1 = (u->a.x + u->a.w - 1) >> l->x, y1 = (u->a.y + u->a.h - 1) >> l->y;
    const int first = ((u->page + py * u->pageW + px) & (PAGES - 1)) * 32, left = px << l->px, top = py << l->py;
    const int fromX = left > x0 ? left : x0, toX = left + l->pageW - 1 < x1 ? left + l->pageW - 1 : x1;
    const int fromY = top > y0 ? top : y0, toY = top + l->pageH - 1 < y1 ? top + l->pageH - 1 : y1;
    int bx, by, changed = 0;

    for (by = fromY; by <= toY; by++) {
        const uint8_t *order = l->order + ((by - top) << l->px) - left;
        const int y = by - y0 - u->top, inside = y >= 0 && y < u->rows;

        for (bx = fromX; bx <= toX; bx++) {
            const int x = bx - x0 - u->left, b = first + order[bx];

            if (inside && x >= 0 && x < u->columns) {
                changed |= set_number(b, u->id + (y * u->columns + x) * NEXT, 1, 1);
            } else {
                changed |= part(u, waits, b, bx, by);
            }
        }
    }
    return changed;
}

/* the numbers of the page's blocks, from the last ones on that were right */
static void blocks_now(int page)
{
    Page *p = &s_page[page];
    const uint32_t low = p->number[LOW], high = p->number[HIGH], changed = p->changed;
    const int lost = s_lost;
    uint16_t list[MOST_STEPS];
    int n = 0, i;

    for (i = p->step; i; i = s_pageSteps[i].before) {
        list[n++] = i;
    }
    p->step = 0;
    p->number[LOW] = s_pageSteps[list[n - 1]].was[LOW], p->number[HIGH] = s_pageSteps[list[n - 1]].was[HIGH];
    p->whole = s_pageSteps[list[n - 1]].whole, p->made = 3;
    prof_count[COUNT_PAGES] += n;
    while (n > 0) {
        const struct PageStep *s = &s_pageSteps[list[--n]];

        apply_page(&s_upload[s->upload], s->px, s->py, 1);
    }
    if (s_lost == lost) { /* they make the same numbers as before */
#ifdef MEM_TRACE
        if (page_number(page, LOW) != low || page_number(page, HIGH) != high) {
            host_log("TEST: page %x: 1 wrong number\n", page);
        }
#endif
        if (!p->whole) {
            p->number[LOW] = low, p->number[HIGH] = high, p->made = 3;
        }
        p->changed = changed;
    }
}

static int apply_part(Upload *u, int px, int py, int k, int waits);
static inline struct Turned *turned(const Upload *u, const Page *p, int k, uint32_t *key) /* p's numbers are right */
{
    struct Turned *t;

    *key = mix(mix(page_id(u->id, k), p->number[LOW]), p->number[HIGH]) | 1;
    t = &s_turned[(*key >> 1) % 512 * 2];
    t += t->key != *key && (t[1].key == *key || (int)(t->used - t[1].used) > 0); /* it, or the place of the one that was not needed for longer */
    t->used = s_turnedCount++;
    return t;
}

/* a page that the upload touches, the k-th, but does not fill: what it becomes is not known */
static SELDOM int turn_page(Upload *u, int px, int py, int k, int waits)
{
    const int page = (u->page + py * u->pageW + px) & (PAGES - 1), made = (s_page[page].whole | s_page[page].made) == 3;
    struct Turned *t;
    uint32_t key;
    int changed, lost;

    if (s_page[page].step) {
        blocks_now(page);
    }
    page_number(page, LOW), page_number(page, HIGH);
    t = turned(u, &s_page[page], k, &key);
    if (!made && waits && t->key == key) {
        return apply_part(u, px, py, k, waits);
    }
    lost = s_lost;
    prof_count[COUNT_PAGES]++;
    changed = apply_page(u, px, py, waits);
    if (s_lost == lost) {
        t->key = key, t->number[LOW] = page_number(page, LOW), t->number[HIGH] = page_number(page, HIGH);
    }
    return changed;
}

/* the same if it is known: its blocks can wait */
static int apply_part(Upload *u, int px, int py, int k, int waits)
{
    const int page = (u->page + py * u->pageW + px) & (PAGES - 1);
    Page *p = &s_page[page];
    uint32_t key;

    if (waits && (p->whole | p->made) == 3) {
        const struct Turned *t = turned(u, p, k, &key);

        if (t->key == key) {
            const int n = p->step ? s_pageSteps[p->step].n + 1 : 1;

            if (t->number[LOW] == p->number[LOW] && t->number[HIGH] == p->number[HIGH]) {
                return 0;
            }
            if (n < MOST_STEPS && s_pageStepCount < PAGE_STEPS) {
                s_pageSteps[s_pageStepCount] = (struct PageStep){ { p->number[LOW], p->number[HIGH] }, u - s_upload, p->step, page, px, py, p->whole, n };
                *p = (Page){ { t->number[LOW], t->number[HIGH] }, s_changes + 1, s_pageStepCount++, 0, 3 };
                return 1;
            }
        }
    }
    return turn_page(u, px, py, k, waits);
}

/* the whole blocks that are still as this upload left them: into s_mem. All blocks have their numbers. */
static void settle_upload(const Upload *u)
{
    const Layout *l = u->a.l;
    const int x0 = u->in.x >> l->x, y0 = u->in.y >> l->y;
    int bx, by;

    for (by = 0; u->in.w && by < u->rows; by++) {
        for (bx = 0; bx < u->columns; bx++) {
            int b = block_at(l, u->a.base, u->a.width, x0 + bx, y0 + by), px = (x0 + bx) >> l->px, py = (y0 + by) >> l->py;
            const Page *p = &s_page[b >> 5];

            if (p->whole & 1 && !(u->pages && px >= u->wx0 && px < u->wx1 && py >= u->wy0 && py < u->wy1
                                  && p->number[LOW] == page_id(u->id, (py - u->py0) * (u->px1 - u->px0) + px - u->px0))) {
                bx = ((px + 1) << l->px) - 1 - x0; /* the page is another one's */
                continue;
            }
            if (s_in[b] != state(b) && source(u, b, state(b))) {
                settle(b);
            }
        }
    }
}

/* the same block by block */
static __attribute__((noinline)) int apply_blocks(Upload *u, int waits)
{
    const Layout *l = u->a.l;
    const int x0 = u->a.x >> l->x, y0 = u->a.y >> l->y, x1 = (u->a.x + u->a.w - 1) >> l->x, y1 = (u->a.y + u->a.h - 1) >> l->y;
    int bx, by, changed = 0;

    for (by = y0; by <= y1; by++) {
        for (bx = x0; bx <= x1; bx++) {
            const int x = bx - x0 - u->left, y = by - y0 - u->top, b = block_at(l, u->a.base, u->a.width, bx, by);

            if (x >= 0 && x < u->columns && y >= 0 && y < u->rows) {
                changed |= set_number(b, u->id + (y * u->columns + x) * NEXT, 1, 1);
            } else {
                changed |= part(u, waits, b, bx, by);
            }
        }
    }
    return changed;
}

/* the whole blocks of an upload that does not wait: into s_mem */
static SELDOM void copy_now(const Upload *u)
{
    const Layout *l = u->a.l;
    int bx, by;

    for (by = 0; u->in.w && by < u->rows; by++) {
        for (bx = 0; bx < u->columns; bx++) {
            int b = block_at(l, u->a.base, u->a.width, (u->in.x >> l->x) + bx, (u->in.y >> l->y) + by);
            uint32_t is = state(b);
            const uint8_t *from = s_in[b] != is ? source(u, b, is) : 0;

            if (from) {
                uint8_t *pixels = block_mem(b);

                copy_block(u->a.psm, pixels, from, u->stride);
                block_done(b, pixels);
                s_in[b] = is;
            }
        }
    }
}

static inline int apply_palette(Upload *u, int waits)
{
    uint32_t *low = &s_number[LOW][u->lo], *high = &s_number[HIGH][u->lo], id = u->id, other = 0;
    Page *p = &s_page[u->lo >> 5];
    int i;

    if (p->step | p->whole) {
        return apply_blocks(u, waits);
    }
    for (i = 0; i < 4; i++, id += NEXT) {
        other |= (low[i] ^ id) | (high[i] ^ id);
        low[i] = high[i] = id;
    }
    if (!other) {
        return 0;
    }
    p->made = 0;
    p->changed = s_changes + 1;
    s_kept[u->lo >> 5].valid = 0;
    return 1;
}

/* The numbers of all pages that the upload touches. waits: its data stay where they are, else they are copied now. */
static inline void apply(Upload *u, int waits)
{
    int changed = 0;

    if (u->pages) {
        int px, py, k = 0;

        for (py = u->py0; py < u->py1; py++) {
            int page = u->page + py * u->pageW + u->px0;

            for (px = u->px0; px < u->px1; px++, page++, k++) {
                if (px >= u->wx0 && px < u->wx1 && py >= u->wy0 && py < u->wy1) {
                    Page *p = &s_page[page & (PAGES - 1)];
                    const uint32_t id = page_id(u->id, k);

                    if (p->number[LOW] != id || p->number[HIGH] != id || p->whole != 3) {
                        *p = (Page){ { id, id }, s_changes + 1, 0, 3, 0 };
                        changed = 1;
                    }
                } else {
                    changed |= apply_part(u, px, py, k, waits);
                }
            }
        }
    } else {
        changed = u->palette ? apply_palette(u, waits) : apply_blocks(u, waits);
    }
    s_changes += !!changed;
    if (!waits) {
        copy_now(u);
    }
}

/* is the page again what its blocks' numbers say? */
static int is_kept(int page)
{
    const Page *p = &s_page[page];
    const struct Kept *k = &s_kept[page];
    uint32_t in;

    if (!k->valid || k->number[LOW] != p->number[LOW] || k->number[HIGH] != p->number[HIGH]) {
        return 0;
    }
    for (in = k->in; in; in &= in - 1) {
        const int b = page * 32 + __builtin_ctz(in);

        if (s_in[b] != state(b)) {
            return 0;
        }
    }
    return 1;
}

static void keep(int page)
{
    const Page *p = &s_page[page];
    struct Kept *k = &s_kept[page];
    int i;

    if (!k->valid && !p->whole && p->made == 3) {
        *k = (struct Kept){ { p->number[LOW], p->number[HIGH] }, 0, 1 };
        for (i = 0; i < 32; i++) {
            k->in |= (uint32_t)(s_in[page * 32 + i] == state(page * 32 + i)) << i;
        }
    }
}

/* At the end of a frame. What was replaced in this frame will most likely be replaced in the next one: uploads whose data have been there for
 * long wait until then, and until the one after it: many textures change in every second picture only. */
static void nearer(void);
static uint32_t s_nearer; /* textures that went to the GE's memory */

/* Will it come again in the next frame? One that came for the first time after a pause may be a room's, sent once: nobody would send its data again. */
static int s_allOver; /* nothing may wait where it is */
static inline int goes_on(const Upload *u) { return !s_allOver && u->lasting && u->count >= 4 && u->round == s_round && u->piece; }

void mem_frame(void)
{
    ProfMark start = prof_begin();
    int i, left = 0;

    nearer();
    gfx_sends++;
    for (i = 1; i < s_pageStepCount; i++) {
        Page *p = &s_page[s_pageSteps[i].page];

        if (p->step == i) {
            if (is_kept(s_pageSteps[i].page)) {
                p->step = 0;
            } else {
                blocks_now(s_pageSteps[i].page);
            }
        }
    }
    for (i = 1; i < s_stepCount; i++) {
        if (s_step[s_steps[i].b] == i) {
            settle(s_steps[i].b);
        }
    }
    for (i = 0; i < s_waitingCount; i++) {
        Upload *u = &s_upload[s_waiting[i].upload];

        if (!goes_on(u)) {
            settle_upload(u);
        }
    }
    for (i = 0; i < s_waitingCount; i++) {
        Upload *u = &s_upload[s_waiting[i].upload];

        if (!goes_on(u)) {
            u->listed = -1;
        } else {
            u->listed = left;
            s_waiting[left++] = s_waiting[i];
        }
    }
    s_waitingCount = left;
    for (i = 1; i < s_pageStepCount; i++) {
        keep(s_pageSteps[i].page);
    }
#ifdef MEM_TRACE
    test_blocks();
#endif
    s_stepCount = s_pageStepCount = 1;
    s_changes++; /* each lookup is made once in each picture: ge_frame */
    s_round++;
    gfx_stats.uploadTime += prof_end(PROF_UPLOAD, start);
}

/* Some of the main memory gets other data now, or none: what waits there is taken over, and its places are new ones when they come again. */
void mem_sources_gone(int (*gone)(const void *data))
{
    int i;

    s_allOver = 1;
    mem_frame();
    s_allOver = 0;
    for (i = 1; i < UPLOADS; i++) {
        if (s_upload[i].piece && gone(s_upload[i].data)) {
            upload_forget(&s_upload[i]);
        }
    }
}

/* The callers of sceGsExecLoadImage use the place again: a file in a menu's work memory, the colors of the next effect. But a battle sends its
 * pictures with it in each frame, the same ones. */
int gfx_upload_now;

/* do different data come from this place in one frame? Then the first are gone when the next ones come. */
static SELDOM int shared(uint32_t id, const uint8_t *data)
{
    static struct { const uint8_t *data; uint32_t id, frame, shared; } place[256];
    int i = mix(1, (uintptr_t)data) % 256;

    if (place[i].data != data) {
        place[i].data = data, place[i].shared = 0;
    } else if (place[i].frame == ge_frame && place[i].id != id) {
        place[i].shared = ge_frame;
    }
    place[i].id = id, place[i].frame = ge_frame;
    return place[i].shared && ge_frame - place[i].shared < 600;
}

static void upload_id(Upload *u)
{
    u->id = mix(mix(mix(u->check, u->a.w << 8 | u->a.psm), u->bytes > WHOLE ? (uintptr_t)u->data : 0), u->a.y << 16 | u->a.x);
}

/* other data come from the place */
static SELDOM Upload *other_data(Upload *u)
{
    if (u->listed >= 0) { /* others may still want the first ones */
        const uint32_t piece = u->piece;
        Upload *old = u;

        upload_forget(old);
        u = new_upload();
        *u = *old;
        u->piece = piece;
        u->listed = -1;
        upload_known(u);
    }
    u->count = u->all = 1;
    u->lasting = 0;
    upload_id(u);
    return u;
}

/* The same upload as before comes again, but its data may be others. */
static inline void upload(Upload *u)
{
    const uint32_t passed = ge_frame - u->frame;
    int waits = 0;

    if (u->low) {
        ge_picture_end(u->lo, u->hi);
    }
    if (same_data(u)) {
        if (passed) {
            u->count = passed > 8 ? 1 : u->count < 0x7FFF ? u->count + 1 : u->count;
            u->all = passed > 3600 ? 1 : u->all < 0x7FFF ? u->all + 1 : u->all;
            u->lasting = u->all >= 4;
        }
        waits = (passed <= 8 || u->lasting) && u->stays && s_waitingCount < WAITING;
    } else {
        u = other_data(u);
    }
    if ((gfx_upload_now | u->hasty) && (shared(u->id, u->data) || u->count < 32)) {
        waits = 0;
    }
    u->frame = ge_frame;
    u->round = s_round;
    if (waits && u->listed < 0) {
        u->listed = s_waitingCount;
        s_waiting[s_waitingCount].upload = u - s_upload, s_waiting[s_waitingCount].lo = u->lo, s_waiting[s_waitingCount++].hi = u->hi;
    }
    apply(u, waits);
    s_upload[s_last].next = u - s_upload;
    s_last = u - s_upload;
}

/* the first time from this place to that one; 0 = not one of the usual ones */
static SELDOM Upload *first_upload(const uint8_t *src, int quadwords)
{
    const Layout *l = s_t.l;
    const int bits = l->bits, row = s_t.at / s_t.w;
    int n = quadwords * 128 / bits, x0, x1, y0, y1, i;
    Upload *u;
    Range r;
    Area a;

    n = n > s_t.total - s_t.at ? s_t.total - s_t.at : n;
    if (n <= 0 || quadwords > 0x7FFF || s_t.psm == CT24 || s_t.psm == T8H || s_t.psm == T4HL || s_t.psm == T4HH || s_t.at % s_t.w || n % s_t.w || ((s_t.x | s_t.w) & 1 && bits == 4)) {
        return 0;
    }
    a = (Area){ s_t.psm, s_t.base, s_t.width, s_t.x, s_t.y + row, s_t.w, n / s_t.w, l };
    r = blocks_of(l, a.base, a.width, a.x, a.y, a.w, a.h);
    x0 = (a.x + l->blockW - 1) >> l->x, x1 = (a.x + a.w) >> l->x, y0 = (a.y + l->blockH - 1) >> l->y, y1 = (a.y + a.h) >> l->y;
    u = new_upload();
    *u = (Upload){ .data = src, .to = s_t.to, .xy = s_t.xy, .size = s_t.size, .piece = quadwords | row << 16, .pixels = n, .rowsIn = a.h, .a = a, .in = a, .stride = a.w * bits / 8,
                   .bytes = quadwords * 16, .lo = r.lo, .hi = r.hi, .low = a.base < 0x2E00,
                    .palette = a.psm == CT32 && !((a.base & 3) | a.x | a.y) && a.w == 16 && a.h == 16, .listed = -1, .frame = ge_frame, .read = ge_frame - 3600, .sure = gfx_sends - 1 };
    if (x1 <= x0 || y1 <= y0) {
        u->in.w = 0;
    } else {
        u->left = x0 - (a.x >> l->x), u->top = y0 - (a.y >> l->y), u->columns = x1 - x0, u->rows = y1 - y0;
        u->in.x = x0 << l->x, u->in.y = y0 << l->y, u->in.w = (x1 - x0) << l->x, u->in.h = (y1 - y0) << l->y;
    }
    u->pageW = bits <= 8 ? a.width >> 1 : a.width;
    /* page by page, if a block has one place in it, and more than a palette comes */
    if (!(a.base & 31) && u->pageW && a.x + a.w <= u->pageW << (l->x + l->px) && (a.w * a.h * bits > 8192 || !u->in.w || u->columns * u->rows < 4) && r.hi - r.lo < BLOCKS - 1) {
        u->pages = 1;
        u->page = a.base >> 5;
        u->px0 = a.x >> (l->x + l->px), u->px1 = ((a.x + a.w - 1) >> (l->x + l->px)) + 1;
        u->py0 = a.y >> (l->y + l->py), u->py1 = ((a.y + a.h - 1) >> (l->y + l->py)) + 1;
        if (u->in.w) {
            u->wx0 = (x0 + l->pageW - 1) >> l->px, u->wx1 = x1 >> l->px, u->wy0 = (y0 + l->pageH - 1) >> l->py, u->wy1 = y1 >> l->py;
        }
    }
    u->stays = ee_ps2((uint32_t)src) < EE_HI && r.hi - r.lo < BLOCKS - 1
               && a.x + a.w <= a.width * 64 && !(a.width == 1 && bits <= 8 && a.y + a.h > l->pageH << l->y); /* else it lies over itself */
    for (i = 0; i < 32; i++) {
        u->hasty |= s_hasty[i] == src;
    }
    upload_known(u);
    return u;
}

static SELDOM Upload *find_upload(const uint8_t *data, uint32_t piece)
{
    int i = s_uploadHash[mix((uintptr_t)data ^ s_t.to, s_t.xy ^ s_t.size ^ piece) % 256];

    for (; i; i = s_upload[i].link) {
        const Upload *u = &s_upload[i];

        if (u->data == data && u->to == s_t.to && u->xy == s_t.xy && u->size == s_t.size && u->piece == piece) {
            break;
        }
    }
    return &s_upload[i];
}

/* other bits of the words, or pieces of rows: the number tells the data only if the whole area comes in one piece and covers its bits */
static SELDOM void upload_other(const uint8_t *src, int quadwords)
{
    const Layout *l = s_t.l;
    const int bits = s_t.psm == CT24 ? 24 : s_t.psm == T8H ? 8 : s_t.psm >= T4HL && s_t.psm < Z32 ? 4 : l->bits, row = s_t.at / s_t.w;
    int n = quadwords * 128 / bits, i, blocks, whole;
    uint32_t id;
    Range r;
    Area a;

    n = n > s_t.total - s_t.at ? s_t.total - s_t.at : n;
    if (n <= 0) {
        return;
    }
    a = (Area){ s_t.psm, s_t.base, s_t.width, s_t.x, s_t.y + row, s_t.w, (n + s_t.at % s_t.w + s_t.w - 1) / s_t.w, l };
    r = blocks_of(l, a.base, a.width, a.x, a.y, a.w, a.h);
    if (a.base < 0x2E00 && a.psm < T8H) {
        ge_picture_end(r.lo, r.hi);
    }
    blocks = s_t.at == 0 && n == s_t.total && a.x % 8 == 0 && a.y % 8 == 0 && a.w % 8 == 0 && a.h % 8 == 0;
    whole = blocks && (s_t.psm == T8H || s_t.psm == CT24);
    id = mix(mix(whole ? content(src, quadwords * 16) : 0, a.w << 8 | a.psm), (uintptr_t)src);
    need(r);
    if (!whole || mark(&a, id, 1)) {
        int changed = 0;

        settle_range(r);
        i = 0;
        if (blocks && s_t.psm >= T8H) {
            changed = put_high(&a, src);
            i = n;
        }
        for (; i < n; i++) {
            int at = s_t.at + i;

            changed |= put_pixel(s_t.x + at % s_t.w, s_t.y + at / s_t.w, src, i);
        }
        if (whole || changed) {
            mark(&a, whole ? id : mix(0x5A5A, ++s_unique), 0);
            area_is_in(&a);
        }
    }
    s_t.at += n;
}

void mem_transfer(const void *data, int quadwords)
{
    Upload *u = &s_upload[s_upload[s_last].next];
    const uint32_t piece = quadwords | s_t.row << 16;
    ProfMark start;

    if (s_t.at >= s_t.total || BITS(s_t.to, 24, 6) >= Z32) {
        return;
    }
    start = prof_begin();
#ifdef MEM_TRACE
    test_upload(data, quadwords);
#endif
    gfx_stats.uploads++;
    gfx_stats.uploadBytes += quadwords * 16;
    if (u->piece != piece || u->data != data || u->to != s_t.to || u->xy != s_t.xy || u->size != s_t.size) {
        u = find_upload(data, piece);
        if (u == s_upload) {
            transfer_registers();
            u = first_upload(data, quadwords);
        }
    }
    if (u) {
        s_t.at += u->pixels;
        s_t.row += u->rowsIn;
        upload(u);
    } else {
        upload_other(data, quadwords);
        s_t.row = s_t.at / s_t.w;
    }
    gfx_stats.uploadTime += prof_end(PROF_UPLOAD, start);
}

/* The map sends its 72 palettes twice in a picture, all of them in one packet, and nearly all stay the same for minutes: only those that the game
 * has written to are read again (gfx_map_colors, set in game/patches.py), and one of the others in each picture. The same numbers as in upload(). */
#define MAP_COLORS 72
#define MAP_COLORS_WORDS (0x460 / 4) /* tag, four registers, tag, 256 colors */
uint8_t gfx_map_colors[MAP_COLORS];

int mem_map_colors(const uint32_t *packet) /* 0 = it is another packet */
{
    static struct { uint32_t id; uint16_t block, known; } row[MAP_COLORS];
    static uint32_t applied, turn; /* applied: s_changes then */
    const uint32_t *p = packet;
    ProfMark start = prof_begin();
    int i, k, changed = 0;

    ge_flush();
    if (!gfx_map_colors[turn % MAP_COLORS]) {
        gfx_map_colors[turn % MAP_COLORS] = 2;
    }
    turn++;
    for (i = 0; i < MAP_COLORS; i++, p += MAP_COLORS_WORDS) {
        if (gfx_map_colors[i]) {
            uint32_t id = mix(mix(mix(content((const uint8_t *)(p + 24), 1024), 16 << 8 | CT32), 0), 0);

            if (p[5] >> 14 != 4 || p[6] != R_BITBLTBUF || p[8] | p[9] || p[10] != R_TRXPOS || p[12] != 16 || p[13] != 16 || p[14] != R_TRXREG || p[16] | p[17]
                || p[18] != R_TRXDIR || p[20] != 0x8040) {
                return 0;
            }
            if (id != row[i].id || p[5] != (0x10000 | row[i].block)) {
                if (gfx_map_colors[i] == 2 && row[i].known) {
                    gfx_note("a palette of the map changed, but nothing told so:", i);
                }
                row[i].id = id, row[i].block = p[5], row[i].known = 0;
            }
        }
    }
    for (i = 0, p = packet; i < MAP_COLORS; i++, p += MAP_COLORS_WORDS) {
        const int block = row[i].block;

        if (block < 0x2E00) {
            ge_picture_end(block, block + 3);
        }
        if (row[i].known && s_page[block >> 5].changed <= applied) {
            continue;
        }
        for (k = 0; k < 4; k++) {
            const uint32_t v = row[i].id + k * NEXT;
            const int b = block + k;

            changed |= set_number(b, v, 1, 1);
            if (s_in[b] != v) {
                uint8_t *pixels = block_mem(b);

                copy_block(CT32, pixels, (const uint8_t *)(p + 24) + (k >> 1) * 512 + (k & 1) * 32, 64);
                block_done(b, pixels);
                s_in[b] = v;
            }
        }
        row[i].known = 1;
    }
    memset(gfx_map_colors, 0, sizeof gfx_map_colors);
    s_changes += !!changed;
    applied = s_changes;
    p -= MAP_COLORS_WORDS; /* the registers after the last one */
    gs[R_BITBLTBUF] = (uint64_t)p[5] << 32;
    gs[R_TRXPOS] = 0, gs[R_TRXREG] = 16ULL << 32 | 16, gs[R_TRXDIR] = 0;
    s_t.at = s_t.total = 0;
    gs_version++;
#ifdef MEM_TRACE
    for (i = 0, p = packet; i < MAP_COLORS; i++, p += MAP_COLORS_WORDS) {
        s_t.to = p[5], s_t.xy = 0, s_t.size = 16 << 16 | 16, s_t.at = 0, s_t.total = 256;
        test_upload((const uint8_t *)(p + 24), 64);
    }
    s_t.at = s_t.total;
#endif
    gfx_stats.uploads += MAP_COLORS;
    gfx_stats.uploadBytes += MAP_COLORS * 1024;
    gfx_stats.uploadTime += prof_end(PROF_UPLOAD, start);
    return 1;
}

/* a pixel's bits from the GS memory */
static uint32_t get_pixel(int psm, int base, int width, int x, int y)
{
    const Layout *l = layout(psm);
    const int at = block_at(l, base, width, x / l->blockW, y / l->blockH);
    const uint8_t *b = block_mem(at);
    int in = y % l->blockH * l->blockW + x % l->blockW, n;

    switch (psm) {
    case CT32: return ((const uint32_t *)b)[s_pixel32[in]];
    case CT24: return ((const uint32_t *)b)[s_pixel32[in]] & 0xFFFFFF;
    case CT16: case CT16S: return ((const uint16_t *)b)[s_pixel16[in]];
    case T8: return b[s_pixel8[in]];
    case T8H: return b[s_pixel32[in] * 4 + 3];
    case T4HL: return b[s_pixel32[in] * 4 + 3] & 15;
    case T4HH: return b[s_pixel32[in] * 4 + 3] >> 4;
    case T4: n = s_pixel4[in]; return b[n >> 1] >> (n & 1) * 4 & 15;
    }
    return 0;
}

static int pixel_bits(int psm) { return psm == CT32 ? 32 : psm == CT24 || psm == Z24 ? 24 : layout(psm)->bits == 16 ? 16 : psm == T8 || psm == T8H ? 8 : 4; }

/* GS memory -> main memory */
void mem_store(const uint64_t *regs, void *destination)
{
    int base = BITS(regs[0], 0, 14), width = BITS(regs[0], 16, 6), psm = BITS(regs[0], 24, 6);
    int x0 = BITS(regs[2], 0, 11), y0 = BITS(regs[2], 16, 11), w = BITS(regs[4], 0, 12), h = BITS(regs[4], 32, 12), x, y, bits = pixel_bits(psm);
    uint8_t *out = destination;
    Range r;

    if (psm >= Z32) {
        if (psm == Z24 && base == 0x2100 && width == 8) {
            ge_depth_read(x0, y0, w, h, out);
        } else {
            gfx_note("GS store of depth, BITBLTBUF", (uint32_t)regs[0]);
        }
        return;
    }
    r = range(layout(psm), base, width, x0, y0, w, h);
    ge_sides_out(r.lo, r.hi);
    if (base < 0x2E00 && ge_picture_read(base, width, psm, x0, y0, w, h, out)) {
        return;
    }
    settle_range(r);
    for (y = y0; y < y0 + h; y++) {
        for (x = x0; x < x0 + w; x++) {
            uint32_t v = get_pixel(psm, base, width, x, y);

            if (bits == 4) {
                *out = (x - x0) & 1 ? (*out & 15) | v << 4 : v;
                out += (x - x0) & 1;
            } else {
                memcpy(out, &v, bits / 8);
                out += bits / 8;
            }
        }
    }
}

/* GS memory -> GS memory */
static void copy_local(void)
{
    int base = BITS(gs[R_BITBLTBUF], 0, 14), width = BITS(gs[R_BITBLTBUF], 16, 6), psm = BITS(gs[R_BITBLTBUF], 24, 6);
    int x0 = BITS(gs[R_TRXPOS], 0, 11), y0 = BITS(gs[R_TRXPOS], 16, 11), x, y;
    Area a = { s_t.psm, s_t.base, s_t.width, s_t.x, s_t.y, s_t.w, s_t.h, s_t.l };
    float at[2];

    if (psm >= Z32 || s_t.psm >= Z32 || pixel_bits(psm) != pixel_bits(s_t.psm) || s_t.w == 0 || s_t.h == 0) {
        gfx_note("GS local copy, formats", psm << 8 | s_t.psm);
        return;
    }
    if (ge_picture((uint64_t)psm << 20 | width << 14 | base, at) || (s_t.base < 0x1A00 && s_t.psm < T8H)) {
        gfx_note("GS local copy with a picture, from", base);
        return;
    }
#ifdef MEM_TRACE
    test_copy(base, width, psm, x0, y0);
#endif
    settle_range(range(layout(psm), base, width, x0, y0, s_t.w, s_t.h));
    settle_range(range(s_t.l, s_t.base, s_t.width, s_t.x, s_t.y, s_t.w, s_t.h));
    for (y = 0; y < s_t.h; y++) {
        for (x = 0; x < s_t.w; x++) {
            uint32_t v = get_pixel(psm, base, width, x0 + x, y0 + y);

            put_pixel(s_t.x + x, s_t.y + y, (const uint8_t *)&v, 0);
        }
    }
    mark(&a, mix(0x5A5A, ++s_unique), 0);
    area_is_in(&a);
}

/* alpha: 0 = what is there keeps its alpha; else up to 255 for 1 */
void mem_drawn(int base, int width, int w, int h, int alpha, const uint32_t *from, int stride)
{
    const Layout *l = layout(CT32);
    const Area a = { alpha ? CT32 : CT24, base, width, 0, 0, w, h, l };
    int x, y;

    settle_range(range(l, base, width, 0, 0, w, h));
    for (y = 0; y < h; y++, from += stride) {
        for (x = 0; x < w; x++) {
            const int b = block_at(l, base, width, x >> 3, y >> 3), n = s_pixel32[(y & 7) * 8 + (x & 7)];
            uint32_t *to = (uint32_t *)block_mem(b);

            to[n] = (from[x] & 0xFFFFFF) | (alpha ? ((from[x] >> 24) + 1) >> 1 << 24 : to[n] & 0xFF000000);
#ifdef MEM_TRACE
            memcpy(s_ref + b * 256 + n * 4, to + n, 4);
#endif
            block_done(b, (const uint8_t *)to);
        }
    }
    mark(&a, mix(0x5A5A, ++s_unique), 0);
    area_is_in(&a);
}

/* ---------------------------------------------------------------- textures */

/* the halves of the words that a format reads */
static inline int reads_low(int psm) { return psm < T8H || psm >= Z32; }
static inline int reads_high(int psm) { return psm == CT32 || psm >= T8H; }

static inline uint32_t block_number(int psm, int b)
{
    return !reads_high(psm) ? number(LOW, b) : !reads_low(psm) ? number(HIGH, b) : state(b);
}

/* The number of a part of a page (blocks), by the page's numbers and the part: as a rule known without a look at its blocks */
static uint32_t s_piecesCount;
static struct Piece { uint32_t key, version, used, unused; } s_pieces[1024] __attribute__((aligned(64)));

static uint32_t part_version(int page, int low, int high, const Layout *l, int x0, int x1, int y0, int y1)
{
    struct Piece *known = 0;
    const int lost = s_lost;
    uint32_t key = 0, v = 1;
    int x, y;

    if (s_page[page].step || (x1 - x0) * (y1 - y0) > 8) {
        key = mix((uintptr_t)l->order, x0 | x1 << 4 | y0 << 8 | y1 << 12 | low << 16 | high << 17);
        key = low ? mix(key, page_number(page, LOW)) : key;
        key = (high ? mix(key, page_number(page, HIGH)) : key) | 1;
        known = &s_pieces[(key >> 1) % 512 * 2];
        known += known->key != key && (known[1].key == key || (int)(known->used - known[1].used) > 0); /* as in turned() */
        known->used = s_piecesCount++;
        if (known->key == key) {
            return known->version;
        }
        if (s_page[page].step) {
            blocks_now(page);
        }
    }
    for (y = y0; y < y1; y++) {
        for (x = x0; x < x1; x++) {
            const int b = page * 32 + l->order[y << l->px | x];

            v = low ? mix(v, number(LOW, b)) : v;
            v = high ? mix(v, number(HIGH, b)) : v;
        }
    }
    if (known && s_lost == lost) {
        known->key = key, known->version = v;
    }
    return v;
}

static uint32_t area_version(int psm, int base, int width, int x, int y, int w, int h)
{
    const Layout *l = layout(psm);
    const int x0 = x >> l->x, x1 = ((x + w - 1) >> l->x) + 1, y0 = y >> l->y, y1 = ((y + h - 1) >> l->y) + 1, low = reads_low(psm), high = reads_high(psm);
    const int pageW = l->bits <= 8 ? width >> 1 : width;
    int px, py, bx, by;
    uint32_t v = 1;

    if (base & 31) {
        for (by = y0; by < y1; by++) {
            for (bx = x0; bx < x1; bx++) {
                const int b = block_at(l, base, width, bx, by);

                if (s_page[b >> 5].step) {
                    blocks_now(b >> 5);
                }
                v = low ? mix(v, number(LOW, b)) : v;
                v = high ? mix(v, number(HIGH, b)) : v;
            }
        }
        return v;
    }
    for (py = y0 >> l->py; py <= (y1 - 1) >> l->py; py++) {
        const int top = py << l->py, fromY = top < y0 ? y0 - top : 0, toY = top + l->pageH > y1 ? y1 - top : l->pageH;

        for (px = x0 >> l->px; px <= (x1 - 1) >> l->px; px++) {
            const int left = px << l->px, fromX = left < x0 ? x0 - left : 0, toX = left + l->pageW > x1 ? x1 - left : l->pageW, page = ((base >> 5) + py * pageW + px) & (PAGES - 1);

            if (toX - fromX == l->pageW && toY - fromY == l->pageH) {
                v = low ? mix(v, page_number(page, LOW)) : v;
                v = high ? mix(v, page_number(page, HIGH)) : v;
            } else {
                v = mix(v, part_version(page, low, high, l, fromX, toX, fromY, toY));
            }
        }
    }
    return v;
}
static inline uint32_t color32(uint32_t c) /* GS alpha 0..0x80 -> 0..255 */
{
    uint32_t a = c >> 24;

    return (c & 0xFFFFFF) | (a >= 0x80 ? 0xFF000000 : a << 25);
}

static inline uint32_t color16(uint32_t c)
{
    uint32_t r = c & 31, g = c >> 5 & 31, b = c >> 10 & 31, a = c & 0x8000 ? BITS(gs[R_TEXA], 32, 8) : BITS(gs[R_TEXA], 15, 1) && !c ? 0 : BITS(gs[R_TEXA], 0, 8);

    return color32((r << 3 | r >> 2) | (g << 3 | g >> 2) << 8 | (b << 3 | b >> 2) << 16 | a << 24);
}

static void read_clut(uint32_t *out, uint64_t tex0, int entries)
{
    int base = BITS(tex0, 37, 14), psm = BITS(tex0, 51, 4), linear = BITS(tex0, 55, 1), csa = BITS(tex0, 56, 5), i;

    for (i = 0; i < entries; i++) {
        int x, y;

        if (linear) { /* CSM2: a row at TEXCLUT */
            int e = i;

            x = (int)BITS(gs[R_TEXCLUT], 6, 6) * 16 + (entries == 16 ? csa * 16 : 0) + e, y = BITS(gs[R_TEXCLUT], 12, 10);
            out[i] = color16(((uint16_t *)block_mem(block_at(layout(CT16), base, BITS(gs[R_TEXCLUT], 0, 6), x >> 4, y >> 3)))[s_pixel16[(y & 7) * 16 + (x & 15)]]);
            continue;
        }
        if (entries == 16) {
            x = (i & 7) + (csa & 1) * 8, y = (csa & 0xE) + (i >> 3);
        } else {
            x = (i & 7) + (i >> 4 & 1) * 8, y = (i >> 5) * 2 + (i >> 3 & 1);
        }
        if (psm == CT32 || psm == CT24) {
            out[i] = color32(((uint32_t *)block_mem(block_at(layout(CT32), base, 1, x >> 3, y >> 3)))[s_pixel32[(y & 7) * 8 + (x & 7)]]);
        } else {
            out[i] = color16(((uint16_t *)block_mem(block_at(layout(psm), base, 1, x >> 4, y >> 3)))[s_pixel16[(y & 7) * 16 + x]]);
        }
    }
}

/* CT16 as the GE's 16 bits: only where alpha is 0 or 1 in both cases */
static int texa_is_bit(void)
{
    int a = BITS(gs[R_TEXA], 0, 8), b = BITS(gs[R_TEXA], 32, 8);

    return (a == b && !BITS(gs[R_TEXA], 15, 1)) || ((a == 0 || a >= 0x80) && (b == 0 || b >= 0x80));
}

static inline uint32_t bits16(uint32_t c)
{
    return (c & 0x7FFF) | (c & 0x8000 ? BITS(gs[R_TEXA], 32, 8) >= 0x80 : BITS(gs[R_TEXA], 0, 8) >= 0x80 && !(BITS(gs[R_TEXA], 15, 1) && !c)) << 15;
}

/* two rows of an 8- or 4-bit block, the first and the third or the second and the fourth of four */
static inline void column(uint32_t *q, const uint32_t *b, int turn, int four)
{
    uint32_t v[4], w[4];
    int x;

    if (!four) {
        for (x = 0; x < 2; x++, b += 8) {
            uint32_t a0 = b[0], a1 = b[1], a2 = b[4], a3 = b[5];

            TURN(a0, a1, a2, a3);
            q[x ^ turn] = a0, q[(x ^ turn ^ 1) + 8] = a1, q[(x ^ turn) + 2] = a2, q[(x ^ turn ^ 1) + 10] = a3;
        }
        return;
    }
    turn *= 2;
    for (x = 0; x < 4; x++, b += 4) {
        v[x ^ turn] = (b[0] & 0x0F0F0F0F) | (b[1] & 0x0F0F0F0F) << 4;
        w[x ^ turn ^ 2] = (b[0] >> 4 & 0x0F0F0F0F) | (b[1] & 0xF0F0F0F0);
    }
    TURN(v[0], v[1], v[2], v[3]);
    TURN(w[0], w[1], w[2], w[3]);
    q[0] = v[0], q[1] = v[1], q[2] = v[2], q[3] = v[3], q[8] = w[0], q[9] = w[1], q[10] = w[2], q[11] = w[3];
}

/* Two of the GE's blocks that are written completely: the cache need not read them first. d: a multiple of 64 */
static inline void new_lines(uint8_t *d, int rowBytes)
{
    __asm__ volatile("cache 0x18, 0(%0)\n\tcache 0x18, 64(%0)\n\tcache 0x18, 0(%1)\n\tcache 0x18, 64(%1)" : : "r"(d), "r"(d + rowBytes * 8) : "memory");
}

/* rows of 16 bytes -> two of the GE's blocks, one below the other: 8- and 4-bit pixels lie in the main memory as the GE wants them */
static void copy_rows(uint8_t *d, int rowBytes, const uint32_t *from, int stride)
{
    uint32_t *q = (uint32_t *)d;
    int y;

    new_lines(d, rowBytes);
    for (y = 0; y < 16; y++, q += 4, from += stride / 4) {
        if (y == 8) {
            q = (uint32_t *)(d + rowBytes * 8);
        }
        q[0] = from[0], q[1] = from[1], q[2] = from[2], q[3] = from[3];
    }
}

/* 8 x 8 pixels of T8H, T4HL or T4HH: half a GE block. b and step as in put_high_block */
static inline __attribute__((always_inline)) void high_rows(uint8_t *d, const uint8_t *b, const int step, int shift, uint32_t mask)
{
    int y;

    for (y = 0; y < 8; y++, d += 16) { /* s_pixel32: words 0 1 4 5 8 9 12 13 and 2 3 6 7 10 11 14 15 of each 16 */
        const uint8_t *p = b + ((y >> 1) * 16 + (y & 1) * 2) * step;

        ((uint32_t *)d)[0] = (p[0] | p[step] << 8 | p[4 * step] << 16 | (uint32_t)p[5 * step] << 24) >> shift & mask;
        ((uint32_t *)d)[1] = (p[8 * step] | p[9 * step] << 8 | p[12 * step] << 16 | (uint32_t)p[13 * step] << 24) >> shift & mask;
    }
}

/* The GE's swizzled layout: blocks of 16 bytes x 8 rows, row by row. all: 0 = only the blocks that have another number now.
 * returns the number of blocks that were made */
static int decode(Texture *t, int base, int width, int psm, int x0, int y0, int all)
{
    const Layout *l = layout(psm);
    int high = psm == T8H || psm == T4HL || psm == T4HH;
    int outBits = high ? 8 : t->format == GU_PSM_8888 ? 32 : l->bits, small = t->format == GU_PSM_5551;
    int rowBytes = t->stride * outBits / 8, bx, by, x, y, made = 0;
    int lost = s_lost;
    uint32_t *is = t->number;

    if (s_raw || x0 % l->blockW || y0 % l->blockH || t->needW < l->blockW || t->needH < l->blockH) { /* pixel by pixel */
        for (y = 0; y < t->needH; y++) {
            for (x = 0; x < t->needW; x++) {
                int px = x0 + x, py = y0 + y, in = py % l->blockH * l->blockW + px % l->blockW, n, at = block_at(l, base, width, px / l->blockW, py / l->blockH);
                int byte = x * outBits / 8;
                settle(at);
                const uint8_t *b = block_mem(at);
                uint8_t *d = t->data + (y >> 3) * rowBytes * 8 + (byte >> 4) * 128 + (y & 7) * 16 + (byte & 15);

                switch (psm) {
                case CT32: *(uint32_t *)d = color32(((uint32_t *)b)[s_pixel32[in]]); break;
                case CT24: *(uint32_t *)d = ((uint32_t *)b)[s_pixel32[in]] | 0xFF000000; break;
                case CT16: case CT16S:
                    if (small) {
                        *(uint16_t *)d = bits16(((uint16_t *)b)[s_pixel16[in]]);
                    } else {
                        *(uint32_t *)d = color16(((uint16_t *)b)[s_pixel16[in]]);
                    }
                    break;
                case T8: *d = b[s_pixel8[in]]; break;
                case T8H: *d = b[s_pixel32[in] * 4 + 3]; break;
                case T4HL: *d = b[s_pixel32[in] * 4 + 3] & 15; break;
                case T4HH: *d = b[s_pixel32[in] * 4 + 3] >> 4; break;
                case T4:
                    n = s_pixel4[in];
                    n = b[n >> 1] >> (n & 1) * 4 & 15;
                    *d = x & 1 ? (*d & 0x0F) | n << 4 : (*d & 0xF0) | n;
                    break;
                }
            }
        }
        t->version = s_lost == lost ? t->version : 0;
        return 1;
    }
    for (by = 0; by < t->needH / l->blockH; by++) {
        for (bx = 0; bx < t->needW / l->blockW; bx++) {
            int block = block_at(l, base, width, x0 / l->blockW + bx, y0 / l->blockH + by);
            const uint8_t *b;
            uint8_t *d;

            if (is) {
                uint32_t now = block_number(psm, block);

                if (*is == now && !all) {
                    is++;
                    continue;
                }
                *is++ = now;
            }
            made++;
            if (l->bits <= 8 && !high && s_in[block] != state(block)) {
                Upload *u;
                const uint8_t *from = step_to(block, state(block)) ? 0 : find_source(block, state(block), &u);

                if (from && u->a.psm == psm && !(((uintptr_t)from | u->stride) & 3)) {
                    copy_rows(t->data + by * 2 * rowBytes * 8 + bx * 128, rowBytes, (const uint32_t *)from, u->stride);
                    continue;
                }
            }
            settle(block);
            if (s_lost != lost) { /* these are not the pixels of that number */
                t->version = 0;
                if (is) {
                    is[-1] = block_number(psm, block);
                }
            }

            if (high) {
                const uint32_t mask = psm == T8H ? 0xFFFFFFFF : 0x0F0F0F0F;
                const int shift = psm == T4HH ? 4 : 0;

                d = t->data + by * rowBytes * 8 + (bx >> 1) * 128 + (bx & 1) * 8;
                if (is_thin(block)) {
                    high_rows(d, thin_block(block), 1, shift, mask);
                } else {
                    high_rows(d, block_mem(block) + 3, 4, shift, mask);
                }
                continue;
            }
            b = block_mem(block);
            if (small) { /* 16 x 8 pixels: two GE blocks side by side */
                for (y = 0; y < 8; y++) {
                    uint16_t *q = (uint16_t *)(t->data + by * rowBytes * 8 + bx * 256 + y * 16);

                    for (x = 0; x < 8; x++) {
                        q[x] = bits16(((const uint16_t *)b)[s_pixel16[y * 16 + x]]);
                        q[x + 64] = bits16(((const uint16_t *)b)[s_pixel16[y * 16 + x + 8]]);
                    }
                }
            } else if (l->bits == 16) { /* 16 x 8 pixels: four GE blocks side by side */
                for (y = 0; y < 8; y++) {
                    for (x = 0; x < 16; x++) {
                        ((uint32_t *)(t->data + by * rowBytes * 8 + bx * 512 + (x >> 2) * 128 + y * 16))[x & 3] = color16(((const uint16_t *)b)[s_pixel16[y * 16 + x]]);
                    }
                }
            } else if (l->bits == 32) { /* 8 x 8 pixels: two GE blocks side by side */
                const uint32_t *p = (const uint32_t *)b;
                uint32_t *q = (uint32_t *)(t->data + by * rowBytes * 8 + bx * 256), opaque = psm == CT24 ? 0xFF000000 : 0;

                for (y = 0; y < 8; y++, q += 4) {
                    for (x = 0; x < 4; x++) {
                        uint32_t c = p[s_pixel32[y * 8 + x]], e = p[s_pixel32[y * 8 + x + 4]];

                        q[x] = opaque ? c | opaque : color32(c);
                        q[x + 32] = opaque ? e | opaque : color32(e);
                    }
                }
            } else { /* 16 x 16 or 32 x 16 pixels: two GE blocks one below the other */
                new_lines(t->data + by * 2 * rowBytes * 8 + bx * 128, rowBytes);
                for (y = 0; y < 4; y++) { /* as in copy_block, the other way round */
                    uint32_t *q = (uint32_t *)(t->data + (by * 2 + (y >> 1)) * rowBytes * 8 + bx * 128 + (y & 1) * 64);

                    column(q, (const uint32_t *)b + y * 16, y & 1, l->bits == 4);
                    column(q + 4, (const uint32_t *)b + y * 16 + 2, y & 1, l->bits == 4);
                }
            }
        }
    }
    return made;
}

/* The last lookups. One holds as long as the pages of its texture and its palette have not changed, or are again as they were. */
#define RECENT 256
static struct Recent {
    uint64_t tex0, clamp, texa;
    uint32_t checked;                   /* s_changes then */
    uint32_t serial, turn;              /* of the texture and of the palette: are they still the same ones? */
    uint32_t used;                      /* frame */
    uint16_t lo, hi, clutLo, clutHi;    /* pages */
    int16_t texture, clut;              /* their numbers; clut: CLUTS = none */
    uint32_t *colors;                   /* for the texture's clut, alpha, left and top */
    int alpha;
    int16_t left, top;
} s_recent[RECENT] __attribute__((aligned(64))); /* two places for each */
static uint32_t s_serials;

uint32_t mem_gone; /* grows when a texture or a palette of this picture loses its place */

static void chain_in(Texture *t)
{
    t->chain = mix(t->version, t->form ^ t->region) % CHAINS;
    s_next[t - s_textures] = s_hash[t->chain];
    s_hash[t->chain] = t - s_textures;
}

static void chain_out(Texture *t)
{
    int16_t *p = &s_hash[t->chain];

    while (*p >= 0 && *p != t - s_textures) {
        p = &s_next[*p];
    }
    if (*p >= 0) {
        *p = s_next[*p];
    }
}

static void forget(Texture *t)
{
    chain_out(t);
    mem_gone += t->used == ge_frame;
    s_alike[t - s_textures] = 0;
    s_changes += t->used == ge_frame; /* no lookup holds without another look */
    t->data = 0;
    t->version = t->serial = 0;
    ring_leave(t - s_textures);
}

/* The GE's own memory is for the textures that it reads most often: what it reads there does not keep the CPU from the main memory. A new texture
 * gets a place there if one is free; later those that are in nearly every picture change their places with those that are seldom there. */
#define OFTEN 1000 /* keep: + in how many of the last 32 pictures the new one was */

static int often(const Texture *t)
{
    uint32_t gone = ge_frame - t->used, v = gone < 32 ? t->shown << gone : 0;

    v -= v >> 1 & 0x55555555;
    v = (v & 0x33333333) + (v >> 2 & 0x33333333);
    return ((v + (v >> 4)) & 0x0F0F0F0F) * 0x01010101 >> 24;
}

static int stays(int i, uint32_t keep)
{
    const Texture *t = &s_textures[i];

    if (!t->version) { /* nobody finds it any more */
        return ge_reads(t->used);
    }
    return keep <= OFTEN ? ge_frame - t->used < keep : ge_frame - t->used < 2 || often(t) + 6 >= (int)(keep - OFTEN);
}

/* whole lines of the cache, from one memory to the other */
static void move_texture(Texture *t, uint8_t *to)
{
    const uint8_t *from = t->data, *end = from + t->size;
    uint8_t *o = to;

    for (; from < end; from += 64, o += 64) {
        __asm__ volatile("cache 0x18, 0(%0)\n\tlv.q C000, 0(%1)\n\tlv.q C010, 16(%1)\n\tlv.q C020, 32(%1)\n\tlv.q C030, 48(%1)\n\t"
                         "sv.q C000, 0(%0)\n\tsv.q C010, 16(%0)\n\tsv.q C020, 32(%0)\n\tsv.q C030, 48(%0)" : : "r"(o), "r"(from) : "memory");
    }
    cache_out(to, t->size);
    t->small = to + (t->small - t->data);
    t->number = t->number ? (uint32_t *)(to + ((uint8_t *)t->number - t->data)) : 0;
    t->data = to;
    ge_now[G_TEXTURE_AT] = ~0u;
    gs_version++, gs_textures++;
}

static void leaves(int i)
{
    Texture *t = &s_textures[i];

    if (s_ringOf[i] == RING_GE + 1 && ge_frame - t->used < 90 && ge_frame - t->used >= 2) { /* it will be there again */
        uint8_t *to;

        ring_leave(i);
        to = ring_place(RING_MAIN, i, 2);
        if (to) {
            move_texture(t, to);
            return;
        }
    } else if (ge_reads(t->used)) {
        ge_wait();
    }
    forget(t);
}

/* A number for a new texture: not that of one in use, or that one would be made again */
static int new_texture(void)
{
    int i, n = 0;

    for (i = 0; i < 64; i++) {
        n = s_textureRing++ % TEXTURES;
        if (!s_textures[n].data || ge_frame - s_textures[n].used >= 90) {
            break;
        }
    }
    if (s_textures[n].data) {
        if (ge_reads(s_textures[n].used)) {
            ge_wait();
        }
        forget(&s_textures[n]);
    }
    return n;
}

/* At the end of a picture: textures of the main memory that nearly every picture needs go to the GE's memory. The GE may still read the old place,
 * so that one stays a texture for the ring, which nobody finds any more. */
static void nearer(void)
{
    static uint32_t at;
    int k, bytes = 0;

    for (k = 0; k < 128 && bytes < 48 * 1024; k++) {
        const int i = at++ % TEXTURES;
        Texture *old = &s_textures[i], *t;
        uint8_t *to;
        int n;

        if (s_ringOf[i] != RING_MAIN + 1 || !old->version || ge_frame - old->used > 1 || old->size > s_vramSize / 2 || often(old) < 20) {
            continue;
        }
        n = new_texture();
        if (n == i || !old->data) {
            continue;
        }
        t = &s_textures[n];
        *t = *old;
        t->data = 0;
        to = ring_place(RING_GE, n, OFTEN + often(old));
        if (!to) { /* it is full */
            t->version = t->serial = 0;
            break;
        }
        t->data = old->data;
        move_texture(t, to);
        chain_out(old);
        chain_in(t);
        s_alike[n] = s_alike[i], s_alike[i] = 0, s_movingOf[n] = s_movingOf[i];
        old->version = old->serial = 0;
        bytes += t->size;
        s_nearer++;
    }
}

/* room in the GE's memory between the textures that were used lately, or else in the main memory */
static uint8_t *room(Texture *t)
{
    uint8_t *place = ring_place(RING_GE, t - s_textures, 90);

    return place ? place : ring_place(RING_MAIN, t - s_textures, 0);
}

static uint32_t s_turns;
static uint32_t s_clutsMade, s_clutsAgain;
/* For mem_usage(), from its first call on: what was made before, with how much had been made then */
static struct { struct Gone { uint32_t key, at, count; } texture[2048]; uint32_t clut[2048]; } *s_gone;

/* returns the number of the palette in s_clut */
static int palette(uint64_t tex0, int entries)
{
    int base = BITS(tex0, 37, 14), psm = BITS(tex0, 51, 4), linear = BITS(tex0, 55, 1), i;
    uint32_t key, version, colors[16];
    Range r;
    struct Small *small = 0;
    uint32_t low = 0, high = 0;
    int lost = s_lost;
    int16_t *at;
    int b = 0;

    if (entries == 16 && !linear) {
        int csa = BITS(tex0, 56, 5), wide = psm == CT32 || psm == CT24;
        uint32_t where = csa << 4 | psm, texa = wide ? 0 : (uint32_t)gs[R_TEXA] ^ (uint32_t)(gs[R_TEXA] >> 32);

        b = block_at(layout(wide ? CT32 : psm), base, 1, wide ? csa & 1 : 0, (csa & 0xE) >> 3);
        need((Range){ b, b });
        low = number(LOW, b), high = number(HIGH, b);
        small = &s_small[mix(mix(where, low), high) % SMALL];
        if (small->low == low && small->high == high && small->key == where && small->texa == texa && small->turn
            && small->turn == s_clutNow[small->index].turn) {
            return small->index;
        }
        *small = (struct Small){ low, high, where, texa, 0, 0 };
        r = (Range){ b, b };
    }
    if (entries == 16 || linear) { /* four small ones share a block: only the colors tell them */
        if (linear) {
            r = range(layout(CT16), base, BITS(gs[R_TEXCLUT], 0, 6), BITS(gs[R_TEXCLUT], 6, 6) * 16, BITS(gs[R_TEXCLUT], 12, 10), 512, 1);
        }
        settle_range(r);
        read_clut(colors, tex0, 16);
        version = 1;
        for (i = 0; i < 16; i++) {
            version = mix(version, colors[i]);
        }
        key = entries == 16 ? ~0u : ~s_changes;
    } else {
        if (psm == CT32 && !(base & 3) && !s_page[base >> 5].step) { /* as area_version(), but without its ways for every format */
            for (i = base, version = 1; i < base + 4; i++) {
                version = mix(mix(version, number(LOW, i)), number(HIGH, i));
            }
        } else {
            version = area_version(psm, base, 1, 0, 0, 16, 16);
        }
        key = psm; /* not the place */
        if (psm != CT32 && psm != CT24) {
            version = mix(version, (uint32_t)gs[R_TEXA] ^ (uint32_t)(gs[R_TEXA] >> 32));
        }
    }
    for (i = s_clutFirst[mix(version, key) % 256]; i >= 0; i = s_clutNext[i]) {
        if (s_clutKey[i].version == version && s_clutKey[i].key == key && (entries != 16 || !memcmp(s_clut[i], colors, 64))) {
            if (small && s_lost == lost) {
                small->index = i, small->turn = s_clutNow[i].turn;
            }
            return i;
        }
    }
    i = s_clutRing++ % CLUTS;
    if (ge_reads(s_clutNow[i].used)) {
        ge_wait();
    }
    mem_gone += s_clutNow[i].used == ge_frame;
    if (entries == 16) {
        memcpy(s_clut[i], colors, 64);
    } else {
        if (!linear) {
            r = blocks_of(layout(psm), base, 1, 0, 0, 16, 16);
        }
        settle_range(r);
        read_clut(s_clut[i], tex0, entries);
    }
    if (s_lost != lost) { /* these are not the colors of that version */
        version = mix(0xA5A5, ++s_unique);
        small = 0;
    }
    cache_out(s_clut[i], entries * 4);
    s_changes += s_clutNow[i].used == ge_frame;
    if (s_clutNow[i].turn) { /* the old one is gone */
        for (at = &s_clutFirst[mix(s_clutKey[i].version, s_clutKey[i].key) % 256]; *at != i; at = &s_clutNext[*at]) {
        }
        *at = s_clutNext[i];
    }
    at = &s_clutFirst[mix(version, key) % 256];
    s_clutNext[i] = *at, *at = i;
    s_clutKey[i].key = key, s_clutKey[i].version = version, s_clutNow[i].turn = ++s_turns;
    s_clutsMade++;
    if (s_gone) {
        s_clutsAgain += s_gone->clut[mix(version, key) % 2048] == version;
        s_gone->clut[mix(version, key) % 2048] = version;
    }
    if (small) {
        small->index = i, small->turn = s_turns;
    }
    ge_now[G_CLUT] = ~0u;
    gs_version++, gs_textures++;
    return i;
}

static SELDOM Texture *find_texture(uint64_t tex0, uint64_t clamp, struct Recent *recent);
static void count_texture(const Texture *t);

#ifdef MEM_TRACE
#include "gfx_mem_test.h"
#endif

/* did something change in these pages since the lookup? */
static inline int changed_since(int lo, int hi, uint32_t checked)
{
    for (; lo <= hi; lo++) {
        if (s_page[lo].changed > checked) {
            return 1;
        }
    }
    return 0;
}

static Texture *known_texture(uint32_t version, uint32_t form, uint32_t region, int needW, int needH) /* 0 = none */
{
    int i;

    for (i = s_hash[mix(version, form ^ region) % CHAINS]; i >= 0; i = s_next[i]) {
        Texture *t = &s_textures[i];

        if (t->version == version && t->form == form && t->region == region && t->needW == needW && t->needH == needH) {
            return t;
        }
    }
    return 0;
}

/* what lies at the place of the texture now: the same one again, or another that takes turns with it; 0 = none that is known */
static Texture *texture_again(Texture *t, uint64_t tex0)
{
    const uint32_t region = t->region, version = area_version(BITS(tex0, 20, 6), BITS(tex0, 0, 14), BITS(tex0, 14, 6), BITS(region, 0, 10), BITS(region, 10, 10), t->needW, t->needH);

    return t->version == version ? t : known_texture(version, t->form, region, t->needW, t->needH);
}

static uint32_t s_made, s_madeBytes; /* textures since the last call of mem_usage */

/* The first picture of a room or after a menu, for which nearly all textures are made: it is a late one anyway, and gets their smaller copies, too. One after the
 * other they would come for a second, and the ground would glitter so long. Not again soon: then it is an effect that changes them all the time. */
static SELDOM int all_new(void)
{
    static uint32_t frame, before, at;

    if (frame != ge_frame) {
        frame = ge_frame, before = s_madeBytes;
    }
    if (s_madeBytes - before > 128 * 1024 && s_madeBytes >= before && (!at || ge_frame - at > 60)) {
        at = ge_frame;
    }
    return at == ge_frame && at;
}

/* A texture that has been the same for some pictures gets its smaller copies; not too many in one picture. */
static SELDOM void make_small(Texture *t, int clut, int all)
{
    static uint32_t frame, bytes;
    const int bits = t->format == GU_PSM_T4 ? 4 : t->format == GU_PSM_T8 ? 8 : 16;
    const int needW = t->needW >> t->half, needH = t->needH >> t->half;
    const uint32_t size = needW * needH * bits / 8;
    static uint8_t key[256];
    Level l[SMALLER + 1] = { { t->data, needW, needH, t->stride * bits / 8 } }; /* the texture and its smaller ones */
    Bare bare = { -1, 0 };
    uint8_t *at = t->small;
    ProfMark start;
    int k;

    if (frame != ge_frame) {
        frame = ge_frame, bytes = 0;
    }
    if (bytes && bytes + size > 48 * 1024 && !all) {
        return;
    }
    bytes += size;
    start = prof_begin();
    if (bits < 16) {
        make_key(key, s_clut[clut], 1 << bits);
        if (ge_islands) {
            find_bare(&bare, l, bits, s_clut[clut]);
        }
    }
    for (k = 1; k <= t->room; k++) {
        l[k].data = at;
        at += level_of(needW, needH, bits, k, &l[k]);
        make_smaller(&l[k], &l[k - 1], bits, key, &bare);
        if (ge_islands) {
            grow_islands(&l[k], bits, &bare);
        }
    }
    if (!ge_islands) {
        make_borders(l + 1, t->room, l, bits, bits < 16 ? s_clut[clut] : 0);
    }
    cache_out(t->small, (at - t->small + 63) & ~63);
    t->levels = t->room;
    ge_now[G_TEXTURE_AT] = ~0u;
    gfx_stats.textureTime += prof_end(PROF_TEXTURE, start);
}

/* the texture for a lookup that does not hold as it is */
static __attribute__((noinline)) Texture *look_up(struct Recent *r, uint64_t tex0, uint64_t clamp)
{
    const uint64_t texa = gs[R_TEXA];
    const uint32_t now = s_changes;
    Texture *t = 0;

    if (r->tex0 != tex0 || r->clamp != clamp || r->texa != texa) { /* the second place? The first is for one that this picture uses */
        const int found = r[1].tex0 == tex0 && r[1].clamp == clamp && r[1].texa == texa;

        if (r->used == ge_frame) {
            r++;
        } else {
            const struct Recent first = r[0];

            r[0] = r[1], r[1] = first;
        }
        if (!found) {
            *r = (struct Recent){ .tex0 = tex0, .clamp = clamp, .texa = texa };
        }
    }
    if (r->serial && s_textures[r->texture].serial == r->serial) {
        t = &s_textures[r->texture];
        if (r->checked != now) {
            t = changed_since(r->lo, r->hi, r->checked) ? texture_again(t, tex0) : t;
        }
        if (t && r->clut < CLUTS && (s_clutNow[r->clut].turn != r->turn || BITS(tex0, 55, 1) /* its place is in TEXCLUT */
                                     || (r->checked != now && changed_since(r->clutLo, r->clutHi, r->checked)))) {
            r->clut = palette(tex0, t->format == GU_PSM_T4 || BITS(tex0, 20, 6) >= T4HL ? 16 : 256);
        }
    }
    if (!t) {
        t = find_texture(tex0, clamp, r);
    }
    r->texture = t - s_textures, r->serial = t->serial;
    r->checked = BITS(tex0, 55, 1) && r->clut < CLUTS ? 0 : now;
    r->used = ge_frame;
    if (t->used != ge_frame) {
        t->shown = (ge_frame - t->used < 32 ? t->shown << (ge_frame - t->used) : 0) | 1;
        t->used = ge_frame;
    }
    if (t->room > t->levels && ge_distant && prof_textures == TEXTURES_SMALLER) {
        const int all = all_new();

        if (all || ge_frame - t->made > 3) {
            make_small(t, r->clut, all);
        }
    }
    r->left = BITS(clamp, 0, 2) == 2 ? BITS(t->region, 0, 10) : 0, r->top = BITS(clamp, 2, 2) == 2 ? BITS(t->region, 10, 10) : 0;
    r->alpha = -1;
    if (BITS(tex0, 20, 6) == CT24 || (t->format == GU_PSM_5551 && BITS(texa, 0, 8) == BITS(texa, 32, 8) && !BITS(texa, 15, 1))) {
        r->alpha = BITS(texa, 0, 8);
        if (BITS(texa, 15, 1)) {
            gfx_note("transparent black of a 24-bit texture, TEX0", (uint32_t)tex0);
        }
    }
    r->colors = r->clut < CLUTS ? s_clut[r->clut] : 0;
    r->turn = s_clutNow[r->clut].turn;
    s_clutNow[r->clut].used = ge_frame;
    t->alpha = r->alpha, t->clut = r->colors, t->left = r->left, t->top = r->top;
#ifdef MEM_TRACE
    test_texture(t, tex0, clamp, r->clut < CLUTS ? r->clut : -1);
#endif
    return t;
}

const Texture *mem_texture(uint64_t tex0, uint64_t clamp)
{
    struct Recent *first, *r;
    Texture *t;

    tex0 &= (1ULL << 61) - 1;
    first = &s_recent[mix(mix((uint32_t)tex0, (uint32_t)(tex0 >> 32)), (uint32_t)clamp ^ (uint32_t)(clamp >> 32)) % (RECENT / 2) * 2];
    r = first + (first->tex0 != tex0);
    if (r->checked != s_changes || r->tex0 != tex0 || r->clamp != clamp || r->texa != gs[R_TEXA]) {
        return look_up(first, tex0, clamp);
    }
    t = &s_textures[r->texture]; /* since the lookup in this picture nothing has changed */
    t->alpha = r->alpha, t->clut = r->colors, t->left = r->left, t->top = r->top;
#ifdef MEM_TRACE
    test_texture(t, tex0, clamp, r->clut < CLUTS ? r->clut : -1);
#endif
    return t;
}

/* how many of the texture's blocks have another number now; more than most: -1 */
static int differences(const Texture *t, int base, int width, int psm, int x0, int y0, int most)
{
    const Layout *l = layout(psm);
    const uint32_t *is = t->number;
    int bx, by, n = 0, wide = t->needW >> l->x, high = t->needH >> l->y;

    for (by = 0; by < 4 && is[(high * by / 4 * wide) + wide / 2] != block_number(psm, block_at(l, base, width, (x0 >> l->x) + wide / 2, (y0 >> l->y) + high * by / 4)); by++) {
    }
    if (by == 4) { /* most likely another picture */
        return -1;
    }
    for (by = 0; by < high; by++) {
        for (bx = 0; bx < wide; bx++) {
            n += *is++ != block_number(psm, block_at(l, base, width, (x0 >> l->x) + bx, (y0 >> l->y) + by));
        }
        if (n > most) {
            return -1;
        }
    }
    return n;
}

/* which texture and which colors that is now; this picture uses them */
void mem_texture_now(uint64_t tex0, uint64_t clamp, TextureNow *n)
{
    const Texture *t = mem_texture(tex0, clamp);

    *n = (TextureNow){ t->data, t->clut, t->serial, t->clut ? s_clutNow[(t->clut - s_clut[0]) / 256].turn : 0, t->levels };
}

/* One axis of a region clamp, in which only the pixels lo to hi of the buffer are seen: these are made, not all that lie before them. Behind hi the GE's
 * texture ends, too, and before lo if they are a power of two; otherwise there are a few more pixels of the buffer. block: of the format;
 * log: the GE's size, need: so much of it, in whole blocks. Returns the first pixel */
static int region_clamp(int lo, int hi, int size, int block, int *log, int *need)
{
    int first;

    hi = lo < size && hi >= size ? size - 1 : hi;
    lo = lo > hi ? 0 : lo;
    hi = hi - lo > 511 ? lo + 511 : hi;
    first = hi + 1 - (1 << (31 - __builtin_clz((hi - lo) << 1 | 1)));
    first = first < 0 ? 0 : first & -block;
    *log = 31 - __builtin_clz((hi - first) << 1 | 1);
    *need = (hi - first + block) & -block;
    return first;
}

/* With the PSP's optimized assets the large textures of the scene are only kept half as wide and high, a quarter of the memory: the ring of a PSP-1000 is small, and what is
 * drawn there is seldom larger on the screen. Only those with a palette, and nothing of the menus. */
static uint8_t *s_whole;                    /* the whole texture, while its smaller copy is made: 512 x 512 */

static int s_halfFigures;

void mem_half(int figures)
{
    s_halfFigures = figures;
    s_whole = s_whole ? s_whole : plan_memory("whole textures", 512 * 512, PLAN_AGAIN);
}

/* Textures that the game changes all the time, water for example, stay whole: of them only the changed blocks are made. By their form and place. */
static uint32_t s_moving[256];

int port_in_menu(void); /* the sphere grid draws its frames and letters as if they were things of the scene */

static int half_of(int needW, int needH, int bits, uint32_t key)
{
    return s_whole && !port_in_menu() && s_moving[key % 256] != key && bits < 16 && (ge_islands ? s_halfFigures : ge_distant || ge_solid) && needW >= 64 && needH >= 64 && !(needW & 15) && !(needH & 15);
}

/* decode() for such a texture: always all of it */
static SELDOM int decode_half(Texture *t, int clut, int base, int width, int psm, int x0, int y0)
{
    static uint8_t key[256];
    const int bits = t->format == GU_PSM_T4 ? 4 : 8;
    Texture all = *t;
    Level from, to;
    Bare bare = { -1, 0 };
    int made;

    all.data = s_whole;
    all.stride = (t->needW + 128 / bits - 1) & -(128 / bits);
    made = decode(&all, base, width, psm, x0, y0, 1);
    from = (Level){ s_whole, t->needW, t->needH, all.stride * bits / 8 };
    to = (Level){ t->data, t->needW / 2, t->needH / 2, t->stride * bits / 8 };
    make_key(key, s_clut[clut], 1 << bits);
    if (ge_islands) {
        find_bare(&bare, &from, bits, s_clut[clut]);
    }
    make_smaller(&to, &from, bits, key, &bare);
    if (ge_islands) {
        grow_islands(&to, bits, &bare);
    } else {
        make_borders(&to, 1, &from, bits, s_clut[clut]);
    }
    return made;
}

static SELDOM Texture *find_texture(uint64_t tex0, uint64_t clamp, struct Recent *recent)
{
#ifdef GE_CHECK
    ge_wait(); /* as if there were no room for it, each time */
#endif
    uint32_t region, version, form, alike, size;
    ProfMark start;
    int base = BITS(tex0, 0, 14), width = BITS(tex0, 14, 6), psm = BITS(tex0, 20, 6), tw = BITS(tex0, 26, 4), th = BITS(tex0, 30, 4);
    int x0 = 0, y0 = 0, i, entries, outBits, minStride;
    const Layout *l = layout(psm);
    Texture *t, *older = 0;
    int numbers, most, needW, needH;
    uint32_t small = 0;
    static uint32_t came[1024]; /* what was made before: it takes turns with others, and gets a place of its own */
    uint32_t *again;
    Range r;

    entries = l->bits == 4 || psm == T4HL || psm == T4HH ? 16 : l->bits == 8 || psm == T8H ? 256 : 0;
    recent->clut = entries ? palette(tex0, entries) : CLUTS;
    recent->clutLo = BITS(tex0, 37, 14) >> 5, recent->clutHi = BITS(tex0, 37, 14) + 3 >= BLOCKS ? PAGES - 1 : (BITS(tex0, 37, 14) + 3) >> 5;
    form = psm;
    if (psm == CT16 || psm == CT16S) { /* its alpha is in the pixels */
        form |= BITS(gs[R_TEXA], 0, 8) << 6 | BITS(gs[R_TEXA], 15, 1) << 14 | BITS(gs[R_TEXA], 32, 8) << 15;
    }
    if (BITS(clamp, 0, 2) == 3) {
        x0 = BITS(clamp, 14, 10);
        tw = 32 - __builtin_clz(BITS(clamp, 4, 10));
        if (BITS(clamp, 4, 10) == 0) {
            tw = 0;
        }
    }
    if (BITS(clamp, 2, 2) == 3) {
        y0 = BITS(clamp, 34, 10);
        th = BITS(clamp, 24, 10) ? 32 - __builtin_clz(BITS(clamp, 24, 10)) : 0;
    }
    needW = 1 << tw, needH = 1 << th;
    if (BITS(clamp, 0, 2) == 2) {
        x0 = region_clamp(BITS(clamp, 4, 10), BITS(clamp, 14, 10), needW, l->blockW, &tw, &needW);
    }
    if (BITS(clamp, 2, 2) == 2) {
        y0 = region_clamp(BITS(clamp, 24, 10), BITS(clamp, 34, 10), needH, l->blockH, &th, &needH);
    }
    if (tw > 9 || th > 9) { /* see part_of_tall in port_model.c */
        gfx_note("a texture larger than 512, TEX0", (uint32_t)tex0);
        tw = tw > 9 ? 9 : tw, needW = needW > 512 ? 512 : needW;
        th = th > 9 ? 9 : th, needH = needH > 512 ? 512 : needH;
    }
    region = x0 | y0 << 10 | tw << 20 | th << 24;
    if (base == 0x1A00 && width == 8 && needH > 416 - y0 && y0 < 416 && (!y0 || BITS(clamp, 2, 2) == 2)) { /* a picture for effects: behind its last line are palettes */
        needH = 416 - y0;
    }
    r = blocks_of(l, base, width, x0, y0, needW, needH);
    recent->lo = r.lo >> 5, recent->hi = r.hi >> 5;
    version = area_version(psm, base, width, x0, y0, needW, needH);
    numbers = x0 % l->blockW || y0 % l->blockH || needW < l->blockW || needH < l->blockH ? 0 : (needW >> l->x) * (needH >> l->y);
    t = known_texture(version, form, region, needW, needH);
    if (t) {
        return t;
    }
    alike = mix(mix(form, region), needW << 16 | needH) | 1;
    again = &came[mix(version, alike) % 1024];
    most = *again == version ? 0 : numbers / 4;
    i = s_lost;
    need(r); /* it is made of the blocks */
    if (i != s_lost) {
        version = area_version(psm, base, width, x0, y0, needW, needH);
    }
    *again = version;
    for (i = 0; i < TEXTURES && most > 0; i++) { /* one that the GE does not need any more, and that is different in a few places only? */
        t = &s_textures[i];
        if (s_alike[i] == alike && !ge_reads(t->used)) {
            int n = differences(t, base, width, psm, x0, y0, most);

            older = n < 0 ? older : t;
            most = n < 0 ? most : n - 1;
        }
    }
    if (!older && plan.half && s_moving[mix(alike, base) % 256] == mix(alike, base)) { /* water for example: its pictures, one after the other, would drive all others out of a small ring */
        for (i = 0; i < TEXTURES; i++) {
            t = &s_textures[i];
            if (s_alike[i] == alike && s_movingOf[i] == mix(alike, base) && !ge_reads(t->used)) {
                older = t;
            }
        }
    }
    if (older && older->half && ge_frame - older->made < 20) {
        const uint32_t key = mix(alike, base);

        s_moving[key % 256] = key;
        older = 0;
    }
    if (older) {
        start = prof_begin();
        chain_out(older);
        older->version = version;
        older->serial = ++s_serials; /* it was found at other places, too */
        chain_in(older);
        older->levels = 0;
        older->made = ge_frame;
        i = older->half ? decode_half(older, recent->clut, base, width, psm, x0, y0) : decode(older, base, width, psm, x0, y0, 0);
        if (i) {
            cache_out(older->data, older->size);
            ge_now[G_TEXTURE_AT] = ~0u;
            gs_version++, gs_textures++;
            gfx_stats.textures++;
            gfx_stats.textureBytes += i * 256;
        }
        gfx_stats.textureTime += prof_end(PROF_TEXTURE, start);
        return older;
    }
    start = prof_begin();
    i = new_texture();
    t = &s_textures[i];
    outBits = psm == T8H || psm == T4HL || psm == T4HH ? 8 : l->bits == 16 && !texa_is_bit() ? 32 : l->bits;
    minStride = 128 / outBits;
    t->needW = needW, t->needH = needH;
    t->half = half_of(needW, needH, outBits, mix(alike, base));
    t->w = 1 << tw >> t->half;
    t->h = 1 << th >> t->half;
    t->stride = ((needW >> t->half) + minStride - 1) & -minStride;
    size = t->stride * outBits / 8 * (((needH >> t->half) + 7) & ~7);
    size = (size + 63) & ~63;
    t->room = ge_distant && outBits < 32 ? levels_of(needW >> t->half, needH >> t->half, outBits, &small) : 0;
    small = t->room ? small : 0;
    t->levels = 0;
    t->made = ge_frame;
    t->size = size + small + ((numbers * 4 + 63) & ~63);
    t->data = 0;
    t->data = room(t);
    t->form = form;
    t->region = region;
    t->version = version;
    t->small = t->data + size;
    t->number = numbers ? (uint32_t *)(t->data + size + small) : 0;
    t->used = ge_frame, t->shown = 1;
    t->format = outBits == 32 ? GU_PSM_8888 : outBits == 16 ? GU_PSM_5551 : outBits == 8 ? GU_PSM_T8 : GU_PSM_T4;
    t->picture = 0;
    t->serial = ++s_serials;
    s_alike[i] = alike;
    s_movingOf[i] = s_moving[mix(alike, base) % 256];
    chain_in(t);
    if (t->half) {
        decode_half(t, recent->clut, base, width, psm, x0, y0);
    } else {
        decode(t, base, width, psm, x0, y0, 1);
    }
    count_texture(t);
    cache_out(t->data, size);
    ge_now[G_TEXTURE_AT] = ~0u; /* the GE may have other pixels from this place in its cache */
    gs_version++, gs_textures++;
    gfx_stats.textures++;
    gfx_stats.textureBytes += t->size;
    gfx_stats.textureTime += prof_end(PROF_TEXTURE, start);
    return t;
}

/* The textures that were made since the last call; how many of these had been there before and would still be if the ring had so many MB */
static uint32_t s_ringBytes, s_ringCount, s_again[5];

static void count_texture(const Texture *t)
{
    static const uint8_t mb[4] = { 8, 10, 12, 16 };
    uint32_t key = mix(mix(t->form, t->region), t->version);
    struct Gone *g = s_gone ? &s_gone->texture[key % 2048] : 0;
    int i;

    if (g && g->key == key) {
        uint32_t bytes = s_ringBytes - g->at;

        for (i = 0; i < 4 && bytes + t->size > (uint32_t)mb[i] << 20; i++) {
        }
        s_again[i]++;
    }
    s_made++, s_madeBytes += t->size;
    s_ringBytes += t->size, s_ringCount++;
    if (g) {
        *g = (struct Gone){ key, s_ringBytes, s_ringCount };
    }
}

const char *mem_usage(void)
{
    static char text[460];
    int i, there = 0, used = 0, bytes = 0, usedBytes = 0, cluts = 0, near = 0, smaller = 0;

    s_gone = s_gone ? s_gone : calloc(1, sizeof *s_gone);
    for (i = 0; i < TEXTURES; i++) {
        if (s_textures[i].data) {
            int now = ge_frame - s_textures[i].used < 30;

            there++, bytes += s_textures[i].size;
            used += now, usedBytes += now ? s_textures[i].size : 0;
            near += now && s_ringOf[i] == RING_GE + 1 ? s_textures[i].size : 0;
            smaller += now && s_textures[i].levels;
        }
    }
    for (i = 0; i < CLUTS; i++) {
        cluts += ge_frame - s_clutNow[i].used < 30;
    }
    snprintf(text, sizeof text, "textures %d with %d of %u KB (in use %d, %d KB, %d KB of them in the GE's memory, %u went there, %d with smaller copies), made %u with %u KB, again %u/%u/%u/%u/%u (8/10/12/16/more MB); palettes in use %d, made %u, again %u; vertices %u KB, list %u KB, full %u",
             there, bytes >> 10, (unsigned)s_arenaSize >> 10, used, usedBytes >> 10, near >> 10, (unsigned)s_nearer, smaller, (unsigned)s_made, (unsigned)s_madeBytes >> 10, (unsigned)s_again[0], (unsigned)s_again[1], (unsigned)s_again[2], (unsigned)s_again[3],
             (unsigned)s_again[4], cluts, (unsigned)s_clutsMade, (unsigned)s_clutsAgain, (unsigned)ge_vertexPeak >> 10,
             (unsigned)ge_listPeak * 4 >> 10, (unsigned)ge_full);
    if (s_compact) {
        i = strlen(text);
        snprintf(text + i, sizeof text - i, "; %u pages of the GS memory got low bits", (unsigned)s_wholeCount);
    }
    s_made = s_madeBytes = s_clutsMade = s_clutsAgain = ge_vertexPeak = ge_listPeak = ge_full = 0;
    memset(s_again, 0, sizeof s_again);
    return text;
}

/* All textures and palettes go: nothing of them is needed any more, and those of the next picture are made anew. Between two pictures, after ge_sync() */
void mem_forget(void)
{
    int i;

    for (i = 0; i < TEXTURES; i++) {
        if (s_textures[i].data) {
            forget(&s_textures[i]);
        }
    }
    memset(s_clutFirst, -1, sizeof s_clutFirst);
    memset(s_clutNow, 0, sizeof s_clutNow);
    s_changes++;
    ge_now[G_TEXTURE_AT] = ge_now[G_CLUT] = ~0u;
    gs_version++, gs_textures++;
}

/* ---------------------------------------------------------------- for the characters of text.c */

uint32_t mem_changes(void) { return s_changes; }
uint32_t mem_page_changed(int page) { return s_page[page % PAGES].changed; }

uint32_t mem_page_state(int page) /* a number for what is in it */
{
    page %= PAGES;

    const uint32_t low = page_number(page, LOW), high = page_number(page, HIGH);

    return low == high ? low : mix(low, high); /* as state(): two equal ones would always give 0 */
}

void mem_colors(uint32_t *out16, uint64_t tex0)
{
    memcpy(out16, s_clut[palette(tex0, 16)], 64); /* most often known by the number of its block */
#ifdef MEM_TRACE
    test_colors(out16, tex0);
#endif
}

uint32_t mem_version(uint64_t tex0, int x, int y, int w, int h) { return area_version(BITS(tex0, 20, 6), BITS(tex0, 0, 14), BITS(tex0, 14, 6), x, y, w, h) | 1; }

void mem_texels(uint64_t tex0, int x, int y, int w, int h)
{
    settle_range(range(layout(BITS(tex0, 20, 6)), BITS(tex0, 0, 14), BITS(tex0, 14, 6), x, y, w, h));
}

int mem_texel4(uint64_t tex0, int x, int y)
{
    int n = s_pixel4[(y & 15) * 32 + (x & 31)];

    return block_mem(block_at(layout(T4), BITS(tex0, 0, 14), BITS(tex0, 14, 6), x >> 5, y >> 4))[n >> 1] >> (n & 1) * 4 & 15;
}

void mem_dump(GeDumpPut *put)
{
    static const char *const names[2] = { "gs_memory", "gs_thin" }; /* gs_thin, gs_whole: a PSP-1000's form, block_mem() */

    put(names[s_compact], s_mem, s_compact ? THIN_PAGES * 2048 + (PAGES - THIN_PAGES + WHOLE_PAGES - (s_lentPages ? LENT_PAGES : 0)) * 8192 : 4 << 20); /* without the uploads that still wait in the game's memory: then s_in is another number than that of the block */
    if (s_lentPages) {
        put("gs_lent", s_lentPages, LENT_PAGES * 8192);
    }
    if (s_compact) {
        put("gs_whole", s_wholeOf, sizeof s_wholeOf);
    }
    put("gs_number", s_number, sizeof s_number);
    put("gs_page", s_page, sizeof s_page);
    put("gs_in", s_in, sizeof s_in);
    put("textures", s_textures, sizeof s_textures);
    put("palettes", s_clut, CLUTS * sizeof *s_clut);
    put("palette_key", s_clutKey, sizeof s_clutKey);
    put("palette_used", s_clutNow, sizeof s_clutNow);
}
