/* Host test of usblink/usblink.c (the real file, compiled for the PC), on Linux or WSL: make test-usb
 * Around it: a pretended kernel (the module's thread runs until it waits; the USB port sees the memory, not what the CPU has in its cache), a pretended
 * bus driver that walks through the descriptors as the firmware's does, a pretended program and a pretended PC. Interrupts come at random where the
 * module calls the kernel. Each case has its own process, as each start of the module has its own memory. */
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#define PSPKERNEL_H /* instead of the SDK's header: only what the module needs */
#define PSP_MODULE_INFO(...) enum { MODULE }
#define PSP_NO_CREATE_MAIN_THREAD() enum { NO_MAIN }
#define PSP_EVENT_WAITOR 1
#define PSP_EVENT_WAITCLEAR 0x20
typedef int SceUID;
typedef unsigned SceSize, SceUInt;
typedef int (*Entry)(SceSize, void *);

int sceKernelCpuSuspendIntr(void);
void sceKernelCpuResumeIntr(int);
void sceKernelDcacheWritebackRange(const void *, unsigned);
void sceKernelDcacheInvalidateRange(const void *, unsigned);
void sceKernelDcacheWritebackInvalidateRange(const void *, unsigned);
SceUID sceKernelCreateEventFlag(const char *, int, int, void *);
int sceKernelSetEventFlag(SceUID, unsigned);
int sceKernelWaitEventFlag(SceUID, unsigned, unsigned, unsigned *, SceUInt *);
int sceKernelDeleteEventFlag(SceUID);
SceUID sceKernelCreateThread(const char *, Entry, int, int, SceUInt, void *);
int sceKernelStartThread(SceUID, SceSize, void *);
int sceKernelWaitThreadEnd(SceUID, SceUInt *);
int sceKernelDeleteThread(SceUID);

#include "../usblink/usblink.c"

static int s_checks, s_wrong;
#define CHECK(ok, ...) do { s_checks++; if (!(ok) && ++s_wrong <= 20) { printf("FAILED line %d: ", __LINE__); printf(__VA_ARGS__); puts(""); } } while (0)

static uint32_t s_random = 1;
static int rnd(uint32_t n)
{
    s_random ^= s_random << 13, s_random ^= s_random >> 17, s_random ^= s_random << 5;
    return s_random % n;
}

/* ---------------------------------------------------------------- the kernel */

static void interrupts(void);
static int s_off, s_inInterrupt;      /* interrupts are switched off; one is running */
static unsigned s_bits;               /* the event flag */
static int s_events, s_threads, s_ended;
static Entry s_entry;
static pthread_t s_pthread;
static pthread_mutex_t s_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t s_cond = PTHREAD_COND_INITIALIZER;
static int s_turn;                    /* one CPU: 0 = everything else runs, 1 = the module's thread */

static void hand_over(int to)
{
    pthread_mutex_lock(&s_mutex);
    s_turn = to;
    pthread_cond_broadcast(&s_cond);
    while (s_turn == to && !s_ended) {
        pthread_cond_wait(&s_cond, &s_mutex);
    }
    pthread_mutex_unlock(&s_mutex);
}

static void *thread_main(void *unused)
{
    s_entry(0, 0);
    pthread_mutex_lock(&s_mutex);
    s_ended = 1;
    pthread_cond_broadcast(&s_cond);
    pthread_mutex_unlock(&s_mutex);
    return unused;
}

SceUID sceKernelCreateThread(const char *name, Entry entry, int priority, int stack, SceUInt attributes, void *option)
{
    CHECK(name && priority == 0x14 && stack >= 1024 && !attributes && !option, "thread");
    s_entry = entry;
    s_threads++;
    return 7;
}
int sceKernelStartThread(SceUID id, SceSize size, void *args)
{
    CHECK(id == 7 && !size && !args, "start of the thread");
    s_turn = 1;
    pthread_create(&s_pthread, 0, thread_main, 0);
    hand_over(1); /* it is more important than who starts it */
    return 0;
}
int sceKernelWaitThreadEnd(SceUID id, SceUInt *timeout)
{
    CHECK(id == 7 && !timeout, "wait for the thread's end");
    while (!s_ended) {
        hand_over(1);
    }
    pthread_join(s_pthread, 0);
    return 0;
}
int sceKernelDeleteThread(SceUID id) { CHECK(id == 7 && s_ended, "the thread still runs"); return --s_threads; }

