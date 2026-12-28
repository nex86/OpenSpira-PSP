/* The decoder on the PSP (movie_psp.py): decodes the pictures of movie.bin with movie.idx, both next to the program, writes their planes
 * as they are to pictures.bin and the time of each picture to times.txt. */
#include "../../src/movie.h"
#include <pspkernel.h>
#include <psppower.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

PSP_MODULE_INFO("movie test", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(PSP_THREAD_ATTR_USER | PSP_THREAD_ATTR_VFPU);
PSP_HEAP_SIZE_KB(-1024);

static uint8_t s_chunk[160 << 10] __attribute__((aligned(64))), s_picture[2][640 * 416 * 3 / 2] __attribute__((aligned(64)));
static uint32_t s_index[32 + 4096];

/* a file next to the program */
static const char *path(const char *program, const char *name)
{
    static char s[2][256];
    static int n;
    char *p = s[n ^= 1];

    strcpy(p, program);
    strcpy(strrchr(p, '/') + 1, name);
    return p;
}

int main(int argc __attribute__((unused)), char **argv)
{
    SceUID movie = sceIoOpen(path(argv[0], "movie.bin"), PSP_O_RDONLY, 0), index = sceIoOpen(path(argv[0], "movie.idx"), PSP_O_RDONLY, 0);
    SceUID out = sceIoOpen(path(argv[0], "pictures.bin"), PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777);
    SceUID times = sceIoOpen(path(argv[0], "times.txt"), PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777);
    char line[80];
    int i, bad;

    scePowerSetClockFrequency(333, 333, 166);
    sceIoRead(index, s_index, sizeof s_index);
    ipu_init();
    ipu_matrices((uint8_t *)s_index, (uint8_t *)s_index + 64);
    for (i = 32; s_index[i]; i++) {
        uint32_t start;
        uint8_t *p;

        sceIoRead(movie, s_chunk, s_index[i]);
        p = s_picture[s_chunk[8]];
        sceKernelDcacheWritebackInvalidateAll();
        start = sceKernelGetSystemTimeLow();
        bad = ipu_picture(s_chunk, s_picture[0], p);
        start = sceKernelGetSystemTimeLow() - start;
        sceIoWrite(out, p, s_chunk[11] * s_chunk[12] * 384);
        sceIoWrite(times, line, snprintf(line, sizeof line, "%d %d %u %u %d\n", i - 32, s_chunk[8], (unsigned)start, (unsigned)*(uint32_t *)s_chunk, bad));
    }
    sceIoClose(out);
    sceIoClose(times);
    sceIoRename(path(argv[0], "times.txt"), path(argv[0], "done.txt"));
    sceKernelExitGame();
    return 0;
}
