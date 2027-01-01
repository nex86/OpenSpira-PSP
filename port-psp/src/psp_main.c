/* Start of the program on the PSP: log, memory report, input, files, the launcher, then the game. */
#include "host.h"
#include "model.h"
#include "config.h"
#include "crash.h"
#include "ee_mem.h"
#include "gfx.h"
#include "launcher.h"
#include "memory_check.h"
#include "lent.h"
#include "swap.h"
#include "ulv.h"
#include "options.h"
#include "plan.h"
#include "snd.h"
#include "paths.h"
#include <pspkernel.h>
#include <pspctrl.h>
#include <pspge.h>
#include <pspiofilemgr.h>
#include <pspiofilemgr_devctl.h>
#include <psppower.h>
#include <pspsdk.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

void overlay_check(void); /* overlay.c */

PSP_MODULE_INFO("OpenSpira", PSP_MODULE_USER, 0, 1);
PSP_MAIN_THREAD_ATTR(PSP_THREAD_ATTR_USER | PSP_THREAD_ATTR_VFPU);
PSP_MAIN_THREAD_STACK_SIZE_KB(256);
PSP_HEAP_SIZE_KB(2048); /* the figures' models (gfx_vu1.c, up to 1.4 MB) and small things; the game has its own heap (ee_mem.c) */

void Sg_Main(int argc, char **argv);

/* ---------------------------------------------------------------- log */

char log_ring[LOG_SIZE];
volatile uint32_t log_pos;

/* For PSP memory check (check/check.c): if it made the file logs/startup.log, the first messages also go there at once, so that a start that stops
 * without a picture shows how far it came. */
static char s_steps[300];
static volatile int s_stepsLeft;

static void step(const char *text, int size)
{
    int fd;

    if (s_stepsLeft <= 0)
        return;
    s_stepsLeft--;
    fd = sceIoOpen(s_steps, PSP_O_WRONLY | PSP_O_APPEND, 0777);
    if (fd < 0) {
        s_stepsLeft = 0;
        return;
    }
    sceIoWrite(fd, text, size);
    sceIoClose(fd);
}

/* time: put in front of each line */
static void add(const char *text, const char *time)
{
    static int inside;
    int intr = sceKernelCpuSuspendIntr();
    uint32_t pos = log_pos;
    const char *p, *t;

    for (p = text; *p; p++) {
        for (t = inside ? "" : time; *t; t++)
            log_ring[pos++ & (LOG_SIZE - 1)] = *t;
        log_ring[pos++ & (LOG_SIZE - 1)] = *p;
        inside = *p != '\n';
    }
    log_pos = pos;
    sceKernelCpuResumeIntr(intr);
    sceIoWrite(1, text, p - text);
    step(text, p - text);
}

void host_puts(const char *text)
{
    static SceInt64 start;
    SceInt64 now = sceKernelGetSystemTimeWide();
    unsigned ms;
    char time[16];

    start = start ? start : now;
    ms = (now - start) / 1000;
    snprintf(time, sizeof time, "%5u.%03u ", ms / 1000, ms % 1000);
    add(text, time);
}

void host_report(const char *text) { add(text, ""); }

void host_log(const char *format, ...)
{
    char text[256];
    va_list ap;

    va_start(ap, format);
    vsnprintf(text, sizeof text, format, ap);
    va_end(ap);
    host_puts(text);
}

void host_fatal(const char *format, ...)
{
    char text[256];
    va_list ap;

    va_start(ap, format);
    vsnprintf(text, sizeof text, format, ap);
    va_end(ap);
    host_puts("FATAL: ");
    host_puts(text);
    host_puts("\n");
    crash_fatal(text);
}

void host_dead(const char *name) { host_fatal("%s: code that the disc does not have", name); }

void host_memory_report(const char *when)
{
    host_log("memory %s: %d KB free, largest block %d KB, VRAM %d KB, CPU %d MHz, bus %d MHz\n", when,
             (int)sceKernelTotalFreeMemSize() / 1024, (int)sceKernelMaxFreeMemSize() / 1024, (int)sceGeEdramGetSize() / 1024,
             scePowerGetCpuClockFrequencyInt(), scePowerGetBusClockFrequencyInt());
}

/* For the debug line "memory <KB>": the emulator gives programs 56 MB, a PSP 52, or 55 with ARK's extra memory. The program then finds this
 * much less. */
void host_memory_take(int kb)
{
    if (sceKernelAllocPartitionMemory(PSP_MEMORY_PARTITION_USER, "taken away", PSP_SMEM_High, kb << 10, NULL) < 0)
        host_log("memory: %d KB cannot be taken away\n", kb);
}

/* ---------------------------------------------------------------- files */

static char s_dir[256];