SceUID sceKernelCreateEventFlag(const char *name, int attributes, int bits, void *option)
{
    CHECK(name && !attributes && !bits && !option, "event flag");
    s_events++;
    return 8;
}
int sceKernelDeleteEventFlag(SceUID id) { CHECK(id == 8 && !s_threads, "the event flag is still needed"); return --s_events; }
int sceKernelSetEventFlag(SceUID id, unsigned bits)
{
    CHECK(id == 8 && s_events, "no event flag");
    s_bits |= bits;
    return 0;
}
int sceKernelWaitEventFlag(SceUID id, unsigned bits, unsigned how, unsigned *result, SceUInt *timeout)
{
    int r;

    CHECK(id == 8 && how == (PSP_EVENT_WAITOR | PSP_EVENT_WAITCLEAR) && !result && *timeout == 10000 && !s_off, "wait");
    interrupts();
    if (!(s_bits & bits)) {
        hand_over(0);
    }
    r = s_bits & bits ? 0 : (int)0x800201A8;
    s_bits &= ~bits;
    return r;
}
int sceKernelCpuSuspendIntr(void)
{
    interrupts();
    return !s_off++;
}
void sceKernelCpuResumeIntr(int before)
{
    s_off--;
    CHECK(before == !s_off, "interrupts are switched on in the wrong order");
    interrupts();
}

/* The memory behind the CPU's cache. A line that the CPU does not have shows 0xA5 until something has arrived in the memory. */
static struct { uint8_t *cpu; int size; uint8_t memory[4096]; char missing[64]; } s_ram[] = {
    {s_out, sizeof s_out, {0}, {0}}, {s_in, sizeof s_in, {0}, {0}}, {s_coding, sizeof s_coding, {0}, {0}}};

static int ram(const uint8_t *p, unsigned size)
{
    int i;

    for (i = 0; i < 3 && !(p >= s_ram[i].cpu && p + size <= s_ram[i].cpu + s_ram[i].size); i++) {
    }
    CHECK(i < 3, "not a buffer for the USB port");
    return i;
}
static void writeback(const uint8_t *p, unsigned size)
{
    int b = ram(p, size), line = (p - s_ram[b].cpu) / 64, end = (p - s_ram[b].cpu + size + 63) / 64;

    for (; line < end; line++) {
        if (!s_ram[b].missing[line]) {
            memcpy(s_ram[b].memory + line * 64, s_ram[b].cpu + line * 64, 64);
        }
    }
}
static void invalidate(const uint8_t *p, unsigned size)
{
    int b = ram(p, size);

    CHECK((uintptr_t)p % 64 == 0 && size % 64 == 0, "other data lies in the same cache lines");
    memset(s_ram[b].cpu + (p - s_ram[b].cpu), 0xA5, size);
    memset(s_ram[b].missing + (p - s_ram[b].cpu) / 64, 1, size / 64);
}
void sceKernelDcacheWritebackRange(const void *p, unsigned size) { interrupts(); writeback(p, size); interrupts(); }
void sceKernelDcacheInvalidateRange(const void *p, unsigned size) { interrupts(); invalidate(p, size); interrupts(); }
void sceKernelDcacheWritebackInvalidateRange(const void *p, unsigned size) { writeback(p, size); invalidate(p, size); }

