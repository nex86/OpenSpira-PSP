/* usblink.prx: shows the PSP to a PC as a USB serial port (CDC-ACM), for the debugging connection (src/debug_usb.c). Windows 10 and 11 (usbser.sys) and
 * Linux (cdc_acm) bring the driver for it. Works on top of the firmware's bus driver (usb.prx) as PSPLINK's usbhostfs does; needs custom firmware. */
#include <pspkernel.h>
#include <pspusbbus.h>
#include "usblink.h"

PSP_MODULE_INFO("OpenSpiraUsbLink", 0x1006, 1, 0);
PSP_NO_CREATE_MAIN_THREAD();

#define barrier() __asm__ volatile("" : : : "memory") /* one CPU, in order: only the compiler could swap the data and a counter */

/* ---------------------------------------------------------------- the descriptors (USB 2.0, 9.6; CDC 1.2, 5; PSTN 1.2, 5.3) */

/* What the bus driver reads: the bytes for the PC, padded to 4, and pointers that the SDK's header does not know. "extra" goes to the PC right behind
 * the descriptor. All endpoints lie in one row, whichever interface they belong to, and the rows end with an empty entry, as in Sony's drivers. */
typedef struct { uint8_t bytes[8]; const uint8_t *extra; int extraSize; } Endpoint;
typedef struct { uint8_t bytes[12]; Endpoint *endpoints; const uint8_t *extra; int extraSize; } Interface;
typedef struct { Interface *alternates; int current, count; } Settings;
typedef struct { uint8_t bytes[12]; Settings *settings; const uint8_t *extra; int extraSize; } Config;
typedef struct {
    Endpoint endpoints[4];
    Interface interfaces[3];
    Settings settings[2];
    Config config;
    struct { Config *config; Settings *settings; Interface *interfaces; Endpoint *endpoints; } all;
    uint8_t device[20];
} __attribute__((aligned(64))) Descriptors; /* the SDK wants the endpoints at multiples of 16 */
_Static_assert(sizeof(void *) != 4 || (sizeof(Endpoint) == 16 && sizeof(Interface) == 24 && sizeof(Settings) == 12 && sizeof(Config) == 24), "layout");

static const uint8_t s_serial[] = {
    5, 0x24, 0, 0x10, 0x01, /* header: CDC 1.10 */
    5, 0x24, 1, 0, 1,       /* call management: none; the data is in interface 1 */
    4, 0x24, 2, 2,          /* abstract control: knows the three requests of control() */
    5, 0x24, 6, 0, 1,       /* union: interface 0 is in charge of interface 1 */
};

#define BULK(address, packet) {{7, 5, address, 2, (packet) & 255, (packet) >> 8, 0}, 0, 0}
#define NOTIFY(interval) {{7, 5, 0x81, 3, 16, 0, interval}, 0, 0}
/* The bus driver puts in the maker (054C) and the product (the number of sceUsbActivate). Windows finds its driver by the device's class 02/02. */
#define DESCRIPTORS(d, notify, ...) { \
    {__VA_ARGS__}, \
    {{{9, 4, 0, 0, notify, 2, 2, 1, 1}, notify ? d.endpoints : 0, s_serial, sizeof s_serial}, \
     {{9, 4, 1, 0, 2, 10, 0, 0, 1}, d.endpoints + notify, 0, 0}}, \
    {{&d.interfaces[0], 0, 1}, {&d.interfaces[1], 0, 1}}, \
    {{9, 2, 9 + 2 * 9 + sizeof s_serial + (notify + 2) * 7, 0, 2, 1, 0, 0xC0, 0}, d.settings, 0, 0}, \
    {&d.config, d.settings, d.interfaces, d.endpoints}, \
    {18, 1, 0, 2, 2, 2, 0, 64, 0, 0, 0, 0, 0, 1, 0, 0, 0, 1}}

static Descriptors s_descriptors[2][2] = { /* [UsbLink.kind][full speed] */
    {DESCRIPTORS(s_descriptors[0][0], 1, NOTIFY(7), BULK(0x02, 512), BULK(0x83, 512)),
     DESCRIPTORS(s_descriptors[0][1], 1, NOTIFY(8), BULK(0x02, 64), BULK(0x83, 64))},
    {DESCRIPTORS(s_descriptors[1][0], 0, BULK(0x81, 512), BULK(0x02, 512)),
     DESCRIPTORS(s_descriptors[1][1], 0, BULK(0x81, 64), BULK(0x02, 64))},
};
static struct UsbEndpoint s_endpoints[4] = {{0, 0, 0}, {1, 0, 0}, {2, 0, 0}, {3, 0, 0}};
static struct UsbInterface s_interfaces = {-1, 0, 2};
static struct StringDescriptor s_name = {2 + 2 * 15, 3, {'O', 'p', 'e', 'n', 'S', 'p', 'i', 'r', 'a', ' ', 'd', 'e', 'b', 'u', 'g'}};

