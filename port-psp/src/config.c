/* The settings file, and files that are replaced as a whole. */
#include "config.h"
#include "host.h"
#include "paths.h"
#include <stdio.h>
#include <string.h>

#define PATH_SIZE 320

static int exists(const char *path)
{
    int fd = host_open(path, 0);

    if (fd < 0)
        return 0;
    host_close(fd);
    return 1;
}

/* <path>~new is complete and closed. X -> X~old, X~new -> X, X~old is deleted. */
int file_commit(const char *path)
{
    char new[PATH_SIZE], old[PATH_SIZE];

    snprintf(new, sizeof new, "%s~new", path);
    snprintf(old, sizeof old, "%s~old", path);
    host_sync();
    if (exists(path)) {
        host_remove(old);
        if (host_rename(path, old) < 0)
            return -1;
    }
    if (host_rename(new, path) < 0) {
        host_rename(old, path);
        return -1;
    }
    host_sync();
    host_remove(old);
    return 0;
}

int file_recover(const char *path)
{
    char new[PATH_SIZE], old[PATH_SIZE];
    int have = exists(path);

    snprintf(new, sizeof new, "%s~new", path);
    snprintf(old, sizeof old, "%s~old", path);
    if (!have && exists(old)) /* the cut came between the two renames: the new file is complete */
        have = host_rename(exists(new) ? new : old, path) >= 0;
    if (have)
        host_remove(old);
    host_remove(new); /* without X~old nothing says that it is complete */
    return have;
}

static char s_text[4096], s_value[128];
static int s_size;

static const char *s_name = NAME_SETTINGS; /* the older file, if its values could not be taken over */

void config_path(char *path, int size) { snprintf(path, size, "%s%s%s", host_dir(), path_dir(DIR_CONFIG), s_name); }

/* is there a line "key=value" in the file? One that is empty or full of zeros, as a cut can leave it, is none. */
static int good(const char *path)
{
    int fd = host_open(path, 0), n, i, key = 0;

    if (fd < 0)
        return 0;
    n = host_pread(fd, 0, s_text, sizeof s_text - 1);
    host_close(fd);
    for (i = 0; i < n; i++) {
        if (s_text[i] == '=' && key > 0)
            return 1;
        key = s_text[i] == '\n' ? 0 : s_text[i] == '#' || !s_text[i] ? -999999 : key + 1;
    }
    return 0;
}

/* The settings of a version before December 2026: the same bytes under the new name, read again before the name counts. The old file stays, for a way back. */
static int take_over(const char *path, const char *old)
{
    enum { HALF = sizeof s_text / 2 };
    char new[PATH_SIZE + 4];
    int from, to, n = 0, at, ok;

    snprintf(new, sizeof new, "%s~new", path);
    host_remove(new);
    from = host_open(old, 0);
    to = host_open(new, 1);
    ok = from > 0 && to > 0;
    for (at = 0; ok && (n = host_pread(from, at, s_text, HALF)) > 0; at += n)
        ok = host_pwrite(to, at, s_text, n) == n;
    ok &= n == 0;
    if (to > 0)
        host_close(to);
    to = ok ? host_open(new, 0) : 0;
    ok = to > 0 && host_size(to) == at && host_size(from) == at;
    for (at = 0; ok && (n = host_pread(from, at, s_text, HALF)) > 0; at += n)
        ok = host_pread(to, at, s_text + HALF, n) == n && !memcmp(s_text, s_text + HALF, n);
    if (from > 0)
        host_close(from);
    if (to > 0)
        host_close(to);
    ok = ok && n == 0 && !file_commit(path);
    if (!ok)
        host_remove(new);
    host_log("settings: %s from " NAME_SETTINGS_OLD "\n", ok ? "taken over" : "not taken over, only read");
    return ok;
}

/* the file of an unfinished change is put right first, in each of the two by itself */
static void choose(void)
{
    char path[PATH_SIZE], old[PATH_SIZE];

    s_name = NAME_SETTINGS;
    config_path(path, sizeof path);
    file_recover(path);
    if (good(path))
        return;
    snprintf(old, sizeof old, "%s%s" NAME_SETTINGS_OLD, host_dir(), path_dir(DIR_CONFIG));
    file_recover(old);
    if (good(old) && !take_over(path, old))
        s_name = NAME_SETTINGS_OLD;
}

void config_load(void)
{
    char path[PATH_SIZE];
    int fd;

    choose();
    config_path(path, sizeof path);
    s_size = 0;
    s_text[0] = 0;
    fd = host_open(path, 0);
    if (fd < 0)
        return;
    s_size = host_pread(fd, 0, s_text, sizeof s_text - 1);
    if (host_size(fd) > s_size)
        host_log("settings: only the first %d bytes are used\n", s_size);
    host_close(fd);
    if (s_size < 0)
        s_size = 0;
    s_text[s_size] = 0;
}

/* the line of a key: its start, the value and the end without the line break; NULL = no such key */
static char *find(const char *key, char **value, char **end)
{
    size_t n = strlen(key);
    char *line, *next;

    for (line = s_text; *line; line = next) {
        next = line + strcspn(line, "\n");
        *end = next;
        if (*next)
            next++;
        if (!strncmp(line, key, n) && line[n] == '=') {
            *value = line + n + 1;
            if (*end > *value && (*end)[-1] == '\r')
                --*end;
            return line;
        }
    }
    return NULL;
}

const char *config_get(const char *key, const char *otherwise)
{
    char *value, *end;

    if (!find(key, &value, &end) || end == value || end - value >= (int)sizeof s_value)
        return otherwise;
    memcpy(s_value, value, end - value);
    s_value[end - value] = 0;
    return s_value;
}

int config_set(const char *key, const char *value)
{
    char *at, *end;
    int n = strlen(value), room = sizeof s_text - 1 - s_size;

    if (!find(key, &at, &end)) {
        char line[160];
        int m = snprintf(line, sizeof line, "%s%s=\n", s_size && s_text[s_size - 1] != '\n' ? "\n" : "", key);

        if (m >= (int)sizeof line || m > room)
            return -1;
        memcpy(s_text + s_size, line, m + 1);
        s_size += m;
        room -= m;
        find(key, &at, &end);
    }
    if (n - (end - at) > room)
        return -1;
    memmove(at + n, end, s_text + s_size + 1 - end);
    memcpy(at, value, n);
    s_size += n - (end - at);
    return 0;
}

int config_save(void)
{
    char path[PATH_SIZE], new[PATH_SIZE + 4];
    const char *was = s_name;
    int fd, ok = 0;

    s_name = NAME_SETTINGS;
    config_path(path, sizeof path);
    snprintf(new, sizeof new, "%s~new", path);
    host_remove(new);
    fd = host_open(new, 1);
    if (fd >= 0) {
        ok = host_pwrite(fd, 0, s_text, s_size) == s_size;
        host_close(fd);
    }
    if (ok && !file_commit(path))
        return 0;
    s_name = was;
    return -1;
}
