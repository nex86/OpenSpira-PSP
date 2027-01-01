/* The first part of the program, small enough for every PSP: looks whether there is enough memory for the program in the same folder, and
 * loads it: OpenSpira.prx, or the one for another release than PAL. Without the C library. */
#include <pspkernel.h>
#include <pspctrl.h>
#include <pspdebug.h>
#include <kubridge.h>
#include "../src/inventory.h"
#include "../src/need.h"
#include "../src/model.h"
#include "../src/paths.h"

PSP_MODULE_INFO("OpenSpiraBoot", PSP_MODULE_USER, 0, 1);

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

/* For PSP memory check (check/check.c), which makes the file logs/startup.log before it starts this program: how far the start gets. Without the file nothing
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
static void place(char path[256], const char *category, const char *file)
{
    const char *part[] = { "ms0:", "/PSP/GAME/", category, category[0] ? "/" : "", "OPENSPIRA/", file };
    int i, k, n = 0;

    for (i = 0; i < 6; i++) {
        for (k = 0; part[i][k] && n < 255; k++)
            path[n++] = part[i][k];
    }
    path[n] = 0;
}

/* The path that the system gave leads to no OpenSpira.prx: a menu or plugin that starts programs in its own way, or the internal storage of a PSP Go. Looks where the program
 * belongs, then in the folders of the categories. */
