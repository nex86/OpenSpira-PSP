/* Compares the PSP's vector unit with the plain C versions of the same functions (game/include/vfpu_skin.h, include/vu0_math.h) on random
 * numbers, and prints the largest difference and both times. Prints "vfpu: all right" or "vfpu: FAILED". Runs on a PSP and in PPSSPP. */
#include "common.h"
#include "vu0.h"
#include "ffx/chr_cmd.h"
#define VFPU_COMPARE
#include "sg_c.h"
#include "vfpu_skin.h"

/* vfpu_main.c */
unsigned int test_now(void);
void test_say(const char *text);
int test_print(char *text, int size, const char *name, int good, double worst, int at, int plain, int vfpu);
float sqrtf(float);
float fabsf(float);
float sinf(float);
float cosf(float);

Vu0Regs vu0_regs = VU0_REGS_INIT;
#define N 1000
static Vec4 a[N + 300] __attribute__((aligned(16))), b[N + 300] __attribute__((aligned(16))), m[4] __attribute__((aligned(16))), in[4] __attribute__((aligned(16)));
static u16 rec[N * 5 * 3 + 64] __attribute__((aligned(4)));
static int bad;

static unsigned int s_rand = 1;
int ee_rand(void) { return (s_rand = s_rand * 1103515245 + 12345) >> 8 & 0xFFFFFF; }
static float rnd(float s) { return ((rand() & 0xFFFF) / 32768.0f - 1.0f) * s; }
#define now test_now

static void compare(const char *name, const void *x, const void *y, int floats, float unit, float allowed, u32 plain, u32 vfpu)
{
    const float *p = x, *q = y;
    float worst = 0;
    char s[160];
    int i, at = -1;

    for (i = 0; i < floats; i++) {
        float d = fabsf(p[i] - q[i]) / (unit + fabsf(p[i]));

        if (!(d <= worst)) {
            worst = d;
            at = i;
        }
    }
    if (!(worst <= allowed)) {
        bad++;
    }
    test_print(s, sizeof s, name, worst <= allowed, worst, at, plain, vfpu);
    test_say(s);
}

static u16 *entry(u16 *r, int index, int weight, int kind)
{
    *r++ = rand();
    *r++ = rand();
    *r++ = rand();
    if (kind == 0) {
        *r++ = index;
    } else if (kind == 1) {
        *r++ = index << 8 | weight;
    } else {
        *r++ = kind == 2 ? index : weight;
        *r++ = kind == 2 ? weight : index;
    }
    return r;
}

static void plain_mul(Vu0Vec *d, const Vec4 *l, const Vec4 *r)
{
    int i;
    Vu0Vec row[4];
    memcpy(row, l, 64);
    for (i = 0; i < 4; i++) d[i] = vu0m_xform(row, r[i].x, r[i].y, r[i].z, r[i].w);
}

#define PLAIN_RODS(name, test, change) static void name(const short *c, int n, Vec4 *v) { for (; n--; c += 6) { Vec4 *p = &v[c[0]], *q = &v[c[1]]; \
    float x = q->x - p->x, y = q->y - p->y, z = q->z - p->z, d2 = x * x + y * y + z * z, l = ((float *)c)[1], l2 = ((float *)c)[2], d = sqrtf(d2), k; \
    (void)l2; if (test) { change } } }
#define ONE k = l / d; q->x = p->x + x * k; q->y = p->y + y * k; q->z = p->z + z * k; q->w = p->w;
#define BOTH k = (d - l) / d * 0.5f; p->x += x * k; p->y += y * k; p->z += z * k; q->x -= x * k; q->y -= y * k; q->z -= z * k;
PLAIN_RODS(max_pin, d2 > l2, ONE) PLAIN_RODS(max_both, d2 > l2, BOTH)
PLAIN_RODS(fix_pin, 1, ONE) PLAIN_RODS(fix_both, 1, BOTH)

/* the points of a cloth's group as ch_113FF8.c has it, one after the other: position, speed, last position, total of each */
static void plain_start(Vec4 *v, int pinned, int count, const Vec4 *skin, const u16 *index, int total, int speed, const float *f)
{
    int i;

    for (i = 0; i < pinned; i++) v[i] = skin[*index++];
    for (; i < count; i++) {
        v[i].x += f[0] + (speed ? v[i + total].x : 0); v[i].y += f[1] + (speed ? v[i + total].y : 0); v[i].z += f[2] + (speed ? v[i + total].z : 0);
    }
}

