/* The rooms whose background is a picture, on the PSP's wide screen (port). The picture of the PS2 (512 x 416 for a 4:3 television) keeps
 * its proportions and its whole width, so it is higher than the screen: of 360 lines 272 are visible. The visible part follows the
 * player up and down, softly and never past the upper or lower edge; a room without a player shows the middle. Everything that belongs to
 * the picture goes through here: its layers (rcbgLayerPackQuad and ...Grid) and the camera of the figures and effects in it.
 * Pictures without a camera are screens, not rooms. The painted maps of a journey are shown as a room, with the way in the middle. The
 * airship's map and blitzball's menu are put together anew (view2d_pack). Title, logos and end pictures come from PSP.BIN. */
#include "common.h"
#include "ffx/yi_map.h"
#include "ffx/rc_bg_ext.h"
#include "ffx/yi_scene_ext.h"

int TkGetNowEventJumpId(void);

#define ZOOM (1.0f / WIDE_VIEW)
#define EDGE ((ZOOM - 1.0f) * 208.0f) /* the picture's lines above and below the visible part, half of them */
#define SEEN (208.0f * WIDE_VIEW)        /* half of the visible lines */
#define EASE 0.18f                    /* of the way in each frame of 1/25 s */

static float zoom = 1.0f, scroll;
static RcbgScene *shown;
static RcbgScene *map; /* of a journey */
static int snap; /* frames without the soft movement: the room was just loaded, or shows its next picture */
static int moved;

void view2d_reset(void)
{
    zoom = 1.0f;
    scroll = 0.0f;
    shown = 0;
    map = 0;
    snap = 15; /* the room's script puts the player in his place in the first frames */
}

void view2d_frame(void)
{
    moved = 0;
}

/* The painted map: near and far, then the marker of 28 x 65 points and the ways */
static int journey(const RcbgScene *scene)
{
    const RcbgLayer *l = scene->layers;

    return scene->count >= 5 && scene->count <= 10 && l[0].i04 == 512 && l[1].i04 == 512 && l[2].i04 == 28 && (l[2].i08 == 65 || l[2].i08 == 66);
}

static float journey_scroll(const RcbgScene *scene)
{
    const RcbgLayer *l = scene->layers;
    int i, from = 416, to = 0;
    float at, first = 0.0f, last = 416.0f;

    for (i = 0; i < scene->count; i++, l++) {
        int y = l->i10 - 16;

        if (l->i04 < 512) {
            from = y < from ? y : from;
            to = y + l->i08 > to ? y + l->i08 : to;
        } else if (i < 2) {
            first = (float)y > first ? (float)y : first;
            last = (float)(y + l->i08) < last ? (float)(y + l->i08) : last;
        }
    }
    at = (float)(from + to) * 0.5f;
    at = at > last - SEEN ? last - SEEN : at;
    at = at < first + SEEN ? first + SEEN : at;
    return (208.0f - at) * ZOOM;
}

/* The camera of a room's picture; a picture without one passes 0. */
void view2d_camera(RcbgScene *scene, float *screen, float *view)
{
    float goal = 0.0f;
    Chr *player;

    if (screen == 0) {
        zoom = 1.0f;
        scroll = 0.0f;
        if (journey(scene)) {
            zoom = ZOOM;
            scroll = journey_scroll(scene);
            map = scene;
        }
        return;
    }
    if (scene != shown) {
        shown = scene;
        if (snap < 2) {
            snap = 2;
        }
    }
    zoom = ZOOM;
    if (!moved) {
        moved = 1;
        player = Sg_GetPlayer();
        if (player != 0) {
            float p[4] __attribute__((aligned(16)));

            Ch_GetPos(player, &p[0], &p[1], &p[2]);
            p[1] -= 8.0f; /* his middle, not his feet */
            p[3] = 1.0f;
            sceVu0ApplyMatrix(p, view, p);
            sceVu0ApplyMatrix(p, screen, p);
            if (p[3] > 0.0f) {
                goal = p[1] / p[3] - 2048.0f;
                goal = goal > -312.0f && goal < 312.0f ? -ZOOM * goal : 0.0f;
                goal = goal < -EDGE ? -EDGE : goal > EDGE ? EDGE : goal;
            }
        }
        if (snap > 0) {
            snap--;
            scroll = goal;
        } else {
            scroll += (goal - scroll) * EASE;
        }
    }
    screen[5] *= ZOOM;
    screen[9] = (screen[9] - 2048.0f) * ZOOM + 2048.0f + scroll;
}

/* A line of the picture, in 1/16 from its middle, on the screen */
int view2d_line(int y)
{
    return (int)((float)y * zoom + scroll * 16.0f);
}

