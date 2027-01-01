/* The characters of the game's fonts in the PSP's pixels.
 *
 * The fonts are drawn with lines of one pixel for a picture of 512 x 416; like any other texture made smaller, lines would get lost. So each character is
 * made once in the PSP's pixels, each of which gets as much of the color as the letter covers of it:
 * - Down, 3 rows become 2. They are counted from the base line; the upper edges of small letters and capitals then lie between two pixels as well, and the
 *   lines across, a full and a half row, are one sharp row.
 * - Across, the picture is 4:3 on the PS2 and 16:9 here: 24 columns become 17 (TEXT_W of game/include/port_wide.h, which also moves the game's pen from
 *   one whole pixel of the PSP to another). The letter is moved by up to a fifth of a pixel to where its lines are the sharpest.
 * All characters are in one texture. Up to 2 palettes share one CLUT, with 5 levels each, and shadows are one color: a whole menu's text is a few
 * drawings, instead of two with their own texture state for each letter. */
#include "gfx_int.h"
#include "../game/include/port_wide.h"
#include <pspkernel.h>
#include <string.h>

#define FONTS 0x3C00            /* TO_VRAM_FONT and TO_VRAM_ASCII_FONT */
#define FONTS_END 0x3DC0

#define CELL 16                 /* room for a character */
#define COLUMNS 16
#define ROWS 32
#define CELLS (COLUMNS * ROWS)
static uint8_t *s_data;         /* TEXT_MEMORY: not in .bss, which with the PS2's memory is nearly as large as the PSP's loader allows (tools/prx_rules.py) */
_Static_assert(TEXT_MEMORY == CELLS * CELL * CELL / 2, "size");
static struct { uint32_t key, checked, used, version; int16_t next, empty; } s_cell[CELLS]; /* version: of the font's pixels it was made from */
static int16_t s_first[256];
static int s_cells = -1;

/* ---------------------------------------------------------------- palettes */

#define SETS 12
#define EACH 2                  /* palettes in a set */
#define LEVELS 5
static uint32_t s_clut[SETS][16] __attribute__((aligned(64)));  /* nothing; the levels in white, for shadows and edges; those of the palettes */
static uint32_t s_palette[SETS * EACH][3];
static int s_palettes;
static struct Lookup /* what was found for a place of colors */
{ uint32_t from, changes, flat; int16_t palette, odd; } s_lookup[8]; /* palette: -1 = one color, -2 = not a font's */

void text_memory(void *at)
{
    s_data = at;
    memset(s_data, 0, TEXT_MEMORY);
}

void text_forget(void) { s_cells = -1; }

static void clear(void)
{
    int i, k;

    ge_flush();
    ge_sync();
    memset(s_first, -1, sizeof s_first);
    memset(s_lookup, 0, sizeof s_lookup);
    memset(s_clut, 0, sizeof s_clut);
    for (i = 0; i < SETS; i++) {
        for (k = 1; k <= LEVELS; k++) {
            s_clut[i][k] = 0xFFFFFF | (uint32_t)(255 * k / LEVELS) << 24;
        }
    }
    cache_out(s_clut, sizeof s_clut);
    s_cells = s_palettes = 0;
}

static const struct Lookup *lookup(uint64_t tex0)
{
    uint32_t from = (uint32_t)(tex0 >> 37) & 0xFFFFFF, c[16], level[4];
    struct Lookup *l = &s_lookup[(from ^ from >> 19) & 7];
    int i, k, lo, hi, even = 1, odd = 1, flat = 1;

    if (l->from == from && l->changes == mem_changes()) {
        return l;
    }
    l->from = from, l->changes = mem_changes(), l->palette = -2;
    mem_colors(c, tex0);
    for (i = 0; i < 16; i++) { /* the font has two characters in the 4 bits of a pixel */
        even &= c[i] == c[i & 3];
        odd &= c[i] == c[i & 12];
    }
    if (even == odd || c[0] >> 24) {
        return l;
    }
    l->odd = odd;
    for (i = 0; i < 4; i++) {
        level[i] = c[odd ? i * 4 : i];
    }
    for (k = 0; k < 24; k += 8) {
        lo = 255, hi = 0;
        for (i = 1; i < 4; i++) {
            int v = level[i] >> k & 255;

            lo = v < lo ? v : lo, hi = v > hi ? v : hi;
        }
        flat &= hi - lo <= 24;
    }
    if (flat && (level[1] & level[2] & level[3]) >> 24 == 255) {
        l->flat = level[3];
        l->palette = -1;
        return l;
    }
    for (i = 0; i < s_palettes && memcmp(s_palette[i], level + 1, 12); i++) {
    }
    if (i == SETS * EACH) {
        clear();
        l->from = from, l->changes = mem_changes(), l->odd = odd;
        i = 0;
    }
    if (i == s_palettes) {
        uint32_t *to = s_clut[i / EACH];

        s_palettes++;
        memcpy(s_palette[i], level + 1, 12);
        ge_wait(); /* it may be reading the others */
        for (k = 1; k <= LEVELS; k++) { /* the font's darker levels are its smoothing: as much less of the full one */
            to[(i % EACH + 1) * LEVELS + k] = (level[3] & 0xFFFFFF) | (level[3] >> 24) * k / LEVELS << 24;
        }
        cache_out(to, 64);
    }
    l->palette = i;
    return l;
}

