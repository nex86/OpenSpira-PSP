/* The free camera: the module freecam.prx is in the memory only while it is on. The game's own camera goes on underneath and is shown again afterwards. */
#include "freecam.h"
#include "host.h"
#include "paths.h"
#include "../freecam/freecam.h"
#include <pspkernel.h>
#include <stdio.h>
#include <string.h>

volatile int freecam_on;
static FreeCam s_cam;
static SceUID s_module = -1;
static float s_seen[16]; /* the game's last view */
static uint32_t s_last;
static SceKernelSMOption s_option = { sizeof s_option, 2, 4096, 0x20, 0 }; /* else the start and the stop take 256 KB each for a moment */

static void off(void)
{
    int status = 0, r;

    freecam_on = 0;
    memset(&s_cam, 0, sizeof s_cam);
    r = sceKernelStopModule(s_module, 0, NULL, &status, &s_option);
    if (r >= 0)
        r = sceKernelUnloadModule(s_module);
    host_log("free camera: off (%08x), %d KB free\n", (unsigned)r, (int)sceKernelTotalFreeMemSize() / 1024);
    s_module = -1;
}

static int on(void)
{
    FreeCam *argument = &s_cam;
    char path[300];
    int status = 0, r, free = sceKernelTotalFreeMemSize();

    snprintf(path, sizeof path, "%s" PATH_MODULE("freecam"), host_dir());
    s_module = r = sceKernelLoadModule(path, 0, NULL);
    if (r >= 0) {
        r = sceKernelStartModule(s_module, sizeof argument, &argument, &status, &s_option);
        if (r < 0 || !s_cam.view) {
            sceKernelUnloadModule(s_module);
            s_module = -1;
        }
    }
    host_log("free camera: on (%08x), %d KB for it, %d KB free\n", (unsigned)r, (free - (int)sceKernelTotalFreeMemSize()) / 1024, (int)sceKernelTotalFreeMemSize() / 1024);
    if (!s_cam.view)
        return -1;
    s_cam.start(s_seen);
    s_last = host_time_us();
    freecam_on = 1;
    return 0;
}

int freecam_switch(int wanted)
{
    if (wanted == freecam_on)
        return 0;
    if (wanted)
        return on();
    off();
    return 0;
}

void freecam_step(void)
{
    uint32_t now = host_time_us();
    HostPad pad;

    if (freecam_on) {
        pad_free(&pad);
        s_cam.step(pad.buttons, &pad.lx, (now - s_last) / 1e6f);
    }
    s_last = now;
}

/* the view that the game has made for a picture */
void freecam_view(float *m)
{
    if (freecam_on)
        s_cam.view(m);
    else
        memcpy(s_seen, m, sizeof s_seen);
}

/* where the picture is seen from, for what is too far away; 0 = the game's camera */
int freecam_eye(float *at)
{
    if (freecam_on)
        s_cam.eye(at);
    return freecam_on;
}