const char *host_dir(void) { return s_dir; }

/* Open files. A PSP has no more than 10 of the memory stick open at once (the emulator 64), and the system's dialogs need some, too: only the KEEP
 * that were used last really are. The driver may also forget them in standby (or when the stick is taken out): then an access fails. In both
 * cases the file is opened again by its name when it is used next. */
#define FILES 32
#define KEEP 6
static struct { SceUID fd; int used, write; uint32_t turn; char name[120]; } s_file[FILES]; /* fd < 0: not open now; name: in the program's folder, or a whole path */
static uint32_t s_turn, s_again, s_reads;  /* how often one of them was opened again; accesses */
static SceUID s_ioSema;
static volatile int s_slept; /* s after a standby in which the stick may not be ready yet */

/* closes the one that was not used for the longest time if at least "least" are open */
static int park(int least)
{
    int i, n = 0, old = -1;

    for (i = 0; i < FILES; i++) {
        if (s_file[i].used && s_file[i].fd >= 0) {
            n++;
            if (old < 0 || (int32_t)(s_file[i].turn - s_file[old].turn) < 0)
                old = i;
        }
    }
    if (old < 0 || n < least)
        return 0;
    sceIoClose(s_file[old].fd);
    s_file[old].fd = -1;
    return 1;
}

static SceUID open_real(const char *path, int flags)
{
    SceUID fd;

    while (park(KEEP)) {}
    while ((fd = sceIoOpen(path, flags, 0777)) < 0 && fd != (SceUID)0x80010002 && park(1)) {} /* that one: there is no such file */
    return fd;
}

int host_open(const char *path, int write)
{
    int i, n = strlen(s_dir), inside = !strncmp(path, s_dir, n);
    SceUID fd = -1;

    if (strlen(path + (inside ? n : 0)) >= sizeof s_file->name) {
        host_log("files: %s: the name is too long\n", path);
        return -1;
    }
    sceKernelWaitSema(s_ioSema, 1, NULL);
    for (i = 0; i < FILES && s_file[i].used; i++) {}
    if (i < FILES)
        fd = open_real(path, write ? PSP_O_RDWR | PSP_O_CREAT : PSP_O_RDONLY);
    if (fd >= 0) {
        s_file[i].used = 1;
        s_file[i].fd = fd;
        s_file[i].write = write;
        s_file[i].turn = ++s_turn;
        strcpy(s_file[i].name, path + (inside ? n : 0));
    }
    sceKernelSignalSema(s_ioSema, 1);
    if (i == FILES)
        host_log("files: more than %d open\n", FILES);
    return fd < 0 ? fd : i + 1;
}

void host_close(int fd)
{
    if (fd < 1 || fd > FILES || !s_file[fd - 1].used)
        return;
    sceKernelWaitSema(s_ioSema, 1, NULL);
    if (s_file[fd - 1].fd >= 0)
        sceIoClose(s_file[fd - 1].fd);
    s_file[fd - 1].used = 0;
    sceKernelSignalSema(s_ioSema, 1);
}

/* 1 = the file has a new handle */
static int open_again(int i)
{
    char path[sizeof s_dir + sizeof s_file[i].name];
    int lost = s_file[i].fd >= 0;

    snprintf(path, sizeof path, "%s%s", strchr(s_file[i].name, ':') ? "" : s_dir, s_file[i].name);
    if (lost)
        sceIoClose(s_file[i].fd);
    s_file[i].fd = -1;
    do {
        s_file[i].fd = open_real(path, s_file[i].write ? PSP_O_RDWR : PSP_O_RDONLY);
        if (s_file[i].fd < 0 && s_slept) {
            s_slept--;
            sceKernelDelayThread(100000);
        }
    } while (s_file[i].fd < 0 && s_slept);
    s_again++;
    if (lost || s_file[i].fd < 0)
        host_log("files: %s opened again (%08x)\n", s_file[i].name, s_file[i].fd);
    return s_file[i].fd >= 0;
}

/* position and access belong together; buf = NULL: the size */
static int64_t access_file(int fd, int64_t pos, void *buf, int size, int write)
{
    int64_t n = -1;
    int i = fd - 1, tries;

    if (i < 0 || i >= FILES || !s_file[i].used)
        return -1;
    sceKernelWaitSema(s_ioSema, 1, NULL);
    s_file[i].turn = ++s_turn;
    s_reads++;
    for (tries = 0; tries < 2; tries++) {
        if (s_file[i].fd < 0 && !open_again(i))
            break;
        if (!buf)
            n = sceIoLseek(s_file[i].fd, 0, PSP_SEEK_END);
        else if (sceIoLseek(s_file[i].fd, pos, PSP_SEEK_SET) != pos)
            n = -1;
        else
            n = write ? sceIoWrite(s_file[i].fd, buf, size) : sceIoRead(s_file[i].fd, buf, size);
        if (n >= 0 || tries || !open_again(i))
            break;
    }
    sceKernelSignalSema(s_ioSema, 1);
    return n;
}

