/* port: on a PSP-1000 the file with a map's objects is unpacked in small pieces, and each packet gets its short form (gfx_map_pack) before the next one comes. So a
 * map never needs more memory than it has in the end: some are 5 MB as they are on the disc. What is made is the same file with shorter packets;
 * port_map_read then goes on as with any other. Of a file with textures each one goes to the GS memory at once: it needs 300 KB instead of up to 1.7 MB.
 * 35 maps have a moving texture, 30 or 32 pictures of 128 x 128: they stay with half the width and height, 150 KB instead of 540.
 * Some places are painted: up to 5 MB of pictures of 512 x 448, in layers, for the scenes of the place. Of more than 1.5 MB the still ones do not stay. They
 * come when they are drawn, those of one scene at a time in the same memory (some go to the GS memory once for a scene): the file is unpacked again from there
 * on, for which 4 KB are kept of each. The moving ones stay with half the width and height.
 * 82 maps have textures of several pictures (water, lights): up to 1.3 MB, and two maps 5 MB. Of each texture one picture is in the memory, all of them are in the
 * swap file, if there is one. */
#include "common.h"
#include "ffx/yi_map.h"
#include "ffx/yi_snd_req.h"
#include "ffx/types_core.h"
#include "ffx/types_task.h"
#include "gfx_map.h"

enum { FRAME = 128 * 128 + 16, HALF_FRAME = 64 * 64 + 32 /* no other has that size */, WORK_FRAMES = 4 /* room for a whole one behind them */ };
enum { INPUT = 32 * 1024, WINDOW = 4096, LEAST = 0x100000, TEXTURES_LEAST = 0x40000, PICTURE = 100 * 1024 };

void *yiMalloc64(s32 size);
void yiFree(void *p);
int yiArc_readmem(void *s, YiArcHeader *arc);
int yiRealloc(s32 block, s32 size);
s32 Sg_MemGetMaxFree(s32 mode);
s32 port_store_fast_drop(void); /* port_store.c */
int Sg_MemGetSize(u8 *payload);
s32 port_close_gaps(void); /* port_heap.c */
extern int port_heap_loading;
s32 Cache_OverFlow(void);
int disc_read(u32 sector, int count, void *buf);
extern int gfx_map_short; /* gfx.h: 2 = its vertices get an index: an eighth less memory, a little more work for the GE */
void host_fatal(const char *format, ...);
void host_log(const char *format, ...);
int host_small(void);
SysVt *GetCD(void);

typedef struct {
    u8 *in, *window;
    u32 sector, at, out; /* of the input; the bytes that came out */
    int kind, count, distance, bits; /* of the code that is going on: 'l' as they are, 'r' the same byte, 'c' from before */
    int input; /* the size of in */
} Unpack;

typedef struct { /* where a picture begins in the packed file */
    u32 mark;
    int scene, number, place, before; /* place: of the picture, 0 = it goes to the GS at once; before: the one before it, until all have their place. From here on */
    Unpack u;
    u8 window[WINDOW];
} Kept;

#define KEPT 0x5450454B
#define KEPT_STRIDE (16 + (((int)sizeof(Kept) + 15) & ~15))
#define PAINTED 0x180000
extern int gfx_upload_now; /* gfx.h */
void rcbgTrxSendFrame(RcbgTrx *img);

#define FIGURES (1200 << 10) /* that much should be free behind a map. If it is not, the map's vertices get an index */
static u32 s_sector, s_textures;
static int s_size, s_textureSize;
int port_map_streamed; /* the packets have their short form already */

static u8 next(Unpack *u)
{
    if (u->at == (u32)u->input) {
        if (disc_read(u->sector, u->input / 2048, u->in)) {
            host_fatal("The map cannot be read.");
        }
        u->sector += u->input / 2048;
        u->at = 0;
    }
    return u->in[u->at++];
}

