/* Light on the effects' models on the VFPU (words: vfpu.h), for the port's versions of op_md_c.h and op_light_vu0.h in game/vfpu.
 *
 * Four point lights: M300 = their places, w = strength; M400 = their colours; M500 = the model's matrix; C200 to C220 = the first three
 * rows of that with length 1; M100 = for one point the x, y, z of the four directions / distance * strength. vfpu_light_load to vfpu_light_on
 * belong together: nothing else may use these banks between them. */
#ifndef VFPU_LIGHT_H
#define VFPU_LIGHT_H

#include "vfpu.h"

#define VFPU_LIGHT static inline __attribute__((always_inline))

VFPU_LIGHT void vfpu_light_load(const void *local, const void *lights, const void *colors)
{
    VF_LM("5", local);
    VF_LM("3", lights);
    VF_LM("4", colors);
    VF("vmov.q C200, C500\n\tvmov.q C210, C510\n\tvmov.q C220, C520");
    VF_RLEN3("S230", "C200");
    VF_RLEN3("S231", "C210");
    VF_RLEN3("S232", "C220");
    VF("vscl.t C200, C200, S230\n\tvscl.t C210, C210, S231\n\tvscl.t C220, C220, S232\n\tvzero.q C130");
}

/* M100 for the point C700 of the model */
VFPU_LIGHT void vfpu_light_at(void)
{
    VF("vtfm4.q C710, E500, C700\n\tvsub.q C100, R300, C710[x,x,x,x]\n\tvsub.q C110, R301, C710[y,y,y,y]\n\tvsub.q C120, R302, C710[z,z,z,z]\n\t"
       "vmul.q C720, C100, C100\n\tvmul.q C730, C110, C110\n\tvadd.q C720, C720, C730\n\tvmul.q C730, C120, C120\n\tvadd.q C720, C720, C730\n\t"
       "vrcp.q C720, C720");
    VF_CLAMP4("C720", "C730");
    VF("vmul.q C720, C720, R303");
    VF_CLAMP4("C720", "C730");
    VF("vmul.q C100, C100, C720\n\tvmul.q C110, C110, C720\n\tvmul.q C120, C120, C720");
}

/* C720 = the light on the normal C700; leaves the largest number in C730 */
VFPU_LIGHT void vfpu_light_on(void)
{
    VF("vtfm3.t C710, E200, C700\n\tvzero.s S713\n\tvcst.q C730, VFPU_HUGE\n\tvtfm4.q C720, E100, C710\n\tvmax.q C720, C720, C720[0,0,0,0]\n\t"
       "vmin.q C720, C720, C730\n\tvtfm4.q C710, E400, C720\n\tvmax.q C720, C710, C710[0,0,0,0]\n\tvmin.q C720, C720, C730");
}

#endif
