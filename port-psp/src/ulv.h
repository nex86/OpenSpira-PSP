/* A fault of the PSP-1000's processor, which no other model and no emulator has: lvl.q and lvr.q, the two halves of ulv.q, also write some old number into a register
 * of the FPU, the one with the number of the VFPU register's lowest 5 bits: C000 (R000) spoils $f0, C010 (R001) $f1, ... C730 (R703) $f31
 * (https://pspdev.github.io/vfpu-docs, "Known VFPU bugs"; https://www.davidgf.net/2010/03/04/pspvfpu/). A function that only reads a vector so ruins numbers of its caller.
 *
 * The program is compiled as if there were no such fault, and the other models run it as it is. On a PSP-1000 each pair in the memory becomes
 *     j place; swc1 $f28, -4($sp)        and place: lvl.q; lvr.q; j back; lwc1 $f28, -4($sp)
 * tools/check_ulv.py looks at each build whether that is possible everywhere, and whether the registers that are left out are really free. */
#pragma once
#include <stdint.h>

#define ULV_EFFECT 512              /* so many pairs at most has the code of one battle effect; 391 with the largest */

void ulv_init(void);                /* the program itself; before anything else runs */
void ulv_effect(uint32_t *code, uint32_t bytes); /* that of a battle effect, before the cache is written back */
