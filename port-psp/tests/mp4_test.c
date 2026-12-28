/* The places that src/movie_mp4.c finds, for tests/mp4_test.py. gcc -I src tests/mp4_test.c src/movie_mp4.c; mp4_test <file> [damage] */
#include "movie_mp4.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int walk(const uint8_t *moov, uint32_t bytes, int print)
{
    Mp4 m;
    const char *wrong = mp4_open(&m, moov, bytes);
    Mp4Track *t[2] = { &m.video, &m.sound };
    uint64_t at, again;
    uint32_t n, m2;
    int k;

    if (wrong) {
        if (print)
            printf("wrong: %s\n", wrong);
        return 1;
    }
    if (print)
        printf("%dx%d prefix %d sps %d pps %d rate %u/%u sound %u channels %d delay %d\n", m.width, m.height, m.prefix, m.spsBytes, m.ppsBytes, m.video.rate, m.video.step,
               m.sound.rate, m.channels, m.delay);
    for (k = 0; k < 2; k++) {
        uint32_t i;

        for (i = 0; t[k]->count && mp4_next(t[k], &at, &n); i++) {
            if (print)
                printf("%c %llu %u %d\n", "vs"[k], (unsigned long long)at, n, mp4_key(t[k], i) == i);
            if (i % 97 == 0) { /* the same by a jump */
                Mp4Track copy = *t[k];

                mp4_seek(&copy, i);
                if (!mp4_next(&copy, &again, &m2) || again != at || m2 != n || copy.chunk != t[k]->chunk || copy.at != t[k]->at)
                    printf("jump to %u is wrong\n", i);
            }
        }
        if (print && i != t[k]->count)
            printf("ends at %u of %u\n", i, t[k]->count);
    }
    return 0;
}

int main(int argc, char **argv)
{
    FILE *f = fopen(argv[1], "rb");
    uint8_t head[8], *moov, *bad;
    uint32_t n, i, k;

    for (;;) {
        if (fread(head, 1, 8, f) != 8)
            return 2;
        n = (uint32_t)head[0] << 24 | head[1] << 16 | head[2] << 8 | head[3];
        if (!memcmp(head + 4, "moov", 4))
            break;
        fseek(f, n - 8, SEEK_CUR);
    }
    n -= 8;
    moov = malloc(n);
    if (fread(moov, 1, n, f) != n)
        return 2;
    if (argc < 3)
        return walk(moov, n, 1);
    srand(atoi(argv[2])); /* damaged files: no access outside of the box (address sanitizer) */
    for (i = 0; i < 300; i++) {
        bad = malloc(n);
        memcpy(bad, moov, n);
        for (k = 0; k < 1 + i % 5; k++)
            bad[rand() % (i & 1 ? n : n < 2000 ? n : 2000)] = i & 2 ? rand() : 0xFF;
        walk(bad, i % 7 ? n : n / 2, 0);
        free(bad);
    }
    puts("damaged files: good");
    return 0;
}
