/* -DEDGE_CHECK, for an emulator: finds triangles that are missing in the picture although a part of them belongs into it.
 *  - The GE leaves out a triangle with a corner outside of its 4096 x 4096 area: ge_check gives all of them to edge_drawn().
 *  - The port leaves out what lies beside the picture. In this build it draws such figures all the same, with a mark in the list (EDGE_MARK), and
 *    looks at each triangle of such parts of the map with edge_missing().
 *  - Debug command "point <x> <y> <n>": in each n-th picture all triangles that cover this pixel (480 x 272), in the order of their drawing. */
#include <math.h>
#include <stdlib.h>

static const char *const s_edgeKind[] = { "the GE leaves out", "figure left out", "figure left out before", "map: box beside the picture", "map: cluster beside the picture",
                                          "map: ball beside the picture", "map: distant cell beside the picture" };

/* The part of a triangle that the picture shows, in its pixels. v: x, y, w with 0 <= x <= wide * w, 0 <= y <= high * w */
float edge_area(const float (*v)[3], float wide, float high, float near)
{
    float a[2][10][3], sum = 0;
    int n = 3, k, i, now = 0;

    memcpy(a[0], v, 9 * sizeof(float));
    for (k = 0; k < 5 && n > 2; k++) {
        const float (*in)[3] = a[now];
        float (*out)[3] = a[!now], d[10];
        int m = 0, c;

        for (i = 0; i < n; i++) {
            d[i] = k == 0 ? in[i][2] - near : k == 1 ? in[i][0] : k == 2 ? wide * in[i][2] - in[i][0] : k == 3 ? in[i][1] : high * in[i][2] - in[i][1];
        }
        for (i = 0; i < n; i++) {
            const int j = i + 1 < n ? i + 1 : 0;

            if (d[i] >= 0) {
                memcpy(out[m++], in[i], 12);
            }
            if ((d[i] >= 0) != (d[j] >= 0)) {
                const float t = d[i] / (d[i] - d[j]);

                for (c = 0; c < 3; c++) {
                    out[m][c] = in[i][c] + (in[j][c] - in[i][c]) * t;
                }
                m++;
            }
        }
        n = m, now = !now;
    }
    for (i = 1; i + 1 < n; i++) {
        const float (*p)[3] = a[now];
        const float x0 = p[0][0] / p[0][2], y0 = p[0][1] / p[0][2];

        sum += (p[i][0] / p[i][2] - x0) * (p[i + 1][1] / p[i + 1][2] - y0) - (p[i + 1][0] / p[i + 1][2] - x0) * (p[i][1] / p[i][2] - y0);
    }
    return sum / 2;
}

static struct { int count, told; float most; } s_edges[7];

static void edge_found(int kind, float area, uint32_t type, uint32_t at, const float (*v)[3])
{
    area = fabsf(area);
    if (area > s_edges[kind].most && s_edges[kind].told++ < 4) {
        host_log("EDGE picture %u: %s, %d pixels, type %x at %08x: %.0f %.0f (%.1f), %.0f %.0f (%.1f), %.0f %.0f (%.1f)\n", (unsigned)ge_frame, s_edgeKind[kind], (int)area, (unsigned)type, (unsigned)at,
                 v[0][0] / v[0][2], v[0][1] / v[0][2], v[0][2], v[1][0] / v[1][2], v[1][1] / v[1][2], v[1][2], v[2][0] / v[2][2], v[2][1] / v[2][2], v[2][2]);
    }
    s_edges[kind].count++, s_edges[kind].most = area > s_edges[kind].most ? area : s_edges[kind].most;
}

int edge_point[3]; /* x, y, each how many pictures */
static int s_edgeSkipped;

/* the picture is drawn: the depth of the point and how far away that is */
void edge_depth(void)
{
    if (edge_point[2] && ge_frame % edge_point[2] == 0) {
        int z;

        ge_wait();
        z = ((const uint16_t *)(crash_depth + DEPTH_PLACE))[edge_point[1] * 512 + edge_point[0]];
        host_log("POINT picture %u: depth %04x at the end, w %.2f; %d drawings not looked at\n", (unsigned)ge_frame, z, vu1_depth[1] / (z / gfx_depth_unit - vu1_depth[0]), s_edgeSkipped);
        s_edgeSkipped = 0;
    }
}

