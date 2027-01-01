/* The check of the memory at each start: the modules that the system and the custom firmware have loaded beside this program, the plugins among them, what
 * each takes and where, whether the rest is enough for OpenSpira, and what the player could switch off. Only what is loaded now is listed: that is what
 * runs with a game. Nothing on the PSP is changed. No PS2 counterpart. */
#include "memory_check.h"
#include "host.h"
#include "inventory.h"
#include "inventory_text.h"
#include "need.h"
#include "options.h"
#include "paths.h"
#include "swap.h"
#include <kubridge.h>
#include <pspkernel.h>
#include <stdio.h>
#include <stdlib.h>

#define TEXT 4096
#define LINES (MEMORY_MODULES + PLUGINS + 24)

enum { RESULT, HAVE, NEED, REDS, HINTS, HINT_PLUGIN, HINT_EXTRA, HINT_DEBUG, HINT_SWAP, HINT_NONE, HINT_BUFFERS, MODULES /* in kinds: OF_... */, MODULE, NO_MODULES, NO_LIST, HEAD_PROGRAMS, OWN,
       OTHERS, BUFFERS, FREE, SYSTEM_FREE, GO_ON };
typedef struct { uint8_t what, kind; int16_t index; int kb; } Line;
typedef struct {
    MemoryReport report;
    Plugin plugin[PLUGINS];
    Line line[LINES];
    char text[TEXT];
} Lists;

static Lists *s;
static SceUID s_block;
static int s_plugins, s_lines, s_error;
static int s_free, s_largest, s_own, s_need, s_all; /* KB: free at the start, what this program has already; need: to run at all, all: with everything */
int memory_state = MEMORY_ENOUGH;

/* ---------------------------------------------------------------- what is there */

static int kb(uint32_t bytes) { return (int)((bytes + 1023) / 1024); }

static void judge(void)
{
    const int small = host_small(), extra = !s_error && s->report.partition[11].result >= 0 && s->report.partition[11].free >= NEED_EXTRA << 10 ? NEED_EXTRA : 0;

    s_need = small ? NEED_SMALL_REST + NEED_SMALL_GAME : NEED_LARGE - extra;
    s_all = small ? NEED_SMALL_REST + NEED_SMALL_ALL : NEED_LARGE_ALL - extra;
    memory_state = s_free < s_need ? MEMORY_SHORT : s_free < s_all ? MEMORY_TIGHT : MEMORY_ENOUGH;
}

void memory_look(void)
{
    char path[300];
    int i, sums[4] = { 0 }, counts[4] = { 0 }, model = kuKernelGetModel();
    uint32_t time = host_time_us();

    s_free = sceKernelTotalFreeMemSize() >> 10;
    s_largest = sceKernelMaxFreeMemSize() >> 10;
    s_block = sceKernelAllocPartitionMemory(PSP_MEMORY_PARTITION_USER, "memory check", PSP_SMEM_High, sizeof *s + 64, NULL);
    if (s_block < 0) {
        memory_state = MEMORY_SHORT;
        return;
    }
    s = (Lists *)(((uintptr_t)sceKernelGetBlockHeadAddr(s_block) + 63) & ~63);
    memset(s, 0, sizeof *s);
    snprintf(path, sizeof path, "%s" PATH_MODULE("memory"), host_dir());
    s_error = inventory_read(path, &s->report);
    if (s_error) {
        snprintf(path, sizeof path, "%s" PATH_LOGS "modules.txt", host_dir());
        if (!inventory_file(path, &s->report, &s_free)) {
            s_error = 0;
            s_largest = s_free;
        }
    }
    s_plugins = inventory_plugins(s->plugin, &s->report, s->text, TEXT);
    for (i = 0; i < s->report.count; i++) {
        int kind = inventory_kind(s->plugin, s_plugins, s->report.module[i].name);

        sums[kind] += kb(s->report.module[i].size);
        counts[kind]++;
    }
    s_own = sums[OF_OPENSPIRA];
    if (!s_own) { /* no list: the program knows itself */
        SceKernelModuleInfo info = { .size = sizeof info };

        if (sceKernelQueryModuleInfo(sceKernelGetModuleIdByAddress(memory_look), &info) >= 0)
            s_own = kb(info.text_size + info.data_size + info.bss_size);
    }
    s_own += host_small() ? NEED_START_SMALL : NEED_START;
    judge();
    host_log("memory check: model %d, %d KB free, largest %d KB, %d KB needed, %d KB for everything: %s\n", model, s_free, s_largest, s_need, s_all,
             memory_state == MEMORY_ENOUGH ? "enough" : memory_state == MEMORY_TIGHT ? "tight" : "NOT ENOUGH");
    if (s_error)
        host_log("memory check: no list of the modules (%08x)\n", (unsigned)s_error);
    else
        host_log("memory check: plugins %d, %d KB; custom firmware %d, %d KB; firmware %d, %d KB\n", counts[OF_PLUGIN], sums[OF_PLUGIN], counts[OF_CFW], sums[OF_CFW],
                 counts[OF_FIRMWARE], sums[OF_FIRMWARE]);
    for (i = 0; i < s_plugins; i++)
        host_log("memory check: plugin %s (%s): %s, %d KB\n", s->plugin[i].file, s->plugin[i].module, s->plugin[i].loaded ? "loaded" : "not loaded now", kb(s->plugin[i].size));
    host_log("memory check: %u ms\n", (unsigned)(host_time_us() - time) / 1000);
}

