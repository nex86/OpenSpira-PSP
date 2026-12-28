/* The loops over a character's vertices on the PSP's vector unit: skinning (sg_c.h has the plain C version and describes the records), the
 * length of normals, and the rods of the cloth (ch_113FF8.c). tests/vfpu_test.c compares both versions. */
#pragma once

typedef struct { unsigned int v; } __attribute__((packed)) VfpuWord;
#define VFPU_WORD(p) (((const VfpuWord *)(p))->v) /* from any address */

/* C000 to C030. matrix: rows 0..2 for x, y, z and row 3 the translation, which normals do not have; the results' w is 1 */
static inline void vfpu_skin_matrix(const Vec4 *matrix, int point)
{
    __asm__ volatile("lv.q C000, 0(%0)\n\tlv.q C010, 16(%0)\n\tlv.q C020, 32(%0)" : : "r"(matrix));
    if (point) {
        __asm__ volatile("lv.q C030, 48(%0)" : : "r"(matrix));
    } else {
        __asm__ volatile("vzero.q C030");
    }
    __asm__ volatile("vzero.t R003\n\tvone.s S033");
}

/* Two records at once, from an address that is a multiple of 4. LOAD leaves the vertices at C110 and C120, C200 and C210 are the results. */
#define VFPU_SKIN_PAIR(LOAD, WEIGHT) LOAD "vhtfm4.q C200, E000, C110\n\tvhtfm4.q C210, E000, C120\n\t" WEIGHT
#define VFPU_SKIN_STORE "sv.q C200, 0(%0)\n\tsv.q C210, 0(%1)"
#define VFPU_SKIN_ADD "lv.q C300, 0(%0)\n\tvadd.t C200, C200, C300\n\tsv.q C200, 0(%0)\n\tlv.q C310, 0(%1)\n\tvadd.t C210, C210, C310\n\tsv.q C210, 0(%1)"
#define VFPU_SKIN_WEIGHTS(a, b) "vscl.t C200, C200, " a "\n\tvscl.t C210, C210, " b "\n\t"
/* 8 bytes: x, y, z, and the index or weight and index as bytes */
#define VFPU_SKIN_LOAD "ulv.q C100, 0(%2)\n\tvs2i.p C110, C100\n\tvs2i.p C120, C102\n\tvi2f.q C110, C110, 16\n\tvi2f.q C120, C120, 16\n\t"
#define VFPU_SKIN_BYTES "vuc2ifs.s C220, S101\n\tvuc2ifs.s C230, S103\n\tvi2f.s S222, S222, 31\n\tvi2f.s S232, S232, 31\n\t" /* 255 is 1 */
/* 10 bytes: x, y, z and two numbers, which are at S113, S123 and S132, S133 */
#define VFPU_SKIN_LOAD10 "ulv.q C100, 0(%2)\n\tlv.s S130, 16(%2)\n\tvs2i.p C110, C100\n\tvs2i.p C120, C102\n\tvs2i.s C132, S130\n\t" \
                         "vi2f.q C110, C110, 16\n\tvi2f.q C120, C120, 16\n\tvi2f.p C132, C132, 16\n\tvmov.q C120, C120[y,z,w,x]\n\t"
#define VFPU_SKIN_ASM(text, a, b, p) __asm__ volatile(text : : "r"(a), "r"(b), "r"(p) : "memory")

/* One record from any address. how: 0 = as it is, 1 = times the weight, 2 = that is added to what is there */
static inline void vfpu_skin_one(Vec4 *dst, const u16 *record, float weight, int how)
{
    __asm__ volatile("mtv %0, S100\n\tmtv %1, S101\n\tvs2i.p C110, C100\n\tvi2f.q C110, C110, 16\n\tvhtfm4.q C200, E000, C110"
                     : : "r"(VFPU_WORD(record)), "r"((unsigned int)record[2]));
    if (how) {
        __asm__ volatile("mtv %0, S131\n\tvscl.t C200, C200, S131" : : "r"(weight));
    }
    if (how == 2) {
        __asm__ volatile("lv.q C300, 0(%0)\n\tvadd.t C200, C200, C300" : : "r"(dst) : "memory");
    }
    __asm__ volatile("sv.q C200, 0(%0)" : : "r"(dst) : "memory");
}

