/* Decodes the pictures of the game's movies: the macroblock layer of MPEG-2 (4:2:0, frame DCT) as the PS2's IPU reads it, plus the
 * motion compensation that the game does itself (movie_str.c, SaMovAddMotionPrediction). Plain C; the inverse DCT has a VFPU version. */
#include "movie.h"
#include <string.h>

/* ---------------------------------------------------------------- code tables, ISO/IEC 13818-2 */

#define RL(run, level) ((run) << 8 | (level))
enum { END = 64 << 8, ESCAPE = 65 << 8 };

/* B-14 and B-15 up to 10 bits: code, length, run and level */
static const uint16_t s_b14[][3] = {
    { 3, 2, RL(0, 1) }, { 2, 2, END }, { 3, 3, RL(1, 1) }, { 5, 4, RL(2, 1) }, { 4, 4, RL(0, 2) }, { 7, 5, RL(3, 1) }, { 6, 5, RL(4, 1) },
    { 5, 5, RL(0, 3) }, { 7, 6, RL(5, 1) }, { 6, 6, RL(1, 2) }, { 5, 6, RL(6, 1) }, { 4, 6, RL(7, 1) }, { 1, 6, ESCAPE }, { 7, 7, RL(8, 1) },
    { 6, 7, RL(0, 4) }, { 5, 7, RL(9, 1) }, { 4, 7, RL(2, 2) }, { 39, 8, RL(10, 1) }, { 38, 8, RL(0, 5) }, { 37, 8, RL(1, 3) },
    { 36, 8, RL(3, 2) }, { 35, 8, RL(11, 1) }, { 34, 8, RL(12, 1) }, { 33, 8, RL(0, 6) }, { 32, 8, RL(13, 1) }, { 15, 10, RL(4, 2) },
    { 14, 10, RL(14, 1) }, { 13, 10, RL(15, 1) }, { 12, 10, RL(1, 4) }, { 11, 10, RL(2, 3) }, { 10, 10, RL(0, 7) }, { 9, 10, RL(5, 2) },
    { 8, 10, RL(16, 1) },
};
static const uint16_t s_b15[][3] = {
    { 2, 2, RL(0, 1) }, { 6, 3, RL(0, 2) }, { 2, 3, RL(1, 1) }, { 7, 4, RL(0, 3) }, { 6, 4, END }, { 29, 5, RL(0, 5) }, { 28, 5, RL(0, 4) },
    { 7, 5, RL(3, 1) }, { 6, 5, RL(1, 2) }, { 5, 5, RL(2, 1) }, { 7, 6, RL(5, 1) }, { 6, 6, RL(4, 1) }, { 5, 6, RL(0, 6) }, { 4, 6, RL(0, 7) },
    { 1, 6, ESCAPE }, { 124, 7, RL(0, 9) }, { 123, 7, RL(0, 8) }, { 122, 7, RL(10, 1) }, { 121, 7, RL(1, 3) }, { 120, 7, RL(9, 1) },
    { 7, 7, RL(2, 2) }, { 6, 7, RL(6, 1) }, { 5, 7, RL(8, 1) }, { 4, 7, RL(7, 1) }, { 255, 8, RL(0, 15) }, { 254, 8, RL(0, 14) },
    { 253, 8, RL(4, 2) }, { 252, 8, RL(2, 3) }, { 251, 8, RL(0, 13) }, { 250, 8, RL(0, 12) }, { 39, 8, RL(1, 4) }, { 38, 8, RL(3, 2) },
    { 37, 8, RL(12, 1) }, { 36, 8, RL(13, 1) }, { 35, 8, RL(0, 10) }, { 34, 8, RL(0, 11) }, { 33, 8, RL(11, 1) }, { 32, 8, RL(1, 5) },
    { 7, 9, RL(15, 1) }, { 5, 9, RL(14, 1) }, { 4, 9, RL(5, 2) }, { 13, 10, RL(16, 1) }, { 12, 10, RL(2, 4) },
};
/* both: 12 to 16 bits, codes 31..16 of each length */
static const uint16_t s_long[5][16] = {
    { RL(17, 1), RL(6, 2), RL(0, 8), RL(3, 3), RL(1, 5), RL(18, 1), RL(19, 1), RL(0, 9), RL(20, 1), RL(21, 1), RL(7, 2), RL(2, 4), RL(0, 10),
      RL(4, 3), RL(8, 2), RL(0, 11) },
    { RL(22, 1), RL(23, 1), RL(24, 1), RL(25, 1), RL(26, 1), RL(0, 12), RL(0, 13), RL(0, 14), RL(0, 15), RL(1, 6), RL(1, 7), RL(2, 5),
      RL(3, 4), RL(5, 3), RL(9, 2), RL(10, 2) },
    { RL(0, 16), RL(0, 17), RL(0, 18), RL(0, 19), RL(0, 20), RL(0, 21), RL(0, 22), RL(0, 23), RL(0, 24), RL(0, 25), RL(0, 26), RL(0, 27),
      RL(0, 28), RL(0, 29), RL(0, 30), RL(0, 31) },
    { RL(1, 8), RL(1, 9), RL(1, 10), RL(1, 11), RL(1, 12), RL(1, 13), RL(1, 14), RL(0, 32), RL(0, 33), RL(0, 34), RL(0, 35), RL(0, 36),
      RL(0, 37), RL(0, 38), RL(0, 39), RL(0, 40) },
    { RL(27, 1), RL(28, 1), RL(29, 1), RL(30, 1), RL(31, 1), RL(11, 2), RL(12, 2), RL(13, 2), RL(14, 2), RL(15, 2), RL(16, 2), RL(6, 3),
      RL(1, 15), RL(1, 16), RL(1, 17), RL(1, 18) },
};
/* B-1 macroblock_address_increment (133 = escape, 134 = stuffing), B-10 motion_code without its first 0 and the sign,
 * B-9 coded_block_pattern, B-12 and B-13 dct_dc_size: code, length, value */
