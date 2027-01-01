/* The PSP's graphics engine: its list of commands, the pictures in its memory, and its state made from the GS registers. */
#include "gfx_int.h"
#include "crash.h"
#include "dialog.h"
#include "ge_dump.h"
#include "picture.h"
#include "plan.h"
#include "ui.h"
#include <math.h>
#include <pspdisplay.h>
#include <pspge.h>
#include <pspgu.h>
#include <psputils.h>
#include <string.h>

/* ---------------------------------------------------------------- list and vertices */

#define LIST_WORDS plan.commands          /* two pictures */
#define VERTEX_SIZE plan.vertices         /* two pictures */
static uint32_t *s_lists;
static uint8_t *s_vertexMemory;
/* The GE draws a picture while the CPU makes the next one, so each has a half of both. After ge_sync all of them is free. */
static uint32_t *s_list;
static uint8_t *s_vertices;
static int s_half, s_words, s_bytes; /* s_words, s_bytes: how much of them is free for this picture */
static uint32_t s_vertexPos, s_vertexKicked;    /* used; written back from the cache */
static uint32_t s_late;                         /* bytes at the end of the memory that ge_vertices_late has given away */
static uint32_t *s_kicked;                      /* up to here the GE may read */
static int s_id = -1;                           /* the list's number, -1 = the GE does not have it yet */
static uint32_t s_next;                         /* where the GE goes on to read vertices */
uint32_t *ge_at, ge_now[256];
uint32_t ge_frame, ge_round, ge_vertexPeak, ge_listPeak, ge_full;

/* says once what is not done, or not exactly */
void gfx_note(const char *what, uint32_t value)
{
    static struct { const char *what; uint32_t value; } said[64];
    int i;

    gfx_stats.unknown++;
    for (i = 0; i < 64 && said[i].what; i++) {
        if (said[i].what == what && said[i].value == value) {
            return;
        }
    }
    if (i < 64) {
        said[i].what = what, said[i].value = value;
        host_log("GS: %s %x\n", what, (unsigned)value);
    }
}

/* the GE gets what is in the list so far */
static int s_ending;
static uint32_t s_flip;

static void flip_done(void);

/* The picture before this one: its list is complete, but the GE may still work on it. The display gets it at the first vertical blank after
 * its end (gfx_blank). There is a third place for pictures if the GE has 4 MB; without it the next list waits for that blank. */
static volatile struct { int busy, id; uint32_t place; } s_before;
static uint32_t s_third;

static void before_shown(void)
{
    while (s_before.busy) {
        sceDisplayWaitVblankStart();
    }
}

int ge_reads(uint32_t frame) /* may the GE still read what this picture used? */
{
    return frame == ge_frame || (frame + 1 == ge_frame && s_before.busy && sceGeListSync(s_before.id, 1) > 0);
}

#define DEPTH_PLACE 0x110000 /* the depth buffer */
#ifdef EDGE_CHECK
#define GE_CHECK
#include "gfx_edge_check.h"
#endif
#ifdef GE_CHECK
#include "gfx_ge_check.h"
#endif

void ge_kick(void)
{
    if (ge_at == s_kicked || (prof_hold_ge && !s_ending)) {
        return;
    }
    if (s_before.busy && !s_third) {
        if (!s_ending) {
            return;
        }
        before_shown();
    }
    if (!gfx_skip && s_flip) {
        if (!s_ending && (int)(sceDisplayGetVcount() - s_flip) < 0) { /* its place is still shown: the list goes on without the GE */
            return;
        }
        flip_done();
    }
#ifdef GE_CHECK
    ge_check(s_kicked, ge_at, 0);
#endif
    cache_out(s_kicked, (ge_at - s_kicked) * 4);
    if (s_vertexPos > s_vertexKicked) {
        cache_out(s_vertices + s_vertexKicked, s_vertexPos - s_vertexKicked);
        s_vertexKicked = s_vertexPos;
    }
    if (ge_dump_on) {
        ge_dump_list(s_kicked, ge_at);
    }
    if (s_id < 0) {
        s_id = sceGeListEnQueue(s_list, ge_at, -1, NULL);
    } else {
        sceGeListUpdateStallAddr(s_id, ge_at);
    }
    s_kicked = ge_at;
}

static void begin_half(int half)
{
    s_half = half;
    s_list = s_lists + half * (LIST_WORDS / 2);
    s_vertices = s_vertexMemory + half * (VERTEX_SIZE / 2);
    ge_at = s_kicked = s_list;
    s_vertexPos = s_vertexKicked = 0;
    s_id = -1;
    s_next = 0;
    ge_round++;
}

static void finish(void) /* everything so far is drawn */
{
    if (ge_at != s_list) {
        ge_put(G_FINISH, 0);
        ge_put(G_END, 0);
        s_ending = 1;
        ge_kick();
        s_ending = 0;
    }
    if (s_id >= 0 || s_before.busy) {
        sceGeDrawSync(0);
    }
    ge_vertexPeak = s_vertexPos > ge_vertexPeak ? s_vertexPos : ge_vertexPeak;
    if (ge_at > s_list + ge_listPeak) {
        ge_listPeak = ge_at - s_list;
    }
}

/* Waits until everything so far is drawn, and starts the list anew. What ge_vertices has given away stays as it is: a new texture or palette may need this in the
 * middle of a drawing, whose vertices and matrices are there already. The GE of a PSP takes what then comes to their place for commands, and stops for good. */
void ge_wait(void)
{
    finish();
    ge_at = s_kicked = s_list;
    s_id = -1;
    s_next = 0;
}

/* the same, and the vertices' memory is free, too */
void ge_sync(void)
{
    finish();
#ifdef GE_CHECK
    memset(s_vertices, 0xE5, s_bytes - s_late); /* whoever still needs it shows */
    cache_out(s_vertices, s_bytes - s_late);
#endif
    if (s_late && s_half == 0 && s_bytes == VERTEX_SIZE / 2) { /* they lie in the middle and are still needed */
        begin_half(0);
        s_words = LIST_WORDS;
        return;
    }
    begin_half(0);
    s_words = LIST_WORDS, s_bytes = VERTEX_SIZE;
}

static int s_fits; /* the last picture would have had enough with half of the memory */

/* The picture is over. After ge_sync the next one has all of the memory; but then its late vertices lie at the end of that, and it cannot be left to the GE
 * (end_list), so that ge_sync comes again: each picture would wait for the GE from then on. */
void ge_late_over(void)
{
    s_late = 0;
    if (s_fits && s_half == 0 && ge_at == s_list && s_vertexPos == 0) {
        s_words = LIST_WORDS / 2, s_bytes = VERTEX_SIZE / 2;
    }
    s_fits = 0;
}

/* The picture's list ends, and the GE goes on by itself; 0 = that is not possible */
static int end_list(uint32_t place)
{
    ProfMark wait;

    if ((int)s_vertexPos > VERTEX_SIZE / 2 || (s_late && s_bytes == VERTEX_SIZE) || ge_at > s_list + LIST_WORDS / 2 - 8 || ge_at == s_list) {
        return 0;
    }
    ge_put(G_FINISH, 0);
    ge_put(G_END, 0);
    wait = prof_begin();
    s_ending = 1;
    ge_kick();
    s_ending = 0;
    before_shown();
    gfx_stats.waitTime += prof_end(PROF_GE_WAIT, wait);
    ge_vertexPeak = s_vertexPos > ge_vertexPeak ? s_vertexPos : ge_vertexPeak;
    ge_listPeak = ge_at > s_list + ge_listPeak ? (uint32_t)(ge_at - s_list) : ge_listPeak;
    s_before.id = s_id, s_before.place = place;
    __asm__ volatile("" : : : "memory");
    s_before.busy = 1;
    begin_half(!s_half);
    s_words = LIST_WORDS / 2, s_bytes = VERTEX_SIZE / 2;
    return 1;
}

/* so many bytes ge_vertices can give away at once: after ge_sync, and without the late ones */
int ge_most(void) { return (s_late && s_half == 0 && s_bytes == VERTEX_SIZE / 2 ? VERTEX_SIZE / 2 : VERTEX_SIZE) - (int)s_late; }

/* makes sure that the next pieces of memory for vertices, together this large, live until the GE has drawn them */
void ge_reserve(int bytes)
{
    if ((int)(s_vertexPos + s_late) + bytes > s_bytes || ge_at > s_list + s_words - 8192) {
        ProfMark wait = prof_begin();

        ge_full++;
        prof_count[(int)(s_vertexPos + s_late) + bytes > s_bytes ? COUNT_FULL_VERTICES : COUNT_FULL_LIST]++;
        ge_sync();
        gfx_stats.waitTime += prof_end(PROF_GE_WAIT, wait);
        if ((int)s_late + bytes > s_bytes) {
            host_fatal("no room for %d KB of vertices", bytes >> 10);
        }
    }
}

void *ge_vertices(int bytes)
{
    void *p;

    bytes = (bytes + 15) & ~15;
    ge_reserve(bytes);
    p = s_vertices + s_vertexPos;
    s_vertexPos += bytes;
    return p;
}

/* From the end of the memory on, so that they stay if the list has to begin anew in between. The others need some, too. */
void *ge_vertices_late(int bytes)
{
    bytes = (bytes + 63) & ~63;
    if ((int)(s_vertexPos + s_late) + bytes + (48 << 10) > s_bytes) {
        return 0;
    }
    s_late += bytes;
    return s_vertices + s_bytes - s_late;
}

/* the same in whole lines of the cache, which no other vertices share */
void *ge_lines(int bytes)
{
    ge_reserve(bytes + 128);
    s_vertexPos = (s_vertexPos + 63) & ~63;
    return ge_vertices((bytes + 63) & ~63);
}

/* these vertices are the last ones; the memory behind them is free again */
void ge_vertices_end(const void *first, const void *end)
{
    uint32_t from = (const uint8_t *)first - s_vertices;

    s_vertexPos = ((const uint8_t *)end - s_vertices + 15) & ~15;
    if (s_vertexKicked > from) { /* the list began anew after they were written */
        s_vertexKicked = from;
    }
}

void ge_draw(int prim, uint32_t type, int size, int count, const void *vertices, const uint16_t *index)
{
    uint32_t v = (uint32_t)vertices;

    ge_set(G_VTYPE, type);
    if (index) {
        ge_set(G_BASE, (uint32_t)index >> 8 & 0xF0000);
        ge_put(G_IADDR, (uint32_t)index);
        s_next = 0;
    }
    if (v != s_next) {
        ge_set(G_BASE, v >> 8 & 0xF0000);
        ge_put(G_VADDR, v);
    }
    ge_put(G_PRIM, prim << 16 | count);
    s_next = index ? 0 : v + count * size;
    if (ge_at - s_kicked > 512) {
        ge_kick();
    }
}

/* draws with a list of commands that stays: BASE and IADDR of its numbers of vertices, each PRIM, RETURN */
void ge_draw_list(uint32_t type, const void *vertices, const uint32_t *list)
{
    ge_set(G_VTYPE, type);
    ge_set(G_BASE, (uint32_t)vertices >> 8 & 0xF0000);
    ge_put(G_VADDR, (uint32_t)vertices);
    ge_set(G_BASE, (uint32_t)list >> 8 & 0xF0000);
    ge_put(G_CALL, (uint32_t)list);
    ge_now[G_BASE] = list[0] & 0xFFFFFF;
    s_next = 0;
    if (ge_at - s_kicked > 512) {
        ge_kick();
    }
}

/* commands that stay, up to RETURN */
void ge_call(const uint32_t *list)
{
    ge_set(G_BASE, (uint32_t)list >> 8 & 0xF0000);
    ge_put(G_CALL, (uint32_t)list);
    s_next = 0;
    if (ge_at - s_kicked > 512) {
        ge_kick();
    }
}

static void matrix(int number, const float *m, int columns, int rows)
{
    int i, k;

    ge_put(number, 0);
    for (i = 0; i < columns; i++) {
        for (k = 0; k < rows; k++) {
            union { float f; uint32_t u; } v = { m[i * 4 + k] };

            ge_put(number + 1, v.u >> 8);
        }
    }
}

/* key: another number for another matrix; 0 = none (coordinates are in view space already) */
void ge_view(const ScePspFMatrix4 *m, uint32_t key)
{
    static const float one[16] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 };

    if (ge_now[G_VIEW] != key) {
        ge_now[G_VIEW] = key;
        matrix(G_VIEW, key ? &m->x.x : one, 4, 3);
    }
}

/* ---------------------------------------------------------------- pictures */

static uint32_t s_stamp = 1; /* another number after each change that textures may depend on */
static int s_entries;         /* for G_CLUT_LOAD, of the last texture */

/* Parts of the GS memory that the game draws to. They lie in the GE's memory, in the scale of the PSP's picture; so a copy of one to another
 * is exact. What the game uploads to such a place goes to the GS memory of gfx_mem.c, and textures come from the one or the other. */
typedef struct Picture {
    int base, end;      /* GS blocks */
    uint32_t place;     /* in the GE's memory, 512 pixels in each row */
    int format;         /* GU_PSM_* */
    int drawn;          /* 0 = the GS memory has what is there */
    int psm;            /* the GS format it was drawn with */
} Picture;
#define KEPT_PLACE 0x198000 /* 16 bits, up to 0x1DC000 */
static Picture s_pictures[5] = {
    { 0x0000, 0x0D00, 0, GU_PSM_8888, 1, CT32 }, { 0x0D00, 0x1A00, 0x88000, GU_PSM_8888, 1, CT32 }, /* shown and drawn in turn */
    { 0x1A00, 0x2100, 0x154000, GU_PSM_5551, 0, CT16 },                                     /* for effects */
    { 0x2100, 0x2E00, DEPTH_PLACE, GU_PSM_5650, 0, CT16 },                                  /* the depth buffer as a picture (water) */
    { 0, 0, 0, GU_PSM_8888, 1, CT32 },                                                      /* the small one that is drawn to, see below */
};
#define VRAM(place) (0x04000000 + (place))
static const uint32_t s_first[2] = { 0, 0x88000 };
static const Picture *s_target;     /* the one that is drawn to */
static const Picture *s_shown = &s_pictures[0];

