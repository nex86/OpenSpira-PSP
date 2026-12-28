/* Decodes pictures of a movie of the disc with the port's decoder and writes their planes row by row: Y, Cb, Cr.
 * movie_test <movie file> <companion file> <first picture> <count> <output> */
#include "../../src/movie.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint8_t *load(const char *name)
{
    FILE *f = fopen(name, "rb");
    uint8_t *data;
    long size;

    if (!f) {
        perror(name);
        exit(1);
    }
    fseek(f, 0, SEEK_END);
    size = ftell(f);
    rewind(f);
    data = calloc(1, size + 64);
    if (fread(data, 1, size, f) != (size_t)size) {
        exit(1);
    }
    fclose(f);
    return data;
}

static void write_plane(const uint8_t *plane, int width, int height, FILE *out)
{
    static uint8_t row[1024];
    int x, y;

    for (y = 0; y < height; y++) {
        for (x = 0; x < width; x += 16) {
            memcpy(row + x, plane + (y >> 3) * width * 8 + x * 8 + (y & 7) * 16, 16);
        }
        fwrite(row, 1, width, out);
    }
}

int main(int argc, char **argv)
{
    uint8_t *movie, *companion, *picture[2];
    const uint32_t *size;
    int first, count, i, failed = 0;
    FILE *out;

    if (argc != 6) {
        return 1;
    }
    movie = load(argv[1]);
    companion = load(argv[2]);
    size = (const uint32_t *)(companion + 128);
    first = atoi(argv[3]);
    count = atoi(argv[4]);
    out = fopen(argv[5], "wb");
    picture[0] = aligned_alloc(64, 1 << 20);
    picture[1] = aligned_alloc(64, 1 << 20);
    ipu_init();
    ipu_matrices(companion, companion + 64);
    for (i = 0; i < first + count && size[i]; movie += size[i++]) {
        int predicted = movie[8], width = movie[11] * 16, height = movie[12] * 16;
        uint8_t *p = picture[predicted];

        if (i < first && predicted) {
            continue;
        }
        if (ipu_picture(movie, picture[0], p) != 0) {
            printf("picture %d: not decoded\n", i);
            failed++;
        }
        if (i >= first) {
            write_plane(p, width, height, out);
            write_plane(p + width * height, width / 2, height / 2, out);
            write_plane(p + width * height * 5 / 4, width / 2, height / 2, out);
        }
    }
    printf("%d pictures, %d failed\n", i, failed);
    return failed != 0;
}
