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
            make_smaller(&small, &big, bits, key);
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
    free(memory);
    printf("smaller textures: %d pixels, %d wrong\n", pixels, wrong);
    return wrong != 0;
}