/* what the USB port reads and writes */
static const uint8_t *port_read(const uint8_t *p, int size)
{
    int b = ram(p, size), at = p - s_ram[b].cpu, line;

    for (line = at / 64; line < (at + size + 63) / 64; line++) {
        CHECK(s_ram[b].missing[line] || !memcmp(s_ram[b].memory + line * 64, s_ram[b].cpu + line * 64, 64), "not written back");
    }
    return s_ram[b].memory + at;
}
static void port_write(uint8_t *p, const uint8_t *data, int size)
{
    int b = ram(p, size), at = p - s_ram[b].cpu, line, i;

    memcpy(s_ram[b].memory + at, data, size);
    for (line = at / 64; line < (at + size + 63) / 64; line++) {
        CHECK(s_ram[b].missing[line], "the cache has the old bytes of a buffer that receives");
        for (i = 0; i < 64; i++) {
            CHECK(s_ram[b].cpu[line * 64 + i] == 0xA5, "the CPU has written into a buffer that receives");
        }
        memcpy(s_ram[b].cpu + line * 64, s_ram[b].memory + line * 64, 64);
        s_ram[b].missing[line] = 0;
    }
}

/* ---------------------------------------------------------------- the bus driver */

static struct UsbDriver *s_registered;
static int s_started, s_configured, s_refuse;    /* s_refuse: the next sceUsbbdRegister fails */
static int s_faults, s_injected, s_lastFault;
static struct { struct UsbdDeviceReq *request; int at; } s_pipe[4]; /* by the number in struct UsbEndpoint; at: bytes that have gone */
static int s_input, s_output, s_packet;          /* the numbers of the bulk endpoints, as the PC found them */

int sceUsbbdRegister(struct UsbDriver *d)
{
    if (s_refuse) {
        return (int)0x80243004;
    }
    s_registered = d;
    return 0;
}
int sceUsbbdUnregister(struct UsbDriver *d)
{
    CHECK(d == s_registered, "another driver");
    if (s_started) {
        return (int)0x80243006;
    }
    s_registered = 0;
    return 0;
}

static int queue(struct UsbdDeviceReq *r, int receives)
{
    int n = r->endp - s_registered->endp;

    CHECK(n >= 0 && n < s_registered->endpoints && r->endp->endpnum == n, "endpoint %d", n);
    CHECK(s_configured, "a transfer while nothing is connected");
    CHECK(!s_pipe[n].request, "two transfers on endpoint %d", n);
    CHECK(!r->unk1c && r->func, "the request");
    CHECK(!n || n == (receives ? s_output : s_input), "the wrong direction");
    CHECK((uintptr_t)r->data % 64 == 0 && r->size > 0 && r->size <= s_ram[ram(r->data, 1)].size, "buffer");
    if (n && s_faults && !rnd(80)) {
        s_injected++;
        return s_lastFault = (int)0x80243002;
    }
    s_pipe[n].request = r;
    s_pipe[n].at = 0;
    r->recvsize = 0;
    r->retcode = 1 + receives;
    return 0;
}
int sceUsbbdReqSend(struct UsbdDeviceReq *r) { return queue(r, 0); }
int sceUsbbdReqRecv(struct UsbdDeviceReq *r) { return queue(r, 1); }

static uint32_t s_taken; /* the PC's bytes, see below */
static int s_held;

static void complete(int n, int result)
{
    struct UsbdDeviceReq *r = s_pipe[n].request;

    if (result && n && n == s_input) {
        s_taken -= s_pipe[n].at; /* comes again */
        s_held = 0;
    }
    s_pipe[n].request = 0;
    r->recvsize = s_pipe[n].at;
    r->retcode = result;
    ((int (*)(struct UsbdDeviceReq *))r->func)(r);
}
int sceUsbbdReqCancelAll(struct UsbEndpoint *e)
{
    if (s_pipe[e->endpnum].request) {
        complete(e->endpnum, -2);
    }
    return 0;
}