static int look(char path[256], char program[256])
{
    static SceIoDirent e;
    int d, need;

    place(path, "", "OpenSpira.prx");
    place(program, "", "EBOOT.PBP");
    need = needed_kb(path);
    d = need ? -1 : sceIoDopen("ms0:/PSP/GAME");
    while (d >= 0 && !need && (__builtin_memset(&e, 0, sizeof e), sceIoDread(d, &e)) > 0) {
        if (e.d_name[0] != '.' && FIO_S_ISDIR(e.d_stat.st_mode)) {
            place(path, e.d_name, "OpenSpira.prx");
            place(program, e.d_name, "EBOOT.PBP");
            need = needed_kb(path);
        }
    }
    if (d >= 0)
        sceIoDclose(d);
    return need;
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

/* ---------------------------------------------------------------- who has the memory: only looked for if there is not enough */

static struct { MemoryReport report; Plugin plugin[PLUGINS]; char text[4096]; } *s_lists; /* not in the program: it stays in the memory during the game */
static int s_plugins;

/* KB that crash.prx gets later from an area of the system. Without the list it is taken for granted: better a try than none */
static unsigned int inventory(const char *folder, int length)
{
    static const char file[] = PATH_MODULE("memory");
    static char path[256];
    SceUID block = sceKernelAllocPartitionMemory(PSP_MEMORY_PARTITION_USER, "memory check", PSP_SMEM_High, sizeof *s_lists + 64, NULL);
    int i;

    if (block < 0)
        return NEED_EXTRA;
    s_lists = (void *)(((unsigned int)sceKernelGetBlockHeadAddr(block) + 63) & ~63u);
    for (i = 0; i < length; i++)
        path[i] = folder[i];
    for (length = 0; (path[i] = file[length]); i++, length++) {}
    i = inventory_read(path, &s_lists->report);
    step("boot: list of the modules", i);
    s_plugins = inventory_plugins(s_lists->plugin, &s_lists->report, s_lists->text, sizeof s_lists->text);
    return i || s_lists->report.partition[11].free >= NEED_EXTRA << 10 ? NEED_EXTRA : 0;
}

static void put_kb(unsigned int kb, int wide)
{
    char text[9], *p = text + sizeof text - 1;
    int i;

    *p = 0;
    for (i = 0; i < 7 && (wide || kb || !i); i++, kb /= 10)
        *--p = kb || !i ? '0' + kb % 10 : ' ';
    put(p);
    put(" KB");
}

static void short_of_memory(unsigned int need, unsigned int block, int small)
{
    static const char *const kinds[] = { "", "plugins", "parts of the custom firmware", "parts of the PSP's firmware" };
    unsigned int sum[4] = { 0 }, own = 0;
    int count[4] = { 0 }, i, k, lines = 0;

    put("\n OpenSpira cannot be started: not enough memory.\n\n Needed: ");
    put_mb(need);
    put(", free: ");
    put_mb(block);
    put(", missing: ");
    put_kb(need - block, 0);
    put("\n\n");
    for (i = 0; s_lists && i < s_lists->report.count; i++) {
        k = inventory_kind(s_lists->plugin, s_plugins, s_lists->report.module[i].name);
        sum[k] += s_lists->report.module[i].size;
        count[k]++;
    }
    if (s_lists && s_lists->report.count) {
        put(" In the memory with each game now:\n");
        for (k = OF_PLUGIN; k <= OF_FIRMWARE; k++) {
            put_kb((sum[k] + 1023) / 1024, 1);
            put("  ");
            put(kinds[k]);
            put(count[k] ? "\n" : ": none\n");
        }
        put("\n");
    }
    put(" What you can do:\n\n");
    if (!small)
        put(" - XMB, Custom Firmware Settings. ARK-5: Use Extra Memory: Auto; if\n   that is not enough, MAX. ARK-4: Forced, or this line in the file\n"
            "   SEPLUGINS/SETTINGS.TXT: homebrew, highmem, on\n");
    for (k = 1; k >= 0; k--) /* first those in the memory for programs */
        for (i = 0; i < s_plugins; i++) {
            const Plugin *p = &s_lists->plugin[i];
            int m;

            for (m = 0; m < s_lists->report.count && strncmp(s_lists->report.module[m].name, p->module, 27); m++) {}
            if (!p->loaded || m == s_lists->report.count || inventory_counts(&s_lists->report, s_lists->report.module[m].text) != k)
                continue;
            if (++lines > 12)
                continue;
            pspDebugScreenSetTextColor(k ? 0x7070ff : 0xffffff); /* red: takes memory from OpenSpira */
            put(k ? " - Switch off " : " - Perhaps ");
            put(p->file);
            put(k ? " (" : " too (");
            put_kb((p->size + 1023) / 1024, 0);
            put(")\n");
            pspDebugScreenSetTextColor(0xffffff);
            own += k ? p->size : 0;
        }
    if (lines) {
        put("   In the XMB: Plugins Manager, or in the file\n   ");
        for (i = 0; !s_lists->plugin[i].loaded; i++) {}
        put(s_pluginLists[s_lists->plugin[i].list]);
        put("\n");
    } else if (small) {
        put(" - This is a PSP-1000 with 32 MB of memory in all. Plugins of the\n   custom firmware take a part of it: switch them off for games.\n");
    }
    if (lines && !own)
        put("   These are in the system's own memory: only their buffers count.\n");
}

static int boot_main(SceSize size, void *args)
{
    static char path[256], other[256];
    const char *program = size ? args : "ms0:/PSP/GAME/OPENSPIRA/EBOOT.PBP";
    const char *file;
    const int small = psp_model() == MODEL_1000;
    const int internal = program[0] == 'e' && program[1] == 'f'; /* ef0:, only a PSP Go has it. OpenSpira and all its files are used from the memory stick only */
    unsigned int need, block, spare = small ? NEED_START_SMALL + NEED_SMALL_REST + NEED_SMALL_GAME : NEED_START + NEED_LARGE;
    int i, name = 0, folder, id, r;

    for (i = 0; program[i] && i < (int)sizeof path - 32; i++) {
        path[i] = program[i];
        if (program[i] == '/')
            name = i + 1;
    }
    folder = name;
    file = internal ? PATH_PROGRAM : program_for(program, size, path, folder);
    for (i = 0; (path[folder + i] = file[i]); i++) {}
    need = internal ? 0 : needed_kb(path);
    if (!need) /* its launcher says that the other one is missing */
        for (i = 0; (path[folder + i] = PATH_PROGRAM[i]); i++) {}
    need = need || internal ? need : needed_kb(path);
    if (!need && !internal) { /* the last one, if a new program could not be put in its place */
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
    if (!need && internal) {
        pspDebugScreenInit();
        put("\n OpenSpira runs only from the memory stick (M2), not from the system\n storage of the PSP Go.\n\n"
            " Put a memory stick into the PSP and copy the folder\n PSP/GAME/OPENSPIRA to the same place on it.");
        leave();
    }
    for (i = 0; i < folder; i++)
        s_steps[i] = path[i];
    for (i = 0; (s_steps[folder + i] = LOG_START[i]); i++) {}
    block = sceKernelMaxFreeMemSize() / 1024;
    step("boot: KB needed", need);
    step("boot: KB free", block);
    if (need && block < need + spare) {
        unsigned int extra = inventory(path, folder);

        spare -= small ? 0 : extra;
    }
    if (need && block >= need + spare) {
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
    short_of_memory(need + spare, block, small);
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