static int is16(int psm) { return psm == CT16 || psm == CT16S; }
static int fits(const Picture *p, int psm) { return is16(psm) ? psm == p->psm : psm <= CT24 && !is16(p->psm); }

static Picture *find_picture(int block)
{
    int i;

    for (i = 0; i < 4; i++) {
        if (block >= s_pictures[i].base && block < s_pictures[i].end) {
            return &s_pictures[i];
        }
    }
    return 0;
}

static uint32_t s_tuned; /* a bit for each place of the shown pictures: it has the player's brightness already */
static uint32_t tuned_bit(uint32_t place) { return place == s_first[0] ? 1 : place == s_first[1] ? 2 : place == s_third ? 4 : 0; }

static void target_at(uint32_t place, int width, int format)
{
    s_tuned &= ~tuned_bit(place);
    ge_set(G_FRAME, place);
    ge_set(G_FRAME_WIDTH, width);
    ge_set(G_FRAME_FORMAT, format);
}

static void set_target(uint32_t place, int format) { target_at(place, 512, format); }

static const Texture *side_texture(uint64_t tex0);
static void sides_change(int lo, int hi);
static int s_sidesThere;
#define DEPTH_SCALE 8           /* see "the scale of depth" */
static float s_depthScale = DEPTH_SCALE;
typedef struct Side Side;
static Side *s_goesOn;          /* went to the GS memory and is also still in its place: its drawing may go on */

static int texa(int psm) /* the alpha of the pixels of a texture without an alpha of its own, -1 = one for each value of its bit */
{
    const int a = BITS(gs[R_TEXA], 0, 8), b = BITS(gs[R_TEXA], 32, 8);

    return psm == CT24 || a == b ? a : -1;
}

/* a texture that lies in a picture, or 0. at: the texture's first pixel in the picture, GS pixels */
const Texture *ge_picture(uint64_t tex0, float *at)
{
    static Texture texture;
    int base = BITS(tex0, 0, 14), width = BITS(tex0, 14, 6), psm = BITS(tex0, 20, 6), page;
    const Picture *p = find_picture(base);
    const Texture *side = s_sidesThere ? side_texture(tex0) : 0;

    if (side) {
        return side;
    }
    if (!p || !p->drawn || psm >= T8H) { /* the others lie in the unused bits */
        return 0;
    }
    page = (base - p->base) >> 5;
    if (width != 8 || (base & 31) || !fits(p, psm)) {
        gfx_note("texture from a picture in another format, TEX0", (uint32_t)tex0 & 0x3FFFFFF);
        return 0;
    }
    at[0] = page % 8 * 64;
    at[1] = page / 8 * (is16(psm) ? 64 : 32);
    texture.data = (uint8_t *)VRAM(p->place);
    texture.format = p->format;
    texture.picture = 1;
    texture.clut = 0;
    texture.w = texture.h = texture.stride = 512;
    texture.alpha = 0x80;
    if (psm != CT32) {
        int a = BITS(gs[R_TEXA], 0, 8), b = BITS(gs[R_TEXA], 32, 8);

        texture.alpha = texa(psm);
        if (texture.alpha < 0 && (a != 0 || b < 0x80)) {
            gfx_note("alpha of a 16-bit picture, TA0/TA1", a << 8 | b);
        }
    }
    return &texture;
}

/* Does one of the blocks belong to the 416 lines of a picture? The game keeps palettes behind the last line of the one for effects, in the lower halves of
 * its last pages: they do not change it. */
static int in_lines(const Picture *p, int lo, int hi)
{
    const int last = p->base + 6 * 8 * 32; /* the pages with the lines 384 to 447 */
    int b;

    if (!is16(p->psm) || lo < last) {
        return 1;
    }
    for (b = lo; b <= hi && b < p->end; b++) {
        if (p->psm == CT16S ? !(b & 4) : !(b & 16)) {
            return 1;
        }
    }
    return 0;
}

/* the blocks get other data from the main memory */
void ge_picture_end(int lo, int hi)
{
    int i;

    if (s_sidesThere || s_goesOn) {
        sides_change(lo, hi);
    }
    for (i = 0; i < 4; i++) {
        Picture *p = &s_pictures[i];

        if (lo < p->end && hi >= p->base) {
            if (i < 2) {
                gfx_note("upload into the shown picture, block", lo);
            } else if (p->drawn && in_lines(p, lo > p->base ? lo : p->base, hi)) {
                p->drawn = 0;
            }
        }
    }
}

/* Reads a part of a picture back, in the GS's scale and in the format psm. 0 = the pixels are not in a picture */
int ge_picture_read(int base, int width, int psm, int x0, int y0, int w, int h, uint8_t *out)
{
    static uint16_t columns[512], lines[416];
    const Picture *p = find_picture(base);
    int x, y, wide, page, dx, dy, from, to, bytes, mx = 0, my = 0, size = psm == CT32 ? 4 : psm == CT24 ? 3 : 2;
    uint8_t *lent;

    if (!p || !p->drawn || psm > CT16S) {
        return 0;
    }
    if (width != 8 || (base & 31) || is16(psm) != is16(p->psm)) {
        gfx_note("reads a picture in another format, block", base);
        return 0;
    }
    wide = p->format == GU_PSM_8888 ? 4 : 2;
    if (wide == 4 && h > 1 && 512 * 4 * ((int)(h * SCALE_Y) + 2) > VERTEX_SIZE / 2) { /* in two parts */
        ge_picture_read(base, width, psm, x0, y0, w, h / 2, out);
        return ge_picture_read(base, width, psm, x0, y0 + h / 2, w, h - h / 2, out + h / 2 * w * size);
    }
    page = (base - p->base) >> 5;
    dx = page % 8 * 64 + x0, dy = page / 8 * (is16(psm) ? 64 : 32) + y0;
    if (!columns[511]) {
        for (x = 0; x < 512; x++) {
            columns[x] = (int)((x + 0.5f) * SCALE_X);
        }
        for (y = 0; y < 416; y++) {
            lines[y] = (int)((y + 0.5f) * SCALE_Y);
        }
    }
    from = psm != p->psm && size == 2 ? dy & ~63 : dy, to = psm != p->psm && size == 2 ? (dy + h + 63) & ~63 : dy + h; /* the lines, or whole pages */
    from = lines[from < 416 ? from : 415], to = lines[to < 416 ? to - 1 : 415] + 1;
    prof_count[COUNT_READBACKS]++;
    /* the GE copies its lines to a free part of the vertices' memory: the other half, or behind them */
    ge_wait();
    bytes = (to - from) * 512 * wide;
    if (s_bytes < VERTEX_SIZE) {
        lent = s_vertexMemory + (s_half ? 0 : VERTEX_SIZE / 2);
    } else {
        if ((int)(((s_vertexPos + 63) & ~63) + bytes + s_late) > VERTEX_SIZE) {
            ge_sync();
        }
        lent = s_vertices + ((s_vertexPos + 63) & ~63);
    }
    sceKernelDcacheWritebackInvalidateRange(lent, bytes);
    ge_put(G_COPY_FROM, VRAM(p->place)), ge_put(G_COPY_FROM + 1, (VRAM(p->place) >> 8 & 0xFF0000) | 512);
    ge_put(G_COPY_TO, (uint32_t)lent), ge_put(G_COPY_TO + 1, ((uint32_t)lent >> 8 & 0xFF0000) | 512);
    ge_put(G_COPY_FROM_AT, from << 10), ge_put(G_COPY_TO_AT, 0);
    ge_put(G_COPY_SIZE, (to - from - 1) << 10 | (SCREEN_W - 1));
    ge_put(G_COPY, wide == 4);
    ge_put(G_TEXTURE_SYNC, 0);
    ge_wait();
    for (y = 0; y < h; y++) {
        for (x = 0; x < w; x++, out += size) {
            int px = dx + x, py = dy + y, at;
            uint32_t v = 0;

            if (psm != p->psm && size == 2) {
                if (x == 0 || px % 16 == 0) { /* the two formats have their blocks of 16 x 8 pixels in different places */
                    mx = px, my = py;
                    mem_other_16(psm, p->psm, &mx, &my);
                    mx -= px, my -= py;
                }
                px += mx, py += my;
            }
            if (px < 512 && py < 416) {
                at = (lines[py] - from) * 512 + columns[px];
                v = wide == 4 ? ((const uint32_t *)lent)[at] : ((const uint16_t *)lent)[at];
            }
            if (size > 2) {
                v = wide == 4 ? v : (v & 31) << 3 | (v >> 5 & 63) << 10 | (v >> 11) << 19;
                v = (v & 0xFFFFFF) | 0x80000000;
            }
            if (size == 2) {
                memcpy(out, &v, 2);
            } else {
                memcpy(out, &v, size == 4 ? 4 : 3);
            }
        }
    }
    return 1;
}

/* GS depth values (24 bits) from the depth buffer */
void ge_depth_read(int x0, int y0, int w, int h, uint8_t *out)
{
    const uint16_t *depth = (const uint16_t *)(crash_depth + DEPTH_PLACE);
    int x, y;

    prof_count[COUNT_READBACKS]++;
    ge_wait();
    for (y = y0; y < y0 + h; y++) {
        for (x = x0; x < x0 + w; x++) {
            int c = (int)((x + 0.5f) * SCALE_X), l = (int)((y + 0.5f) * SCALE_Y), z = c < SCREEN_W && l < SCREEN_H ? depth[l * 512 + c] : 0;

            z = (int)(z * 256 / s_depthScale);
            *out++ = z, *out++ = z >> 8, *out++ = z >> 16;
        }
    }
}

typedef struct { float u, v; uint32_t c; float x, y, z; } Vertex;

/* ---------------------------------------------------------------- small pictures */

/* Battle effects draw textures of their own, of up to 256 x 256 pixels with 24 or 32 bits. They are drawn as they are, without the scale of the screen: the
 * vertices have it, and ge_small_space() takes it out again. Those in the blocks of the picture for effects have their place in the GE's memory in the same
 * order, and are textures at once (six for the circles of Valefor's arrival, new in each picture). So is the strip with a movie's subtitles, which lies in the
 * depth buffer. All others lie among the textures and stay for the whole effect (the ground that breaks up): they go to the GS memory as soon as something else
 * comes. The same way of drawing serves the movies' pictures, which are 640 pixels wide. */
struct Side {
    int base, end, width;   /* GS blocks; pixels in a row */
    uint32_t place;
    int there, w, h;        /* w, h: so much of it was drawn */
    int alpha;              /* its alpha was drawn, too */
    Texture t;
};
static Side s_sides[8];
static Side *s_side, *s_waits;  /* that is drawn to; that has to go to the GS memory */
/* The GE holds two pieces of 16 pixels of a row: a wider area reads all of them again in each row, the clear of the picture took 0.6 instead of 0.3 ms. */
int ge_columns(void *vertices)
{
    Vertex *const to = vertices;
    const Vertex from = to[0], end = to[1];
    int x = ((int)from.x & ~31) + 32, n = 0;

    if (!(from.x > -1 && end.x <= 32 * GE_COLUMNS) || end.x - from.x <= 48) {
        return 2;
    }
    for (;; x += 32, n += 2) {
        to[n] = from, to[n + 1] = end;
        to[n].x = n ? x - 32 : from.x;
        if (x >= end.x) {
            return n + 2;
        }
        to[n + 1].x = x;
    }
}

int ge_small, ge_alphaPasses, ge_sideWaits; /* ge_small: 1 = a small picture, 2 = that of a movie */
#define STRIP 0x2100
#define MOVIE_W 640.0f
#define SIDE_FIRST 0x40000      /* bytes that lie in the place of the picture for effects; the others behind the depths of depth_look() */
#define SIDE_REST (KEPT_PLACE + 3 * 28 * 1024)
#define SIDE_DEPTH 16.0f        /* their depths are small: the ground has 1000 and its height */
static struct { uint32_t frame; float scale; int there; } s_looks[3];
static struct { uint32_t last; int ready, steady, lost; float fits; } s_eye = { .fits = DEPTH_SCALE }; /* lost: the depth buffer was a picture or an effect has filled it */

static void not_small(void)
{
    if (ge_small) {
        ge_small = 0;
        gfx_depth_unit = s_depthScale / 256;
    }
}

static int is_side(uint64_t frame)
{
    const int block = BITS(frame, 0, 9) * 32, width = BITS(frame, 16, 6), psm = BITS(frame, 24, 6);

    return psm <= CT24 && width > 0 && width < 8 && ((block >= 0x1A00 && block < 0x2100) || block >= 0x2E00);
}

static int is_strip(uint64_t frame) { return (frame & 0x3F3F01FF) == (STRIP / 32 | 8 << 16); }

/* FRAME changes. A small picture is drawn also in a step without a picture: the effect may need it for a long time. So is the large one for effects: when one
 * scene goes over into the next, the last picture of the old one is copied there once */
void ge_target(uint64_t frame)
{
    static uint32_t skipped; /* the step, + 1 */
    const int side = is_side(frame) || (frame & 0x3F01FF) == (0x1A00 / 32 | 8 << 16);

    not_small();
    if (side && gfx_skip) {
        skipped = ge_frame + 1, gfx_skip = 0;
    } else if (!side && skipped) {
        gfx_skip = skipped == ge_frame + 1 ? pace_left_out : gfx_skip;
        skipped = 0;
    }
}

static void side_out(Side *s)
{
    if (s == s_waits) {
        s_waits = 0, ge_sideWaits = 0, s_goesOn = s;
    }
    s->there = 0, s_sidesThere--;
    if (s->base == STRIP) { /* only the movie reads the subtitles; the game has put the room's textures back in the upper bits of these blocks */
        return;
    }
    ge_wait();
    sceKernelDcacheWritebackInvalidateRange((void *)VRAM(s->place), s->width * 4 * s->h);
    mem_drawn(s->base, s->width / 64, s->w, s->h, s->alpha, (const uint32_t *)VRAM(s->place), s->width);
    gs_version++, gs_textures++;
}

