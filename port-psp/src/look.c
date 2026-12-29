/* See look.h. The sheet with the menus' plates is a texture where the game keeps it in main memory; the letters are those of text.c, in whole pixels. */
#include "look.h"
#include "gfx_int.h"
#include "../game/include/port_wide.h"
#include <pspgu.h>
#include <pspkernel.h>
#include <string.h>

enum { WINDOW = 0 /* corner, top, left, inside */, NAME = 4, HELP = 6, TITLE_BACK = 10, TITLE = 16, STROKE = 26, HAND = 45, HELP_WORD = 0x3E, HELP_BACK = 0x45 }; /* in the game's list of shapes */
enum { SIDE = 256, LETTERS = 95 /* from the space to ~ */ };
#define WHOLE 0x80808080u /* a texture as it is */
#define WIDE (15 / 16.0f)       /* pixels for a point of what reaches from here to there */
#define NARROW (17 / 24.0f)     /* and of pictures, so that they are not too wide (port_wide.h) */
#define HIGH (17 / 26.0f)

struct part { uint8_t u, v; int8_t dx, dy; uint16_t w, h, flipX, flipY; };
typedef struct { float u, v; uint32_t color; float x, y, z; } Point;
typedef struct { int16_t u, v; uint32_t color; int16_t x, y, z; } Corner;

static struct menu_disc s_disc;
static uint32_t __attribute__((aligned(64))) s_colors[256];
static uint32_t s_text[LOOK_COLORS];
static uint8_t s_width[LETTERS];
static enum { NOTHING, PLAIN, SHEET, TEXT } s_state;

const struct menu_disc *look_measures(void) { return &s_disc; }

/* the place of an ASCII letter in the game's font, whose codes begin at 0x30; -1: it has none */
static int place_of(char c)
{
    static const char signs[] = " !\"#$%&'()*+,-./:;<=>?";
    const char *sign = c ? strchr(signs, c) : 0;

    return c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'Z' ? c - 'A' + 0x20 : c >= 'a' && c <= 'z' ? c - 'a' + 0x40 : sign ? sign - signs + 10 : -1;
}

/* the A of the GS, whose 0x80 is 1 */
static uint32_t whole(uint32_t c) { return (c & 0xFFFFFF) | (c >> 24 >= 0x80 ? 0xFFu : c >> 23 & 0xFE) << 24; }

int look_open(void)
{
    int i;

    if (!port_menu_disc(&s_disc) || ((uintptr_t)s_disc.sheet & 15))
        return 0;
    for (i = 0; i < 256; i++) {
        int k = (i & 0xE7) | (i & 8) << 1 | (i & 0x10) >> 1; /* the GS's order of a palette with 256 colors */

        s_colors[i] = whole(s_disc.palettes[k / 16 * 64 + k % 16]);
    }
    for (i = 0; i < LOOK_COLORS; i++) /* the palettes for letters lie at the blocks 18 and 1C (hexadecimal) of the menus' image: the fullest of their four levels */
        s_text[i] = whole(s_disc.palettes[(16 + 2 * i) * 64 + 32 + 3]);
    for (i = 0; i < LETTERS; i++) {
        int n = place_of(' ' + i);

        s_width[i] = n < 0 ? 0 : s_disc.widths[n];
    }
    sceKernelDcacheWritebackRange(s_colors, sizeof s_colors);
    sceKernelDcacheWritebackRange(s_disc.sheet, SIDE * SIDE);
    return 1;
}

void look_begin(void)
{
    text_own_begin();
    s_state = NOTHING;
}

/* ---------------------------------------------------------------- boxes */