/* ---------------------------------------------------------------- the transfers */

/* sceUsbbdReqSend (NID 23E51D8F) is for the PC, sceUsbbdReqRecv (913EC15D) from the PC: each number is the SHA-1 of its name, the SDK's and uOFW's
 * libraries agree, and PSPLINK uses them so. */
enum { FREE, BUSY, DONE };
typedef struct {
    struct UsbdDeviceReq request;
    int (*queue)(struct UsbdDeviceReq *);
    volatile int state;
} Transfer;

/* The USB port reads and writes the memory, not the CPU's cache: the buffers have cache lines of their own. */
static uint8_t s_out[4096] __attribute__((aligned(64))), s_in[512] __attribute__((aligned(64)));
static uint8_t s_coding[64] __attribute__((aligned(64))) = {0x00, 0xC2, 0x01, 0x00, 0, 0, 8}; /* 115200 baud, 8N1: only for the PC to read again */

static int done(struct UsbdDeviceReq *r);
static Transfer s_send = {{.data = s_out, .func = done, .arg = &s_send}, sceUsbbdReqSend, FREE};
static Transfer s_receive = {{.endp = &s_endpoints[2], .data = s_in, .func = done, .arg = &s_receive}, sceUsbbdReqRecv, FREE};
static Transfer s_reply = {{.endp = &s_endpoints[0], .data = s_coding, .unkc = 1, .func = done, .arg = &s_reply}, 0, FREE}; /* on endpoint 0 */
static UsbLink *s_link;
static SceUID s_event, s_thread;
static volatile int s_quit;

static void failed(int error)
{
    s_link->errors++;
    s_link->lastError = error;
}

/* From the bus driver, also in the middle of an interrupt. A transfer that failed starts again when the thread looks the next time. */
static int done(struct UsbdDeviceReq *r)
{
    Transfer *t = r->arg;

    if (r->retcode) {
        t->state = FREE;
        if (r->retcode < -3 || r->retcode > 0) { /* -1 to -3: cancelled */
            failed(r->retcode);
        }
    } else {
        t->state = DONE;
        sceKernelSetEventFlag(s_event, 1);
    }
    return 0;
}

/* The cable can be pulled at any moment: nothing may come between the look at "ready" and the start. */
static void start(Transfer *t)
{
    int intr = sceKernelCpuSuspendIntr(), result;

    if (s_link->ready) {
        t->state = BUSY;
        t->request.unk1c = 0; /* no other one behind it */
        result = t->queue(&t->request);
        if (result < 0) {
            t->state = FREE;
            failed(result);
        }
    }
    sceKernelCpuResumeIntr(intr);
}

static void send(void)
{
    uint32_t get = s_link->txGet, size, i;

    if (s_send.state == BUSY) {
        return;
    }
    if (s_send.state == DONE) {
        s_send.request.size = 0;
        s_send.state = FREE;
    }
    if (!s_send.request.size) {
        size = s_link->txPut - get;
        if (!size) {
            return;
        }
        if (size > sizeof s_out) {
            size = sizeof s_out;
        }
        if (size % 64 == 0) {
            size--; /* The PC's read ends with a packet that is not full: so there always is one, and no need for an empty one, which no known
                     * driver for the PSP sends */
        }
        barrier();
        for (i = 0; i < size; i++) {
            s_out[i] = s_link->tx[(get + i) % USBLINK_TX];
        }
        barrier();
        s_link->txGet = get + size;
        sceKernelDcacheWritebackRange(s_out, size);
        s_send.request.size = size;
    }
    start(&s_send);
}

static void receive(void)
{
    uint32_t put = s_link->rxPut;
    int i;

    if (s_receive.state == BUSY) {
        return;
    }
    if (s_receive.state == DONE) {
        barrier();
        for (i = 0; i < s_receive.request.recvsize; i++) {
            s_link->rx[put++ % USBLINK_RX] = s_in[i];
        }
        barrier();
        s_link->rxPut = put;
        s_receive.state = FREE;
    }
    if (USBLINK_RX - (put - s_link->rxGet) >= sizeof s_in) { /* the PC waits until there is room for a whole packet */
        sceKernelDcacheInvalidateRange(s_in, sizeof s_in);
        start(&s_receive);
    }
}

