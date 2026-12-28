/* Debugging over the USB cable: the protocol of debug_link.h through usblink.prx (usblink/usblink.c), which shows the PSP to the PC as a serial port.
 * No code is needed: whoever holds the cable holds the PSP. Unlike WLAN it needs little memory and leaves the CPU's clock alone. Only on a PSP: an
 * emulator has no such port. */
#include "debug_link.h"
#include "host.h"
#include "../usblink/usblink.h"
#include "paths.h"
#include <malloc.h>
#include <pspkernel.h>
#include <pspusb.h>
#include <stdio.h>
#include <string.h>

#define PRIORITY 0x30 /* as that of WLAN, see there */

int debug_usb_kind;
static volatile int s_runs;
static UsbLink *s_usb; /* 40 KB, only once somebody wants them */
static Link s_pc;

static int chosen(void) { return debug_way == DEBUG_USB; }

static int usb_send(Link *l, const void *data, int size)
{
    uint32_t at = s_usb->txPut, room = USBLINK_TX - (at - s_usb->txGet);
    int i;

    (void)l;
    if (!s_usb->ready || !chosen())
        return -1;
    size = size < (int)room ? size : (int)room;
    for (i = 0; i < size; i++)
        s_usb->tx[(at + i) % USBLINK_TX] = ((const uint8_t *)data)[i];
    __asm__ volatile("" : : : "memory"); /* first the bytes, then their number */
    s_usb->txPut = at + size;
    return size;
}

static int usb_recv(Link *l, void *data, int size)
{
    uint32_t at = s_usb->rxGet, there = s_usb->rxPut - at;
    int i;

    (void)l;
    if (!s_usb->ready)
        return -1;
    size = size < (int)there ? size : (int)there;
    for (i = 0; i < size; i++)
        ((uint8_t *)data)[i] = s_usb->rx[(at + i) % USBLINK_RX];
    __asm__ volatile("" : : : "memory");
    s_usb->rxGet = at + size;
    return size;
}

/* as long as the PC has the device */
static void serve(void)
{
    uint32_t errors = s_usb->errors;
    int n;

    s_pc.send = usb_send;
    s_pc.recv = usb_recv;
    s_pc.free = 1;
    s_usb->rxGet = s_usb->rxPut;
    link_begin(&s_pc, 0);
    strcpy(debug_text, "Connected. On the PC: \"Debug monitor\" in ffxprep.exe, address USB.");
    host_log("debug: the PC has set up the USB port\n");
    while (chosen() && s_usb->ready) {
        if (s_usb->errors != errors) {
            errors = s_usb->errors;
            host_log("debug: USB: %u transfers failed, the last one with %08x\n", (unsigned)errors, (unsigned)s_usb->lastError);
        }
        n = link_step(&s_pc);
        if (n < 0 && s_usb->ready) /* the PC takes nothing: from now on only after its next line */
            link_begin(&s_pc, 0);
        sceKernelDelayThread(n > 0 ? 1000 : 20000);
    }
    host_log("debug: the USB connection has ended\n");
}

static int usb_thread(SceSize size, void *args)
{
    static const char *const steps[] = { PATH_MODULE("usblink"), "the start of usblink.prx", "the bus", "the driver", "the port" };
    UsbLink *argument;
    char path[280];
    SceUID module = -1;
    int i, r = 0, intr, status = 0;

    (void)size;
    (void)args;
    host_float_mode();
    link_own(1);
again:
    sceKernelDelayThread(700000); /* the player may only pass this choice */
    s_usb = s_usb ? s_usb : memalign(64, sizeof *s_usb);
    if (!s_usb) {
        strcpy(debug_text, "Not possible: no memory.");
        while (chosen())
            sceKernelDelayThread(100000);
        s_runs = 0;
        link_own(0);
        return sceKernelExitDeleteThread(0);
    }
    argument = s_usb;
    memset(s_usb, 0, sizeof *s_usb);
    s_usb->kind = debug_usb_kind;
    snprintf(path, sizeof path, "%s" PATH_MODULE("usblink"), host_dir());
    if (host_emulator()) {
        strcpy(debug_text, "Only on a PSP: an emulator has no USB port.");
        i = 0;
        r = -1;
    } else {
        for (i = 0; i < 5 && chosen(); i++) {
            r = i == 0 ? (module = sceKernelLoadModule(path, 0, NULL)) : i == 1 ? sceKernelStartModule(module, sizeof argument, &argument, &status, NULL) :
                i == 2 ? sceUsbStart(PSP_USBBUS_DRIVERNAME, 0, NULL) : i == 3 ? sceUsbStart(USBLINK_DRIVER, 0, NULL) : sceUsbActivate(USBLINK_PRODUCT);
            if (i == 1 && r >= 0 && status) /* it did not stay */
                r = s_usb->lastError ? (int)s_usb->lastError : -1;
            if (r < 0) {
                snprintf(debug_text, sizeof debug_text, "Not possible: %s, error %08x.", steps[i], r);
                host_log("debug: no USB, %s: %08x\n", steps[i], r);
                break;
            }
        }
    }
    while (r >= 0 && chosen()) {
        if (s_usb->ready) {
            serve();
        } else {
            strcpy(debug_text, "Connect the PSP and the PC with the USB cable.");
            if (!(sceUsbGetState() & PSP_USB_ACTIVATED)) /* standby ends it */
                sceUsbActivate(USBLINK_PRODUCT);
            sceKernelDelayThread(200000);
        }
    }
    while (chosen()) /* the reason stays in the menu until the player switches it off */
        sceKernelDelayThread(100000);
    while (i-- > 0) {
        switch (i) {
        case 4: sceUsbDeactivate(USBLINK_PRODUCT); break;
        case 3: sceUsbStop(USBLINK_DRIVER, 0, NULL); break;
        case 2: sceUsbStop(PSP_USBBUS_DRIVERNAME, 0, NULL); break;
        case 1: sceKernelStopModule(module, 0, NULL, &status, NULL); break;
        case 0: sceKernelUnloadModule(module); break;
        }
    }
    intr = sceKernelCpuSuspendIntr();
    s_runs = chosen();
    sceKernelCpuResumeIntr(intr);
    if (s_runs)
        goto again;
    link_own(0);
    return sceKernelExitDeleteThread(0);
}

void debug_usb_switch(void)
{
    SceUID thread;

    if (!chosen() || s_runs)
        return; /* it ends by itself, or goes on */
    strcpy(debug_text, "Setting up the USB port...");
    s_runs = 1;
    thread = sceKernelCreateThread("debug_usb", usb_thread, PRIORITY, 0x2000, PSP_THREAD_ATTR_USER, NULL);
    if (thread < 0 || sceKernelStartThread(thread, 0, NULL) < 0) {
        host_log("debug: no thread (%08x)\n", thread);
        snprintf(debug_text, sizeof debug_text, "Not possible: no thread (%08x).", thread);
        s_runs = 0;
    }
}