void ge_sides_out(int lo, int hi) /* somebody reads these blocks from the GS memory */
{
    Side *s;

    for (s = s_sides; s < s_sides + 8; s++) {
        if (s->there && lo < s->end && hi >= s->base) {
            side_out(s);
        }
    }
}

static void sides_change(int lo, int hi) /* other data come to these blocks */
{
    Side *s;

    for (s = s_sides; s < s_sides + 8; s++) {
        if (s->there && lo < s->end && hi >= s->base) {
            s->there = 0, s_sidesThere--;
        }
    }
    if (s_goesOn && lo < s_goesOn->end && hi >= s_goesOn->base) {
        s_goesOn = 0;
    }
}

static const Texture *side_texture(uint64_t tex0)
{
    const int base = BITS(tex0, 0, 14), psm = BITS(tex0, 20, 6);
    Side *s;
    Texture *t;

    for (s = s_sides; s < s_sides + 8 && !(s->there && base >= s->base && base < s->end); s++) {
    }
    if (s == s_sides + 8) {
        return 0;
    }
    if (psm > CT24 || (int)BITS(tex0, 14, 6) * 64 != s->width || base & 31) {
        if (s->base != STRIP) {
            gfx_note("small picture in another format, TEX0", (uint32_t)tex0 & 0x3FFFFFF);
        }
        side_out(s);
        return 0;
    }
    t = &s->t;
    t->data = (uint8_t *)VRAM(s->place + (base - s->base) * 256);
    t->format = GU_PSM_8888, t->picture = 2, t->clut = 0;
    t->w = 1 << BITS(tex0, 26, 4), t->h = 1 << BITS(tex0, 30, 4), t->stride = s->width;
    t->alpha = psm == CT24 ? texa(psm) : -1;
    return t;
}

/* the small picture for FRAME and SCISSOR, 0 = it is none */
static Side *side_target(uint64_t frame, uint64_t scissor)
{
    const int block = BITS(frame, 0, 9) * 32, width = BITS(frame, 16, 6), w = BITS(scissor, 16, 11) + 1, h = is_strip(frame) ? 128 : BITS(scissor, 48, 11) + 1;
    const int pages = (h + 31) / 32 * width, end = block + pages * 32, size = pages * 0x2000, in = (block - 0x1A00) * 256;
    uint32_t place = KEPT_PLACE;
    Side *s, *best = 0;

    if ((!is_side(frame) && !is_strip(frame)) || w > width * 64 || size > SIDE_FIRST) {
        return 0;
    }
    if (block < 0x2100) {
        place = in + size <= SIDE_FIRST ? s_pictures[2].place + in : SIDE_REST + in - SIDE_FIRST;
        if (end > 0x2100 || (in < SIDE_FIRST && in + size > SIDE_FIRST) || place + size > KEPT_PLACE + 0x44000) {
            return 0;
        }
    } else if (block == STRIP) {
        place = DEPTH_PLACE;
    }
    for (s = s_sides; s < s_sides + 8; s++) {
        if (s->there && s->base == block && s->width == width * 64) {
            best = s;
        } else if (s->there && place < s->place + (s->end - s->base) * 256 && s->place < place + size
                   && !(s->base < 0x2100 && block < 0x2100 && s->width == width * 64)) { /* its place is needed. Neighbours lie as on the PS2 */
            s->there = 0, s_sidesThere--;
        }
    }
    for (s = s_sides; s < s_sides + 8 && !best; s++) {
        best = s->there ? 0 : s;
    }
    if (s_goesOn) {
        s = s_goesOn, s_goesOn = 0;
        if (s->base == block && s->width == width * 64) {
            s->there = 1, s_sidesThere++;
            s_waits = s, ge_sideWaits = 1;
            best = s;
        }
    }
    if (!best) {
        best = s_sides, best->there = 0, s_sidesThere--;
    }
    s = best;
    if (!s->there) {
        *s = (Side){ .base = block, .end = end, .width = width * 64, .place = place, .there = 1 };
        s_sidesThere++;
        s_stamp = ((s_stamp + 1) & 0x3FFFFFFF) | !(s_stamp + 1);
        if (block < 0x2100) {
            s_pictures[2].drawn = 0;
        } else if (block == STRIP) {
            s_pictures[3].drawn = 0;
            s_eye.lost = 1, s_eye.ready = 0;
        } else {
            s_waits = s, ge_sideWaits = 1;
            s_looks[0].there = s_looks[1].there = s_looks[2].there = 0; /* they lie there, too */
        }
    }
    s->end = end > s->end ? end : s->end, s->w = w > s->w ? w : s->w, s->h = h > s->h ? h : s->h;
    return s;
}

/* The GE does not write a drawing's alpha, but it writes the stencil's value to the same bits. One value for a whole drawing comes with its colors. Else its pixels
 * come five times more, once for each of the upper bits of alpha: the alpha test lets those through that have the bit, the lower bits are the upper ones again. */
static int one_alpha(void) /* that of all pixels, up to 255; -1 = it is in the texture */
{
    const Texture *t = ge_texture;
    const int own = t ? (ge_alpha * ge_alphaScale >> 8) + ge_alphaAdd : ge_alpha, a = own >= 0x80 ? 255 : own * 2, func = ge_now[G_TEXTURE_FUNC];
    int i, is;

    if (!t || !(func >> 8 & 1)) {
        return a;
    }
    if (!t->clut) {
        return -1;
    }
    is = t->clut[0] >> 24;
    for (i = s_entries * 8; --i > 0;) {
        if (t->clut[i] >> 24 != (uint32_t)is) {
            return -1;
        }
    }
    return (func & 255) == GU_TFX_REPLACE ? is : is * a / 255;
}

static void side_alpha(int write)
{
    int a;

    ge_alphaPasses = 0;
    if (!write) {
        return;
    }
    a = one_alpha();
    s_side->alpha = 1;
    ge_alphaPasses = a < 0 ? 5 : 0;
    ge_set(G_STENCIL_TEST, 1);
    ge_set(G_STENCIL_FUNC, GU_ALWAYS | (a < 0 ? 0 : a) << 8 | 0xFF0000);
    ge_set(G_STENCIL_OP, GU_REPLACE << 16);
    ge_set(G_MASK_ALPHA, 0);
}

void ge_alpha_pass(int k)
{
    static const uint8_t writes[5] = { 0x84, 0x42, 0x21, 0x10, 0x08 };
    const int bit = 0x80 >> k;

    ge_set(G_MASK, 0xFFFFFF);
    ge_set(G_DEPTH_MASK, 1);
    ge_set(G_ALPHA_TEST, 1);
    ge_set(G_ALPHA_FUNC, GU_EQUAL | bit << 8 | bit << 16);
    ge_set(G_STENCIL_FUNC, GU_ALWAYS | 0xFFFF00);
    ge_set(G_MASK_ALPHA, ~writes[k]);
}

/* state for drawing without the GS registers: all pixels, no depth */
static void plain_state(void)
{
    not_small();
    if (s_waits) {
        side_out(s_waits);
    }
    s_goesOn = 0;
    ge_forget_state();
    ge_set(G_SCISSOR, 0);
    ge_set(G_SCISSOR + 1, (SCREEN_H - 1) << 10 | (SCREEN_W - 1));
    ge_set(G_MASK, 0);
    ge_set(G_MASK_ALPHA, 0xFF);
    ge_set(G_DEPTH_FUNC, GU_ALWAYS);
    ge_set(G_DEPTH_MASK, 1);
    ge_set(G_ALPHA_TEST, 0);
    ge_set(G_STENCIL_TEST, 0);
    ge_set(G_DITHER, 0);
    ge_set(G_FOG, 0);
    ge_set(G_BLEND, 0);
}

/* the whole picture that lies there, in columns that fit the GE's texture cache */
static void draw_picture(uint32_t place, int format, uint32_t color)
{
    enum { WIDTH = 32 };
    int i, n = SCREEN_W / WIDTH * 2;
    Vertex *v = ge_vertices(n * sizeof *v);

    for (i = 0; i < n; i++) {
        v[i].x = v[i].u = (i + 1) / 2 * WIDTH;
        v[i].y = v[i].v = i & 1 ? SCREEN_H : 0;
        v[i].z = 0;
        v[i].c = color;
    }
    ge_set(G_TEXTURE, 1);
    ge_set(G_TEXTURE_FUNC, GU_TFX_MODULATE);
    ge_set(G_TEXTURE_FILTER, 0);
    ge_set(G_TEXTURE_WRAP, 0x101);
    ge_set(G_TEXTURE_MODE, 0);
    ge_set(G_TEXTURE_FORMAT, format);
    ge_set(G_TEXTURE_AT, VRAM(place));
    ge_set(G_TEXTURE_WIDTH, (VRAM(place) >> 8 & 0xF0000) | 512);
    ge_set(G_TEXTURE_SIZE, 0x909);
    ge_put(G_TEXTURE_FLUSH, 0);
    ge_draw(GU_SPRITES, V_FLAT, sizeof *v, n, v, 0);
}

/* ---------------------------------------------------------------- brightness, contrast, gamma */

/* They are put onto the finished picture, before what the port writes over it: out = a * in + o, then in + k * in * (1 - in), which is close to a gamma
 * curve and one drawing for the GE. Nothing is drawn for those that are in the middle. */
int gfx_tune[3] = { TUNE_MIDDLE, TUNE_MIDDLE, TUNE_MIDDLE };

int gfx_tunes(void) { return gfx_tune[0] != TUNE_MIDDLE || gfx_tune[1] != TUNE_MIDDLE || gfx_tune[2] != TUNE_MIDDLE; }

static uint32_t grey(float v) { return (uint32_t)(v < 0 ? 0 : v > 255 ? 255 : v + 0.5f) * 0x10101; }

static void tune_blend(int from, int to, int less, uint32_t times)
{
    ge_set(G_BLEND, 1);
    ge_set(G_BLEND_FUNC, from | to << 4 | (less ? GU_REVERSE_SUBTRACT : GU_ADD) << 8);
    ge_set(G_BLEND_FUNC + 1, 0xFFFFFF);
    ge_set(G_BLEND_FUNC + 2, times);
}

/* the picture's colors times "times", and a grey more or less */
static void tune_flat(float times, float more)
{
    const int less = more < 0;
    Vertex *v = ge_vertices(2 * sizeof *v);

    if (times >= 1 && more < 0.5f && more > -0.5f) {
        return;
    }
    tune_blend(GU_FIX, GU_FIX, less, grey(times * 255));
    ge_set(G_TEXTURE, 0);
    v[0] = (Vertex){ 0, 0, 0xFF000000 | grey(less ? -more : more), 0, 0, 0 }, v[1] = v[0];
    v[1].x = SCREEN_W, v[1].y = SCREEN_H;
    ge_draw(GU_SPRITES, V_FLAT, sizeof *v, 2, v, 0);
}

static void tune_linear(uint32_t place, int format, float a, float o)
{
    if (a <= 1) {
        tune_flat(a, o);
        return;
    }
    tune_flat(1, o / a); /* first, or what is bright would be cut off */
    tune_blend(GU_FIX, GU_FIX, 0, 0xFFFFFF);
    draw_picture(place, format, 0xFF000000 | grey((a - 1) * 255));
}

static void tune_gamma(uint32_t place, int format, float k)
{
    if (k != 0) {
        tune_blend(1 /* 1 - what is there */, GU_FIX, k < 0, 0xFFFFFF);
        draw_picture(place, format, 0xFF000000 | grey((k < 0 ? -k : k) * 255));
    }
}

/* back: a picture that has it loses it, as far as that is possible */
static void tune(uint32_t place, int format, int back)
{
    const float a = 1 + (gfx_tune[1] - TUNE_MIDDLE) * 0.05f, o = 128 * (1 - a) + (gfx_tune[0] - TUNE_MIDDLE) * 6, k = (gfx_tune[2] - TUNE_MIDDLE) * 0.07f;

    plain_state();
    set_target(place, format);
    if (back) {
        tune_gamma(place, format, -k);
        tune_linear(place, format, 1 / a, -o / a);
    } else {
        tune_linear(place, format, a, o);
        tune_gamma(place, format, k);
    }
    ge_set(G_BLEND, 0);
}

static int s_keptMenu;          /* a menu of the game lies over the picture that is kept */
static uint32_t s_keptRaw;      /* the picture (ge_frame) that was kept as the game has drawn it, for the port's menu; 0 = none */

static void keep(uint32_t place)
{
    ge_flush();
    plain_state();
    set_target(KEPT_PLACE, GU_PSM_5650);
    ge_set(G_DITHER, 1);
    draw_picture(place, GU_PSM_8888, 0xFFFFFFFF);
}

static const Picture *hidden(void);
static void drain(void);
int port_in_menu(void);

/* the picture is complete */
static void tune_done(void)
{
    const uint32_t place = hidden()->place, bit = tuned_bit(place);

    s_keptMenu = s_keptMenu && port_in_menu();
    if (!gfx_tunes() || s_tuned & bit) {
        return;
    }
    if (pad_menu_waits() && !s_keptMenu) {
        keep(place);
        s_keptRaw = ge_frame;
    }
    ge_flush();
    tune(place, GU_PSM_8888, 0);
    s_tuned |= bit;
}

/* For the port's menu, before it opens: the picture behind it stays there without brightness, contrast and gamma. 0 = with the next picture. If a menu of the
 * game is open, that is the one that this menu keeps already. */
int gfx_preview_keep(void)
{
    if (!s_keptMenu && (!s_keptRaw || ge_frame - s_keptRaw > 1)) {
        if (gfx_tunes()) {
            return 0;
        }
        keep(s_shown->place);
    }
    s_keptRaw = 0;
    return 1;
}

