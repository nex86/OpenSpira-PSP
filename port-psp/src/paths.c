/* The names of the folders in the program's folder. */
#include "paths.h"
#include "host.h"
#include <stdio.h>
#include <string.h>
#include <strings.h>

static char s_dir[DIRS][16] = DIR_NAMES;

const char *path_dir(int which) { return s_dir[which]; }

static int empty(const char *name)
{
    char path[300];
    HostEntry e;
    int d, any;

    snprintf(path, sizeof path, "%s%s", host_dir(), name);
    d = host_dir_open(path);
    if (d < 0)
        return 1;
    any = host_dir_next(d, &e);
    host_dir_close(d);
    return !any;
}

static void make(const char *name)
{
    char path[300];

    snprintf(path, sizeof path, "%s%.*s", host_dir(), (int)strcspn(name, "/"), name);
    host_mkdir(path); /* on a stick that cannot be written the game still starts */
}

void paths_init(void)
{
    char other[DIRS][16] = { "" };
    int i, d = host_dir_open(host_dir()), new = 0, logs = 0;
    HostEntry e;

    while (d >= 0 && host_dir_next(d, &e)) {
        if (!e.folder)
            continue;
        logs |= !strcasecmp(e.name, "logs");
        for (i = 0; i < DIRS; i++) {
            int n = strlen(s_dir[i]) - 1;

            if ((int)strlen(e.name) != n || strncasecmp(e.name, s_dir[i], n))
                continue;
            if (!strncmp(e.name, s_dir[i], n))
                new |= 1 << i;
            else
                snprintf(other[i], sizeof other[i], "%.14s/", e.name);
        }
    }
    if (d >= 0)
        host_dir_close(d);
    /* Both are there only where capitals make a difference. The new one counts, unless only the other one has something in it; nothing moves between them. */
    for (i = 0; i < DIRS; i++) {
        if (!other[i][0] || (new >> i & 1 && empty(other[i])))
            continue;
        if (new >> i & 1 && !empty(s_dir[i]))
            host_log("files: %s and %s are both there with something in them: %s is used, both stay as they are\n", s_dir[i], other[i], s_dir[i]);
        else
            strcpy(s_dir[i], other[i]);
    }
    if (!other[DIR_CONFIG][0] && !(new >> DIR_CONFIG & 1))
        make(s_dir[DIR_CONFIG]);
    if (!logs)
        make(PATH_LOGS);
}
