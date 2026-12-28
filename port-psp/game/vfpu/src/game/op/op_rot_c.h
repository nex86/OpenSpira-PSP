/* Helpers of the decomp's src/game/op/op_rot_c.h on the VFPU (see include/vu0_math.h beside this folder). */

static inline void opRotateTranslate(void *dst, const void *src, const float *angles, const void *translation, int first,
                                     int second, int third)
{
    Vu0Vec offset; /* read first, it may be part of dst */
    Vec4 *row = dst;

    vu0m_copy(&offset, translation);
    opRotateAll(dst, src, angles, first, second, third);
    vu0m_add(&row[3], &row[3], &offset, 3);
}