/* the next bytes of the file; the codes are those of sa_lz_c.h */
static void take(Unpack *u, u8 *to, int bytes)
{
    while (bytes > 0) {
        int n;

        if (u->count == 0) {
            const int code = next(u);

            if (code & 0x80) {
                u->kind = 'c';
                u->count = ((code & 0x7F) >> u->bits) + 3;
                u->distance = (code & ((1 << u->bits) - 1)) << 8;
                u->distance = (u->distance | next(u)) + 1;
            } else if (code >= 0x7E) {
                u->kind = 'r';
                u->count = next(u);
                u->count += code == 0x7E ? 4 : next(u) << 8;
                u->distance = next(u); /* the byte */
            } else if (code) {
                u->kind = 'l';
                u->count = code;
            } else {
                host_fatal("The map's file ends too early.");
            }
        }
        n = u->count < bytes ? u->count : bytes;
        u->count -= n;
        bytes -= n;
        for (; n > 0; n--) {
            const u8 b = u->kind == 'l' ? next(u) : u->kind == 'r' ? u->distance : u->window[(u->out - u->distance) % WINDOW];

            u->window[u->out++ % WINDOW] = b;
            *to++ = b;
        }
    }
}

/* work: for INPUT + WINDOW bytes */
static void begin(Unpack *u, u8 *work, u32 sector)
{
    int i;

    u->in = work, u->window = work + INPUT;
    u->sector = sector, u->at = u->input = INPUT;
    memset(u->window, 0, WINDOW);
    u->bits = next(u) == 1 ? 3 : 4;
    for (i = 0; i < 4; i++) { /* the size */
        next(u);
    }
}

typedef struct { int scene; u32 here; } Shared; /* at the start of the scenes' memory: whose pictures are there, and which */

static void keep(Kept *k, const Unpack *u)
{
    k->place = k->before = 0;
    k->mark = KEPT;
    k->u = *u;
    memcpy(k->window, u->window, WINDOW);
}

/* on from there; work: for input + WINDOW bytes */
static void resume(Unpack *u, const Kept *k, u8 *work, int input)
{
    *u = k->u;
    u->in = work, u->window = work + input;
    memcpy(u->window, k->window, WINDOW);
    u->sector += u->at / 2048 - u->input / 2048;
    u->at %= 2048;
    u->input = input;
    if (disc_read(u->sector, input / 2048, u->in)) {
        host_fatal("The map cannot be read.");
    }
    u->sector += input / 2048;
}

static int half_stride(int w, int h) { return ((w / 2 * (h / 2) + 15) & ~15) + 32; /* no other has that size */ }

static void size_of(const RcbgTrx *img, int *w, int *h)
{
    *w = (u32)img->trxreg, *h = (u32)(img->trxreg >> 32);
    if (img->stride == HALF_FRAME && half_stride(*w, *h) != HALF_FRAME) { /* the moving texture gets its size later */
        *w = *h = 128;
    }
}

static int halved(const RcbgTrx *img)
{
    int w, h;

    size_of(img, &w, &h);
    return w > 0 && w <= 1024 && h > 0 && h <= 1024 && img->stride == half_stride(w, h);
}

/* of four points the one whose color is next to their middle */
static inline int middle(const u8 (*colors)[4], int a, int b, int c, int d)
{
    const u8 *p[4] = { colors[a], colors[b], colors[c], colors[d] };
    int i, k, best = 0x7FFFFFFF, is = 0, sum[4];

    if (a == b && c == d && a == c) {
        return a;
    }
    for (k = 0; k < 4; k++) {
        sum[k] = p[0][k] + p[1][k] + p[2][k] + p[3][k];
    }
    for (i = 0; i < 4; i++) {
        int far = 0;

        for (k = 0; k < 4; k++) {
            const int x = p[i][k] * 4 - sum[k];

            far += x * x;
        }
        if (far < best) {
            best = far, is = i;
        }
    }
    return is == 0 ? a : is == 1 ? b : is == 2 ? c : d;
}

static void half_picture(u8 *frame, int w, int h, const u8 (*colors)[4])
{
    const u8 *from = frame + 16;
    u8 *to = frame + 16;
    int x, y;

    for (y = 0; y < h / 2; y++, from += w) {
        for (x = 0; x < w / 2; x++, from += 2) {
            *to++ = middle(colors, from[0], from[1], from[w], from[w + 1]);
        }
    }
}