/* that picture with the settings as they are now, as the ground for gfx_menu_begin(2) */
void gfx_preview(void)
{
    const uint32_t place = hidden()->place;

    ge_flush();
    drain();
    plain_state();
    set_target(place, GU_PSM_8888);
    draw_picture(KEPT_PLACE, GU_PSM_5650, 0xFFFFFFFF);
    if (gfx_tunes()) {
        tune(place, GU_PSM_8888, 0);
    }
    ge_flush();
}

/* The menus are drawn over the picture that was shown last. The PS2 takes it to main memory and back in 13 strips, which go through the
 * texture memory; here it stays in the GE's, with 16 bits. */
void gfx_keep_screen(void)
{
    keep(s_shown->place);
    if (s_tuned & tuned_bit(s_shown->place)) {
        tune(KEPT_PLACE, GU_PSM_5650, 1); /* it gets it again together with the menu */
    }
    s_keptMenu = 1;
}

void gfx_draw_kept(int alpha, int gray)
{
    const Picture *to = find_picture(BITS(gs[R_FRAME], 0, 9) * 32);

    if (gfx_skip) {
        return;
    }
    ge_flush();
    plain_state();
    if (!to) {
        return;
    }
    set_target(to->place, to->format);
    alpha = alpha >= 0x80 ? 255 : alpha * 2;
    gray = gray >= 0x80 ? 255 : gray * 2;
    ge_set(G_BLEND, 1);
    ge_set(G_BLEND_FUNC, GU_SRC_ALPHA | GU_ONE_MINUS_SRC_ALPHA << 4);
    draw_picture(KEPT_PLACE, GU_PSM_5650, (uint32_t)alpha << 24 | gray * 0x10101);
}

/* A plane of 8-bit values over the middle of the screen, in strips that fit the GE's texture cache. A texture has 512 columns at most, a
 * wider plane is drawn from two. The last line on the screen stays inside of the plane, behind it lies the next one. */
static void plane_colors(const uint32_t *colors)
{
    ge_set(G_CLUT, (uint32_t)colors);
    ge_set(G_CLUT + 1, (uint32_t)colors >> 8 & 0xF0000);
    ge_put(G_CLUT_LOAD, 32);
}

static void plane_part(const uint8_t *plane, int part, int width)
{
    uint32_t at = (uint32_t)plane + part * 256 * 8; /* blocks of 16 x 8 */

    ge_set(G_TEXTURE_AT, at);
    ge_set(G_TEXTURE_WIDTH, (at >> 8 & 0xF0000) | width);
    ge_put(G_TEXTURE_FLUSH, 0);
}

static void draw_plane(const uint8_t *plane, int width, int height, const uint32_t *colors, float wide)
{
    const float start = (SCREEN_W - wide) / 2, perX = width / wide, perY = (height - 0.5f) / (SCREEN_H - 0.5f);
    const int left = start > 0 ? (int)start + 1 : 0, right = SCREEN_W - left;
    int x, next, part, last = -1;

    plane_colors(colors);
    for (x = left; x < right; x = next) {
        float u = (x - start) * perX;
        Vertex *v = ge_vertices(2 * sizeof *v);

        next = (x & ~31) + 32;
        next = next < right ? next : right;
        part = (next - start) * perX + 1 > 512;
        if (part != last) {
            plane_part(plane, part, width);
            last = part;
        }
        v[0] = (Vertex) { u - part * 256, 0, 0xFFFFFFFF, x, 0, 0 };
        v[1] = (Vertex) { u - part * 256 + (next - x) * perX, SCREEN_H * perY, 0xFFFFFFFF, next, SCREEN_H, 0 };
        ge_draw(GU_SPRITES, V_FLAT, sizeof *v, 2, v, 0);
    }
}

/* The even lines of a plane alone. The GE's filter would take the odd ones between them, so each line of the screen is drawn by itself: the even line above
 * it, then the one below it over that with the share that it has. Neighbours on the screen read the same blocks of the texture. */
static void draw_even_lines(const uint8_t *plane, int width, int height, const uint32_t *colors, float wide)
{
    const float start = (SCREEN_W - wide) / 2, perX = width / wide, perY = (height - 0.5f) / (SCREEN_H - 0.5f);
    const int left = start > 0 ? (int)start + 1 : 0, right = SCREEN_W - left, middle = width > 512 ? SCREEN_W / 2 : right;
    int part, below, y;

    plane_colors(colors);
    ge_set(G_BLEND_FUNC, GU_SRC_ALPHA | GU_ONE_MINUS_SRC_ALPHA << 4);
    for (part = 0; part < (width > 512 ? 2 : 1); part++) {
        const int x0 = part ? middle : left, x1 = part ? right : middle;
        const float u0 = (x0 - start) * perX - part * 256, u1 = (x1 - start) * perX - part * 256;

        plane_part(plane, part, width);
        for (below = 0; below < 2; below++) {
            Vertex *v = ge_vertices(SCREEN_H * 2 * sizeof *v);

            ge_set(G_BLEND, below);
            for (y = 0; y < SCREEN_H; y++) {
                float at = ((y + 0.5f) * perY - 0.5f) / 2;
                int line = at > 0 ? (int)at : 0, share = at > line ? (int)((at - line) * 255) : 0;
                uint32_t color = below ? (uint32_t)share << 24 | 0xFFFFFF : 0xFFFFFFFF;

                line += below && line < height / 2 - 1;
                v[2 * y] = (Vertex) { u0, 2 * line + 0.5f, color, x0, y, 0 };
                v[2 * y + 1] = (Vertex) { u1, 2 * line + 0.5f, color, x1, y + 1, 0 };
            }
            ge_draw(GU_SPRITES, V_FLAT, sizeof *v, SCREEN_H * 2, v, 0);
        }
    }
}

/* Battle effects fill the picture or the depth buffer in the middle of a frame; on the PS2 by an upload of 208 squares of pixels. */
void gfx_fill(int block, uint32_t value, int depth)
{
    const Picture *to = find_picture(depth ? (int)BITS(gs[R_FRAME], 0, 9) * 32 : block);
    uint32_t color = value | 0xFF000000;
    Vertex *v;

    if (gfx_skip || !to) {
        return;
    }
    ge_flush();
    if (depth && ge_dump_on) {
        ge_sync(); /* the next list begins with the depths that go now */
    }
    plain_state();
    set_target(to->place, to->format);
    ge_set(G_TEXTURE, 0);
    if (depth) {
        ge_set(G_MASK, 0xFFFFFF);
        ge_set(G_DEPTH_MASK, 0);
        s_eye.lost = 1;
    }
    v = ge_vertices(GE_COLUMNS * 2 * sizeof *v);
    v[0] = (Vertex) { 0, 0, color, 0, 0, (value & 0xFFFFFF) * gfx_depth_unit };
    v[1] = (Vertex) { 0, 0, color, SCREEN_W, SCREEN_H, (value & 0xFFFFFF) * gfx_depth_unit };
    ge_draw(GU_SPRITES, V_FLAT, sizeof *v, ge_columns(v), v, 0);
}

/* planes: Y, then Cb and Cr with half the width and height, in the GE's order of blocks. colors: what Y, Cb, Cr add and what Cb, Cr subtract */
void gfx_planes(const uint8_t *planes, int width, int height, const uint32_t (*colors)[256], int how)
{
    const Picture *to = find_picture(BITS(gs[R_FRAME], 0, 9) * 32);
    const uint8_t *cb = planes + width * height, *cr = cb + width * height / 4;
    const int wide = how & PLANES_WIDE;
    const float shown = wide ? SCREEN_W : SCREEN_H * 4 / 3.0f;
    const int side = wide ? 0 : (int)((SCREEN_W - shown) / 2) + 1;
    Vertex *v;

    if (gfx_skip) {
        return;
    }
    ge_flush();
    plain_state();
    if (!to) {
        return;
    }
    set_target(to->place, to->format);
    ge_set(G_TEXTURE, 0);
    v = ge_vertices(4 * sizeof *v);
    v[0] = (Vertex) { 0, 0, 0xFF000000, 0, 0, 0 }, v[1] = (Vertex) { 0, 0, 0xFF000000, side, SCREEN_H, 0 };
    v[2] = (Vertex) { 0, 0, 0xFF000000, SCREEN_W - side, 0, 0 }, v[3] = (Vertex) { 0, 0, 0xFF000000, SCREEN_W, SCREEN_H, 0 };
    ge_draw(GU_SPRITES, V_FLAT, sizeof *v, 4, v, 0);
    ge_set(G_TEXTURE, 1);
    ge_set(G_TEXTURE_FUNC, GU_TFX_REPLACE);
    ge_set(G_TEXTURE_FILTER, 0x101);
    ge_set(G_TEXTURE_WRAP, 0x101);
    ge_set(G_TEXTURE_MODE, 1);
    ge_set(G_TEXTURE_FORMAT, GU_PSM_T8);
    ge_set(G_TEXTURE_SIZE, 0x909);
    ge_set(G_CLUT_FORMAT, GU_PSM_8888 | 0xFF << 8);
    (how & PLANES_MIXED ? draw_even_lines : draw_plane)(planes, width, height, colors[0], shown);
    ge_set(G_BLEND, 1);
    ge_set(G_BLEND_FUNC, GU_FIX | GU_FIX << 4);
    ge_set(G_BLEND_FUNC + 1, 0xFFFFFF);
    ge_set(G_BLEND_FUNC + 2, 0xFFFFFF);
    draw_plane(cb, width / 2, height / 2, colors[1], shown);
    draw_plane(cr, width / 2, height / 2, colors[2], shown);
    ge_set(G_BLEND_FUNC, GU_FIX | GU_FIX << 4 | GU_REVERSE_SUBTRACT << 8);
    draw_plane(cb, width / 2, height / 2, colors[3], shown);
    draw_plane(cr, width / 2, height / 2, colors[4], shown);
    ge_kick();
}

void gfx_picture(const uint8_t *colors, int small)
{
    const Picture *to = find_picture(BITS(gs[R_FRAME], 0, 9) * 32);
    Vertex *v;
    int x;

    if (gfx_skip) {
        return;
    }
    ge_flush();
    plain_state();
    if (!to) {
        return;
    }
    set_target(to->place, to->format);
    ge_set(G_TEXTURE, 1);
    ge_set(G_TEXTURE_FUNC, GU_TFX_REPLACE);
    ge_set(G_TEXTURE_FILTER, 0);
    ge_set(G_TEXTURE_WRAP, 0x101);
    ge_set(G_TEXTURE_MODE, 0);
    ge_set(G_TEXTURE_FORMAT, small ? GU_PSM_5650 : GU_PSM_8888);
    ge_set(G_TEXTURE_SIZE, 0x909);
    ge_set(G_TEXTURE_AT, (uint32_t)colors);
    ge_set(G_TEXTURE_WIDTH, ((uint32_t)colors >> 8 & 0xF0000) | 512);
    ge_put(G_TEXTURE_FLUSH, 0);
    v = ge_vertices(SCREEN_W / 16 * 2 * sizeof *v);
    for (x = 0; x < SCREEN_W; x += 16) { /* narrow strips suit the texture's cache */
        v[x / 8] = (Vertex) { x, 0, 0xFFFFFFFF, x, 0, 0 };
        v[x / 8 + 1] = (Vertex) { x + 16, SCREEN_H, 0xFFFFFFFF, x + 16, SCREEN_H, 0 };
    }
    ge_draw(GU_SPRITES, V_FLAT, sizeof *v, SCREEN_W / 16 * 2, v, 0);
    ge_kick();
}

static const Picture *s_next_shown;  /* the display has it already for the blank with this number, 0 = none */
static uint32_t s_nextBlank;
static int s_ready;
static const Picture *s_queued; /* complete, and in s_before */

int ge_goes_on(void) { return s_queued != 0; }

/* The firmware takes a picture at once only if its format and width are those of the one before: not the first one after the start, and perhaps not the
 * first one after a dialog of the system. That one comes with the next blank, and sets them. An emulator takes all. */
static volatile uint32_t s_seen; /* the place that the display shows, or will at the next blank */

static void display_place(uint32_t place, int when)
{
    static int told;
    int r;

    prof_count[COUNT_SWITCHED] += s_seen != place;
    r = sceDisplaySetFrameBuf((void *)VRAM(place), 512, PSP_DISPLAY_PIXEL_FORMAT_8888, when);

    s_seen = place;
    if (r < 0) {
        int again = sceDisplaySetFrameBuf((void *)VRAM(place), 512, PSP_DISPLAY_PIXEL_FORMAT_8888, PSP_DISPLAY_SETBUF_NEXTFRAME);

        if (told++ < 4) {
            host_log("display: %08x, with the next blank %08x\n", r, again);
        }
    }
}

static void display(const Picture *p, int when) { display_place(p->place, when); }

int gfx_stopped; /* the screen belongs to somebody else now (crash.c) */

void gfx_blank(void) /* a vertical blank has begun; in a thread above all others */
{
    if (s_before.busy && sceGeListSync(s_before.id, 1) <= 0) {
        if (!gfx_stopped) {
            display_place(s_before.place, PSP_DISPLAY_SETBUF_IMMEDIATE);
        }
        s_before.busy = 0;
    }
}

void ge_third(uint32_t place) { s_third = place; }

int ge_working(void) /* 1 = it draws at this moment; in any thread */
{
    enum { DRAWS = 2 }; /* 3: it has come to the end of what the CPU gave it */
    const int id = s_id;

    return (id >= 0 && sceGeListSync(id, 1) == DRAWS) || (s_before.busy && sceGeListSync(s_before.id, 1) == DRAWS);
}

static void drain(void) /* everything is drawn and shown */
{
    ge_sync();
    before_shown();
}

/* A picture that came late goes to the display at the next blank, and the game goes on. The place of the one before is free after that
 * blank (s_flip); until then the GE gets nothing. */