/* ---------------------------------------------------------------- characters */

typedef struct { uint8_t high, wide, shadow, base, rows, baseTo; } Font; /* row base of the character comes to row baseTo of rows */
static const Font s_fonts[] = { { 18, 14, 2, 15, 12, 10 }, { 12, 10, 1, 6, 8, 4 }, { 10, 8, 1, 5, 8, 4 } };

static const uint8_t *s_own;     /* not 0: a font in main memory instead of tex0, 128 x 216 with 4 bits */

static int level_at(uint64_t tex0, int x, int y) { return s_own ? s_own[y * 64 + x / 2] >> (x & 1) * 4 & 15 : mem_texel4(tex0, x, y); }

static void make(int cell, uint64_t tex0, int u, int v, int w, const Font *f, int odd, int slot)
{
    static const float cover[4] = { 0, 0.57f, 0.97f, 1.35f }; /* of the font's levels; a little more than all, or thin lines look grey */
    float row[CELL][CELL + 2], most = -1;
    uint8_t to[CELL][CELL], packed[8];
    const int n = TEXT_W(w);
    int x, y, i, k, changed = 0, any = 0;

    memset(to, 0, sizeof to);
    memset(row, 0, sizeof row);
    if (!s_own) {
        mem_texels(tex0, u, v, w, f->high);
    }
    for (y = 0; y < f->high; y++) { /* half rows: 3 of them are a pixel */
        int half = (y - f->base) * 2 + f->baseTo * 3;

        for (i = half; i < half + 2; i++) {
            for (x = 0; i >= 0 && i < f->rows * 3 && x < w; x++) {
                row[i / 3][x + 1] += cover[level_at(tex0, u + x, v + y) >> (odd ? 2 : 0) & 3] / 3;
            }
        }
    }
    for (k = 0; k < 9; k++) {
        const float step = 24 / 17.0f, shift = (k + 1) / 2 * (k & 1 ? 0.05f : -0.05f);
        float sharp = shift < 0 ? 0.02f * 20 * shift : -0.02f * 20 * shift;
        uint8_t now[CELL][CELL];

        for (x = 0; x < n; x++) { /* what the pixel covers of columns a .. a + 2 */
            float left = shift * step + (w - n * step) / 2 + x * step + 1, part[3], right;
            int a;

            left = left < 0 ? 0 : left > w + 1 ? w + 1 : left;
            right = left + step > w + 2 ? w + 2 : left + step;
            a = (int)left;
            for (i = 0; i < 3; i++) {
                float from = a + i < left ? left : a + i, until = a + i + 1 > right ? right : a + i + 1;

                part[i] = a + i < w + 2 && until > from ? (until - from) / step : 0;
            }
            for (y = 0; y < f->rows; y++) {
                float c = 0;

                for (i = 0; i < 3; i++) {
                    c += part[i] > 0 ? row[y][a + i] * part[i] : 0;
                }
                c = c > 1 ? 1 : c;
                sharp += c * c;
                now[y][x] = (int)(c * LEVELS + 0.5f);
            }
        }
        if (k == 0 || sharp > most) {
            most = sharp;
            for (y = 0; y < f->rows; y++) {
                memcpy(to[y], now[y], n);
            }
        }
    }
    for (y = 0; y < CELL; y++) {
        /* the GE's order: blocks of 16 bytes x 8 rows */
        uint8_t *line = s_data + cell / COLUMNS * (COLUMNS * CELL * CELL / 2) + (y >> 3) * (COLUMNS * CELL / 2 * 8) + cell % COLUMNS / 2 * 128 + (y & 7) * 16 + cell % 2 * 8;

        for (x = 0; x < CELL; x += 2) {
            any |= to[y][x] | to[y][x + 1];
            packed[x / 2] = (to[y][x] ? to[y][x] + slot * LEVELS : 0) | (to[y][x + 1] ? to[y][x + 1] + slot * LEVELS : 0) << 4;
        }
        if (memcmp(line, packed, 8)) {
            if (!changed && ge_reads(s_cell[cell].used)) {
                ge_flush();
                ge_wait();
            }
            changed = 1;
            memcpy(line, packed, 8);
            cache_out(line, 8);
        }
    }
    s_cell[cell].empty = !any;
}