/* A picture of the moving texture, where it is, to half its width and height. There are only two such textures: one has its colors in a row from number to number,
 * of the other a number in between may be another color. */
static void half_frame(u8 *frame, int even)
{
    const u8 *from = frame + 16;
    u8 *to = frame + 16;
    int x, y;

    for (y = 0; y < 64; y++, from += 128) {
        for (x = 0; x < 64; x++, from += 2) {
            const int a = from[0], b = from[1], c = from[128], d = from[129];

            if (even) {
                *to++ = (a + b + c + d + 2) >> 2;
            } else { /* the second lowest */
                const int ab = a < b ? a : b, AB = a < b ? b : a, cd = c < d ? c : d, CD = c < d ? d : c;
                const int low = ab > cd ? ab : cd, high = AB < CD ? AB : CD;

                *to++ = low < high ? low : high;
            }
        }
    }
}

static int is_kept(const RcbgTrx *img) { return img->stride == KEPT_STRIDE && img->frameCount == 1 && ((Kept *)(img->buf + 16))->mark == KEPT; }

int port_frame_quadwords(const RcbgTrx *img)
{
    int w, h;

    size_of(img, &w, &h);
    return (halved(img) || is_kept(img) ? w * h + 16 : img->stride) / 16;
}

/* a still picture of this scene */
static void *kept_picture(const RcbgTrx *img)
{
    const Kept *k = (const Kept *)(img->buf + 16);
    u8 *const to = (u8 *)k + k->place, *work;
    Shared *const s = (Shared *)((u8 *)k + k->before);
    Unpack u;
    int w, h;

    if (s->scene != k->scene) {
        s->scene = k->scene, s->here = 0;
    }
    if (!(s->here >> k->number & 1)) {
        size_of(img, &w, &h);
        work = yiMalloc64(8192 + WINDOW);
        resume(&u, k, work, 8192);
        take(&u, to, 16 + w * h);
        yiFree(work);
        ((u64 *)to)[0] = w * h / 16 | 0x8000 | (u64)0x8000 << 44;
        ((u64 *)to)[1] = 0;
        s->here |= 1u << k->number;
    }
    return to;
}

/* a still picture that is not in the memory: to the GS, 64 lines at a time */
int port_send_kept(RcbgTrx *img)
{
    const Kept *k = (const Kept *)(img->buf + 16);
    const int w = (u32)img->trxreg, h = (u32)(img->trxreg >> 32), input = 8192;
    RcbgTrx part = *img;
    Unpack u;
    u8 *work, *lines;
    int y;

    if (!is_kept(img) || k->place != 0) {
        return 0;
    }
    work = yiMalloc64(input + WINDOW + 16 + w * 64);
    lines = work + input + WINDOW;
    resume(&u, k, work, input);
    take(&u, lines, 16);
    for (y = 0; y < h; y += 64) {
        const int n = h - y < 64 ? h - y : 64;

        take(&u, lines + 16, w * n);
        ((u64 *)lines)[0] = (w * n + 15) / 16 | 0x8000 | (u64)0x8000 << 44;
        ((u64 *)lines)[1] = 0;
        part.buf = lines;
        part.stride = 16 + ((w * n + 15) & ~15);
        part.trxpos = img->trxpos + ((u64)y << 48);
        part.trxreg = (u32)w | (u64)n << 32;
        part.pendingFrame = 0;
        gfx_upload_now = 1;
        rcbgTrxSendFrame(&part);
        gfx_upload_now = 0;
    }
    yiFree(work);
    return 1;
}

void port_frames_loaded(RcbgTrx *o) { o->frameCount -= halved(o) ? WORK_FRAMES : 0; }

