/* Runs the port's memory card library (src/mc.c, src/config.c) on Linux for test_mc.py; not part of the EBOOT.
 *   mc_host <program folder, with / at the end> <cut> <kind> <command>...
 * <cut> = 0: normal; n: the power fails at the n-th change of a file. <kind>: 0 before it, 1 after half of it, 2 after it, 3 and
 * more: as 2, but the writes since the last sync are lost (3 all, 4... a random part); -1: the n-th change and all after it fail as
 * on a full memory stick, the program goes on. The exit code is 42 after a cut. */
#define _GNU_SOURCE
#include "host.h"
#include "config.h"
#include "mc.h"
#include "paths.h"
#include "picture.h"
#include "savedata.h"
#include "dialog.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <semaphore.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

int sceMcInit(void);
int sceMcSync(int mode, int *command, int *result);
int sceMcGetInfo(int port, int slot, uint32_t *type, uint32_t *free, uint32_t *format);
int sceMcOpen(int port, int slot, const char *name, int mode);
int sceMcMkdir(int port, int slot, const char *name);
int sceMcDelete(int port, int slot, const char *name);
int sceMcGetEntSpace(int port, int slot, const char *path);
int sceMcChdir(int port, int slot, const char *name, char *current);
int sceMcGetDir(int port, int slot, const char *name, int next, int max, void *table);
int sceMcSetFileInfo(int port, int slot, const char *name, const void *info, uint32_t fields);
int sceMcRename(int port, int slot, const char *from, const char *to);
int sceMcFormat(int port, int slot);
int sceMcClose(int fd);
int sceMcFlush(int fd);
int sceMcRead(int fd, void *data, int size);
int sceMcWrite(int fd, void *data, int size);
int sceMcSeek(int fd, int offset, int origin);

int ee_region = 0x92;
static const char *s_dir;
static int s_cut, s_kind, s_changes;

/* ---------------------------------------------------------------- the host layer, with failures */

typedef struct { char *path; int64_t pos, before; int size, had; uint8_t *old; } Undo;
static Undo s_undo[4096];
static int s_undos;
static char *s_path[1024];

static void power_cut(void)
{
    int i, k;

    srand(s_cut * 100 + s_kind);
    if (s_kind >= 3)
        for (i = s_undos - 1; i >= 0; i--) {
            Undo *u = &s_undo[i];
            int fd, keep = s_kind > 3 && rand() % 2;

            for (k = i + 1; !keep && k < s_undos; k++) /* a later write that stays */
                keep = s_undo[k].size && !strcmp(s_undo[k].path, u->path) && s_undo[k].pos < u->pos + u->size && u->pos < s_undo[k].pos + s_undo[k].size;
            if (keep)
                continue;
            fd = open(u->path, O_WRONLY);
            if (fd >= 0) {
                if (pwrite(fd, u->old, u->had, u->pos) != u->had)
                    abort();
                if (u->before < u->pos + u->size && lseek(fd, 0, SEEK_END) <= u->pos + u->size && ftruncate(fd, u->before > u->pos ? u->before : u->pos))
                    abort();
                close(fd);
            }
            u->size = 0;
        }
    _exit(42);
}

/* 1 = this change fails without a cut */
static int change(void)
{
    s_changes++;
    if (s_kind < 0)
        return s_cut && s_changes >= s_cut;
    if (s_changes == s_cut && s_kind == 0)
        power_cut();
    return 0;
}
static void changed(void)
{
    if (s_changes == s_cut && s_kind > 0)
        power_cut();
}

void host_log(const char *format, ...)
{
    va_list ap;

    va_start(ap, format);
    fprintf(stderr, "log: ");
    vfprintf(stderr, format, ap);
    va_end(ap);
}
void host_fatal(const char *format, ...) { fprintf(stderr, "fatal: %s\n", format); exit(3); }

