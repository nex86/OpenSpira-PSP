/* The GE: display lists written by hand. The screen's picture is at 0, the drawings go to 0x88000 (512 x 272), depth to 0x110000, textures lie behind 0x154000 or in RAM. */
#define TARGET 0x088000u
#define DEPTH 0x110000u
#define TEXTURES 0x154000u
#define RAM_TEXTURES (s_big + (4 << 20))
#define RAM_VERTICES (s_big + (5 << 20))
#define LIST ((uint32_t *)UNCACHED(s_big + (3 << 20)))
#define G(command, value) (*s_p++ = (uint32_t)(command) << 24 | ((uint32_t)(value) & 0xffffff))
static uint32_t *s_p;

enum { T_NONE = -1, T_5650 = 0, T_5551, T_4444, T_8888, T_4, T_8 };
enum { BLEND = 1, DEPTH_WRITE = 2, DEPTH_TEST = 4, DEPTH_FAIL = 8, ALPHA_FAIL = 16, CLEAR = 32, MODULATE = 64, FLUSHES = 128, TRANSFORM = 256, MASKED = 512 };

static uint32_t f24(float f) { union { float f; uint32_t u; } v = { f }; return v.u >> 8; }
static uint32_t place(const void *p) { return (uint32_t)(uintptr_t)p & 0x0fffffff; }

static void state(int target, int flags)
{
    s_p = LIST;
    G(0x10, 0); /* base */
    G(0x13, 0); /* offset */
    G(0x9C, TARGET), G(0x9D, 0x040000 | 512), G(0xD2, target);
    G(0x9E, DEPTH), G(0x9F, 0x040000 | 512);
    G(0x15, 0), G(0x16, 271 << 10 | 479), G(0xD4, 0), G(0xD5, 271 << 10 | 479);
    G(0x4C, (2048 - 240) << 4), G(0x4D, (2048 - 136) << 4);
    G(0x42, f24(240)), G(0x43, f24(-136)), G(0x44, f24(-32767)), G(0x45, f24(2048)), G(0x46, f24(2048)), G(0x47, f24(32767));
    G(0xD6, 0), G(0xD7, 65535);
    G(0x17, 0), G(0x18, 0), G(0x19, 0), G(0x1A, 0), G(0x1B, 0), G(0x1C, 0), G(0x1D, 0), G(0x1E, 0), G(0x1F, 0), G(0x20, 0), G(0x21, 0), G(0x22, 0), G(0x23, 0), G(0x24, 0), G(0x25, 0),
        G(0x26, 0), G(0x27, 0), G(0x28, 0);
    G(0x50, 1); /* gouraud */
    G(0x55, 0xffffff), G(0x58, 0xff);
    G(0x53, 0);
    G(0xE7, !(flags & DEPTH_WRITE)), G(0xE8, 0), G(0xE9, 0);
    G(0xD3, 0);
    G(0x48, f24(1)), G(0x49, f24(1)), G(0x4A, 0), G(0x4B, 0);
    G(0xC0, 0), G(0xC8, 0);
    G(0x3A, 0);
    for (int i = 0; i < 12; i++)
        G(0x3B, f24(i % 4 == 0 ? 1 : 0));
    G(0x3C, 0);
    for (int i = 0; i < 12; i++)
        G(0x3D, f24(i % 4 == 0 ? 1 : 0));
    G(0x3E, 0);
    for (int i = 0; i < 16; i++) /* positions are pixels, 0,0 in the corner; depth 0..65535 */
        G(0x3F, f24(i == 0 ? 1 / 240.0f : i == 5 ? -1 / 136.0f : i == 10 ? -1 / 32768.0f : i == 12 ? -1 : i == 13 ? 1 : i == 14 ? 1 : i == 15 ? 1 : 0));
    if (flags & BLEND)
        G(0x21, 1), G(0xDF, 0x32);
    if (flags & (DEPTH_TEST | DEPTH_FAIL))
        G(0x23, 1), G(0xDE, flags & DEPTH_FAIL ? 0 : 7);
    else if (flags & DEPTH_WRITE)
        G(0x23, 1), G(0xDE, 1);
    if (flags & ALPHA_FAIL)
        G(0x22, 1), G(0xDB, 0xff0000);
    if (flags & MASKED)
        G(0xE8, 0xffffff), G(0xE9, 0xff);
}

