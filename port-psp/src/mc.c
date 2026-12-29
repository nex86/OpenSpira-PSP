/* The PS2's memory card library (libmc) for the game. The commands run in a thread, as they do on the PS2's I/O processor; the
 * results are those of the modules MCMAN and MCSERV on the disc. Three storages implement them, see config.h:
 *   card      a card image with ECC in the PS2's file system; the game formats it
 *   raw, psp  plain save files or savedata folders of the PSP, shown to the game as the card's folders
 *
 * What the game writes for one save (folder, icon, icon.sys, save file) counts as a whole: it becomes valid when the save file,
 * whose name is its folder's, is closed. A cut or an error before that leaves the old state. */
#include "mc.h"
#include "picture.h"
#include "savedata.h"
#include "config.h"
#include "host.h"
#include "paths.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { MC_OK = 0, MC_CHANGED = -1, MC_NOFORMAT = -2, MC_FULL = -3, MC_NOENTRY = -4, MC_DENIED = -5, MC_NOTEMPTY = -6,
       MC_HANDLES = -7, MC_NOCARD = -11, MC_DAMAGED = -12, MC_BUSY = -200, MC_BADNAME = -210 };
enum { O_READ = 1, O_WRITE = 2, O_CREATE = 0x200 }; /* sceMcOpen */
enum { ATTR_DIR = 0x20, ATTR_CLOSED = 0x80, ATTR_HIDDEN = 0x2000, ATTR_USED = 0x8000,
       NEW_DIR = 0x8427, NEW_FILE = 0x8417 }; /* 0x7: may be executed, written, read */

typedef struct { uint8_t reserved, second, minute, hour, day, month; uint16_t year; } McTime;
typedef struct {
    McTime created, modified;
    uint32_t size;
    uint16_t mode, unused;
    uint32_t attributes, application;
    char name[32];
} McDir; /* McTblGetDir of the game's headers */

#define PATH_SIZE 320
#define FILES 3 /* open at the same time, as in MCMAN */

typedef struct {
    int mode; /* 0 = not in use */
    int port, commit; /* the save file: closing it makes the save valid */
    int pos, size;
    int fd, slot;                              /* raw, psp; fd < 0: an icon file, not kept */
    uint32_t dir, first, cluster, index, node; /* card: directory and entry, chain, last place in the chain */
} File;

typedef struct {
    int (*info)(int port, int *free, int *formatted);
    int (*open)(File *f, const char *path, int mode);
    int (*read)(File *f, void *data, int size);
    int (*write)(File *f, const void *data, int size);
    int (*flush)(File *f);
    int (*close)(File *f);
    int (*list)(int port, const char *folder, int *index, McDir *out); /* 1 = an entry, 0 = the end */
    int (*mkdir)(int port, const char *path);
    int (*set)(int port, const char *path, const McDir *from, int fields);
    int (*remove)(int port, const char *path);
    int (*rename)(int port, const char *path, const char *name);
    int (*space)(int port, const char *path);
    int (*format)(int port);
    int (*commit)(int port);
    void (*rollback)(int port);
} Storage;

static File s_file[FILES];
static char s_line[PATH_SIZE + 8]; /* paths of the worker thread */

/* "/a/b" -> "b" and the folder in 'folder' ("/" for the root) */
static const char *split(const char *path, char *folder)
{
    const char *name = strrchr(path, '/');

    memcpy(folder, path, name - path);
    folder[name - path] = 0;
    if (name == path)
        strcpy(folder, "/");
    return name + 1;
}

/* the save file has its folder's name */
static int is_save(const char *path)
{
    const char *name = strrchr(path, '/') + 1;
    size_t n = strlen(name);

    return n && (size_t)(name - path) == n + 2 && !memcmp(path + 1, name, n);
}

/* ---------------------------------------------------------------- memory card image */

#define CLUSTER 1024
#define PAGE 512
#define RAW_PAGE 528
#define RAW_CLUSTER (2 * RAW_PAGE)
#define CARD_CLUSTERS 8192 /* 8 MB */
#define CHAIN_END 0xFFFFFFFFu
#define CHAIN_LINK 0x80000000u
#define FAT_FREE 0x7FFFFFFFu
#define RECORDS 253

typedef struct {
    char magic[28], version[12];
    uint16_t pageSize, clusterPages, blockPages, unknown;
    uint32_t clusters, first, end, root, backup1, backup2; /* first: number of cluster 0 of the files, end: their number */
    uint32_t zero[2], fat[32], bad[32];
    uint8_t type, flags, pad[2];
    uint32_t clusterSize, fatEntries, blockClusters, blockMark, zero2[3];
    uint32_t limit; /* 0x170: clusters below this number are given to files */
    uint32_t zero3[2];
    uint8_t rest[PAGE - 0x17C];
} Super;

typedef struct {
    uint16_t mode, unused;
    uint32_t length; /* bytes, or entries of a directory */
    McTime created;
    uint32_t cluster, entry;
    McTime modified;
    uint32_t attributes, pad[7];
    char name[32];
    uint8_t rest[416];
} Entry;

typedef struct {
    int fd, look;       /* look: the image was looked for; again after a while when it is missing */
    int formatted, known;
    int made;           /* the image was not there and is new */
    uint32_t time, clusters, first, limit, hint, fat[32];
    int free;
} Card;

static Card s_card[2];

/* Changed clusters go to <image>~journal first. A commit completes the journal with this header, writes the clusters into the
 * image and deletes the journal. After a cut a complete journal is written again and an incomplete one is thrown away. */
typedef struct {
    char magic[8];
    uint32_t count;
    struct { uint32_t cluster, crc; } record[RECORDS];
    uint32_t crc, pad[4];
} Journal;

static Journal s_journal;
static int s_journalFd = -1, s_journalPort, s_overflow;

/* the clusters in use; the pointers of card_data are good for the next three calls */
static struct { int port; uint32_t cluster, age; int dirty; uint32_t data[CLUSTER / 4]; } s_cache[4];
static uint32_t s_age;
static int s_error; /* of the image or the journal, in this command */
static uint8_t s_raw[RAW_CLUSTER] __attribute__((aligned(64)));

static uint32_t crc32(const void *data, int size)
{
    static const uint32_t t[16] = { 0x00000000, 0x1DB71064, 0x3B6E20C8, 0x26D930AC, 0x76DC4190, 0x6B6B51F4, 0x4DB26158, 0x5005713C,
                                    0xEDB88320, 0xF00F9344, 0xD6D6A3E8, 0xCB61B38C, 0x9B64C2B0, 0x86D3D2D4, 0xA00AE278, 0xBDBDF21C };
    const uint8_t *p = data;
    uint32_t c = ~0u;

    while (size--) {
        c = t[(c ^ *p) & 15] ^ c >> 4;
        c = t[(c ^ *p++ >> 4) & 15] ^ c >> 4;
    }
    return ~c;
}

/* Three bytes for 128: the parity of the columns, and the line parity as a pair of 7-bit numbers. */
static void ecc(const uint8_t *data, uint8_t *out)
{
    static uint8_t column[256];
    uint8_t c = 0x77, even = 0x7F, odd = 0x7F;
    int i;

    if (!column[1]) {
        static const uint8_t mask[7] = { 0x55, 0x33, 0x0F, 0, 0xAA, 0xCC, 0xF0 };
        int bit;

        for (i = 0; i < 256; i++)
            for (bit = 0; bit < 7; bit++)
                column[i] |= __builtin_parity(i & mask[bit]) << bit;
        for (i = 0; i < 256; i++)
            column[i] |= __builtin_parity(i) << 7;
    }
    for (i = 0; i < 128; i++) {
        uint8_t v = column[data[i]];

        c ^= v & 0x77;
        if (v & 0x80) {
            even ^= ~i;
            odd ^= i;
        }
    }
    out[0] = c;
    out[1] = even & 0x7F;
    out[2] = odd & 0x7F;
}

/* 0 = the 128 bytes are good, perhaps after the repair of a single bit */
static int ecc_check(uint8_t *data, const uint8_t *stored)
{
    uint8_t now[3];
    int c, even, odd;

    ecc(data, now);
    c = (now[0] ^ stored[0]) & 0x77;
    even = (now[1] ^ stored[1]) & 0x7F;
    odd = (now[2] ^ stored[2]) & 0x7F;
    if (!(c | even | odd))
        return 0;
    if ((even ^ odd) == 0x7F && ((c >> 4) ^ (c & 7)) == 7) {
        data[odd] ^= 1 << (c >> 4);
        return 0;
    }
    return __builtin_popcount(c) + __builtin_popcount(even) + __builtin_popcount(odd) != 1; /* 1: the ECC itself */
}

static int page_check(uint8_t *raw)
{
    int i, bad = 0;

    for (i = 0; i < 4; i++)
        bad |= ecc_check(raw + i * 128, raw + PAGE + i * 3);
    return bad;
}

/* 0, MC_NOCARD or MC_DAMAGED */
static int image_read(Card *card, uint32_t cluster, void *data)
{
    int page;

    if (cluster >= card->clusters)
        return MC_DAMAGED;
    if (host_pread(card->fd, (int64_t)cluster * RAW_CLUSTER, s_raw, RAW_CLUSTER) != RAW_CLUSTER)
        return MC_NOCARD;
    for (page = 0; page < 2; page++) {
        uint8_t *raw = s_raw + page * RAW_PAGE;

        if (page_check(raw)) {
            host_log("memory card: cluster %u cannot be read (ECC)\n", (unsigned)cluster);
            return MC_DAMAGED;
        }
        memcpy((uint8_t *)data + page * PAGE, raw, PAGE);
    }
    return 0;
}

static int image_write(Card *card, uint32_t cluster, const void *data)
{
    int page, i;

    for (page = 0; page < 2; page++) {
        uint8_t *raw = s_raw + page * RAW_PAGE;

        memcpy(raw, (const uint8_t *)data + page * PAGE, PAGE);
        for (i = 0; i < 4; i++)
            ecc(raw + i * 128, raw + PAGE + i * 3);
        memset(raw + PAGE + 12, 0, 4);
    }
    return host_pwrite(card->fd, (int64_t)cluster * RAW_CLUSTER, s_raw, RAW_CLUSTER) == RAW_CLUSTER ? 0 : -1;
}

static int s_hiddenToo; /* lists have the hidden files, for mc_tools.h */
static const char *s_image[2]; /* the names of cards that the launcher makes or shows: they are in the slots for the time */
static char s_tools[2][MC_CARD_NAME];

const char *mc_card_name(int slot) { return config_get(slot ? "card2" : "card1", slot ? "Mcd002.ps2" : "Mcd001.ps2"); }

/* s_line = the image, with an ending */
static const char *image_path(int port, const char *ending)
{
    snprintf(s_line, sizeof s_line, "%s%s%s%s", host_dir(), path_dir(DIR_CARDS), s_image[port] ? s_image[port] : mc_card_name(port), ending);
    return s_line;
}

static void journal_close(void)
{
    if (s_journalFd >= 0) {
        host_close(s_journalFd);
        s_journalFd = -1;
    }
    s_journal.count = 0;
    s_overflow = 0;
}

static int journal_find(uint32_t cluster)
{
    int i;

    for (i = s_journal.count - 1; i >= 0 && s_journal.record[i].cluster != cluster; i--) {}
    return i;
}

static int64_t record_at(int i) { return sizeof(Journal) + (int64_t)i * CLUSTER; }