static const uint16_t s_b1[][3] = {
    { 1, 1, 1 }, { 3, 3, 2 }, { 2, 3, 3 }, { 3, 4, 4 }, { 2, 4, 5 }, { 3, 5, 6 }, { 2, 5, 7 }, { 7, 7, 8 }, { 6, 7, 9 }, { 11, 8, 10 },
    { 10, 8, 11 }, { 9, 8, 12 }, { 8, 8, 13 }, { 7, 8, 14 }, { 6, 8, 15 }, { 23, 10, 16 }, { 22, 10, 17 }, { 21, 10, 18 }, { 20, 10, 19 },
    { 19, 10, 20 }, { 18, 10, 21 }, { 35, 11, 22 }, { 34, 11, 23 }, { 33, 11, 24 }, { 32, 11, 25 }, { 31, 11, 26 }, { 30, 11, 27 },
    { 29, 11, 28 }, { 28, 11, 29 }, { 27, 11, 30 }, { 26, 11, 31 }, { 25, 11, 32 }, { 24, 11, 33 }, { 15, 11, 134 }, { 8, 11, 133 },
};
static const uint16_t s_b10[][3] = {
    { 1, 1, 1 }, { 1, 2, 2 }, { 1, 3, 3 }, { 3, 5, 4 }, { 5, 6, 5 }, { 4, 6, 6 }, { 3, 6, 7 }, { 11, 8, 8 }, { 10, 8, 9 }, { 9, 8, 10 },
    { 17, 9, 11 }, { 16, 9, 12 }, { 15, 9, 13 }, { 14, 9, 14 }, { 13, 9, 15 }, { 12, 9, 16 },
};
static const uint16_t s_b9[][3] = {
    { 7, 3, 60 }, { 13, 4, 4 }, { 12, 4, 8 }, { 11, 4, 16 }, { 10, 4, 32 }, { 19, 5, 12 }, { 18, 5, 48 }, { 17, 5, 20 }, { 16, 5, 40 },
    { 15, 5, 28 }, { 14, 5, 44 }, { 13, 5, 52 }, { 12, 5, 56 }, { 11, 5, 1 }, { 10, 5, 61 }, { 9, 5, 2 }, { 8, 5, 62 }, { 15, 6, 24 },
    { 14, 6, 36 }, { 13, 6, 3 }, { 12, 6, 63 }, { 23, 7, 5 }, { 22, 7, 9 }, { 21, 7, 17 }, { 20, 7, 33 }, { 19, 7, 6 }, { 18, 7, 10 },
    { 17, 7, 18 }, { 16, 7, 34 }, { 31, 8, 7 }, { 30, 8, 11 }, { 29, 8, 19 }, { 28, 8, 35 }, { 27, 8, 13 }, { 26, 8, 49 }, { 25, 8, 21 },
    { 24, 8, 41 }, { 23, 8, 14 }, { 22, 8, 50 }, { 21, 8, 22 }, { 20, 8, 42 }, { 19, 8, 15 }, { 18, 8, 51 }, { 17, 8, 23 }, { 16, 8, 43 },
    { 15, 8, 25 }, { 14, 8, 37 }, { 13, 8, 26 }, { 12, 8, 38 }, { 11, 8, 29 }, { 10, 8, 45 }, { 9, 8, 53 }, { 8, 8, 57 }, { 7, 8, 30 },
    { 6, 8, 46 }, { 5, 8, 54 }, { 4, 8, 58 }, { 7, 9, 31 }, { 6, 9, 47 }, { 5, 9, 55 }, { 4, 9, 59 }, { 3, 9, 27 }, { 2, 9, 39 },
};
static const uint16_t s_b12[][3] = {
    { 4, 3, 0 }, { 0, 2, 1 }, { 1, 2, 2 }, { 5, 3, 3 }, { 6, 3, 4 }, { 14, 4, 5 }, { 30, 5, 6 }, { 62, 6, 7 }, { 126, 7, 8 }, { 254, 8, 9 },
    { 510, 9, 10 }, { 511, 9, 11 },
};
static const uint16_t s_b13[][3] = {
    { 0, 2, 0 }, { 1, 2, 1 }, { 2, 2, 2 }, { 6, 3, 3 }, { 14, 4, 4 }, { 30, 5, 5 }, { 62, 6, 6 }, { 126, 7, 7 }, { 254, 8, 8 }, { 510, 9, 9 },
    { 1022, 10, 10 }, { 1023, 10, 11 },
};

/* A coefficient code's entry: 2 * level (+ 1 for blocks that are not intra) with its sign << 16 | run + 1 << 8 | length with the sign.
 * A run + 1 of 64 and more goes to the slow path: */
enum { E_END = 64, E_ESCAPE = 66, E_LONG = 128, E_BAD = 255 };
typedef struct {
    uint32_t first[512];        /* by 9 bits: codes up to 8 bits */
    uint32_t middle[128];       /* by 13 bits: codes up to 12 bits */
    uint32_t last[256];         /* by 16 bits: the rest, without the sign */
} Coefs;
static Coefs s_inter, s_intra;
static uint16_t s_increment[2048], s_motion[512], s_pattern[512], s_dcSize[2][1024]; /* value << 8 | length, 0 = no such code */

/* picture: zigzag number -> weight << 16 | place in the block * 2. The rows and columns of a block lie as the inverse DCT takes them:
 * 0 2 4 6 1 3 5 7 */
static uint32_t s_weight[2][64];
static uint8_t s_matrix[2][64];
static int s_weightScale[2];
static const uint8_t s_zigzag[64] = {
    0, 1, 8, 16, 9, 2, 3, 10, 17, 24, 32, 25, 18, 11, 4, 5, 12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6, 7, 14, 21, 28,
    35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63
};

