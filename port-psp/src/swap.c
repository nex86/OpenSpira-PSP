#include "swap.h"
#include "gfx.h"
#include "host.h"
#include <pspkernel.h>
#include <stdio.h>

#define PIECE (256 << 10)
static const struct { int at, size; } s_place[SWAPS] = { { 0, 4 << 20 }, { 4 << 20, 1 << 20 }, { 5 << 20, 1 << 20 }, { 6 << 20, 6 << 20 },
    { (5 << 20) + (640 << 10), 192 << 10 }, { (5 << 20) + (832 << 10), 192 << 10 } /* behind what the third one needs */, { 12 << 20, 512 << 10 } };
#define SIZE ((12 << 20) + (512 << 10))

int option_swap;
static int s_file;              /* 0 = there is none */
static uint32_t s_sum[SWAPS];
static int s_size[SWAPS];       /* what is in the file, in bytes */

int swap_on(void) { return s_file > 0; }

static void name_of(char *name, int size) { snprintf(name, size, "%sswap.bin", host_dir()); }

static int move(int at, void *memory, int size, int write)
{
    int done, n;

    for (done = 0; done < size; done += n) {
        n = size - done < PIECE ? size - done : PIECE;
        if ((write ? host_pwrite(s_file, at + done, (uint8_t *)memory + done, n) : host_pread(s_file, at + done, (uint8_t *)memory + done, n)) != n)
            return -1;
    }
    return 0;
}

void swap_init(void *unused)
{
    char name[300];
    uint32_t start = host_time_us();
    int i, wrong = 0;

    name_of(name, sizeof name);
    if (s_file > 0 && (option_swap || mem_lent())) { /* it can only go at the next start if the renderer counts on it */
        return;
    }
    if (s_file > 0) {
        host_close(s_file);
        s_file = 0;
    }
    if (!host_small() || !option_swap) {
        if (host_small())
            host_remove(name);
        return;
    }
    s_file = host_open(name, 1);
    for (i = 0; s_file > 0 && host_size(s_file) < SIZE && i < SIZE && !wrong; i += SIZE / 5)
        wrong = move(i, unused, SIZE / 5, 1) < 0;
    if (wrong) {
        host_close(s_file);
        host_remove(name);
        s_file = 0;
    }
    host_log("swap file: %s, %u ms\n", s_file > 0 ? "there" : "cannot be made, is the memory stick full?", (unsigned)(host_time_us() - start) / 1000);
}

int swap_piece(int place, int at, void *memory, int size, int write)
{
    return s_file <= 0 || at + size > s_place[place].size ? -1 : move(s_place[place].at + at, memory, size, write);
}

static uint32_t sum_of(const void *memory, int size)
{
    const uint32_t *p = memory, *end = p + size / 4;
    uint32_t a = size, b = 0;

    for (; p < end; p++) {
        a += *p;
        b += a;
    }
    return a ^ (b << 7 | b >> 25);
}

/* the GE and uncached writes: the cache must not know better */
int swap_put(int place, const void *memory, int size)
{
    uint32_t start = host_time_us();

    s_size[place] = 0;
    if (s_file <= 0 || size > s_place[place].size)
        return -1;
    sceKernelDcacheWritebackInvalidateRange(memory, size);
    s_sum[place] = sum_of(memory, size);
    if (move(s_place[place].at, (void *)memory, size, 1) < 0) {
        host_log("swap file: cannot be written\n");
        return -1;
    }
    s_size[place] = size;
    host_log("swap file: %d KB written, %u ms\n", size >> 10, (unsigned)(host_time_us() - start) / 1000);
    return 0;
}

int swap_get(int place, void *memory, int size)
{
    uint32_t start = host_time_us();
    int tries, same = 0;

    for (tries = 0; tries < 3 && s_file > 0 && s_size[place] == size && !same; tries++)
        same = move(s_place[place].at, memory, size, 0) == 0 && sum_of(memory, size) == s_sum[place];
    sceKernelDcacheWritebackInvalidateRange(memory, size);
    s_size[place] = 0;
    host_log("swap file: %d KB %s, %u ms\n", size >> 10, same ? "read" : "do not come back", (unsigned)(host_time_us() - start) / 1000);
    return same ? 0 : -1;
}
