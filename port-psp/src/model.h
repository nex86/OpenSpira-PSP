/* Which PSP it is: for the program and those beside it (boot/, check/). The numbers are the system's own: 1000, 2000, 3000, two more 3000, Go, ... */
#pragma once
#include <pspiofilemgr.h>
int kuKernelGetModel(void); /* of the custom firmware; an error is none of these */

enum { MODEL_1000 = 0, MODEL_GO = 4, MODEL_STREET = 10 };

static inline int psp_model(void)
{
#ifdef PSP_MODEL /* make PSP_MODEL=10: a build for tests in the emulator, which has only the first models */
    return PSP_MODEL;
#else
    return kuKernelGetModel();
#endif
}

/* A PS Vita with Adrenaline calls itself a PSP-2000 and gives a program as much memory (52 MB). But it has no Media Engine that runs a program's own code,
 * and no USB port of a PSP. kermit is its link to the Vita: no PSP has that file. */
static inline int psp_vita(void)
{
#ifdef PSP_VITA /* make PSP_VITA=1: for tests */
    return 1;
#else
    SceIoStat s;

    return sceIoGetstat("flash0:/kd/kermit_idstorage.prx", &s) >= 0;
#endif
}