/* The bus driver's own row of bytes for the PC, built from the structures. */
static int flatten(void *const *all, uint8_t *to)
{
    static const uint8_t nothing[9];
    const Config *c = all[0];
    int size = 0, i, j, k;
#define PUT(p, n) (memcpy(to + size, p, n), size += (n))

    CHECK(c->settings == all[1] && c->settings[0].alternates == all[2], "the row of interfaces");
    PUT(c->bytes, c->bytes[0]);
    PUT(c->extra ? c->extra : nothing, c->extraSize);
    for (i = 0, k = 0; i < c->bytes[4]; i++) {
        const Settings *s = &c->settings[i];

        for (j = 0; j < s->count; j++) {
            const Interface *f = &s->alternates[j];
            int e;

            CHECK(f == (const Interface *)all[2] + i, "interface %d is not in the row", i);
            PUT(f->bytes, f->bytes[0]);
            PUT(f->extra ? f->extra : nothing, f->extraSize);
            for (e = 0; e < f->bytes[4]; e++, k++) {
                CHECK(f->endpoints + e == (const Endpoint *)all[3] + k, "endpoint %d is not in the row", k);
                PUT(f->endpoints[e].bytes, f->endpoints[e].bytes[0]);
                PUT(f->endpoints[e].extra ? f->endpoints[e].extra : nothing, f->endpoints[e].extraSize);
            }
        }
    }
    CHECK(!((const Interface *)all[2])[i].bytes[0] && !((const Endpoint *)all[3])[k].bytes[0], "the rows have no end");
    CHECK(k == s_registered->endpoints - 1 && i == s_registered->intp->num_interface, "the driver has other numbers");
    return size;
}

/* ---------------------------------------------------------------- the PC */

/* Reads the descriptors as a PC does. USB 2.0, 9.6; CDC 1.2, 5.2.3 and Linux's cdc_acm: a union with the data interface, two bulk endpoints there, and
 * for the notifications an endpoint in the other interface (not so with kind 1). */
static void enumerate(int kind, int full, int print)
{
    const uint8_t *d = full ? s_registered->devp : s_registered->devp_hi;
    uint8_t b[256], class[2] = {0};
    int size = flatten(full ? s_registered->confp : s_registered->confp_hi, b), at, interface = -1, wanted = 0, last = 0, kinds = 0, number = 0;
    static const uint8_t device[18] = {18, 1, 0, 2, 2, 2, 0, 64, 0, 0, 0, 0, 0, 1, 0, 0, 0, 1};

    CHECK(!memcmp(d, device, 18), "the device's descriptor");
    CHECK(b[0] == 9 && b[1] == 2 && (b[2] | b[3] << 8) == size && b[4] == 2 && b[5] == 1 && b[7] & 0x80, "the configuration's descriptor");
    s_packet = full ? 64 : 512;
    s_input = s_output = 0;
    if (print) {
        printf("kind %d, %s speed, %d bytes:", kind, full ? "full" : "high", size);
    }
    for (at = 0; at < size; at += b[at]) {
        const uint8_t *p = b + at;
        int i;

        if (print) {
            printf("\n   ");
            for (i = 0; i < p[0]; i++) {
                printf(" %02X", p[i]);
            }
        }
        CHECK(p[0] >= 2 && at + p[0] <= size, "a descriptor's length");
        if (p[0] < 2) {
            break;
        }
        if (p[1] == 4) { /* interface */
            CHECK(!wanted && p[0] == 9 && p[2] == interface + 1 && !p[3], "interface %d", p[2]);
            interface++;
            wanted = p[4];
            class[interface & 1] = p[5];
            CHECK(interface ? wanted == 2 && p[5] == 10 && !p[6] && !p[7] : wanted == !kind && p[5] == 2 && p[6] == 2 && p[7] == 1, "class");
        } else if (p[1] == 0x24) { /* belongs to the class */
            CHECK(interface == 0 && last != 5, "its place");
            CHECK((kinds == 0) == (p[2] == 0), "the header comes first");
            CHECK(!(kinds & 1 << p[2]), "twice");
            kinds |= 1 << p[2];
            CHECK(p[2] == 0 ? p[0] == 5 && p[3] == 0x10 && p[4] == 1 : p[2] == 1 ? p[0] == 5 && p[4] == 1 : p[2] == 2 ? p[0] == 4 && p[3] == 2 :
                  p[2] == 6 && p[0] == 5 && p[3] == 0 && p[4] == 1, "descriptor %d of the class", p[2]);
        } else if (p[1] == 5) { /* endpoint */
            int most = p[4] | p[5] << 8;

            wanted--;
            number++;
            CHECK(p[0] == 7 && (p[2] & 15) == number, "endpoint %02X is number %d in the row", p[2], number);
            if (interface == 0) {
                CHECK(p[2] & 0x80 && p[3] == 3 && most >= 10 && most <= 64 && p[6] >= 1 && (full || p[6] <= 16), "the notifications' endpoint");
            } else {
                CHECK(p[3] == 2 && most == s_packet, "a bulk endpoint");
                *(p[2] & 0x80 ? &s_input : &s_output) = number;
            }
        } else {
            CHECK(at == 0, "type %d", p[1]);
        }
        last = p[1];
    }
    if (print) {
        puts("");
    }
    CHECK(at == size && !wanted && interface == 1 && kinds == (1 | 2 | 4 | 64) && class[0] == 2 && class[1] == 10, "something is missing");
    CHECK(s_input && s_output, "bulk endpoints");
    CHECK(s_registered->intp->expect_interface == -1 && !s_registered->intp->unk8, "struct UsbInterface");
    CHECK(s_registered->str->bLength == 2 + 2 * strlen("OpenSpira debug") && s_registered->str->bDescriptorType == 3, "the name");
}