/* picture n as the GS gets it */
void *port_frame(RcbgTrx *img, int n)
{
    u8 *const work = img->buf + img->stride * img->frameCount, *to = work + 16;
    const u8 *from = img->buf + img->stride * n + 16;
    int x, y, w, h;

    if (is_kept(img)) {
        return kept_picture(img);
    }
    if (!halved(img)) {
        return img->buf + img->stride * n;
    }
    size_of(img, &w, &h);
    ((u64 *)work)[0] = w * h / 16 | 0x8000 | (u64)0x8000 << 44;
    ((u64 *)work)[1] = 0;
    for (y = 0; y < h / 2; y++, to += w * 2) {
        for (x = 0; x < w / 2; x++) {
            ((u16 *)to)[x] = *from++ * 0x101;
        }
        memcpy(to + w, to, w);
    }
    return work;
}

#define TAKE(bytes) do { if ((bytes) > end - to) host_fatal("This place needs more memory than is left: %d KB more.", (int)((bytes) - (end - to) + 1023) >> 10); \
                         take(u, to, bytes); to += bytes; } while (0)

/* to nowhere, over what is free at `to` */
static void skip(Unpack *u, u8 *to, int bytes)
{
    for (; bytes > 0; bytes -= 1024) {
        take(u, to, bytes < 1024 ? bytes : 1024);
    }
}

/* the pictures of a layer, behind their header (RcbgTrx from bitbltbuf on: trxreg, the number and the size of each) */
static Kept *s_last; /* of the pictures that share their memory */
static int s_scene, s_pictures, s_used, s_most;

/* still: 1 = in the GS memory, 2 = sent in each frame, in the scenes' memory */
static u8 *layer_pictures(Unpack *u, u8 *to, u8 *const end, u8 *header, int still)
{
    const int w = *(int *)(header + 16), h = *(int *)(header + 20), count = *(int *)(header + 24), stride = *(int *)(header + 28);
    int i;

    if (stride == w * h + 16 && w * h >= 0x4000) {
        if (still && count == 1 && (still == 1 || (s_pictures < 32 && w * h % 16 == 0))) {
            Kept *const k = (Kept *)(to + 16);

            if (end - to < KEPT_STRIDE + 1024) {
                host_fatal("This place needs more memory than is left.");
            }
            memset(to, 0, 16);
            keep(k, u);
            if (still == 2) {
                k->scene = s_scene, k->number = s_pictures++, k->place = s_used;
                k->before = s_last ? (u8 *)s_last - (u8 *)k : 0;
                s_last = k;
                s_used += (stride + 63) & ~63;
                s_most = s_used > s_most ? s_used : s_most;
            }
            *(int *)(header + 28) = KEPT_STRIDE;
            to += KEPT_STRIDE;
            skip(u, to, stride);
            return to;
        }
        if (count > 1 && !(w & 1) && !(h & 1) && w * h % 16 == 0) { /* their colors come behind them, and are needed first */
            Kept *const k = (Kept *)(((uptr)end - sizeof(Kept)) & ~(uptr)63);
            u8 (*const colors)[4] = (u8 (*)[4])((u8 *)k - 1024);
            const int half = half_stride(w, h);

            if ((u8 *)colors - to < (count + WORK_FRAMES) * half + stride) {
                host_fatal("This place needs more memory than is left: %d KB more.", (int)((count + WORK_FRAMES) * half + stride - ((u8 *)colors - to) + 1023) >> 10);
            }
            keep(k, u);
            skip(u, to, count * stride + 16 + 32 + 16);
            take(u, (u8 *)colors, 1024);
            for (i = 0; i < 256; i++) { /* rows of 16 in the order of the GS: 8 to 15 and 16 to 23 are exchanged */
                if ((i & 0x18) == 8) {
                    const u32 was = *(u32 *)colors[i];

                    *(u32 *)colors[i] = *(u32 *)colors[i + 8];
                    *(u32 *)colors[i + 8] = was;
                }
            }
            resume(u, k, u->in, INPUT);
            for (i = 0; i < count; i++) {
                take(u, to, stride);
                half_picture(to, w, h, (const u8 (*)[4])colors);
                to += half;
            }
            to += WORK_FRAMES * half;
            *(int *)(header + 24) = count + WORK_FRAMES;
            *(int *)(header + 28) = half;
            return to;
        }
    }
    for (i = 0; i < count; i++) {
        TAKE(stride);
    }
    return to;
}