static void add_coef(Coefs *t, int code, int length, int value, int odd)
{
    int run = value >> 8, level = value & 255, sign, i;

    for (sign = 0; sign < 2; sign++) {
        uint32_t e = (uint32_t)(sign ? -(2 * level + odd) : 2 * level + odd) << 16 | (run + 1) << 8 | (length + 1);

        if (value == END) {
            e = E_END << 8 | length;
        } else if (value == ESCAPE) {
            e = E_ESCAPE << 8 | length;
        }
        if (length <= 8) {
            for (i = 0; i < 1 << (8 - length); i++) {
                t->first[((code << 1 | sign) << (8 - length)) + i] = e;
            }
        } else if (length <= 12) {
            for (i = 0; i < 1 << (12 - length); i++) {
                t->middle[((code << 1 | sign) << (12 - length)) + i] = e;
            }
        } else if (!sign) {
            for (i = 0; i < 1 << (16 - length); i++) {
                t->last[(code << (16 - length)) + i] = e - 1;
            }
        }
    }
}

static void coef_table(Coefs *t, const uint16_t (*codes)[3], int count, int odd)
{
    int i, k;

    for (i = 0; i < 512; i++) {
        t->first[i] = (i < 8 ? E_LONG : E_BAD) << 8;
    }
    for (i = 0; i < 128; i++) {
        t->middle[i] = E_BAD << 8;
    }
    for (i = 0; i < 256; i++) {
        t->last[i] = E_BAD << 8;
    }
    /* codes of more than 8 bits begin with five zeros at least: their first 9 bits are below 16 */
    for (i = 8; i < 16; i++) {
        t->first[i] = E_LONG << 8;
    }
    for (i = 0; i < count; i++) {
        add_coef(t, codes[i][0], codes[i][1], codes[i][2], odd);
    }
    for (k = 0; k < 5; k++) {
        for (i = 0; i < 16; i++) {
            add_coef(t, 31 - i, 12 + k, s_long[k][i], odd);
        }
    }
}

static void table(uint16_t *t, int bits, const uint16_t (*codes)[3], int count)
{
    int i, k;

    for (i = 0; i < count; i++) {
        for (k = 0; k < 1 << (bits - codes[i][1]); k++) {
            t[(codes[i][0] << (bits - codes[i][1])) + k] = codes[i][2] << 8 | codes[i][1];
        }
    }
}
#define TABLE(t, bits, codes) table(t, bits, codes, sizeof codes / sizeof *codes)

/* ---------------------------------------------------------------- inverse DCT
 * f: 64 coefficients, rows and columns in the order 0 2 4 6 1 3 5 7; they are cleared. d: 8 x 8 pixels, 16 bytes from row to row.
 * In both directions a row of the result is even part + odd part, and mirrored even part - odd part, each a product with a 4 x 4
 * matrix. In floats, rounded to the nearest number at the end. */

static const float s_even[4][4] __attribute__((aligned(16))) = { /* cos((2x + 1) k pi / 16) / 2 for k = 0 2 4 6; k = 0: 1 / sqrt(8) */
    { 0.35355339f, 0.46193977f, 0.35355339f, 0.19134172f }, { 0.35355339f, 0.19134172f, -0.35355339f, -0.46193977f },
    { 0.35355339f, -0.19134172f, -0.35355339f, 0.46193977f }, { 0.35355339f, -0.46193977f, 0.35355339f, -0.19134172f }
};
static const float s_odd[4][4] __attribute__((aligned(16))) = { /* k = 1 3 5 7 */
    { 0.49039264f, 0.41573481f, 0.27778512f, 0.09754516f }, { 0.41573481f, -0.09754516f, -0.49039264f, -0.27778512f },
    { 0.27778512f, -0.49039264f, 0.09754516f, 0.41573481f }, { 0.09754516f, -0.27778512f, 0.41573481f, -0.49039264f }
};

#ifdef __psp__

/* M600 and M700 keep the two matrices in the thread that decodes */
static void idct_init(void)
{
    __asm__ volatile(
        "lv.q C600,  0(%0)\n lv.q C610, 16(%0)\n lv.q C620, 32(%0)\n lv.q C630, 48(%0)\n"
        "lv.q C700,  0(%1)\n lv.q C710, 16(%1)\n lv.q C720, 32(%1)\n lv.q C730, 48(%1)\n" : : "r"(s_even), "r"(s_odd));
}

/* the coefficients as floats, 0.5 for the rounding; then the vertical direction:
 * M000 even columns of coefficients (rows) x pixel rows 0..3 (columns), M100 odd columns; M200 and M300 the same for pixel rows 7..4 */