/* What the bus driver does with the transfers that are on their way: 0 = cancels them first, 1 = after detach, 2 = says nothing about them */
static int s_way;

static void drop(void)
{
    int n;

    for (n = 0; n < 4 && s_way != 1; n++) {
        if (s_pipe[n].request && s_way == 0) {
            complete(n, -3);
        } else if (s_pipe[n].request) {
            s_taken -= n && n == s_input ? s_pipe[n].at : 0;
            s_pipe[n].request = 0;
            s_held = 0;
        }
    }
}

static void plug(int full)
{
    drop();
    s_configured = 1;
    s_registered->attach(full ? 1 : 2, 0, 0);
}

static void unplug(void)
{
    int n;

    s_inInterrupt++;
    drop();
    s_registered->detach(0, 0, 0);
    for (n = 0; n < 4; n++) {
        if (s_pipe[n].request) {
            complete(n, -3);
        }
    }
    s_configured = s_held = 0;
    s_inInterrupt--;
    CHECK(!s_link->ready && !s_link->opened, "still connected");
}

/* A request on endpoint 0. Returns the bytes of the answer, -1 = refused. */
static int request(int type, int what, int value, int interface, uint8_t *data, int size)
{
    struct DeviceRequest r = {type, what, value, interface, size};
    int n;

    s_inInterrupt++;
    n = s_registered->recvctl(type & 31, interface, &r);
    if (n == 0 && s_pipe[0].request) {
        n = s_pipe[0].request->size;
        CHECK(n <= size && (s_pipe[0].request->retcode == 1) == !!(type & 0x80), "the answer");
        if (type & 0x80) {
            memcpy(data, port_read(s_pipe[0].request->data, n), n);
        } else {
            port_write(s_pipe[0].request->data, data, n);
        }
        s_pipe[0].at = n;
        complete(0, 0);
    }
    s_inInterrupt--;
    return n;
}

