/* What the sound needs of the PS2's sound modules and no formula gives. The port does not bring it along: src/snd.c takes it from the files of the player's disc. It is
 * found by its form, so that the modules' version does not matter. */
#pragma once
#include "iops.h"
#include <string.h>

/* IOPSOUND.IRX, the driver of the game: its random numbers, the only 256 bytes in a row in it that are all different. 1 = found */
static inline int irx_random(const uint8_t *file, int size, IopsTables *t)
{
    uint16_t count[256] = {0};
    int different = 0;

    for (int i = 0; i < size; i++) {
        different += !count[file[i]]++;
        if (i >= 256) different -= !--count[file[i - 256]];
        if (different == 256) {
            memcpy(t->random, file + i - 255, 256);
            return 1;
        }
    }
    return 0;
}

/* LIBSD.IRX, the PS2's sound library: the reverb's modes 1 to 9, records of 34 halfwords. After the SPU2's registers 0..31, of which 10..29 are places in the work area in
 * units of 8 bytes and the last two always 0x8000, come two zeros. 1 = found */
static inline int irx_reverb(const uint8_t *file, int size, IopsTables *t)
{
    enum { RECORD = 68 };
    uint16_t r[RECORD / 2];

    for (int at = 0, n, i; at + 9 * RECORD <= size; at += 4) {
        for (n = 1; n < 10; n++) {
            memcpy(r, file + at + (n - 1) * RECORD, RECORD);
            for (i = 10; i < 30 && r[i] < IOPS_REVERB_PLACES; i++) {}
            if (i < 30 || !r[10] || r[30] != 0x8000 || r[31] != 0x8000 || r[32] || r[33]) break;
        }
        if (n < 10) continue;
        for (n = 1; n < 10; n++) memcpy(t->reverb[n], file + at + (n - 1) * RECORD, sizeof t->reverb[n]);
        return 1;
    }
    return 0;
}