static void flip_done(void)
{
    if (s_flip) {
        ProfMark wait = prof_begin();

        if ((int)(sceDisplayGetVcount() - s_flip) < 0) {
            sceDisplayWaitVblankStart();
        }
        s_flip = 0;
        gfx_stats.waitTime += prof_end(PROF_GE_WAIT, wait);
    }
}

static const Picture *hidden(void) { return &s_pictures[s_shown == &s_pictures[0]]; }

/* The main loop's picture is complete, the game only waits for its time (TkSyncV). So the GE's end is waited for now, and the display gets
 * the picture before the blank that the game waits for: however late the game's thread runs after it, nothing tears. */
static void over_all(void) /* what the port shows over the game's picture */
{
    tune_done();
    osd_draw();
    drain();
    dialog_draw();
}

/* ---------------------------------------------------------------- the scale of depth */

/* GS depths have 24 bits, 2^24 / w for what is w away from the camera, those of the GE 16: of its steps two would be left for what is 30000 away, and skies and
 * far buildings would flicker. So its depths are DEPTH_SCALE times larger: a near limit that stays, as games for the PSP have it. What is nearer than
 * w = DEPTH_SCALE all has the nearest depth, and the map ends there. That is seldom: faces come up to about 8, a rock before the camera up to 5.
 * To see it, each picture leaves some of its depths beside the picture that gfx_keep_screen keeps. If the nearest thing reached the limit, the next picture has the scale 1, which has room for all, and the one after it the largest
 * that fits; it grows again if a larger one would have fitted for a second. A cut changes nothing by itself. */
#define DEPTH_TOP 65544.0f      /* the GE's end of depth; a little more than 65535, or rounding would cut that off, too */
#define LOOK_W 32
#define LOOK_H 28
#define AT_LIMIT 65000          /* the map is cut there: its last pixels have a little less than all others */
#define FITS (65536 * 0.8f)     /* the nearest may come a little nearer until the next look */
#define LONG 30                 /* pictures that a step has to fit */
float gfx_depth_unit = DEPTH_SCALE / 256.0f;

static void depth_scale(float scale)
{
    s_depthScale = scale;
    gfx_depth_unit = scale / 256;
    ge_small = 0; /* the next ge_state says it again */
}

/* A mark that the GE leaves below its depths, another one in each picture. An emulator that draws with the PC's graphics card does not bring the
 * pictures to the PSP's memory: the depths would be those of nothing, and the scale so large that all that is near had the same depth. */
#define MARK_Y (3 * LOOK_H)
static uint32_t look_mark(uint32_t frame) { return (frame % 29 + 1) * 0x0841; } /* 5650: the same share of each color */

/* some of the picture's depths, others in each picture, go where ge_depth_next finds them */
static void depth_look(void)
{
    const int i = ge_frame % 3, y = i * LOOK_H;
    const float u = (ge_frame * 7 & 15) - 7.5f, w = 512 / LOOK_W, v = (int)(ge_frame * 4 % 9) - 4, h = 9;
    Vertex *o;

    s_looks[i].there = 0;
    if (s_eye.lost) {
        s_eye.lost = 0;
        return;
    }
    plain_state();
    set_target(KEPT_PLACE, GU_PSM_5650);
    if (!s_eye.ready) { /* the depths beside the picture, which the texture shows between the others: the GE keeps them in another order */
        s_eye.ready = 1;
        ge_set(G_SCISSOR, SCREEN_W);
        ge_set(G_SCISSOR + 1, (SCREEN_H - 1) << 10 | 511);
        ge_set(G_TEXTURE, 0);
        ge_set(G_MASK, 0xFFFFFF);
        ge_set(G_DEPTH_MASK, 0);
        o = ge_vertices(2 * sizeof *o);
        o[0] = (Vertex){ 0, 0, 0, SCREEN_W, 0, 0 }, o[1] = (Vertex){ 0, 0, 0, 512, SCREEN_H, 0 };
        ge_draw(GU_SPRITES, V_FLAT, sizeof *o, 2, o, 0);
        return;
    }
    ge_set(G_SCISSOR, y << 10 | SCREEN_W);
    ge_set(G_SCISSOR + 1, (y + LOOK_H - 1) << 10 | (SCREEN_W + LOOK_W - 1));
    ge_set(G_TEXTURE, 1);
    ge_set(G_TEXTURE_FUNC, GU_TFX_REPLACE);
    ge_set(G_TEXTURE_FILTER, 0);
    ge_set(G_TEXTURE_WRAP, 0x101);
    ge_set(G_TEXTURE_MODE, 0);
    ge_set(G_TEXTURE_FORMAT, GU_PSM_5650);
    ge_set(G_TEXTURE_AT, VRAM(DEPTH_PLACE));
    ge_set(G_TEXTURE_WIDTH, (VRAM(DEPTH_PLACE) >> 8 & 0xF0000) | 512);
    ge_set(G_TEXTURE_SIZE, 0x909);
    ge_put(G_TEXTURE_FLUSH, 0);
    o = ge_vertices(2 * sizeof *o);
    o[0] = (Vertex){ u, v, 0xFFFFFFFF, SCREEN_W, y, 0 }, o[1] = (Vertex){ u + LOOK_W * w, v + LOOK_H * h, 0xFFFFFFFF, SCREEN_W + LOOK_W, y + LOOK_H, 0 };
    ge_draw(GU_SPRITES, V_FLAT, sizeof *o, 2, o, 0);
    if (host_emulator()) {
        ge_set(G_TEXTURE, 0);
        ge_set(G_SCISSOR, MARK_Y << 10 | SCREEN_W);
        ge_set(G_SCISSOR + 1, MARK_Y << 10 | (SCREEN_W + LOOK_W - 1));
        o = ge_vertices(2 * sizeof *o);
        o[0] = (Vertex){ 0, 0, 0, SCREEN_W + i, MARK_Y, 0 }, o[1] = (Vertex){ 0, 0, 0xFF000000 | (ge_frame % 29 + 1) * 0x080808, SCREEN_W + i + 1, MARK_Y + 1, 0 };
        ge_draw(GU_SPRITES, V_FLAT, sizeof *o, 2, o, 0);
    }
    s_looks[i].frame = ge_frame, s_looks[i].scale = s_depthScale, s_looks[i].there = 1;
}

/* for a test: how many of the last look's depths belong to something; -1 = there is none yet */
int gfx_look_filled(void)
{
    const uint16_t *from = (const uint16_t *)(0x44000000 + KEPT_PLACE);
    int i, x, y, n = 0, best = -1;

    for (i = 0; i < 3; i++) {
        if (s_looks[i].there && s_looks[i].frame + 2 <= ge_frame && (best < 0 || (int)(s_looks[i].frame - s_looks[best].frame) > 0)) {
            best = i;
        }
    }
    if (best < 0 || ge_frame - s_looks[best].frame > 8) {
        return -1;
    }
    for (y = 0; y < LOOK_H; y++) {
        for (x = 0; x < LOOK_W; x++) {
            n += from[(best * LOOK_H + y) * 512 + SCREEN_W + x] != 0;
        }
    }
    return n;
}

/* ge_frame is the new picture's number; the last one may still be with the GE */
void ge_depth_next(void)
{
    const uint32_t done = ge_frame - (s_before.busy ? 2 : 1);
    int i, best = -1;

    if (s_sidesThere) {
        sides_change(STRIP, STRIP); /* each picture of a movie has its own */
    }
    for (i = 0; i < 3; i++) {
        if (s_looks[i].there && (int)(done - s_looks[i].frame) >= 0 && (best < 0 || (int)(s_looks[i].frame - s_looks[best].frame) > 0)) {
            best = i;
        }
    }
    if (best < 0 || s_looks[best].frame == s_eye.last) {
        return;
    }
    const uint32_t *from = (const uint32_t *)(0x44000000 + KEPT_PLACE + (best * LOOK_H * 512 + SCREEN_W) * 2);
    const float had = s_looks[best].scale;
    float scale = 1;
    uint32_t most = 1;
    int x, y;

    s_eye.last = s_looks[best].frame;
    if (had != s_depthScale) { /* from before the last change */
        return;
    }
    if (host_emulator() && ((const uint16_t *)(0x44000000 + KEPT_PLACE))[MARK_Y * 512 + SCREEN_W + best] != look_mark(s_looks[best].frame)) {
        static int said;

        if (!said++) {
            host_log("depth: the GE's pictures cannot be read (an emulator's hardware renderer), so its scale stays the same\n");
        }
        return;
    }
    for (y = 0; y < LOOK_H; y++, from += 256) {
        for (x = 0; x < LOOK_W / 2; x++) {
            const uint32_t two = from[x], a = two & 0xFFFF, b = two >> 16;

            most = a > most ? a : most;
            most = b > most ? b : most;
        }
    }
    if (most >= AT_LIMIT) { /* this one was too large, and will be for a while */
        s_eye.fits = had > 2 ? had / 2 : 1;
        s_eye.steady = 0;
        depth_scale(1);
        return;
    }
    while (scale < DEPTH_SCALE && most * scale * 2 <= had * FITS) {
        scale *= 2;
    }
    if (scale <= s_eye.fits) {
        s_eye.fits = scale;
        s_eye.steady = 0;
    } else if (++s_eye.steady > LONG) {
        s_eye.fits = scale;
    }
    if (s_eye.fits != had) {
        depth_scale(s_eye.fits);
    }
}

/* Something will be w away from the camera in the picture that begins: the scale is right for it from the first one on, see port_view() */
void gfx_near(float w)
{
    float scale = s_eye.fits;

    while (scale > 1 && scale > w * (FITS / 65536)) {
        scale /= 2;
    }
    if (scale != s_eye.fits) {
        ge_flush();
        s_eye.fits = scale, s_eye.steady = 0;
        depth_scale(scale);
    }
}

void gfx_scene(void) /* the scene is drawn, nothing over it yet */
{
    if (gfx_skip || pace_left_out) {
        return;
    }
    ge_flush();
    depth_look();
    if (ge_dump_on) {
        ge_sync(); /* the next list begins with the picture of the scene alone */
        ge_dump_scene();
    }
    if (picture_wanted) {
        ge_sync();
        picture_keep((const void *)VRAM(hidden()->place));
    }
}

void gfx_ready(void)
{
    ProfMark wait;

    gfx_drawn = !pace_left_out;
    if (pace_left_out) {
        return;
    }
    prof_count[COUNT_SUBMITTED]++;
    ge_flush();
    s_fits = (int)(s_vertexPos + s_late) <= VERTEX_SIZE / 2 && ge_at <= s_list + LIST_WORDS / 2 - 8192;
    pace_ready();
    tune_done();
    if (pace_goes_on && !dialog_open && !prof_hold_ge && !s_flip) {
        osd_draw();
        if (end_list(hidden()->place)) {
            s_queued = hidden();
            return;
        }
    } else {
        osd_draw();
    }
    ge_kick();
    wait = prof_begin();
    drain();
    gfx_stats.waitTime += prof_end(PROF_GE_WAIT, wait);
    dialog_draw();
    s_ready = 1;
}

void ge_show_next(void)
{
    if (s_ready) {
        s_ready = 0;
        s_next_shown = hidden();
        s_nextBlank = sceDisplayGetVcount() + 1;
        display(s_next_shown, PSP_DISPLAY_SETBUF_NEXTFRAME);
    }
}

/* ends the frame: the picture at this block is shown */
void ge_show(int block)
{
    const Picture *p = find_picture(block);

    if (s_queued && p == s_queued) {
        Picture *other = &s_pictures[p == &s_pictures[0]];
        const uint32_t seen = s_seen, places[3] = { s_first[0], s_first[1], s_third };
        int i;

        s_queued = 0;
        s_shown = p;
        for (i = 0; s_third && (places[i] == p->place || places[i] == seen); i++) {
        }
        other->place = s_third ? places[i] : other->place;
        return;
    }
    s_queued = 0;
    drain();
    if (!p || p > &s_pictures[1]) {
        gfx_note("shows another place, block", block);
        return;
    }
    if (p != s_next_shown) {
        if (p != s_shown) { /* the menus have their own loop, without gfx_ready */
            over_all();
        }
        host_blank();
    } else if ((int)(sceDisplayGetVcount() - s_nextBlank) < 0) {
        if (pace_goes_on) {
            s_flip = s_nextBlank;
            s_next_shown = 0;
            s_shown = p;
            return;
        }
        sceDisplayWaitVblankStart();
    }
    s_ready = 0;
    s_next_shown = 0;
    s_shown = p;
    display(p, PSP_DISPLAY_SETBUF_IMMEDIATE);
}

/* The frame ends without a picture. The game draws to its two places in turn; they change here, so that the one that is shown stays, and
 * the newest picture is where the game looks for the last one. */
void ge_show_nothing(void)
{
    uint32_t place = s_pictures[0].place;

    s_pictures[0].place = s_pictures[1].place;
    s_pictures[1].place = place;
    s_shown = &s_pictures[s_shown == &s_pictures[0]];
}

/* ---------------------------------------------------------------- state */

const Texture *ge_texture, *ge_text;
int ge_distant, ge_islands, ge_solid;
float ge_uv[4];
int ge_fogged, ge_alpha = 0x80, ge_alphaScale = 256, ge_alphaAdd, ge_bright;
static uint32_t s_version, s_others, s_textures, s_blends; /* gs_version, and how many of the changes were not only of the texture or ALPHA; gs_textures, gs_blends */
static int s_prim, s_passes, s_opaque;
static uint32_t s_mapOthers; /* as s_others for ge_map, 0 = the GE has something else */

/* the next ge_state sets everything */
void ge_forget_state(void) { s_version = s_mapOthers = 0; }

void ge_next_whole(void) { s_version = 0; } /* the same, but not for ge_map */