static void texture(int format, int swizzled, int ram, int linear, int flags)
{
    uint32_t at = ram ? place(RAM_TEXTURES) : VRAM + TEXTURES, clut = place(RAM_TEXTURES + (512 << 10));

    if (format < 0)
        return;
    G(0x1E, 1);
    G(0xC2, swizzled), G(0xC3, format), G(0xC6, linear * 0x101), G(0xC7, 0), G(0xC9, flags & MODULATE ? 0x100 : 0x103), G(0xCA, 0);
    G(0xA0, at), G(0xA8, (at >> 8 & 0xff0000) | 256), G(0xB8, 0x0808);
    if (format >= T_4)
        G(0xB0, clut), G(0xB1, clut >> 8 & 0xf0000), G(0xC5, 0x00ff03), G(0xC4, format == T_4 ? 2 : 32);
    G(0xCB, 0);
}

static int s_id;
static uint32_t start(void)
{
    uint32_t t;

    G(0x0F, 0), G(0x0C, 0);
    __asm__ volatile("sync");
    t = now();
    s_id = sceGeListEnQueue(LIST, NULL, -1, NULL);
    return t;
}

static float finish(uint32_t t)
{
    sceGeDrawSync(0);
    return (float)(now() - t);
}

static uint32_t picture(void) { return crc(0, (void *)(VRAM + 0x40000000 + TARGET), 512 * 272 * 4); }
static void wipe(void) { memset((void *)(VRAM + 0x40000000 + TARGET), 0, 0x88000 + 0x44000); }

/* the whole screen in strips "width" wide */
typedef struct { int16_t u, v; uint32_t color; int16_t x, y, z, pad; } Vertex; /* 16 bytes */
typedef struct { float u, v; uint32_t color; float x, y, z; } VertexF;
#define V_THROUGH 0x80011E /* 16 bit texture coordinates, colour 8888, 16 bit position */
#define V_FLOAT 0x00019F
static int screen(Vertex *v, int width, float scale)
{
    int x, n = 0;

    for (x = 0; x < 480; x += width, n += 2) {
        v[n] = (Vertex) { x * scale, 0, 0x80808080, x, 0, 100, 0 };
        v[n + 1] = (Vertex) { (x + width) * scale, 272 * scale, 0x80ffffff, x + width, 272, 100, 0 };
    }
    return n;
}

