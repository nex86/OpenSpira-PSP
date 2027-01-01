/* The PS2 SDK functions that the game calls, on the port's host interface (host.h). Compiled with the game's headers.
 * Kernel, disc drive, pads, DMA and GS control, sound processor link, C library parts. Files of the development PC and the hard disk do
 * not exist here: opening one fails, as on a console without them. */
#include "common.h"
#include "ffx/types.h"
#include "ffx/globals.h"
#include "ffx/funcs.h"
#include "ffx/dma_channel.h"
#include "ffx/gs_image.h"
#include "ffx/sif_rpc.h"
#include "ffx/op_sif_ext.h"
#include "ffx/chr_cmd.h"
#include "ffx/vu0_dev.h"
#include "ffx/host_hooks.h"
#include "vu0.h"
#include "host.h"
#include "disc.h"
#include "gfx.h"
#include "snd.h"
#include <stdarg.h>
#undef printf

int vsnprintf(char *, __SIZE_TYPE__, const char *, va_list);

Vu0Regs vu0_regs __attribute__((aligned(16))) = VU0_REGS_INIT; /* port_model.c loads them into the vector unit */
Vu0Vec vu0_data_mem[256];

/* ---------------------------------------------------------------- printf */

int ee_printf(const char *format, ...)
{
    char text[512];
    va_list ap;
    int n;

    va_start(ap, format);
    n = vsnprintf(text, sizeof text, format, ap);
    va_end(ap);
    host_puts(text); /* the game's own hook only cuts the output off (printf_cut) */
    return n;
}

unsigned int fptoui(float v) /* the EE's C library */
{
    return v <= 0.0f ? 0 : v < 2147483648.0f ? (u32)(int)v : v < 4294967296.0f ? (u32)(int)(v - 2147483648.0f) + 0x80000000u : ~0u;
}

void saHostPrint(const char *text) { host_puts(text); }

/* ---------------------------------------------------------------- kernel */

int DIntr(void) { return 1; } /* the effects guard VU0 with these; no interrupt handler uses it here */
int EIntr(void) { return 1; }
int CreateSema(SemaParam *p) { return host_sema_create(p->initCount, p->maxCount); }
int DeleteSema(int id) { host_sema_delete(id); return id; }
int SignalSema(int id) { return host_sema_signal(id); }
int iSignalSema(int id) { return host_sema_signal(id); }
int WaitSema(int id) { return host_sema_wait(id); }

int ReferSemaStatus(int id, SemaParam *p)
{
    p->numWaitThreads = host_sema_waiting(id);
    return id;
}

int CreateThread(ThreadParam *p) { return host_thread_create(p->entry, p->initPriority, host_small() ? 0x3000 : 0x8000, "game"); }
void StartThread(int id, void *arg) { host_thread_start(id, arg); }
void DeleteThread(int id) { host_thread_delete(id); }
void TerminateThread(int id) {} /* always followed by DeleteThread */
int GetThreadId(void) { return host_thread_self(); }
int ReferThreadStatus(int id, ThreadParam *p) { p->currentPriority = 0x20; return 1; }
void ChangeThreadPriority(int id, int priority) { host_thread_priority(id, priority); }

int AddIntcHandler(int irq, void (*handler)(void), int next)
{
    if (irq == 2) { /* vertical blank */
        host_vsync_handler(handler);
    }
    return 1;
}
void RemoveIntcHandler(int irq, int id)
{
    if (irq == 2) {
        host_vsync_handler(0);
    }
}
int EnableIntc(int irq) { return 1; }
int DisableIntc(int irq) { return 1; }
void FlushCache(int mode) {}

void func_002EA328(int code) { host_fatal("the game stopped (exit %d)", code); } /* exit */
void Sg_HostShell(char *command, ...) {} /* a command for the developers' PC */

/* ---------------------------------------------------------------- disc drive */

static struct { volatile int busy; u32 lsn; int sectors; void *buf; int sema, thread; } s_cd;
static CdCallback s_cdCallback;
/* The game reads a file's last, partly used sector on its own. It comes with the others: one access to the memory stick instead of two. */
static struct { u32 lsn; u8 data[0x800] __attribute__((aligned(64))); } s_tail;