static int journal_write(int port, uint32_t cluster, const void *data)
{
    int i = journal_find(cluster);

    if (s_journalFd < 0) {
        static const uint8_t none[64];
        const char *path = image_path(port, "~journal");
        unsigned at;

        host_remove(path);
        s_journalFd = host_open(path, 1);
        s_journalPort = port;
        for (at = 0; at < sizeof(Journal); at += sizeof none)
            if (s_journalFd < 0 || host_pwrite(s_journalFd, at, none, sizeof none) != sizeof none)
                return -1;
    }
    if (i < 0) {
        if (s_journal.count == RECORDS) {
            if (!s_overflow++)
                host_log("memory card: more than %d KB at once, not written\n", RECORDS);
            return -1;
        }
        i = s_journal.count++;
        s_journal.record[i].cluster = cluster;
    }
    s_journal.record[i].crc = crc32(data, CLUSTER);
    return host_pwrite(s_journalFd, record_at(i), data, CLUSTER) == CLUSTER ? 0 : -1;
}

static int journal_apply(Card *card, uint32_t *buffer)
{
    unsigned i;

    for (i = 0; i < s_journal.count; i++)
        if (host_pread(s_journalFd, record_at(i), buffer, CLUSTER) != CLUSTER
            || image_write(card, s_journal.record[i].cluster, buffer))
            return -1;
    host_sync();
    return 0;
}

/* what a cut left behind */
static int journal_replay(Card *card, int port)
{
    uint32_t *buffer = s_cache[0].data;
    const char *path = image_path(port, "~journal");
    unsigned i;
    int ok;

    s_cache[0].port = -1;
    s_journalFd = host_open(path, 0);
    if (s_journalFd < 0)
        return 0;
    ok = host_pread(s_journalFd, 0, &s_journal, sizeof s_journal) == sizeof s_journal && !memcmp(s_journal.magic, "OSPJRNL1", 8)
        && s_journal.count <= RECORDS && s_journal.crc == crc32(&s_journal, sizeof s_journal - 20);
    for (i = 0; ok && i < s_journal.count; i++)
        ok = s_journal.record[i].cluster < card->clusters && host_pread(s_journalFd, record_at(i), buffer, CLUSTER) == CLUSTER
            && crc32(buffer, CLUSTER) == s_journal.record[i].crc;
    host_log("memory card: %s\n", ok ? "an interrupted save is completed" : "an interrupted save is thrown away");
    if (ok && journal_apply(card, buffer)) {
        journal_close();
        return -1;
    }
    journal_close();
    host_remove(image_path(port, "~journal"));
    return 0;
}

/* a cluster of the card; changed = it will be written */
static void *card_data(int port, uint32_t cluster, int changed)
{
    int i, n = 0, j;

    for (i = 0; i < 4; i++) {
        if (s_cache[i].port == port && s_cache[i].cluster == cluster)
            break;
        if (s_cache[i].age < s_cache[n].age)
            n = i;
    }
    if (i == 4) {
        i = n;
        if (s_cache[i].port >= 0 && s_cache[i].dirty && journal_write(s_cache[i].port, s_cache[i].cluster, s_cache[i].data))
            s_error = s_overflow ? MC_FULL : MC_NOCARD;
        s_cache[i].dirty = 0;
        s_cache[i].port = port;
        s_cache[i].cluster = cluster;
        j = s_journalFd >= 0 && s_journalPort == port ? journal_find(cluster) : -1;
        if (j < 0)
            j = image_read(&s_card[port], cluster, s_cache[i].data);
        else
            j = host_pread(s_journalFd, record_at(j), s_cache[i].data, CLUSTER) == CLUSTER ? 0 : MC_NOCARD;
        if (j < 0) {
            s_error = j;
            s_cache[i].port = -1;
            memset(s_cache[i].data, 0xFF, CLUSTER); /* ends every chain */
        }
    }
    s_cache[i].age = ++s_age;
    s_cache[i].dirty |= changed;
    return s_cache[i].data;
}

static void cache_drop(int port)
{
    int i;

    for (i = 0; i < 4; i++)
        if (s_cache[i].port == port) {
            s_cache[i].port = -1;
            s_cache[i].dirty = 0;
        }
}

static void card_eject(int port)
{
    Card *card = &s_card[port];

    if (card->fd >= 0)
        host_close(card->fd);
    cache_drop(port);
    card->fd = -1;
    card->known = 0;
}

static uint32_t *fat(int port, uint32_t n, int changed)
{
    uint32_t *indirect = card_data(port, s_card[port].fat[n >> 16 & 31], 0);

    return (uint32_t *)card_data(port, indirect[n >> 8 & 255], changed) + (n & 255);
}

static uint32_t chain_next(int port, uint32_t n)
{
    uint32_t next = *fat(port, n, 0);

    return next == CHAIN_END || !(next & CHAIN_LINK) ? CHAIN_END : next & ~CHAIN_LINK;
}

static uint32_t chain_at(int port, uint32_t n, uint32_t steps)
{
    while (steps-- && n != CHAIN_END)
        n = chain_next(port, n);
    return n;
}

static int count_free(int port)
{
    Card *card = &s_card[port];
    uint32_t i;
    int n = 0;

    for (i = 0; i < card->limit; i++)
        n += !(*fat(port, i, 0) & CHAIN_LINK);
    return n;
}

static int is_image_formatted(int port)
{
    Card *card = &s_card[port];
    Super *super = (Super *)s_raw; /* one page: the next one may hold anything */

    if (host_pread(card->fd, 0, s_raw, RAW_PAGE) != RAW_PAGE)
        s_error = MC_NOCARD;
    else if (page_check(s_raw))
        s_error = MC_DAMAGED;
    if (s_error || memcmp(super->magic, "Sony PS2 Memory Card Format ", 28) || super->pageSize != PAGE || super->clusterPages != 2
        || super->clusters != card->clusters)
        return 0;
    card->first = super->first;
    card->limit = super->limit != 0 && super->limit <= super->end ? super->limit : super->end / 1000 * 1000 + 1;
    memcpy(card->fat, super->fat, sizeof card->fat);
    card->hint = 0;
    card->free = count_free(port);
    return !s_error;
}

/* an erased image, as a new card */
static int image_create(int port)
{
    const int step = 32 * RAW_CLUSTER;
    uint8_t *erased = malloc(step);
    char new[PATH_SIZE];
    int fd, i, ok;

    if (!erased)
        return -1;
    memset(erased, 0xFF, step);
    snprintf(new, sizeof new, "%s%s", host_dir(), path_dir(DIR_CARDS));
    new[strlen(new) - 1] = 0;
    host_mkdir(new);
    strcpy(new, image_path(port, "~new"));
    host_remove(new);
    fd = host_open(new, 1);
    ok = fd >= 0;
    for (i = 0; ok && i < CARD_CLUSTERS / 32; i++)
        ok = host_pwrite(fd, (int64_t)i * step, erased, step) == step;
    if (fd >= 0)
        host_close(fd);
    free(erased);
    host_sync();
    if (ok && host_rename(new, image_path(port, "")) >= 0) /* not onto a card that is there */
        return 0;
    host_remove(new);
    return -1;
}

static int format_image(int port, int erased);
static void card_rollback(int port);

/* one image cannot be in both slots: each would write over what the other one did */
static int same_card(void)
{
    char first[PATH_SIZE];

    strcpy(first, image_path(0, ""));
    return !strcasecmp(first, image_path(1, ""));
}

/* Looks for the image; 0 = the card is there. A new one is made for slot 1 if it is missing, formatted, so that the game does not ask. */
static int card_mount(int port)
{
    Card *card = &s_card[port];
    int64_t size;

    if (card->fd >= 0)
        return 0;
    if (card->look && host_time_us() - card->time < 1000000)
        return -1;
    card->look = 1;
    card->time = host_time_us();
    if (port && same_card())
        return -1;
    card->made = 0;
    card->fd = host_open(image_path(port, ""), 0);
    if (card->fd >= 0) {
        host_close(card->fd); /* opening for writing would make an empty file */
    } else {
        if (port || image_create(port))
            return -1;
        card->made = 1;
    }
    card->fd = host_open(image_path(port, ""), 1);
    if (card->fd < 0)
        return -1;
    size = host_size(card->fd);
    card->clusters = (uint32_t)(size / RAW_CLUSTER);
    if (size % RAW_CLUSTER || card->clusters < CARD_CLUSTERS) {
        host_log("memory card: %s is no card image with ECC (%d bytes)\n", s_line, (int)size);
        host_close(card->fd);
        card->fd = -1;
        return -1;
    }
    s_error = 0;
    if (journal_replay(card, port)) {
        card_eject(port);
        return -1;
    }
    card->formatted = is_image_formatted(port);
    if (s_error) { /* do not let the game offer to format it */
        card_eject(port);
        return -1;
    }
    if (card->made && format_image(port, 1)) { /* if it stays as it is, the game offers to format it */
        card_rollback(port);
        if (card->fd < 0)
            return -1;
    }
    host_log("memory card %d: %s%s, %d KB free\n", port + 1, card->made ? "new, " : "", card->formatted ? "formatted" : "not formatted", card->formatted ? card->free : 0);
    return 0;
}

static void card_rollback(int port)
{
    int i;

    cache_drop(port);
    if (s_journalFd >= 0 && s_journalPort == port) {
        journal_close();
        host_remove(image_path(port, "~journal"));
    }
    for (i = 0; i < FILES; i++)
        if (s_file[i].port == port)
            s_file[i].mode = 0;
    if (s_error == MC_NOCARD) {
        card_eject(port);
    } else if (s_card[port].formatted) {
        s_card[port].hint = 0;
        s_card[port].free = count_free(port);
    }
}

static int card_commit(int port)
{
    Card *card = &s_card[port];
    int i, bad = 0;

    if (s_error)
        return s_error;
    for (i = 0; i < 4; i++)
        if (s_cache[i].port == port && s_cache[i].dirty) {
            bad |= journal_write(port, s_cache[i].cluster, s_cache[i].data);
            s_cache[i].dirty = 0;
        }
    if (s_journalFd < 0 || s_journalPort != port)
        return bad ? MC_NOCARD : MC_OK;
    if (!bad) {
        memcpy(s_journal.magic, "OSPJRNL1", 8);
        s_journal.crc = crc32(&s_journal, sizeof s_journal - 20);
        host_sync();
        bad = host_pwrite(s_journalFd, 0, &s_journal, sizeof s_journal) != sizeof s_journal;
        host_close(s_journalFd); /* its size may only be in the folder when it is closed, and it has to be there before the image changes */
        host_sync();
        s_journalFd = host_open(image_path(port, "~journal"), 0);
        if (!bad && s_journalFd < 0) {
            journal_close();
            card_eject(port); /* the journal is complete: the next look for the card writes it again */
            return MC_NOCARD;
        }
    }
    if (bad)
        return MC_NOCARD; /* the caller rolls back */
    s_cache[0].port = -1;
    if (journal_apply(card, s_cache[0].data)) {
        journal_close(); /* the journal is complete: the next look for the card writes it again */
        card_eject(port);
        return MC_NOCARD;
    }
    journal_close();
    host_remove(image_path(port, "~journal"));
    return MC_OK;
}

/* 0 = a formatted card; every command except info and format */
static int card_ready(int port)
{
    if (card_mount(port))
        return MC_NOCARD;
    return s_card[port].formatted ? MC_OK : MC_NOFORMAT;
}

static int card_info(int port, int *free, int *formatted)
{
    Card *card = &s_card[port];

    if (card_mount(port))
        return MC_NOCARD;
    *formatted = card->formatted;
    *free = card->formatted ? card->free : 0;
    if (card->known)
        return MC_OK;
    card->known = 1;
    return card->formatted ? MC_CHANGED : MC_NOFORMAT;
}

static McTime now(void)
{
    HostTime h;
    McTime t = { 0 };

    host_clock(&h);
    t.second = h.second;
    t.minute = h.minute;
    t.hour = h.hour;
    t.day = h.day;
    t.month = h.month;
    t.year = h.year;
    return t;
}

/* entry n of the directory that begins at a cluster; NULL = behind its end */
static Entry *dir_entry(int port, uint32_t dir, uint32_t n, int changed)
{
    uint32_t c = chain_at(port, dir, n / 2);

    return c == CHAIN_END || s_error ? NULL : (Entry *)card_data(port, s_card[port].first + c, changed) + n % 2;
}