#define COLUMNS \
    "lv.q C400,  0(%0)\n lv.q C410, 16(%0)\n lv.q C420, 32(%0)\n lv.q C430, 48(%0)\n" \
    "lv.q C500, 64(%0)\n lv.q C510, 80(%0)\n lv.q C520, 96(%0)\n lv.q C530,112(%0)\n" \
    "vs2i.p C000, C400\n vs2i.p C100, C402\n vs2i.p C010, C410\n vs2i.p C110, C412\n" \
    "vs2i.p C020, C420\n vs2i.p C120, C422\n vs2i.p C030, C430\n vs2i.p C130, C432\n" \
    "vs2i.p C200, C500\n vs2i.p C300, C502\n vs2i.p C210, C510\n vs2i.p C310, C512\n" \
    "vs2i.p C220, C520\n vs2i.p C320, C522\n vs2i.p C230, C530\n vs2i.p C330, C532\n" \
    "vzero.q C400\n vfim.s S500, 4\n" \
    "vi2f.q C000, C000, 16\n vi2f.q C100, C100, 16\n vi2f.q C010, C010, 16\n vi2f.q C110, C110, 16\n" \
    "vi2f.q C020, C020, 16\n vi2f.q C120, C120, 16\n vi2f.q C030, C030, 16\n vi2f.q C130, C130, 16\n" \
    "sv.q C400,  0(%0)\n sv.q C400, 16(%0)\n sv.q C400, 32(%0)\n sv.q C400, 48(%0)\n" \
    "vi2f.q C200, C200, 16\n vi2f.q C300, C300, 16\n vi2f.q C210, C210, 16\n vi2f.q C310, C310, 16\n" \
    "vi2f.q C220, C220, 16\n vi2f.q C320, C320, 16\n vi2f.q C230, C230, 16\n vi2f.q C330, C330, 16\n" \
    "sv.q C400, 64(%0)\n sv.q C400, 80(%0)\n sv.q C400, 96(%0)\n sv.q C400,112(%0)\n" \
    "vadd.s S000, S000, S500\n" \
    "vmmul.q M400, M000, M600\n vmmul.q M500, M200, M700\n" \
    "vadd.q C000, C400, C500\n vadd.q C010, C410, C510\n vadd.q C020, C420, C520\n vadd.q C030, C430, C530\n" \
    "vsub.q C200, C400, C500\n vsub.q C210, C410, C510\n vsub.q C220, C420, C520\n vsub.q C230, C430, C530\n" \
    "vmmul.q M400, M100, M600\n vmmul.q M500, M300, M700\n" \
    "vadd.q C100, C400, C500\n vadd.q C110, C410, C510\n vadd.q C120, C420, C520\n vadd.q C130, C430, C530\n" \
    "vsub.q C300, C400, C500\n vsub.q C310, C410, C510\n vsub.q C320, C420, C520\n vsub.q C330, C430, C530\n"

/* the horizontal direction for the four pixel rows in M<l>00 and M<r>00: their left and right halves come into the same places */
#define ROWS(l, r) \
    "vmmul.q M400, E600, M" #l "00\n vmmul.q M500, E700, M" #r "00\n" \
    "vadd.q C" #l "00, C400, C500\n vadd.q C" #l "10, C410, C510\n vadd.q C" #l "20, C420, C520\n vadd.q C" #l "30, C430, C530\n" \
    "vsub.q C" #r "00, C400[w,z,y,x], C500[w,z,y,x]\n vsub.q C" #r "10, C410[w,z,y,x], C510[w,z,y,x]\n" \
    "vsub.q C" #r "20, C420[w,z,y,x], C520[w,z,y,x]\n vsub.q C" #r "30, C430[w,z,y,x], C530[w,z,y,x]\n"

/* these rows, cut to 0..255, to the offsets a, b, c, d */
#define PUT(l, r, a, b, c, d) \
    "vf2in.q C" #l "00, C" #l "00, 23\n vf2in.q C" #r "00, C" #r "00, 23\n vf2in.q C" #l "10, C" #l "10, 23\n vf2in.q C" #r "10, C" #r "10, 23\n" \
    "vf2in.q C" #l "20, C" #l "20, 23\n vf2in.q C" #r "20, C" #r "20, 23\n vf2in.q C" #l "30, C" #l "30, 23\n vf2in.q C" #r "30, C" #r "30, 23\n" \
    "vi2uc.q S" #l "00, C" #l "00\n vi2uc.q S" #r "00, C" #r "00\n vi2uc.q S" #l "10, C" #l "10\n vi2uc.q S" #r "10, C" #r "10\n" \
    "vi2uc.q S" #l "20, C" #l "20\n vi2uc.q S" #r "20, C" #r "20\n vi2uc.q S" #l "30, C" #l "30\n vi2uc.q S" #r "30, C" #r "30\n" \
    "sv.s S" #l "00, " #a "(%1)\n sv.s S" #r "00, " #a "+4(%1)\n sv.s S" #l "10, " #b "(%1)\n sv.s S" #r "10, " #b "+4(%1)\n" \
    "sv.s S" #l "20, " #c "(%1)\n sv.s S" #r "20, " #c "+4(%1)\n sv.s S" #l "30, " #d "(%1)\n sv.s S" #r "30, " #d "+4(%1)\n"

/* adds the pixels that are at the offsets a and b to the columns n and m of these rows and puts the sums there. vuc2ifs makes
 * x * 0x01010101 / 2 from a byte x; S500 (255 / 256) makes it x again. */
#define ADD(l, r, n, m, a, b) \
    "lv.s S400, " #a "(%1)\n lv.s S410, " #a "+4(%1)\n lv.s S420, " #b "(%1)\n lv.s S430, " #b "+4(%1)\n" \
    "vuc2ifs.s C400, S400\n vuc2ifs.s C410, S410\n vuc2ifs.s C420, S420\n vuc2ifs.s C430, S430\n" \
    "vi2f.q C400, C400, 23\n vi2f.q C410, C410, 23\n vi2f.q C420, C420, 23\n vi2f.q C430, C430, 23\n" \
    "vscl.q C400, C400, S500\n vscl.q C410, C410, S500\n vscl.q C420, C420, S500\n vscl.q C430, C430, S500\n" \
    "vadd.q C400, C400, C" #l #n "0\n vadd.q C410, C410, C" #r #n "0\n vadd.q C420, C420, C" #l #m "0\n vadd.q C430, C430, C" #r #m "0\n" \
    "vf2in.q C400, C400, 23\n vf2in.q C410, C410, 23\n vf2in.q C420, C420, 23\n vf2in.q C430, C430, 23\n" \
    "vi2uc.q S400, C400\n vi2uc.q S410, C410\n vi2uc.q S420, C420\n vi2uc.q S430, C430\n" \
    "sv.s S400, " #a "(%1)\n sv.s S410, " #a "+4(%1)\n sv.s S420, " #b "(%1)\n sv.s S430, " #b "+4(%1)\n"