static void cd_thread(void *unused)
{
    for (;;) {
        host_sema_wait(s_cd.sema);
        int r = disc_read(s_cd.lsn, s_cd.sectors, s_cd.buf);

        if (r == DISC_ABSENT) {
            host_fatal("The original of this movie was left out when ffxprep.exe prepared the disc (sector %u).", (unsigned)s_cd.lsn);
        } else if (r) {
            host_fatal("disc: read error at sector %u", (unsigned)s_cd.lsn); /* TODO: the launcher's error page */
        }
        if (g_CdSys.reading && s_cd.sectors > 1) {
            s_tail.lsn = disc_read(s_cd.lsn + s_cd.sectors, 1, s_tail.data) ? 0 : s_cd.lsn + s_cd.sectors;
        }
        s_cd.busy = 0;
        if (s_cdCallback) {
            s_cdCallback(1); /* SCECdFuncRead */
        }
    }
}

int sceCdInit(int mode)
{
    if (!s_cd.thread) {
        s_cd.sema = host_sema_create(0, 1);
        s_cd.thread = host_thread_create(cd_thread, 0x10, 0x4000, "disc");
        host_thread_start(s_cd.thread, 0);
    }
    return 1;
}
int sceCdRead(int lsn, int sectors, void *buf, sceCdRMode *mode)
{
    if (s_cd.busy) {
        return 0;
    }
    if (sectors == 1 && (u32)lsn == s_tail.lsn && lsn) {
        memcpy(buf, s_tail.data, 0x800);
        if (s_cdCallback) {
            s_cdCallback(1);
        }
        return 1;
    }
    mem_frame(); /* the memory that is read into may hold pictures that this frame has sent */
    s_cd.busy = 1;
    s_cd.lsn = lsn;
    s_cd.sectors = sectors;
    s_cd.buf = buf;
    host_sema_signal(s_cd.sema);
    return 1;
}
/* Until the disc is ready, but not longer than a vertical blank: the game counts its turns to see that a drive does not answer. The thread
 * that unpacks files runs meanwhile. */
void cd_wait(void)
{
    uint32_t start = host_time_us();

    do {
        host_delay(500);
    } while (s_cd.busy && host_time_us() - start < 16000);
}

int sceCdSync(int mode)
{
    while (mode == 0 && s_cd.busy) {
        host_delay(500);
    }
    return s_cd.busy;
}
int sceCdBreak(void) { return sceCdSync(0) == 0; }
int sceCdDiskReady(int mode) { return s_cd.busy ? 6 : 2; } /* not ready, complete */
int sceCdStatus(void) { return s_cd.busy ? 0x06 : 0x0A; }  /* reading, paused */
int sceCdGetError(void) { return 0; }
int sceCdGetDiskType(void) { return 0x14; }                /* PS2 DVD */
int sceCdMmode(int media) { return 1; }
int sceCdSeek(int lsn) { if (!s_cd.busy && s_cdCallback) s_cdCallback(1); return 1; }
int sceCdStandby(void) { return 1; }
int sceCdPause(void) { return 1; }
int sceCdPowerOff(void *status) { return 1; }
int sceCdInitEeCB(int priority, void *stack, int size) { return 1; }
CdCallback sceCdCallback(CdCallback cb) { CdCallback old = s_cdCallback; s_cdCallback = cb; return old; }
void *sceCdPOffCallback(void (*fn)(int), int arg) { return 0; }

int sceCdSearchFile(struct CdFileInfo *info, const u8 *name)
{
    struct { u32 lsn, size; char name[16]; u8 date[8]; u32 flag; } *f = (void *)info;
    uint32_t lsn, size;

    if (disc_find((const char *)name, &lsn, &size)) {
        host_log("disc: %s not found\n", name);
        return 0;
    }
    f->lsn = lsn;
    f->size = size;
    return 1;
}