static sem_t s_sema[8];
static int s_semas;
int host_sema_create(int initial, int max) { (void)max; sem_init(&s_sema[s_semas], 0, initial); return s_semas++; }
int host_sema_signal(int id) { return sem_post(&s_sema[id]); }
int host_sema_wait(int id) { while (sem_wait(&s_sema[id]) && errno == EINTR) {} return 0; }
static void (*s_entry)(void *);
static void *thread(void *arg) { s_entry(arg); return NULL; }
int host_thread_create(void (*entry)(void *), int priority, int stack, const char *name) { (void)priority, (void)stack, (void)name; s_entry = entry; return 1; }
int host_thread_start(int id, void *arg) { pthread_t t; (void)id; return pthread_create(&t, NULL, thread, arg); }
void host_delay(int us) { usleep(us < 50 ? us : 50); }
uint32_t host_time_us(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint32_t)(t.tv_sec * 1000000 + t.tv_nsec / 1000); }
void host_clock(HostTime *t) { *t = (HostTime){ 2026, 12, 25, 3, 4, 5 }; }

const char *host_dir(void) { return s_dir; }

/* the game's part (port_dialogs.c, picture.c): the text only shows that the whole save has come, the picture that it is a new one */
void port_save_text(const void *file, int number, char *title, char *detail)
{
    const uint32_t *w = file;

    sprintf(title, "[%02d] %u", number, (unsigned)w[0]);
    sprintf(detail, "%08x\n%08x", (unsigned)w[1], (unsigned)w[0x64F8 / 4 - 1]);
}

void port_autosave_later(void) {}

static const char *s_picture; /* the command "picture" */
const void *picture_icon(int *size) { return *size = s_picture ? (int)strlen(s_picture) : 0, s_picture; }

int host_open(const char *path, int write)
{
    int fd, new = write && access(path, F_OK);

    if (new && change())
        return -1;
    fd = open(path, write ? O_RDWR | O_CREAT : O_RDONLY, 0644);
    if (new)
        changed();
    if (fd >= 0)
        s_path[fd] = strdup(path);
    return fd;
}
void host_close(int fd) { close(fd); }
int64_t host_size(int fd) { return lseek(fd, 0, SEEK_END); }
int host_pread(int fd, int64_t pos, void *buf, int size) { return pread(fd, buf, size, pos); }

int host_pwrite(int fd, int64_t pos, const void *buf, int size)
{
    Undo *u = &s_undo[s_undos++];

    if (s_undos == 4096)
        s_undos = 0; /* only the creation of an image writes so much */
    if (change())
        return pwrite(fd, buf, size / 2, pos);
    if (s_cut && s_kind >= 3) {
        u->path = s_path[fd];
        u->pos = pos;
        u->size = size;
        u->old = malloc(size);
        u->had = pread(fd, u->old, size, pos);
        u->before = lseek(fd, 0, SEEK_END);
    }
    if (s_changes == s_cut && s_kind == 1)
        size /= 2;
    size = pwrite(fd, buf, size, pos);
    changed();
    return size;
}

int host_rename(const char *from, const char *to)
{
    int r;

    if (change() || !access(to, F_OK)) /* as the PSP: never over another file */
        return -1;
    r = rename(from, to);
    changed();
    return r;
}
int host_remove(const char *path)
{
    int r;

    if (access(path, F_OK))
        return -1;
    change(); /* deleting works on a full stick */
    r = remove(path);
    changed();
    return r;
}
int host_mkdir(const char *path)
{
    int r;

    if (!access(path, F_OK) || change())
        return -1;
    r = mkdir(path, 0755);
    changed();
    return r;
}
void host_sync(void) { s_undos = 0; }
int host_free_kb(void) { return 1000000; }