/* the vertices of one bone only; returns the end of the records */
static inline const u16 *vfpu_skin_set(const u16 *records, int count, Vec4 *dst)
{
    if (!((unsigned int)records & 2)) {
        for (; count > 1; count -= 2, records += 8) {
            VFPU_SKIN_ASM(VFPU_SKIN_PAIR(VFPU_SKIN_LOAD, "") VFPU_SKIN_STORE, &dst[records[3]], &dst[records[7]], records);
        }
    }
    for (; count > 0; count--, records += 4) {
        vfpu_skin_one(&dst[records[3]], records, 1, 0);
    }
    return records;
}

static inline void vfpu_envelope8(const u16 *records, Vec4 *dst, const Vec4 *matrix, int point)
{
    int count, add;

    vfpu_skin_matrix(matrix, point);
    records = vfpu_skin_set(records + 2, records[0], dst);
    for (add = 0; add < 2; add++) {
        while (records[0] != 0xFFFF) {
            Vec4 *page = dst + records[1] * 256;

            count = records[0];
            records += 2;
            if (count == 0) {
                break;
            }
            if (!((unsigned int)records & 2)) {
                for (; count > 1; count -= 2, records += 8) {
                    Vec4 *a = &page[((const u8 *)records)[7]], *b = &page[((const u8 *)records)[15]];

                    if (add) {
                        VFPU_SKIN_ASM(VFPU_SKIN_PAIR(VFPU_SKIN_LOAD VFPU_SKIN_BYTES, VFPU_SKIN_WEIGHTS("S222", "S232")) VFPU_SKIN_ADD, a, b, records);
                    } else {
                        VFPU_SKIN_ASM(VFPU_SKIN_PAIR(VFPU_SKIN_LOAD VFPU_SKIN_BYTES, VFPU_SKIN_WEIGHTS("S222", "S232")) VFPU_SKIN_STORE, a, b, records);
                    }
                }
            }
            for (; count > 0; count--, records += 4) {
                vfpu_skin_one(&page[records[3] >> 8], records, (records[3] & 0xFF) / 255.0f, 1 + add);
            }
        }
        records += 2;
    }
}

static inline void vfpu_envelope16(const u16 *records, Vec4 *dst, const Vec4 *matrix, int point)
{
    const int index = point ? 3 : 4, weight = 7 - index; /* for normals the other way round */
    int count, add;

    vfpu_skin_matrix(matrix, point);
    records = vfpu_skin_set(records + 2, records[0], dst);
    __asm__ volatile("mtv %0, S130\n\tvscl.t C000, C000, S130\n\tvscl.t C010, C010, S130\n\tvscl.t C020, C020, S130\n\tvscl.t C030, C030, S130" : : "r"(0.0001f));
    for (add = 0; add < 2; add++) {
        count = *records++;
        if ((unsigned int)records & 2 && count > 0) {
            vfpu_skin_one(&dst[records[index]], records, records[weight], 1 + add);
            count--, records += 5;
        }
        for (; count > 1; count -= 2, records += 10) {
            Vec4 *a = &dst[records[index]], *b = &dst[records[5 + index]];

            if (point) {
                if (add) {
                    VFPU_SKIN_ASM(VFPU_SKIN_PAIR(VFPU_SKIN_LOAD10, VFPU_SKIN_WEIGHTS("S123", "S133")) VFPU_SKIN_ADD, a, b, records);
                } else {
                    VFPU_SKIN_ASM(VFPU_SKIN_PAIR(VFPU_SKIN_LOAD10, VFPU_SKIN_WEIGHTS("S123", "S133")) VFPU_SKIN_STORE, a, b, records);
                }
            } else if (add) {
                VFPU_SKIN_ASM(VFPU_SKIN_PAIR(VFPU_SKIN_LOAD10, VFPU_SKIN_WEIGHTS("S113", "S132")) VFPU_SKIN_ADD, a, b, records);
            } else {
                VFPU_SKIN_ASM(VFPU_SKIN_PAIR(VFPU_SKIN_LOAD10, VFPU_SKIN_WEIGHTS("S113", "S132")) VFPU_SKIN_STORE, a, b, records);
            }
        }
        if (count > 0) {
            vfpu_skin_one(&dst[records[index]], records, records[weight], 1 + add);
            records += 5;
        }
    }
}