int sceCdReadClock(void *clock)
{
    u8 *c = clock; /* status, second, minute, hour, pad, day, month, year in BCD */
    HostTime t;

    host_clock(&t);
#define BCD(v) ((v) / 10 << 4 | (v) % 10)
    c[0] = 0;
    c[1] = BCD(t.second);
    c[2] = BCD(t.minute);
    c[3] = BCD(t.hour);
    c[4] = 0;
    c[5] = BCD(t.day);
    c[6] = BCD(t.month);
    c[7] = BCD(t.year % 100);
    return 1;
}

/* ---------------------------------------------------------------- files of the development PC and the hard disk: none */

int sceOpen(const char *name, int flags, ...) { host_log("open %s: not here\n", name); return -1; }
int sceClose(int fd) { return -1; }
int sceRead(int fd, void *buf, int size) { return -1; }
int sceWrite(int fd, void *buf, int size) { return -1; }
int sceLseek(int fd, int offset, int whence) { return -1; }
s64 sceLseek64(int fd, s64 offset, int whence) { return -1; }
int sceIoctl(int fd, int request, void *arg) { if (arg) *(int *)arg = 0; return -1; }
int sceIoctl2(int fd, int request, const void *arg, u32 size, void *buf, u32 bufSize) { return -1; }
int sceDopen(const char *name) { return -1; }
int sceDclose(int fd) { return -1; }
int sceDread(int fd, void *entry) { return -1; }
/* -19 = no such device, a PS2 without a hard disk: then the title has no INSTALL, and nothing asks for the disk later */
int sceDevctl(char *name, int cmd, void *arg, int size, void *buf, int bufSize) { return -19; }
int sceFormat(const char *dev, const char *block, void *arg, int size) { return -1; }
int sceGetstat(u8 *name, void *stat) { return -1; }
int sceMount(const char *fs, const char *dev, int flag, void *arg, int size) { return -1; }
int sceUmount(const char *name) { return -1; }
int sceRemove(const char *name) { return -1; }
int sceSync(const char *dev, int flag) { return -1; }
int sceFsReset(void) { return 0; }

/* ---------------------------------------------------------------- pads: port 0, a DualShock 2 without motors */

int scePadInit(int mode) { return 1; }
int scePadEnd(void) { return 1; }
s32 scePadPortOpen(s32 port, s32 slot, PadBuffer *buf) { return 1; }
int scePadPortClose(int port, int slot) { return 1; }
int scePadGetState(int port, int slot) { return port == 0 && slot == 0 ? 6 : 0; } /* stable, none */
int scePadGetReqState(int port, int slot) { return 0; }
int scePadInfoMode(int port, int slot, int term, int index) { return term == 4 ? 2 : 7; }
int scePadSetMainMode(int port, int slot, int mode, int lock) { return 1; }
int scePadInfoPressMode(int port, int slot) { return 1; }
int scePadEnterPressMode(int port, int slot) { return 1; }
int scePadInfoAct(int port, int slot, int actuator, int term) { return 0; }
int scePadInfoComb(int port, int slot, int list, int index) { return 0; }
int scePadSetActAlign(int port, int slot, void *data) { return 1; }
int scePadSetActDirect(int port, int slot, void *data) { return 1; }

int scePadRead(int port, int slot, void *buf)
{
    static const u8 pressure[12] = { 13, 15, 12, 14, 4, 5, 6, 7, 2, 3, 0, 1 }; /* right left up down, tri circle cross square, L1 R1 L2 R2 */
    u8 *b = buf;
    HostPad pad;
    int i;

    host_pad(&pad);
    b[0] = 0;
    b[1] = 0x79;
    b[2] = ~(pad.buttons >> 8);
    b[3] = ~pad.buttons;
    b[4] = pad.rx;
    b[5] = pad.ry;
    b[6] = pad.lx;
    b[7] = pad.ly;
    for (i = 0; i < 12; i++) {
        b[8 + i] = pad.buttons >> pressure[i] & 1 ? 0xFF : 0;
    }
    return 32;
}

/* ---------------------------------------------------------------- DMA, GS and movie decoder control */

static const u16 s_dmaChannel[10] = { 0x8000, 0x9000, 0xA000, 0xB000, 0xB400, 0xC000, 0xC400, 0xC800, 0xD000, 0xD400 };

