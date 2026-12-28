/* PSP.BIN, one file for everything that is made for the PSP: with one file for each picture the PSP's limit of ten open files would come near. */
#include "psp_bin.h"
#include "host.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { uint32_t kind, key, at, size; } Entry;
typedef struct { char magic[8]; uint32_t count, size; } Head;

int psp_bin_on = 1;

static Entry *s_entry;
static int s_count;
static char s_path[300];

int psp_bin_open(const char *folder)
{
    Head h;
    int fd, i, bytes = 0;
    int64_t size;

    free(s_entry);
    s_entry = 0;
    s_count = 0;
    snprintf(s_path, sizeof s_path, "%sPSP.BIN", folder);
    fd = host_open(s_path, 0);
    if (fd < 0)
        return 0;
    size = host_size(fd);
    if (host_pread(fd, 0, &h, sizeof h) == sizeof h && !memcmp(h.magic, "OPSBIN 1", 8) && h.size == size && h.count < 4096) {
        bytes = h.count * sizeof(Entry);
        s_entry = malloc(bytes + 1);
    }
    if (s_entry && host_pread(fd, sizeof h, s_entry, bytes) == bytes) {
        for (i = 0; i < (int)h.count && s_entry[i].at <= h.size && s_entry[i].size <= h.size - s_entry[i].at; i++) {}
        s_count = i == (int)h.count ? i : 0;
    }
    host_close(fd);
    host_log("PSP.BIN: %d entries%s\n", s_count, s_count ? "" : ": damaged, or made by another version of ffxprep.exe");
    return s_count;
}

int psp_bin_count(void) { return s_count; }

int psp_bin_read(uint32_t kind, uint32_t key, void *to, int room)
{
    int fd, i, n = 0;

    for (i = 0; i < s_count && (s_entry[i].kind != kind || s_entry[i].key != key); i++) {}
    if (!psp_bin_on || i == s_count || s_entry[i].size > (uint32_t)room)
        return 0;
    fd = host_open(s_path, 0);
    if (fd < 0)
        return 0;
    n = host_pread(fd, s_entry[i].at, to, s_entry[i].size);
    host_close(fd);
    return n == (int)s_entry[i].size ? n : 0;
}
