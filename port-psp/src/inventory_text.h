/* Beside inventory.h, for the two programs that show the list: the launcher (memory_check.c) and "PSP memory check" (check/check.c). */
#pragma once
#include "inventory.h"
#include <stdio.h>

/* For tests in the emulator, which has no such modules: the lines of a PSP's list (summarize.txt of PSP memory check) in a file. "free <KB>" in it: as if so
 * much were left. 0 = it is there */
static int inventory_file(const char *path, MemoryReport *m, int *free)
{
    char line[200];
    FILE *f;

    f = fopen(path, "r");
    if (!f)
        return -1;
    while (fgets(line, sizeof line, f)) {
        unsigned at, size, left, largest, attribute;
        char name[28];
        int i;

        if (sscanf(line, " part %d %x %u KB, free %u KB, largest %u", &i, &at, &size, &left, &largest) == 5 && i > 0 && i < MEMORY_PARTITIONS) {
            m->partition[i].start = at, m->partition[i].size = size << 10, m->partition[i].free = left << 10, m->partition[i].largest = largest << 10;
        } else if (sscanf(line, " free %d", &i) == 1) {
            *free = i;
        } else if (sscanf(line, " module %27s %x %u bytes, attribute %x", name, &at, &size, &attribute) == 4 && m->count < MEMORY_MODULES) {
            strcpy(m->module[m->count].name, name);
            m->module[m->count].text = at, m->module[m->count].size = size, m->module[m->count++].attribute = attribute;
        }
    }
    fclose(f);
    return m->count ? 0 : -1;
}

/* what the firmware has its modules for, by a part of their names: the first that fits */
static const char *inventory_purpose(const char *name)
{
    static const char *const words[][2] = { { "Memory", "memory" }, { "Mesg", "system" }, { "Wlan", "WLAN" }, { "Umd", "UMD drive" }, { "Isofs", "UMD drive" }, { "Usb", "USB" }, { "USB", "USB" }, { "Audio", "sound" },
        { "Videocodec", "movies" }, { "Mpeg", "movies" }, { "Me", "Media Engine" }, { "GE_", "graphics" }, { "Display", "display" }, { "LCD", "display" }, { "Lcd", "display" },
        { "DVE", "TV output" }, { "HDMI", "TV output" }, { "Impose", "volume and brightness" }, { "Controller", "buttons" }, { "Power", "power and battery" }, { "Battery", "power and battery" },
        { "MSstor", "memory stick" }, { "MScm", "memory stick" }, { "FAT", "memory stick files" }, { "Msfat", "memory stick files" }, { "flash", "internal memory" },
        { "Flash", "internal memory" }, { "NAND", "internal memory" }, { "Registry", "settings of the PSP" }, { "RTC", "clock" }, { "Rtc", "clock" },
        { "HP_Remote", "remote control" }, { "Sircs", "infrared" }, { "Irda", "infrared" }, { "Utility", "system's dialogs" }, { "Thread", "threads" }, 
        { "Load", "loading of programs" }, { "IOFile", "files" }, { "KernelLibrary", "all programs" } };
    unsigned i;

    for (i = 0; i < sizeof words / sizeof *words; i++)
        if (strstr(name + 3, words[i][0]))
            return words[i][1];
    return 0;
}