void edge_report(void)
{
    static uint32_t last;
    int i;

    if (ge_frame - last < 60) {
        return;
    }
    last = ge_frame;
    for (i = 0; i < 7; i++) {
        if (s_edges[i].count) {
            host_log("EDGES to picture %u: %s: %d triangles, the largest %d pixels\n", (unsigned)ge_frame, s_edgeKind[i], s_edges[i].count, (int)s_edges[i].most);
            s_edges[i].count = s_edges[i].told = 0, s_edges[i].most = 0;
        }
    }
}

/* side: 1 = its back is not drawn */
void edge_missing(int kind, const float (*v)[3], float near, int side, uint32_t at)
{
    const float area = edge_area(v, 512, 416, near);

    if (side ? area > 4 : fabsf(area) > 4) {
        edge_found(kind, area, side, at, v);
    }
}

/* ---- what the GE gets */
static float s_edgeView[12], s_edgeProjection[16], s_edgeBone[96], s_edgeWorld[12];
static int s_edgeAt[4]; /* world, view, projection, bones: the next number */

static void edge_matrix(int c, uint32_t v)
{
    union { uint32_t u; float f; } n = { v << 8 };

    switch (c) {
    case G_WORLD: s_edgeAt[0] = v; break;
    case G_VIEW: s_edgeAt[1] = v; break;
    case G_PROJECTION: s_edgeAt[2] = v; break;
    case G_BONE: s_edgeAt[3] = v; break;
    case G_WORLD + 1: s_edgeWorld[s_edgeAt[0]++ % 12] = n.f; break;
    case G_VIEW + 1: s_edgeView[s_edgeAt[1]++ % 12] = n.f; break;
    case G_PROJECTION + 1: s_edgeProjection[s_edgeAt[2]++ % 16] = n.f; break;
    case G_BONE_DATA: s_edgeBone[s_edgeAt[3]++ % 96] = n.f; break;
    }
}

static float edge_number(const uint8_t *p, int wide, int i, int weight)
{
    return wide == 3 ? ((const float *)p)[i] : wide == 2 ? (weight ? ((const uint16_t *)p)[i] : ((const int16_t *)p)[i]) / 32768.0f : (weight ? p[i] : ((const int8_t *)p)[i]) / 128.0f;
}

static void edge_times(float *to, const float *m, const float *p)
{
    const float x = p[0], y = p[1], z = p[2];
    int k;

    for (k = 0; k < 3; k++) {
        to[k] = m[k] * x + m[3 + k] * y + m[6 + k] * z + m[9 + k];
    }
}

/* x, y, z, w in the GE's clip space */
static void edge_vertex(float *to, const uint8_t *p, uint32_t type, int size, const uint32_t *morph)
{
    static const uint8_t uv[4] = { 0, 2, 4, 8 }, color[8] = { 0, 0, 0, 0, 2, 2, 2, 4 }, bytes[4] = { 0, 1, 2, 4 };
    const int w = type >> 9 & 3, weights = w ? (type >> 14 & 7) + 1 : 0, c = type >> 2 & 7, n = type >> 5 & 3, t = type >> 7 & 3, morphs = (type >> 18 & 7) + 1;
    int at = weights * bytes[w], i, k;
    float place[3] = { 0, 0, 0 }, q[3];

#define ALIGNED(unit) if (unit) at = (at + (unit) - 1) & -(unit)
    ALIGNED(uv[type & 3] / 2); at += uv[type & 3];
    ALIGNED(color[c]); at += color[c];
    ALIGNED(bytes[n]); at += bytes[n] * 3;
    ALIGNED(bytes[t]);
#undef ALIGNED
    for (i = 0; i < morphs; i++) {
        union { uint32_t u; float f; } share = { morph[i] << 8 };

        for (k = 0; k < 3; k++) {
            place[k] += edge_number(p + i * (size / morphs) + at, t, k, 0) * (morphs > 1 ? share.f : 1);
        }
    }
    if (weights) {
        float sum[3] = { 0, 0, 0 };

        for (i = 0; i < weights; i++) {
            const float share = edge_number(p, w, i, 1);

            edge_times(q, s_edgeBone + i * 12, place);
            for (k = 0; k < 3; k++) {
                sum[k] += q[k] * share;
            }
        }
        memcpy(place, sum, 12);
    }
    edge_times(q, s_edgeWorld, place);
    edge_times(place, s_edgeView, q);
    for (k = 0; k < 4; k++) {
        to[k] = s_edgeProjection[k] * place[0] + s_edgeProjection[4 + k] * place[1] + s_edgeProjection[8 + k] * place[2] + s_edgeProjection[12 + k];
    }
}

