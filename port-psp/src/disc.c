/* Reads of the game disc by its sector numbers. The large files that hold it are opened once and stay open: a table says which sectors of the disc lie
 * where. A read may cross files. Every reader (files, movies, sound) comes through disc_pread.
 * The game's own four file tables (CDROM.MDG, CDROM.FID, SIZETBL.BIN, MODULESIZE.BIN) are small files beside them: the game takes them into its memory
 * at its start (CdEnvInit) and never asks for them again, so they are open only for that moment. */
#include "disc.h"
#include "host.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { FILES = 24, RUNS = 200, SECTOR = 2048, SMALL = 1 << 20 }; /* SMALL: bytes; a shorter file does not stay open */

static struct { int fd; int64_t size; char name[20]; } s_file[FILES]; /* fd 0: opened for each read */
static char s_folder[256];
static struct { uint32_t first, count, at; int file; } s_run[RUNS]; /* sectors of the disc, their place in the file */
static int s_files, s_runs;
/* PSP_OPTIMIZED.BIN of ffxprep.exe (ffxprep/Optimize.cs): files of the game in a smaller form, each for the same sectors of the disc */
typedef struct { uint32_t first, count, at; } Patch; /* sectors: of the disc, and in the file; in the order of the disc */
static struct { Patch *patch; int count, fd; struct { uint32_t key; int at, size; } *group; int groups; int64_t clips; } s_better; /* clips: where the motions begin */
static int64_t s_total;
static char s_error[128];
static uint8_t s_buf[SECTOR] __attribute__((aligned(64)));

const char *disc_error(void) { return s_error; }
int64_t disc_size(void) { return s_total; }

static void better_close(void)
{
    if (s_better.fd > 0)
        host_close(s_better.fd);
    free(s_better.patch);
    free(s_better.group);
    s_better.group = 0, s_better.groups = 0;
    s_better.patch = 0, s_better.count = 0, s_better.fd = 0;
}

int disc_optimized(const char *folder, const char *serial, int on)
{
    struct { char magic[8], serial[16]; uint32_t form, count, sectors, crc; } h; /* crc: of the list, which follows */
    char path[280];
    Patch *list = 0;
    int fd, bytes = 0, form = 0;
    uint32_t i;

    better_close();
    snprintf(path, sizeof path, "%sPSP_OPTIMIZED.BIN", folder);
    fd = host_open(path, 0);
    if (fd < 0)
        return 0;
    if (host_pread(fd, 0, &h, sizeof h) == sizeof h && !memcmp(h.magic, "OPSOPT 1", 8) && !strncmp(h.serial, serial, sizeof h.serial) && h.count - 1 < 8192
        && host_size(fd) == (int64_t)h.sectors * SECTOR) {
        bytes = h.count * sizeof *list;
        list = malloc(bytes);
    }
    if (list && host_pread(fd, sizeof h, list, bytes) == bytes && disc_crc(0, list, bytes) == h.crc) {
        for (i = 0; i < h.count && list[i].at <= h.sectors && list[i].count <= h.sectors - list[i].at && (!i || list[i].first >= list[i - 1].first + list[i - 1].count); i++) {}
        form = i == h.count ? (int)h.form : 0;
    }
    host_log("PSP_OPTIMIZED.BIN: %s, %s\n", !form ? "damaged, of another disc, or made by another ffxprep.exe" : form == 1000 ? "for a PSP-1000" : "for a PSP-2000 or 3000", form && on ? "used" : "not used");
    if (form && on) {
        s_better.patch = list, s_better.count = h.count, s_better.fd = fd;
        if (list[h.count - 1].first == 0xFFFF0000) {
            struct { char magic[8]; int count; } c;

            s_better.clips = (int64_t)list[h.count - 1].at * SECTOR;
            if (host_pread(fd, s_better.clips, &c, sizeof c) == sizeof c && !memcmp(c.magic, "CLIPS 1", 8) && c.count > 0 && c.count < 4096) {
                bytes = c.count * sizeof *s_better.group;
                s_better.group = malloc(bytes);
                s_better.groups = s_better.group && host_pread(fd, s_better.clips + sizeof c, s_better.group, bytes) == bytes ? c.count : 0;
            }
        }
        return form;
    }
    free(list);
    host_close(fd);
    return form;
}

