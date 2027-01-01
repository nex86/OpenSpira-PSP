/* A test for gfx_mem.c, only in a build with MEM_TRACE=1: every upload goes into a second GS memory at once, pixel by pixel, and in two frames
 * of 16 every texture and palette that mem_texture returns is compared with what lies there. The log says "TEST: ...". Slow. */
static uint8_t *s_refTexture;

static void test_init(void)
{
    s_ref = plan_memory("test", 5 << 20, PLAN_STAYS);
    s_refTexture = s_ref + (4 << 20);
    memset(s_ref, 0, 5 << 20);
}

static void test_upload(const uint8_t *src, int quadwords)
{
    const Layout *l;
    uint8_t *mem = s_mem;
    const int compact = s_compact;
    int i = 0, x, y, k, end, bits, n;

    transfer_registers();
    l = s_t.l;
    bits = s_t.psm == CT24 ? 24 : s_t.psm == T8H ? 8 : s_t.psm >= T4HL && s_t.psm < Z32 ? 4 : l->bits;
    n = quadwords * 128 / bits;
    n = n > s_t.total - s_t.at ? s_t.total - s_t.at : n;
    s_mem = s_ref, s_compact = 0;
    if (bits != l->bits || s_t.at % s_t.w || n % s_t.w || s_t.w & 1) {
        for (; i < n; i++) {
            put_pixel(s_t.x + (s_t.at + i) % s_t.w, s_t.y + (s_t.at + i) / s_t.w, src, i);
        }
    }
    for (y = s_t.y + s_t.at / s_t.w; i < n; y++) { /* the same, block by block */
        for (x = s_t.x; x < s_t.x + s_t.w; x = end) {
            uint8_t *b = s_mem + block_at(l, s_t.base, s_t.width, x / l->blockW, y / l->blockH) * 256;
            int in = y % l->blockH * l->blockW + x % l->blockW;

            end = (x / l->blockW + 1) * l->blockW;
            end = end < s_t.x + s_t.w ? end : s_t.x + s_t.w;
            for (; x < end; x++, i++, in++) {
                switch (bits) {
                case 32: ((uint32_t *)b)[s_pixel32[in]] = ((const uint32_t *)src)[i]; break;
                case 16: ((uint16_t *)b)[s_pixel16[in]] = ((const uint16_t *)src)[i]; break;
                case 8: b[s_pixel8[in]] = src[i]; break;
                default:
                    k = s_pixel4[in];
                    b[k >> 1] = (src[i >> 1] >> (i & 1) * 4 & 15) << (k & 1) * 4 | (b[k >> 1] & (k & 1 ? 0x0F : 0xF0));
                }
            }
        }
    }
    s_mem = mem, s_compact = compact;
}

static void test_copy(int base, int width, int psm, int x0, int y0)
{
    uint8_t *mem = s_mem;
    const int compact = s_compact;
    int x, y;

    s_mem = s_ref, s_compact = 0;
    for (y = 0; y < s_t.h; y++) {
        for (x = 0; x < s_t.w; x++) {
            uint32_t v = get_pixel(psm, base, width, x0 + x, y0 + y);

            put_pixel(s_t.x + x, s_t.y + y, (const uint8_t *)&v, 0);
        }
    }
    s_mem = mem, s_compact = compact;
}

static int decode_half(Texture *t, int clut, int base, int width, int psm, int x0, int y0);