typedef struct { const char *name; int8_t format; uint8_t swizzled, ram, linear; float scale; int16_t width, flags; uint8_t target; } Fill;
static const Fill fills[] = {
    { "fill.8888", T_NONE, 0, 0, 0, 1, 480, 0, 3 },
    { "fill.5650", T_NONE, 0, 0, 0, 1, 480, 0, 0 },
    { "fill.8888.w32", T_NONE, 0, 0, 0, 1, 32, 0, 3 },
    { "fill.8888.blend", T_NONE, 0, 0, 0, 1, 480, BLEND, 3 },
    { "fill.5650.blend", T_NONE, 0, 0, 0, 1, 480, BLEND, 0 },
    { "fill.8888.depth", T_NONE, 0, 0, 0, 1, 480, DEPTH_WRITE | DEPTH_TEST, 3 },
    { "fill.8888.depth_test", T_NONE, 0, 0, 0, 1, 480, DEPTH_TEST, 3 },
    { "fill.8888.depth_fail", T_NONE, 0, 0, 0, 1, 480, DEPTH_FAIL, 3 },
    { "fill.clear", T_NONE, 0, 0, 0, 1, 480, CLEAR, 3 },
    { "fill.masked", T_NONE, 0, 0, 0, 1, 480, MASKED, 3 },
#define ALL(f, name) \
    { "tex." name ".vram.swz", f, 1, 0, 0, 1, 480, 0, 3 }, { "tex." name ".vram.lin", f, 0, 0, 0, 1, 480, 0, 3 }, { "tex." name ".ram.swz", f, 1, 1, 0, 1, 480, 0, 3 }, \
    { "tex." name ".ram.lin", f, 0, 1, 0, 1, 480, 0, 3 }
    ALL(T_4, "4"), ALL(T_8, "8"), ALL(T_5650, "16"), ALL(T_8888, "32"),
#define SCALED(f, name) \
    { "scale." name ".half.near", f, 1, 1, 0, 0.5f, 480, 0, 3 }, { "scale." name ".half.linear", f, 1, 1, 1, 0.5f, 480, 0, 3 }, { "scale." name ".1.linear", f, 1, 1, 1, 1, 480, 0, 3 }, \
    { "scale." name ".2.near", f, 1, 1, 0, 2, 480, 0, 3 }, { "scale." name ".2.linear", f, 1, 1, 1, 2, 480, 0, 3 }, { "scale." name ".4.near", f, 1, 1, 0, 4, 480, 0, 3 }, \
    { "scale." name ".4.linear", f, 1, 1, 1, 4, 480, 0, 3 }, { "scale." name ".half.linear.vram", f, 1, 0, 1, 0.5f, 480, 0, 3 }, { "scale." name ".2.linear.vram", f, 1, 0, 1, 2, 480, 0, 3 }
    SCALED(T_8, "8"), SCALED(T_8888, "32"),
    { "strip.8.ram.16", T_8, 1, 1, 0, 1, 16, 0, 3 },
    { "strip.8.ram.32", T_8, 1, 1, 0, 1, 32, 0, 3 },
    { "strip.32.ram.8", T_8888, 1, 1, 0, 1, 8, 0, 3 },
    { "strip.32.ram.32", T_8888, 1, 1, 0, 1, 32, 0, 3 },
    { "strip.32.ram.64", T_8888, 1, 1, 0, 1, 64, 0, 3 },
    { "strip.32.ram.lin.64", T_8888, 0, 1, 0, 1, 64, 0, 3 },
    { "hidden.32.ram", T_8888, 1, 1, 0, 1, 480, DEPTH_FAIL, 3 },
    { "hidden.8.ram", T_8, 1, 1, 0, 1, 480, DEPTH_FAIL, 3 },
    { "alpha_fail.8.ram", T_8, 1, 1, 0, 1, 480, ALPHA_FAIL, 3 },
    { "usual.8.ram", T_8, 1, 1, 1, 0.5f, 32, BLEND | DEPTH_TEST | DEPTH_WRITE | MODULATE, 3 }, /* as the game draws */
    { "usual.8.vram", T_8, 1, 0, 1, 0.5f, 32, BLEND | DEPTH_TEST | DEPTH_WRITE | MODULATE, 3 },
    { "usual.8.ram.5650", T_8, 1, 1, 1, 0.5f, 32, BLEND | DEPTH_TEST | DEPTH_WRITE | MODULATE, 0 },
};
#define FILLS (sizeof fills / sizeof *fills)

static void fill_list(const Fill *f, int passes)
{
    Vertex *v = UNCACHED(RAM_VERTICES);
    int n = screen(v, f->width, f->scale);

    state(f->target, f->flags);
    texture(f->format, f->swizzled, f->ram, f->linear, f->flags);
    if (f->flags & CLEAR)
        G(0xD3, 0x701);
    G(0x12, V_THROUGH);
    while (passes--)
        G(0x10, place(v) >> 8 & 0xf0000), G(0x01, place(v)), G(0x04, 6 << 16 | n);
}

static void textures(void) /* the same bytes in both places, noise with some order */
{
    uint32_t i, *p = (uint32_t *)RAM_TEXTURES;

    for (i = 0; i < (256 << 10) / 4; i++)
        p[i] = (i * 0x01030507u) ^ (i >> 5) * 0x11223344u;
    for (i = 0; i < 256; i++)
        p[(512 << 10) / 4 + i] = i * 0x010203u | (i | 1) << 24;
    memcpy((void *)(VRAM + TEXTURES), p, 256 << 10);
    clean();
}

/* small triangles: "size" pixels wide and high */
enum { TINY_FLOAT, TINY_THROUGH, TINY_INDEXED, TINY_STRIP, TINY_SHORT };
static int tiny(int kind, int size, int count, float dx, int turned)
{
    VertexF *f = UNCACHED(RAM_VERTICES);
    Vertex *v = (Vertex *)f;
    int i, k, x = 0, y = 0;

    if (kind == TINY_STRIP) { /* bands of "size" high, a new strip for each */
        for (i = 0; i < count; i++) {
            f[i] = (VertexF) { x / 256.0f, y / 256.0f, 0xff000000 + i * 0x10305, x + dx, y + (i & 1) * size, 100 };
            x = (x + size) % (480 - size);
            y = x < size ? (y + size) % (272 - size) : y;
        }
        return 24;
    }
    for (i = 0; i + 2 < count; i += 3) {
        for (k = 0; k < 3; k++) {
            int kk = turned ? 2 - k : k, px = x + (kk == 1 ? size : 0), py = y + (kk == 2 ? size : 0);

            if (kind == TINY_THROUGH || kind == TINY_SHORT)
                v[i + k] = (Vertex) { px, py, 0xff000000 + i * 0x10305, px + dx, py, 100, 0 };
            else
                f[i + k] = (VertexF) { px / 256.0f, py / 256.0f, 0xff000000 + i * 0x10305, px + dx, py, 100 };
        }
        x += size + 1;
        if (x + size > 479)
            x = 0, y = (y + size + 1) % (271 - size);
    }
    return kind == TINY_THROUGH ? 16 : 24;
}