static DIR *s_open[4];
int host_dir_open(const char *path)
{
    int i;

    for (i = 1; i < 4 && s_open[i]; i++) {}
    s_open[i] = opendir(path);
    s_path[i] = strdup(path);
    return s_open[i] ? i : -1;
}
void host_dir_close(int d) { closedir(s_open[d]); s_open[d] = NULL; }
int host_dir_next(int d, HostEntry *entry)
{
    struct dirent *e;
    struct stat st;
    char path[600];

    do {
        e = readdir(s_open[d]);
        if (!e)
            return 0;
    } while (e->d_name[0] == '.' || strlen(e->d_name) >= sizeof entry->name);
    strcpy(entry->name, e->d_name);
    snprintf(path, sizeof path, "%s/%s", s_path[d], e->d_name);
    stat(path, &st);
    entry->size = st.st_size;
    entry->folder = S_ISDIR(st.st_mode);
    return 1;
}

int64_t host_changed(const char *path)
{
    struct stat st;

    return stat(path, &st) ? -1 : st.st_mtim.tv_sec * 1000000000LL + st.st_mtim.tv_nsec;
}

/* ---------------------------------------------------------------- the PSP's dialogs, for savedata.c */

/* DATA.BIN is the save behind its CRC, PARAM.SFO has the CRC too: only both together are good, as with the real ones */
static struct { char name[20]; int chosen, seed, result, asked; } s_dialog;
static uint8_t *make(int seed, int size);

void port_save_pack(void *file)
{
    uint8_t *save = make(s_dialog.seed, 0x64F8);

    *(uint32_t *)save = s_dialog.seed;
    save[4] = 0;
    memcpy(file, save, 0x64F8);
    free(save);
}

static uint32_t check_sum(const uint8_t *data, int size)
{
    uint32_t x = 1;

    while (size--)
        x = x * 16777619 ^ *data++;
    return x;
}

static const char *in_folder(const char *file)
{
    static char path[400];

    snprintf(path, sizeof path, "./PSP/SAVEDATA/OPSP00001%s/%s", s_dialog.name, file);
    return path;
}

static int replace(const char *file, const void *data, int size) /* 0 = written */
{
    int fd = host_open(in_folder(file), 1), good;

    if (fd < 0)
        return -1;
    good = !ftruncate(fd, 0) && host_pwrite(fd, 0, data, size / 2) == size / 2 && host_pwrite(fd, size / 2, (const char *)data + size / 2, size - size / 2) == size - size / 2;
    host_close(fd);
    return good ? 0 : -1;
}

int dialog_save(DialogSave *d)
{
    static uint8_t file[4 + 0x64F8];
    uint32_t head[8] = { 0x46535000 };
    char end[8];
    int i = 0, fd;

    snprintf(end, sizeof end, "%03d", s_dialog.chosen + 1);
    if (d->kind == DIALOG_LOAD || d->kind == DIALOG_SAVE)
        while (d->names[i][0] && strcmp(d->names[i] + strlen(d->names[i]) - 3, end))
            i++;
    if (!d->names[i][0])
        i = 0;
    strcpy(s_dialog.name, d->names[i]);
    s_dialog.asked = 0;
    if (d->kind == DIALOG_LOAD || d->kind == DIALOG_READ) {
        fd = host_open(in_folder("PARAM.SFO"), 0);
        s_dialog.result = fd >= 0 && host_pread(fd, 0, head, sizeof head) == sizeof head ? 1 : -2;
        if (fd >= 0)
            host_close(fd);
        fd = host_open(in_folder(DIALOG_FILE), 0);
        if (fd < 0 || host_pread(fd, 0, file, sizeof file) != sizeof file || memcmp(file, &head[1], 4) || check_sum(file + 4, d->size) != head[1])
            s_dialog.result = -2;
        else
            memcpy(d->data, file + 4, d->size);
        if (fd >= 0)
            host_close(fd);
        fprintf(stderr, "dialog: %s %s: %d\n", d->kind == DIALOG_READ ? "read" : "load", s_dialog.name, s_dialog.result);
        return 1;
    }
    head[1] = check_sum(d->data, d->size);
    memcpy(file, &head[1], 4);
    memcpy(file + 4, d->data, d->size);
    host_mkdir(in_folder(""));
    i = replace(DIALOG_FILE, file, sizeof file) || (d->kind == DIALOG_SAVE && replace("ICON0.PNG", "picture", 7)) || replace("PARAM.SFO", head, sizeof head);
    s_dialog.result = i ? -2 : 1;
    fprintf(stderr, "dialog: %s %s: %d\n", d->kind == DIALOG_SAVE ? "save" : "make", s_dialog.name, s_dialog.result);
    return 1;
}