/* A path's place: 'dir' and 'node' are the directory that holds the entry and its number there. The root is its own entry 0.
 * parentDir and parentNode are the same for that directory, whose length and time change with it. */
typedef struct { uint32_t dir, node, parentDir, parentNode; } Place;

static int find(int port, uint32_t dir, uint32_t count, const char *name, size_t length)
{
    uint32_t i;
    Entry *e;

    for (i = 0; i < count && (e = dir_entry(port, dir, i, 0)) != NULL; i++)
        if (e->mode & ATTR_USED && !strncmp(e->name, name, length) && (length == 32 || e->name[length] == 0))
            return i;
    return -1;
}

static int place(int port, const char *path, Place *p)
{
    memset(p, 0, sizeof *p);
    while (*++path) {
        size_t n = strcspn(path, "/");
        Entry *e = dir_entry(port, p->dir, p->node, 0);
        uint32_t dir;
        int i;

        if (!e || !(e->mode & ATTR_DIR) || n > 32)
            return MC_NOENTRY;
        dir = e->cluster;
        i = find(port, dir, e->length, path, n);
        if (i < 0)
            return MC_NOENTRY;
        p->parentDir = p->dir;
        p->parentNode = p->node;
        p->dir = dir;
        p->node = i;
        path += n;
        if (!*path)
            break;
    }
    return MC_OK;
}

static uint32_t cluster_alloc(int port)
{
    Card *card = &s_card[port];
    uint32_t i;

    for (i = card->hint; i < card->limit && !s_error; i++)
        if (!(*fat(port, i, 0) & CHAIN_LINK)) {
            *fat(port, i, 1) = CHAIN_END;
            card->hint = i + 1;
            card->free--;
            return i;
        }
    return CHAIN_END;
}

static void chain_free(int port, uint32_t n)
{
    Card *card = &s_card[port];

    while (n < card->limit && !s_error) { /* the links stay readable without their top bit, as MCMAN leaves them */
        uint32_t next = chain_next(port, n), *f = fat(port, n, 1);

        if (!(*f & CHAIN_LINK))
            break;
        *f &= ~CHAIN_LINK;
        card->free++;
        if (n < card->hint)
            card->hint = n;
        n = next;
    }
}

/* the directory's own entry gets a new time and length */
static void dir_touch(int port, uint32_t dir, uint32_t node, int more)
{
    McTime t = now();
    Entry *e = dir_entry(port, dir, node, 1);

    if (e) {
        e->length += more;
        e->modified = t;
    }
}

/* a new entry in the folder, whose own entry is 'p'; < 0 = error, else its number; *dir = the folder's first cluster */
static int entry_add(int port, const Place *p, const char *name, int mode, uint32_t *dir)
{
    Entry *e = dir_entry(port, p->dir, p->node, 0);
    uint32_t count = e->length, i;
    McTime t = now();

    *dir = e->cluster;
    for (i = 2; i < count && (e = dir_entry(port, *dir, i, 0)) != NULL && e->mode & ATTR_USED; i++) {}
    if (i >= count) {
        if (*dir != 0 && count >= 20)
            return MC_DENIED;
        i = count;
        if (i % 2 == 0) {
            uint32_t last = *dir, n, more;

            while ((n = chain_next(port, last)) != CHAIN_END && !s_error)
                last = n;
            more = cluster_alloc(port);
            if (more == CHAIN_END)
                return MC_FULL;
            *fat(port, last, 1) = more | CHAIN_LINK;
            memset(card_data(port, s_card[port].first + more, 1), 0, CLUSTER);
        }
    }
    e = dir_entry(port, *dir, i, 1);
    if (!e)
        return MC_NOCARD;
    memset(e, 0, sizeof *e);
    e->mode = mode;
    e->created = e->modified = t;
    e->cluster = CHAIN_END;
    memcpy(e->name, name, strnlen(name, sizeof e->name));
    dir_touch(port, p->dir, p->node, i == count);
    return i;
}

static int card_remove(int port, const char *path)
{
    int r = card_ready(port), i;
    Place p;
    Entry *e;

    if (!r)
        r = place(port, path, &p);
    if (r)
        return r;
    if (!path[1])
        return MC_NOENTRY;
    for (i = 0; i < FILES; i++)
        if (s_file[i].mode && s_file[i].port == port && s_file[i].dir == p.dir && s_file[i].node == p.node)
            return MC_DENIED;
    e = dir_entry(port, p.dir, p.node, 0);
    if (!(e->mode & 2))
        return MC_DENIED;
    if (e->mode & ATTR_DIR) {
        uint32_t dir = e->cluster, count = e->length, n;

        for (n = 2; n < count && (e = dir_entry(port, dir, n, 0)) != NULL; n++)
            if (e->mode & ATTR_USED)
                return MC_NOTEMPTY;
    }
    e = dir_entry(port, p.dir, p.node, 1);
    e->mode &= ~ATTR_USED;
    chain_free(port, e->cluster);
    dir_touch(port, p.parentDir, p.parentNode, 0);
    return MC_OK;
}

static int card_open(File *f, const char *path, int mode)
{
    int port = f->port, r = card_ready(port), i;
    char folder[128];
    const char *name = split(path, folder);
    Place p;
    Entry *e;

    if (!r)
        r = place(port, path, &p);
    if (r && (r != MC_NOENTRY || !(mode & O_CREATE)))
        return r;
    if (!r) {
        e = dir_entry(port, p.dir, p.node, 0);
        if ((e->mode & ATTR_DIR && mode & O_WRITE) || (e->mode & mode & 3) != (mode & 3))
            return MC_DENIED;
        for (i = 0; i < FILES; i++)
            if (&s_file[i] != f && s_file[i].port == port && s_file[i].dir == p.dir && s_file[i].node == p.node
                && (s_file[i].mode | mode) & O_WRITE)
                return MC_DENIED;
        if (mode & O_CREATE && (r = card_remove(port, path)) != 0)
            return r;
    }
    if (mode & O_CREATE) {
        uint32_t dir;

        r = place(port, folder, &p);
        if (r)
            return r;
        r = entry_add(port, &p, name, NEW_FILE, &dir);
        if (r < 0)
            return r;
        p = (Place){ dir, r, p.dir, p.node };
    }
    e = dir_entry(port, p.dir, p.node, 0);
    if (!e)
        return MC_NOCARD;
    f->dir = p.dir;
    f->node = p.node;
    f->size = e->length;
    f->first = f->cluster = e->cluster;
    f->index = 0;
    return MC_OK;
}

/* the cluster that holds the file's position; at the end of the chain a new one when 'grow' */
static uint32_t file_cluster(File *f, int grow)
{
    uint32_t want = f->pos / CLUSTER, n;

    if (f->first == CHAIN_END) {
        if (!grow || (n = cluster_alloc(f->port)) == CHAIN_END)
            return CHAIN_END;
        f->first = n;
        f->cluster = n;
        f->index = 0;
    }
    if (want < f->index) {
        f->index = 0;
        f->cluster = f->first;
    }
    while (f->index < want) {
        n = chain_next(f->port, f->cluster);
        if (n == CHAIN_END) {
            if (!grow || (n = cluster_alloc(f->port)) == CHAIN_END)
                return CHAIN_END;
            *fat(f->port, f->cluster, 1) = n | CHAIN_LINK;
        }
        f->cluster = n;
        f->index++;
    }
    return s_card[f->port].first + f->cluster;
}

static int card_read(File *f, void *data, int size)
{
    int done = 0;

    if (size > f->size - f->pos)
        size = f->size > f->pos ? f->size - f->pos : 0;
    while (done < size) {
        int at = f->pos % CLUSTER, n = CLUSTER - at < size - done ? CLUSTER - at : size - done;
        uint32_t c = file_cluster(f, 0);

        if (c == CHAIN_END || s_error)
            return s_error ? s_error : MC_DAMAGED;
        memcpy((uint8_t *)data + done, (uint8_t *)card_data(f->port, c, 0) + at, n);
        f->pos += n;
        done += n;
    }
    return done;
}

static int card_write(File *f, const void *data, int size)
{
    int done = 0;

    while (done < size) {
        int at = f->pos % CLUSTER, n = CLUSTER - at < size - done ? CLUSTER - at : size - done;
        int fresh = f->pos - at >= f->size;
        uint32_t c = file_cluster(f, 1);
        uint8_t *p;

        if (c == CHAIN_END)
            return MC_FULL;
        p = card_data(f->port, c, 1);
        if (fresh)
            memset(p, 0, CLUSTER);
        memcpy(p + at, (const uint8_t *)data + done, n);
        f->pos += n;
        done += n;
        if (f->pos > f->size)
            f->size = f->pos;
    }
    return done;
}

static int card_flush(File *f)
{
    if (f->mode & O_WRITE) {
        McTime t = now();
        Entry *e = dir_entry(f->port, f->dir, f->node, 1);
        uint32_t parent, node;

        if (!e)
            return MC_NOCARD;
        e->length = f->size;
        e->cluster = f->first;
        e->mode |= ATTR_CLOSED;
        e->modified = t;
        e = dir_entry(f->port, f->dir, 0, 0); /* "." knows the folder's own entry */
        if (e) {
            parent = e->cluster;
            node = e->entry;
            dir_touch(f->port, parent, node, 0);
        }
    }
    return MC_OK;
}

static int card_list(int port, const char *folder, int *index, McDir *out)
{
    int r = card_ready(port);
    uint32_t dir, count;
    Place p;
    Entry *e;

    if (!r)
        r = place(port, folder, &p);
    if (r)
        return r;
    e = dir_entry(port, p.dir, p.node, 0);
    if (!(e->mode & ATTR_DIR))
        return MC_NOENTRY;
    dir = e->cluster;
    count = e->length;
    if (dir == 0 && *index < 2)
        *index = 2; /* the root is listed without "." and ".." */
    while ((uint32_t)*index < count && (e = dir_entry(port, dir, (*index)++, 0)) != NULL) {
        if (!(e->mode & ATTR_USED) || (e->mode & ATTR_HIDDEN && !s_hiddenToo))
            continue;
        memcpy(out->name, e->name, sizeof out->name);
        if (*index <= 2) /* "." and ".." stand for the folder and the root */
            e = *index == 1 ? dir_entry(port, p.dir, p.node, 0) : dir_entry(port, p.parentDir, p.parentNode, 0);
        if (!e)
            break;
        out->created = e->created;
        out->modified = e->modified;
        out->size = e->mode & ATTR_DIR ? 0 : e->length;
        out->mode = e->mode;
        out->unused = e->unused;
        out->attributes = e->attributes;
        out->application = 0;
        return 1;
    }
    return 0;
}

static int card_mkdir(int port, const char *path)
{
    char folder[128];
    const char *name = split(path, folder);
    int r = card_ready(port);
    uint32_t dir, more;
    Place p;
    McTime t, root;
    Entry *e;

    if (r)
        return r;
    if (!*name || place(port, path, &p) == MC_OK || place(port, folder, &p))
        return MC_NOENTRY;
    r = entry_add(port, &p, name, NEW_DIR, &dir);
    if (r < 0)
        return r;
    more = cluster_alloc(port);
    if (more == CHAIN_END)
        return MC_FULL;
    e = dir_entry(port, dir, r, 1);
    if (!e)
        return MC_NOCARD;
    e->length = 2;
    e->cluster = more;
    t = e->created;
    e = dir_entry(port, dir, 0, 0);
    root = e->created;
    p.dir = e->cluster;
    p.node = e->entry;
    e = memset(card_data(port, s_card[port].first + more, 1), 0, CLUSTER);
    e[0].mode = e[1].mode = NEW_DIR;
    e[0].created = e[0].modified = t;
    e[0].cluster = dir;
    e[0].entry = r;
    e[0].name[0] = '.';
    e[1].created = e[1].modified = root;
    e[1].cluster = p.dir;
    e[1].entry = p.node;
    memcpy(e[1].name, "..", 2);
    return MC_OK;
}