static void idct_put(int16_t *f, uint8_t *d)
{
    __asm__ volatile(COLUMNS ROWS(0, 1) PUT(0, 1, 0, 16, 32, 48) ROWS(2, 3) PUT(2, 3, 112, 96, 80, 64) : : "r"(f), "r"(d) : "memory");
}

static void idct_add(int16_t *f, uint8_t *d)
{
    __asm__ volatile(COLUMNS
                     ROWS(0, 1) "vfim.s S500, 0.99609375\n" ADD(0, 1, 0, 1, 0, 16) ADD(0, 1, 2, 3, 32, 48)
                     ROWS(2, 3) "vfim.s S500, 0.99609375\n" ADD(2, 3, 0, 1, 112, 96) ADD(2, 3, 2, 3, 80, 64) : : "r"(f), "r"(d) : "memory");
}

/* The whole macroblock gets new values: its lines need not be read into the cache (create dirty exclusive). */
static inline void new_lines(uint8_t *d, int bytes)
{
    int i;

    for (i = 0; i < bytes; i += 64) {
        __asm__ volatile("cache 0x18, 0(%0)" : : "r"(d + i) : "memory");
    }
}

#else

static void idct_init(void) { }
static inline void new_lines(uint8_t *d, int bytes) { (void)d, (void)bytes; }

static void idct(int16_t *f, float *out)
{
    float t[8][8]; /* column of coefficients, pixel row */
    int x, y, u, k;

    for (u = 0; u < 8; u++) {
        for (y = 0; y < 4; y++) {
            float even = 0, odd = 0;

            for (k = 0; k < 4; k++) {
                even += (f[k * 8 + u] + (k + u ? 0.0f : 4.0f)) * s_even[y][k];
                odd += f[(k + 4) * 8 + u] * s_odd[y][k];
            }
            t[u][y] = even + odd;
            t[u][7 - y] = even - odd;
        }
    }
    for (y = 0; y < 8; y++) {
        for (x = 0; x < 4; x++) {
            float even = 0, odd = 0;

            for (k = 0; k < 4; k++) {
                even += t[k][y] * s_even[x][k];
                odd += t[k + 4][y] * s_odd[x][k];
            }
            out[y * 8 + x] = even + odd;
            out[y * 8 + 7 - x] = even - odd;
        }
    }
    memset(f, 0, 128);
}

static inline int cut(float v) { return v < 0 ? 0 : v >= 255 ? 255 : (int)v; }

static void idct_put(int16_t *f, uint8_t *d)
{
    float v[64];
    int i;

    idct(f, v);
    for (i = 0; i < 64; i++) {
        d[(i >> 3) * 16 + (i & 7)] = cut(v[i]);
    }
}

static void idct_add(int16_t *f, uint8_t *d)
{
    float v[64];
    int i;

    idct(f, v);
    for (i = 0; i < 64; i++) {
        uint8_t *p = &d[(i >> 3) * 16 + (i & 7)];

        *p = cut(*p + v[i]);
    }
}

#endif

/* A block with nothing but f[0] (and f[63] = 1, which only decides the direction of an exact half): all pixels are the same. */
static inline int flat(int16_t *f, int *other)
{
    int dc = f[0], v = (dc + 4) >> 3;

    f[0] = f[63] = 0;
    *other = v - ((dc & 7) == 4); /* the pixels with x + y odd */
    return v;
}

static inline uint32_t four(int v) { return (v < 0 ? 0 : v > 255 ? 255 : v) * 0x01010101u; }

static void flat_put(int16_t *f, uint8_t *d)
{
    int other, v = flat(f, &other), y;
    uint32_t a = four(v), b = four(other), even = (a & 0x00FF00FF) | (b & 0xFF00FF00), odd = (b & 0x00FF00FF) | (a & 0xFF00FF00);

    for (y = 0; y < 8; y += 2, d += 32) {
        uint32_t *p = (uint32_t *)d;

        p[0] = p[1] = even;
        p[4] = p[5] = odd;
    }
}

static void flat_add(int16_t *f, uint8_t *d)
{
    int other, v = flat(f, &other), x, y;

    if (v == 0 && other == 0) {
        return;
    }
    for (y = 0; y < 8; y++, d += 16) {
        for (x = 0; x < 8; x++) {
            int p = d[x] + ((x ^ y) & 1 ? other : v);

            d[x] = p < 0 ? 0 : p > 255 ? 255 : p;
        }
    }
}

/* ---------------------------------------------------------------- the stream, most significant bit first */

static const uint8_t *s_data;
static uint32_t s_pos, s_end;   /* bits */
static int s_predictor[3];      /* of the DC coefficients: Y, Cb, Cr */
static int s_dcShift;           /* 3, 2, 1: intra_dc_precision 0, 1, 2 */
static int16_t s_block[64] __attribute__((aligned(64)));

/* the next bits from the top; at least 25 are valid */
static inline uint32_t peek(const uint8_t *data, uint32_t pos)
{
    struct { uint32_t v; } __attribute__((packed)) const *p = (const void *)(data + (pos >> 3));

    return __builtin_bswap32(p->v) << (pos & 7);
}

static inline int read_code(const uint16_t *t, int bits) /* -1 = no such code */
{
    int e = t[peek(s_data, s_pos) >> (32 - bits)];

    s_pos += e & 255;
    return e ? e >> 8 : -1;
}

static int read_increment(void)
{
    int sum = 0, v;

    while ((v = read_code(s_increment, 11)) > 132 && s_pos < s_end) {
        sum += v == 133 ? 33 : 0;
    }
    return v < 0 ? -1 : sum + v;
}