int dialog_save_done(char *name)
{
    if (!s_dialog.asked++)
        return 0;
    memcpy(name, s_dialog.name, 20);
    return s_dialog.result;
}

/* ---------------------------------------------------------------- the commands */

typedef struct { uint8_t created[8], modified[8]; uint32_t size; uint16_t mode, unused; uint32_t attributes, application; char name[32]; } Dir;

static int wait_result(int started)
{
    int result = -999, command = 0;

    if (started)
        return started;
    while (!sceMcSync(1, &command, &result))
        usleep(20);
    return result;
}
#define MC(call) wait_result(sceMc##call)

/* synthetic contents */
static uint8_t *make(int seed, int size)
{
    uint8_t *p = malloc(size + 1);
    uint32_t x = seed * 2654435761u + 12345;
    int i;

    for (i = 0; i < size; i++) {
        x ^= x << 13, x ^= x >> 17, x ^= x << 5;
        p[i] = x >> 11;
    }
    return p;
}

enum { SAVE = 0x64F8, ICON = 33688, ICON_SYS = 0x3C4 };

static int write_file(int port, const char *path, uint8_t *data, int size)
{
    int fd = MC(Open(port, 0, path, 0x202)), r;

    if (fd < 0)
        return fd;
    r = MC(Write(fd, data, size));
    return r < 0 ? r : MC(Close(fd));
}

/* what the game's save screen does from the answer "yes" to the message "saved" */
static int game_save(int port, int slot, int seed)
{
    char name[64], path[200];
    uint8_t *icon = make(1, ICON), *sys = make(seed + 5000, ICON_SYS), *save = make(seed, SAVE);
    uint32_t free;
    Dir dir;
    int r;

    memcpy(sys, "PS2D\0\0\x20\0", 8);
    memset(sys + 0xC0, 0, 0x44);
    strcpy((char *)sys + 0xE0, "\x82\x79\x82\x81\x82\x8e\x81\x44"); /* wide "Zan." */
    *(uint32_t *)save = seed;
    save[4] = slot;
    save[0x1D] = 1;
    *(uint32_t *)(save + 0x10) = 3600 * 12 + 60 * 34;
    *(uint32_t *)(save + 0x14) = 98765;
    sprintf(name, "BESCES-504%02xFF0906%02d", ee_region, slot);
    sprintf(path, "/%s", name);
    r = MC(GetInfo(port, 0, NULL, &free, NULL));
    if (r != 0 && r != -1)
        return r;
    r = MC(GetDir(port, 0, path, 0, 1, &dir));
    if (r == -4 || r == 0) {
        r = MC(Mkdir(port, 0, path));
        if (r != -4 && r != 0)
            return r;
    } else if (r < 0) {
        return r;
    }
    sprintf(path, "/%s/010906%02d.ico", name, slot);
    r = MC(GetDir(port, 0, path, 0, 1, &dir));
    if (r < 1 || dir.size != ICON) {
        if (r != -4 && r < 0)
            return r;
        r = write_file(port, path, icon, ICON);
        if (r < 0)
            return r;
    }
    sprintf(path, "/%s/icon.sys", name);
    r = write_file(port, path, sys, ICON_SYS);
    if (r < 0)
        return r;
    sprintf(path, "/%s/%s", name, name);
    r = write_file(port, path, save, SAVE);
    if (r < 0)
        return r;
    return MC(GetInfo(port, 0, NULL, &free, NULL));
}