static int card_set(int port, const char *path, const McDir *from, int fields)
{
    int r = card_ready(port);
    Place p;
    Entry *e;

    if (!r)
        r = place(port, path, &p);
    if (r)
        return r;
    e = dir_entry(port, p.dir, p.node, 1);
    if (fields & 1)
        e->created = from->created;
    if (fields & 2)
        e->modified = from->modified;
    if (fields & 4 && e->mode & ATTR_DIR)
        e->mode = (e->mode & ~0x180F) | (from->mode & 0x180F);
    return MC_OK;
}

static int card_rename(int port, const char *path, const char *name)
{
    char folder[128], other[176];
    int r = card_ready(port);
    Place p;
    Entry *e;

    if (!r)
        r = place(port, path, &p);
    if (r)
        return r;
    split(path, folder);
    snprintf(other, sizeof other, "%s/%s", folder[1] ? folder : "", name);
    if (!path[1])
        return MC_NOENTRY;
    if (place(port, other, &(Place){ 0 }) == MC_OK)
        return MC_DENIED;
    e = dir_entry(port, p.dir, p.node, 1);
    memset(e->name, 0, sizeof e->name);
    memcpy(e->name, name, strnlen(name, 31));
    dir_touch(port, p.parentDir, p.parentNode, 0);
    return MC_OK;
}

/* entries that fit into the folder without another cluster */
static int card_space(int port, const char *path)
{
    int r = card_ready(port);
    uint32_t dir, count, i;
    Place p;
    Entry *e;

    if (!r)
        r = place(port, path, &p);
    if (r)
        return r;
    e = dir_entry(port, p.dir, p.node, 0);
    dir = e->cluster;
    count = e->length;
    r = count & 1;
    for (i = 0; i < count && (e = dir_entry(port, dir, i, 0)) != NULL; i++)
        r += !(e->mode & ATTR_USED);
    return r;
}

/* What MCMAN writes on a card of 8 MB: the superblock with a copy in the last block, the table of the FAT's clusters (8), the
 * FAT (9..40), the root (41). The rest is erased after that has become valid: until then the old card is there. */
static int format_image(int port, int erased)
{
    enum { TABLE = 8, FAT = 9, FIRST = 41, END = 8135, LIMIT = 8001, COPY = CARD_CLUSTERS - 8, STEP = 32 };
    Card *card = &s_card[port];
    uint8_t *raw;
    uint32_t i, k;
    Super *super;
    McTime t = now();
    int r;

    if (card->clusters != CARD_CLUSTERS) {
        host_log("memory card: only cards of 8 MB can be formatted\n");
        return MC_DENIED;
    }
    cache_drop(port);
    for (i = 0; i < 48 + 8; i++) {
        uint32_t cluster = i < 48 ? i : COPY + i - 48;
        uint32_t *data = s_cache[0].data;

        s_cache[0].port = -1;
        memset(data, 0xFF, CLUSTER);
        if (cluster == 0 || cluster == COPY) {
            super = memset(data, 0, PAGE);
            memcpy(super->magic, "Sony PS2 Memory Card Format 1.2.0.0", 35);
            super->pageSize = PAGE;
            super->clusterPages = 2;
            super->blockPages = 16;
            super->unknown = 0xFF00;
            super->clusters = CARD_CLUSTERS;
            super->first = FIRST;
            super->end = END;
            super->backup1 = 1023;
            super->backup2 = 1022;
            super->fat[0] = TABLE;
            memset(super->bad, 0xFF, sizeof super->bad);
            super->type = 2;
            super->flags = 0x2B;
            super->clusterSize = CLUSTER;
            super->fatEntries = 256;
            super->blockClusters = 8;
            super->blockMark = 0xFFFFFFFF;
            super->limit = LIMIT;
            memset(super->rest, 0xFF, sizeof super->rest);
        } else if (cluster == TABLE) {
            for (k = 0; k < FIRST - FAT; k++)
                data[k] = FAT + k;
        } else if (cluster >= FAT && cluster < FIRST) {
            for (k = 0; k < 256; k++)
                if ((cluster - FAT) * 256 + k < END)
                    data[k] = FAT_FREE;
            if (cluster == FAT)
                data[0] = CHAIN_END; /* the root */
        } else if (cluster == FIRST) {
            Entry *e = memset(data, 0, CLUSTER);

            e[0].mode = NEW_DIR;
            e[0].length = 2;
            e[0].name[0] = '.';
            e[1].mode = 0xA426;
            memcpy(e[1].name, "..", 2);
            e[0].created = e[0].modified = e[1].created = e[1].modified = t;
        }
        if (journal_write(port, cluster, data))
            return MC_NOCARD;
    }
    r = card_commit(port);
    if (r)
        return r;
    raw = erased ? 0 : malloc(STEP * RAW_CLUSTER);
    for (i = 48; raw && i < COPY; i += k) {
        int n;

        k = COPY - i < STEP ? COPY - i : STEP;
        n = k * RAW_CLUSTER;
        memset(raw, 0xFF, n);
        if (host_pwrite(card->fd, (int64_t)i * RAW_CLUSTER, raw, n) != n)
            break; /* old data in free clusters does no harm */
    }
    free(raw);
    host_sync();
    cache_drop(port);
    s_error = 0;
    card->formatted = is_image_formatted(port);
    return card->formatted ? MC_OK : MC_NOCARD;
}

static int card_format(int port) { return card_mount(port) ? MC_NOCARD : format_image(port, 0); }

static int any_open(File *f, const char *path, int mode); /* these two with the saves of other releases */
static int any_list(int port, const char *folder, int *index, McDir *out);

static const Storage s_cardStorage = {
    card_info, any_open, card_read, card_write, card_flush, card_flush, any_list, card_mkdir, card_set, card_remove, card_rename, card_space,
    card_format, card_commit, card_rollback,
};

/* ---------------------------------------------------------------- save files, savedata folders */

#define SAVE_SIZE 0x64F8
#define HD_SIZE 0x6900      /* a save of the HD Remaster: the C# version reads it, this one leaves it alone */
/* rows of the list; a file whose number is higher gets a free one. 100 bytes for each while the list is open */
enum { SLOT_LIMIT = 500, FOLDER_LIMIT = 999 /* the three digits in the name: the PSP itself has no known limit */ };
#define PLACES 16

int mc_regions;             /* the setting all_regions: the lists for loading have the saves of all releases of the game */
static int s_saving;        /* a list for saving has only the disc's own */

enum { PLAIN, IN_FOLDER, SAVEDATA };
enum { NUMBERED, CARD_NAME, FOREIGN };
typedef struct {
    int number, size;       /* number: the slot that the name asks for */
    int16_t slot;
    uint8_t kind, rank, sealed; /* sealed: with the file of the PSP's own dialog */
    uint8_t place;          /* raw: the folder in s_place; psp: the last two digits of the disc's number */
    char name[24];
} Save;

/* The saves in the order of their slots. raw: saves/SCES-50490/ffx_NNN (slot NNN - 1) or the save file with its name on a card,
 * BESCES-50490FF0906NN counted on past 090698, alone or in a folder of that name, as in the C# version (Ps2SaveSlots.cs).
 * psp: PSP/SAVEDATA/OPSP00001SCES50490NNN/BESCES-50490FF0906NN with PARAM.SFO and ICON0.PNG, and DATA.BIN from savedata.c.
 * The folder with the number 000 is the autosave: its number here is -1, it has no row for saving, and only mc_autosave writes it.
 * With mc_regions also those of other releases, which have the same layout: saves/<serial>/ with these names, for example
 * saves/SLPS-25088/BISLPS-25088FF090600. They are only read; they get the rows that the disc's own saves leave. */
static struct {
    int psp, known, scanned, free, count, room, places;
    Save *list;
} s_saves;
static char s_place[PLACES][12]; /* the folders in saves/, the first is the disc's own */

static int slot_limit(void) { return s_saves.psp ? FOLDER_LIMIT : SLOT_LIMIT; }

/* the name of a save file on a card */
static const char *card_name(char *out, int region, int number) { sprintf(out, "%sFF%06d", region_info(region)->card, 90600 + number); return out; }

/* the folder of all saves, with / at the end */
static int saves_folder(char *path, int place)
{
    const char *dir = host_dir();
    int device = strcspn(dir, "/"); /* "ms0:" of "ms0:/PSP/GAME/OPENSPIRA/" or "ms0:/PSP/GAME/a category/OPENSPIRA/" */

    if (s_saves.psp)
        return snprintf(path, PATH_SIZE, "%.*s/PSP/SAVEDATA/", device, dir);
    if (place)
        return snprintf(path, PATH_SIZE, "%s%s%s/", dir, path_dir(DIR_SAVES), s_place[place]);
    return snprintf(path, PATH_SIZE, "%s%s%s/", dir, path_dir(DIR_SAVES), region_info(ee_region)->serial);
}

/* s_line = the save file, or with 'file' another one beside it */
static const char *save_path(const Save *save, const char *file)
{
    char name[32];
    int n = saves_folder(s_line, save->place);

    n += snprintf(s_line + n, sizeof s_line - n, "%s", save->name);
    if (save->kind == IN_FOLDER)
        snprintf(s_line + n, sizeof s_line - n, "/%s", save->name);
    else if (save->kind == SAVEDATA)
        snprintf(s_line + n, sizeof s_line - n, "/%s", file ? file : card_name(name, save->place, save->number < 0 ? 0 : save->number));
    return s_line;
}

static int digits(const char *text)
{
    int n = strspn(text, "0123456789");

    return text[n] ? 0 : n;
}

static int letters(const char *text) { int n = 0; while ((text[n] | 32) >= 'a' && (text[n] | 32) <= 'z') n++; return n; }

/* "BISLPS-25088FF090600", of any release */
static int is_card_name(const char *name)
{
    return strlen(name) == 20 && letters(name) == 6 && name[6] == '-' && strspn(name + 7, "0123456789") == 5 && !strncasecmp(name + 12, "FF", 2)
        && digits(name + 14);
}

/* the slot that a name asks for; 0 = no save */
static int parse_save(Save *save, const char *name, int place)
{
    char own[32];
    const char *number;

    memset(save, 0, sizeof *save);
    save->place = place;
    save->rank = place ? FOREIGN : NUMBERED;
    if (s_saves.psp) {
        if (strncasecmp(name, "OPSP00001", 9) || !(save->place = region_find(name + 9)) || !digits(name + 18))
            return 0;
        if (save->place != ee_region)
            save->rank = FOREIGN;
        number = name + 18;
    } else if (is_card_name(name)) {
        sprintf(own, "%sFF", region_info(ee_region)->card);
        if (place || strncasecmp(name, own, 14))
            save->rank = FOREIGN;
        else
            save->rank = CARD_NAME;
        number = name + 14;
        if (save->rank == FOREIGN && strncmp(number, "09", 2)) /* another game */
            return 0;
    } else if (!strncasecmp(name, "ffx_", 4)) {
        number = name + 4;
    } else {
        return 0;
    }
    if (save->rank == FOREIGN && (!mc_regions || s_saving))
        return 0;
    if (digits(number) < 3 || digits(number) > 9 || strlen(name) >= sizeof save->name)
        return 0;
    if (number != name + 14 && digits(number) > 3 && *number == '0') /* ffx_0012 is not ffx_012 */
        return 0;
    save->number = atoi(number) - (number == name + 14 ? 90600 : 1);
    if (s_saves.psp && save->number < 0 && s_saving)
        return 0;
    strcpy(save->name, name);
    return 1;
}