static void state_init(void)
{
    static const uint32_t start[][2] = {
        { 0x15, 0 }, { 0x16, 511 << 10 | 511 },                                     /* region */
        { G_LIGHTING, 0 }, { G_CLIP, 1 }, { G_CULL, 0 }, { 0x25, 0 }, { 0x26, 0 }, { 0x27, 0 }, { 0x28, 0 }, { G_DEPTH_TEST, 1 },
        { 0x4C, (2048 - SCREEN_W / 2) << 4 }, { 0x4D, (2048 - SCREEN_H / 2) << 4 }, { 0x50, 1 }, /* offset, smooth shading */
        { 0x53, 0 }, { 0x54, 0 }, { G_MATERIAL, 0xFFFFFF }, { 0x56, 0xFFFFFF }, { 0x57, 0 }, { G_MATERIAL_ALPHA, 0xFF },
        { G_AMBIENT, 0 }, { 0x5D, 0xFF }, { 0x5E, 0 }, { 0x5F, 0 }, { 0x60, 0 }, { 0x61, 0 }, { 0x62, 0 }, { G_LIGHT + 3, 0 },
        { 0x9E, DEPTH_PLACE }, { 0x9F, 512 }, { 0xC0, 0 }, { 0xC8, 0 }, { 0xD3, 0 }, { 0xD6, 0 }, { 0xD7, 65535 },
    };
    static const float viewport[6] = { SCREEN_W / 2, -SCREEN_H / 2, -DEPTH_TOP, 2048, 2048, 0 }, one[16] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 };
    unsigned i;

    memset(ge_now, 0xFF, sizeof ge_now);
    for (i = 0; i < sizeof start / sizeof *start; i++) {
        ge_set(start[i][0], start[i][1]);
    }
    for (i = 0; i < 6; i++) {
        ge_setf(0x42 + i, viewport[i]);
    }
    matrix(0x3A, one, 4, 3);
    ge_forget_state();
}

/* A drawing with sceGu* of another part of the port: the renderer's list is drawn, then the GE is free for lists of sceGu*. */
void ge_guest(int begin)
{
    ge_flush();
    ge_sync();
    if (!begin) {
        state_init();
    }
}

static void menu_state(uint32_t to, int kind);

/* What is drawn with sceGu* between these two becomes a part of the renderer's list. */
static void *s_over;
void gfx_over_begin(void)
{
    enum { SIZE = 0x8000 };

    ge_flush();
    s_over = ge_vertices(SIZE);
    sceKernelDcacheWritebackInvalidateRange(s_over, SIZE);
    sceGuStart(GU_CALL, s_over);
    menu_state(hidden()->place, 2);
}

void gfx_over_end(void)
{
    sceGuFinish();
    ge_put(G_BASE, (uint32_t)s_over >> 8 & 0xF0000);
    ge_put(G_CALL, (uint32_t)s_over);
    ge_now[G_BASE] = ~0u;
    s_next = 0;
    state_init();
}

/* The launcher draws its pictures with sceGu* itself, in through mode with 0xFF as alpha 1. Kinds: 0 = a new picture; 1 = over the game's
 * last one, which stays as it is in the other buffer; 2 = goes on in the picture of kind 1. */
void gfx_menu_begin(int kind)
{
    enum { SIZE = 0x10000 }; /* the list, with its vertices */
    uint32_t from = s_shown->place, to = hidden()->place;
    void *list;

    if (kind != 2) {
        ge_flush();
        drain();
    }
    ge_guest(1);
    list = ge_vertices(SIZE);
    sceKernelDcacheWritebackInvalidateRange(list, SIZE);
    sceGuStart(GU_DIRECT, list);
    if (kind == 1) {
        sceGuCopyImage(GU_PSM_8888, 0, 0, SCREEN_W, SCREEN_H, 512, (void *)VRAM(from), 0, 0, 512, (void *)VRAM(to));
        sceGuTexSync();
    }
    menu_state(to, kind);
}

static void menu_state(uint32_t to, int kind)
{
    sceGuDrawBufferList(GU_PSM_8888, (void *)to, 512);
    sceGuDepthBuffer((void *)DEPTH_PLACE, 512);
    sceGuScissor(0, 0, SCREEN_W, SCREEN_H);
    sceGuEnable(GU_SCISSOR_TEST);
    sceGuPixelMask(0);
    if (kind == 0) {
        sceGuClearColor(0);
        sceGuClear(GU_COLOR_BUFFER_BIT);
    }
    sceGuDisable(GU_DEPTH_TEST);
    sceGuDepthMask(1);
    sceGuDisable(GU_ALPHA_TEST);
    sceGuDisable(GU_STENCIL_TEST);
    sceGuDisable(GU_DITHER);
    sceGuDisable(GU_FOG);
    sceGuDisable(GU_CULL_FACE);
    sceGuDisable(GU_LIGHTING);
    sceGuDisable(GU_FRAGMENT_2X);
    sceGuTexScale(1, 1);
    sceGuTexOffset(0, 0);
    sceGuShadeModel(GU_SMOOTH);
    sceGuEnable(GU_BLEND);
    sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
}

void gfx_menu_leave(void) /* the drawing is done, but not shown yet */
{
    sceGuFinish();
    sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);
    ge_guest(0);
}

void gfx_menu_show(int kind)
{
    gfx_menu_leave();
    gfx_menu_flip(kind);
}

void gfx_menu_flip(int kind) /* after gfx_menu_leave */
{
    const Picture *p = hidden();

    host_blank();
    display(p, PSP_DISPLAY_SETBUF_IMMEDIATE);
    if (kind == 0) {
        s_shown = p;
    }
}

void gfx_menu_end(void) /* the game's picture again */
{
    host_blank();
    display(s_shown, PSP_DISPLAY_SETBUF_IMMEDIATE);
}

void gfx_over(void (*draw)(void))
{
    gfx_menu_begin(2);
    sceGuFinish();
    sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);
    draw();
    sceGeDrawSync(0);
    ge_guest(0);
}

/* The background is kept with 16 bits where the depths are: the next picture clears them. There is no place for another one with 32. */
static uint32_t s_aloneList[1024] __attribute__((aligned(64)));
static int s_alone; /* which of the two places comes next */

static void alone_copy(uint32_t from, int fromFormat, uint32_t to, int toFormat)
{
    static const ScePspIMatrix4 steps = { { -4, 0, -3, 1 }, { 2, -2, 3, -1 }, { -3, 1, -4, 0 }, { 3, -1, 2, -2 } };
    struct { int16_t u, v, x, y, z; } *v;
    int x;

    sceGuStart(GU_DIRECT, s_aloneList);
    menu_state(to, 2);
    sceGuDrawBufferList(toFormat, (void *)to, 512);
    sceGuDisable(GU_BLEND);
    if (toFormat == GU_PSM_5650) {
        sceGuSetDither(&steps);
        sceGuEnable(GU_DITHER);
    }
    sceGuEnable(GU_TEXTURE_2D);
    sceGuTexMode(fromFormat, 0, 0, 0);
    sceGuTexImage(0, 512, 512, 512, (void *)VRAM(from));
    sceGuTexFunc(GU_TFX_REPLACE, GU_TCC_RGB);
    sceGuTexFilter(GU_NEAREST, GU_NEAREST);
    sceGuTexFlush();
    v = sceGuGetMemory(SCREEN_W / 16 * 2 * sizeof *v);
    for (x = 0; x < SCREEN_W / 16; x++) { /* narrow strips suit the texture's cache */
        v[x * 2].u = v[x * 2].x = x * 16;
        v[x * 2 + 1].u = v[x * 2 + 1].x = x * 16 + 16;
        v[x * 2].v = v[x * 2].y = v[x * 2].z = v[x * 2 + 1].z = 0;
        v[x * 2 + 1].v = v[x * 2 + 1].y = SCREEN_H;
    }
    sceGuDrawArray(GU_SPRITES, GU_TEXTURE_16BIT | GU_VERTEX_16BIT | GU_TRANSFORM_2D, SCREEN_W / 16 * 2, 0, v);
    sceGuDisable(GU_DITHER);
    sceGuDisable(GU_TEXTURE_2D);
    sceGuEnable(GU_BLEND);
    sceGuFinish();
    sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);
}

static uint32_t alone_place(void) { return s_alone ? s_shown->place : hidden()->place; }

void gfx_alone_begin(void)
{
    ge_guest(1);
    drain();
    s_alone = 0;
    alone_copy(hidden()->place, GU_PSM_8888, DEPTH_PLACE, GU_PSM_5650);
}

void gfx_alone_step(void (*draw)(void))
{
    alone_copy(DEPTH_PLACE, GU_PSM_5650, alone_place(), GU_PSM_8888);
    sceGuStart(GU_DIRECT, s_aloneList);
    menu_state(alone_place(), 2);
    sceGuFinish();
    sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);
    draw();
    sceGeDrawSync(0);
    sceDisplayWaitVblankStart();
    display_place(alone_place(), PSP_DISPLAY_SETBUF_IMMEDIATE);
    s_alone ^= 1;
}

static void nothing(void) {}

void gfx_alone_end(void)
{
    while (!s_alone) { /* the next one goes to the game's hidden place, so this one is to be seen */
        gfx_alone_step(nothing);
    }
    gfx_alone_step(nothing);
    alone_copy(DEPTH_PLACE, GU_PSM_5650, hidden()->place, GU_PSM_8888);
    ge_guest(0);
}

void ge_dump_pictures(GeDumpSay *say)
{
    static const char *const names[5] = { "game 1", "game 2", "effects", "depth", "small" };
    int i;

    for (i = 0; i < 5; i++) {
        const Picture *p = &s_pictures[i];

        say("place %s: GS blocks %04x to %04x, GE %06x, format %d, GS format %02x, drawn %d%s%s\n", names[i], p->base, p->end, (unsigned)p->place, p->format, p->psm, p->drawn,
            p == s_shown ? ", shown" : "", p == s_target ? ", drawn to" : "");
    }
    for (i = 0; i < 8; i++) {
        const Side *s = &s_sides[i];

        if (s->end) {
            say("place side %d: GS blocks %04x to %04x, %d pixels in a row, GE %06x, there %d, %d x %d, alpha %d\n", i, s->base, s->end, s->width, (unsigned)s->place, s->there, s->w, s->h, s->alpha);
        }
    }
    say("place kept: GE %06x; third %06x; display %06x\n", KEPT_PLACE, (unsigned)s_third, (unsigned)s_seen);
    say("depth: GS * %g / 256 = GE, fits %g, steady %d, lost %d\n", (double)s_depthScale, (double)s_eye.fits, s_eye.steady, s_eye.lost);
    say("ge: picture %u, round %u, vertices %u of %d bytes at most, list %u of %d words, full %u; small %d\n", (unsigned)ge_frame, (unsigned)ge_round, (unsigned)ge_vertexPeak, VERTEX_SIZE,
        (unsigned)ge_listPeak, LIST_WORDS, (unsigned)ge_full, ge_small);
    say("ge: lists at %08x, vertices at %08x\n", (unsigned)s_lists, (unsigned)s_vertexMemory);
}

void ge_init(void)
{
    ge_at = s_list = s_kicked = s_lists = plan_memory("lists", LIST_WORDS * 4, PLAN_STAYS);
    s_words = LIST_WORDS;
    s_vertices = s_vertexMemory = plan_memory("vertices", VERTEX_SIZE, PLAN_AGAIN);
    s_bytes = VERTEX_SIZE;
    sceGuInit();
    state_init();
    plain_state();
    set_target(0, GU_PSM_8888);
    ge_set(G_TEXTURE, 0);
    ge_put(0xD3, 0x501); /* clear mode: color and depth */
    {
        Vertex *v = ge_vertices(2 * sizeof *v);

        memset(v, 0, 2 * sizeof *v);
        v[1].x = SCREEN_W, v[1].y = 512; /* both pictures and the depth buffer behind them */
        ge_draw(GU_SPRITES, V_FLAT, sizeof *v, 2, v, 0);
    }
    ge_put(0xD3, 0);
    ge_sync();
    sceDisplaySetMode(0, SCREEN_W, SCREEN_H);
    display(&s_pictures[0], PSP_DISPLAY_SETBUF_NEXTFRAME);
    ge_show(0);
}

/* GS blending is (A - B) * C + D with C = source alpha, the picture's alpha or a constant, 0x80 = 1. As factors of source and destination: */
static void set_blend(int on, uint64_t alpha)
{
    static struct { uint32_t made, value[3]; int bright; } known[8]; /* two or three take turns */
    int a = BITS(alpha, 0, 2), b = BITS(alpha, 2, 2), c = BITS(alpha, 4, 2), d = BITS(alpha, 6, 2), fix = BITS(alpha, 32, 8);
    int src = (a == 0) - (b == 0), dst = (a == 1) - (b == 1), op = GU_ADD, f[2], v[2], i;
    uint32_t key, *value;
    int k;

    ge_set(G_BLEND, on);
    ge_bright = 0;
    if (!on) {
        return;
    }
    if (c == 1) {
        if (s_target->format == GU_PSM_5551 || (ge_small && s_target->psm == CT32)) {
            c = 3; /* 0 or 1 in the first */
        } else {
            c = 2, fix = 0x80; /* 24 bits have no alpha: it counts as 1 */
        }
    }
    key = a | b << 2 | c << 4 | d << 6 | (c == 2 ? fix << 8 : 0) | 1u << 31;
    k = (key >> 1 ^ key >> 3) & 7;
    value = known[k].value;
    if (key != known[k].made) {
        known[k].made = key;
        if (fix > 0x80 && c == 2 && src && d != 0) {
            gfx_note("blending with a constant above 1", key);
        }
        fix = fix >= 0x80 ? 255 : fix * 2;
        for (i = 0; i < 2; i++) { /* factor = k * C + one */
            int sign = i ? dst : src, one = d == i, factor = c == 0 ? GU_SRC_ALPHA : c == 3 ? GU_DST_ALPHA : GU_FIX;

            v[i] = 0;
            f[i] = GU_FIX;
            if (sign == 0) {
                v[i] = one ? 0xFFFFFF : 0;
            } else if (sign > 0) {
                f[i] = factor;
                v[i] = fix * 0x10101;
                if (one) { /* 1 + C: the GE does not have it */
                    f[i] = GU_FIX;
                    v[i] = 0xFFFFFF;
                    gfx_note("blending with a factor above 1", key);
                }
            } else if (one) { /* 1 - C */
                f[i] = c == 2 ? GU_FIX : factor + 1; /* GU_ONE_MINUS_* */
                v[i] = (255 - fix) * 0x10101;
            } else { /* -C */
                op = i ? GU_SUBTRACT : GU_REVERSE_SUBTRACT;
                f[i] = factor;
                v[i] = fix * 0x10101;
            }
        }
        value[0] = f[0] | f[1] << 4 | op << 8, value[1] = v[0], value[2] = v[1];
        known[k].bright = c == 0 && src > 0 && dst == 0; /* source alpha above 1 only makes the source brighter */
    }
    ge_bright = known[k].bright;
    ge_set(G_BLEND_FUNC, value[0]);
    ge_set(G_BLEND_FUNC + 1, value[1]);
    ge_set(G_BLEND_FUNC + 2, value[2]);
}