/* mem_changes() when the page got what is in it. The game brings the same fonts again in each frame: then it is as if nothing had changed */
static uint32_t page_changed(uint32_t page)
{
    static struct { uint32_t page, changes, state, is; } last[16];
    int i = page & 15, other = last[i].page != page;

    if (other || last[i].changes != mem_changes()) {
        if (other || mem_page_changed(page) > last[i].changes) {
            uint32_t state = mem_page_state(page);

            if (other || state != last[i].state) {
                last[i].page = page, last[i].state = state, last[i].is = mem_changes();
            }
        }
        last[i].changes = mem_changes();
    }
    return last[i].is;
}

static int new_cell(uint32_t key, uint32_t hash)
{
    const int i = s_cells++;

    s_cell[i].key = key;
    s_cell[i].checked = 0;
    s_cell[i].used = 0;
    s_cell[i].version = 0;
    s_cell[i].next = s_first[hash];
    s_first[hash] = i;
    return i;
}

static int find_cell(uint64_t tex0, int u, int v, int w, int font, int odd, int slot)
{
    const Font *f = &s_fonts[font];
    uint32_t base = BITS(tex0, 0, 14), key = (base - FONTS) >> 5 | u << 4 | v << 11 | (w - 1) << 21 | font << 25 | odd << 27 | slot << 28, hash = key * 0x9E3779B1u >> 24;
    uint32_t page = (base >> 5) + (v >> 7) * (BITS(tex0, 14, 6) >> 1) + (u >> 7), last = (base >> 5) + ((v + f->high - 1) >> 7) * (BITS(tex0, 14, 6) >> 1) + (u >> 7);
    int i;

    for (i = s_first[hash]; i >= 0 && s_cell[i].key != key; i = s_cell[i].next) {
    }
    if (i < 0) {
        i = new_cell(key, hash);
    }
    if (s_cell[i].checked < page_changed(page) || (last != page && s_cell[i].checked < page_changed(last)) || !s_cell[i].checked) {
        uint32_t version = mem_version(tex0, u, v, w, f->high); /* often something else in the page changed, or the same font came again */

        if (version != s_cell[i].version) {
            make(i, tex0, u, v, w, f, odd, slot);
            s_cell[i].version = version;
        }
        s_cell[i].checked = mem_changes();
    }
    s_cell[i].used = ge_frame;
    return i;
}

/* For the port's own pages (look.c): character n of the large font that the game keeps in main memory, whether it is in the GS's or not. Before the list that
 * it is for begins, text_own_begin makes room: the letters of a page are at most 95. */
void text_own_begin(void)
{
    if (s_cells < 0 || s_cells > CELLS - 96) {
        clear();
    }
}

int text_own(const uint8_t *font, int n, int w, int *u, int *v) /* 0 = nothing to draw */
{
    enum { OWN = 15, IN_A_ROW = 9 }; /* OWN: not a place of the GS's fonts */
    const Font *f = &s_fonts[0];
    const int x = n / 2 % IN_A_ROW * f->wide, y = n / 18 * f->high;
    const uint32_t key = OWN | x << 4 | y << 11 | (w - 1) << 21 | (n & 1) << 27, hash = key * 0x9E3779B1u >> 24;
    int i;

    for (i = s_first[hash]; i >= 0 && s_cell[i].key != key; i = s_cell[i].next) {
    }
    if (i < 0) {
        i = new_cell(key, hash);
        s_own = font;
        make(i, 0, x, y, w, f, n & 1, 0);
        s_own = 0;
    }
    s_cell[i].used = ge_frame;
    *u = i % COLUMNS * CELL, *v = i / COLUMNS * CELL;
    return !s_cell[i].empty;
}