int64_t host_size(int fd) { return access_file(fd, 0, NULL, 0, 0); }
int host_pread(int fd, int64_t pos, void *buf, int size) { return (int)access_file(fd, pos, buf, size, 0); }
int host_pwrite(int fd, int64_t pos, const void *buf, int size) { return (int)access_file(fd, pos, (void *)buf, size, 1); }

void host_io_hold(int on)
{
    SceUInt limit = 3000000; /* the system does not wait forever */

    if (on) {
        if (sceKernelWaitSema(s_ioSema, 1, &limit) < 0)
            host_log("files: an access does not end\n");
    } else {
        s_slept = 50;
        sceKernelSignalSema(s_ioSema, 1);
    }
}

/* Only within a folder: a PSP, unlike the emulator, gives the file its new name but leaves it where it is */
int host_rename(const char *from, const char *to)
{
    const char *a = strrchr(from, '/'), *b = strrchr(to, '/');

    if (!a || !b || a - from != b - to || strncmp(from, to, a - from))
        return -1;
    return sceIoRename(from, to);
}

int host_remove(const char *path)
{
    int r = sceIoRemove(path);

    return r < 0 ? sceIoRmdir(path) : r;
}

int host_mkdir(const char *path) { return sceIoMkdir(path, 0777); }

/* "ms0:", see boot/boot.c */
static const char *device(char *name)
{
    snprintf(name, 8, "%.*s", (int)strcspn(s_dir, "/"), s_dir);
    return name;
}

void host_sync(void)
{
    char name[8];

    sceIoSync(device(name), 0);
}

int64_t host_changed(const char *path)
{
    SceIoStat s;

    if (sceIoGetstat(path, &s) < 0)
        return -1;
    return ((int64_t)s.sce_st_mtime.year << 40) | ((int64_t)s.sce_st_mtime.month << 32) | (s.sce_st_mtime.day << 24) | (s.sce_st_mtime.hour << 16)
         | (s.sce_st_mtime.minute << 8) | s.sce_st_mtime.second;
}

int host_append(const char *name, const void *data, int size)
{
    SceUInt limit = 1000000; /* a thread that made a fault may have kept it, or the PSP goes to standby */
    char path[300];
    SceUID fd;
    int n = -1;

    if (sceKernelWaitSema(s_ioSema, 1, &limit) < 0)
        return -1;
    snprintf(path, sizeof path, "%s%s", s_dir, name);
    fd = sceIoOpen(path, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_APPEND, 0777);
    if (fd >= 0) {
        n = sceIoWrite(fd, data, size);
        sceIoClose(fd);
    }
    sceKernelSignalSema(s_ioSema, 1);
    return n == size ? n : -1;
}

int host_wlan(void) { return psp_model() != MODEL_STREET; }

int host_vita(void)
{
    static int8_t is = -1;

    if (is < 0)
        is = psp_vita();
    return is;
}

int host_small(void)
{
    static int8_t is = -1;

#ifdef SMALL_PSP
    is = 1;
#endif
    if (is < 0)
        is = psp_model() == MODEL_1000;
    return is;
}

/* The first code of the program, before the C library takes its heap and makes the main thread: smaller ones for a PSP-1000. The most seen: a stack
 * of 5 KB, a heap of 630 KB for the figures' models and 300 for the rest. */
int __real_module_start(SceSize size, void *args);

int __wrap_module_start(SceSize size, void *args)
{
    if (host_small()) {
        sce_newlib_stack_kb_size = 64;
        sce_newlib_heap_kb_size = 1100;
    }
    return __real_module_start(size, args);
}

int host_emulator(void)
{
    static int8_t is = -1; /* it is asked in each picture */

    if (is < 0) {
        uint32_t out = 0;

        is = sceIoDevctl("kemulator:", 3, NULL, 0, &out, sizeof out) >= 0;
    }
    return is;
}

int host_free_kb(void)
{
    SceDevInf info = { 0 };
    SceDevctlCmd command = { &info };
    char name[8];

    if (sceIoDevctl(device(name), SCE_PR_GETDEV, &command, sizeof command, NULL, 0) < 0)
        return 0;
    return (int)((u64)info.freeClusters * info.sectorCount * info.sectorSize / 1024);
}

int host_dir_open(const char *path) { return sceIoDopen(path); }
void host_dir_close(int d) { sceIoDclose(d); }

