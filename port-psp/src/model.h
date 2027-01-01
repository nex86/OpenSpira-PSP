/* Which PSP it is: for the program and those beside it (boot/, check/). The numbers are the system's own: 1000, 2000, 3000, two more 3000, Go, ... */
#pragma once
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