static Save *save_add(const Save *save)
{
    if (s_saves.count == slot_limit()) {
        host_log("saves: only the first %d are listed\n", s_saves.count);
        return NULL;
    }
    if (s_saves.count == s_saves.room) {
        Save *more = realloc(s_saves.list, (s_saves.room + 32) * sizeof *more);

        if (!more) {
            host_log("saves: no memory for more than %d\n", s_saves.count);
            return NULL;
        }
        s_saves.list = more;
        s_saves.room += 32;
    }
    s_saves.list[s_saves.count] = *save;
    return &s_saves.list[s_saves.count++];
}

static int by_rank(const void *a, const void *b)
{
    const Save *x = a, *y = b;

    if (x->rank != y->rank)
        return x->rank - y->rank;
    if (x->number != y->number)
        return x->number < y->number ? -1 : 1;
    return x->place != y->place ? x->place - y->place : strcasecmp(x->name, y->name);
}
static int by_slot(const void *a, const void *b) { return ((const Save *)a)->slot - ((const Save *)b)->slot; }

/* A file whose number is taken or impossible gets the lowest free slot, so that no save is hidden. The disc's own come first: they have the
 * same slots with and without the others. */
static void assign_slots(void)
{
    static uint8_t taken[FOLDER_LIMIT];
    Save *list = s_saves.list;
    int i, pass, next, n = s_saves.count;

    if (n == 0)
        return;
    qsort(list, n, sizeof *list, by_rank);
    memset(taken, 0, sizeof taken);
    for (i = 0; i < n; i++)
        list[i].slot = -1;
    for (pass = 0; pass < 4; pass++)
        for (i = next = 0; i < n; i++) {
            if ((list[i].rank == FOREIGN) != pass / 2 || list[i].slot >= 0)
                continue;
            if (pass % 2) {
                while (taken[next]) /* there are as many as saves at the most */
                    next++;
                list[i].slot = next;
            } else if (list[i].number >= 0 && list[i].number < slot_limit() && !taken[list[i].number]) {
                list[i].slot = list[i].number;
            } else {
                continue;
            }
            taken[list[i].slot] = 1;
        }
    qsort(list, n, sizeof *list, by_slot);
}

static int file_size(const char *path)
{
    int fd = host_open(path, 0), size;

    if (fd < 0)
        return -1;
    size = (int)host_size(fd);
    host_close(fd);
    return size;
}

/* the PARAM.SFO of a savedata folder: what the PSP's menu shows of it */
static int write_sfo(const Save *save)
{
    enum { KEYS = 8 };
    static const struct { const char *key; uint16_t type, size; } keys[KEYS] = {
        { "CATEGORY", 0x204, 4 }, { "PARENTAL_LEVEL", 0x404, 4 }, { "SAVEDATA_DETAIL", 0x204, 1024 }, { "SAVEDATA_DIRECTORY", 0x204, 64 },
        { "SAVEDATA_FILE_LIST", 0x004, 3168 }, { "SAVEDATA_PARAMS", 0x004, 128 }, { "SAVEDATA_TITLE", 0x204, 128 }, { "TITLE", 0x204, 128 },
    };
    char title[128] = "", detail[384] = "";
    uint8_t *sfo = calloc(1, SAVE_SIZE); /* first the save, then the file, which is smaller */
    uint32_t *header = (uint32_t *)sfo;
    int fd, i, ok, key = 0x14 + KEYS * 16, data = (key + 0x74 + 3) & ~3, at = data;
    char *text;

    if (!sfo)
        return -1;
    fd = host_open(save_path(save, NULL), 0);
    if (fd >= 0) {
        if (host_pread(fd, 0, sfo, SAVE_SIZE) == SAVE_SIZE)
            port_save_text(sfo, save->number < 0 && s_saves.psp ? -1 : save->slot + 1, title, detail);
        host_close(fd);
    }
    memset(sfo, 0, SAVE_SIZE);
    header[0] = 0x46535000; /* "\0PSF" */
    header[1] = 0x101;
    header[2] = key;
    header[3] = data;
    header[4] = KEYS;
    for (i = 0; i < KEYS; i++) {
        uint16_t *index = (uint16_t *)(sfo + 0x14 + i * 16);
        int size = keys[i].size;

        text = (char *)sfo + at;
        strcpy((char *)sfo + key, keys[i].key);
        switch (i) {
        case 0: strcpy(text, "MS"); break;
        case 1: *text = 1; break;
        case 2: strcpy(text, detail); break;
        case 3: strcpy(text, save->name); break;
        case 6: strcpy(text, title); break;
        case 7: strcpy(text, SAVE_TITLE); break;
        }
        index[0] = key - header[2];
        index[1] = keys[i].type;
        *(uint32_t *)&index[2] = keys[i].type == 0x204 ? (int)strlen(text) + 1 : size;
        *(uint32_t *)&index[4] = size;
        *(uint32_t *)&index[6] = at - data;
        key += strlen(keys[i].key) + 1;
        at += size;
    }
    save_path(save, "PARAM.SFO~new");
    host_remove(s_line);
    fd = host_open(s_line, 1);
    ok = fd >= 0 && host_pwrite(fd, 0, sfo, at) == at;
    if (fd >= 0)
        host_close(fd);
    free(sfo);
    return ok ? file_commit(save_path(save, "PARAM.SFO")) : -1;
}

/* ICON0.PNG: with 'saved' the game's picture before the save screen, otherwise the program's own from its EBOOT.PBP */
static int write_icon(const Save *save, int saved)
{
    uint32_t header[10], at, n;
    int from, to, ok = 0, size;
    const void *picture = saved ? picture_icon(&size) : NULL;

    if (picture) {
        save_path(save, "ICON0.PNG~new");
        host_remove(s_line);
        to = host_open(s_line, 1);
        ok = to >= 0 && host_pwrite(to, 0, picture, size) == size;
        if (to >= 0)
            host_close(to);
        return ok ? file_commit(save_path(save, "ICON0.PNG")) : -1;
    }
    snprintf(s_line, sizeof s_line, "%sEBOOT.PBP", host_dir());
    from = host_open(s_line, 0);
    if (from < 0)
        return -1;
    save_path(save, "ICON0.PNG~new");
    host_remove(s_line);
    to = host_open(s_line, 1);
    if (to >= 0 && host_pread(from, 0, header, sizeof header) == sizeof header && header[0] == 0x50425000 && header[4] > header[3]) {
        for (at = header[3], ok = 1; ok && at < header[4]; at += n) {
            n = header[4] - at < sizeof s_raw ? header[4] - at : sizeof s_raw;
            ok = host_pread(from, at, s_raw, n) == (int)n && host_pwrite(to, at - header[3], s_raw, n) == (int)n;
        }
    }
    if (to >= 0)
        host_close(to);
    host_close(from);
    if (!ok) {
        host_remove(s_line);
        return -1;
    }
    return file_commit(save_path(save, "ICON0.PNG"));
}

/* what a cut left in a savedata folder; 0 = there is no save in it */
static int check_savedata(Save *save)
{
    char name[32];
    int sfo = 0, icon = 0, data = 0, rest = 0, d;
    HostEntry e;

    card_name(name, save->place, save->number < 0 ? 0 : save->number);
    save->size = -1;
    *strrchr(save_path(save, ""), '/') = 0;
    d = host_dir_open(s_line);
    if (d < 0)
        return 0;
    while (host_dir_next(d, &e)) {
        rest |= strchr(e.name, '~') != NULL;
        sfo |= !strcasecmp(e.name, "PARAM.SFO");
        icon |= !strcasecmp(e.name, "ICON0.PNG");
        data |= !strcasecmp(e.name, "DATA.BIN");
        if (!strcasecmp(e.name, name))
            save->size = e.size;
    }
    host_dir_close(d);
    if (rest) {
        if (file_recover(save_path(save, NULL)))
            save->size = file_size(save_path(save, NULL));
        sfo = file_recover(save_path(save, "PARAM.SFO"));
        icon = file_recover(save_path(save, "ICON0.PNG"));
    }
    save->sealed = data && sfo;
    if (save->size < 0 && save->sealed)
        return 1; /* savedata.c makes the game's file from it */
    if (save->size < 0) { /* cut before the first save was complete */
        if (sfo)
            host_remove(save_path(save, "PARAM.SFO"));
        if (icon)
            host_remove(save_path(save, "ICON0.PNG"));
        *strrchr(save_path(save, ""), '/') = 0;
        host_remove(s_line); /* only when nothing else is in it */
        return 0;
    }
    if (!sfo && write_sfo(save))
        host_log("saves: %s cannot be written\n", s_line);
    if (!icon && write_icon(save, 0))
        host_log("saves: no ICON0.PNG for %s\n", save->name);
    return 1;
}

static int by_name(const void *a, const void *b) { return strcasecmp(a, b); }

/* the folders of the other releases in saves/ */
static void find_places(void)
{
    char folder[PATH_SIZE];
    HostEntry e;
    int d;

    s_saves.places = 1;
    if (s_saves.psp || !mc_regions || s_saving)
        return;
    strcpy(s_place[0], region_info(ee_region)->serial);
    snprintf(folder, sizeof folder, "%s%s", host_dir(), path_dir(DIR_SAVES));
    d = host_dir_open(folder);
    if (d < 0)
        return;
    while (s_saves.places < PLACES && host_dir_next(d, &e))
        if (e.folder && letters(e.name) == 4 && e.name[4] == '-' && digits(e.name + 5) == 5 && strcasecmp(e.name, s_place[0]))
            strcpy(s_place[s_saves.places++], e.name);
    host_dir_close(d);
    qsort(s_place[1], s_saves.places - 1, sizeof s_place[0], by_name);
}

static void scan_folder(int place)
{
    char folder[PATH_SIZE];
    HostEntry e;
    Save save;
    int d, i, again, tries = 0, first = s_saves.count;

    saves_folder(folder, place);
    do {
        again = 0;
        s_saves.count = first;
        folder[strlen(folder) - 1] = 0;
        d = host_dir_open(folder);
        strcat(folder, "/");
        if (d < 0)
            break;
        while (!again && host_dir_next(d, &e)) {
            char *mark = strchr(e.name, '~'); /* left by a cut */

            if (mark && !e.folder && tries < 4) {
                *mark = 0;
                again = parse_save(&save, e.name, place) && save.rank != FOREIGN;
                continue;
            }
            if (!parse_save(&save, e.name, place) || (s_saves.psp ? !e.folder : e.folder && !is_card_name(e.name)))
                continue;
            save.kind = s_saves.psp ? SAVEDATA : e.folder ? IN_FOLDER : PLAIN;
            save.size = e.size;
            if (save.rank == FOREIGN && save.kind == PLAIN && save.size != SAVE_SIZE)
                continue;
            if (!save_add(&save))
                break;
        }
        host_dir_close(d);
        if (again) {
            save.kind = PLAIN;
            file_recover(save_path(&save, NULL));
        }
        tries++;
    } while (again);
    for (i = first; i < s_saves.count; i++) {
        Save *s = &s_saves.list[i];
        int good = 1;

        if (s->kind == IN_FOLDER) {
            good = s->rank == FOREIGN || file_recover(save_path(s, NULL));
            s->size = file_size(save_path(s, NULL));
            if (s->rank == FOREIGN)
                good = s->size == SAVE_SIZE;
        } else if (s->kind == SAVEDATA) {
            good = check_savedata(s);
        }
        if (!good)
            s_saves.list[i--] = s_saves.list[--s_saves.count];
    }
}

static void saves_scan(void)
{
    int i;

    s_saves.count = 0;
    find_places();
    for (i = 0; i < s_saves.places; i++)
        scan_folder(i);
    assign_slots();
    s_saves.scanned = 1;
}

static Save *save_find(int slot)
{
    int i;

    if (!s_saves.scanned)
        saves_scan();
    for (i = 0; i < s_saves.count; i++)
        if (s_saves.list[i].slot == slot)
            return &s_saves.list[i];
    return NULL;
}