static void requests(void)
{
    static uint8_t first[] = {0x00, 0xC2, 0x01, 0x00, 0, 0, 8}, other[] = {0x80, 0x25, 0, 0, 2, 1, 7};
    uint8_t b[8];
    int i;

    CHECK(request(0xA1, 0x21, 0, 0, b, 7) == 7 && !memcmp(b, first, 7), "GET_LINE_CODING");
    for (i = 0; i < 3; i++) {
        other[0] = i;
        CHECK(request(0x21, 0x20, 0, 0, other, 7) == 7, "SET_LINE_CODING");
        CHECK(request(0xA1, 0x21, 0, 0, b, 7) == 7 && !memcmp(b, other, 7), "GET_LINE_CODING after SET_LINE_CODING");
    }
    CHECK(request(0xA1, 0x21, 0, 0, b, 4) == 4, "a shorter answer");
    CHECK(request(0x21, 0x22, 3, 0, 0, 0) == 0 && s_link->opened == 1, "DTR and RTS");
    CHECK(request(0x21, 0x22, 2, 0, 0, 0) == 0 && s_link->opened == 0, "RTS");
    CHECK(request(0x21, 0x22, 1, 0, 0, 0) == 0 && s_link->opened == 1, "DTR");
    CHECK(request(0x21, 0x20, 0, 0, other, 6) == -1, "SET_LINE_CODING with 6 bytes");
    CHECK(request(0x21, 0x23, 0, 0, 0, 0) == -1 && request(0xA1, 1, 0, 0, b, 8) == -1 && request(0xC1, 1, 0, 0, b, 8) == -1 &&
          request(0x81, 6, 0x2200, 0, b, 8) == -1 && request(0x21, 0x22, 0, -1, 0, 0) == -1 && s_link->opened == 1, "refused ones");

    /* the PC gives up in the middle, and the bus driver says nothing */
    s_registered->recvctl(1, 0, &(struct DeviceRequest){0x21, 0x20, 0, 0, 7});
    CHECK(s_pipe[0].request && request(0xA1, 0x21, 0, 0, b, 7) == 7, "a request after one that was given up");
    CHECK(request(0x21, 0x20, 0, 0, first, 7) == 7 && request(0xA1, 0x21, 0, 0, b, 7) == 7 && !memcmp(b, first, 7), "the first values again");
}

/* Both streams are known at each place, so that no byte can be lost, come twice or change. */
static uint8_t stream(uint32_t at, int which) { return (at * 2654435761u >> 24) + (at >> 9) * 7 + which * 85; }

static uint32_t s_goal, s_most, s_made, s_seen, s_given; /* the program has written s_made and read s_seen; the PC has sent s_given */
static int s_chunk;        /* what is left of the PC's present write */
static int s_reads, s_consumes, s_fullOut, s_fullIn, s_ends;

static int pc_reads(void) /* one packet; what the PC's program sees comes with a packet that is not full, or with 4096 bytes */
{
    struct UsbdDeviceReq *r = s_input ? s_pipe[s_input].request : 0;
    const uint8_t *p;
    int n, i;

    if (!r || !s_configured) {
        return 0;
    }
    n = r->size - s_pipe[s_input].at;
    n = n < s_packet ? n : s_packet;
    p = port_read((uint8_t *)r->data + s_pipe[s_input].at, n);
    for (i = 0; i < n && p[i] == stream(s_taken + i, 0); i++) {
    }
    CHECK(i == n, "to the PC: byte %u is wrong", s_taken + i);
    s_taken += n;
    s_pipe[s_input].at += n;
    s_held += n;
    if (n < s_packet || s_held == 4096) {
        s_held = 0;
        s_ends++;
    }
    if (s_pipe[s_input].at == r->size) {
        complete(s_input, 0);
    }
    return 1;
}

static int pc_writes(void)
{
    struct UsbdDeviceReq *r = s_output ? s_pipe[s_output].request : 0;
    uint8_t b[512];
    int n, i;

    if (!r || !s_configured || (!s_chunk && s_given == s_goal)) {
        return 0;
    }
    if (!s_chunk) {
        s_chunk = rnd(4) ? 1 + rnd(1500) : 64 << rnd(5);
        s_chunk = (uint32_t)s_chunk < s_goal - s_given ? s_chunk : (int)(s_goal - s_given);
        s_chunk += !rnd(8) ? 1 << 16 : 0; /* with an empty packet at the end */
    }
    n = s_chunk & 0xFFFF;
    n = n < s_packet ? n : s_packet;
    for (i = 0; i < n; i++) {
        b[i] = stream(s_given + i, 1);
    }
    CHECK(s_pipe[s_output].at + n <= r->size, "more than the buffer");
    if (n) {
        port_write((uint8_t *)r->data + s_pipe[s_output].at, b, n);
    }
    s_given += n;
    s_chunk = s_chunk == 1 << 16 ? 0 : s_chunk - n;
    s_pipe[s_output].at += n;
    if (n < s_packet || s_pipe[s_output].at == r->size) {
        complete(s_output, 0);
    }
    return 1;
}