int disc_clips(unsigned key, int *at)
{
    int i;

    for (i = 0; i < s_better.groups && s_better.group[i].key != key; i++) {}
    if (i == s_better.groups)
        return 0;
    *at = s_better.group[i].at;
    return s_better.group[i].size;
}

int disc_clip_read(int at, void *buf, int size) { return host_pread(s_better.fd, s_better.clips + at, buf, size) == size ? 0 : DISC_READ; }

/* The patch with this sector, or 0; *end: sectors until that changes */
static const Patch *better_of(uint32_t sector, uint32_t *end)
{
    int lo = 0, hi = s_better.count;

    while (lo < hi) { /* the first one that ends behind it */
        const int m = (lo + hi) / 2;

        if (s_better.patch[m].first + s_better.patch[m].count <= sector)
            lo = m + 1;
        else
            hi = m;
    }
    *end = 0xFFFFFFFF;
    if (lo == s_better.count)
        return 0;
    if (s_better.patch[lo].first > sector) {
        *end = s_better.patch[lo].first - sector;
        return 0;
    }
    *end = s_better.patch[lo].first + s_better.patch[lo].count - sector;
    return &s_better.patch[lo];
}

void disc_close(void)
{
    while (s_files > 0)
        if (s_file[--s_files].fd > 0)
            host_close(s_file[s_files].fd);
    better_close();
    s_runs = 0;
    s_total = 0;
}

static int fail(int code, const char *text, const char *name)
{
    snprintf(s_error, sizeof s_error, "%s: %s", name, text);
    disc_close();
    return code;
}

static int add_file(const char *folder, const char *name)
{
    char path[280];
    int fd;

    snprintf(path, sizeof path, "%s%s", folder, name);
    fd = s_files < FILES && strlen(name) < sizeof s_file->name ? host_open(path, 0) : -1;
    if (fd < 0)
        return -1;
    s_file[s_files].fd = fd;
    s_file[s_files].size = host_size(fd);
    strcpy(s_file[s_files++].name, name);
    return 0;
}

static int read_file(int i, int64_t pos, void *buf, int size)
{
    char path[280];
    int fd = s_file[i].fd, n;

    if (fd > 0)
        return host_pread(fd, pos, buf, size);
    snprintf(path, sizeof path, "%s%s", s_folder, s_file[i].name);
    fd = host_open(path, 0);
    if (fd < 0)
        return -1;
    n = host_pread(fd, pos, buf, size);
    host_close(fd);
    host_log("disc: %s: %d bytes read, closed again\n", s_file[i].name, n);
    return n;
}

/* more sectors of the last file, behind those that it has */
static int add_run(uint32_t first, uint32_t count)
{
    if (s_runs >= RUNS || !s_files)
        return -1;
    s_run[s_runs].first = first;
    s_run[s_runs].count = count;
    s_run[s_runs].file = s_files - 1;
    s_run[s_runs].at = s_runs && s_run[s_runs - 1].file == s_files - 1 ? s_run[s_runs - 1].at + s_run[s_runs - 1].count : 0;
    s_runs++;
    return 0;
}

static uint32_t le32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

uint32_t disc_crc(uint32_t crc, const void *data, int size)
{
    const uint8_t *p = data;
    int k;

    for (crc = ~crc; size > 0; size--)
        for (crc ^= *p++, k = 0; k < 8; k++)
            crc = crc >> 1 ^ (0xEDB88320 & -(crc & 1));
    return ~crc;
}

/* four sectors of a file, the first, the last and two between them, as ffxprep.exe chose them */
static int file_is(int i, uint32_t want)
{
    uint32_t crc = 0;
    int k;

    for (k = 0; k < 4; k++) {
        int64_t pos = ((s_file[i].size + SECTOR - 1) / SECTOR - 1) * k / 3 * SECTOR;
        int n = s_file[i].size - pos < SECTOR ? (int)(s_file[i].size - pos) : SECTOR;

        memset(s_buf, 0, SECTOR); /* a file may end within its last sector */
        if (host_pread(s_file[i].fd, pos, s_buf, n) != n)
            return 0;
        crc = disc_crc(crc, s_buf, SECTOR);
    }
    return crc == want;
}