static uint32_t sum(const uint8_t *p, int n) { uint32_t s = 1; while (n--) s = s * 31 + *p++; return s; }

int main(int argc, char **argv)
{
    static uint8_t data[1 << 22];
    int i, r;

    s_dir = argv[1];
    s_cut = atoi(argv[2]);
    s_kind = atoi(argv[3]);
    if (getenv("REGION"))
        ee_region = strtol(getenv("REGION"), NULL, 16);
    paths_init();
    config_load();
    if (argc > 4 && !strcmp(argv[4], "config")) { /* config <key>..., with <key>=<value> it is changed and saved */
        char path[320];

        for (i = 5; i < argc; i++) {
            char *value = strchr(argv[i], '=');

            if (value) {
                *value++ = 0;
                config_set(argv[i], value);
                printf("%d\n", config_save());
            } else {
                printf("%s\n", config_get(argv[i], "-"));
            }
        }
        config_path(path, sizeof path);
        printf("%s\n", path + strlen(s_dir));
        return 0;
    }
    if (argc > 4 && !strcmp(argv[4], "newcard")) { /* the launcher, before the game starts */
        char name[MC_CARD_NAME] = "", names[8][MC_CARD_NAME];
        int n;

        r = mc_card_new(name);
        printf("%d %s\n", r, name);
        n = mc_cards(names, 8);
        for (i = 0; i < n; i++)
            printf("%s\n", names[i]);
        return 0;
    }
    if (argc > 4 && !strcmp(argv[4], "tools")) { /* the launcher's page TOOLS: "tools" <command> with its arguments, ... */
        for (i = 5; i < argc; i++) {
            const char *c = argv[i];
            char *card = argv[++i], name[33] = "";

            if (strcmp(c, "psp"))
                r = mc_tool_open(0, card);
            else
                r = 0;
            if (r < 0) {
                i += !strcmp(c, "saves") ? 0 : !strcmp(c, "delete") ? 1 : !strcmp(c, "import") ? 5 : 2;
            } else if (!strcmp(c, "saves")) {
                McToolSave *list;
                int k, n = mc_tool_saves(0, &list);

                printf("%d saves, %d free\n", n, mc_tool_free(0));
                for (k = 0; k < n; k++)
                    printf("%s|%d|%d|%d|%d|%s\n", list[k].folder, list[k].number, list[k].good, list[k].seconds, list[k].kb, list[k].title);
                free(list);
                mc_tool_close();
                continue;
            } else if (!strcmp(c, "delete")) {
                r = mc_tool_delete(0, argv[++i]);
            } else if (!strcmp(c, "copy")) { /* the folder, the other card */
                const char *folder = argv[++i];

                r = mc_tool_open(1, argv[++i]);
                if (r >= 0)
                    r = mc_tool_copy(folder, name);
            } else if (!strcmp(c, "import")) { /* region, wanted number, a file with the save, the place, bytes of the icon */
                int region = strtol(argv[++i], NULL, 16), wanted = atoi(argv[++i]), fd = open(argv[++i], O_RDONLY);
                const char *place = argv[++i];
                McToolIcon icon = { .size = atoi(argv[++i]) };

                if (read(fd, data, SAVE) != SAVE)
                    return 4;
                close(fd);
                icon.data = make(77, icon.size + 1);
                for (int k = 0; k < (int)sizeof icon.colors; k++)
                    icon.colors[k] = k + 1;
                r = mc_tool_import(region, wanted, data, place, &icon);
            } else if (!strcmp(c, "psp")) { /* "load" or a file with the save; the chosen row, the region */
                int slot = -1, save = strcmp(card, "load"), fd;
                static uint8_t given[0x64F8];

                s_dialog.chosen = atoi(argv[++i]);
                ee_region = strtol(argv[++i], NULL, 16);
                if (save) {
                    fd = open(card, O_RDONLY);
                    if (read(fd, given, SAVE) != SAVE)
                        return 4;
                    close(fd);
                    savedata_given = given;
                }
                mc_tool_folders(1);
                while ((r = savedata_step(save, data, &slot)) == 1) {}
                mc_tool_folders(0);
                savedata_given = NULL;
                printf("%d %s %08x\n", r, r == 2 ? savedata_folder : "", r == 2 ? sum(data, SAVE) : 0);
                continue;
            }
            mc_tool_close();
            printf("%d %s\n", r, name);
        }
        return 0;
    }
    sceMcInit();
    for (i = 4; i < argc; i++) {
        const char *c = argv[i];

#define IS(name) !strcmp(c, name)
#define NEXT argv[++i]
        if (IS("info")) {
            uint32_t type = 9, free = 9, format = 9;
            int port = atoi(NEXT);

            r = MC(GetInfo(port, 0, &type, &free, &format));
            printf("%d type %u free %u format %u\n", r, type, free, format);
            continue;
        } else if (IS("format")) {
            r = MC(Format(0, 0));
        } else if (IS("picture")) {
            s_picture = NEXT;
            continue;
        } else if (IS("save")) {
            int slot = atoi(NEXT), seed = atoi(NEXT);

            r = game_save(0, slot, seed);
        } else if (IS("autosave")) { /* the seed; the program goes on beside it */
            int seed = atoi(NEXT), steps = 0;
            uint8_t *save = make(seed, SAVE);

            *(int *)save = seed;
            save[4] = 0;
            while ((r = mc_autosave(save)) && steps++ < 100) /* the windows of the list close first */
                mc_step();
            while (!r && mc_autosaving())
                mc_step();
        } else if (IS("list")) { /* the PSP's list, for "save" or "load": the slot that the player chooses, the seed to save */
            int save = !strcmp(NEXT, "save"), slot = -1;

            s_dialog.chosen = atoi(NEXT);
            s_dialog.seed = atoi(NEXT);
            while ((r = savedata_step(save, data, &slot)) == 1) {}
            if (r == 2) {
                printf("%d in %d\n", *(int *)data, slot);
                continue;
            }
        } else if (IS("load")) { /* slot and seed that it must have; prints the seed found or an error */
            int slot = atoi(NEXT), fd;
            char path[200];
            uint8_t *want;

            sprintf(path, "/BESCES-504%02xFF0906%02d/BESCES-504%02xFF0906%02d", ee_region, slot, ee_region, slot);
            fd = r = MC(Open(0, 0, path, 1));
            if (fd >= 0) {
                memset(data, 0, SAVE);
                r = MC(Read(fd, data, SAVE + 100));
                MC(Close(fd));
                if (r < 0)
                    goto print;
                want = make(*(int *)data, SAVE);
                memcpy(want, data, 0x20);
                r = r != SAVE ? -1000 : memcmp(want + 0x20, data + 0x20, SAVE - 0x20) ? -1001 : *(int *)data;
            }
        } else if (IS("sum")) { /* of a file */
            int fd = MC(Open(0, 0, NEXT, 1));

            r = fd < 0 ? fd : MC(Read(fd, data, sizeof data));
            printf("%d %08x\n", r, r < 0 ? 0 : sum(data, r));
            MC(Close(fd));
            continue;
        } else if (IS("dir")) {
            Dir d[8];
            const char *path = NEXT;
            int max = atoi(NEXT), next = 0, k;

            for (;;) {
                r = MC(GetDir(0, 0, path, next, max, d));
                if (r <= 0)
                    break;
                for (k = 0; k < r; k++)
                    printf("%.32s %u %04x %04x-%02x-%02x\n", d[k].name, d[k].size, d[k].mode, d[k].modified[6] | d[k].modified[7] << 8, d[k].modified[5], d[k].modified[4]);
                next = 1;
            }
        } else if (IS("write")) { /* path, size, seed */
            const char *path = NEXT;
            int size = atoi(NEXT), seed = atoi(NEXT);

            r = write_file(0, path, make(seed, size), size);
        } else if (IS("verify")) {
            const char *path = NEXT;
            int size = atoi(NEXT), seed = atoi(NEXT), fd = MC(Open(0, 0, path, 1));

            r = fd < 0 ? fd : MC(Read(fd, data, sizeof data));
            r = r == size && !memcmp(data, make(seed, size), size) ? 0 : r < 0 ? r : -1001;
            MC(Close(fd));
        } else if (IS("mkdir")) {
            r = MC(Mkdir(0, 0, NEXT));
        } else if (IS("delete")) {
            r = MC(Delete(0, 0, NEXT));
        } else if (IS("rename")) {
            const char *from = NEXT;

            r = MC(Rename(0, 0, from, NEXT));
        } else if (IS("space")) {
            r = MC(GetEntSpace(0, 0, NEXT));
        } else if (IS("chdir")) {
            char now[1024];

            r = MC(Chdir(0, 0, NEXT, now));
            printf("%s ", now);
        } else if (IS("attributes")) { /* path, mode */
            const char *path = NEXT;
            Dir d = { .created = { 0, 1, 2, 3, 4, 5, 0xD9, 7 }, .modified = { 0, 7, 8, 9, 10, 11, 0xDA, 7 } };

            d.mode = strtol(NEXT, NULL, 16);
            r = MC(SetFileInfo(0, 0, path, &d, 7));
        } else if (IS("open")) {
            const char *path = NEXT;

            r = MC(Open(0, 0, path, strtol(NEXT, NULL, 0)));
        } else if (IS("close")) {
            r = MC(Close(atoi(NEXT)));
        } else if (IS("read")) {
            int fd = atoi(NEXT);

            r = MC(Read(fd, data, atoi(NEXT)));
            printf("%02x%02x%02x%02x ", data[0], data[1], data[2], data[3]);
        } else if (IS("put")) { /* handle, text */
            int fd = atoi(NEXT);
            char *text = NEXT;

            r = MC(Write(fd, text, strlen(text)));
        } else if (IS("seek")) {
            int fd = atoi(NEXT), offset = atoi(NEXT);

            r = MC(Seek(fd, offset, atoi(NEXT)));
        } else if (IS("flush")) {
            r = MC(Flush(atoi(NEXT)));
        } else if (IS("regions")) { /* 1: the lists for loading have the saves of all releases */
            mc_regions = atoi(NEXT);
            continue;
        } else if (IS("rows") || IS("savelist")) { /* as the screen for loading or saving: the number of rows and the marked ones */
            Dir d;
            int next = 0;

            mc_slots_clear(IS("savelist"));
            while (MC(GetDir(0, 0, "/BESCES-50492FF0906*", next, 1, &d)) == 1) {
                mc_slot_mark(d.name);
                next = 1;
            }
            printf("%d:", mc_slots);
            for (r = 0; r < mc_slots; r++)
                if (mc_slot_used(r))
                    printf(" %d", r);
            printf("\n");
            continue;
        } else if (IS("heads")) { /* those that are read at once; then the list is closed */
            int k, kinds[3] = { 0 };

            for (k = 0; k < mc_slots; k++)
                if (mc_slot_used(k)) {
                    r = mc_slot_read(k);
                    kinds[r]++;
                    if (r == 1)
                        printf("%d ", *(int *)mc_slot_head(k));
                }
            printf("good %d damaged %d\n", kinds[1], kinds[2]);
            mc_slots_done();
            for (k = 0; k < 100; k++)
                mc_step();
            continue;
        } else {
            fprintf(stderr, "what is %s?\n", c);
            return 2;
        }
print:
        printf("%d\n", r);
    }
    fprintf(stderr, "changes %d\n", s_changes);
    return 0;
}
