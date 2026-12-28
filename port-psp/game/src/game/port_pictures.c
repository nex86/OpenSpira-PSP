/* The title, the logos and the end pictures as ffxprep.exe has made them for the PSP's wide screen (port). The disc's picture of 512 x 448 is in
 * memory already; if PSP.BIN has one for it, that takes its place, 480 x 272 at the left, and each of its points is one of the screen.
 * The game goes on to draw its layer as before, with fades and all. */
#include "common.h"
#include "ffx/yi_map.h"
#include "ffx/rc_bg_ext.h"

#define W 512
#define H 448
#define LINES 272
#define ABOVE 11 /* the layer begins 16 lines above the television's picture, 10.5 of these. A place in a texture cannot be negative */
#define TITLE 0x17
#define PICTURE 0x54434950 /* src/psp_bin.h */

int AtelGetNowEventJumpId(void);
void *memmove(void *to, const void *from, unsigned int bytes);
int psp_bin_read(u32 kind, u32 key, void *to, int room);

static int shown; /* the room's pictures are those of PSP.BIN */

void port_pictures_reset(void) { shown = 0; }

/* The hand of a choice: x of 512. The title's lines are painted in its picture, so there the hand's place belongs to that; and it stays in front of the
 * line, where the disc's lies on its first letter */
int port_picture_x(int x)
{
    if (AtelGetNowEventJumpId() != TITLE) { /* the windows of the rooms have letters: the hand is at the first one's left, as on the disc */
        return x;
    }
    x -= shown ? 18 : 19;
    return shown ? 256 + (int)((float)(x - 256) * WIDE_VIEW + (x < 256 ? -0.5f : 0.5f)) : x;
}

void port_picture(RcbgLayer *v)
{
    RcbgTrx *image = v->sub90.img, *colors = v->palette.img;
    u32 key = 0x811C9DC5; /* ffxprep/PspBin.cs makes the same number */
    u8 *points;
    int i;

    if (v->i04 != W || v->i08 != H || image == 0 || image->frameCount != 1 || image->stride != 16 + W * H || colors->stride != 16 + 1024) {
        return;
    }
    points = image->buf + 16; /* each frame begins with a GIF tag */
    for (i = 0; i < 1024; i += 4) {
        key = (key ^ *(u32 *)(colors->buf + 16 + i)) * 0x01000193;
    }
    for (i = 0; i < W * H; i += 4 * 61) {
        key = (key ^ *(u32 *)(points + i)) * 0x01000193;
    }
    if (psp_bin_read(PICTURE, key, points, W * H) != 1024 + W * LINES) {
        return;
    }
    for (i = 0; i < colors->frameCount; i++) {
        memcpy(colors->buf + i * colors->stride + 16, points, 1024);
    }
    memmove(points + ABOVE * W, points + 1024, W * LINES);
    for (i = 0; i < ABOVE; i++) { /* the filter looks beyond the first and the last line */
        memcpy(points + i * W, points + ABOVE * W, W);
        memcpy(points + (ABOVE + LINES + i) * W, points + (ABOVE + LINES - 1) * W, W);
    }
    v->f44 = 512.0f / 480.0f; /* the part of the picture that fills the screen, and its middle */
    v->f4C = 240.0f;
    v->f48 = 416.0f / LINES;
    v->f50 = ABOVE + LINES / 2;
    shown = 1;
}