DmaChannel *sceDmaGetChan(int id) { return (DmaChannel *)(ee_hw + s_dmaChannel[id]); }
int sceDmaReset(int mode) { return 0; }
int sceDmaSync(DmaChannel *channel, int mode, int timeout) { return 0; }

static int dma_id(DmaChannel *channel)
{
    int offset = (u8 *)channel - ee_hw, i;

    for (i = 0; i < 10 && s_dmaChannel[i] != offset; i++) {
    }
    return i;
}

#define PHYS(p) ((const void *)((uptr)(p) & 0x0FFFFFFF)) /* the game marks scratchpad and uncached addresses in the top bits */

void sceDmaSend(DmaChannel *channel, const void *chain)
{
    int id = dma_id(channel);

    if (id == 1 || id == 2) {
        gfx_chain(id, PHYS(chain), channel->chcr.bits.tagTransfer);
    } else if (id != 0) { /* VIF0 only gets the reset packet */
        host_log("DMA %d chain: not handled\n", id);
    }
}

void sceDmaSendN(DmaChannel *channel, const void *data, int count)
{
    int id = dma_id(channel);

    if (id == 1 || id == 2) {
        gfx_data(id, PHYS(data), count);
    } else {
        host_log("DMA %d send: not handled\n", id);
    }
}

/* SADR: the game writes a pointer to ee_spr, the hardware would only use its low bits */
static const unsigned char *spr_place(uint32_t sadr) { return ee_spr + ((sadr - (uint32_t)ee_spr) & 0x3FF0); }

/* fromSPR (8): scratchpad address in sadr */
void sceDmaRecvN(DmaChannel *channel, void *data, int count)
{
    if (dma_id(channel) == 8) {
        memcpy((void *)PHYS(data), spr_place(channel->sadr), count * 16);
    } else {
        host_log("DMA %d receive: not handled\n", dma_id(channel));
    }
}

/* Both are for what is sent at once, between two pictures: the game waits for the end (sceGsSyncPath) and then uses the memory again. The colors of the
 * rooms' effects come this way, once for a room: were they lost, the splashes of water had wrong ones until the next room. */
void eeGifKick(void)
{
    gfx_upload_now = 1;
    gfx_data(2, PHYS(DMA_GIF_MADR), DMA_GIF_QWC);
    gfx_upload_now = 0;
    DMA_GIF_QWC = 0;
}

void eeGifChain(void)
{
    gfx_upload_now = 1;
    gfx_chain(2, PHYS(DMA_GIF_CHANNEL->tadr), 0);
    gfx_upload_now = 0;
}

void eeFromSpr(void)
{
    DmaChannel *c = DMA_FROM_SPR_CHANNEL;

    memcpy((void *)PHYS(c->madr), spr_place(c->sadr), c->qwc * 16);
    c->madr += c->qwc * 16;
    c->qwc = 0;
}

void sceGsResetGraph(int mode, int interlace, int omode, int ffmode)
{
    GsVideoMode *gp = &sceGsGetGParam()->fields;

    gp->interlace = interlace;
    gp->omode = omode;
    gp->ffmode = ffmode != 0;
    gp->version = 0x1B;
    if (mode == 0) {
        host_vsync_rate(omode == 3 ? 50 : 60);
    }
}
void sceGsResetPath(void) {}
int sceGsSyncPath(int mode, int timeout) { return 0; }
int sceGsSyncV(int mode) { TkSyncV(1); return 1; }

int sceGsSwapDBuffDc(SgDBuffDc *base, int side)
{
    side &= 1;
    gfx_display(base->disp[side].pmode, base->disp[side].dispfb.value, base->disp[side].display, base->disp[side].bgcolor);
    gfx_data(2, &base->page[side].tag, (*(u64 *)&base->page[side].tag & 0x7FFF) + 1);
    return 0;
}

int sceGsExecLoadImage(void *packet, void *src)
{
    gfx_data(2, PHYS(packet), 6);
    gfx_upload_now = 1;
    gfx_data(2, PHYS(src), ((u64 *)packet)[10] & 0x7FFF);
    gfx_upload_now = 0;
    return 0;
}