/* the first section, as rcbgLoadBin reads it */
static u8 *painted(Unpack *u, u8 *to, u8 *const end, int bytes)
{
    const u32 stop = u->out + bytes;
    int left, scenes = 1;

    s_last = 0, s_scene = s_most = 0;
    TAKE(16);
    while (u->out < stop) {
        u32 *const chunk = (u32 *)to;
        u32 next;
        u8 *scene;
        int i;

        TAKE(16);
        next = u->out + chunk[1] * 16;
        if (chunk[0] == 0x44454E59) { /* YNED, the last one */
            left = stop - u->out;
            TAKE(left);
            break;
        }
        scene = to;
        if (chunk[0] == 0x52504E59) { /* YNPR */
            TAKE(16);
            scenes = *(int *)scene;
        }
        if (chunk[0] == 0x43534E59) { /* YNSC */
            TAKE(16);
            s_scene++, s_pictures = s_used = 0;
            for (i = *(int *)scene; i > 0; i--) { /* as rcbgLayerLoad */
                u8 *const layer = to, *header;
                int n;

                TAKE(0xA0);
                n = *(int *)(layer + 0x90);
                if (n > 0) {
                    TAKE(((n * 4 + 15) & ~15));
                    header = to;
                    TAKE(32);
                    to = layer_pictures(u, to, end, header, n >= 2 ? 0 : *(u32 *)layer & 0x10 ? 1 : scenes > 1 ? 2 : 0);
                }
                TAKE(16);
                header = to;
                TAKE(32);
                to = layer_pictures(u, to, end, header, 0);
            }
        }
        if (next > stop || u->out > next) {
            host_fatal("This map's pictures are not as expected.");
        }
        left = next - u->out;
        TAKE(left);
        chunk[1] = (to - scene) / 16;
    }
    if (s_last) { /* behind the last one is the memory that they share */
        Kept *k = s_last;
        u8 *shared;

        for (; (uptr)to & 63; to += 16) {
            memset(to, 0, 16);
        }
        shared = to;
        if (end - to < 64 + s_most) {
            host_fatal("This place needs more memory than is left: %d KB more.", (int)(64 + s_most - (end - to) + 1023) >> 10);
        }
        ((Shared *)shared)->scene = 0;
        for (;;) {
            const int before = k->before;

            k->place += shared + 64 - (u8 *)k;
            k->before = shared - (u8 *)k;
            if (before == 0) {
                break;
            }
            k = (Kept *)((u8 *)k + before);
        }
        to += 64 + s_most;
    }
    return to;
}
#undef TAKE

/* ---- the textures of several pictures (chunks of kind 6, YiTexSwapGroup): a group's first one is the place for the picture that is shown */
void *memmove(void *to, const void *from, int bytes);
int swap_on(void); /* src/swap.h */
int swap_piece(int place, int at, void *memory, int size, int write);
enum { SWAP_MAP = 3, GROUPS = 16, FRAMES = 64, MUCH = 1500 << 10 }; /* MUCH: smaller maps leave enough memory */
static s32 s_at[GROUPS][FRAMES]; /* where a picture is in the file, + 1; 0 = it is in the memory */
static struct { u16 quadwords; u8 count, now; } s_group[GROUPS];
static s32 s_swapped;
/* The memory stick takes milliseconds for each of them, in the middle of a picture. So they get what the game leaves free (port_store.c), and stay there. */
typedef struct Kept_ { struct Kept_ *next; s32 at, *place; s32 read; } KeptFrame; /* before the picture. Its place in s_at, which has the address of this then; what was there; it has the data */
static KeptFrame *s_kept;
#define KEPT_FRAME(at) ((u32)(at) >= 0x08000000 ? (KeptFrame *)(at) : 0)