/* INDEX.TXT of ffxprep.exe: "OPENSPIRA-DATA 1", "disc <name>", "sectors <those of the disc>", for each file "file <name> <bytes> <crc-32 of four
 * sectors> <sha-256>" and for each run of sectors in it "at <first> <count>", in the end "end <crc-32 of the text before>". The SHA-256 sums are for
 * the PC. Here, before the game starts, the length of every file is checked and four sectors of it (file_is): that finds exchanged files and copies
 * that broke off, without reading 4 GB. */
static int open_data(const char *folder, char *text, const char *index)
{
    char *line, *end = strstr(text, "\nend ");
    int64_t covered = 0;

    if (strncmp(text, "OPENSPIRA-DATA 1\n", 17))
        return fail(DISC_BAD_INDEX, "unknown format", index);
    if (!end || strtoul(end + 5, NULL, 16) != disc_crc(0, text, end + 1 - text))
        return fail(DISC_BAD_INDEX, "damaged, copy it again", index);
    *end = 0;
    for (line = strtok(text, "\n"); line; line = strtok(NULL, "\n")) {
        if (!strncmp(line, "sectors ", 8)) {
            s_total = strtoll(line + 8, NULL, 10) * SECTOR;
        } else if (!strncmp(line, "file ", 5)) {
            char name[20], *rest;
            int n = strcspn(line + 5, " ");
            int64_t size;

            if (n >= (int)sizeof name || s_files >= FILES || (s_files && covered < s_file[s_files - 1].size))
                break;
            memcpy(name, line + 5, n);
            name[n] = 0;
            size = strtoll(line + 5 + n, &rest, 10);
            if (add_file(folder, name))
                return fail(DISC_PART_MISSING, "missing, copy it, too", name);
            if (s_file[s_files - 1].size != size)
                return fail(DISC_PART_SIZE, "has the wrong size, copy it again", name);
            if (!file_is(s_files - 1, strtoul(rest, NULL, 16)))
                return fail(DISC_PART_CONTENT, "wrong content (exchanged or damaged), copy it again", name);
            if (size < SMALL && strlen(folder) < sizeof s_folder) {
                strcpy(s_folder, folder);
                host_close(s_file[s_files - 1].fd);
                s_file[s_files - 1].fd = 0;
            }
            covered = 0;
        } else if (!strncmp(line, "at ", 3)) {
            char *rest;
            uint32_t first = strtoul(line + 3, &rest, 10), count = strtoul(rest, NULL, 10);

            if (add_run(first, count))
                break;
            covered += (int64_t)count * SECTOR;
        }
    }
    if (line || !s_files || s_total <= 0)
        return fail(DISC_BAD_INDEX, "damaged or made by a newer ffxprep.exe", index);
    return DISC_OK;
}

int disc_open(const char *folder)
{
    static const char index[] = "INDEX.TXT";
    char path[280], *text;
    uint32_t start = host_time_us();
    int fd, n, r;

    disc_close();
    snprintf(path, sizeof path, "%s%s", folder, index);
    fd = host_open(path, 0);
    if (fd < 0)
        return fail(DISC_NOT_FOUND, "not found. Copy the folder gamedata that ffxprep.exe made of your disc image", index);
    n = (int)host_size(fd);
    text = n > 0 && n < 65536 ? malloc(n + 1) : NULL;
    r = text && host_pread(fd, 0, text, n) == n;
    host_close(fd);
    if (r) {
        text[n] = 0;
        r = open_data(folder, text, index);
    } else {
        r = fail(DISC_BAD_INDEX, "damaged, copy it again", index);
    }
    free(text);
    if (!r)
        host_log("disc: %d files, %d runs of sectors, checked in %u ms\n", s_files, s_runs, (unsigned)(host_time_us() - start) / 1000);
    return r;
}

