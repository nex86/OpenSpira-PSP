/* src/gfx_small.h against the same in plain rows, on this computer: make test-small. Each smaller pixel is one of the four (palettes: the one nearest
 * to their middle, or as near) or their middle (16 bits), nothing is written beside the level's own bytes. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/gfx_small.h"

static uint32_t s_random = 1;
static uint32_t rnd(void) { return s_random = s_random * 1103515245 + 12345, s_random >> 8 & 0xFFFF; }

static unsigned get(const Level *l, int bits, int x, int y)
{
    const int b = x * bits / 8;
    const uint8_t *p = l->data + (y >> 3) * l->stride * 8 + (b >> 4) * 128 + (y & 7) * 16 + (b & 15);

    return bits == 4 ? *p >> (x & 1) * 4 & 15 : bits == 8 ? *p : *(const uint16_t *)p;
}

int main(void)
{
    static const int all[] = { 4, 8, 16 };
    static const Bare none = { -1, 0 };
    uint8_t key[256], *memory = calloc(1, 1 << 21);
    int round, wrong = 0, pixels = 0;

    for (round = 0; round < 240; round++) {
        const int bits = all[round % 3], w = 16 << rnd() % 5, h = 16 << rnd() % 5;
        uint32_t bytes, at, i;
        const int n = levels_of(w, h, bits, &bytes);
        Level big, small;
        int k, x, y, c;

        for (i = 0; i < 256; i++)
            key[i] = rnd();
        at = level_of(w, h, bits, 0, &big);
        big.data = memory;
        for (i = 0; i < at; i++)
            memory[i] = round & 8 ? rnd() & 0x11 : rnd();
        memset(memory + at, 0xAB, bytes + 64);
        if (n != (w < h ? w >= 128 ? 4 : w >= 64 ? 3 : w >= 32 ? 2 : 1 : h >= 128 ? 4 : h >= 64 ? 3 : h >= 32 ? 2 : 1))
            printf("%d x %d: %d levels\n", w, h, n), wrong++;
        for (k = 1; k <= n; k++) {
            uint32_t size = level_of(w, h, bits, k, &small);

            small.data = memory + at;
            make_smaller(&small, &big, bits, key, &none);
            for (y = 0; y < small.h; y++) {
                for (x = 0; x < small.w; x++, pixels++) {
                    unsigned v[4], is = get(&small, bits, x, y);
                    int bad = 0;

                    for (c = 0; c < 4; c++)
                        v[c] = get(&big, bits, x * 2 + (c & 1), y * 2 + (c >> 1));
                    if (bits == 16) {
                        int s;

                        for (s = 0; s < 15; s += 5)
                            bad |= (is >> s & 31) != ((v[0] >> s & 31) + (v[1] >> s & 31) + (v[2] >> s & 31) + (v[3] >> s & 31) + 2) / 4;
                        bad |= is >> 15 != ((v[0] >> 15) + (v[1] >> 15) + (v[2] >> 15) + (v[3] >> 15) >= 2);
                    } else {
                        int sum = key[v[0]] + key[v[1]] + key[v[2]] + key[v[3]], best = 1 << 30;

                        for (c = 0; c < 4; c++)
                            best = abs(key[v[c]] * 4 - sum) < best ? abs(key[v[c]] * 4 - sum) : best;
                        bad = (is != v[0] && is != v[1] && is != v[2] && is != v[3]) || abs(key[is] * 4 - sum) != best;
                    }
                    if (bad && wrong++ < 10)
                        printf("%d bits, %d x %d, level %d, pixel %d %d: %x from %x %x %x %x\n", bits, w, h, k, x, y, is, v[0], v[1], v[2], v[3]);
                }
            }
            at += size;
            big = small;
        }
        if (at > level_of(w, h, bits, 0, &small) + bytes)
            printf("too little room\n"), wrong++;
        for (i = at; i < at + 64; i++)
            wrong += memory[i] != 0xAB;
    }
    /* an island of 10 to 13 on a color: that is in no smaller copy inside of the island or one pixel beside it; and each border has only colors of its own border */
    for (round = 0; round < 200; round++) {
        static uint32_t colors[256];
        const int bits = round & 1 ? 4 : 8, w = 64 << rnd() % 3, h = 64 << rnd() % 3, x0 = 1 + rnd() % 20, y0 = 1 + rnd() % 20, x1 = x0 + 16 + rnd() % (w - x0 - 17), y1 = y0 + 16 + rnd() % (h - y0 - 17);
        uint32_t bytes, at;
        const int n = levels_of(w, h, bits, &bytes);
        Level whole, big, small, levels[SMALLER];
        Bare bare;
        int k, x, y;

        for (k = 0; k < 256; k++)
            colors[k] = k * 0x010305 | 0x80000000u;
        make_key(key, colors, 256);
        at = level_of(w, h, bits, 0, &whole);
        whole.data = memory;
        for (y = 0; y < h; y++)
            for (x = 0; x < w; x++)
                put_level(&whole, bits, x, y, x >= x0 && x <= x1 && y >= y0 && y <= y1 ? 10 + (x * 7 + y * 5) % 4 : 3);
        bare.color = 3, bare.clear = 0;
        if ((x1 - x0) * (y1 - y0) < w * h / 8) {
            find_bare(&bare, &whole, bits, colors);
            if (bare.color != 3)
                printf("bare color %d\n", bare.color), wrong++;
        }
        for (k = 1, big = whole; k <= n; k++) {
            at += level_of(w, h, bits, k, &small);
            small.data = memory + at - small.stride * ((small.h + 7) & ~7);
            make_smaller(&small, &big, bits, key, &bare);
            grow_islands(&small, bits, &bare);
            for (y = (y0 >> k) - 1; y <= (y1 >> k) + 1; y++)
                for (x = (x0 >> k) - 1; x <= (x1 >> k) + 1; x++) {
                    const int corner = (x < x0 >> k || x > x1 >> k) && (y < y0 >> k || y > y1 >> k);

                    if (x >= 0 && y >= 0 && x < small.w && y < small.h && !corner && level_pixel(&small, bits, x, y) == 3 && wrong++ < 10)
                        printf("the bare color is in an island: %d bits, %d x %d, level %d, %d %d\n", bits, w, h, k, x, y);
                }
            big = small;
        }
        for (y = 0; y < h; y++)
            for (x = 0; x < w; x++)
                put_level(&whole, bits, x, y, x < 2 || y < 2 || x >= w - 2 || y >= h - 2 ? 10 + rnd() % 4 : 3);
        for (k = 1, at = level_of(w, h, bits, 0, &small); k <= n; k++) {
            const uint32_t size = level_of(w, h, bits, k, &levels[k - 1]);

            levels[k - 1].data = memory + at, at += size;
            memset(levels[k - 1].data, bits == 8 ? 3 : 0x33, size);
        }
        make_borders(levels, n, &whole, bits, colors);
        for (k = 1; k <= n; k++) {
            small = levels[k - 1];
            for (y = 0; y < small.h; y++)
                for (x = 0; x < small.w; x++)
                    if ((level_pixel(&small, bits, x, y) != 3) != (!x || !y || x == small.w - 1 || y == small.h - 1) && wrong++ < 10)
                        printf("border: level %d, %d %d: %d\n", k, x, y, level_pixel(&small, bits, x, y));
        }
    }
    free(memory);
    printf("smaller textures: %d pixels, %d wrong\n", pixels, wrong);
    return wrong != 0;
}