static int s_mixed, s_full, s_pulled, s_again;

static void interrupts(void)
{
    if (s_off || s_inInterrupt || !s_registered || rnd(4)) {
        return;
    }
    s_inInterrupt++;
    if (s_faults && !rnd(80) && s_configured) {
        int n = rnd(2) ? s_input : s_output;

        if (s_pipe[n].request) {
            s_injected++;
            complete(n, s_lastFault = 4);
        }
    }
    if (s_faults && !rnd(300)) {
        if (!s_configured || !rnd(5)) { /* also a second time without detach */
            s_again += s_configured;
            s_full = s_mixed ? rnd(2) : s_full;
            s_packet = s_full ? 64 : 512;
            plug(s_full);
        } else {
            s_pulled++;
            unplug();
        }
    }
    if (s_reads) {
        pc_reads();
    }
    pc_writes();
    s_inInterrupt--;
}

/* ---------------------------------------------------------------- the program */

static void program(void)
{
    uint32_t n, i;

    CHECK(s_link->txPut - s_link->txGet <= USBLINK_TX && s_link->rxPut - s_link->rxGet <= USBLINK_RX, "a ring has too much");
    n = 1 + rnd(rnd(3) ? 200 : 9000);
    n = n < USBLINK_TX - (s_made - s_link->txGet) ? n : USBLINK_TX - (s_made - s_link->txGet);
    n = n < s_most - s_made ? n : s_most - s_made;
    for (i = 0; i < n; i++) {
        s_link->tx[(s_made + i) % USBLINK_TX] = stream(s_made + i, 0);
    }
    s_link->txPut = s_made += n;
    s_fullOut += s_link->txPut - s_link->txGet == USBLINK_TX;
    s_fullIn += USBLINK_RX - (s_link->rxPut - s_seen) < 512;
    if (s_consumes) {
        n = 1 + rnd(700);
        n = n < s_link->rxPut - s_seen ? n : s_link->rxPut - s_seen;
        for (i = 0; i < n && s_link->rx[(s_seen + i) % USBLINK_RX] == stream(s_seen + i, 1); i++) {
        }
        CHECK(i == n, "to the program: byte %u is wrong", s_seen + i);
        s_link->rxGet = s_seen += n;
    }
}

static void run(void) { hand_over(1); }

/* ---------------------------------------------------------------- the cases */