/* one that may be written: the saves of other releases are never touched, a new one of the disc's own takes the row */
static Save *save_own(int slot)
{
    Save *save = save_find(slot);

    return save && save->rank != FOREIGN ? save : NULL;
}

/* "/BESCES-50490FF0906NN/file": the slot, and the file or NULL; -1 = another folder */
static int parse_path(const char *path, const char **file)
{
    char folder[32];
    int n = sprintf(folder, "/%sFF0906", region_info(ee_region)->card), count;

    count = strspn(path + n, "0123456789");
    if (strncmp(path, folder, n) || count < 2 || count > 6 || (path[n + count] && path[n + count] != '/'))
        return -1;
    *file = path[n + count] ? path + n + count + 1 : NULL;
    return atoi(path + n);
}

#define FREE_KB (FOLDER_LIMIT * 72) /* more than an empty card: the game marks a row for a new save only as long as there is room for it */

static int saves_info(int port, int *free, int *formatted)
{
    char folder[PATH_SIZE];

    if (port)
        return MC_NOCARD;
    if (!s_saves.known) {
        saves_folder(folder, 0);
        folder[strlen(folder) - 1] = 0;
        if (!s_saves.psp) { /* Saves/ first */
            char *serial = strrchr(folder, '/');

            *serial = 0;
            host_mkdir(folder);
            *serial = '/';
        }
        host_mkdir(folder);
    }
    if (!s_saves.free) {
        s_saves.free = host_free_kb() + 1;
        if (s_saves.free > FREE_KB + 1)
            s_saves.free = FREE_KB + 1;
    }
    *free = s_saves.free - 1;
    *formatted = 1;
    if (s_saves.known)
        return MC_OK;
    s_saves.known = 1;
    return MC_CHANGED;
}

static void new_path(const Save *save, char *path) { snprintf(path, PATH_SIZE, "%s~new", save_path(save, NULL)); }

static Save new_save(int slot)
{
    Save save = { .number = slot, .slot = slot, .kind = s_saves.psp ? SAVEDATA : PLAIN, .place = s_saves.psp ? ee_region : 0 };

    if (s_saves.psp)
        snprintf(save.name, sizeof save.name, "OPSP00001%s%03d", region_info(ee_region)->id, slot + 1);
    else
        snprintf(save.name, sizeof save.name, "ffx_%03d", slot + 1);
    return save;
}

static int saves_open(File *f, const char *path, int mode)
{
    char target[PATH_SIZE];
    const char *file;
    int slot = parse_path(path, &file);
    Save *old, save;

    if (f->port)
        return MC_NOCARD;
    if (slot < 0 || !file) {
        host_log("saves: %s is not kept in this mode\n", path);
        return mode & O_CREATE ? MC_DENIED : MC_NOENTRY;
    }
    old = save_find(slot);
    f->slot = slot;
    f->fd = -1;
    if (!is_save(path)) /* the icon and icon.sys */
        return mode & O_CREATE ? MC_OK : MC_NOENTRY;
    if (!(mode & O_WRITE)) {
        if (!old)
            return MC_NOENTRY;
        f->fd = host_open(save_path(old, NULL), 0);
        f->size = f->fd < 0 ? 0 : (int)host_size(f->fd);
        return f->fd < 0 ? MC_NOENTRY : MC_OK;
    }
    if (!(mode & O_CREATE)) {
        host_log("TODO_STUB saves: a part of a save cannot be changed\n");
        return MC_DENIED;
    }
    old = save_own(slot);
    if (old && old->size == HD_SIZE) {
        host_log("saves: %s belongs to the HD Remaster, not replaced\n", old->name);
        return MC_DENIED;
    }
    save = old ? *old : new_save(slot);
    if (save.kind == SAVEDATA && !old) {
        *strrchr(save_path(&save, ""), '/') = 0;
        host_mkdir(s_line);
    }
    new_path(&save, target);
    host_remove(target);
    f->fd = host_open(target, 1);
    return f->fd < 0 ? MC_FULL : MC_OK;
}

static int saves_read(File *f, void *data, int size)
{
    int n = host_pread(f->fd, f->pos, data, size);

    if (n < 0)
        return MC_NOCARD;
    f->pos += n;
    return n;
}

static int saves_write(File *f, const void *data, int size)
{
    if (f->fd >= 0 && host_pwrite(f->fd, f->pos, data, size) != size)
        return MC_FULL;
    f->pos += size;
    if (f->pos > f->size)
        f->size = f->pos;
    return size;
}

static int saves_flush(File *f) { (void)f; return MC_OK; }

static int saves_close(File *f)
{
    Save *old, save;

    if (f->fd < 0)
        return MC_OK;
    host_close(f->fd);
    f->fd = -1;
    if (!(f->mode & O_WRITE))
        return MC_OK;
    old = save_own(f->slot);
    save = old ? *old : new_save(f->slot);
    save.size = f->size;
    if (save.kind == SAVEDATA) {
        host_remove(save_path(&save, "DATA.BIN")); /* an older copy */
        host_remove(save_path(&save, "PARAM.SFO")); /* it is made again when a cut comes now */
        save.sealed = 0;
    }
    if (file_commit(save_path(&save, NULL)))
        return MC_FULL;
    if (save.kind == SAVEDATA) {
        if (write_sfo(&save))
            host_log("saves: %s cannot be written\n", s_line);
        if (write_icon(&save, 1))
            host_log("saves: no ICON0.PNG for %s\n", save.name);
        host_sync();
    }
    if (old)
        *old = save;
    else
        s_saves.scanned = 0;
    s_saves.free = 0;
    return MC_OK;
}

/* data: SAVE_SIZE bytes. What a cut leaves is the old one or the new one, see check_savedata */
static int autosave(const void *data)
{
    Save save = { .number = -1, .slot = -1, .kind = SAVEDATA, .place = ee_region, .size = SAVE_SIZE };
    char target[PATH_SIZE];
    int fd, good;

    snprintf(save.name, sizeof save.name, "OPSP00001%s000", region_info(ee_region)->id);
    saves_folder(target, 0);
    target[strlen(target) - 1] = 0;
    host_mkdir(target);
    *strrchr(save_path(&save, ""), '/') = 0;
    host_mkdir(s_line);
    new_path(&save, target);
    host_remove(target);
    fd = host_open(target, 1);
    if (fd < 0)
        return MC_FULL;
    good = host_pwrite(fd, 0, data, SAVE_SIZE) == SAVE_SIZE;
    host_close(fd);
    if (!good) {
        host_remove(target);
        return MC_FULL;
    }
    host_remove(save_path(&save, "DATA.BIN"));
    host_remove(save_path(&save, "PARAM.SFO"));
    good = !file_commit(save_path(&save, NULL)) && !write_sfo(&save);
    if (write_icon(&save, 1))
        host_log("saves: no ICON0.PNG for %s\n", save.name);
    host_sync();
    s_saves.scanned = s_saves.free = 0;
    return good ? MC_OK : MC_FULL;
}

/* a write failed: the new file goes, the old one stays */
static void saves_rollback(int port)
{
    int i;

    (void)port;
    for (i = 0; i < FILES; i++)
        if (s_file[i].mode & O_WRITE && s_file[i].port == 0) {
            char target[PATH_SIZE];
            Save *old = save_own(s_file[i].slot), save = old ? *old : new_save(s_file[i].slot);

            if (s_file[i].fd >= 0)
                host_close(s_file[i].fd);
            new_path(&save, target);
            host_remove(target);
            if (save.kind == SAVEDATA && !old) {
                *strrchr(save_path(&save, ""), '/') = 0;
                host_remove(s_line);
            }
            s_file[i].mode = 0;
        }
    s_saves.free = 0;
}

static int saves_list(int port, const char *folder, int *index, McDir *out)
{
    const char *file;
    int slot;
    Save *save;

    if (port)
        return MC_NOCARD;
    if (!folder[1]) {
        if (*index == 0)
            saves_scan();
        if (*index >= s_saves.count)
            return 0; /* saves_scan has made them all rows below the limit */
        out->mode = NEW_DIR;
        sprintf(out->name, "%sFF0906%02d", region_info(ee_region)->card, s_saves.list[(*index)++].slot);
        return 1;
    }
    slot = parse_path(folder, &file);
    save = slot < 0 || file ? NULL : save_find(slot);
    if (!save)
        return MC_NOENTRY;
    if (*index > 2)
        return 0;
    out->mode = *index < 2 ? NEW_DIR : NEW_FILE | ATTR_CLOSED;
    out->size = *index < 2 ? 0 : save->size;
    strcpy(out->name, *index == 0 ? "." : *index == 1 ? ".." : folder + 1);
    ++*index;
    return 1;
}

static int saves_mkdir(int port, const char *path)
{
    const char *file;
    int slot = parse_path(path, &file);

    if (port)
        return MC_NOCARD;
    if (slot < 0 || file) {
        host_log("saves: %s is not kept in this mode\n", path);
        return MC_DENIED;
    }
    return save_own(slot) ? MC_NOENTRY : MC_OK; /* it comes with the save */
}

static int saves_remove(int port, const char *path)
{
    const char *file;
    int slot = parse_path(path, &file);
    Save *save = port || slot < 0 ? NULL : save_own(slot);

    if (!save || (file && !is_save(path)))
        return MC_NOENTRY;
    if (!file)
        return MC_NOTEMPTY;
    if (host_remove(save_path(save, NULL)) < 0)
        return MC_DENIED;
    if (save->kind == SAVEDATA) {
        host_remove(save_path(save, "PARAM.SFO"));
        host_remove(save_path(save, "ICON0.PNG"));
        host_remove(save_path(save, "DATA.BIN"));
    }
    if (save->kind != PLAIN) {
        *strrchr(save_path(save, ""), '/') = 0;
        host_remove(s_line);
    }
    s_saves.scanned = s_saves.free = 0;
    return MC_OK;
}

/* the game does not use these */
static int saves_no(void) { host_log("TODO_STUB saves: command only on a card image\n"); return MC_DENIED; }
static int saves_set(int port, const char *path, const McDir *from, int fields) { (void)port, (void)path, (void)from, (void)fields; return saves_no(); }
static int saves_rename(int port, const char *path, const char *name) { (void)port, (void)path, (void)name; return saves_no(); }
static int saves_space(int port, const char *path) { (void)port, (void)path; return saves_no(); }
static int saves_format(int port) { (void)port; return saves_no(); }
static int saves_commit(int port) { (void)port; return MC_OK; }

static const Storage s_filesStorage = {
    saves_info, saves_open, saves_read, saves_write, saves_flush, saves_close, saves_list, saves_mkdir, saves_set, saves_remove,
    saves_rename, saves_space, saves_format, saves_commit, saves_rollback,
};

/* ---------------------------------------------------------------- a card with saves of other releases */

/* With mc_regions a list for loading has them in the rows that the disc's own leave: the game sees its own names, both have 20 letters. */
enum { CARD_ROWS = 99, GUEST = 0x10000 };
typedef struct { int port, count; struct { uint8_t slot; char name[21]; } one[CARD_ROWS]; } Guests;
static Guests *s_guests;