void memory_forget(void)
{
    if (s)
        sceKernelFreePartitionMemory(s_block);
    s = 0;
}

const char *memory_says(void)
{
    static char text[120];

    if (memory_state == MEMORY_ENOUGH)
        snprintf(text, sizeof text, "Memory check: OK, %d.%d MB more than needed", (s_free - s_all) >> 10, ((s_free - s_all) & 1023) * 10 >> 10);
    else
        snprintf(text, sizeof text, "Memory check: %d KB are missing", (memory_state == MEMORY_SHORT ? s_need : s_all) - s_free);
    return text;
}

/* ---------------------------------------------------------------- the list */

static int counted(const Plugin *p) /* KB in the memory that OpenSpira can use */
{
    int i;

    for (i = 0; i < s->report.count; i++)
        if (!strncmp(s->report.module[i].name, p->module, 27))
            return inventory_counts(&s->report, s->report.module[i].text) ? kb(p->size) : 0;
    return 0;
}

static void add(int what, int kind, int index, int size)
{
    if (s_lines < LINES)
        s->line[s_lines++] = (Line){ what, kind, index, size };
}

static int larger(const void *a, const void *b)
{
    const Line *x = a, *y = b;

    return x->kb != y->kb ? y->kb - x->kb : x->index - y->index;
}

static void add_modules(int kind)
{
    const int first = s_lines;
    int i, sum = 0, n = 0;

    add(MODULES, kind, 0, 0);
    for (i = 0; i < s->report.count; i++)
        if (inventory_kind(s->plugin, s_plugins, s->report.module[i].name) == kind) {
            add(MODULE, kind, i, kb(s->report.module[i].size));
            sum += kb(s->report.module[i].size);
            n++;
        }
    if (!n)
        add(NO_MODULES, 0, 0, 0);
    qsort(&s->line[first + 1], s_lines - first - 1, sizeof(Line), larger);
    s->line[first].index = n;
    s->line[first].kb = sum;
}

int memory_lines(void)
{
    const MemoryReport *m;
    int i, have, hints, other = 0, rest, loaded = 0;

    if (!s)
        return 0;
    m = &s->report;
    s_lines = 0;
    have = m->partition[2].size ? kb(m->partition[2].size) : s_free + s_own;
    for (i = 0; i < m->count; i++) /* in the part for programs itself */
        if (!inventory_ours(m->module[i].name) && (m->module[i].text & 0x0fffffff) - (m->partition[2].start & 0x0fffffff) < m->partition[2].size)
            other += kb(m->module[i].size);
    rest = have - s_free - s_own - other;
    rest = s_error || rest < 0 ? 0 : rest;
    for (i = 0; i < s_plugins; i++)
        loaded += s->plugin[i].loaded;

    add(RESULT, 0, 0, 0);
    add(HAVE, 0, 0, s_free + s_own);
    add(NEED, 0, 0, s_all + s_own);

    for (i = 0; i < s_plugins && !counted(&s->plugin[i]); i++) {}
    if (i < s_plugins || debug_way >= DEBUG_WLAN)
        add(REDS, 0, 0, 0);
    add(HINTS, 0, 0, 0);
    if (!host_small() && (have < 40 << 10 || (memory_state != MEMORY_ENOUGH && have < 54 << 10))) /* 24 MB without it, 52 to 55 with it */
        add(HINT_EXTRA, 0, 0, 0);
    hints = s_lines;
    for (i = 0; i < s_plugins; i++)
        if (s->plugin[i].loaded && counted(&s->plugin[i]))
            add(HINT_PLUGIN, 0, i, counted(&s->plugin[i]));
    qsort(&s->line[hints], s_lines - hints, sizeof(Line), larger);
    if (rest >= 512 && loaded)
        add(HINT_BUFFERS, 0, 0, rest);
    if (debug_way >= DEBUG_WLAN)
        add(HINT_DEBUG, 0, 0, 0);
    if (host_small() && !option_swap)
        add(HINT_SWAP, 0, 0, 0);
    if (s->line[s_lines - 1].what == HINTS)
        add(HINT_NONE, 0, 0, 0);

    if (s_error) {
        add(NO_LIST, 0, 0, 0);
    } else {
        add_modules(OF_PLUGIN);
        add_modules(OF_CFW);
        add_modules(OF_FIRMWARE);
    }
    add(HEAD_PROGRAMS, 0, 0, have);
    add(OWN, 0, 0, s_own);
    if (other)
        add(OTHERS, 0, 0, other);
    if (rest)
        add(BUFFERS, 0, 0, rest);
    add(FREE, 0, 0, s_free);
    if (!s_error && m->partition[1].size)
        add(SYSTEM_FREE, 0, 0, kb(m->partition[1].free));
    add(GO_ON, 0, 0, 0);
    return s_lines;
}