/* the bytes that a picture needs which has no memory yet, 0 = there is none; memory: for that one, or 0 */
int port_map_frame_keep(void *memory)
{
    KeptFrame *const k = memory;
    int g, n;

    for (g = 0; g < GROUPS; g++) {
        for (n = 0; n < s_group[g].count; n++) {
            if (s_at[g][n] != 0 && !KEPT_FRAME(s_at[g][n])) {
                if (k) {
                    *k = (KeptFrame){ s_kept, s_at[g][n], &s_at[g][n], 0 };
                    s_at[g][n] = (s32)k;
                    s_kept = k;
                }
                return s_group[g].quadwords * 16 + sizeof *k;
            }
        }
    }
    return 0;
}

int port_map_frame_has(const void *data)
{
    const KeptFrame *k;

    for (k = s_kept; k && ((const u8 *)data < (const u8 *)k || (const u8 *)data >= (const u8 *)k + Sg_MemGetSize((void *)k)); k = k->next) {}
    return k != 0;
}

/* takes the memory of one of them back, 0 = none has any */
void *port_map_frame_gone(void)
{
    KeptFrame *const k = s_kept;

    if (k) {
        *k->place = k->at;
        s_kept = k->next;
    }
    return k;
}

static void frame_read(int at, void *memory, int bytes)
{
    if (swap_piece(SWAP_MAP, at, memory, bytes, 0) < 0) {
        host_fatal("The swap file cannot be read. Is the memory stick there?");
    }
}

int port_map_swapped(void) { return s_swapped; } /* so much of SWAP_MAP is in use */

void port_map_frames_none(void)
{
    port_store_fast_drop();
    memset(s_at, 0, sizeof s_at);
    memset(s_group, 0, sizeof s_group);
    s_swapped = 0;
}

/* The chunk's data is complete: group, .., [6] quadwords of the picture, and 64 bytes behind the start the picture and its colors. Returns how much of it goes. */
static int frame_out(u32 *chunk)
{
    u32 *const sub = chunk + 16;
    u8 *const picture = (u8 *)sub + 0x40;
    const u32 group = sub[0];
    const int size = sub[6] * 16, behind = (int)chunk[1] - 0x40 - size;
    int n;

    if (group >= GROUPS || s_group[group].count >= FRAMES) {
        return 0;
    }
    n = s_group[group].count++;
    if (n == 0) {
        s_group[group].quadwords = size > 0 && behind >= 0 && s_size >= MUCH && swap_on() ? sub[6] : 0;
    }
    if (size == 0 || s_group[group].quadwords != sub[6] || swap_piece(SWAP_MAP, s_swapped, picture, size, 1) < 0) {
        if (n == 0) {
            s_group[group].quadwords = 0;
        }
        return 0;
    }
    s_at[group][n] = s_swapped + 1;
    s_swapped += size;
    if (n == 0) {
        return 0;
    }
    sub[6] = 0;
    memmove(picture, picture + size, behind);
    chunk[1] -= size;
    return size;
}

/* yiRender_draw: the picture that is shown from now on */
void *port_map_frame(YiRenderWork *s, int group, u32 *quadwords)
{
    YiTexSwapGroup *const g = &s->grp[group];
    const u32 n = g->frame;
    KeptFrame *k;
    s32 at;

    *quadwords = g->frames[n].qwc;
    if (group >= GROUPS || n >= FRAMES || (at = s_at[group][n]) == 0) {
        return g->frames[n].packet;
    }
    k = KEPT_FRAME(at);
    *quadwords = s_group[group].quadwords;
    if (k) {
        if (!k->read) {
            frame_read(k->at - 1, k + 1, *quadwords * 16);
            k->read = 1;
        }
        return k + 1;
    }
    if (s_group[group].now != n) {
        frame_read(at - 1, g->frames[0].packet, *quadwords * 16);
        s_group[group].now = n;
    }
    return g->frames[0].packet;
}