static void set_scissor(uint64_t s)
{
    int x0 = BITS(s, 0, 11), x1 = BITS(s, 16, 11), y0 = BITS(s, 32, 11), y1 = BITS(s, 48, 11);

    if (ge_small == 1) {
        ge_set(G_SCISSOR, y0 << 10 | x0);
        ge_set(G_SCISSOR + 1, (y1 < s_side->h ? y1 : s_side->h - 1) << 10 | x1);
        return;
    }
    if (ge_small) {
        x0 = (int)(x0 * (512 / MOVIE_W)), x1 = (int)((x1 + 1) * (512 / MOVIE_W)) - 1;
    }
    x1 = x1 >= 511 ? SCREEN_W : (int)((x1 + 1) * SCALE_X + 0.5f);
    y1 = y1 >= 415 ? SCREEN_H : (int)((y1 + 1) * SCALE_Y + 0.5f);
    x0 = (int)(x0 * SCALE_X + 0.5f);
    y0 = (int)(y0 * SCALE_Y + 0.5f);
    x1 = x1 > x0 ? x1 - 1 : x0;
    y1 = y1 > y0 ? y1 - 1 : y0;
    ge_set(G_SCISSOR, y0 << 10 | x0);
    ge_set(G_SCISSOR + 1, y1 << 10 | x1);
}

static void smaller_textures(const Texture *t, int levels)
{
    const int bits = t->format == GU_PSM_T4 ? 4 : t->format == GU_PSM_T8 ? 8 : 16, w = 31 - __builtin_clz(t->w), h = 31 - __builtin_clz(t->h);
    const int needW = t->needW >> t->half, needH = t->needH >> t->half;
    uint32_t at = (uint32_t)t->small;
    int k;

    for (k = 1; k <= levels; k++) { /* as level_of in gfx_small.h */
        const int stride = (((needW >> k) * bits + 7) / 8 + 15) & ~15;

        ge_set(G_TEXTURE_AT + k, at);
        ge_set(G_TEXTURE_WIDTH + k, (at >> 8 & 0xF0000) | stride * 8 / bits);
        ge_set(G_TEXTURE_SIZE + k, (w > k ? w - k : 0) | (h > k ? h - k : 0) << 8);
        at += stride * (((needH >> k) + 7) & ~7);
    }
    ge_set(G_TEXTURE_LEVEL, (prof_bias & 0xFF) << 16); /* by the distance */
}

static void no_texture(void)
{
    ge_texture = 0;
    ge_alphaScale = 256, ge_alphaAdd = 0;
    ge_set(G_TEXTURE, 0);
    ge_set(G_TEXTURE_FUNC, 0);
}

/* What the GE was told for the last textures: the faces of effects lie sorted by their distance, and their textures take turns. It holds as long as
 * nothing changes in the GS's memory. */
typedef struct {
    uint64_t tex0, clamp;
    uint32_t stamp, at, width, mode, form, size, clut, func;
    const Texture *t;
    uint16_t wrap, shown;
    int16_t scale;
    uint8_t add, entries;
} KnownTexture;
#define KNOWN 32
static KnownTexture s_known[KNOWN] __attribute__((aligned(64)));

static inline KnownTexture *known_texture(uint64_t tex0, uint64_t clamp, int filter)
{
    uint32_t h = (uint32_t)tex0 ^ (uint32_t)(tex0 >> 32) * 5 ^ (uint32_t)clamp ^ filter;

    h ^= h >> 15, h ^= h >> 7;
    return &s_known[h % KNOWN];
}

static inline uint32_t texture_stamp(void)
{
    static uint32_t frame, changes;
    static uint64_t texa;

    if (frame != ge_frame || changes != mem_changes() || texa != gs[R_TEXA]) {
        frame = ge_frame, changes = mem_changes(), texa = gs[R_TEXA];
        s_stamp = ((s_stamp + 1) & 0x3FFFFFFF) | !(s_stamp + 1);
    }
    return s_stamp;
}

static inline void texels(const Texture *t)
{
    const float scale = t->half ? 0.5f : 1; /* mem_half() */

    ge_uv[0] = ge_uv[1] = scale, ge_uv[2] = -t->left * scale, ge_uv[3] = -t->top * scale;
}

static void set_texture(int ctx)
{
    const uint32_t stamp = texture_stamp();
    uint64_t tex0 = gs_tex0(ctx), clamp = gs[R_CLAMP + ctx];
    int func = BITS(tex0, 35, 2), rgba = BITS(tex0, 34, 1), wrap, filter = BITS(gs[R_TEX1 + ctx], 5, 1) | ge_distant << 1;
    KnownTexture *known = known_texture(tex0, clamp, filter);
    float at[2] = { 0, 0 };
    const Texture *t;
    uint32_t place, how;
    int levels;

    if (known->stamp == (stamp << 2 | filter) && known->tex0 == tex0 && known->clamp == clamp && !ge_text) {
        texels(known->t);
        ge_texture = known->t, ge_alphaScale = known->scale, ge_alphaAdd = known->add;
        ge_set(G_TEXTURE, 1);
        if (ge_set(G_TEXTURE_AT, known->at) | ge_set(G_TEXTURE_WIDTH, known->width) | ge_set(G_TEXTURE_MODE, known->mode)) {
            if (known->mode >> 16) {
                smaller_textures(known->t, known->mode >> 16);
            }
            ge_set(G_TEXTURE_FORMAT, known->form);
            ge_set(G_TEXTURE_SIZE, known->size);
            ge_put(G_TEXTURE_FLUSH, 0);
        }
        s_entries = known->entries;
        if (known->entries && (ge_set(G_CLUT, known->clut) | ge_set(G_CLUT + 1, known->clut >> 8 & 0xF0000))) {
            ge_set(G_CLUT_FORMAT, GU_PSM_8888 | 0xFF << 8);
            ge_put(G_CLUT_LOAD, known->entries);
        }
        ge_set(G_TEXTURE_WRAP, known->wrap);
        ge_set(G_TEXTURE_FILTER, known->shown);
        ge_set(G_TEXTURE_FUNC, known->func);
        return;
    }
    filter &= 1;
    t = BITS(tex0, 0, 14) < 0x2E00 && !ge_text ? ge_picture(tex0, at) : 0;
    ge_uv[0] = ge_uv[1] = 1, ge_uv[2] = ge_uv[3] = 0;
    if (ge_text) {
        t = ge_text;
        filter = func = 0, rgba = 1;
        ge_now[G_CLUT] = ~0u; /* its colors may have changed */
    }
    if (t && t->picture == 1) {
        ge_uv[0] = SCALE_X, ge_uv[1] = SCALE_Y, ge_uv[2] = at[0] * SCALE_X, ge_uv[3] = at[1] * SCALE_Y;
    } else if (!t) {
        t = mem_texture(tex0, clamp);
        texels(t);
    }
    ge_texture = t;
    ge_set(G_TEXTURE, 1);
    place = (uint32_t)t->data;
    levels = t->picture || ge_text || !ge_distant || prof_textures != TEXTURES_SMALLER ? 0 : t->levels;
    if (ge_set(G_TEXTURE_AT, place) | ge_set(G_TEXTURE_WIDTH, (place >> 8 & 0xF0000) | t->stride) | ge_set(G_TEXTURE_MODE, (t->picture ? 0 : 1) | levels << 16) || t->picture || ge_text) {
        if (levels) {
            smaller_textures(t, levels);
        }
        ge_set(G_TEXTURE_FORMAT, t->format);
        ge_set(G_TEXTURE_SIZE, prof_textures == TEXTURES_TINY && !t->picture && !ge_text ? 3 | 3 << 8 : (31 - __builtin_clz(t->w)) | (31 - __builtin_clz(t->h)) << 8);
        ge_put(G_TEXTURE_FLUSH, 0);
    }
    s_entries = !t->clut ? 0 : ge_text || BITS(tex0, 20, 6) == T4 || BITS(tex0, 20, 6) == T4HL || BITS(tex0, 20, 6) == T4HH ? 2 : 32;
    if (t->clut && (ge_set(G_CLUT, (uint32_t)t->clut) | ge_set(G_CLUT + 1, (uint32_t)t->clut >> 8 & 0xF0000))) {
        ge_set(G_CLUT_FORMAT, GU_PSM_8888 | 0xFF << 8);
        ge_put(G_CLUT_LOAD, s_entries);
    }
    /* A texture that is wider than the GE's largest, or a picture, does not repeat. */
    wrap = (t->picture == 1 || BITS(clamp, 0, 2) == 1 || BITS(clamp, 0, 2) == 2) | (t->picture == 1 || BITS(clamp, 2, 2) == 1 || BITS(clamp, 2, 2) == 2) << 8;
    ge_set(G_TEXTURE_WRAP, wrap);
    ge_set(G_TEXTURE_FILTER, (levels ? filter | 4 : filter) | filter << 8);
    /* the same alpha for the whole texture goes to the vertices */
    ge_alphaScale = 256, ge_alphaAdd = 0;
    if (rgba && t->alpha >= 0) {
        rgba = 0;
        if (func == 0) {
            ge_alphaScale = t->alpha * 2;
        } else if (func == 2) {
            ge_alphaAdd = t->alpha;
        } else {
            ge_alphaScale = 0, ge_alphaAdd = t->alpha;
        }
    }
    if (func >= 2) { /* color * texture + alpha: without the last term */
        gfx_note("highlight texture function, TEX0", (uint32_t)(tex0 >> 32));
    }
    how = (func == 1 ? GU_TFX_REPLACE : GU_TFX_MODULATE | 0x10000) | rgba << 8;
    ge_set(G_TEXTURE_FUNC, how);
    if (!t->picture && !ge_text && stamp == texture_stamp()) { /* the lookup has changed nothing */
        *known = (KnownTexture){ tex0, clamp, stamp << 2 | filter | ge_distant << 1, place & 0xFFFFFF, (place >> 8 & 0xF0000) | t->stride, 1 | levels << 16, ge_now[G_TEXTURE_FORMAT],
            ge_now[G_TEXTURE_SIZE], (uint32_t)t->clut, how, t, wrap, (levels ? filter | 4 : filter) | filter << 8, ge_alphaScale, ge_alphaAdd, s_entries };
    }
}

static void texture_or_not(int ctx, int prim)
{
    if (prim & 0x10) {
        ge_solid = !(prim & 0x100) && BITS(gs[R_TEST + ctx], 16, 3) != 3; /* with depths: the names at the game's beginning are drawn over everything */
        set_texture(ctx);
    } else {
        no_texture();
    }
}

static struct { int func, ref; } s_second; /* the pixels that failed the alpha test: color without depth */

static void set_test(int func, int ref)
{
    ge_set(G_ALPHA_TEST, func != GU_ALWAYS);
    if (func != GU_ALWAYS) {
        ge_set(G_ALPHA_FUNC, func | ref << 8 | 0xFF0000);
    }
}

/* the alpha bit of a 16-bit picture is the GE's stencil: test, and what is written */
static void set_stencil(uint64_t test, int write, int one)
{
    int check = BITS(test, 14, 1), want = BITS(test, 15, 1);

    if (s_target->format != GU_PSM_5551 || (!check && !write)) {
        ge_set(G_STENCIL_TEST, 0);
        ge_set(G_MASK_ALPHA, 0xFF);
        return;
    }
    ge_set(G_STENCIL_TEST, 1);
    ge_set(G_STENCIL_FUNC, (check ? GU_EQUAL : GU_ALWAYS) | (check ? want : one) * 0xFF << 8 | 0xFF0000);
    ge_set(G_STENCIL_OP, (!write ? GU_KEEP : check ? (one == want ? GU_KEEP : GU_INVERT) : GU_REPLACE) << 16);
    ge_set(G_MASK_ALPHA, write ? 0 : 0xFF);
}

static void set_dither(void)
{
    int on = BITS(gs[R_DTHE], 0, 1) && s_target->format != GU_PSM_8888, y;

    ge_set(G_DITHER, on);
    if (on) {
        uint64_t m = gs[R_DIMX];

        for (y = 0; y < 4; y++, m >>= 16) { /* values of 3 bits with a sign -> 4 bits */
            uint32_t v = m & 0x7777;

            ge_set(G_DITHER_MATRIX + y, v | (v & 0x4444) << 1);
        }
    }
}

