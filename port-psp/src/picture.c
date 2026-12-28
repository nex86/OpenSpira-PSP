/* See picture.h. The PNG is not compressed: 35 KB, and all but its checksums is written while the picture is made smaller. */
#include "picture.h"
#include "config.h"
#include "disc.h"
#include "host.h"
#include "mc.h"
#include <pspdmac.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

enum { W = 144, H = 80, LINE = 1 + W * 3, PIXELS = H * LINE,    /* each line begins with its filter, 0 */
       START = 8 + 25 + 8 + 2 + 5,                              /* signature, IHDR, the head of IDAT, those of zlib and of its only block */
       SIZE = START + PIXELS + 4 + 4 + 12 };                    /* Adler-32, CRC-32, IEND */

int picture_wanted;
static uint8_t *s_png;
static int s_state; /* 0 = none, 1 = the pixels, 2 = with checksums */
static int s_later; /* the autosave still needs the one before */

void picture_rows(void *to, const void *from, int size)
{
    from = (const void *)((uintptr_t)from | 0x40000000);
    if (host_emulator()) /* it draws elsewhere, and looks for this call, with whole rows */
        sceDmacMemcpy(to, from, size);
    else
        memcpy(to, from, size);
}

void picture_ask(void)
{
    picture_wanted = 1;
    s_state = 0;
}

void port_menu(int menu)
{
    if (menu != -1 && menu != 0 /* the main menu */ && menu != 0x100000 /* loading, port_keys.c */ && !strcmp(config_get("save_mode", ""), "psp")) {
        s_later = mc_autosaving();
        if (!s_later)
            picture_ask();
    }
}

int port_menu_waits(void)
{
    static int steps;

    if (s_later) {
        s_later = mc_autosaving();
        if (!s_later)
            picture_ask();
        return 1;
    }
    if (picture_wanted && steps++ < 4) /* no scene is drawn at all in some places */
        return 1;
    picture_wanted = steps = 0;
    return 0;
}

/* each pixel is the average of 9 to 16 */
void picture_keep(const void *top)
{
    uint8_t row[512 * 4] __attribute__((aligned(64))), *p;
    uint16_t sum[W * 3];
    int x, y, k, rows, sx, sy = 0;

    picture_wanted = 0;
    s_png = s_png ? s_png : malloc(SIZE);
    if (!s_png)
        return;
    p = s_png + START;
    for (y = 0; y < H; y++) {
        memset(sum, 0, sizeof sum);
        for (rows = 0; sy < (y + 1) * 272 / H; sy++, rows++) {
            picture_rows(row, (const uint8_t *)top + sy * sizeof row, sizeof row);
            for (x = sx = 0; x < W; x++)
                for (; sx < (x + 1) * 480 / W; sx++)
                    for (k = 0; k < 3; k++)
                        sum[x * 3 + k] += row[sx * 4 + k];
        }
        *p++ = 0;
        for (x = 0; x < W * 3; x++) {
            int n = rows * ((x / 3 + 1) * 480 / W - x / 3 * 480 / W);

            *p++ = (sum[x] + n / 2) / n;
        }
    }
    s_state = 1;
}

static uint8_t *number(uint8_t *p, uint32_t v)
{
    *p++ = v >> 24;
    *p++ = v >> 16;
    *p++ = v >> 8;
    *p++ = v;
    return p;
}

/* the name is at p, then 'size' bytes */
static uint8_t *checked(uint8_t *p, int size) { return number(p + 4 + size, disc_crc(0, p, 4 + size)); }

const void *picture_icon(int *size)
{
    static const uint8_t head[START] = {
        0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n', 0, 0, 0, 13, 'I', 'H', 'D', 'R', 0, 0, 0, W, 0, 0, 0, H, 8, 2 /* 24 bits */, 0, 0, 0,
        0, 0, 0, 0, 0, 0, (PIXELS + 11) >> 8, (PIXELS + 11) & 255, 'I', 'D', 'A', 'T', 0x78, 0x01,
        1 /* the last block, as it is */, PIXELS & 255, PIXELS >> 8, ~PIXELS & 255, ~PIXELS >> 8 & 255
    };
    uint32_t a = 1, b = 0;
    uint8_t *p;
    int i;

    if (!s_state)
        return NULL;
    if (s_state == 1) {
        memcpy(s_png, head, START);
        checked(s_png + 12, 13);
        for (i = 0; i < PIXELS; i++) {
            a = (a + s_png[START + i]) % 65521;
            b = (b + a) % 65521;
        }
        number(s_png + START + PIXELS, b << 16 | a);
        p = checked(s_png + 37, PIXELS + 11);
        p = number(p, 0);
        memcpy(p, "IEND", 4);
        checked(p, 0);
        s_state = 2;
    }
    *size = SIZE;
    return s_png;
}