static void guests_find(int port)
{
    uint8_t taken[CARD_ROWS] = { 0 };
    char own[32];
    int index = 0, i, n, pass, slot, next = 0;
    McDir e;

    if (!s_guests)
        s_guests = malloc(sizeof *s_guests);
    if (!s_guests)
        return;
    s_guests->port = port;
    s_guests->count = 0;
    sprintf(own, "%sFF", region_info(ee_region)->card);
    while (memset(&e, 0, sizeof e), card_list(port, "/", &index, &e) > 0) {
        e.name[31] = 0;
        if (!(e.mode & ATTR_DIR) || !is_card_name(e.name) || strncmp(e.name + 14, "0906", 4))
            continue;
        slot = atoi(e.name + 18);
        if (!strncmp(e.name, own, 14) && slot < CARD_ROWS) {
            taken[slot] = 1;
        } else if (s_guests->count < CARD_ROWS) {
            s_guests->one[s_guests->count].slot = CARD_ROWS;
            strcpy(s_guests->one[s_guests->count++].name, e.name);
        }
    }
    for (pass = 0; pass < 2; pass++)
        for (i = 0; i < s_guests->count; i++) {
            slot = atoi(s_guests->one[i].name + 18);
            if (s_guests->one[i].slot < CARD_ROWS)
                continue;
            if (pass) {
                while (next < CARD_ROWS && taken[next])
                    next++;
                slot = next;
            }
            if (slot < CARD_ROWS && !taken[slot])
                taken[s_guests->one[i].slot = slot] = 1;
        }
    for (i = n = 0; i < s_guests->count; i++)
        if (s_guests->one[i].slot < CARD_ROWS)
            s_guests->one[n++] = s_guests->one[i];
    if (n < s_guests->count)
        host_log("saves: no row for %d of the card's saves\n", s_guests->count - n);
    s_guests->count = n;
}

/* the save behind a row: its number in s_guests, and in 'real' the path with its name; -1 = the path is meant as it is */
static int guest(int port, const char *path, char *real)
{
    char own[32];
    int i;

    if (!s_guests || !mc_regions || s_saving || s_guests->port != port)
        return -1;
    for (i = 0; i < s_guests->count; i++) {
        char *at = real;

        card_name(own, ee_region, s_guests->one[i].slot);
        if (strncmp(path + 1, own, 20) || (path[21] && path[21] != '/'))
            continue;
        strcpy(real, path);
        while ((at = strstr(at, own)) != NULL)
            memcpy(at, s_guests->one[i].name, 20);
        return i;
    }
    return -1;
}

static int any_open(File *f, const char *path, int mode)
{
    char real[128];

    return card_open(f, !(mode & (O_WRITE | O_CREATE)) && guest(f->port, path, real) >= 0 ? real : path, mode);
}

static int any_list(int port, const char *folder, int *index, McDir *out)
{
    char real[128], own[32];
    int i, r;

    if (folder[1]) {
        i = guest(port, folder, real);
        r = card_list(port, i < 0 ? folder : real, index, out);
        if (r > 0 && i >= 0 && !strncmp(out->name, s_guests->one[i].name, sizeof out->name))
            strcpy(out->name, card_name(own, ee_region, s_guests->one[i].slot));
        return r;
    }
    r = *index < GUEST ? card_list(port, folder, index, out) : 0;
    if (r || !mc_regions || s_saving)
        return r;
    if (*index < GUEST) {
        guests_find(port);
        *index = GUEST;
    }
    if (!s_guests || *index - GUEST >= s_guests->count)
        return 0;
    out->mode = NEW_DIR;
    strcpy(out->name, card_name(own, ee_region, s_guests->one[(*index)++ - GUEST].slot));
    return 1;
}

/* ---------------------------------------------------------------- the library's commands */

enum { INFO = 1, OPEN, CLOSE, SEEK, READ, WRITE, FLUSH = 10, MKDIR, CHDIR, GETDIR, SET, DELETE, FORMAT, SPACE = 18, RENAME, AUTOSAVE /* not of the library */ };

static const Storage *s_storage;
static struct {
    volatile int busy;
    int command, result, sema;
    int port, slot, fd, number, size;
    uint32_t *type, *free, *formatted;
    void *data;
    char path[128], text[32];
    McDir set;
} s_job;
static char s_folder[2][128] = { "/", "/" };                         /* the current one of each port */
static struct { char folder[128], pattern[128]; int port, index; } s_listing; /* the last sceMcGetDir */

static int matches(const char *name, const char *pattern)
{
    for (; *pattern; name++, pattern++) {
        if (*pattern == '*') {
            while (*++pattern == '*') {}
            do {
                if (matches(name, pattern))
                    return 1;
            } while (*name++);
            return 0;
        }
        if (!*name || (*pattern != '?' && *pattern != *name))
            return 0;
    }
    return !*name;
}

static int get_dir(void)
{
    McDir *out = s_job.data;
    int n = 0, r;

    if (s_job.number == 0) {
        strcpy(s_listing.pattern, split(s_job.path, s_listing.folder));
        s_listing.port = s_job.port;
        s_listing.index = 0;
    }
    while (n < s_job.size) {
        McDir entry;

        memset(&entry, 0, sizeof entry);
        r = s_storage->list(s_listing.port, s_listing.folder, &s_listing.index, &entry);
        if (r < 0)
            return r;
        if (r == 0)
            break;
        if (matches(entry.name, s_listing.pattern))
            out[n++] = entry;
    }
    return n;
}

static int execute(void)
{
    const Storage *s = s_storage;
    int command = s_job.command, port = s_job.port, r = MC_OK, i, whole = 0;
    File *f = NULL;

    s_error = 0;
    if (command == AUTOSAVE)
        return autosave(s_job.data);
    if (command >= CLOSE && command <= FLUSH) {
        if (s_job.fd < 0 || s_job.fd >= FILES || !s_file[s_job.fd].mode)
            return MC_DENIED;
        f = &s_file[s_job.fd];
        port = f->port;
    } else if (port < 0 || port > 1 || s_job.slot != 0) {
        return MC_NOCARD;
    }
    /* commands that cannot belong to an unfinished save */
    if (command < OPEN || command > GETDIR || command == CHDIR)
        r = s->commit(port);
    if (r == MC_OK)
        r = s->commit(!port);
    if (r != MC_OK) {
        s->rollback(port);
        return r;
    }
    switch (command) {
    case INFO: {
        int free = 0, formatted = 0;

        r = s->info(port, &free, &formatted);
        if (s_job.type)
            *s_job.type = r == MC_NOCARD ? 0 : 2; /* a PS2 card */
        if (s_job.free)
            *s_job.free = free;
        if (s_job.formatted)
            *s_job.formatted = formatted;
        return r;
    }
    case OPEN:
        if (strpbrk(s_job.path, "?*") || !s_job.path[1])
            return MC_NOENTRY;
        for (i = 0; i < FILES && s_file[i].mode; i++) {}
        if (i == FILES)
            return MC_HANDLES;
        memset(&s_file[i], 0, sizeof s_file[i]);
        s_file[i].port = port;
        r = s->open(&s_file[i], s_job.path, s_job.number);
        if (r == MC_OK) {
            s_file[i].mode = s_job.number;
            s_file[i].commit = is_save(s_job.path) && s_job.number & O_WRITE;
            r = i;
        }
        break;
    case CLOSE:
        whole = f->commit;
        r = s->close(f);
        if (r >= 0)
            f->mode = 0;
        break;
    case SEEK:
        i = s_job.number + (s_job.size == 1 ? f->pos : s_job.size == 2 ? f->size : 0);
        r = f->pos = i < 0 ? 0 : i;
        break;
    case READ:
        r = f->mode & O_READ ? s->read(f, s_job.data, s_job.size) : MC_DENIED;
        break;
    case WRITE:
        if (!(f->mode & O_WRITE))
            return MC_DENIED;
        r = s->write(f, s_job.data, s_job.size);
        break;
    case FLUSH:
        r = s->flush(f);
        break;
    case MKDIR:
        r = strpbrk(s_job.path, "?*") || !s_job.path[1] ? MC_NOENTRY : s->mkdir(port, s_job.path);
        break;
    case CHDIR: {
        McDir entry;

        i = 0;
        r = s->list(port, s_job.path, &i, &entry);
        if (r < 0)
            break;
        r = MC_OK;
        strcpy(s_folder[port], s_job.path);
        if (s_job.data)
            strcpy(s_job.data, s_job.path);
        break;
    }
    case GETDIR:
        r = get_dir();
        break;
    case SET:
        r = s->set(port, s_job.path, &s_job.set, s_job.number);
        break;
    case DELETE:
        r = s->remove(port, s_job.path);
        break;
    case FORMAT:
        r = s->format(port);
        break;
    case SPACE:
        r = s->space(port, s_job.path);
        break;
    case RENAME:
        r = !*s_job.text || strpbrk(s_job.text, "/?*") || !strcmp(s_job.text, ".") || !strcmp(s_job.text, "..")
            ? MC_NOENTRY : s->rename(port, s_job.path, s_job.text);
        break;
    }
    if (s_error == 0 && r >= 0 && (whole || command > GETDIR)) {
        i = s->commit(port);
        if (i != MC_OK)
            r = s_error = i;
    }
    if (s_error == MC_DAMAGED && (command == READ || command == GETDIR || command == CHDIR || command == SPACE))
        return s_error;
    if (s_error || r == MC_FULL || (r < 0 && command == CLOSE)) { /* the old state stays */
        s->rollback(port);
        if (r >= 0)
            r = s_error ? s_error : MC_NOCARD;
    }
    return r;
}

static void worker(void *unused)
{
    (void)unused;
    for (;;) {
        host_sema_wait(s_job.sema);
        s_job.result = execute();
        s_job.busy = 0;
    }
}

int sceMcInit(void)
{
    const char *mode = config_get("save_mode", "card");

    if (s_storage)
        return 0;
    s_card[0].fd = s_card[1].fd = -1;
    cache_drop(0);
    s_saves.psp = !strcmp(mode, "psp");
    if (strcmp(mode, "card") && strcmp(mode, "raw") && strcmp(mode, "psp"))
        host_log("settings: save_mode=%s is unknown, a card image is used\n", mode);
    s_storage = s_saves.psp || !strcmp(mode, "raw") ? &s_filesStorage : &s_cardStorage;
    s_job.sema = host_sema_create(0, 1);
    host_thread_start(host_thread_create(worker, 0x10, 0x3000, "memory card"), NULL);
    return 0;
}

/* ---------------------------------------------------------------- for the launcher, before the game starts */

int mc_cards(char (*names)[MC_CARD_NAME], int most)
{
    char folder[PATH_SIZE];
    HostEntry e;
    int d, n = 0;

    snprintf(folder, sizeof folder, "%s%s", host_dir(), path_dir(DIR_CARDS));
    d = host_dir_open(folder);
    while (d >= 0 && n < most && host_dir_next(d, &e)) {
        int length = strlen(e.name);

        if (!e.folder && length > 4 && length < MC_CARD_NAME && !strcasecmp(e.name + length - 4, ".ps2") && e.size >= CARD_CLUSTERS * RAW_CLUSTER
            && e.size % RAW_CLUSTER == 0)
            strcpy(names[n++], e.name);
    }
    if (d >= 0)
        host_dir_close(d);
    qsort(names, n, sizeof *names, by_name);
    return n;
}

int mc_card_new(char *name)
{
    Card *card = &s_card[0];
    int n, there = 1, done;

    if (s_storage)
        return -1; /* the game has its cards already */
    s_image[0] = name;
    for (n = 1; n < 1000 && there; n++) {
        snprintf(name, MC_CARD_NAME, "Mcd%03d.ps2", n);
        there = host_changed(image_path(0, "")) != -1 || host_changed(image_path(0, "~journal")) != -1; /* a journal alone: of a card that was moved */
    }
    memset(card, 0, sizeof *card);
    card->fd = -1;
    cache_drop(0);
    s_error = 0;
    done = !there && !card_mount(0) && card->made && card->formatted && !s_error;
    card_eject(0);
    if (!done && card->made) {
        host_remove(image_path(0, "~journal"));
        host_remove(image_path(0, ""));
    }
    s_image[0] = NULL;
    s_error = 0;
    return done ? 0 : -1;
}

void mc_shutdown(void) /* the running command ends; the program does */
{
    int i;

    for (i = 0; s_job.busy && i < 300; i++)
        host_delay(10000);
}