/* B-10 with its sign; there are no residual bits */
static int read_motion(void)
{
    uint32_t w = peek(s_data, s_pos);
    int e;

    if (w >> 31) {
        s_pos++;
        return 0;
    }
    e = s_motion[w >> 22 & 511];
    if (!e) {
        s_pos = s_end + 1;
        return 0;
    }
    s_pos += (e & 255) + 2;
    return w << ((e & 255) + 1) >> 31 ? -(e >> 8) : e >> 8;
}

/* a coefficient, dequantised and cut to 12 bits, into s_block. e: the code's entry, q: the weight's */
static inline int put_coef(uint32_t e, uint32_t q)
{
    int v = ((int32_t)e >> 16) * (int32_t)(q >> 16);

    v = (v + (v >> 31 & 31)) >> 5;
    v = v > 2047 ? 2047 : v < -2048 ? -2048 : v;
    *(int16_t *)((uint8_t *)s_block + (q & 0xFFFF)) = v;
    return v;
}

/* The codes of a block up to its end; the last coefficient is made so that the sum of all is odd (ISO/IEC 13818-2 7.4).
 * n: the place that is filled last; odd: 1 for blocks that are not intra. Returns the last place, -1 = bad. */
static int read_coefs(const Coefs *t, const uint32_t *weight, int n, int sum, int odd)
{
    const uint8_t *data = s_data;
    uint32_t pos = s_pos;

    for (;;) {
        uint32_t w = peek(data, pos), e = t->first[w >> 23];
        int run = e >> 8 & 255, v;

        if (n + run < 64) {
            n += run;
            pos += e & 255;
            sum ^= put_coef(e, weight[n]);
            e = t->first[w << (e & 31) >> 23]; /* 9 more bits are always there */
            run = e >> 8 & 255;
            if (n + run < 64) {
                n += run;
                pos += e & 255;
                sum ^= put_coef(e, weight[n]);
                continue;
            }
        }
        if (run == E_END) {
            pos += e & 255;
            break;
        }
        w = peek(data, pos);
        if (run == E_ESCAPE) { /* 6 bits run, 12 bits level */
            v = (int32_t)(w << 12) >> 20;
            if ((v & 2047) == 0) {
                return -1;
            }
            e = (uint32_t)(2 * v + (v < 0 ? -odd : odd)) << 16 | ((w << 6 >> 26) + 1) << 8 | 24;
        } else if (run != E_LONG) {
            return -1;
        } else if (w >> 24) {
            e = t->middle[w >> 19];
        } else {
            e = t->last[w >> 16];
            if (w << (e & 31) >> 31) {
                e = (uint32_t)-((int32_t)e >> 16) << 16 | (e & 0xFFFF);
            }
            e++;
        }
        n += e >> 8 & 255;
        if (n > 63) {
            return -1;
        }
        pos += e & 255;
        sum ^= put_coef(e, weight[n]);
    }
    s_pos = pos;
    s_block[63] ^= ~sum & 1;
    return n;
}

static int intra_block(int component, uint8_t *d)
{
    uint32_t w = peek(s_data, s_pos);
    int e = s_dcSize[component != 0][w >> 22], size = e >> 8, dc, n;

    if (!e) {
        return -1;
    }
    w <<= e & 255;
    s_pos += (e & 255) + size;
    if (size) {
        int v = w >> (32 - size);

        s_predictor[component] += w >> 31 ? v : v - (1 << size) + 1;
    }
    dc = s_predictor[component] << s_dcShift;
    s_block[0] = dc;
    n = read_coefs(&s_intra, s_weight[0], 0, dc, 0);
    if (n > 0) {
        idct_put(s_block, d);
    } else if (n == 0) {
        flat_put(s_block, d);
    }
    return n;
}

static int inter_block(uint8_t *d)
{
    uint32_t w = peek(s_data, s_pos);
    int n = -1, sum = 0;

    if (w >> 31) { /* the first coefficient has a short code for +-1 at the place 0 */
        int v = s_weight[1][0] >> 16;

        v = v * 3 >> 5;
        v = v > 2047 ? 2047 : v;
        s_block[0] = sum = w << 1 >> 31 ? -v : v;
        s_pos += 2;
        n = 0;
    }
    n = read_coefs(&s_inter, s_weight[1], n, sum, 1);
    if (n > 0) {
        idct_add(s_block, d);
    } else if (n == 0) {
        flat_add(s_block, d);
    }
    return n;
}

/* the six blocks of a macroblock; below: from its upper to its lower half of Y */
static int intra_macroblock(uint8_t *y, int below, uint8_t *cb, uint8_t *cr)
{
    return intra_block(0, y) | intra_block(0, y + 8) | intra_block(0, y + below) | intra_block(0, y + below + 8) | intra_block(1, cb) |
           intra_block(2, cr);
}

/* ---------------------------------------------------------------- motion compensation */

/* A row of words 4 bytes wide each, moved by shift bits. In a plane the word behind the 4th of a block is in the next block, 128 bytes on. */
#define WORD(i) s[(i) < 4 ? (i) : (i) + 28]

static inline __attribute__((always_inline)) void copy_rows(const uint32_t *s, uint32_t *d, int rows, int words, int first, int shift)
{
    int i;

    do {
        if (shift == 0) {
            for (i = 0; i < words; i++) {
                d[i] = WORD(first + i);
            }
        } else {
            uint32_t a = WORD(first), b;

            for (i = 0; i < words; i++) {
                b = WORD(first + i + 1);
                d[i] = a >> shift | b << (32 - shift);
                a = b;
            }
        }
        s += 4;
        d += 4;
    } while (--rows);
}