static float once(void) { return finish(start()); }

static void ge(void)
{
    static const uint8_t sprite[] = { 1, 2, 4, 8, 16, 32, 64 };
    float a, b;
    uint32_t sum, *list;
    int i, k, n;

    textures();
    wipe();
    s_p = LIST;
    for (i = 0, a = 0; i < 50; i++) {
        s_p = LIST;
        a += once();
    }
    result("us", a / 50, 0, "ge.empty_list");
    for (i = 0; i < (int)FILLS; i++) {
        wipe();
        fill_list(&fills[i], 1);
        once();
        sum = picture();
        fill_list(&fills[i], 1);
        a = once();
        fill_list(&fills[i], 4);
        b = once();
        result("us/screen", (b - a) / 3, sum, "ge.%s", fills[i].name);
    }
    /* what a command costs */
#define COMMANDS(what, count, body) state(3, 0), texture(T_8, 1, 1, 0, 0), a = (s_p[0] = 0x0F000000, 0), a = once(), state(3, 0), texture(T_8, 1, 1, 0, 0); \
    for (i = 0; i < (count); i++) { body; } b = once(), result("cycles", (b - a) * s_mhz / (count), 0, "ge.cmd." what)
    COMMANDS("nop", 20000, G(0, 0));
    COMMANDS("state", 20000, G(0x55, i));
    COMMANDS("texaddr", 10000, G(0xA0, place(RAM_TEXTURES)));
    COMMANDS("texflush", 10000, G(0xCB, 0));
    COMMANDS("matrix", 1000, G(0x3A, 0); for (k = 0; k < 12; k++) G(0x3B, f24(k % 4 == 0)));
    COMMANDS("clut_256", 400, G(0xC4, 32));
    COMMANDS("clut_16", 2000, G(0xC4, 2));
    n = 2000;
    state(3, 0);
    list = s_p + 16 + n * 3;
    *(uint32_t *)list = 0x0B000000; /* RET */
    for (i = 0; i < n; i++)
        G(0x10, place(list) >> 8 & 0xf0000), G(0x0A, place(list));
    a = once();
    result("cycles", a * s_mhz / n, 0, "ge.cmd.call_and_return");
    state(3, 0);
    for (i = 0; i < 1000; i++) {
        uint32_t to = place(s_p + 3); /* over a word that is never read */

        G(0x10, to >> 8 & 0xf0000), G(0x08, to), G(0, 0);
    }
    a = once();
    result("cycles", a * s_mhz / 1000, 0, "ge.cmd.jump");
    /* vertices and small triangles */
    static const struct { const char *name; uint8_t kind, size; int8_t format; float dx; uint8_t turned, cull; } t[] = {
        { "v.float.1", TINY_FLOAT, 1, T_NONE, 0, 0, 0 }, { "v.float.tex.1", TINY_FLOAT, 1, T_8, 0, 0, 0 }, { "v.through.1", TINY_THROUGH, 1, T_NONE, 0, 0, 0 },
        { "v.float.away", TINY_FLOAT, 4, T_NONE, 900, 0, 0 }, { "v.float.outside", TINY_FLOAT, 4, T_NONE, 3000, 0, 0 }, { "v.float.turned", TINY_FLOAT, 4, T_NONE, 0, 1, 1 },
        { "v.float.4", TINY_FLOAT, 4, T_NONE, 0, 0, 0 }, { "v.float.8", TINY_FLOAT, 8, T_NONE, 0, 0, 0 }, { "v.float.16", TINY_FLOAT, 16, T_NONE, 0, 0, 0 }, { "v.float.32", TINY_FLOAT, 32, T_NONE, 0, 0, 0 },
        { "v.float.tex.4", TINY_FLOAT, 4, T_8, 0, 0, 0 }, { "v.float.tex.8", TINY_FLOAT, 8, T_8, 0, 0, 0 }, { "v.float.tex.16", TINY_FLOAT, 16, T_8, 0, 0, 0 }, { "v.float.tex.32", TINY_FLOAT, 32, T_8, 0, 0, 0 },
        { "v.strip.4", TINY_STRIP, 4, T_NONE, 0, 0, 0 }, { "v.strip.tex.8", TINY_STRIP, 8, T_8, 0, 0, 0 }, { "v.indexed.4", TINY_INDEXED, 4, T_NONE, 0, 0, 0 },
    };
    for (k = 0; k < (int)(sizeof t / sizeof *t); k++) {
        uint16_t *index = UNCACHED(RAM_VERTICES + (512 << 10));
        int size;

        n = t[k].size >= 16 ? 1200 : 6000;
        size = tiny(t[k].kind, t[k].size, n, t[k].dx, t[k].turned);
        for (i = 0; i < n; i++)
            index[i] = i;
        wipe();
        state(3, 0);
        texture(t[k].format, 1, 1, 0, 0);
        if (t[k].cull)
            G(0x1D, 1), G(0x9B, 0);
        G(0x12, t[k].kind == TINY_THROUGH ? V_THROUGH : V_FLOAT | (t[k].kind == TINY_INDEXED ? 0x1000 : 0));
        a = once();
        s_p -= 2;
        G(0x10, place(RAM_VERTICES) >> 8 & 0xf0000), G(0x01, place(RAM_VERTICES));
        if (t[k].kind == TINY_INDEXED)
            G(0x02, place(index));
        G(0x04, (t[k].kind == TINY_STRIP ? 4 : 3) << 16 | n);
        (void)size;
        b = once();
        result("cycles/vertex", (b - a) * s_mhz / n, picture(), "ge.%s", t[k].name);
    }
    for (k = 0; k < (int)sizeof sprite; k++) {
        Vertex *v = UNCACHED(RAM_VERTICES);
        int x = 0, y = 0, s = sprite[k];

        n = s >= 32 ? 200 : 2000;
        for (i = 0; i < n; i++) {
            v[2 * i] = (Vertex) { x, y, 0xffffffff, x, y, 100, 0 };
            v[2 * i + 1] = (Vertex) { x + s, y + s, 0xffffffff, x + s, y + s, 100, 0 };
            x += s;
            if (x + s > 480)
                x = 0, y = (y + s) % (272 - s);
        }
        state(3, 0);
        texture(T_8, 1, 1, 0, 0);
        G(0x12, V_THROUGH);
        a = once();
        s_p -= 2;
        G(0x10, place(v) >> 8 & 0xf0000), G(0x01, place(v)), G(0x04, 6 << 16 | (n * 2));
        b = once();
        result("cycles/sprite", (b - a) * s_mhz / n, 0, "ge.sprite.%d", s);
    }
    /* copies by the GE */
    for (k = 0; k < 4; k++) {
        static const char *const names[] = { "ram_vram", "vram_ram", "vram_vram", "ram_ram" };
        uint32_t from = k == 0 || k == 3 ? place(RAM_TEXTURES) : VRAM + TEXTURES, to = k == 0 || k == 2 ? VRAM + TEXTURES + 0x40000 : place(s_big + (1 << 20));

        for (int small = 0; small < 2; small++) {
            int w = small ? 32 : 256;

            state(3, 0);
            a = once();
            s_p -= 2;
            for (i = 0; i < (small ? 64 : 4); i++)
                G(0xB2, from), G(0xB3, (from >> 8 & 0xff0000) | 256), G(0xB4, to), G(0xB5, (to >> 8 & 0xff0000) | 256), G(0xEB, 0), G(0xEC, 0), G(0xEE, (w - 1) << 10 | (w - 1)), G(0xEA, 1);
            b = once();
            clean();
            result("cycles/64B", (b - a) * s_mhz * 64 / ((small ? 64 : 4) * w * w * 4), crc(0, UNCACHED(to), 1024 * 32), "ge.copy.%s.%d", names[k], w);
        }
    }
}

