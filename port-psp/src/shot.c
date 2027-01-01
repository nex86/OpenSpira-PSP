/* See shot.h. The picture is copied between two steps of the game; a thread of its own writes it, so that the game goes on. The PNG is not compressed: 383 KB. */
#include "shot.h"
#include "disc.h"
#include "host.h"
#include "parts.h"
#include "paths.h"
#include "picture.h"
#include "ui.h"
#include <pspdisplay.h>
#include <pspkernel.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define SHOTS "PICTURE/OPENSPIRA" /* on the memory stick, not in the program's folder: there the XMB shows them under Photo */

enum { WIDE = 480, HIGH = 272, LINE = 1 + WIDE * 3,                      /* each line begins with its filter, 0 */
       BLOCK = 45, BLOCKS = (HIGH + BLOCK - 1) / BLOCK,            /* lines of a block that is not compressed: it has at most 65535 bytes */
       DATA = 2 + BLOCKS * 5 + HIGH * LINE + 4,                    /* what IDAT has: the head of zlib, the blocks, Adler-32 */
       START = 8 + 25 + 8,                                      /* signature, IHDR, the head of IDAT */
       SIZE = START + DATA + 4 + 12,                            /* CRC-32, IEND */
       PIECE = 16 << 10 };                                      /* between two of them the game gets to its own files */

static uint8_t *s_file;
static SceUID s_memory, s_thread;
static volatile int s_busy;
static char s_name[40], s_said[64];

static uint8_t *number(uint8_t *p, uint32_t v)
{
    *p++ = v >> 24, *p++ = v >> 16, *p++ = v >> 8, *p++ = v;
    return p;
}

/* the name is at p, then 'size' bytes */
static uint8_t *checked(uint8_t *p, int size) { return number(p + 4 + size, disc_crc(0, p, 4 + size)); }

static void finish(void)
{
    static const uint8_t head[START] = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n', 0, 0, 0, 13, 'I', 'H', 'D', 'R', 0, 0, WIDE >> 8, WIDE & 255, 0, 0, HIGH >> 8, HIGH & 255,
                                         8, 2 /* 24 bits */, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 'I', 'D', 'A', 'T' };
    uint32_t a = 1, b = 0;
    uint8_t *p = s_file + START;
    int y, i;

    memcpy(s_file, head, START);
    checked(s_file + 12, 13);
    number(s_file + 33, DATA);
    *p++ = 0x78, *p++ = 0x01;
    for (y = 0; y < HIGH; y++, p += LINE) {
        if (y % BLOCK == 0) {
            const int size = (HIGH - y < BLOCK ? HIGH - y : BLOCK) * LINE;

            *p++ = HIGH - y <= BLOCK; /* the last one */
            *p++ = size, *p++ = size >> 8, *p++ = ~size, *p++ = ~size >> 8;
        }
        for (i = 0; i < LINE; i++) {
            a += p[i], b += a;
        }
        a %= 65521, b %= 65521;
    }
    number(p, b << 16 | a);
    p = checked(s_file + START - 4, DATA);
    memcpy(number(p, 0), "IEND", 4);
    checked(p + 4, 0);
}

static int writer(SceSize size, void *args)
{
    char path[300];
    int fd, at = 0, n = 0;

    (void)size, (void)args;
    finish();
    const int stick = strcspn(host_dir(), ":"); /* "ms0" */

    snprintf(path, sizeof path, "%.*s:/PICTURE", stick, host_dir());
    host_mkdir(path); /* both may be there already */
    snprintf(path, sizeof path, "%.*s:/" SHOTS, stick, host_dir());
    host_mkdir(path);
    snprintf(path, sizeof path, "%.*s:/" SHOTS "/%s", stick, host_dir(), s_name);
    fd = host_open(path, 1);
    if (fd >= 0) {
        for (; at < SIZE && n >= 0; at += PIECE) {
            const int piece = SIZE - at < PIECE ? SIZE - at : PIECE;

            n = host_pwrite(fd, at, s_file + at, piece);
            n = n == piece ? n : -1;
        }
        host_close(fd);
        if (n < 0) {
            host_remove(path);
        }
    }
    snprintf(s_said, sizeof s_said, fd >= 0 && n >= 0 ? "Saved: %s" : "The screenshot could not be saved. Is the memory stick full?", s_name);
    host_log("shot: %s\n", s_said);
    sceKernelFreePartitionMemory(s_memory);
    osd_message(s_said);
    s_busy = 0;
    return 0;
}

/* the picture that the display shows */
static int copy(void)
{
    static uint8_t row[512 * 4] __attribute__((aligned(64)));
    uint8_t *p = s_file + START + 2;
    void *top = 0;
    int width = 0, format = 0, x, y;

    sceDisplayGetFrameBuf(&top, &width, &format, PSP_DISPLAY_SETBUF_IMMEDIATE);
    if (!top || width != 512) {
        return 0;
    }
    for (y = 0; y < HIGH; y++) {
        p += y % BLOCK == 0 ? 5 : 0;
        *p++ = 0;
        if (format == PSP_DISPLAY_PIXEL_FORMAT_8888) {
            const uint32_t *from = (const uint32_t *)row;

            picture_rows(row, (const uint8_t *)top + y * 2048, 2048);
            for (x = 0; x < WIDE; x++, p += 3) {
                const uint32_t c = from[x];

                p[0] = c, p[1] = c >> 8, p[2] = c >> 16;
            }
        } else {
            const uint16_t *from = (const uint16_t *)row;

            picture_rows(row, (const uint8_t *)top + y * 1024, 1024);
            for (x = 0; x < WIDE; x++, p += 3) { /* 5650 */
                const unsigned c = from[x], r = c & 31, g = c >> 5 & 63, b = c >> 11;

                p[0] = r << 3 | r >> 2, p[1] = g << 2 | g >> 4, p[2] = b << 3 | b >> 2;
            }
        }
    }
    return 1;
}

static int step(void)
{
    static int wait;
    HostTime t;

    if (shot_wanted) {
        shot_wanted = 0;
        if (!s_busy && !wait) {
            wait = osd_message(0) ? 4 : 1; /* the message about the last one does not belong into this one */
        }
    }
    if (s_thread) {
        if (s_busy) {
            return 1;
        }
        sceKernelWaitThreadEnd(s_thread, NULL); /* its code goes with the part */
        sceKernelDeleteThread(s_thread);
        s_thread = 0;
    }
    if (!wait || --wait) {
        return wait;
    }
    s_memory = sceKernelAllocPartitionMemory(PSP_MEMORY_PARTITION_USER, "shot", PSP_SMEM_High, SIZE, NULL);
    if (s_memory < 0) {
        osd_message("Not enough memory for a screenshot here.");
        return 0;
    }
    s_file = sceKernelGetBlockHeadAddr(s_memory);
    host_clock(&t);
    snprintf(s_name, sizeof s_name, "screen_%02d-%02d-%02d-%02d-%02d.png", t.day, t.month, t.hour, t.minute, t.second);
    s_thread = copy() ? sceKernelCreateThread("shot", writer, 0x30, 0x2000, PSP_THREAD_ATTR_USER, NULL) : -1;
    s_busy = 1;
    if (s_thread >= 0 && sceKernelStartThread(s_thread, 0, NULL) >= 0) {
        return 1;
    }
    if (s_thread >= 0) {
        sceKernelDeleteThread(s_thread);
    }
    sceKernelFreePartitionMemory(s_memory);
    s_thread = s_busy = 0;
    osd_message("The screenshot could not be made.");
    return 0;
}

PART ShotPart shot_part = { step };