/* ge_alpha: the source alpha where it is written */
int ge_state(int ctx, int prim)
{
    static const uint8_t alphaFunc[8] = { GU_NEVER, GU_ALWAYS, GU_LESS, GU_LEQUAL, GU_EQUAL, GU_GEQUAL, GU_GREATER, GU_NOTEQUAL };
    static const uint8_t opposite[8] = { 1, 0, 5, 6, 7, 2, 3, 4 };
    static const uint8_t depthFunc[4] = { GU_NEVER, GU_ALWAYS, GU_GEQUAL, GU_GREATER };
    uint64_t test, frame;
    uint32_t mask;
    int noDepth, func = GU_ALWAYS, ref = 0, atst, fail, psm, block, opaque;
    Side *side = 0;
    Picture *to;

    prim = (prim & 0x3F0) | ctx | ge_distant << 12;
    if (s_version == gs_version && prim == s_prim && s_passes != 2 && s_opaque == (ge_alpha >= 0x80)) {
        return s_passes;
    }
    if (ge_dump_on) {
        ge_dump_state(ge_at, 0, ctx, prim);
    }
    if (s_version && s_others == gs_version - gs_textures - gs_blends && !((prim ^ s_prim) & ~0x10) && s_passes == 1 && s_opaque == (ge_alpha >= 0x80) && s_target <= &s_pictures[1]) {
        if (s_blends != gs_blends) {
            set_blend(prim >> 6 & 1, gs[R_ALPHA + ctx]);
        }
        if (!(prim & 0x10)) {
            no_texture();
        } else if (s_textures != gs_textures || !(s_prim & 0x10)) {
            set_texture(ctx);
        }
        s_version = gs_version, s_prim = prim, s_textures = gs_textures, s_blends = gs_blends;
        return 1;
    }
    s_mapOthers = 0;
    test = gs[R_TEST + ctx], frame = gs[R_FRAME + ctx];
    mask = frame >> 32;
    noDepth = BITS(gs[R_ZBUF + ctx], 32, 1), atst = BITS(test, 1, 3), fail = BITS(test, 12, 2), psm = BITS(frame, 24, 6);
    block = BITS(frame, 0, 9) * 32;
    s_prim = prim;
    s_passes = 1;
    s_opaque = opaque = ge_alpha >= 0x80;
    if (s_waits && (s_waits->base != block || !is_side(frame))) {
        side_out(s_waits);
    }
    to = find_picture(block);
    if (!to || to->base != block || BITS(frame, 16, 6) != 8 || is_strip(frame)) {
        side = side_target(frame, gs[R_SCISSOR + ctx]);
    }
    if (side || (to && to < &s_pictures[2] && (frame & 0x3E3F0000) == (uint32_t)MOVIE_W / 64 << 16)) {
        s_pictures[4].place = side ? side->place : to->place, s_pictures[4].psm = psm;
        to = &s_pictures[4];
        ge_small = side ? 1 : 2;
        gfx_depth_unit = !BITS(test, 16, 1) || noDepth ? 0 : side ? SIDE_DEPTH : s_depthScale / 256;
    } else if (!to || to->base != block || BITS(frame, 16, 6) != 8) {
        gfx_note("drawing to another place, FRAME", (uint32_t)frame);
        goto nothing;
    } else {
        not_small();
    }
    s_side = side;
    if (to == &s_pictures[2] && s_sidesThere) {
        sides_change(0x1A00, 0x20FF);
    }
    if (to > &s_pictures[1] && !ge_small) {
        int format = is16(psm) ? GU_PSM_5551 : GU_PSM_5650;

        if (to == &s_pictures[2] && !is16(psm)) {
            gfx_note("drawing to the effects' picture, FRAME", (uint32_t)frame);
            goto nothing;
        }
        to->format = format;
        to->psm = psm;
        to->drawn = 1;
    }
    s_target = to;
    if (to == &s_pictures[3]) { /* it has no other depth buffer */
        s_eye.lost = 1;
        noDepth = 1;
        test = (test & ~(3ULL << 17)) | 1 << 17;
    }
    if (BITS(test, 0, 1) && atst != 1) {
        int a = BITS(test, 4, 8);

        ref = a >= 0x80 ? 255 : a * 2;
        if (a > 0x80 && (atst == 5 || atst == 6)) {
            atst = 0; /* no pixel is above 1.0 here */
        }
        if (atst == 0) { /* all fail */
            if (fail == 0) {
                goto nothing;
            }
            if (fail == 2) {
                mask = -1;
            } else {
                noDepth = 1;
            }
        } else {
            func = alphaFunc[atst];
            if (fail == 1 || fail == 3) {
                if (noDepth) {
                    func = GU_ALWAYS;
                } else {
                    s_passes = 2;
                    s_second.func = alphaFunc[opposite[atst]];
                    s_second.ref = ref;
                }
            } else if (fail == 2) {
                gfx_note("alpha test that keeps the depth, TEST", (uint32_t)test);
            }
        }
    }
    if ((mask & 0xFFFFFF) == 0xFFFFFF && noDepth) {
        goto nothing;
    }
    target_at(to->place, side ? side->width : 512, to->format);
    set_scissor(gs[R_SCISSOR + ctx]);
    set_test(func, ref);
    ge_set(G_DEPTH_FUNC, depthFunc[BITS(test, 16, 1) ? BITS(test, 17, 2) : 1]);
    if (s_eye.lost && !noDepth && !(prim & 0x10) && to <= &s_pictures[1] && BITS(test, 16, 3) == 3 && BITS(gs[R_SCISSOR + ctx], 16, 11) >= 511 && BITS(gs[R_SCISSOR + ctx], 48, 11) >= 415) {
        s_eye.lost = 0; /* a new picture begins with new depths. Rooms with water draw it where the depths are after each scene: no look was taken there, and near faces all had the nearest depth */
    }
    ge_set(G_DEPTH_MASK, noDepth);
    ge_set(G_MASK, mask);
    set_stencil(test, !(mask >> 31), opaque || BITS(gs[R_FBA + ctx], 0, 1));
    set_dither();
    set_blend(prim >> 6 & 1, gs[R_ALPHA + ctx]);
    texture_or_not(ctx, prim);
    ge_fogged = prim >> 5 & 1;
    if (!ge_fogged) {
        ge_set(G_FOG, 0);
    }
    ge_alphaPasses = 0;
    if (ge_small) { /* the whole way each time */
        if (side) {
            side_alpha(psm == CT32 && !(mask >> 31));
        }
        if (!(gs[R_TEX1 + ctx] >> 5 & 1)) { /* the GS reads at whole texels, the GE may land a bit before them */
            ge_uv[2] += 0.25f, ge_uv[3] += 0.25f;
        }
        s_version = 0;
        return s_passes;
    }
    s_version = gs_version, s_others = gs_version - gs_textures - gs_blends, s_textures = gs_textures, s_blends = gs_blends;
    return s_passes;
nothing:
    s_version = gs_version;
    return s_passes = 0;
}

void ge_remember(GeMade *m, const void *of)
{
    static const uint8_t commands[21] = { G_TEXTURE_AT, G_TEXTURE_WIDTH, G_TEXTURE_MODE, G_TEXTURE_FORMAT, G_TEXTURE_SIZE, G_CLUT, G_CLUT + 1, G_CLUT_FORMAT,
        G_TEXTURE_WRAP, G_TEXTURE_FILTER, G_TEXTURE_SCALE, G_TEXTURE_SCALE + 1, G_TEXTURE_OFFSET, G_TEXTURE_OFFSET + 1,
        G_TEXTURE, G_TEXTURE_FUNC, G_FOG, G_BLEND, G_BLEND_FUNC, G_BLEND_FUNC + 1, G_BLEND_FUNC + 2 };
    uint32_t *to = m->command;
    int i;

    m->of = of, m->stamp = 0;
    if (!s_version || s_version != gs_version || s_passes != 1 || s_target > &s_pictures[1] || ge_text || ge_distant) {
        return;
    }
    m->textures = m->colors = 0;
    for (i = ge_texture ? 0 : 14; i < 21; i++) {
        if (i == 5) {
            m->textures = m->colors = 5;
            i = s_entries ? 5 : 8;
        }
        if (ge_now[commands[i]] != ~0u) {
            *to++ = (uint32_t)commands[i] << 24 | (ge_now[commands[i]] & 0xFFFFFF);
        }
        if (i == 7) {
            m->colors = 8;
        }
    }
    m->count = to - m->command;
    m->t = ge_texture, m->scale = ge_alphaScale, m->add = ge_alphaAdd, m->bright = ge_bright, m->fogged = ge_fogged, m->load = s_entries, m->prim = s_prim;
    memcpy(m->uv, ge_uv, 16);
    m->others = s_others, m->stamp = texture_stamp();
}

/* 0 = it does not hold any more */
int ge_again(const GeMade *m, const void *of)
{
    const uint32_t *w = m->command, *const textures = w + m->textures, *const colors = w + m->colors, *const end = w + m->count;
    int changed = 0;

    if (ge_dump_on) {
        ge_dump_state(ge_at, 1, m->prim & 1, m->prim);
    }
    if (m->of != of || m->stamp != texture_stamp() || !s_version || s_others != gs_version - gs_textures - gs_blends || m->others != s_others || s_passes != 1
        || ((s_prim ^ m->prim) & (1 | 1 << 12))) {
        return 0;
    }
    for (; w < textures; w++) {
        changed |= ge_set(*w >> 24, *w);
    }
    if (changed || (m->t && m->t->picture)) {
        ge_put(G_TEXTURE_FLUSH, 0);
    }
    for (changed = 0; w < colors; w++) {
        changed |= ge_set(*w >> 24, *w);
    }
    if (changed) {
        ge_put(G_CLUT_LOAD, m->load);
    }
    for (; w < end; w++) {
        ge_set(*w >> 24, *w);
    }
    ge_texture = m->t, ge_alphaScale = m->scale, ge_alphaAdd = m->add, ge_bright = m->bright, ge_fogged = m->fogged;
    memcpy(ge_uv, m->uv, 16);
    s_version = gs_version, s_prim = m->prim, s_textures = gs_textures, s_blends = gs_blends, s_opaque = ge_alpha >= 0x80;
    return 1;
}

/* The same for the map's lists (gfx_vu1.c), whose drawings differ in the texture and in PRIM only: the second context. Returns 0 =
 * nothing to draw, 1 = as long as ge_map_stays() the commands for the texture and the blending can be sent again, 2 = only with ge_state */
int ge_map(int prim)
{
    if (ge_dump_on) {
        ge_dump_state(ge_at, 2, 1, prim);
    }
    ge_distant = 1;
    if (ge_map_stays()) {
        set_blend(prim >> 6 & 1, gs[R_ALPHA + 1]);
        texture_or_not(1, prim);
    } else {
        ge_forget_state();
        ge_alpha = 0x80;
        ge_state(1, prim);
        s_mapOthers = s_passes == 1 && s_target <= &s_pictures[1] ? gs_version - gs_textures : 0;
        s_version = 0;
    }
    ge_distant = 0;
    return s_passes == 0 ? 0 : s_mapOthers && !(ge_texture && ge_texture->picture) ? 1 : 2;
}

int ge_map_stays(void) { return s_mapOthers == gs_version - gs_textures; }

/* after commands that did not go through ge_draw */
void ge_drawn(void)
{
    s_next = 0;
    if (ge_at - s_kicked > 512) {
        ge_kick();
    }
}

void ge_second_pass(void)
{
    set_test(s_second.func, s_second.ref);
    ge_set(G_DEPTH_MASK, 1);
}

/* GS pixel n lies around the coordinate n, the GE's around n + 0.5 */
static int s_flat; /* the projection is that of ge_flat, 2 and 3 = of ge_small_space */
static void flat(int kind, float x, float y)
{
    const float m[16] = { 2 * x / SCREEN_W, 0, 0, 0, 0, -2 * y / SCREEN_H, 0, 0, 0, 0, -1 / DEPTH_TOP, 0, -1, 1, 0, 1 };

    if (s_flat != kind || ge_now[G_PROJECTION] != 0) {
        s_flat = kind;
        ge_now[G_PROJECTION] = 0;
        ge_setf(G_DEPTH_SIZE, -DEPTH_TOP);
        matrix(G_PROJECTION, m, 4, 4);
    }
}

void ge_flat(void) { flat(1, 1, 1); }

/* vertices as V_FLAT has them, for a small picture: V_SPACE */
void ge_small_space(void)
{
    ge_view(0, 0);
    if (ge_small == 1) {
        flat(2, 1 / SCALE_X, 1 / SCALE_Y);
    } else {
        flat(3, 512 / MOVIE_W, 1);
    }
    ge_set(G_FOG, 0);
    if (ge_texture) {
        ge_setf(G_TEXTURE_SCALE, 1.0f / ge_texture->w), ge_setf(G_TEXTURE_SCALE + 1, 1.0f / ge_texture->h);
        ge_setf(G_TEXTURE_OFFSET, 0), ge_setf(G_TEXTURE_OFFSET + 1, 0);
    }
}

/* The map's large triangles are cut where the depth ends. Of all others only the corners get the highest depth: they are small, and smoke that is nearer than
 * anything with a depth stays whole. */
void ge_projection(int map, float zScale, float zOffset)
{
    static float now[2], nowScale;
    const float unit = -(map ? gfx_depth_unit : 1 / 256.0f) / DEPTH_TOP;

    ge_setf(G_DEPTH_SIZE, map ? -DEPTH_TOP : -DEPTH_TOP * s_depthScale);
    if (ge_now[G_PROJECTION] == 0 && !s_flat && now[0] == zScale && now[1] == zOffset && nowScale == unit) {
        return;
    }
    float m[16] = { 0 }; /* columns: x, y, z, w of the result */

    s_flat = 0;
    now[0] = zScale, now[1] = zOffset, nowScale = unit;
    ge_now[G_PROJECTION] = 0;
    m[0] = SCALE_X * 2 / SCREEN_W;
    m[5] = -SCALE_Y * 2 / SCREEN_H;
    m[8] = -1 + SCALE_X / SCREEN_W;
    m[9] = 1 - SCALE_Y / SCREEN_H;
    m[10] = zScale * unit;
    m[11] = 1;
    m[14] = zOffset * unit;
    matrix(G_PROJECTION, m, 4, 4);
}