static int run_case(int kind, int full, int way, int faults, int mixed)
{
    UsbLink *link = calloc(1, sizeof *link);
    uint32_t steps = 0, i;

    alarm(120);
    s_random = 1 + kind + full * 2 + way * 4 + faults * 16 + mixed * 32;
    link->kind = kind;
    memcpy(s_ram[2].memory, s_coding, 64); /* the loader has written it to the memory */
    if (!faults) {
        s_refuse = 1;
        CHECK(module_start(sizeof link, &link) == 1 && link->lastError == 0x80243004 && !s_events && !s_threads, "the bus driver does not want it");
        s_refuse = s_quit = s_ended = 0;
        link->errors = 0;
    }
    CHECK(module_start(0, 0) == 1, "without an address");
    CHECK(module_start(sizeof link, &link) == 0 && s_registered && !strcmp(s_registered->name, USBLINK_DRIVER), "start");
    s_inInterrupt = 1; /* none for now */
    CHECK(s_registered->start_func(0, 0) == 0, "sceUsbStart");
    s_started = 1;
    CHECK(module_stop() == 1 && s_registered && !s_ended, "it stops although the driver runs");
    for (i = 0; i < 3; i++) {
        run();
    }
    s_full = full;
    enumerate(kind, !full, !way && !faults && full);
    enumerate(kind, full, !way && !faults && full);
    plug(full);
    CHECK(link->ready == 1 && !link->opened, "ready");
    requests();
    run();
    CHECK(s_pipe[s_output].request && s_pipe[s_output].request->size == s_packet && !s_pipe[s_input].request, "it waits for one packet");

    /* the PC gets all at once, also when it ends with a full packet */
    for (i = 1; i <= USBLINK_TX; i = i % 64 ? i * 64 : i * 2) {
        uint32_t n;

        for (n = 0; n < i; n++) {
            link->tx[(s_made + n) % USBLINK_TX] = stream(s_made + n, 0);
        }
        link->txPut = s_made += i;
        for (n = 0; n < 4; n++) {
            run();
            while (pc_reads()) {
            }
        }
        CHECK(s_taken == s_made && !s_held && !s_pipe[s_input].request, "%u bytes: the PC still waits for %d", i, s_held + (int)(s_made - s_taken));
    }

    /* 1 MB in both directions, with pauses of the PC and of the program */
    s_goal = s_most = 1 << 20;
    s_faults = faults, s_mixed = mixed, s_way = way;
    s_reads = s_consumes = 1;
    s_inInterrupt = 0;
    while (s_taken < s_most || s_seen < s_goal || s_held) {
        if (++steps == 3000000) {
            CHECK(0, "it hangs: to the PC %u, to the program %u", s_taken, s_seen);
            break;
        }
        s_reads = rnd(400) ? s_reads : !s_reads;
        s_consumes = rnd(400) ? s_consumes : !s_consumes;
        if (rnd(3)) {
            program();
        }
        interrupts();
        if (s_bits || !rnd(3)) { /* something has happened, or 10 ms are over */
            run();
        }
    }
    s_inInterrupt = 1;
    CHECK(link->errors == (uint32_t)s_injected && (!s_injected || link->lastError == (uint32_t)s_lastFault), "%u errors, %d expected", link->errors,
          s_injected);
    CHECK(s_fullOut > 10 && s_fullIn > 10, "the rings were never full");
    CHECK(!faults || (s_pulled > 10 && s_again > 2 && s_injected > 50), "not enough faults");

    /* the end, with transfers on their way */
    s_faults = 0;
    if (!s_configured) {
        plug(full);
    }
    link->tx[s_made++ % USBLINK_TX] = 0;
    link->txPut = s_made;
    for (i = 0; i < 2; i++) {
        run();
        CHECK(s_pipe[s_input].request && s_pipe[s_output].request, "transfers before the end");
        plug(full); /* once more without detach */
    }
    run();
    s_registered->stop_func(0, 0);
    CHECK(!s_pipe[s_input].request && !s_pipe[s_output].request && !link->ready, "transfers after sceUsbStop");
    s_configured = s_started = 0;
    run();
    CHECK(module_stop() == 0 && !s_registered && !s_events && !s_threads && s_ended, "stop");
    printf("%s kind %d, %s speed, cancelled %s: %u bytes to the PC in %d reads, %u to the program, %d x pulled, %d x configured again, %d faults\n",
           s_wrong ? "FAILED" : "ok    ", kind, mixed ? "any " : full ? "full" : "high",
           way == 0 ? "before detach" : way == 1 ? "after detach " : "never        ", s_taken, s_ends, s_seen, s_pulled, s_again, s_injected);
    free(link);
    fflush(stdout);
    return s_wrong != 0;
}

int main(void)
{
    int i, status, failed = 0;

    for (i = 0; i < 2 * 2 * 7; i++) {
        int way = i / 4; /* 0: without faults, 1-3 and 4-6 with them */

        fflush(stdout);
        if (!fork()) {
            exit(run_case(i / 2 % 2, i % 2, way ? (way - 1) % 3 : 0, way > 0, way > 3));
        }
        wait(&status);
        failed += status != 0;
    }
    printf("%d cases, %d failed\n", i, failed);
    return failed != 0;
}