static inline __attribute__((always_inline)) void copy_part(const uint8_t *s, uint8_t *d, int rows, int words, int x)
{
    const uint32_t *from = (const uint32_t *)s;
    uint32_t *to = (uint32_t *)d;
    int shift = (x & 3) * 8;

    if (shift == 0) {
        switch (x >> 2 & 3) {
        case 0: copy_rows(from, to, rows, words, 0, 0); break;
        case 1: copy_rows(from, to, rows, words, 1, 0); break;
        case 2: copy_rows(from, to, rows, words, 2, 0); break;
        case 3: copy_rows(from, to, rows, words, 3, 0); break;
        }
    } else {
        switch (x >> 2 & 3) {
        case 0: copy_rows(from, to, rows, words, 0, shift); break;
        case 1: copy_rows(from, to, rows, words, 1, shift); break;
        case 2: copy_rows(from, to, rows, words, 2, shift); break;
        case 3: copy_rows(from, to, rows, words, 3, shift); break;
        }
    }
}

static void copy_luma(const uint8_t *s, uint8_t *d, int rows, int x) { copy_part(s, d, rows, 4, x); }
static void copy_chroma(const uint8_t *s, uint8_t *d, int rows, int x) { copy_part(s, d, rows, 2, x); }

/* a square of size 16 or 8 at x, y of a plane; row: bytes of a row of blocks */
static inline void copy_square(const uint8_t *plane, int row, int x, int y, uint8_t *d, int dRow, int size)
{
    const uint8_t *s = plane + (y >> 3) * row + (x >> 4) * 128;
    int skip = y & 7, at = 0, rows;

    while (at < size) {
        rows = 8 - skip;
        if (rows > 8 - (at & 7)) {
            rows = 8 - (at & 7);
        }
        if (rows > size - at) {
            rows = size - at;
        }
        (size == 16 ? copy_luma : copy_chroma)(s + skip * 16, d + (at >> 3) * dRow + (at & 7) * 16, rows, x);
        at += rows;
        skip += rows;
        if (skip == 8) {
            skip = 0;
            s += row;
        }
    }
}

/* the same with places outside of the picture, which are black */
static void copy_square_edge(const uint8_t *plane, int width, int height, int x, int y, uint8_t *d, int dRow, int size, int black)
{
    int i, k;

    for (i = 0; i < size; i++) {
        for (k = 0; k < size; k++) {
            int px = x + k, py = y + i;

            d[(i >> 3) * dRow + (i & 7) * 16 + k] =
                (unsigned)px < (unsigned)width && (unsigned)py < (unsigned)height ? plane[((py >> 3) * width + (px >> 4) * 16) * 8 + (py & 7) * 16 + (px & 15)] : black;
        }
    }
}

/* ---------------------------------------------------------------- pictures */

static void weights(int inter, int scale)
{
    static const uint8_t place[8] = { 0, 4, 1, 5, 2, 6, 3, 7 };
    int i;

    if (s_weightScale[inter] != scale) {
        s_weightScale[inter] = scale;
        for (i = 0; i < 64; i++) {
            int k = s_zigzag[i];

            s_weight[inter][i] = s_matrix[inter][k] * scale << 16 | (place[k >> 3] * 8 + place[k & 7]) * 2;
        }
    }
}

void ipu_init(void)
{
    coef_table(&s_inter, s_b14, sizeof s_b14 / sizeof *s_b14, 1);
    coef_table(&s_intra, s_b15, sizeof s_b15 / sizeof *s_b15, 0);
    TABLE(s_increment, 11, s_b1);
    TABLE(s_motion, 9, s_b10);
    TABLE(s_pattern, 9, s_b9);
    TABLE(s_dcSize[0], 10, s_b12);
    TABLE(s_dcSize[1], 10, s_b13);
    idct_init();
}

void ipu_matrices(const uint8_t *intra, const uint8_t *inter)
{
    memcpy(s_matrix[0], intra, 64);
    memcpy(s_matrix[1], inter, 64);
    s_weightScale[0] = s_weightScale[1] = 0;
}

/* control: the flags of IPU_CTRL; the scan and scale types that no file uses are refused */
static int start(const uint8_t *data, uint32_t bytes, uint32_t control)
{
    int precision = control >> 16 & 3;

    if ((control & 0x500000) || precision == 3) {
        return 0;
    }
    s_data = data;
    s_pos = 0;
    s_end = bytes * 8;
    s_dcShift = 3 - precision;
    s_predictor[0] = s_predictor[1] = s_predictor[2] = 128 << precision;
    memset(s_block, 0, sizeof s_block);
    return 1;
}