/* the whole file, in less than `room` bytes; returns its new size */
static int stream(u8 *file, int room)
{
    YiMapHeader *const head = (YiMapHeader *)file;
    Unpack u = { 0 };
    u8 *to = file;
    u8 *const end = (u8 *)(((uptr)file + room - INPUT - WINDOW) & ~(uptr)63);
    YiArcHeader *arc;
    u32 chunks, by;
    int i, left, less = 0, twelfth, first = 0;

    port_map_frames_none();
    begin(&u, end, s_sector);
#define TAKE(bytes) do { if ((bytes) > end - to) host_fatal("This place needs more memory than is left: %d KB more.", (int)((bytes) - (end - to) + 1023) >> 10); \
                         take(&u, to, bytes); to += bytes; } while (0)
    TAKE((int)sizeof(YiMapHeader));
    twelfth = head->ofs[12];
    for (i = 1, left = s_size; i < YI_MAP_SECTIONS; i++) {
        left = head->ofs[i] > 0 && head->ofs[i] < left ? head->ofs[i] : left;
    }
    if (head->ofs[0] == (int)sizeof(YiMapHeader) && left - head->ofs[0] > PAINTED) {
        to = painted(&u, to, end, left - head->ofs[0]);
        for (first = u.out - (to - file); first & 63; first -= 16) { /* the sections behind it keep their alignment */
            memset(to, 0, 16);
            to += 16;
        }
        host_log("map: %d KB of its pictures are not in the memory\n", first >> 10);
    }
    i = head->ofs[1] - (int)u.out;
    if (head->ofs[1] == 0) { /* it has no objects */
        left = s_size - u.out;
        TAKE(left);
        for (i = 1; i < YI_MAP_SECTIONS; i++) {
            head->ofs[i] -= head->ofs[i] > 0 ? first : 0;
        }
        return to - file;
    }
    TAKE(i);
    arc = (YiArcHeader *)to;
    TAKE((int)sizeof(YiArcHeader));
    gfx_map_pack_begin();
    for (chunks = arc->chunkCount; chunks != 0; chunks--) {
        u32 *const chunk = (u32 *)to;
        int bytes;

        TAKE(0x40);
        bytes = chunk[1];
        TAKE(bytes);
        if (chunk[0] == 1) {
            YiPacketNodeChunk *const node = (YiPacketNodeChunk *)(chunk + 16);

            node->qwc = gfx_map_pack(node + 1, node + 1, node->qwc);
            chunk[1] = 0x40 + node->qwc * 16;
            to = (u8 *)(node + 1) + node->qwc * 16;
        } else if (chunk[0] == 6) {
            to -= frame_out(chunk);
        }
    }
    gfx_map_pack_end();
    if (s_swapped != 0) {
        host_log("map: moving textures, %d KB in the swap file\n", (int)s_swapped >> 10);
    }
    by = u.out - (to - file);
    for (; by & 63; by -= 16) { /* the sections behind it keep their alignment */
        memset(to, 0, 16);
        to += 16;
    }
    if (head->ofs[12] >= (int)u.out && head->ofs[12] + 0x50 + FRAME < s_size) {
        const int place = head->ofs[12];
        u32 *data;

        left = place - u.out;
        TAKE(left);
        data = (u32 *)to;
        TAKE(0x50);
        if (data[0] == 0x54444E59 && data[4] == 0x54464E59 && data[8] == 0x800080 && data[19] == FRAME && data[18] <= 64) { /* YNDT, YNFT, its size */
            const int count = data[18];

            for (i = 0; i < count; i++) {
                TAKE(FRAME);
                to -= FRAME;
                half_frame(to, count == 32);
                to += HALF_FRAME;
            }
            to += WORK_FRAMES * HALF_FRAME;
            less = count * FRAME - (count + WORK_FRAMES) * HALF_FRAME;
            data[5] -= less / 16;
            data[18] = count + WORK_FRAMES, data[19] = HALF_FRAME;
            for (i = 0, left = s_size; i < YI_MAP_SECTIONS; i++) {
                left = head->ofs[i] > place && head->ofs[i] < left ? head->ofs[i] : left;
            }
            left -= u.out;
            TAKE(left);
            for (; less & 63; less -= 16) { /* as above */
                memset(to, 0, 16);
                to += 16;
            }
        }
    }
    left = s_size - u.out;
    TAKE(left);
#undef TAKE
    for (i = YI_MAP_SECTIONS - 1; i >= 0; i--) { /* `by` has `first` in it; section 1 comes last but one, the others are compared with it */
        const int at = head->ofs[i];

        head->ofs[i] -= (at > head->ofs[1] ? by : i == 1 ? first : 0) + (less && at > twelfth ? less : 0);
    }
    return to - file;
}