/* ---------------------------------------------------------------- the CPU at work while the GE or DMA are */

/* a texture's lines from the cached memory to the GE's */
static void w_upload(int n)
{
    static uint32_t at;

    for (; n > 0; n--, at = (at + 64) & 0x3ffff)
        __asm__ volatile(".set push\n.set noreorder\nlv.q C000,0(%0)\nlv.q C010,16(%0)\nlv.q C020,32(%0)\nlv.q C030,48(%0)\n"
                         "sv.q C000,0(%1),wb\nsv.q C010,16(%1),wb\nsv.q C020,32(%1),wb\nsv.q C030,48(%1),wb\n.set pop" : : "r"(s_big + (2 << 20) + at), "r"(s_at + (at & 0xffff)) : "memory");
}

typedef struct { const char *name; void (*run)(int); int n; uint32_t at, size, lines; float per; } Work;
static const Work work[] = {
    { "calculating", c_add, 300, 0, 0, 0, 32 },
    { "ram_miss", chase, 16, 0, 0, 1024, 32 },
    { "ram_uncached", chase, 16, 0x40000000, 0, 1024, 32 },
    { "vram_miss", chase, 16, VRAM + 0x194000, 0, 1024, 32 },
    { "vram_uncached", chase, 16, 0x40000000 + VRAM + 0x194000, 0, 1024, 32 },
    { "pad_uncached", chase, 40, 0x40000000 + SCRATCH, 0, 256, 32 },
    { "ram_write", w_sw, 256, 1, 262144, 0, 1 },
    { "vram_write_uncached", w_sw, 128, 0x40000000 + VRAM + 0x194000, 65536, 0, 1 },
    { "ram_write_uncached", w_sw, 128, 0x40000001, 65536, 0, 1 },
    { "ram_miss_50", chase_50, 8, 0, 0, 1024, 32 },
    { "ram_miss_150", chase_150, 8, 0, 0, 1024, 16 },
    { "ram_miss_400", chase_400, 8, 0, 0, 1024, 8 },
    { "vram_miss_150", chase_150, 8, VRAM + 0x194000, 0, 1024, 16 },
    { "upload", w_upload, 128, 0x40000000 + VRAM + 0x194000, 65536, 0, 1 },
};