static const char *module_name(const Line *l)
{
    const char *name = s->report.module[l->index].name;
    int i = inventory_plugin(s->plugin, s_plugins, name);

    return i >= 0 ? s->plugin[i].file : name;
}

int memory_head(int i)
{
    int what = s->line[i].what;

    return what == RESULT || what == HINTS || what == HEAD_PROGRAMS || what == MODULES || what == GO_ON;
}

int memory_red(int i)
{
    const Line *l = &s->line[i];

    return l->what == REDS || l->what == HINT_PLUGIN || l->what == HINT_DEBUG || l->what == HINT_BUFFERS
        || (l->what == MODULE && l->kind == OF_PLUGIN && inventory_counts(&s->report, s->report.module[l->index].text));
}

const char *memory_left(int i)
{
    static const char *const heads[] = { "", "Plugins (SEPLUGINS)", "Custom firmware", "Firmware of the PSP" };
    static char text[64];
    const Line *l = &s->line[i];

    switch (l->what) {
    case RESULT: return memory_state == MEMORY_ENOUGH ? "Memory check: there is enough memory" : memory_state == MEMORY_TIGHT ? "Memory check: only just enough memory" : "Memory check: NOT ENOUGH memory";
    case HAVE: return "OpenSpira can have";
    case NEED: return "OpenSpira needs";
    case REDS: return "Red: takes memory from OpenSpira, can be switched off";
    case HINTS: return memory_state == MEMORY_ENOUGH ? "Suggestions, should memory ever run short" : "Suggestions: switch off for more memory";
    case HINT_EXTRA: return "XMB, Custom Firmware Settings: Use Extra Memory: Auto or MAX";
    case HINT_PLUGIN: snprintf(text, sizeof text, "%.40s", s->plugin[l->index].file); return text;
    case HINT_BUFFERS: return "Buffers of plugins: up to";
    case HINT_DEBUG: return "Launcher, page DEBUG: Debugging: Off";
    case HINT_SWAP: return "Launcher, page GRAPHICS: Use a swap file: On";
    case HINT_NONE: return "Nothing";
    case MODULES: snprintf(text, sizeof text, "%s: %d loaded", heads[l->kind], l->index); return text;
    case MODULE: return module_name(l);
    case NO_MODULES: return "None is loaded with games";
    case NO_LIST: snprintf(text, sizeof text, "The list of the modules cannot be read (%08X)", (unsigned)s_error); return text;
    case HEAD_PROGRAMS: return "Memory for programs";
    case OWN: return "OpenSpira";
    case OTHERS: return "Plugins and modules";
    case BUFFERS: return "Buffers of system and plugins";
    case FREE: return "Free";
    case SYSTEM_FREE: return "Free in the system's memory";
    case GO_ON: return "X: go on";
    }
    return "";
}

const char *memory_right(int i)
{
    static char text[24];
    const Line *l = &s->line[i];

    switch (l->what) {
    case RESULT: case REDS: case HINTS: case HINT_NONE: case HINT_EXTRA: case HINT_DEBUG: case HINT_SWAP: case NO_MODULES: case NO_LIST: case GO_ON: return "";
    }
    if (l->kb >= 10 << 10)
        snprintf(text, sizeof text, "%d.%d MB", l->kb >> 10, (l->kb & 1023) * 10 >> 10);
    else
        snprintf(text, sizeof text, "%d KB", l->kb);
    return text;
}

/* a few words behind the amount */
const char *memory_note(int i)
{
    const Line *l = &s->line[i];
    const char *what;

    switch (l->what) {
    case RESULT: return "X: go on";
    case HINT_PLUGIN: return "XMB: Plugins Manager";
    case HINT_BUFFERS: return "try one by one";
    case SYSTEM_FREE: return "not for programs";
    case MODULE:
        if (l->kind == OF_PLUGIN)
            return inventory_counts(&s->report, s->report.module[l->index].text) ? "takes from OpenSpira" : "takes nothing from it";
        what = l->kind == OF_FIRMWARE ? inventory_purpose(s->report.module[l->index].name) : 0;
        return what ? what : "";
    }
    return "";
}
