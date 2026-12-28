/* -DGE_CHECK, for an emulator: looks at every command before the GE gets it. An emulator draws with nonsense, or leaves it out; the GE of a PSP stops at some of it for good. */
static int is_memory(uint32_t a, uint32_t size)
{
    a &= 0x0FFFFFFF;
    return (a >= 0x08800000 && a + size <= 0x0C000000) || (a >= 0x04000000 && a + size <= 0x04400000);
}

static void wrong(const char *what, const uint32_t *at, uint32_t a, uint32_t b)
{
    static int told;
    static const char *said[64];
    static int count[64];
    int i;

    for (i = 0; i < 63 && said[i] && said[i] != what; i++) {
    }
    said[i] = what;
    if (count[i]++ < 6 && told++ < 200) {
        host_log("GE check, picture %u: %s, %08x %08x; list %08x: %08x %08x [%08x] %08x\n", (unsigned)ge_frame, what, (unsigned)a, (unsigned)b, (unsigned)at, (unsigned)at[-2], (unsigned)at[-1],
                 (unsigned)at[0], (unsigned)at[1]);
    }
}

static int vertex_bytes(uint32_t t, uint32_t *unitOf)
{
    static const uint8_t uv[4] = { 0, 2, 4, 8 }, color[8] = { 0, 0, 0, 0, 2, 2, 2, 4 }, three[4] = { 0, 3, 6, 12 }, weight[4] = { 0, 1, 2, 4 };
    const int c = t >> 2 & 7, w = t >> 9 & 3, weights = (t >> 14 & 7) + 1;
    const int unit[5] = { weight[w], uv[t & 3] / 2, color[c], three[t >> 5 & 3] / 3, three[t >> 7 & 3] / 3 }, size[5] = { weight[w] * weights, uv[t & 3], color[c], three[t >> 5 & 3], three[t >> 7 & 3] };
    int i, n = 0, most = 1;

    for (i = 0; i < 5; i++) {
        if (unit[i]) {
            n = (n + unit[i] - 1) & -unit[i], n += size[i];
            most = unit[i] > most ? unit[i] : most;
        }
    }
    *unitOf = most;
    return ((n + most - 1) & -most) * ((t >> 18 & 7) + 1);
}

static void ge_check(const uint32_t *p, const uint32_t *end, int called)
{
    static uint32_t now[256], vertices, indices;

    for (; p < end; p++) {
        const int c = *p >> 24;
        const uint32_t v = *p & 0xFFFFFF, high = (now[G_BASE] & 0x0F0000) << 8;

        now[c] = v;
#ifdef EDGE_CHECK
        edge_matrix(c, v);
#endif
        switch (c) {
        case G_VADDR: vertices = high | v; break;
        case G_IADDR: indices = high | v; break;
        case 0x08: /* go on elsewhere: over vertices in the list */
            if ((high | v) <= (uint32_t)p || (high | v) > (uint32_t)end) {
                wrong("a jump", p, high | v, 0);
                return;
            }
            p = (const uint32_t *)(high | v) - 1;
            break;
        case G_CALL: {
            const uint32_t *q = (const uint32_t *)(high | v);

            if (called || !is_memory(high | v, 4)) {
                wrong("a call of a list", p, high | v, called);
                break;
            }
            ge_check(q, q + 0x4000, 1);
            break;
        }
        case G_RETURN:
            if (called) {
                return;
            }
            break;
        case G_PRIM: {
            const uint32_t type = now[G_VTYPE], n = v & 0xFFFF;
            uint32_t unit, size = vertex_bytes(type, &unit), most = n, k, least = 0;
            int i;

            if (n) {
                if (!(type >> 7 & 3) || size == 0) {
                    wrong("vertices without a place", p, type, n);
                }
                if (type >> 11 & 3) {
                    const int wide = type >> 11 & 3;

                    if (!is_memory(indices, n * (wide == 1 ? 1 : 2)) || (wide == 2 && indices & 1) || wide == 3) {
                        wrong("the indices' address", p, indices, type);
                        break;
                    }
                    for (most = 0, least = ~0u, k = 0; k < n; k++) {
                        const uint32_t x = wide == 1 ? ((const uint8_t *)indices)[k] : ((const uint16_t *)indices)[k];

                        most = x + 1 > most ? x + 1 : most, least = x < least ? x : least;
                    }
                    indices += n * wide;
                }
                if (!is_memory(vertices + least * size, (most - least) * size) || vertices & (unit - 1)) {
                    wrong("the vertices' address", p, vertices, type);
                } else if ((type >> 7 & 3) == 3 && !(type >> 18 & 7)) { /* places as floats, at the end of the vertex */
                    for (k = least; k < most; k++) {
                        const uint32_t *q = (const uint32_t *)(vertices + (k + 1) * size - 12);

                        for (i = 0; i < 3; i++) {
                            if ((q[i] >> 23 & 255) >= 127 + (i == 2 ? 32 : 20)) { /* z may be the GS's own depth */
                                wrong("a place far away", p, q[i], vertices + k * size);
                                k = most;
                                break;
                            }
                        }
                    }
                }
#ifdef EDGE_CHECK
                edge_drawn(now, v, vertices, indices - (type >> 11 & 3 ? n * (type >> 11 & 3) : 0), size);
#endif
                if (!(type >> 11 & 3)) {
                    vertices += n * size;
                }
                if (now[G_TEXTURE] & 1) {
                    const int levels = now[G_TEXTURE_MODE] >> 16 & 7, format = now[G_TEXTURE_FORMAT] & 15;

                    for (i = 0; i <= levels; i++) {
                        const uint32_t a = now[G_TEXTURE_AT + i] | (now[G_TEXTURE_WIDTH + i] & 0x0F0000) << 8, stride = now[G_TEXTURE_WIDTH + i] & 0xFFFF, w = now[G_TEXTURE_SIZE + i] & 15, h = now[G_TEXTURE_SIZE + i] >> 8 & 15;
                        const uint32_t bits = format == 4 ? 4 : format == 5 ? 8 : format == 3 ? 32 : 16;

                        if (a & 15 || !stride || stride > 1024 || w > 9 || h > 9 || !is_memory(a, (a >> 24 & 15) == 4 ? 16 : (stride * bits / 8) << h)) /* a picture may be lower than the 2^h */ {
                            wrong("a texture", p, a, stride << 16 | w << 8 | h << 4 | i);
                        }
                    }
                }
            }
            break;
        }
        case G_CLUT_LOAD:
            if (!is_memory(now[G_CLUT] | (now[G_CLUT + 1] & 0x0F0000) << 8, v * 32) || now[G_CLUT] & 15 || v > 32) {
                wrong("colors", p, now[G_CLUT], v);
            }
            break;
        default:
            if ((c >= G_TEXTURE_SCALE && c < G_TEXTURE_OFFSET + 2) || c == G_FOG_END || c == G_FOG_SLOPE || (c >= G_MORPH && c < G_MORPH + 8) || c == G_WORLD + 1 || c == G_VIEW + 1 || c == G_PROJECTION + 1
                || (c >= 0x42 && c < 0x48)) {
                const int e = v >> 15 & 255;

                if (e == 255) {
                    wrong("a number that is none", p, c, v);
                } else if (e >= 127 + (c >= G_TEXTURE_SCALE && c < G_TEXTURE_OFFSET + 2 ? 12 : 26)) {
                    wrong("a large number", p, c, v);
                }
            }
        }
    }
}