/* every vector's xyz to length 1; w stays. A vector of length 0 stays, too. */
static inline void vfpu_normalize(Vec4 *v, int count)
{
    __asm__ volatile("mtv %0, S010" : : "r"(1e-30f));
    for (; count > 0; count--, v++) {
        __asm__ volatile("lv.q C000, 0(%0)\n\tvdot.t S011, C000, C000\n\tvmax.s S011, S011, S010\n\tvrsq.s S011, S011\n\tvscl.t C000, C000, S011\n\t"
                         "sv.q C000, 0(%0)" : : "r"(v) : "memory");
    }
}

/* A rod keeps the distance of two points: at most (VFPU_GT) or exactly its length, by moving the second point, or both by the half. (At
 * least: plain C is as fast, most of those have nothing to do.) C000, C010: the points, C020: from the first to the second, S030: 1 / distance, S032: length, S033: its square */
#define VFPU_ROD_LOAD "lv.q C000, 0(%0)\n\tlv.q C010, 0(%1)\n\tlv.s S032, 4(%2)\n\tlv.s S033, 8(%2)\n\tvsub.t C020, C010, C000\n\tvdot.t S031, C020, C020\n\t"
#define VFPU_ROD_ONE "vmax.s S030, S031, S130\n\tvrsq.s S030, S030\n\tvmul.s S030, S030, S032\n\tvscl.t C100, C020, S030\n\tvadd.t C100, C000, C100\n\tvmov.s S103, S003\n\t"
#define VFPU_ROD_BOTH "vmax.s S030, S031, S130\n\tvrsq.s S030, S030\n\tvmul.s S030, S030, S032\n\tvocp.s S030, S030\n\tvmul.s S030, S030, S131\n\tvscl.t C020, C020, S030\n\t" \
                      "vmov.q C100, C000\n\tvmov.q C110, C010\n\tvadd.t C100, C000, C020\n\tvsub.t C110, C010, C020\n\t"
#define VFPU_RODS(name, one, both, compare, else_one, else_both) \
    static inline void name(const short *rod, int n, float *points) \
    { \
        __asm__ volatile("mtv %0, S130\n\tmtv %1, S131" : : "r"(1e-30f), "r"(0.5f)); \
        for (; n > 0; n--, rod += 6) { \
            float *a = points + rod[0] * 4, *b = points + rod[1] * 4; \
            __asm__ volatile(VFPU_ROD_LOAD one both compare else_one else_both : : "r"(a), "r"(b), "r"(rod) : "memory"); \
        } \
    }
#define VFPU_GT "vcmp.s GT, S031, S033\n\t"
#define VFPU_KEEP_ONE "vcmovf.q C100, C010, 0\n\t"
#define VFPU_KEEP_BOTH "vcmovf.q C100, C000, 0\n\tvcmovf.q C110, C010, 0\n\t"
#define VFPU_STORE_ONE "sv.q C100, 0(%1)"
#define VFPU_STORE_BOTH "sv.q C100, 0(%0)\n\tsv.q C110, 0(%1)"
VFPU_RODS(vfpu_rod_max_pin, VFPU_ROD_ONE, "", VFPU_GT VFPU_KEEP_ONE, VFPU_STORE_ONE, "")
VFPU_RODS(vfpu_rod_max, "", VFPU_ROD_BOTH, VFPU_GT VFPU_KEEP_BOTH, "", VFPU_STORE_BOTH)
VFPU_RODS(vfpu_rod_fix_pin, VFPU_ROD_ONE, "", "", VFPU_STORE_ONE, "")
VFPU_RODS(vfpu_rod_fix, "", VFPU_ROD_BOTH, "", "", VFPU_STORE_BOTH)