static void use(int state)
{
    if (s_state == state)
        return;
    s_state = state;
    if (state == PLAIN) {
        sceGuDisable(GU_TEXTURE_2D);
        sceGuDisable(GU_FRAGMENT_2X);
        return;
    }
    sceGuEnable(GU_TEXTURE_2D);
    sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);
    sceGuTexWrap(GU_CLAMP, GU_CLAMP);
    sceGuClutMode(GU_PSM_8888, 0, 0xFF, 0);
    if (state == SHEET) {
        sceGuEnable(GU_FRAGMENT_2X); /* as the GS, whose 0x80 is 1 */
        sceGuClutLoad(32, s_colors);
        sceGuTexMode(GU_PSM_T8, 0, 0, 0);
        sceGuTexImage(0, SIDE, SIDE, SIDE, s_disc.sheet);
        sceGuTexFilter(GU_LINEAR, GU_LINEAR);
    } else {
        const Texture *t = text_texture(-1);

        sceGuDisable(GU_FRAGMENT_2X);
        sceGuClutLoad(2, t->clut);
        sceGuTexMode(GU_PSM_T4, 0, 0, 1);
        sceGuTexImage(0, t->w, t->h, t->stride, t->data);
        sceGuTexFilter(GU_NEAREST, GU_NEAREST);
    }
}

static int nearest(float v) { return (int)(v + 1024.5f) - 1024; }

/* c: upper left, upper right, lower left, lower right */
static void box(float x0, float y0, float x1, float y1, float u0, float v0, float u1, float v1, const uint32_t c[4])
{
    Point *p = sceGuGetMemory(4 * sizeof *p);

    x0 = nearest(x0), y0 = nearest(y0), x1 = nearest(x1), y1 = nearest(y1);
    p[0] = (Point){ u0, v0, c[0], x0, y0, 0 }, p[1] = (Point){ u1, v0, c[1], x1, y0, 0 };
    p[2] = (Point){ u0, v1, c[2], x0, y1, 0 }, p[3] = (Point){ u1, v1, c[3], x1, y1, 0 };
    sceGuDrawArray(GU_TRIANGLE_STRIP, GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D, 4, 0, p);
}

static void corners(int x, int y, int w, int h, const uint32_t c[4])
{
    if (w > 0 && h > 0) {
        use(PLAIN);
        box(x, y, x + w, y + h, 0, 0, 0, 0, c);
    }
}

void look_rect(int x, int y, int w, int h, uint32_t left, uint32_t right)
{
    const uint32_t l = whole(left), r = whole(right);

    corners(x, y, w, h, (const uint32_t[4]){ l, r, l, r });
}

static const struct part *parts(int shape, int *count)
{
    const unsigned *p = (const unsigned *)((const uint8_t *)s_disc.shapes + s_disc.shapes[1 + shape]);

    *count = p[0];
    return (const struct part *)(p + 1);
}

/* w, h: pixels, 0 = as large as it is; scale: pixels for its points across */
static void shape(int n, float x, float y, float w, float h, const uint32_t c[4], float scale)
{
    int count, i;
    const struct part *p = parts(n, &count);

    use(SHEET);
    for (i = 0; i < count; i++, p++) {
        const float x0 = x + p->dx * scale, y0 = y + p->dy * HIGH, inU = w ? 0.5f : 0, inV = h ? 0.5f : 0; /* a part that is stretched ends with its last pixel's middle */
        float u0 = p->u + inU, u1 = p->u + p->w - inU, v0 = p->v + inV, v1 = p->v + p->h - inV, t;

        if (p->flipX == 1)
            t = u0, u0 = u1, u1 = t;
        if (p->flipY == 1)
            t = v0, v0 = v1, v1 = t;
        box(x0, y0, x0 + (w ? w : p->w * scale), y0 + (h ? h : p->h * HIGH), u0, v0, u1, v1, c);
    }
}

static int shape_width(int n) { int count; return nearest(parts(n, &count)->w * WIDE); }

/* a plate of two shapes: one has its size, the other is as wide as the rest */
static void plate(int n, int begins, int x, int y, int w, const unsigned *c)
{
    const int end = shape_width(begins ? n : n + 1), l = whole(c[0]), r = whole(c[1]);
    const uint32_t left[4] = { l, l, l, l }, all[4] = { l, r, l, r }, right[4] = { r, r, r, r };

    if (begins) {
        shape(n, x, y, 0, 0, left, WIDE);
        shape(n + 1, x + end, y, w - end, 0, all, WIDE);
    } else {
        shape(n, x, y, w - end, 0, all, WIDE);
        shape(n + 1, x + w - end, y, 0, 0, right, WIDE);
    }
}