/* a triangle of clip space that covers the point, also with corners behind the camera: the point is a sum of the corners with shares >= 0 */
static void edge_covers(const float *const *c, const uint32_t *now, uint32_t type, uint32_t at, uint32_t index)
{
    const float px = (edge_point[0] + 0.5f) * 2 / SCREEN_W - 1, py = 1 - (edge_point[1] + 0.5f) * 2 / SCREEN_H;
    float s[3][2], b[3], area = 0, w, z;
    int k;

    for (k = 0; k < 3; k++) {
        const float *p = c[(k + 1) % 3], *q = c[(k + 2) % 3];

        b[k] = px * (p[1] * q[3] - p[3] * q[1]) - py * (p[0] * q[3] - p[3] * q[0]) + (p[0] * q[1] - p[1] * q[0]);
        s[k][0] = (c[k][0] / c[k][3] + 1) / 2 * SCREEN_W, s[k][1] = (1 - c[k][1] / c[k][3]) / 2 * SCREEN_H;
        area += c[k][0] * (p[1] * q[3] - p[3] * q[1]);
    }
    if (area == 0 || !(b[0] / area >= 0 && b[1] / area >= 0 && b[2] / area >= 0)) {
        return;
    }
    w = 1 / ((b[0] + b[1] + b[2]) / area);
    z = (b[0] * c[0][2] + b[1] * c[1][2] + b[2] * c[2][2]) / (b[0] * c[0][3] + b[1] * c[1][3] + b[2] * c[2][3]);
    area = -area; /* the screen's y goes down */
    host_log("POINT picture %u: type %x at %08x + %u, w %.2f, z %.5f, %s%s, texture %06x %x, blend %x %06x, test %x %06x, depth %x %x %x: %.3f %.3f (%.3f), %.3f %.3f (%.3f), %.3f %.3f (%.3f)\n",
             (unsigned)ge_frame, (unsigned)type, (unsigned)at, (unsigned)index, w, z, area > 0 ? "front" : "back", now[G_CULL] & 1 ? (now[G_FRONT] & 1 ? area < 0 : area > 0) ? " (not drawn)" : " (one side)" : "", (unsigned)now[G_TEXTURE_AT], (unsigned)now[G_TEXTURE], (unsigned)now[G_BLEND], (unsigned)now[G_BLEND_FUNC],
             (unsigned)now[G_ALPHA_TEST], (unsigned)now[G_ALPHA_FUNC], (unsigned)now[G_DEPTH_TEST], (unsigned)now[G_DEPTH_FUNC], (unsigned)now[G_DEPTH_MASK],
             s[0][0], s[0][1], c[0][3], s[1][0], s[1][1], c[1][3], s[2][0], s[2][1], c[2][3]);
    if (type == 0x19E) { /* the map's: places in the texture and colors */
        const uint32_t *v = (const uint32_t *)at + index * 5;

        host_log("  uv %08x color %08x, uv %08x color %08x, uv %08x color %08x; texture function %x, format %x, fog %x\n", (unsigned)v[0], (unsigned)v[1], (unsigned)v[5], (unsigned)v[6],
                 (unsigned)v[10], (unsigned)v[11], (unsigned)now[G_TEXTURE_FUNC], (unsigned)now[G_TEXTURE_FORMAT], (unsigned)now[G_FOG]);
        if (!(now[G_CULL] & 1) && !(now[G_DEPTH_MASK] & 1)) {
            const uint32_t *clut = (const uint32_t *)((now[G_CLUT] & 0xFFFFFF) | (now[G_CLUT + 1] & 0xF0000) << 8);

            host_log("  TEST %08x ZBUF %08x%08x ALPHA %08x, size %x, clut at %p format %x: %08x %08x %08x %08x %08x %08x %08x %08x\n", (unsigned)gs[R_TEST], (unsigned)(gs[R_ZBUF] >> 32), (unsigned)gs[R_ZBUF], (unsigned)gs[R_ALPHA],
                     (unsigned)now[G_TEXTURE_SIZE], clut, (unsigned)now[G_CLUT_FORMAT], (unsigned)clut[0], (unsigned)clut[1], (unsigned)clut[2], (unsigned)clut[3], (unsigned)clut[4], (unsigned)clut[5], (unsigned)clut[6], (unsigned)clut[7]);
        }
    }
}

