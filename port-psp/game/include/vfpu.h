/* Words for the VFPU, the PSP's vector unit, used by the port's versions of the game's vector helpers (game/vfpu).
 *
 * The compiler knows nothing of these registers, so a helper names them itself: bank 7 for vectors (C700 = S700..S703 = x y z w),
 * banks 4-6 for matrices, whose columns C600..C630 hold the rows of the game's matrices. Banks 0-3 are left to vfpu_skin.h and to
 * the renderer. Nothing stays there from one helper to the next. The statements are volatile: they keep their order.
 *
 * Addresses are multiples of 4; those known to be multiples of 16 while compiling take the shorter instruction. */
#ifndef VFPU_H
#define VFPU_H

#define VF(text) __asm__ volatile(text)
#define VF_ALIGNED(p) (__builtin_constant_p((uptr)(p) & 15) && ((uptr)(p) & 15) == 0)

/* four numbers, and only the first ones */
#define VF_LQ(r, p) ({ const Vu0Vec *_p = (const Vu0Vec *)(uptr)(p); \
    if (VF_ALIGNED(_p)) __asm__ volatile("lv.q " r ", %0" : : "m"(*_p)); else __asm__ volatile("ulv.q " r ", %0" : : "m"(*_p)); })
#define VF_SQ(r, p) ({ Vu0Vec *_p = (Vu0Vec *)(uptr)(p); \
    if (VF_ALIGNED(_p)) __asm__ volatile("sv.q " r ", %0" : "=m"(*_p)); else __asm__ volatile("usv.q " r ", %0" : "=m"(*_p)); })
#define VF_LS(r, p) __asm__ volatile("lv.s " r ", %0" : : "m"(*(const float *)(p)))
#define VF_SS(r, p) __asm__ volatile("sv.s " r ", %0" : "=m"(*(float *)(p)))
#define VF_S2(c, p) ({ float *_f = (float *)(uptr)(p); VF_SS("S" c "0", _f); VF_SS("S" c "1", _f + 1); })
#define VF_S3(c, p) ({ float *_g = (float *)(uptr)(p); VF_S2(c, _g); VF_SS("S" c "2", _g + 2); })

/* four rows from / to memory, as the columns (C) or rows (R) of bank n */
#define VF_ROWS_C(op, n) op " C" n "00, 0(%0)\n\t" op " C" n "10, 16(%0)\n\t" op " C" n "20, 32(%0)\n\t" op " C" n "30, 48(%0)"
#define VF_LM(n, p) ({ const Vu0Vec *_p = (const Vu0Vec *)(uptr)(p); \
    if (VF_ALIGNED(_p)) __asm__ volatile(VF_ROWS_C("lv.q", n) : : "r"(_p), "m"(*(const Vu0Vec (*)[4])_p)); \
    else __asm__ volatile(VF_ROWS_C("ulv.q", n) : : "r"(_p), "m"(*(const Vu0Vec (*)[4])_p)); })
#define VF_SM_AS(rows, n, p) ({ Vu0Vec *_p = (Vu0Vec *)(uptr)(p); \
    if (VF_ALIGNED(_p)) __asm__ volatile(rows("sv.q", n) : "=m"(*(Vu0Vec (*)[4])_p) : "r"(_p)); \
    else __asm__ volatile(rows("usv.q", n) : "=m"(*(Vu0Vec (*)[4])_p) : "r"(_p)); })
#define VF_SM(n, p) VF_SM_AS(VF_ROWS_C1, n, p)
#define VF_SM_TURNED(n, p) VF_SM_AS(VF_ROWS_R1, n, p)
#define VF_ROWS_C1(op, n) op " C" n "00, 0(%1)\n\t" op " C" n "10, 16(%1)\n\t" op " C" n "20, 32(%1)\n\t" op " C" n "30, 48(%1)"
#define VF_ROWS_R1(op, n) op " R" n "00, 0(%1)\n\t" op " R" n "01, 16(%1)\n\t" op " R" n "02, 32(%1)\n\t" op " R" n "03, 48(%1)"

/* one number (float or 32-bit integer) to and from a register */
#define VF_IN(r, x) __asm__ volatile("mtv %0, " r : : "r"(x))
#define VF_OUT(r) ({ float _f; __asm__ volatile("mfv %0, " r : "=r"(_f)); _f; })
#define VF_OUTI(r) ({ s32 _i; __asm__ volatile("mfv %0, " r : "=r"(_i)); _i; })
/* the result of a vcmp: bit 4 = true for any, bit 5 = true for all. It is there one instruction later: read at once it is that of the comparison before (on a
 * PSP; no emulator shows it). vcmovt and vcmovf wait for it themselves. */
#define VF_CC() ({ u32 _c; __asm__ volatile("vnop\n\tmfvc %0, $131" : "=r"(_c)); _c; })

/* Infinities to the largest number, as on the VU (t, or S733, is overwritten) */
#define VF_CLAMP4(r, t) VF("vcst.q " t ", VFPU_HUGE\n\tvmin.q " r ", " r ", " t "\n\tvmax.q " r ", " r ", " t "[-x,-y,-z,-w]")
#define VF_CLAMP3(r, t) VF("vcst.t " t ", VFPU_HUGE\n\tvmin.t " r ", " r ", " t "\n\tvmax.t " r ", " r ", " t "[-x,-y,-z]")
#define VF_CLAMP2(r, t) VF("vcst.p " t ", VFPU_HUGE\n\tvmin.p " r ", " r ", " t "\n\tvmax.p " r ", " r ", " t "[-x,-y]")
/* d = 1 / s with 1 / 0 = the largest number */
#define VF_INV(d, s) VF("vrcp.s " d ", " s "\n\tvcst.s S733, VFPU_HUGE\n\tvmin.s " d ", " d ", S733\n\tvmax.s " d ", " d ", S733[-x]")
/* d = 1 / the length of the first three (two) numbers of c */
#define VF_RLEN3(d, c) VF("vdot.t " d ", " c ", " c "\n\tvrsq.s " d ", " d "\n\tvcst.s S733, VFPU_HUGE\n\tvmin.s " d ", " d ", S733")
#define VF_RLEN2(d, c) VF("vdot.p " d ", " c ", " c "\n\tvrsq.s " d ", " d "\n\tvcst.s S733, VFPU_HUGE\n\tvmin.s " d ", " d ", S733")
/* the four bytes of a word as floats 0..255 */
#define VF_BYTES(r, s, word) do { VF_IN(s, (u32)(word) ^ 0x80808080); \
    VF("vc2i.s " r ", " s "\n\tvi2f.q " r ", " r ", 24\n\tvfim.s S733, 128\n\tvadd.q " r ", " r ", C730[w,w,w,w]"); } while (0)
/* four floats limited to 0..255 as the four bytes of a word; r is overwritten */
#define VF_PACK(r) ({ VF("vf2iz.q " r ", " r ", 23\n\tvi2uc.q S733, " r); (u32)VF_OUTI("S733"); })

#endif