int host_dir_next(int d, HostEntry *entry)
{
    SceIoDirent e;

    do {
        memset(&e, 0, sizeof e); /* the driver takes d_private as a pointer */
        if (sceIoDread(d, &e) <= 0)
            return 0;
    } while (e.d_name[0] == '.' || strlen(e.d_name) >= sizeof entry->name);
    strcpy(entry->name, e.d_name);
    entry->size = (int)e.d_stat.st_size;
    entry->folder = FIO_S_ISDIR(e.d_stat.st_mode) != 0;
    return 1;
}

/* For the debug line "usage <s>": every s seconds the least free memory since the last line, what gfx_mem.c did, and the stacks' free ends */
static int usage_thread(SceSize size, void *args)
{
    int seconds = *(int *)args, least, block, n, i;
    SceUID ids[32];

    (void)size;
    for (;;) {
        for (least = block = 1 << 30, i = 0; i < seconds * 20; i++) {
            int free = sceKernelTotalFreeMemSize(), largest = sceKernelMaxFreeMemSize();

            least = free < least ? free : least, block = largest < block ? largest : block;
            sceKernelDelayThread(50000);
        }
        host_log("usage: %d KB free, largest block %d KB; ", least >> 10, block >> 10);
        host_puts(mem_usage());
        host_log("\nusage: %u accesses to files, %u opened again\n", (unsigned)s_reads, (unsigned)s_again);
        if (sceKernelGetThreadmanIdList(SCE_KERNEL_TMID_Thread, ids, 32, &n) < 0)
            n = 0;
        host_puts("usage: free of the stacks:");
        for (i = 0; i < n; i++) {
            SceKernelThreadInfo t = { .size = sizeof t };

            if (sceKernelReferThreadStatus(ids[i], &t) >= 0)
                host_log(" %s %d/%d", t.name, sceKernelGetThreadStackFreeSize(ids[i]), t.stackSize);
        }
        host_puts("\n");
    }
    return 0;
}

void host_usage(int seconds)
{
    SceUID t = sceKernelCreateThread("usage", usage_thread, 0x12, 0x1000, PSP_THREAD_ATTR_USER, NULL);

    sceKernelStartThread(t, sizeof seconds, &seconds);
}

/* ---------------------------------------------------------------- start */

static int exit_callback(int a, int b, void *c)
{
    (void)a; (void)b; (void)c;
    launcher_leave(0);
}

static int power_callback(int n, int flags, void *c)
{
    (void)n; (void)c;
    launcher_power(flags);
    return 0;
}

static int callback_thread(SceSize size, void *args)
{
    (void)size; (void)args;
    sceKernelRegisterExitCallback(sceKernelCreateCallback("exit", exit_callback, NULL));
    scePowerRegisterCallback(-1, sceKernelCreateCallback("power", power_callback, NULL));
    sceKernelSleepThreadCB();
    return 0;
}

int main(int argc, char **argv)
{
    const char *program = argc > 0 ? argv[0] : "ms0:/PSP/GAME/OPENSPIRA/EBOOT.PBP";
    char *slash;
    SceUID t;

    s_ioSema = sceKernelCreateSema("io", 0, 1, 1, NULL);
    snprintf(s_dir, sizeof s_dir, "%s", program);
    slash = strrchr(s_dir, '/');
    if (slash)
        slash[1] = 0;
    snprintf(s_steps, sizeof s_steps, "%s" LOG_START, s_dir);
    s_stepsLeft = 300;
    host_log("start: %s\n", program);
    ulv_init();
    paths_init();
    launcher_init(program, argc > 1 ? argv[1] : 0);
    t = sceKernelCreateThread("callbacks", callback_thread, 0x11, 0x2000, PSP_THREAD_ATTR_USER, NULL);
    sceKernelStartThread(t, 0, NULL);
    sceCtrlSetSamplingCycle(0);
    sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);
    host_float_mode();
    host_memory_report("at the start");
    memory_look(); /* crash_init takes some */
    crash_init();
    host_log("start: settings\n");
    config_load();
    debug_init();
    if (!host_small())
        ee_memory();
    host_log("start: graphics\n");
    lent_init();
    if (host_small())
        swap_init(lent_start());
    gfx_init();
    host_log("start: launcher\n");
    launcher_run();
    if (plan.half || (option_optimized && option_optimized_used && option_optimized_there == 1000))
        mem_half(!option_optimized_used); /* the file has the figures so already */
    overlay_check();
    host_log("start: sound\n");
    snd_init();
    if (host_small())
        ee_memory(); /* all that is left */
    swap_init((void *)(uintptr_t)ee_host(0x1D00000)); /* if it was switched on or off in the launcher */
    host_memory_report("before the game");
    crash_game = 1;
    Sg_Main(0, NULL);
    return 0;
}