int ipu_picture(const uint8_t *chunk, const uint8_t *reference, uint8_t *out)
{
    int width = chunk[11] * 16, height = chunk[12] * 16, predicted = chunk[8], lower = width * 8, x, y;
    int toCb = width * height, toCr = toCb + width * height / 4; /* from the plane Y to the others */

    if (!start(chunk + 16, *(const uint32_t *)chunk, chunk[14] << 20 | (chunk[15] & 1) << 22 | chunk[15] >> 1 << 16)) {
        return -1;
    }
    weights(0, chunk[9] * 2);
    weights(1, chunk[10] * 2);
    for (y = 0; y < height; y += 16) {
        for (x = 0; x < width; x += 16) {
            uint8_t *luma = out + y * width + x * 8, *cb = out + toCb + y * width / 4 + (x >> 5) * 128 + (x & 16) / 2, *cr = cb + toCr - toCb;
            int mode = 2, bad = 0;

            new_lines(luma, 128);
            new_lines(luma + lower, 128);
            if (!(x & 16)) {
                new_lines(cb, 128);
                new_lines(cr, 128);
            }
            if (predicted) { /* 1 motion and differences, 2 intra, 3 motion */
                mode = read_increment();
                while (read_increment() == 35) { }
            } else if (peek(s_data, s_pos++) >> 31 == 0) {
                return -1;
            }
            if (mode == 2) {
                bad = intra_macroblock(luma, lower, cb, cr);
            } else if (mode == 1 || mode == 3) {
                int px = x + read_motion() * 16, py = y + read_motion() * 16;

                px += read_motion();
                py += read_motion();
                if (px >= 0 && py >= 0 && px <= width - 16 && py <= height - 16) {
                    copy_square(reference, lower, px, py, luma, lower, 16);
                    copy_square(reference + toCb, lower / 2, px >> 1, py >> 1, cb, 0, 8);
                    copy_square(reference + toCr, lower / 2, px >> 1, py >> 1, cr, 0, 8);
                } else {
                    copy_square_edge(reference, width, height, px, py, luma, lower, 16, 0);
                    copy_square_edge(reference + toCb, width / 2, height / 2, px >> 1, py >> 1, cb, 0, 8, 128);
                    copy_square_edge(reference + toCr, width / 2, height / 2, px >> 1, py >> 1, cr, 0, 8, 128);
                }
                if (mode == 1) {
                    int pattern = read_code(s_pattern, 9);

                    bad = pattern;
                    bad |= pattern & 32 ? inter_block(luma) : 0;
                    bad |= pattern & 16 ? inter_block(luma + 8) : 0;
                    bad |= pattern & 8 ? inter_block(luma + lower) : 0;
                    bad |= pattern & 4 ? inter_block(luma + lower + 8) : 0;
                    bad |= pattern & 2 ? inter_block(cb) : 0;
                    bad |= pattern & 1 ? inter_block(cr) : 0;
                }
            } else {
                return -1;
            }
            if (bad < 0 || s_pos > s_end) {
                return -1;
            }
        }
    }
    return predicted && read_increment() != 4 ? -1 : 0;
}

/* The PAL discs' movies were made of 30 pictures a second: of five pictures three have their even lines from one moment and the odd lines from another.
 * Such a picture is known by blocks in which each line differs from both neighbours, but not from the next ones of its own half. Every fourth block is
 * looked at, and one block in a hundred is enough. The pictures of the NTSC discs are whole. */
int ipu_mixed(const uint8_t *luma, int width, int height)
{
    const int blocks = width * height / 128;
    int i, x, y, mixed = 0;

    for (i = 1; i < blocks; i += 4) {
        const uint8_t *b = luma + i * 128;
        int near = 0, far = 0;

        for (x = 1; x < 16; x += 4) {
            for (y = 2; y < 6; y++) {
                int v = b[y * 16 + x];

                near += (v - b[y * 16 + x - 16]) * (v - b[y * 16 + x + 16]) > 36;
                far += (v - b[y * 16 + x - 32]) * (v - b[y * 16 + x + 32]) > 36;
            }
        }
        mixed += near >= 8 && far * 4 <= near;
    }
    return mixed * 100 >= blocks / 4;
}

/* ---------------------------------------------------------------- IDEC */

static inline uint32_t channel(int v)
{
    v = (v + 1) >> 1;
    return v < 0 ? 0 : v > 255 ? 255 : v;
}

static void *tile(const uint8_t *luma, const uint8_t *chroma, int format, void *out)
{
    uint32_t *out32 = out;
    uint16_t *out16 = out;
    int x, y;

    for (y = 0; y < 16; y++) {
        const uint8_t *c = chroma + (y >> 1) * 16;

        for (x = 0; x < 16; x++) {
            int l = luma[y * 16 + x] - 16, cb = c[x >> 1] - 128, cr = c[(x >> 1) + 8] - 128;
            uint32_t red, green, blue;

            l = l < 0 ? 0 : l * IPU_Y >> 6;
            red = channel(l + (cr * IPU_RCR >> 6));
            green = channel(l + (-cb * IPU_GCB >> 6) + (-cr * IPU_GCR >> 6));
            blue = channel(l + (cb * IPU_BCB >> 6));
            if (format == IPU_RGB32) {
                *out32++ = 0x80000000 | blue << 16 | green << 8 | red;
            } else {
                *out16++ = blue >> 3 << 10 | green >> 3 << 5 | red >> 3;
            }
        }
    }
    return format == IPU_RGB32 ? (void *)out32 : (void *)out16;
}

int ipu_tiles(IpuStream *s, int width, int height, int format, void *out)
{
    static uint8_t block[384] __attribute__((aligned(64)));
    int x, y, lower = width * 8;

    if (!start(s->data, s->bytes, s->control)) {
        return -1;
    }
    s_pos = s->pos;
    weights(0, 1 * 2);
    for (y = 0; y < height; y += 16) {
        for (x = 0; x < width; x += 16) {
            uint32_t w = peek(s_data, s_pos);
            int bad;

            if (w >> 30 == 1) { /* with a new quantiser */
                weights(0, (w << 2 >> 27) * 2);
                s_pos += 7;
            } else if (w >> 31) {
                s_pos++;
            } else {
                return -1;
            }
            if (format == IPU_PLANES) {
                uint8_t *cb = (uint8_t *)out + width * height + y * width / 4 + (x >> 5) * 128 + (x & 16) / 2;

                bad = intra_macroblock((uint8_t *)out + y * width + x * 8, lower, cb, cb + width * height / 4);
            } else {
                bad = intra_macroblock(block, 128, block + 256, block + 256 + 8);
                out = tile(block, block + 256, format, out);
            }
            if (bad < 0 || s_pos > s_end || (x + y < width + height - 32 && read_increment() != 1)) {
                return -1;
            }
        }
    }
    s->pos = (s_pos + 7) & ~7; /* the start code behind the picture */
    return 0;
}

uint32_t ipu_next(const IpuStream *s)
{
    const uint8_t *p = s->data + (s->pos >> 3), *end = s->data + s->bytes - 3;

    for (; p < end; p += p[2] > 1 ? 3 : 1) {
        if (p[2] == 1 && !p[0] && !p[1]) {
            return (p + 4 - s->data) * 8;
        }
    }
    return s->pos;
}