/* the autosave runs beside the game: 1 = it is not done yet */
static int autosave_runs(int wait)
{
    if (s_job.command != AUTOSAVE)
        return 0;
    while (wait && s_job.busy)
        host_delay(500);
    if (s_job.busy)
        return 1;
    host_log("autosave: %s\n", s_job.result ? "not written, is the memory stick full?" : "written");
    free(s_job.data);
    s_job.data = NULL;
    s_job.command = 0;
    return 0;
}

int mc_autosaving(void) { return autosave_runs(0); }

/* 0 = the command can be filled in. As in libmc the last one must have been fetched with sceMcSync. */
static int begin(int command)
{
    if (!s_storage)
        return -100;
    autosave_runs(1);
    if (s_job.command)
        return MC_BUSY;
    s_job.command = command;
    return 0;
}

static int run(void)
{
    s_job.busy = 1;
    host_sema_signal(s_job.sema);
    return 0;
}

/* a command with a path, which becomes an absolute one without "." and ".." */
static int begin_path(int command, int port, int slot, const char *name)
{
    int r = begin(command);
    char *to = s_job.path;

    if (r)
        return r;
    if (!name || !*name) {
        s_job.command = 0;
        return MC_BADNAME;
    }
    s_job.port = port;
    s_job.slot = slot;
    if (*name != '/' && (port == 0 || port == 1) && s_folder[port][1])
        to = stpcpy(to, s_folder[port]);
    while (*name) {
        size_t n;

        name += strspn(name, "/");
        n = strcspn(name, "/");
        if (n == 2 && name[0] == '.' && name[1] == '.') {
            while (to > s_job.path && *--to != '/') {}
        } else if (n && !(n == 1 && *name == '.')) {
            if (to + n + 2 > s_job.path + sizeof s_job.path) {
                host_log("memory card: path too long\n");
                break;
            }
            *to++ = '/';
            memcpy(to, name, n);
            to += n;
        }
        name += n;
    }
    if (to == s_job.path)
        *to++ = '/';
    *to = 0;
    return 0;
}

int sceMcSync(int mode, int *command, int *result)
{
    if (!s_job.command || s_job.command == AUTOSAVE)
        return -1;
    while (mode == 0 && s_job.busy)
        host_delay(500);
    if (command)
        *command = s_job.command;
    if (s_job.busy)
        return 0;
    if (result)
        *result = s_job.result;
    s_job.command = 0;
    return 1;
}

int sceMcGetInfo(int port, int slot, uint32_t *type, uint32_t *free, uint32_t *format)
{
    int r = begin(INFO);

    if (r)
        return r;
    s_job.port = port;
    s_job.slot = slot;
    s_job.type = type;
    s_job.free = free;
    s_job.formatted = format;
    return run();
}

int sceMcOpen(int port, int slot, const char *name, int mode)
{
    int r = begin_path(OPEN, port, slot, name);

    s_job.number = r ? s_job.number : mode;
    return r ? r : run();
}

int sceMcMkdir(int port, int slot, const char *name)
{
    int r = begin_path(MKDIR, port, slot, name);

    return r ? r : run();
}

int sceMcDelete(int port, int slot, const char *name)
{
    int r = begin_path(DELETE, port, slot, name);

    return r ? r : run();
}

int sceMcGetEntSpace(int port, int slot, const char *path)
{
    int r = begin_path(SPACE, port, slot, path);

    return r ? r : run();
}

int sceMcChdir(int port, int slot, const char *name, char *current)
{
    int r = begin_path(CHDIR, port, slot, name);

    if (r)
        return r;
    s_job.data = current;
    return run();
}

int sceMcGetDir(int port, int slot, const char *name, int next, int max, McDir *table)
{
    int r = begin_path(GETDIR, port, slot, name);

    if (r)
        return r;
    s_job.number = next;
    s_job.size = max;
    s_job.data = table;
    return run();
}

int sceMcSetFileInfo(int port, int slot, const char *name, const McDir *info, uint32_t fields)
{
    int r = begin_path(SET, port, slot, name);

    if (r)
        return r;
    s_job.set = *info;
    s_job.number = fields & 7;
    return run();
}

int sceMcRename(int port, int slot, const char *from, const char *to)
{
    int r = to ? begin_path(RENAME, port, slot, from) : MC_BADNAME;

    if (r)
        return r;
    snprintf(s_job.text, sizeof s_job.text, "%s", to);
    return run();
}

int sceMcFormat(int port, int slot)
{
    int r = begin(FORMAT);

    if (r)
        return r;
    s_job.port = port;
    s_job.slot = slot;
    return run();
}

static int file_command(int command, int fd, void *data, int size, int number)
{
    int r = begin(command);

    if (r)
        return r;
    s_job.fd = fd;
    s_job.data = data;
    s_job.size = size;
    s_job.number = number;
    return run();
}

int sceMcClose(int fd) { return file_command(CLOSE, fd, NULL, 0, 0); }
int sceMcFlush(int fd) { return file_command(FLUSH, fd, NULL, 0, 0); }
int sceMcRead(int fd, void *data, int size) { return file_command(READ, fd, data, size, 0); }
int sceMcWrite(int fd, void *data, int size) { return file_command(WRITE, fd, data, size, 0); }
int sceMcSeek(int fd, int offset, int origin) { return file_command(SEEK, fd, NULL, origin, offset); }

/* ---------------------------------------------------------------- the list of the save screen */

int mc_slots = CARD_ROWS, mc_scan_slot;
unsigned char mc_slot_state[FOLDER_LIMIT], mc_slot_kb[FOLDER_LIMIT];
static unsigned char s_slotUsed[FOLDER_LIMIT];
static unsigned char (*s_head)[0x40]; /* what the list shows of a save: only as long as the list is open */
static int s_heads, s_away;

void *mc_slot_head(int slot)
{
    static unsigned char none[0x40];

    slot = slot < 0 ? 0 : slot < mc_slots ? slot : mc_slots - 1;
    if (slot >= s_heads) {
        int n = (slot + 32) & ~31;
        void *more = realloc(s_head, n * sizeof *s_head);

        if (!more) {
            host_log("saves: no memory for %d rows\n", n);
            return memset(none, 0, sizeof none);
        }
        s_head = more;
        memset(s_head[s_heads], 0, (n - s_heads) * sizeof *s_head);
        s_heads = n;
    }
    return s_head[slot];
}

int mc_slot_saved(int slot)
{
    if (s_storage == &s_filesStorage && slot + 2 > mc_slots)
        mc_slots = slot + 2 < slot_limit() ? slot + 2 : slot_limit(); /* a free row after the last save */
    return mc_slots;
}

void mc_slots_clear(int saving)
{
    s_saving = saving;
    s_away = 0;
    mc_slots = CARD_ROWS;
    memset(s_slotUsed, 0, sizeof s_slotUsed);
}

void mc_slot_mark(const char *name)
{
    int prefix = strlen("BESCES-50490FF0906"), slot;

    if ((int)strlen(name) < prefix + 2 || !digits(name + prefix) || (s_storage == &s_cardStorage && name[prefix + 2]))
        return;
    slot = atoi(name + prefix);
    if (slot < mc_slot_saved(slot))
        s_slotUsed[slot] = 1;
}

int mc_slot_used(int slot) { return slot < mc_slots && s_slotUsed[slot]; }

int mc_slot_read(int slot)
{
    unsigned char *head = mc_slot_head(slot);
    Save *save;
    int fd, good;

    if (s_storage != &s_filesStorage || s_job.busy || !(save = save_find(slot)))
        return 0;
    if (save->size != SAVE_SIZE)
        return 2;
    fd = host_open(save_path(save, NULL), 0);
    if (fd < 0)
        return 2;
    good = host_pread(fd, 0, head, sizeof *s_head) == sizeof *s_head && head[0x1D] == 1;
    host_close(fd);
    return good ? 1 : 2;
}

int mc_slot_file(int slot, void *data, int size)
{
    Save *save;
    int fd, good;

    if (s_storage != &s_filesStorage || s_job.busy)
        return -1;
    if (s_saving) /* the player's last list was one for saving */
        s_saving = s_saves.scanned = 0;
    save = save_find(slot);
    fd = save && save->size == size ? host_open(save_path(save, NULL), 0) : -1;
    if (fd < 0)
        return -1;
    good = host_pread(fd, 0, data, size) == size;
    host_close(fd);
    return good ? 0 : -1;
}

void mc_slots_done(void) { s_away = 60; }

void mc_step(void) /* the windows of the list close first */
{
    if (autosave_runs(0))
        return;
    if (!s_away || s_job.busy || --s_away)
        return;
    free(s_head);
    free(s_saves.list);
    free(s_guests);
    s_head = NULL;
    s_saves.list = NULL;
    s_guests = NULL;
    s_heads = s_saves.count = s_saves.room = s_saves.scanned = 0;
}

/* ---------------------------------------------------------------- for savedata.c */

static void folder_of(McFolder *f, const Save *save)
{
    f->slot = save->slot;
    f->own = save->size >= 0;
    f->sealed = save->sealed;
    snprintf(f->name, sizeof f->name, "%s", save->name + strlen("OPSP00001"));
}

int mc_folders(McFolder **list, int saving)
{
    int i, n = 0;

    if (s_storage != &s_filesStorage || !s_saves.psp)
        return -1;
    s_saving = saving;
    s_away = 0;
    saves_scan();
    *list = malloc((s_saves.count + 1) * sizeof **list);
    for (i = 0; *list && i < s_saves.count; i++)
        if (s_saves.list[i].size == SAVE_SIZE || s_saves.list[i].size < 0) /* not those of the HD Remaster */
            folder_of(&(*list)[n++], &s_saves.list[i]);
    for (i = 1; *list && i < n; i++) /* the autosave comes first */
        if (!strcmp((*list)[i].name + strlen("SCES50490"), "000")) {
            const McFolder first = (*list)[i];

            memmove(*list + 1, *list, i * sizeof **list);
            (*list)[0] = first;
        }
    return n;
}

int mc_autosave(void *data)
{
    if (s_storage != &s_filesStorage || !s_saves.psp || s_job.command || s_away)
        return -1;
    s_job.command = AUTOSAVE;
    s_job.data = data;
    return run();
}

int mc_folder_new(McFolder *f)
{
    int slot = 0;
    Save save;

    while (save_own(slot))
        slot++;
    if (slot == FOLDER_LIMIT)
        return 0;
    save = new_save(slot);
    save.size = -1;
    save.sealed = 0;
    folder_of(f, &save);
    return 1;
}

const char *mc_folder_file(const McFolder *f, const char *file)
{
    Save save = { .kind = SAVEDATA, .place = (f->name[7] - '0') << 4 | (f->name[8] - '0'), .number = atoi(f->name + 9) - 1 };

    snprintf(save.name, sizeof save.name, "OPSP00001%.14s", f->name);
    return save_path(&save, file);
}

int mc_folder_read(const McFolder *f, void *data, int size)
{
    int fd = host_open(mc_folder_file(f, NULL), 0), good;

    if (fd < 0)
        return -1;
    good = host_size(fd) == size && host_pread(fd, 0, data, size) == size;
    host_close(fd);
    return good ? 0 : -1;
}

int mc_folder_write(const McFolder *f, const void *data, int size)
{
    char target[PATH_SIZE];
    int fd, good;

    snprintf(target, sizeof target, "%s~new", mc_folder_file(f, NULL));
    host_remove(target);
    fd = host_open(target, 1);
    if (fd < 0)
        return -1;
    good = host_pwrite(fd, 0, data, size) == size;
    host_close(fd);
    if (!good) {
        host_remove(target);
        return -1;
    }
    good = !file_commit(mc_folder_file(f, NULL));
    host_sync();
    s_saves.scanned = s_saves.free = 0;
    return good ? 0 : -1;
}

#include "mc_tools.h"