/* What the cloth's points are pushed out of: a sphere (axis 0), one that is longer along the axis (a length along it counts axis[3] times), or the side of a
 * plane that the axis points away from */
typedef struct {
    float center[4], axis[4], radius, square;
    int plane, pad;
} __attribute__((aligned(16))) ClothShape;

/* The start of a step: the first pinned points are where the skin is, the rest up to count goes on with its speed (is not 0: total points behind it) and force */
static inline void vfpu_cloth_start(Vec4 *point, int pinned, int count, const Vec4 *skin, const unsigned short *index, int total, int speed, const float *force)
{
    Vec4 *end = point + pinned;

    for (; point < end; point++) {
        __asm__ volatile("lv.q C000, 0(%0)\n\tsv.q C000, 0(%1)" : : "r"(&skin[*index++]), "r"(point) : "memory");
    }
    __asm__ volatile("ulv.q C100, 0(%0)\n\tvzero.s S103" : : "r"(force) : "memory");
    for (end += count - pinned; point < end; point++) {
        if (speed) {
            __asm__ volatile("lv.q C000, 0(%0)\n\tlv.q C010, 0(%1)\n\tvadd.t C010, C100, C010\n\tvadd.t C000, C000, C010\n\tsv.q C000, 0(%0)"
                             : : "r"(point), "r"(point + total) : "memory");
        } else {
            __asm__ volatile("lv.q C000, 0(%0)\n\tvadd.t C000, C000, C100\n\tsv.q C000, 0(%0)" : : "r"(point) : "memory");
        }
    }
}

/* The end of a step: out of the shapes, to the skin; the way since the last step, times damp, is the speed. C000: the point, C010: from the center, S031: the
 * distance's square */
static inline void vfpu_cloth_end(Vec4 *point, int count, Vec4 *skin, const unsigned short *index, int total, float damp, const ClothShape *shapes, int n)
{
    const ClothShape *s, *last = shapes + n;

    __asm__ volatile("mtv %0, S130\n\tmtv %1, S131\n\tmtv %2, S132" : : "r"(1e-30f), "r"(damp), "r"(1.2f));
    for (; count > 0; count--, point++) {
        __asm__ volatile("lv.q C000, 0(%0)\n\tvone.s S003" : : "r"(point) : "memory");
        for (s = shapes; s < last; s++) {
            __asm__ volatile("lv.q C100, 0(%0)\n\tlv.q C110, 16(%0)\n\tvsub.t C010, C000, C100\n\tvdot.t S030, C010, C110" : : "r"(s) : "memory");
            if (s->plane) {
                __asm__ volatile("vmin.s S030, S030, S030[0]\n\tvmul.s S030, S030, S132\n\tvscl.t C020, C110, S030\n\tvsub.t C000, C000, C020");
            } else {
                __asm__ volatile("lv.q C120, 32(%0)\n\tvscl.t C020, C110, S030\n\tvmul.s S023, S030, S113\n\tvsub.t C020, C010, C020\n\t"
                                 "vdot.q S031, C020, C020\n\tvmax.s S033, S031, S130\n\tvrsq.s S033, S033\n\tvmul.s S033, S033, S120\n\t"
                                 "vscl.t C010, C010, S033\n\tvadd.t C010, C100, C010\n\tvcmp.s LT, S031, S121\n\tvcmovt.t C000, C010, 0" : : "r"(s) : "memory");
            }
        }
        __asm__ volatile("lv.q C100, 0(%0)\n\tsv.q C000, 0(%2)\n\tsv.q C000, 0(%0)\n\tvsub.q C100, C000, C100\n\tvscl.q C100, C100, S131\n\tsv.q C100, 0(%1)\n\t"
                         "sv.q C000, 0(%3)" : : "r"(point + 2 * total), "r"(point + total), "r"(&skin[*index++]), "r"(point) : "memory");
    }
}