static int work(SceSize, void *)
{
    while (!s_quit) {
        SceUInt timeout = 10000; /* the program does not say when it has put something into a ring */

        sceKernelWaitEventFlag(s_event, 1, PSP_EVENT_WAITOR | PSP_EVENT_WAITCLEAR, 0, &timeout);
        receive();
        send();
    }
    return 0;
}

/* ---------------------------------------------------------------- what the bus driver calls */

/* The bus driver has cancelled (-3) what was on its way. If it should have dropped something without a word: the same request must never lie in its
 * list twice, nor block the next connection. */
static void forget(Transfer *t)
{
    if (t->state == BUSY) {
        sceUsbbdReqCancelAll(t->request.endp);
        t->state = FREE;
    }
}

static int reply(int (*queue)(struct UsbdDeviceReq *), int size)
{
    forget(&s_reply);
    s_reply.state = BUSY;
    s_reply.request.size = size;
    return queue(&s_reply.request) < 0 ? -1 : 0;
}

/* Requests on endpoint 0 (PSTN 1.2, 6.3). -1 refuses one, as in Sony's drivers; number: the interface, < 0 = not one of these. */
static int control(int, int number, struct DeviceRequest *r)
{
    if (number < 0) {
        return -1;
    }
    switch (r->bmRequestType << 8 | r->bRequest) {
    case 0x2120: /* SET_LINE_CODING */
        if (r->wLength != 7) {
            return -1;
        }
        sceKernelDcacheWritebackInvalidateRange(s_coding, sizeof s_coding);
        return reply(sceUsbbdReqRecv, 7);
    case 0xA121: /* GET_LINE_CODING */
        sceKernelDcacheWritebackRange(s_coding, sizeof s_coding);
        return reply(sceUsbbdReqSend, r->wLength < 7 ? r->wLength : 7);
    case 0x2122: /* SET_CONTROL_LINE_STATE */
        s_link->opened = r->wValue & 1;
        return 0;
    }
    return -1;
}

static int detach(int, int, int)
{
    s_link->ready = s_link->opened = 0;
    forget(&s_send);
    forget(&s_receive);
    return 0;
}

/* The PC has chosen the configuration. speed: 1 = full, 2 = high */
static int attach(int speed, void *, void *)
{
    detach(0, 0, 0);
    s_receive.request.size = speed == 1 ? 64 : 512; /* one packet: a larger request would wait for more after a full one */
    s_link->ready = 1;
    sceKernelSetEventFlag(s_event, 1);
    return 0;
}

static int alternate(int, int, int) { return 0; } /* SET_INTERFACE */
static int driver_start(int, void *) { return 0; }
static int driver_stop(int, void *) { return detach(0, 0, 0); }

static struct UsbDriver s_driver = {
    .name = USBLINK_DRIVER, .endp = s_endpoints, .intp = &s_interfaces, .str = &s_name, .recvctl = control, .func28 = alternate,
    .attach = attach, .detach = detach, .start_func = driver_start, .stop_func = driver_stop,
};

/* ---------------------------------------------------------------- the module */

static void finish(void)
{
    s_quit = 1;
    sceKernelSetEventFlag(s_event, 1);
    sceKernelWaitThreadEnd(s_thread, 0);
    sceKernelDeleteThread(s_thread);
    sceKernelDeleteEventFlag(s_event);
}

int module_start(SceSize size, void *args)
{
    Descriptors *d;
    int kind, result;

    if (size < 4) {
        return 1;
    }
    s_link = *(UsbLink **)args;
    kind = s_link->kind != 0;
    d = s_descriptors[kind];
    s_driver.endpoints = 4 - kind;
    s_driver.devp_hi = d[0].device;
    s_driver.confp_hi = &d[0].all;
    s_driver.devp = d[1].device;
    s_driver.confp = &d[1].all;
    s_send.request.endp = &s_endpoints[kind ? 1 : 3];

    s_event = sceKernelCreateEventFlag("OpenSpiraUsbLink", 0, 0, 0);
    if (s_event < 0) {
        failed(s_event);
        return 1;
    }
    s_thread = sceKernelCreateThread("OpenSpiraUsbLink", work, 0x14, 0x1000, 0, 0); /* after the port's sound and clock (0x12), before the game (0x18) */
    result = sceKernelStartThread(s_thread, 0, 0);
    if (result >= 0) {
        result = sceUsbbdRegister(&s_driver);
    }
    if (result < 0) {
        failed(result);
        finish();
        return 1;
    }
    return 0;
}

int module_stop(void)
{
    if (sceUsbbdUnregister(&s_driver) < 0) {
        return 1; /* sceUsbStop comes first */
    }
    finish();
    return 0;
}