R2Qw *view2d_pack(R2Qw *q, RcbgScene *scene, RcbgLayer *layer, float *rect, float ang, float sx, float sy);
R2Qw *rcbgLayerPackQuad(R2Qw *q, float *rect, float *zp, float ang, float sx, float sy);

/* A picture's columns from..to at left..right of the screen */
static R2Qw *piece(R2Qw *q, RcbgLayer *layer, const float *rect, float from, float to, float left, float right, float ang, float sx, float sy)
{
    float r[8];
    float u = rect[6] / rect[2];

    r[0] = (float)(int)(left * 16.0f + (left < 0.0f ? -0.5f : 0.5f)) * (1.0f / 16.0f); /* pieces meet in one place */
    r[1] = rect[1];
    r[2] = (float)(int)(right * 16.0f + (right < 0.0f ? -0.5f : 0.5f)) * (1.0f / 16.0f) - r[0];
    r[3] = rect[3];
    r[4] = rect[4] + from * u;
    r[5] = rect[5];
    r[6] = (to - from) * u;
    r[7] = rect[7];
    return rcbgLayerPackQuad(q, r, &layer->f14, ang, sx, sy);
}

/* The line of a text window: the names of the places move with the map while it is there. */
int view2d_message(int y)
{
    if (map != 0 && ((map->layers[0].flags & 3) == 0 || (map->layers[1].flags & 3) == 0)) {
        return 208 + view2d_line((y - 208) * 16) / 16;
    }
    return y;
}

/* The airship's map (room 382): a column at the left, a bar above, one below, a question in the middle of the land. A bar is
 * as long as before, only what is in it gets narrower. */
static R2Qw *airship(R2Qw *q, int i, RcbgLayer *layer, const float *rect, float ang, float sx, float sy)
{
    float x = rect[0], w = rect[2], at = 0.0f, goal = 0.0f;

    if (i == 0) { /* the word HELP is in its first 60 columns; it slides in as a whole */
        q = piece(q, layer, rect, 0.0f, 60.0f, x, x + 60.0f * WIDE_VIEW, ang, sx, sy);
        return piece(q, layer, rect, 60.0f, w, x + 60.0f * WIDE_VIEW, x + w, ang, sx, sy);
    }
    if (i == 2) { /* from here to there: the arrows are in the columns 180 to 225 */
        q = piece(q, layer, rect, 0.0f, 180.0f, x * WIDE_VIEW, 280.0f, ang, sx, sy);
        q = piece(q, layer, rect, 180.0f, 225.0f, 280.0f, 280.0f + 45.0f * WIDE_VIEW, ang, sx, sy);
        return piece(q, layer, rect, 225.0f, w, 280.0f + 45.0f * WIDE_VIEW, x + w, ang, sx, sy);
    }
    if (i == 8 || i == 9) { /* the names beside the arrows */
        at = 310.0f, goal = 297.0f;
    } else if (i == 28 || i == 29) {
        at = goal = 317.0f;
    }
    return piece(q, layer, rect, 0.0f, w, goal + (x - at) * WIDE_VIEW, goal + (x + w - at) * WIDE_VIEW, ang, sx, sy);
}

/* What reaches to the edge of a television goes on in the mirror to that of this screen. */
static R2Qw *middle(R2Qw *q, RcbgLayer *layer, const float *rect, float ang, float sx, float sy)
{
    float x = rect[0], w = rect[2];
    float left = 256.0f + (x - 256.0f) * WIDE_VIEW, right = 256.0f + (x + w - 256.0f) * WIDE_VIEW;
    float more = 256.0f * (ZOOM - 1.0f); /* columns */

    q = piece(q, layer, rect, 0.0f, w, left, right, ang, sx, sy);
    if (x == 0.0f && w > more) {
        q = piece(q, layer, rect, more, 0.0f, 0.0f, left, ang, sx, sy);
    }
    if (x + w == 512.0f && w > more) {
        q = piece(q, layer, rect, w, w - more, right, 512.0f, ang, sx, sy);
    }
    return q;
}

/* In place of rcbgLayerPackQuad: a layer of a picture. In a room it has its place from view2d_line already. */
R2Qw *view2d_pack(R2Qw *q, RcbgScene *scene, RcbgLayer *layer, float *rect, float ang, float sx, float sy)
{
    int room = TkGetNowEventJumpId();

    if (zoom == 1.0f && room == 382 && scene->count == 48) {
        return airship(q, layer - scene->layers, layer, rect, ang, sx, sy);
    }
    if (zoom == 1.0f && (room == 212 || room == 347)) {
        return middle(q, layer, rect, ang, sx, sy);
    }
    return rcbgLayerPackQuad(q, rect, &layer->f14, ang, sx, sy);
}