/* yiObjReadNB: 1 = the file `index` of the group that is set comes this way, into memory that is smaller than the file */
int port_map_stream(int index, int size, void **buffer)
{
    const SysVt *cd = GetCD();
    const u32 entry = cd->fat[cd->groupBase + index];
    int most, room;

    port_map_streamed = 0;
    if (!gfx_map_little() || size < LEAST || !(entry & 0x400000)) {
        return 0;
    }
    s_sector = entry & 0x3FFFFF;
    s_size = size;
    room = size + INPUT + WINDOW + 64;
    port_store_fast_drop();
    while ((most = Sg_MemGetMaxFree(0) - 128) < room) { /* as user_malloc does it: closes the gaps, then files of figures that nobody uses go */
        if (port_close_gaps() == 0 && Cache_OverFlow() != 0) {
            break;
        }
    }
    if (room > most) {
        room = most; /* it gets much shorter: stream() says it if that is not enough */
    }
    if (host_small()) { /* else a test has set it */
        gfx_map_short = size / 4 * 3 + FIGURES > most ? 2 : 1;
    }
    port_heap_loading = 1;
    *buffer = yiMalloc64(room);
    return 1;
}

int port_map_sector(void) { return s_sector; }

/* when the request has its turn: the first sector is there */
void *port_map_stream_read(void *buffer)
{
    yiRealloc((s32)buffer, stream(buffer, Sg_MemGetSize(buffer)));
    port_heap_loading = 0;
    port_map_streamed = 1;
    return buffer;
}

/* yiTexReadNB: as port_map_stream */
int port_map_textures(int index, int size, void **buffer)
{
    const SysVt *cd = GetCD();
    const u32 entry = cd->fat[cd->groupBase + index];

    if (!gfx_map_little() || size < TEXTURES_LEAST || !(entry & 0x400000)) {
        return 0;
    }
    s_textures = entry & 0x3FFFFF;
    s_textureSize = size;
    *buffer = yiMalloc64(2048);
    return 1;
}

int port_map_textures_sector(void) { return s_textures; }

/* frees the buffer with the first sector; returns the file without its textures, which are in the GS memory then */
void *port_map_textures_read(void *buffer)
{
    u8 *const work = yiMalloc64(INPUT + WINDOW + sizeof(YiArcHeader) + 0x40 + PICTURE), *file;
    YiArcHeader *const arc = (YiArcHeader *)(work + INPUT + WINDOW);
    u32 *const chunk = (u32 *)(arc + 1);
    YiMapHeader head;
    Unpack u = { 0 };
    int i, left, count;

    yiFree(buffer);
    begin(&u, work, s_textures);
    take(&u, (u8 *)&head, sizeof head);
    if (head.ofs[1] != 0) {
        for (left = head.ofs[1] - u.out; left > 0; left -= i) { /* nothing that is used */
            i = left < PICTURE ? left : PICTURE;
            take(&u, (u8 *)chunk, i);
        }
        take(&u, (u8 *)arc, sizeof *arc);
        for (count = arc->chunkCount; count > 0; count--) {
            take(&u, (u8 *)chunk, 0x40);
            if (chunk[1] > PICTURE) {
                host_fatal("A map's texture has %d KB.", (int)chunk[1] >> 10);
            }
            take(&u, (u8 *)(chunk + 16), chunk[1]);
            arc->chunkCount = 1;
            yiArc_readmem(&g_YiRenderWork, arc);
        }
    }
    left = s_textureSize - u.out;
    for (i = 0; i < YI_MAP_SECTIONS; i++) { /* the others come behind the header */
        head.ofs[i] = i == 1 || head.ofs[i] == 0 ? 0 : head.ofs[i] - (int)u.out + (int)sizeof head;
    }
    file = yiMalloc64(sizeof head + left);
    memcpy(file, &head, sizeof head);
    take(&u, file + sizeof head, left);
    yiFree(work);
    return file;
}
