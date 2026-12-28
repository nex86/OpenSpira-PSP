/* benchk.prx: turns the other 2 MB of the GE's memory on for the benchmark, with the function of the GE's driver (PSP-2000 and later; custom firmware). */
#include <pspkernel.h>
#include <systemctrl.h>

PSP_MODULE_INFO("OpenSpiraBenchK", 0x1006, 1, 0);
PSP_NO_CREATE_MAIN_THREAD();

int module_start(SceSize size, void *args)
{
    int (*set)(int) = (void *)sctrlHENFindFunction("sceGE_Manager", "sceGe_driver", 0xD8633888);

    set = set ? set : (void *)sctrlHENFindFunction("sceGE_Manager", "sceGe_driver", 0x5BAA5439);
    if (size >= 4)
        **(int **)args = set ? set(4 << 20) : -1;
    return 0;
}

int module_stop(void) { return 0; }
