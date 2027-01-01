/* Who has the memory while a game runs: reads the list of modules with MEMORY.PRX (check/memory.c) and the plugins that the player has switched on. For the
 * launcher (memory_check.c), the first part of the program (boot/boot.c) and PSP memory check. boot.c starts without the C library: only functions
 * here that do not need it set up. Changes nothing on the PSP. */
#pragma once
#include <pspiofilemgr.h>
#include <pspkernel.h>
#include <string.h>
#include <strings.h>
#include "../check/memory.h"

enum { OF_OPENSPIRA, OF_PLUGIN, OF_CFW, OF_FIRMWARE };
#define PLUGINS 24
typedef struct {
    char file[48], module[28];  /* the file without its folder, and the name of the module in it, with which the list of the loaded ones has it */
    uint8_t list, loaded;       /* the number in s_pluginLists; it is among the loaded ones */
    uint32_t size;              /* bytes, as loaded */
} Plugin;

/* ARK, and the older custom firmwares' list for games. The system itself does not care for capitals */
static const char *const s_pluginLists[] = { "ms0:/SEPLUGINS/PLUGINS.TXT", "ef0:/SEPLUGINS/PLUGINS.TXT", "ms0:/PSP/SAVEDATA/ARK_01234/PLUGINS.TXT",
    "ef0:/PSP/SAVEDATA/ARK_01234/PLUGINS.TXT", "ms0:/SEPLUGINS/GAME.TXT", "ef0:/SEPLUGINS/GAME.TXT" };
#define PLUGIN_LISTS (int)(sizeof s_pluginLists / sizeof *s_pluginLists)

/* 0 = the list of the modules is there, else an error. path: of MEMORY.PRX; it goes out of the memory again */
static int inventory_read(const char *path, MemoryReport *m)
{
    MemoryReport *link = m;
    int status = 0, id, r;

    memset(m, 0, sizeof *m);
#ifdef INVENTORY_CHIPS
    m->wish = 1;
#endif
    id = sceKernelLoadModule(path, 0, NULL);
    if (id < 0)
        return id;
    sceKernelDcacheWritebackInvalidateRange(m, sizeof *m);
    r = sceKernelStartModule(id, sizeof link, &link, &status, NULL);
    sceKernelDcacheWritebackInvalidateRange(m, sizeof *m);
    if (r >= 0)
        sceKernelStopModule(id, 0, NULL, &status, NULL);
    sceKernelUnloadModule(id);
    return r < 0 ? r : m->done == 1 ? 0 : m->done ? m->done : -4;
}

static int inventory_ours(const char *name) { return !strncmp(name, "OpenSpira", 9); }

/* Sony's own names begin so, and no other ones known to us */
static int inventory_sony(const char *name) { return !strncasecmp(name, "sce", 3) || !strncmp(name, "vsh", 3); }

/* the name of the module in a file, as it is or packed (~PSP). 0 = it is there */
static int inventory_name(const char *path, char name[28])
{
    uint32_t h[13] = { 0 }, part[8] = { 0 };
    int fd = sceIoOpen(path, PSP_O_RDONLY, 0777), at = -1;

    name[0] = name[27] = 0;
    if (fd < 0)
        return -1;
    if (sceIoRead(fd, h, sizeof h) == sizeof h) {
        if (h[0] == 0x5053507e) {
            at = 10;
        } else if (h[0] == 0x464c457f) { /* the first segment's address is the place of the description in the file */
            sceIoLseek32(fd, h[7], PSP_SEEK_SET);
            if (sceIoRead(fd, part, sizeof part) == sizeof part)
                at = (part[3] & 0x7fffffff) + 4;
        }
    }
    if (at > 0) {
        sceIoLseek32(fd, at, PSP_SEEK_SET);
        sceIoRead(fd, name, 27);
    }
    sceIoClose(fd);
    return name[0] ? 0 : -1;
}

static int inventory_word(const char *at, const char *word)
{
    int n = strlen(word);

    return !strncasecmp(at, word, n) && (!at[n] || strchr(" \t\r,", at[n]));
}