static void test_texture(const Texture *t, uint64_t tex0, uint64_t clamp, int clut)
{
    static uint32_t compared, wrong, told, tested[TEXTURES];
    uint32_t colors[256], now = mix(ge_frame << 8 | (clut & 255), (uint32_t)tex0 & 0xFFFFF);
    uint8_t *mem = s_mem;
    const int compact = s_compact;
    Texture r = *t;
    const uint8_t *is = t->data;
    int psm = BITS(tex0, 20, 6), bytes = r.format == GU_PSM_8888 ? 4 : r.format == GU_PSM_5551 ? 2 : 1, half = r.format == GU_PSM_T4;
    int entries = layout(psm)->bits == 4 || psm >= T4HL ? 16 : 256, row = t->stride * bytes >> half, needW = t->needW >> t->half, needH = t->needH >> t->half, size = row * needH, x, y, i, bad = 0;
    Range q = range(layout(psm), BITS(tex0, 0, 14), BITS(tex0, 14, 6), 0, 0, 1 << BITS(tex0, 26, 4), 1 << BITS(tex0, 30, 4));

    if (ge_frame % 16 > 1 || size > 1 << 20 || tested[t - s_textures] == now) {
        return;
    }
    tested[t - s_textures] = now;
    need(q);
    for (i = q.lo; i <= q.hi && !reads_high(psm) && psm != CT24; i++) { /* it reaches over textures in the words' highest bytes: known not to follow these */
        if (number(LOW, i) != number(HIGH, i)) {
            return;
        }
    }
    s_mem = s_ref, s_compact = 0, s_raw = 1;
    r.data = s_refTexture;
    memset(r.data, 0, 1 << 20);
    if (t->half) { /* its bytes depend on the palette it was made with: compared are two that are made with this one */
        r.data += 512 << 10;
        s_mem = mem, s_compact = compact, s_raw = 0;
        decode_half(&r, clut, BITS(tex0, 0, 14), BITS(tex0, 14, 6), psm, BITS(t->region, 0, 10), BITS(t->region, 10, 10));
        is = r.data;
        r.data = s_refTexture;
        s_mem = s_ref, s_compact = 0, s_raw = 1;
        decode_half(&r, clut, BITS(tex0, 0, 14), BITS(tex0, 14, 6), psm, BITS(t->region, 0, 10), BITS(t->region, 10, 10));
    } else {
        decode(&r, BITS(tex0, 0, 14), BITS(tex0, 14, 6), psm, BITS(t->region, 0, 10), BITS(t->region, 10, 10), 1);
    }
    if (clut >= 0) {
        read_clut(colors, tex0, entries);
    }
    s_mem = mem, s_compact = compact, s_raw = 0;
    for (y = 0; y < needH; y++) {
        for (x = 0; x < needW * bytes >> half; x++) {
            i = (y >> 3) * row * 8 + (x >> 4) * 128 + (y & 7) * 16 + (x & 15);
            bad += r.data[i] != is[i];
        }
    }
    i = clut >= 0 && memcmp(colors, s_clut[clut], entries * 4);
    wrong += bad || i;
    if ((bad || i) && told++ < 60) {
        host_log("TEST: frame %u, texture %08x%08x clamp %x%08x, %d x %d: %d of %d bytes are wrong, palette %s\n", (unsigned)ge_frame, (unsigned)(tex0 >> 32), (unsigned)tex0,
                 (unsigned)(clamp >> 32), (unsigned)clamp, t->w, t->h, bad, size, i ? "wrong" : "right");
    }
    if (++compared % 500 == 0) {
        host_log("TEST: %u textures compared, %u wrong, frame %u\n", (unsigned)compared, (unsigned)wrong, (unsigned)ge_frame);
    }
}

/* are the pixels of each block where its number says? */
static void test_blocks(void)
{
    static uint32_t compared, wrong, gone, told;
    static uint8_t block[256] __attribute__((aligned(64)));
    int b;

    if (ge_frame % 31) { /* odd and even ones */
        return;
    }
    for (b = 0; b < BLOCKS; b++) {
        const uint8_t *from = block_mem(b);
        const uint32_t is = state(b);

        if (s_in[b] != is) {
            const Upload *u = waiting(b, is, &from);

            if (!u) {
                gone++;
                if (told++ < 60) {
                    host_log("TEST: frame %u, block %x: its pixels are gone\n", (unsigned)ge_frame, b);
                }
                continue;
            }
            memset(block, 0, 256);
            copy_block(u->a.psm, block, from, u->stride);
            from = block;
        }
        compared++;
        if (memcmp(from, s_ref + b * 256, 256)) {
            wrong++;
            if (told++ < 60) {
                host_log("TEST: frame %u, block %x: %s pixels are wrong\n", (unsigned)ge_frame, b, from == block ? "waiting" : "its");
            }
        }
    }
    host_log("TEST: %u blocks compared, %u wrong, %u gone, frame %u\n", (unsigned)compared, (unsigned)wrong, (unsigned)gone, (unsigned)ge_frame);
}

static void test_colors(const uint32_t *colors, uint64_t tex0)
{
    static uint32_t compared, wrong;
    uint8_t *mem = s_mem;
    const int compact = s_compact;
    uint32_t c[16];

    s_mem = s_ref, s_compact = 0;
    read_clut(c, tex0, 16);
    s_mem = mem, s_compact = compact;
    wrong += memcmp(c, colors, 64) != 0;
    if (++compared % 200 == 0) {
        host_log("TEST: %u text palettes compared, %u wrong, frame %u\n", (unsigned)compared, (unsigned)wrong, (unsigned)ge_frame);
    }
}
