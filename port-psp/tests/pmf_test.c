/* What src/movie_pmf.c reads from a PMF of ffxprep.exe, for tests/pmf_test.py. gcc -I src tests/pmf_test.c src/movie_pmf.c; pmf_test <file> <output> */
#include "movie_pmf.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint8_t *s_file;
static uint32_t s_bytes;
static uint8_t *get(uint32_t at, uint32_t n) { return at + n <= s_bytes ? s_file + at : 0; }

int main(int n, char **a)
{
    FILE *f = fopen(a[1], "rb"), *out;
    uint32_t head, i, frames = 0, pictures = 0, wrong = 0;
    uint8_t *sound = 0, frame[PMF_FRAME], *p;
    int begins, k, size = 0;
    const char *bad;
    Pmf m;

    (void)n;
    fseek(f, 0, SEEK_END);
    s_bytes = ftell(f);
    s_file = malloc(s_bytes);
    rewind(f);
    if (fread(s_file, 1, s_bytes, f) != s_bytes) {
        return 2;
    }
    head = s_file[10] << 8 | s_file[11];
    if ((bad = pmf_open(&m, s_file, head, s_bytes))) {
        puts(bad);
        return 1;
    }
    out = fopen(a[2], "wb"); /* all sound, then all packs of pictures */
    while ((k = pmf_sound(&m, get, frame))) {
        size = k;
        fwrite(frame, 1, k, out);
        sound = realloc(sound, (frames + 1) * k);
        memcpy(sound + frames++ * k, frame, k);
    }
    while ((p = pmf_picture(&m, get, &begins))) {
        pictures += begins;
        fwrite(p, 1, PMF_PACK, out);
    }
    fclose(out);
    for (i = 0; i < frames; i++) { /* each frame after a jump */
        pmf_seek_sound(&m, get, i);
        k = pmf_sound(&m, get, frame);
        wrong += k != size || memcmp(frame, sound + i * size, k);
    }
    for (i = 0; i < pictures; i++) { /* the packs from each key picture on */
        uint32_t key = pmf_key(&m, i), j = key;

        pmf_seek_picture(&m, key);
        p = pmf_picture(&m, get, &begins);
        wrong += !p || !begins || key > i || i - key > 30 || (p[24] << 22 | (p[25] & 0xFE) << 14 | p[26] << 7 | p[27] >> 1) != (int)(90000 + j * 3000);
    }
    free(sound);
    free(s_file);
    printf("%u pictures, %u frames of %d, %u wrong after jumps\n", pictures, frames, size, wrong);
    return wrong != 0;
}
