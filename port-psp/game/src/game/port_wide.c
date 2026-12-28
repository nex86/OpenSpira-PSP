/* The interface in its right proportions (port_wide.h). */
#include "common.h"
#include "ffx/menu_screens.h"

int TkGetNowEventJumpId(void);
void Sg_CalcScreenMatrix(void);

int port_grouped, port_at, port_number_at;
static int s_depth, s_middle;

void port_group(int at)
{
    if (s_depth++ == 0) {
        s_middle = at >= PORT_MIDDLE;
        port_at = s_middle ? at - PORT_MIDDLE : at;
        port_grouped = 1;
    }
}

void port_group_end(void)
{
    if (--s_depth == 0) {
        port_grouped = 0;
    }
}

int port_group_own(int at)
{
    int outer = port_grouped ? port_at << 2 | s_middle << 1 | 1 : 0;

    s_middle = 0;
    port_at = at;
    port_grouped = 1;
    s_depth++;
    return outer;
}

void port_group_back(int outer)
{
    s_depth--;
    port_grouped = outer & 1;
    s_middle = outer >> 1 & 1;
    port_at = outer >> 2;
}

/* Blitzball: the pictures, sprites and texts of its menu and its match belong together, all of it is one group around the middle. */
static int blitzball(void)
{
    int room = TkGetNowEventJumpId();

    return room == 62 || room == 212 || room == 347 || room == 355;
}

/* The place of a room's text window: of one of its points, by which it is aligned */
int port_message_x(int x) { return blitzball() ? 256 + (int)((float)(x - 256) * WIDE_VIEW) : x; }

/* The width of what the room's camera sees: the water before blitzball's menu is a surface that fills just the original's */
float port_camera_width(void)
{
    int room = TkGetNowEventJumpId();

    return room == 212 || room == 347 ? 0.8f : 0.8f * WIDE_VIEW;
}

/* once in each frame: the game sets its camera up only now and then */
void port_room_camera(void)
{
    static float now = 0.8f * WIDE_VIEW;
    float wanted = port_camera_width();

    if (wanted != now) {
        now = wanted;
        Sg_CalcScreenMatrix();
    }
}

/* Sprites of the rooms' scripts, 512 x 416: which point of them stays, by the room */
float port_sprite_x(int x, int y)
{
    int room = TkGetNowEventJumpId();
    int at = 256;

    if (room == 382 || room == 324) { /* the numbers in the airship's column; a counter at the lower left */
        at = 0;
    } else if (room == 121 && x >= 350) { /* a clock at the right */
        at = 512;
    }
    return (float)at + (float)(x - at) * WIDE_VIEW;
}

void *port_letter(void *packet, int x, int y)
{
    int *p = packet;

    p[0] = (MENU_ORIGIN_X + x) << 4;
    p[1] = (MENU_ORIGIN_Y + y) << 4;
    p[2] = 0x10;
    p[3] = 0;
    return p + 4;
}

/* 34/45 of the distance, to 1/16 */
int port_mapped16(int x)
{
    if (s_middle && (x <= 0 || x >= 511)) {
        return x << 4;
    }
    x = (port_at << 4) + (((x - port_at) * 24758 + 1024) >> 11);
    /* The last pixel before a right edge must lie a whole texel, 12/16 of these pixels, before it: otherwise it reads what is beside the picture in its texture. */
    return (x & 15) < 12 ? x & ~15 : (x & ~15) + 12;
}

int port_mapped(int x)
{
    return s_middle && (x <= 0 || x >= 511) ? x : port_at + (((x - port_at) * 24758 + 16384) >> 15);
}

int port_back(int x)
{
    return !port_grouped || (s_middle && (x <= 0 || x >= 511)) ? x : port_at + (((x - port_at) * 43369 + 16384) >> 15);
}

int port_unmapped_width(int w)
{
    return port_grouped ? (w * 43369 + 16384) >> 15 : w;
}

int port_scissor(int x, int right)
{
    if (!port_grouped || x <= 0 || x >= 511) {
        return x;
    }
    x = port_mapped16(x);
    x = right ? (x + 15) >> 4 : x >> 4;
    return x < 0 ? 0 : x > 2047 ? 2047 : x;
}

/* Which point of a shape keeps its place: this many units from its origin. The neighbour it belongs to is there: a number in an oval, a name behind a
 * symbol. Found by looking at each of them. */
#define K -128 /* no picture: end or corner of a frame, plate, line */
#define P -127 /* its parts differ: s_parts */
static const signed char s_menu[0x55] = {
    K, K, K, K, K, K, K, K, 0, 0, K, K, P, K, 25, K,
    K, K, K, K, K, K, K, K, K, K, 16, K, 0, K, K, K,
    0, 22, 23, 0, 0, 0, 0, 0, 0, 0, 0, 16, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 33, 0, P, K, 0, 0, 0, K, P, P, P,
    P, P, P, P, K, K, K, K, K, K, 0, 0, 0, 0, 0, 0,
    0, 0, K, 0, 96,
};
static const signed char s_battle[0x6E] = {
    K, K, K, K, K, K, K, K, K, K, K, -64, 0, -30, -50, 28,
    0, 0, K, -52, 0, -50, 0, K, -52, 0, -36, -36, -36, 0, 0, 58,
    58, 58, 58, 58, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, K, 0, 58, 58, 58, 58, 3, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 7, K, 8, 0, 0, 0, 0, -62, 51, 0,
};
static const struct { unsigned char id, part; short at; } s_parts[] = {
    { 0x0C, 22, 130 }, { 0x37, 0, 17 }, { 0x37, 1, 54 }, { 0x37, 2, 109 }, { 0x3D, 1, 54 }, { 0x3D, 2, 54 }, { 0x3E, 16, -67 }, { 0x3F, 14, -22 }, { 0x3F, 16, -50 },
    { 0x3F, 17, -50 }, { 0x3F, 18, 35 }, { 0x40, 1, 28 }, { 0x41, 3, 11 }, { 0x42, 22, 114 }, { 0x43, 0, 114 },
};

int port_shape(int id, unsigned part, int x, int percent)
{
    int at = 0;
    unsigned i;

    if (port_grouped) { /* all of it moves already */
        return 0;
    }
    if (id >= 0xC8 && id < 0x190) {
        id -= 0xC8;
    }
    if (id < 0x55) {
        at = s_menu[id];
    } else if (id >= 0x190 && id < 0x1FE) {
        at = s_battle[id - 0x190];
    }
    if (at == P) {
        for (i = 0, at = K; i < sizeof s_parts / sizeof *s_parts; i++) {
            if (s_parts[i].id == id && s_parts[i].part == part) {
                at = s_parts[i].at;
            }
        }
    }
    if (at == K) {
        return 0;
    }
    port_group(x + (percent == 100 ? at : at * percent / 100));
    return 1;
}