static void plain_end(Vec4 *v, int count, Vec4 *skin, const u16 *index, int total, float damp, const ClothShape *shapes, int n)
{
    int k;

    for (; count--; v++) {
        Vec4 *vel = v + total, *prev = vel + total;

        for (k = 0; k < n; k++) {
            const ClothShape *s = &shapes[k];
            float x = v->x - s->center[0], y = v->y - s->center[1], z = v->z - s->center[2], d = x * s->axis[0] + y * s->axis[1] + z * s->axis[2], len;
            Vec4 r = { x - s->axis[0] * d, y - s->axis[1] * d, z - s->axis[2] * d, 0 };

            if (s->plane) {
                if (d < 0) { d *= 1.2f; v->x -= s->axis[0] * d; v->y -= s->axis[1] * d; v->z -= s->axis[2] * d; }
                continue;
            }
            d *= s->axis[3];
            len = r.x * r.x + r.y * r.y + r.z * r.z + d * d;
            if (len < s->square) { len = s->radius / sqrtf(len); v->x = s->center[0] + x * len; v->y = s->center[1] + y * len; v->z = s->center[2] + z * len; }
        }
        v->w = 1.0f;
        skin[*index++] = *v;
        vel->x = (v->x - prev->x) * damp; vel->y = (v->y - prev->y) * damp; vel->z = (v->z - prev->z) * damp; vel->w = 0;
        *prev = *v;
    }
}