int sceGsExecStoreImage(GsStoreImage *sp, void *destination)
{
    gfx_store((const u64 *)&sp->gif + 2, (void *)PHYS(destination)); /* BITBLTBUF, TRXPOS, TRXREG as A+D pairs */
    return 0;
}

void sceIpuInit(void) {}
u32 sceIpuSync(int mode, int timeout) { return 0; }

void __main(void) {} /* constructors: none */

/* ---------------------------------------------------------------- the sound processor (IOP) */

int sceSifInitRpc(int mode) { return 0; }
int sceSifRebootIop(char *image) { return 1; }
int sceSifSyncIop(void) { return 1; }
int sceSifLoadModule(const char *name, int size, const char *args) { return 1; }
int sceSifCheckStatRpc(SifClientData *client) { return snd_busy(client->command); }
int sceSifDmaStat(int id) { return -1; } /* done */

int sceSifBindRpc(SifClientData *client, u32 id, int mode)
{
    client->command = id;
    client->serve = client;
    return 0;
}

int sceSifCallRpc(SifClientData *client, int fno, int mode, void *send, int sendSize, void *receive, int receiveSize,
                  SifRpcEndFunc end, volatile void *arg)
{
    snd_rpc(client->command, fno, send, sendSize, receive, receiveSize, end, arg);
    return 0;
}

int sceSifSetDma(SifDmaTransfer *dma, int count)
{
    int i;

    for (i = 0; i < count; i++) {
        snd_transfer(PHYS(dma[i].eeAddress), dma[i].iopAddress, dma[i].size);
    }
    return 1;
}

/* ---------------------------------------------------------------- C library: the PS2 newlib's generator, soft double helpers */

static u32 s_rand = 1;
int ee_rand(void) { return (s_rand = s_rand * 1103515245 + 12345) & 0x7FFFFFFF; }
void ee_srand(unsigned seed) { s_rand = seed; }

/* the PS2's library gives 0 outside the definition range, the PSP's no number or +-pi. A sum of products can exceed 1 by its last bit. */
#undef acosf
#undef acos
#undef atan2f
#undef atan2
float acosf(float);
float atan2f(float, float);
float atanf(float);
float sinf(float);
float cosf(float);
float powf(float, float);
float ee_acosf(float x) { return x >= -1.0f && x <= 1.0f ? acosf(x) : 0.0f; }
float ee_atan2f(float y, float x) { return x == 0.0f && y == 0.0f ? 0.0f : atan2f(y, x); }

/* The game gives these floats and makes floats of what they return. Neither CPU has double numbers: they would be calculated without the FPU,
 * at a hundred times the cost (a head that looks at somebody: 0.4 ms). In place of the C library's. */
double ee_acos(double x) { return ee_acosf((float)x); }
double ee_atan2(double y, double x) { return ee_atan2f((float)y, (float)x); }
double atan(double x) { return atanf((float)x); }
double sin(double x) { return sinf((float)x); }
double cos(double x) { return cosf((float)x); }
double pow(double x, double y) { return powf((float)x, (float)y); }

double dpadd(double a, double b) { return a + b; }
double dpsub(double a, double b) { return a - b; }
double dpmul(double a, double b) { return a * b; }
double dpdiv(double a, double b) { return a / b; }
int dpcmp(double a, double b) { return a < b ? -1 : a > b; }
double litodp(int a) { return a; }
int dptoli(double a) { return (int)a; }
unsigned int dptoul(double a) { return (unsigned)a; }
float dptofp(double a) { return (float)a; }
double fptodp(float a) { return a; }

/* (u64)float: libgcc goes through 8 software double functions, the 2D layers call it for each. The same for all above -2^31 and below 2^64. */
u64 __fixunssfdi(float a)
{
    union { float f; u32 u; } b = { a };

    return a < 2147483648.0f ? (u32)(int)a : (u64)((b.u & 0x7FFFFF) | 0x800000) << ((b.u >> 23 & 63) - 22);
}

/* the game's stderr (FILE of the PS2 newlib): writes nowhere */
struct _reent *ee_impure_ptr;
