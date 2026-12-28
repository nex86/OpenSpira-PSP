/* Shared by usblink.prx (kernel, usblink/usblink.c) and src/debug_usb.c: two rings between the program and the USB port. The module gets the address
 * of a UsbLink in the program's memory when it starts. Each counter has one writer and counts all bytes since the start; the place in the ring is the
 * counter modulo the ring's size. The bytes are written before the counter that announces them, and read before the counter that gives their place
 * free: the compiler needs a barrier there, since only the counters are volatile.
 *   begin   load and start the module (if it does not stay, lastError says why), sceUsbStart("USBBusDriver"), sceUsbStart(USBLINK_DRIVER),
 *           sceUsbActivate(USBLINK_PRODUCT)
 *   end     sceUsbDeactivate, sceUsbStop(USBLINK_DRIVER), sceUsbStop("USBBusDriver"), stop and unload the module; it refuses to stop before that
 * When the cable is pulled, the rings keep what is in them. After the next connection the last transfer (up to 4 KB) comes once more if the PC had not
 * confirmed all of it: bytes for the PC can come twice then, but none is missing. */
#pragma once
#include <stdint.h>

#define USBLINK_DRIVER "OpenSpiraDebug" /* for sceUsbStart */
#define USBLINK_PRODUCT 0x0CDC          /* for sceUsbActivate; the maker is Sony's 054C */
#define USBLINK_TX 8192                 /* powers of two */
#ifndef USBLINK_RX                      /* the test has a small one */
#define USBLINK_RX 32768                /* the module looks only each 10 ms whether a full one has room again */
#endif

typedef struct {
    volatile uint32_t txPut;    /* the program's: bytes for the PC */
    volatile uint32_t rxGet;    /* the program's: bytes that it has taken */
    volatile uint32_t txGet;    /* the module's from here on */
    volatile uint32_t rxPut;
    volatile uint32_t ready;    /* the PC has set the device up; 0 again when the cable is pulled */
    volatile uint32_t opened;   /* a program on the PC has opened the port (DTR) */
    volatile uint32_t errors, lastError; /* transfers that failed */
    uint32_t kind;              /* set before the module starts: 0 = as the CDC standard wants it, 1 = without the endpoint for notifications */
    uint8_t tx[USBLINK_TX], rx[USBLINK_RX];
} UsbLink;