static uint32_t between(uint32_t a, uint32_t b, int part, int of)
{
    uint32_t c = 0;
    int k;

    for (k = 0; k < 32; k += 8)
        c |= (uint32_t)((int)(a >> k & 255) + ((int)(b >> k & 255) - (int)(a >> k & 255)) * part / of) << k;
    return c;
}

/* c: upper left, upper right, lower left, lower right */
static void window(int x, int y, int w, int h, const uint32_t c[4])
{
    int count, cw, ch;
    const struct part *corner = parts(WINDOW, &count);

    cw = nearest(corner->w * NARROW), ch = nearest(corner->h * HIGH);
    const uint32_t top = between(c[0], c[1], cw, w), left = between(c[0], c[2], ch, h), right = between(c[1], c[3], ch, h), in = between(left, right, cw, w), low = between(c[2], c[3], cw, w);

    shape(WINDOW, x, y, cw, ch, (const uint32_t[4]){ c[0], top, left, in }, NARROW);
    shape(WINDOW + 1, x + cw, y, w - cw, ch, (const uint32_t[4]){ top, c[1], in, right }, NARROW);
    shape(WINDOW + 2, x, y + ch, cw, h - ch, (const uint32_t[4]){ left, in, c[2], low }, NARROW);
    shape(WINDOW + 3, x + cw, y + ch, w - cw, h - ch, (const uint32_t[4]){ in, right, low, c[3] }, NARROW);
}

void look_page(void)
{
    const struct menu_disc *d = &s_disc;
    const uint32_t l = whole(d->ground[0]), r = whole(d->ground[1]), white[4] = { whole(WHOLE), whole(WHOLE), whole(WHOLE), whole(WHOLE) };
    unsigned c[4];
    int i;

    if (port_colors_corners(c)) { /* the player's "Window Color" */
        for (i = 0; i < 4; i++)
            c[i] |= 0xFF000000;
        corners(0, 0, SCREEN_W, SCREEN_H, (const uint32_t[4]){ c[0], c[1], c[2], c[3] });
    } else {
        corners(0, 0, SCREEN_W, SCREEN_H, (const uint32_t[4]){ l, r, l, r });
    }
    for (i = 0; i < d->bands; i++) {
        const struct menu_band *b = &d->band[i];

        look_rect(look_x(b->box.x), look_y(b->box.y), look_x(b->box.x + b->box.w) - look_x(b->box.x), look_y(b->box.y + b->box.h) - look_y(b->box.y), b->left, b->right);
    }
    plate(HELP_BACK, 0, look_x(d->help_back_plate.x), look_y(d->help_back_plate.y), look_x(d->help_back_plate.w), d->help_back);
    plate(HELP, 0, look_x(d->help_plate.x), look_y(d->help_plate.y), look_x(d->help_plate.w), d->help);
    shape(HELP_WORD, look_x(d->help_back_plate.x + 0x50), look_y(d->help_back_plate.y), 0, 0, white, NARROW);
}

void look_window(int x, int y, int w, int h)
{
    const uint32_t l = whole(s_disc.window[0]), r = whole(s_disc.window[1]);
    unsigned c[4];
    int i;

    if (port_colors_corners(c)) {
        for (i = 0; i < 4; i++)
            c[i] = (c[i] >> 1 & 0x7F7F7F) | (l & 0xFF000000);
        window(x, y, w, h, (const uint32_t[4]){ c[0], c[1], c[2], c[3] });
    } else {
        window(x, y, w, h, (const uint32_t[4]){ l, r, l, r });
    }
}

void look_plate(int kind, int x, int y, int w, int h)
{
    static const unsigned commands[2] = { 0x80101010, 0x80101010 }; /* the game has them in its code (MenuSubCmd_DrawRow) */
    const struct menu_disc *d = &s_disc;
    const uint32_t l = whole(d->value[0]), r = whole(d->value[1]);

    if (kind == LOOK_NAME) {
        plate(NAME, 0, x, y, w, d->name);
    } else if (kind == LOOK_VALUE) {
        window(x, y, w, h, (const uint32_t[4]){ l, r, l, r });
    } else if (kind == LOOK_COMMANDS) {
        plate(TITLE, 1, x, y, w, commands);
    } else {
        plate(TITLE_BACK, 1, x + look_x(d->title_back_plate.x) - look_x(d->title_plate.x), y + look_y(d->title_back_plate.y) - look_y(d->title_plate.y),
              w + look_x(d->title_back_plate.w) - look_x(d->title_plate.w), d->title_back);
        plate(TITLE, 1, x, y, w, d->title);
    }
}