/* ---------------------------------------------------------------- places */

/* the character that is being written, on the PS2 and here: it comes in up to 11 pieces, its shadow or edge first */
static struct { int font, y, placeY, x, placeX, waiting, drawn; } s_line = { .font = -1 };

static inline int nearest(float v)
{
    int r;

    v += 0.5f;
    __asm__("floor.w.s %1, %1\n\tmfc1 %0, %1" : "=r"(r), "+f"(v));
    return r;
}

/* a character at x, y starts, first of all with its shadow or its edge */
static void start(int font, int x, int y)
{
    const Font *f = &s_fonts[font];

    if (s_line.font != font || s_line.y != y) {
        s_line.placeY = nearest((y + f->base) * SCALE_Y) - f->baseTo;
    }
    s_line.font = font, s_line.x = x, s_line.y = y, s_line.placeX = nearest(x * SCALE_X), s_line.waiting = 1, s_line.drawn = 0;
}

static int sign(int v) { return (v > 0) - (v < 0); }

/* a sprite of a font with one texel for each pixel? 0 = no, 1 = yes, -1 = yes, and there is nothing to draw. edge:
 * of the pieces in one color it is one around the character (10 of them, the first above to the left), and not the shadow */
int text_sprite(TextSprite *t, uint64_t tex0, int edge, int x0, int y0, int x1, int y1, int u, int v, uint32_t color)
{
    const struct Lookup *l;
    int font, x = x0 >> 4, y = y0 >> 4, w = (x1 - x0) >> 4, h = (y1 - y0) >> 4, base = BITS(tex0, 0, 14), cell, slot, dx = 0, dy = 0, i;

    if (base < FONTS || base >= FONTS_END || BITS(tex0, 20, 6) != T4 || BITS(tex0, 34, 3) != 1 || color >> 24 > 0x80) {
        return 0;
    }
    for (font = 0; font < 3 && s_fonts[font].high != h; font++) {
    }
    u >>= 4, v >>= 4;
    if (font == 3 || w < 1 || w > s_fonts[font].wide || (x0 | y0) & 15 || u < 0 || u + w > 128 || v < 0 || v + h > 1024) {
        return 0;
    }
    if (s_cells < 0 || s_cells == CELLS) {
        clear();
    }
    l = lookup(tex0);
    if (l->palette == -2) {
        return 0;
    }
    if (l->palette == -1) {
        int far = s_fonts[font].shadow;

        dx = x - s_line.x, dy = y - s_line.y;
        if (!s_line.waiting || s_line.font != font || dx < -2 || dx > 2 || dy < -2 || dy > 2) { /* its first piece: the edge's lies above to the left */
            far = edge ? -far : far;
            start(font, x - far, y - far);
            dx = dy = far;
        }
        dx = sign(dx), dy = sign(dy);
        i = 1 << ((dy + 1) * 3 + dx + 1);
        if (s_line.drawn & i && color >> 24 == 0x80) {
            return -1;
        }
        s_line.drawn |= i;
        slot = 0;
        t->set = -1;
        t->color = (color & 0xFF000000) | (color & 255) * (l->flat & 255) / 255 | (color >> 8 & 255) * (l->flat >> 8 & 255) / 255 << 8 |
                   (color >> 16 & 255) * (l->flat >> 16 & 255) / 255 << 16;
    } else {
        if (!s_line.waiting || s_line.font != font || x != s_line.x || y != s_line.y) {
            start(font, x, y);
        }
        s_line.waiting = 0;
        slot = l->palette % EACH + 1;
        t->set = l->palette / EACH;
        t->color = color;
    }
    cell = find_cell(tex0, u, v, w, font, l->odd, slot);
    if (s_cell[cell].empty) {
        return -1;
    }
    t->x = s_line.placeX + dx, t->y = s_line.placeY + dy, t->w = TEXT_W(w);
    t->h = s_fonts[font].rows;
    t->u = cell % COLUMNS * CELL, t->v = cell / COLUMNS * CELL;
    return 1;
}

const Texture *text_texture(int set)
{
    static Texture t = { .w = COLUMNS * CELL, .h = ROWS * CELL, .stride = COLUMNS * CELL, .alpha = -1, .format = GU_PSM_T4 };

    t.data = s_data;
    t.clut = s_clut[set < 0 ? 0 : set];
    return &t;
}