static void edge_drawn(const uint32_t *now, uint32_t prim, uint32_t vertices, uint32_t indices, int size)
{
    static float (*v)[4];
    const uint32_t type = now[G_VTYPE], n = prim & 0xFFFF, kind = prim >> 16 & 7, mark = now[0] >> 16 == 0xED ? now[0] & 0xFF : 0;
    const int wide = type >> 11 & 3;
    uint32_t i, k, step = kind == GU_TRIANGLES ? 3 : 1;

    const int asked = edge_point[2] && ge_frame % edge_point[2] == 0;

    if (asked && (type >> 23 & 1 || kind < GU_TRIANGLES || kind > GU_TRIANGLE_FAN || n > 4096)) {
        s_edgeSkipped++;
        if (n > 4096 || !(now[G_DEPTH_MASK] & 1) || type >> 23 & 1) {
            host_log("POINT picture %u: not looked at: type %x at %08x, to %06x, kind %u, %u corners, texture %06x, depth %x %x %x\n", (unsigned)ge_frame, (unsigned)type, (unsigned)vertices, (unsigned)now[0x9C] & 0xFFFFFF, (unsigned)kind, (unsigned)n,
                     (unsigned)now[G_TEXTURE_AT], (unsigned)now[G_DEPTH_TEST], (unsigned)now[G_DEPTH_FUNC], (unsigned)now[G_DEPTH_MASK]);
            typedef struct { float u, v; uint32_t c; float x, y, z; } Vertex;
            if (kind != 9) { /* the corners of its first sprites */
                const Vertex *c = (const Vertex *)(vertices | 0x40000000);

                for (k = 0; k + 1 < n && k < 24; k += 2) {
                    host_log("POINT  sprite %.1f %.1f to %.1f %.1f, texture %.1f %.1f to %.1f %.1f, color %08x, z %.0f, function %x, blend %x %06x %06x %06x\n", c[k].x, c[k].y, c[k + 1].x, c[k + 1].y,
                             c[k].u, c[k].v, c[k + 1].u, c[k + 1].v, (unsigned)c[k + 1].c, c[k + 1].z, (unsigned)now[G_TEXTURE_FUNC], (unsigned)now[G_BLEND], (unsigned)now[G_BLEND_FUNC], (unsigned)now[G_BLEND_FUNC + 1], (unsigned)now[G_BLEND_FUNC + 2]);
                }
            }
        }
    }
    if ((!EDGE_NOW && !asked) || type >> 23 & 1 || kind < GU_TRIANGLES || kind > GU_TRIANGLE_FAN || n > 4096 || (!v && !(v = malloc(4096 * sizeof *v)))) {
        return;
    }
    for (i = 0; i < n; i++) {
        const uint32_t x = wide == 0 ? i : wide == 1 ? ((const uint8_t *)indices)[i] : ((const uint16_t *)indices)[i];

        edge_vertex(v[i], (const uint8_t *)vertices + x * size, type, size, now + G_MORPH);
    }
    for (i = 0; i + 2 < n; i += step) {
        const float *c[3] = { v[kind == GU_TRIANGLE_FAN ? 0 : i], v[i + 1], v[i + 2] };
        float in[3][3], area;
        int out = 0;

        if (asked) {
            edge_covers(c, now, type, vertices, i);
        }
        for (k = 0; k < 3; k++) {
            const float w = c[k][3];

            out |= c[k][2] >= -w && (fabsf(c[k][0]) * (SCREEN_W / 2) > 2048 * w || fabsf(c[k][1]) * (SCREEN_H / 2) > 2048 * w);
            in[k][0] = (c[k][0] + w) / 2 * 512, in[k][1] = (w - c[k][1]) / 2 * 416, in[k][2] = w;
        }
        if (!out && !mark) {
            continue;
        }
        area = edge_area((const float (*)[3])in, 512, 416, 0.01f);
        if (kind == GU_TRIANGLE_STRIP && i & 1) {
            area = -area;
        }
        if (now[G_CULL] & 1 ? (now[G_FRONT] & 1 ? area < 4 : area > -4) : fabsf(area) < 4) { /* its back */
            continue;
        }
        edge_found(mark, area, type, vertices, (const float (*)[3])in);
    }
}