void look_bar(int x, int y, int w, int h, int top, int seen, int all)
{
    const int from = h * top / all, to = top + seen >= all ? h : h * (top + seen) / all;

    if (seen >= all)
        return;
    look_rect(x, y, w, h, 0x80111111, 0x80111111);
    look_rect(x + 1, y + from, w - 2, to - from, 0x80F0F0F0, 0x80F0F0F0);
}

void look_gauge(int x, int y, int w, int part)
{
    look_rect(x, y, w, 4, 0x80504840, 0x80504840);
    look_rect(x, y, w * part / 100, 4, 0x802068C8, 0x803098F0);
}

void look_hand(int x, int y)
{
    int count, i;
    const struct part *p = parts(HAND, &count);
    const uint32_t c = whole(s_disc.hand), w = whole(WHOLE);

    use(SHEET);
    for (i = 0; i < count; i++, p++) { /* its first part has a color of its own */
        const uint32_t color[4] = { i ? w : c, i ? w : c, i ? w : c, i ? w : c };
        const float x0 = x + p->dx * NARROW, y0 = y + p->dy * HIGH;

        box(x0, y0, x0 + p->w * NARROW, y0 + p->h * HIGH, p->u, p->v, p->u + p->w, p->v + p->h, color);
    }
}

void look_stroke(int x, int y, int w)
{
    const uint32_t v = whole(WHOLE), c[4] = { v, v, v, v };

    shape(STROKE, x - 4, y, 0, 0, c, NARROW);
    if (w > 8)
        shape(STROKE + 1, x + 8, y, w - 8, 0, c, NARROW);
    shape(STROKE + 2, x + w, y, 0, 0, c, NARROW);
}

/* ---------------------------------------------------------------- texts */

static int letter_of(char c) { return c >= ' ' && c <= '~' && s_width[c - ' '] ? c - ' ' : c == ' ' ? 0 : '?' - ' '; }

int look_width(const char *text)
{
    int w = 0;

    for (; *text; text++)
        w += TEXT_W(s_width[letter_of(*text)]) + 1;
    return w;
}

void look_text(int x, int y, int color, const char *text)
{
    const int n = strlen(text);
    Corner *c;
    int pass, i, u, v, count = 0;

    if (!n)
        return;
    use(TEXT);
    c = sceGuGetMemory(4 * n * sizeof *c);
    for (pass = 0; pass < 2; pass++) { /* first the shadow */
        const uint32_t of = pass ? s_text[color] : 0xFF000000;
        int at = x + !pass;

        for (i = 0; i < n; i++) {
            const int k = letter_of(text[i]), w = TEXT_W(s_width[k]);

            if (k && text_own(s_disc.font, place_of(' ' + k), s_width[k], &u, &v)) {
                c[count++] = (Corner){ u, v, of, at, y + !pass, 0 };
                c[count++] = (Corner){ u + w, v + LOOK_HIGH, of, at + w, y + !pass + LOOK_HIGH, 0 };
            }
            at += w + 1;
        }
    }
    if (count)
        sceGuDrawArray(GU_SPRITES, GU_TEXTURE_16BIT | GU_COLOR_8888 | GU_VERTEX_16BIT | GU_TRANSFORM_2D, count, 0, c);
}

int look_words(const char *text, int width, char *to, int room)
{
    int end = 0, i;

    for (i = 0; i < room - 1; i++) {
        if (text[i] == ' ' || text[i] == '\n' || !text[i]) {
            to[i] = 0;
            if (end && look_width(to) > width)
                break;
            end = i;
            if (text[i] != ' ')
                break;
        }
        to[i] = text[i];
    }
    to[end] = 0;
    return end + (text[end] != 0);
}