int vfpu_test(void)
{
    static short rods[N * 6] __attribute__((aligned(4)));
    static void (*const plain[])(const short *, int, Vec4 *) = { max_pin, max_both, fix_pin, fix_both };
    static void (*const vec[])(const short *, int, float *) = { vfpu_rod_max_pin, vfpu_rod_max, vfpu_rod_fix_pin, vfpu_rod_fix };
    static const char *const names[] = { "rod max pin", "rod max", "rod fix pin", "rod fix" };
    int i, k, point;
    u32 t0, t1, t2;
    u16 *r;

    for (i = 0; i < 16; i++) ((float *)m)[i] = rnd(i < 12 ? 1.0f : 100.0f);
    for (i = 0; i < 16; i++) ((float *)in)[i] = rnd(2.0f);
    plain_mul((Vu0Vec *)a, m, in);
    vu0m_mul_matrix(b, m, in);
    compare("matrix", a, b, 16, 1, 1e-5f, 0, 0);
    for (i = 0; i < 4; i++) { Vu0Vec row[4], v; memcpy(row, m, 64); v = vu0m_xform(row, in[i].x, in[i].y, in[i].z, in[i].w); memcpy(&a[i], &v, 16); vu0m_apply(&b[i], m, &in[i]); }
    compare("vector", a, b, 16, 1, 1e-5f, 0, 0);
    for (i = 0; i < 4; i++) { Vu0Vec row[4], v; memcpy(row, m, 64); v = vu0m_xform(row, in[i].x, in[i].y, in[i].z, 1.0f); memcpy(&a[i], &v, 16); vu0m_apply_point(&b[i], m, &in[i]); }
    compare("point", a, b, 16, 1, 1e-5f, 0, 0);
    for (i = 0; i < N / 4; i++) {
        float *bone = (float *)&a[i * 4]; /* rotation, translation, scale */
        Vec4 one[4] = { { 1, 0, 0, 0 }, { 0, 1, 0, 0 }, { 0, 0, 1, 0 }, { 0, 0, 0, 1 } };

        for (k = 0; k < 12; k++) bone[k] = rnd(k < 4 ? 3.14159f : k < 8 ? 20.0f : 1.5f);
        memcpy(&b[i * 4], bone, 48);
        one[0].x = bone[8], one[1].y = bone[9], one[2].z = bone[10];
        for (k = 0; k < 3; k++) vu0m_rotate(one, one, k, sinf(bone[k]), cosf(bone[k]));
        memcpy(&one[3], bone + 4, 12);
        plain_mul((Vu0Vec *)bone, m, one);
        vfpu_bone(&b[i * 4], m, (float *)&b[i * 4]);
    }
    compare("bones", a, b, N * 4, 1, 1e-5f, 0, 0);
    for (i = 0; i < N * 4; i++) ((float *)a)[i] = ((float *)b)[i] = rnd(5.0f);
    for (i = 0; i < N / 4; i++) {
        float angle = rnd(3.14159f);

        vu0m_rotate(&a[i * 4], &a[i * 4], i % 3, sinf(angle), cosf(angle));
        vfpu_rotate(&b[i * 4], &b[i * 4], i % 3, angle);
    }
    compare("rotation", a, b, N * 4, 1, 1e-5f, 0, 0);
    for (point = 1; point >= 0; point--) {
        r = rec;
        *r++ = N; *r++ = 0;
        for (i = 0; i < N; i++) r = entry(r, i, 0, 0);
        *r++ = 200; *r++ = 1;
        for (i = 0; i < 200; i++) r = entry(r, i, rand() & 255, 1);
        *r++ = 0xFFFF; *r++ = 0;
        *r++ = 200; *r++ = 0;
        for (i = 0; i < 200; i++) r = entry(r, i, rand() & 255, 1);
        *r++ = 91; *r++ = 2;
        for (i = 0; i < 91; i++) r = entry(r, i, rand() & 255, 1);
        *r++ = 0xFFFF; *r++ = 0;
        memset(a, 0, sizeof a); memset(b, 0, sizeof b);
        t0 = now(); sgEnvelope8(rec, a, m, point); t1 = now(); vfpu_envelope8(rec, b, m, point); t2 = now();
        compare(point ? "points 8" : "normals 8", a, b, N * 4, 32768, 1e-6f, t1 - t0, t2 - t1);
        r = rec;
        *r++ = N; *r++ = 0;
        for (i = 0; i < N; i++) r = entry(r, i, 0, 0);
        *r++ = 701;
        for (i = 0; i < 701; i++) r = entry(r, i + 7, rand() % 10001, point ? 2 : 3);
        *r++ = 903;
        for (i = 0; i < 903; i++) r = entry(r, i + 9, rand() % 10001, point ? 2 : 3);
        memset(a, 0, sizeof a); memset(b, 0, sizeof b);
        t0 = now(); sgEnvelope16(rec, a, m, point); t1 = now(); vfpu_envelope16(rec, b, m, point); t2 = now();
        compare(point ? "points 16" : "normals 16", a, b, N * 4, 32768, 1e-6f, t1 - t0, t2 - t1);
    }
    for (i = 0; i < N * 4; i++) ((float *)a)[i] = ((float *)b)[i] = i >= 40 && i < 44 ? 0 : rnd(50.0f);
    t0 = now();
    for (i = 0; i < N; i++) { float d = sqrtf(a[i].x * a[i].x + a[i].y * a[i].y + a[i].z * a[i].z); if (d != 0) { d = 1 / d; a[i].x *= d; a[i].y *= d; a[i].z *= d; } }
    t1 = now(); vfpu_normalize(b, N); t2 = now();
    compare("lengths", a, b, N * 4, 1, 1e-5f, t1 - t0, t2 - t1);
    for (k = 0; k < 4; k++) {
        for (i = 0; i < N * 4; i++) ((float *)a)[i] = ((float *)b)[i] = rnd(3.0f);
        for (i = 0; i < N; i++) { float l = 1.0f + rnd(0.9f) + 2.0f * (i & 1); rods[i * 6] = i / 2; rods[i * 6 + 1] = i / 2 + 1 + i % 5; ((float *)rods)[i * 3 + 1] = l; ((float *)rods)[i * 3 + 2] = l * l; }
        t0 = now(); plain[k](rods, N - 10, a); t1 = now(); vec[k](rods, N - 10, (float *)b); t2 = now();
        compare(names[k], a, b, N * 4, 1, 1e-4f, t1 - t0, t2 - t1); /* a chain: later rods start from the results of earlier ones */
    }
    for (k = 0; k < 2; k++) {
        static ClothShape shapes[6];
        float force[3] = { 0.1f, -0.2f, 0.3f };
        const int total = 300;

        for (i = 0; i < N * 4; i++) ((float *)a)[i] = ((float *)b)[i] = i % 4 == 3 ? 1 : rnd(3.0f);
        for (i = 0; i < total; i++) rec[i] = i % 100; /* the skin lies behind the points */
        for (i = 0; i < 6; i++) {
            ClothShape *s = &shapes[i];
            float l;
            int j;

            for (j = 0; j < 3; j++) s->center[j] = rnd(2.0f), s->axis[j] = i < 2 ? 0 : rnd(1.0f);
            l = sqrtf(s->axis[0] * s->axis[0] + s->axis[1] * s->axis[1] + s->axis[2] * s->axis[2]);
            for (j = 0; j < 3 && l > 0; j++) s->axis[j] /= l;
            s->axis[3] = i < 2 ? 0 : 0.5f, s->radius = 1.0f + i * 0.2f, s->square = s->radius * s->radius, s->plane = i == 5;
        }
        t0 = now(); plain_start(a, 40, total, a + total * 3, rec, total, k, force); plain_end(a + 40, total - 40, a + total * 3, rec + 40, total, 0.7f, shapes, 6);
        t1 = now(); vfpu_cloth_start(b, 40, total, b + total * 3, rec, total, k, force); vfpu_cloth_end(b + 40, total - 40, b + total * 3, rec + 40, total, 0.7f, shapes, 6);
        t2 = now();
        compare(k ? "cloth" : "cloth reset", a, b, N * 4, 1, 1e-4f, t1 - t0, t2 - t1);
    }
    return bad;
}
