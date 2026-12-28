/* freecam.prx: the free camera of OpenSpira's Windows version (FreeCamera.cs) for the PSP's buttons. In the memory only while it is on (src/freecam.c).
 *   nub                     forward, back, sideways
 *   triangle, cross         look up, down
 *   square, circle          look left, right
 *   R, L                    up, down
 *   up, down                faster, slower */
#include <pspkernel.h>
#include "freecam.h"

PSP_MODULE_INFO("OpenSpiraFreecam", 0, 1, 0);
PSP_NO_CREATE_MAIN_THREAD();

#define PI 3.14159265f
#define METER 10.0f /* the game's units */
enum { L = 4, R = 8, TRIANGLE = 0x10, CIRCLE = 0x20, CROSS = 0x40, SQUARE = 0x80, UP = 0x1000, DOWN = 0x4000 };

static float s_eye[3], s_yaw, s_pitch, s_speed; /* y is down in the game's world; pitch above 0 looks up; meters a second */
static unsigned s_was;

static float limit(float v, float low, float high) { return v < low ? low : v > high ? high : v; }

/* The C library's functions would make 25 KB of the 3 KB of this module. Angles from -pi to pi, errors below 0.0002. */
static float root(float v)
{
    __asm__("sqrt.s %0, %0" : "+f"(v));
    return v;
}

static float sine(float a)
{
    float q;

    a = a > PI / 2 ? PI - a : a < -PI / 2 ? -PI - a : a;
    q = a * a;
    return a * (1 + q * (-1 / 6.0f + q * (1 / 120.0f + q * (-1 / 5040.0f + q * (1 / 362880.0f)))));
}

static float cosine(float a) { return sine(a > PI / 2 ? a - 3 * PI / 2 : a + PI / 2); }

static float angle(float y, float x) /* atan2 */
{
    const float ax = x < 0 ? -x : x, ay = y < 0 ? -y : y;
    float t = ax > ay ? ay / ax : ay > 0 ? ax / ay : 0, q = t * t;

    t *= 0.99997726f + q * (-0.33262347f + q * (0.19354346f + q * (-0.11643287f + q * (0.05265332f - q * 0.01172120f))));
    t = ax > ay ? t : PI / 2 - t;
    t = x < 0 ? PI - t : t;
    return y < 0 ? -t : t;
}

static void axes(float *right, float *down, float *forward)
{
    const float sy = sine(s_yaw), cy = cosine(s_yaw), sp = sine(s_pitch), cp = cosine(s_pitch);

    right[0] = cy, right[1] = 0, right[2] = -sy;
    forward[0] = sy * cp, forward[1] = -sp, forward[2] = cy * cp;
    down[0] = sy * sp, down[1] = cp, down[2] = cy * sp;
}

static void start(const float *m)
{
    int i;

    for (i = 0; i < 3; i++) /* a view's rows are the axes of the world: its way back */
        s_eye[i] = -(m[i * 4] * m[12] + m[i * 4 + 1] * m[13] + m[i * 4 + 2] * m[14]);
    s_yaw = angle(m[2], m[10]);
    s_pitch = angle(-m[6], root(m[2] * m[2] + m[10] * m[10]));
    s_speed = 8;
    s_was = ~0u;
}

static void step(unsigned buttons, const unsigned char *stick, float t)
{
    const unsigned now = buttons & ~s_was;
    float right[3], down[3], forward[3], x = (stick[0] - 128) / 127.0f, y = (128 - stick[1]) / 127.0f, z, d[3], size = 0;
    int i;

    s_was = buttons;
    t = limit(t, 0, 0.25f);
    if (now & UP)
        s_speed *= 1.5f;
    if (now & DOWN)
        s_speed /= 1.5f;
    s_speed = limit(s_speed, 0.25f, 2000);
    s_yaw += (((buttons & CIRCLE) != 0) - ((buttons & SQUARE) != 0)) * 2.4f * t;
    s_yaw -= s_yaw > PI ? 2 * PI : s_yaw < -PI ? -2 * PI : 0;
    s_pitch = limit(s_pitch + (((buttons & TRIANGLE) != 0) - ((buttons & CROSS) != 0)) * 1.7f * t, -1.55f, 1.55f);
    z = ((buttons & R) != 0) - ((buttons & L) != 0);
    axes(right, down, forward);
    for (i = 0; i < 3; i++) {
        d[i] = forward[i] * y + right[i] * x - (i == 1 ? z : 0);
        size += d[i] * d[i];
    }
    size = size > 1 ? 1 / root(size) : 1;
    for (i = 0; i < 3; i++)
        s_eye[i] += d[i] * size * s_speed * METER * t;
}

static void view(float *m)
{
    float a[3][3];
    int i, k;

    axes(a[0], a[1], a[2]);
    for (k = 0; k < 3; k++) {
        for (i = 0; i < 3; i++)
            m[i * 4 + k] = a[k][i];
        m[12 + k] = -(a[k][0] * s_eye[0] + a[k][1] * s_eye[1] + a[k][2] * s_eye[2]);
    }
    m[3] = m[7] = m[11] = 0;
    m[15] = 1;
}

static void eye(float *out)
{
    out[0] = s_eye[0], out[1] = s_eye[1], out[2] = s_eye[2];
}

int module_start(SceSize size, void *argument)
{
    FreeCam *out = *(FreeCam **)argument;

    (void)size;
    out->start = start;
    out->step = step;
    out->view = view;
    out->eye = eye;
    return 0;
}

int module_stop(SceSize size, void *argument)
{
    (void)size, (void)argument;
    return 0;
}