/* The plugins that are switched on, whatever they are for: which of them are loaded now is seen from the list of the modules. Lines: "game, path, on" of
 * ARK, "path 1" of the older ones. A name without a device lies in the list's folder. text: room for a list */
static int inventory_plugins(Plugin *to, const MemoryReport *m, char *text, int size)
{
    int count = 0, l, n, i, k, fd;

    for (l = 0; l < PLUGIN_LISTS; l++) {
        char *line, *next;

#ifndef INVENTORY_CHIPS /* OpenSpira itself never looks into the internal storage of a PSP Go */
        if (s_pluginLists[l][0] == 'e')
            continue;
#endif
        fd = sceIoOpen(s_pluginLists[l], PSP_O_RDONLY, 0777);
        if (fd < 0)
            continue;
        n = sceIoRead(fd, text, size - 1);
        sceIoClose(fd);
        text[n > 0 ? n : 0] = 0;
        for (line = text; line && count < PLUGINS; line = next) {
            const char *slash;
            char path[200], *name, *on;
            Plugin *p = &to[count];

            next = strchr(line, '\n');
            if (next)
                *next++ = 0;
            line += strspn(line, " \t");
            if (*line == '#' || *line == ';')
                continue;
            line[strcspn(line, "\r")] = 0;
            if (l < 4) {
                name = strchr(line, ',');
                on = name ? strchr(name + 1, ',') : 0;
                if (!on)
                    continue;
                *name++ = *on++ = 0;
                name += strspn(name, " \t");
            } else {
                name = line;
                on = name + strcspn(name, " \t");
                if (!*on)
                    continue;
                *on++ = 0;
            }
            on += strspn(on, " \t");
            if (!inventory_word(on, "on") && !inventory_word(on, "1") && !inventory_word(on, "true") && !inventory_word(on, "enabled"))
                continue;
            name[strcspn(name, " \t")] = 0;
            k = strchr(name, ':') ? 0 : (int)(strrchr(s_pluginLists[l], '/') + 1 - s_pluginLists[l]);
            if (!*name || k + strlen(name) >= sizeof path)
                continue;
            memcpy(path, s_pluginLists[l], k);
            strcpy(path + k, name);
            if (inventory_name(path, p->module))
                continue;
            for (i = 0; i < count && strcmp(to[i].module, p->module); i++) {}
            if (i < count) /* in two lists */
                continue;
            slash = strrchr(path, '/');
            slash = slash ? slash + 1 : path;
            strncpy(p->file, slash, sizeof p->file - 1);
            p->file[sizeof p->file - 1] = 0;
            p->list = l;
            p->loaded = 0;
            p->size = 0;
            for (i = 0; i < m->count; i++) {
                if (!strncmp(m->module[i].name, p->module, 27)) {
                    p->loaded = 1;
                    p->size = m->module[i].size;
                }
            }
            count++;
        }
    }
    return count;
}

/* the plugin that this module is, or -1 */
static int inventory_plugin(const Plugin *p, int count, const char *module)
{
    int i;

    for (i = 0; i < count && strncmp(p[i].module, module, 27); i++) {}
    return i < count ? i : -1;
}

static __attribute__((unused)) int inventory_kind(const Plugin *p, int count, const char *module)
{
    return inventory_ours(module) ? OF_OPENSPIRA : inventory_plugin(p, count, module) >= 0 ? OF_PLUGIN : inventory_sony(module) ? OF_FIRMWARE : OF_CFW;
}

/* 1 = there, memory is missing to OpenSpira: in the part for programs (2), or in the one that crash/crash.c takes (11) */
static int inventory_counts(const MemoryReport *m, uint32_t address)
{
    int i;

    address &= 0x0fffffff;
    for (i = 2; i <= 11; i += 9) {
        uint32_t from = m->partition[i].start & 0x0fffffff;

        if (m->partition[i].result >= 0 && from && address >= from && address - from < m->partition[i].size)
            return 1;
    }
    return 0;
}