/* A bone's matrix: parent * translation * Rz * Ry * Rx * scale. rotation: ChrSlot's rotation, translation and scale, 16 bytes each; all addresses are
 * multiples of 16. M300: Ry, M100: Rx, M500: Rz. vrot counts in quarter turns */
static inline void vfpu_bone(void *out, const void *parent, const float *rotation)
{
    __asm__ volatile("lv.q C000, 0(%2)\n\tlv.q C030, 16(%2)\n\tlv.q C010, 32(%2)\n\tvcst.s S020, VFPU_2_PI\n\tvscl.t C000, C000, S020\n\t"
                     "vmidt.q M100\n\tvrot.q C110, S000, [0, c, s, 0]\n\tvrot.q C120, S000, [0, -s, c, 0]\n\t"
                     "vmidt.q M300\n\tvrot.q C300, S001, [c, 0, -s, 0]\n\tvrot.q C320, S001, [s, 0, c, 0]\n\t"
                     "vmidt.q M500\n\tvrot.q C500, S002, [c, s, 0, 0]\n\tvrot.q C510, S002, [-s, c, 0, 0]\n\t"
                     "vmmul.t M200, M300, M100\n\tvmmul.t M400, M500, M200\n\t"
                     "lv.q C600, 0(%1)\n\tlv.q C610, 16(%1)\n\tlv.q C620, 32(%1)\n\tlv.q C630, 48(%1)\n\t"
                     "vscl.t C400, C400, S010\n\tvscl.t C410, C410, S011\n\tvscl.t C420, C420, S012\n\tvmov.t C430, C030\n\t"
                     "vzero.t R403\n\tvone.s S433\n\tvmmul.q M700, M600, M400\n\t"
                     "sv.q C700, 0(%0)\n\tsv.q C710, 16(%0)\n\tsv.q C720, 32(%0)\n\tsv.q C730, 48(%0)"
                     : : "r"(out), "r"(parent), "r"(rotation) : "memory");
}

/* out = rotation about an axis (0..2) by an angle from -pi to pi * in. Addresses are multiples of 4 */
static inline void vfpu_rotate(void *out, const void *in, int axis, float angle)
{
    __asm__ volatile("ulv.q C000, 0(%0)\n\tulv.q C010, 16(%0)\n\tulv.q C020, 32(%0)\n\tulv.q C030, 48(%0)\n\tmtv %1, S200\n\tvcst.s S201, VFPU_2_PI\n\t"
                     "vmul.s S200, S200, S201\n\tvrot.p C210, S200, [c, s]" : : "r"(in), "r"(angle) : "memory");
#define VFPU_TURN(a, b) \
    __asm__ volatile("vscl.q C100, " a ", S210\n\tvscl.q C110, " b ", S211\n\tvscl.q C120, " a ", S211\n\tvscl.q C130, " b ", S210\n\t" \
                     "vsub.q " a ", C100, C110\n\tvadd.q " b ", C120, C130")
    if (axis == 0) {
        VFPU_TURN("R001", "R002");
    } else if (axis == 1) {
        VFPU_TURN("R002", "R000");
    } else {
        VFPU_TURN("R000", "R001");
    }
    __asm__ volatile("usv.q C000, 0(%0)\n\tusv.q C010, 16(%0)\n\tusv.q C020, 32(%0)\n\tusv.q C030, 48(%0)" : : "r"(out) : "memory");
}