int disc_pread(int64_t pos, void *buf, int size)
{
    int done = 0, i;

    if (pos < 0 || size < 0)
        return DISC_READ;
    if (size > s_total - pos)
        size = pos < s_total ? (int)(s_total - pos) : 0;
    while (done < size) {
        uint32_t sector = (pos + done) / SECTOR;
        int64_t in, left;
        uint32_t same;
        const Patch *better = better_of(sector, &same);
        int n, there;

        left = (int64_t)same * SECTOR - (pos + done) % SECTOR; /* up to where one place has it */
        if (better) {
            n = left < size - done ? (int)left : size - done;
            if (host_pread(s_better.fd, (int64_t)(better->at + sector - better->first) * SECTOR + (pos + done) % SECTOR, (char *)buf + done, n) != n)
                return DISC_READ;
            done += n;
            continue;
        }

        for (i = 0; i < s_runs && sector - s_run[i].first >= s_run[i].count; i++) {}
        if (i == s_runs)
            return DISC_ABSENT;
        in = pos + done - (int64_t)s_run[i].first * SECTOR;
        if (left > (int64_t)s_run[i].count * SECTOR - in)
            left = (int64_t)s_run[i].count * SECTOR - in;
        n = left < size - done ? (int)left : size - done;
        in += (int64_t)s_run[i].at * SECTOR;
        left = s_file[s_run[i].file].size - in; /* a file may end within its last sector: zeros follow, as on the disc */
        there = left < 0 ? 0 : left < n ? (int)left : n;
        if (there && read_file(s_run[i].file, in, (char *)buf + done, there) != there)
            return DISC_READ;
        memset((char *)buf + done + there, 0, n - there);
        done += n;
    }
    return done;
}

int disc_read(uint32_t sector, int count, void *buf)
{
    int n = disc_pread((int64_t)sector * SECTOR, buf, count * SECTOR);

    return n == count * SECTOR ? 0 : n == DISC_ABSENT ? DISC_ABSENT : DISC_READ;
}

/* The size of a folder need not be a multiple of the sector: 864 bytes on the game's disc. */
int disc_find(const char *path, uint32_t *sector, uint32_t *size)
{
    uint32_t dir;
    int left, i;

    if (s_runs && s_run[0].first > 16) { /* files of an older ffxprep.exe: no folders */
        for (path += strspn(path, "\\/"), left = strcspn(path, ";"), i = 0; i < s_runs; i++)
            if (!s_run[i].at && !strncasecmp(s_file[s_run[i].file].name, path, left) && !s_file[s_run[i].file].name[left]) {
                *sector = s_run[i].first;
                *size = s_file[s_run[i].file].size;
                return 0;
            }
        return DISC_NOT_FOUND;
    }
    if (disc_read(16, 1, s_buf) || memcmp(s_buf + 1, "CD001", 5))
        return DISC_READ;
    dir = le32(s_buf + 156 + 2);
    left = le32(s_buf + 156 + 10);
    for (;;) {
        const char *end;
        int len, found = 0, folder = 0;

        while (*path == '\\' || *path == '/')
            path++;
        for (end = path; *end && *end != '\\' && *end != '/'; end++) {}
        len = end - path;
        for (; left > 0 && !found; left -= SECTOR, dir++) {
            const uint8_t *r = s_buf, *stop = s_buf + SECTOR;

            if (disc_read(dir, 1, s_buf))
                return DISC_READ;
            for (; r + 34 <= stop && r[0] >= 34 && r + r[0] <= stop; r += r[0]) {
                int n = r[32];

                if (33 + n <= r[0] && n >= len && !strncasecmp((const char *)r + 33, path, len) && (n == len || r[33 + len] == ';')) {
                    *sector = le32(r + 2);
                    *size = le32(r + 10);
                    folder = r[25] & 2;
                    found = 1;
                    break;
                }
            }
        }
        if (!found || (*end && !folder))
            return DISC_NOT_FOUND;
        if (!*end)
            return 0;
        path = end;
        dir = *sector;
        left = *size;
    }
}
