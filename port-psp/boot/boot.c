/* The first part of the program, small enough for every PSP: looks whether there is enough memory for the program in the same folder, and
 * loads it: OpenSpira.prx, or the one for another release than PAL. Without the C library. */
#include <pspkernel.h>
#include <pspctrl.h>
#include <pspdebug.h>
#include <kubridge.h>
#include "../src/paths.h"

PSP_MODULE_INFO("OpenSpiraBoot", PSP_MODULE_USER, 0, 1);

/* What the program allocates later, measured 15.4 MB: 11.3 for the renderer (gfx_mem.c), 3.4 for iopsound.prx, stacks, the C library's heap.
 * With less it runs, but without sound. */
#define SPARE_KB 16384

static void put(const char *text) { pspDebugScreenPuts(text); }

static void put_mb(unsigned int kb)
{
    char text[8], *p = text + sizeof text - 1;
    unsigned int n = (kb + 512) / 1024;

    *p = 0;
    do {
        *--p = '0' + n % 10;
        n /= 10;
    } while (n);
    put(p);
    put(" MB");
}

static void put_hex(unsigned int n)
{
    char text[9];
    int i;

    for (i = 7; i >= 0; i--, n >>= 4)
        text[i] = "0123456789ABCDEF"[n & 15];
    text[8] = 0;
    put(text);
}

/* For OpenSpira Check (check/check.c), which makes the file logs/startup.log before it starts this program: how far the start gets. Without the file nothing
 * is written. */
static char s_steps[288];

static void step(const char *text, unsigned int number)
{
    char hex[11];
    int i, n = 0, fd = s_steps[0] ? sceIoOpen(s_steps, PSP_O_WRONLY | PSP_O_APPEND, 0777) : -1;

    if (fd < 0)
        return;
    while (text[n])
        n++;
    hex[0] = ' ';
    for (i = 8; i > 0; i--, number >>= 4)
        hex[i] = "0123456789ABCDEF"[number & 15];
    hex[9] = '\r';
    hex[10] = '\n';
    sceIoWrite(fd, text, n);
    sceIoWrite(fd, hex, sizeof hex);
    sceIoClose(fd);
}

static void leave(void)
{
    SceCtrlData pad;

    put("\n\n Press X to go back.\n");
    do {
        sceKernelDelayThread(50000);
        sceCtrlPeekBufferPositive(&pad, 1);
    } while (!(pad.Buttons & (PSP_CTRL_CROSS | PSP_CTRL_CIRCLE | PSP_CTRL_START)));
    sceKernelExitGame();
    sceKernelSleepThread();
}

/* the memory that the program's segments take, in KB; 0 = no such file */
static unsigned int needed_kb(const char *path)
{
    static struct { unsigned char id[16]; short type, machine; int version, entry, phoff, shoff, flags; short size, phsize, phnum; } head;
    static struct { int type, offset, vaddr, paddr, filesz, memsz, flags, align; } part;
    unsigned int end = 0;
    int i, fd = sceIoOpen(path, PSP_O_RDONLY, 0777);

    if (fd < 0)
        return 0;
    sceIoRead(fd, &head, sizeof head);
    for (i = 0; i < head.phnum; i++) {
        sceIoLseek32(fd, head.phoff + i * head.phsize, PSP_SEEK_SET);
        if (sceIoRead(fd, &part, sizeof part) == sizeof part && part.type == 1 && (unsigned int)(part.vaddr + part.memsz) > end)
            end = part.vaddr + part.memsz;
    }
    sceIoClose(fd);
    return (end + 1023) / 1024;
}

/* "ms0:/PSP/GAME/<name>/<file>", with a category's folder (plugin) as "ms0:/PSP/GAME/<category>/<name>/<file>" */
static void place(char path[256], const char *device, const char *category, const char *file)
{
    const char *part[] = { device, "/PSP/GAME/", category, category[0] ? "/" : "", "OPENSPIRA/", file };
    int i, k, n = 0;

    for (i = 0; i < 6; i++) {
        for (k = 0; part[i][k] && n < 255; k++)
            path[n++] = part[i][k];
    }
    path[n] = 0;
}

/* The path that the system gave leads to no OpenSpira.prx: a menu or plugin that starts programs in its own way. Looks where the program
 * belongs, then in the folders of the categories. */
static int look(char path[256], char program[256])
{
    static const char device[2][5] = { "ms0:", "ef0:" };
    static char folder[16] = "ms0:/PSP/GAME";
    static SceIoDirent e;
    int i, d, need;

    for (i = 0; i < 2; i++) {
        place(path, device[i], "", "OpenSpira.prx");
        place(program, device[i], "", "EBOOT.PBP");
        need = needed_kb(path);
        folder[0] = device[i][0];
        folder[1] = device[i][1];
        d = need ? -1 : sceIoDopen(folder);
        while (d >= 0 && !need && (__builtin_memset(&e, 0, sizeof e), sceIoDread(d, &e)) > 0) {
            if (e.d_name[0] != '.' && FIO_S_ISDIR(e.d_stat.st_mode)) {
                place(path, device[i], e.d_name, "OpenSpira.prx");
                place(program, device[i], e.d_name, "EBOOT.PBP");
                need = needed_kb(path);
            }
        }
        if (d >= 0)
            sceIoDclose(d);
        if (need)
            return need;
    }
    return 0;
}