#define WORKS (int)(sizeof work / sizeof *work)

/* prepares it; the lists may use the same registers and memory */
static void work_begin(const Work *w)
{
    uint32_t at = w->at;

    if (at < 2 || (at & ~1u) == 0x40000000)
        at = (uint32_t)(uintptr_t)s_big | (at & 0x40000000);
    if (w->lines)
        ring((uint8_t *)at, w->lines, 64, 1);
    s_at = (uint8_t *)at;
    s_size = w->size ? w->size : 65536;
    clean();
    w->run(w->n);
}

/* the work while the list at s_p is drawn, which alone takes so many microseconds */
static void work_while_drawing(const Work *w, float alone, const char *name)
{
    uint32_t t, first, last;
    int rounds, busy = 0;

    t = start();
    for (first = last = now(), rounds = 0; rounds < 20000; rounds++) {
        w->run(w->n);
        if (sceGeListSync(s_id, 1) == 0)
            break;
        last = now();
        busy++;
    }
    t = now() - t;
    sceGeDrawSync(0);
    if (busy > 1)
        result("cycles", (float)(last - first) * s_mhz / (busy * w->n * w->per), 0, "with.%s.cpu.%s", name, w->name);
    result("ratio", t / alone, 0, "with.%s.time.%s", name, w->name);
}

static volatile int s_copying;
static uint32_t s_copyTime;
static int copier(SceSize size, void *args)
{
    uint32_t t = now();
    int i;

    (void)size;
    for (i = 0; i < 16; i++)
        sceDmacMemcpy(*(int *)args ? (void *)(VRAM + 0x198000) : s_big + (1 << 20), s_big + (512 << 10), 262144);
    s_copyTime = now() - t;
    s_copying = 0;
    return 0;
}

static void together(void)
{
    static const char *const names[] = { "fill.8888", "tex.8.ram.swz", "tex.32.ram.swz", "tex.32.vram.swz", "scale.8.4.near", "usual.8.ram", "usual.8.vram" };
    int g, w;
    unsigned i;

    textures();
    for (g = 0; g < 9; g++) { /* 7 lists for the GE, 2 kinds of DMA */
        int passes = 1, to = g == 8, id = 0;
        float alone;
        const Fill *f = fills;

        if (g < 7) {
            for (i = 0; i < FILLS; i++)
                if (!strcmp(fills[i].name, names[g]))
                    f = &fills[i];
            fill_list(f, 1);
            once();
            fill_list(f, 1);
            alone = once();
            passes = 6000 / (alone > 1 ? alone : 1);
            passes = passes < 1 ? 1 : passes > 200 ? 200 : passes;
            fill_list(f, passes);
            alone = once();
        } else {
            id = sceKernelCreateThread("copier", copier, sceKernelGetThreadCurrentPriority() - 1, 0x1000, PSP_THREAD_ATTR_USER, NULL);
            s_copying = 1;
            sceKernelStartThread(id, sizeof to, &to);
            while (s_copying)
                sceKernelDelayThread(500);
            sceKernelWaitThreadEnd(id, NULL);
            alone = s_copyTime;
            result("us", alone, 0, "with.%s.alone", to ? "dma.ram_vram" : "dma.ram_ram");
        }
        for (w = 0; w < WORKS; w++) {
            const char *name = to ? "dma.ram_vram" : "dma.ram_ram";
            uint32_t last, first;
            int rounds, busy = 0;

            work_begin(&work[w]);
            if (g < 7) {
                fill_list(f, passes);
                work_while_drawing(&work[w], alone, names[g]);
                continue;
            }
            s_copying = 1;
            sceKernelStartThread(id, sizeof to, &to);
            for (first = last = now(), rounds = 0; rounds < 5000; rounds++) {
                work[w].run(work[w].n);
                if (!s_copying)
                    break;
                last = now();
                busy++;
            }
            sceKernelWaitThreadEnd(id, NULL);
            if (busy > 1)
                result("cycles", (float)(last - first) * s_mhz / (busy * work[w].n * work[w].per), 0, "with.%s.cpu.%s", name, work[w].name);
            result("ratio", s_copyTime / alone, 0, "with.%s.time.%s", name, work[w].name);
        }
        if (g >= 7)
            sceKernelDeleteThread(id);
    }
}

/* ---------------------------------------------------------------- how the views of the GE's memory and its depth buffer are laid out */

static void layout(const char *when)
{
    static const uint32_t offset[] = { 0, 4, 0x10, 0x20, 0x40, 0x80, 0x100, 0x200, 0x400, 0x800, 0x1000, 0x2000, 0x4000, 0x8000, 0x10000, 0x20000, 0x40000, 0x80000, 0x100000, 0x1FFFE0 };
    uint32_t size = sceGeEdramGetSize(), i, k;
    volatile uint32_t *all = (volatile uint32_t *)0x44000000;
    int target, y, x;

    for (i = 0; i < size / 4; i++)
        all[i] = i * 4;
    for (k = 0; k < 4; k++) {
        text("# layout %s, view %08x:", when, 0x44000000u + (unsigned)k * 0x200000);
        for (i = 0; i < sizeof offset / sizeof *offset; i++)
            text(" %x:%x", (unsigned)offset[i], (unsigned)all[(k * 0x200000 + offset[i]) / 4]);
        text("\n");
    }
    for (target = 3; target >= 0; target -= 3) { /* 16 pixels in a row with one depth each: where do they lie? */
        Vertex *v = UNCACHED(RAM_VERTICES);
        volatile uint16_t *depth = (volatile uint16_t *)(0x44000000 + DEPTH);

        for (i = 0; i < 0x44000 / 4; i++)
            ((volatile uint32_t *)depth)[i] = 0;
        for (y = 0, i = 0; y < 256; y++)
            for (x = 0; x < 30; x++, i++) {
                v[2 * i] = (Vertex) { 0, 0, 0xffffffff, x * 16, y, 0, 0 };
                v[2 * i + 1] = (Vertex) { 0, 0, 0xffffffff, x * 16 + 16, y + 1, 0, 0 };
                v[2 * i].z = v[2 * i + 1].z = 1 + y * 32 + x;
            }
        state(target, DEPTH_WRITE | DEPTH_TEST);
        G(0x12, V_THROUGH), G(0x10, place(v) >> 8 & 0xf0000), G(0x01, place(v)), G(0x04, 6 << 16 | (2 * i));
        once();
        for (k = 0; k < 4; k++) {
            text("# depth %s, target %s, view %08x (offset:row*32+column+1):", when, target ? "8888" : "5650", 0x44000000u + (unsigned)k * 0x200000);
            for (i = 0; i < 18; i++)
                text(" %x:%x", (unsigned)offset[i], ((volatile uint16_t *)(0x44000000 + k * 0x200000 + DEPTH + offset[i]))[0]);
            text("\n");
        }
    }
}