/* The program for the disc: "start=SLUS-20312" comes from the launcher as the second argument, otherwise the settings have the disc of the last start */
static const char *program_for(const char *args, int size, const char *folder, int length)
{
    static const struct { char serial[11], path[24]; } others[] = { /* as in src/region.c */
        { "SLUS-20312", "data/usa.prx" }, { "SLPS-25088", "data/international.prx" } };
    static const char key[] = "\ndisc=", start[] = "start=", config[] = "config/" NAME_SETTINGS;
    static char text[4096] = "\n", path[256];
    const char *disc = 0;
    int i, k, n, fd;

    for (i = 0; i < size && args[i]; i++) {}
    for (k = 0; ++i < size && start[k] && args[i] == start[k]; k++) {}
    if (!start[k] && size - i >= 10) {
        disc = args + i;
    } else {
        for (i = 0; i < length; i++)
            path[i] = folder[i];
        for (k = 0; (path[i] = config[k]); i++, k++) {}
        fd = sceIoOpen(path, PSP_O_RDONLY, 0777);
        n = fd < 0 ? 0 : sceIoRead(fd, text + 1, sizeof text - 1);
        if (fd >= 0)
            sceIoClose(fd);
        for (i = 0; !disc && i + 16 < n; i++) {
            for (k = 0; key[k] && text[i + k] == key[k]; k++) {}
            if (!key[k])
                disc = text + i + k;
        }
    }
    for (i = 0; disc && i < 2; i++) {
        for (k = 0; others[i].serial[k] && disc[k] == others[i].serial[k]; k++) {}
        if (!others[i].serial[k])
            return others[i].path;
    }
    return PATH_PROGRAM;
}

static int boot_main(SceSize size, void *args)
{
    static char path[256], other[256];
    const char *program = size ? args : "ms0:/PSP/GAME/OPENSPIRA/EBOOT.PBP";
    const char *file;
    unsigned int need, block;
    int i, name = 0, folder, id, r;

    for (i = 0; program[i] && i < (int)sizeof path - 32; i++) {
        path[i] = program[i];
        if (program[i] == '/')
            name = i + 1;
    }
    folder = name;
    file = program_for(program, size, path, folder);
    for (i = 0; (path[folder + i] = file[i]); i++) {}
    need = needed_kb(path);
    if (!need) /* its launcher says that the other one is missing */
        for (i = 0; (path[folder + i] = PATH_PROGRAM[i]); i++) {}
    need = need ? need : needed_kb(path);
    if (!need) { /* the last one, if a new program could not be put in its place */
        for (i = 0; path[i]; i++)
            other[i] = path[i];
        for (name = 0; name < 5; name++)
            other[i + name] = ".old"[name];
        if (needed_kb(other)) {
            sceIoRename(other, path);
            need = needed_kb(path);
        }
    }
    if (!need && (need = look(path, other)) != 0) {
        args = other;
        for (size = 1; other[size - 1]; size++)
            folder = other[size - 1] == '/' ? (int)size : folder;
    }
    for (i = 0; i < folder; i++)
        s_steps[i] = path[i];
    for (i = 0; (s_steps[folder + i] = LOG_START[i]); i++) {}
    block = sceKernelMaxFreeMemSize() / 1024;
    step("boot: KB needed", need);
    step("boot: KB free", block);
    if (need && block >= need + SPARE_KB) {
        id = sceKernelLoadModule(path, 0, NULL);
        step("boot: OpenSpira.prx loaded", id);
        if (id >= 0) {
            r = sceKernelStartModule(id, size, args, &i, NULL);
            step("boot: OpenSpira.prx started", r);
            if (r >= 0)
                return sceKernelExitDeleteThread(0);
            id = r;
        }
        pspDebugScreenInit();
        put("\n OpenSpira cannot be started: OpenSpira.prx, error ");
        put_hex(id);
        put(".\n Copy the program's folder to the memory stick again.");
        leave();
    }
    pspDebugScreenInit();
    if (!need) {
        put("\n OpenSpira cannot be started: the file OpenSpira.prx is missing.\n\n It belongs in the same folder as EBOOT.PBP.");
        leave();
    }
    put("\n OpenSpira cannot be started: not enough memory.\n\n Needed: ");
    put_mb(need + SPARE_KB);
    put(", free: ");
    put_mb(block);
    put(".\n\n");
    if (kuKernelGetModel() == 0) { /* asks the custom firmware; an error is not 0 */
        put(" This is a PSP-1000. It has 32 MB of memory in all, OpenSpira\n needs a PSP-2000, PSP-3000 or PSP Go (64 MB).");
    } else {
        put(" This PSP has 64 MB, but the custom firmware gives programs only\n a part of it. The setting is in the XMB, Custom Firmware Settings:\n\n"
            " ARK-5: Use Extra Memory: Auto; if that is not enough, MAX.\n\n"
            " ARK-4: Use Extra Memory: Forced, or this line in the file\n        SEPLUGINS/SETTINGS.TXT: homebrew, highmem, on");
    }
    leave();
    return 0;
}

int module_start(SceSize size, void *args)
{
    SceUID t = sceKernelCreateThread("boot", boot_main, 0x20, 0x2000, PSP_THREAD_ATTR_USER, NULL);

    if (t >= 0)
        sceKernelStartThread(t, size, args);
    return 0;
}
