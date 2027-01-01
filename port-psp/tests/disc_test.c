/* Host test of src/disc.c (the real file, compiled for the PC), on Linux or WSL: make test-disc [ISO=<image> DATA=<folder of INDEX.TXT>]
 *   disc_test data <image> <folder with INDEX.TXT/>          the same, for the files of ffxprep.exe (tests/gamedata_check.py compares their list)
 *   disc_test faults <empty temporary folder/>               small artificial images with every fault that must be noticed */
#include "disc.h"
#include "host.h"
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#define SECTOR 2048

static int s_checks, s_failed;
static int s_reads, s_cut;       /* calls of host_pread; > 0: the n-th one from now comes back short */

#define CHECK(ok, ...) do { s_checks++; if (!(ok)) { s_failed++; printf("FAILED line %d: ", __LINE__); printf(__VA_ARGS__); puts(""); } } while (0)

/* ---------------------------------------------------------------- the host layer */

int host_open(const char *path, int write) { return open(path, write ? O_RDWR | O_CREAT : O_RDONLY, 0666); }
void host_close(int fd) { close(fd); }
int64_t host_size(int fd) { return lseek(fd, 0, SEEK_END); }

int host_pread(int fd, int64_t pos, void *buf, int size)
{
    int done = 0;

    s_reads++;
    if (s_cut && --s_cut == 0)
        size /= 2;
    while (done < size) {
        ssize_t n = pread(fd, (char *)buf + done, size - done, pos + done);

        if (n <= 0)
            break;
        done += n;
    }
    return done;
}

uint32_t host_time_us(void) { return 0; }

void host_log(const char *format, ...) { (void)format; }

/* ---------------------------------------------------------------- names */

static int s_image;
static unsigned char *s_a, *s_b;
#define BIG (8 << 20)

static void find(const char *path, uint32_t sector, uint32_t size)
{
    uint32_t s = 0, n = 0;
    int r = disc_find(path, &s, &n);

    CHECK(!r && s == sector && n == size, "%s: %d, sector %u size %u, not %u %u", path, r, s, n, sector, size);
}

static void not_found(const char *path)
{
    uint32_t s, n;
    int before = s_reads, r;

    s_reads = 0;
    r = disc_find(path, &s, &n);
    CHECK(r == DISC_NOT_FOUND && s_reads < 200, "%s: %d after %d reads", path, r, s_reads);
    s_reads += before;
}

/* ---------------------------------------------------------------- faults, with artificial images */

#define IMAGE ((3 << 20) + 300 * SECTOR)
static uint8_t s_art[IMAGE];
static char s_dir[200], s_index[4000];

static void put32(uint8_t *p, uint32_t v) { p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24; }

static uint8_t *record(uint8_t *r, const char *name, int length, uint32_t sector, uint32_t size, int folder)
{
    memset(r, 0, 34 + length);
    r[0] = (33 + length + 1) & ~1;
    put32(r + 2, sector);
    put32(r + 10, size);
    r[25] = folder ? 2 : 0;
    r[32] = length;
    memcpy(r + 33, name, length);
    return r + r[0];
}

/* noise with a volume descriptor, a root folder of 700 bytes (as on the game's disc, no full sector) and a folder of three sectors */
static void make_image(void)
{
    uint8_t *p, *q;
    char name[32];
    unsigned i, seed = 1;

    for (i = 0; i < sizeof s_art; i++)
        s_art[i] = (seed = seed * 1103515245 + 12345) >> 16;
    p = s_art + 16 * SECTOR;
    memset(p, 0, SECTOR);
    memcpy(p, "\1CD001\1", 7);
    put32(p + 80, IMAGE / SECTOR);
    record(p + 156, "\0", 1, 20, 700, 1);
    p = s_art + 20 * SECTOR;
    memset(p, 0, SECTOR);
    p = record(p, "\0", 1, 20, 700, 1);
    p = record(p, "\1", 1, 20, 700, 1);
    p = record(p, "SYSTEM.CNF;1", 12, 30, 56, 0);
    p = record(p, "DATA", 4, 21, 3 * SECTOR, 1);
    record(p, "LAST.BIN;1", 10, IMAGE / SECTOR - 1, 2000, 0);
    memset(s_art + 21 * SECTOR, 0, 3 * SECTOR);
    q = s_art + 21 * SECTOR;
    for (i = 0; i < 120; i++) {
        int n = snprintf(name, sizeof name, "FILE%03u.BIN;1", i);

        if (i % 40 == 0)
            q = s_art + (21 + i / 40) * SECTOR;
        q = record(q, name, n, 400 + i * 10, 100 + i, 0);
    }
}

static const char *in_dir(const char *name)
{
    static char path[300];

    snprintf(path, sizeof path, "%s%s", s_dir, name);
    return path;
}

static void save(const char *name, const void *data, int size)
{
    FILE *f = fopen(in_dir(name), "wb");

    CHECK(f && (int)fwrite(data, 1, size, f) == size, "%s: cannot be written", name);
    if (f)
        fclose(f);
}

static uint32_t crc(uint32_t c, const uint8_t *p, int n) /* bit by bit, as the PNG specification says */
{
    int k;

    for (c = ~c; n--; p++)
        for (c ^= *p, k = 0; k < 8; k++)
            c = c & 1 ? c >> 1 ^ 0xEDB88320 : c >> 1;
    return ~c;
}

static int open_files(void)
{
    int i, n = 0;

    for (i = 0; i < 64; i++)
        n += fcntl(i, F_GETFD) >= 0;
    return n;
}

static int opened(void)
{
    char name[32];
    int before = open_files(), r = disc_open(s_dir);

    if (r) {
        CHECK(strlen(disc_error()) > 10, "no message");
        CHECK(disc_size() == 0 && disc_pread(0, name, 1) == 0, "still open after an error");
    }
    disc_close();
    CHECK(open_files() == before, "a file is still open");
    return r;
}

static void expect(const char *what, int code, const char *text)
{
    int r = opened();

    printf("  %-44s %3d  %s\n", what, r, r ? disc_error() : "opens");
    CHECK(r == code && (!code || strstr(disc_error(), text)), "%s: %d %s", what, r, r ? disc_error() : "opens");
}

/* ---------------------------------------------------------------- the files of ffxprep.exe */

static const struct { const char *name; int size, run[3][2]; } data_files[] = {
    { "SCES_504.90", 100 * SECTOR - 700, { { 345, 100 } } }, { "SYSTEM.CNF", 56, { { 450, 1 } } }, { "CDROM.FID", 130, { { 344, 1 } } },
    { "DATA_00.BIN", 410 * SECTOR, { { 451, 9 }, { 500, 400 }, { 1000, 1 } } }, { "DATA_01.BIN", 101 * SECTOR, { { 1001, 100 }, { 1200, 1 } } },
    { "MOVIE_00.BIN", 99 * SECTOR, { { 1101, 99 } } } };
enum { DATA_FILES = sizeof data_files / sizeof *data_files };

static int s_indexSize;

static int data_file(int i, uint8_t *out) /* the sectors, zeros behind the file's end */
{
    int k, n = 0;

    for (k = 0; k < 3; k++) {
        memcpy(out + n * SECTOR, s_art + data_files[i].run[k][0] * SECTOR, data_files[i].run[k][1] * SECTOR);
        n += data_files[i].run[k][1];
    }
    return n;
}

static void good_data(void)
{
    static uint8_t b[512 * SECTOR];
    int i, k, n;

    n = sprintf(s_index, "OPENSPIRA-DATA 1\ndisc SCES_504.90\nsectors 1201\n");
    for (i = 0; i < DATA_FILES; i++) {
        uint32_t c = 0;
        int sectors = data_file(i, b), last = data_files[i].run[0][0] * SECTOR + data_files[i].size;

        if (data_files[i].size % SECTOR) { /* as on a disc */
            memset(b + data_files[i].size, 0, sectors * SECTOR - data_files[i].size);
            memset(s_art + last, 0, sectors * SECTOR - data_files[i].size);
        }
        save(data_files[i].name, b, data_files[i].size);
        for (k = 0; k < 4; k++)
            c = crc(c, b + (sectors - 1) * k / 3 * SECTOR, SECTOR);
        n += sprintf(s_index + n, "file %s %d %08x %064d\n", data_files[i].name, data_files[i].size, c, i);
        for (k = 0; k < 3 && data_files[i].run[k][1]; k++)
            n += sprintf(s_index + n, "at %d %d\n", data_files[i].run[k][0], data_files[i].run[k][1]);
    }
    n += sprintf(s_index + n, "end %08x\n", crc(0, (uint8_t *)s_index, n));
    save("INDEX.TXT", s_index, s_indexSize = n);
}

/* a change with a right check sum behind it */
static void change(const char *old, const char *new)
{
    char text[sizeof s_index + 200], *at = strstr(s_index, old);
    int n;

    CHECK(at != 0, "test: '%s' is not in the index", old);
    n = sprintf(text, "%.*s%s%s", (int)(at - s_index), s_index, new, at + strlen(old));
    n = strstr(text, "\nend ") + 1 - text;
    n += sprintf(text + n, "end %08x\n", crc(0, (uint8_t *)text, n));
    save("INDEX.TXT", text, n);
}

static void data_fault_test(void)
{
    static uint8_t b[512 * SECTOR];
    int i, n, first, count;

    good_data();
    expect("data: complete set", DISC_OK, "");
    CHECK(!disc_open(s_dir), "open");
    CHECK(disc_size() == 1201 * SECTOR, "size");
    find("\\SCES_504.90;1", 345, 100 * SECTOR - 700);
    find("system.cnf", 450, 56);
    not_found("\\SCES_504.92;1");
    not_found("\\SCES_504.9;1");
    not_found("\\DATA\\FILE000.BIN;1");
    for (first = 340; first < 1203; first++) /* every sector, and runs that cross files, end in holes, begin in them */
        for (count = 1; count < 700; count = count * 3 + 1) {
            int want = first + count > 1201 ? DISC_READ : 0, r;

            for (n = first; n < first + count && n < 1201; n++)
                if (n < 344 || (n >= 445 && n < 450) || (n >= 460 && n < 500) || (n >= 900 && n < 1000))
                    want = DISC_ABSENT;
            memset(b, 0x5A, sizeof b);
            if (count > 512)
                break;
            r = disc_read(first, count, b);
            CHECK(r == want && (r || !memcmp(b, s_art + first * SECTOR, count * SECTOR)), "sectors %d %d: %d, not %d", first, count, r, want);
        }
    for (i = 0; i < 3000; i++) { /* odd places inside of the program */
        int at = i * 67 % (100 * SECTOR), size = i * 31 % 5000 + 1;

        if (at + size <= 100 * SECTOR)
            CHECK(disc_pread(345 * SECTOR + at, b, size) == size && !memcmp(b, s_art + 345 * SECTOR + at, size), "bytes %d %d", at, size);
    }
    disc_close();
    for (i = 0; i < DATA_FILES; i++) {
        const char *name = data_files[i].name;
        char what[64];

        unlink(in_dir(name));
        snprintf(what, sizeof what, "data: %s missing", name);
        expect(what, DISC_PART_MISSING, name);
        data_file(i, b);
        save(name, b, data_files[i].size - 1);
        snprintf(what, sizeof what, "data: %s one byte shorter", name);
        expect(what, DISC_PART_SIZE, name);
        n = data_files[i].size < SECTOR ? data_files[i].size : (data_files[i].size - 1) % SECTOR + 1;
        memset(b + data_files[i].size - n, 0, n);
        save(name, b, data_files[i].size);
        snprintf(what, sizeof what, "data: %s without its end (zeros)", name);
        expect(what, DISC_PART_CONTENT, name);
        good_data();
    }
    for (i = 0; i < s_indexSize - 1; i++) { /* cut off anywhere */
        save("INDEX.TXT", s_index, i);
        CHECK(opened(), "index cut after %d bytes is not noticed", i);
    }
    for (i = 0; i < s_indexSize - 1; i++) { /* one wrong bit anywhere */
        s_index[i] ^= 4;
        save("INDEX.TXT", s_index, s_indexSize);
        s_index[i] ^= 4;
        CHECK(opened(), "wrong bit at %d is not noticed", i);
    }
    change("DATA 1", "DATA 2");
    expect("data: a newer format", DISC_BAD_INDEX, "INDEX.TXT");
    change("DATA_00.BIN", "A_VERY_LONG_NAME_00.BIN");
    expect("data: a name too long", DISC_BAD_INDEX, "INDEX.TXT");
    change("at 500 400", "at 500 300");
    expect("data: a file longer than its sectors", DISC_BAD_INDEX, "INDEX.TXT");
    change("sectors 1201", "sectors x");
    expect("data: no size of the disc", DISC_BAD_INDEX, "INDEX.TXT");
    for (i = 0; i < DATA_FILES; i++)
        unlink(in_dir(data_files[i].name));
    unlink(in_dir("INDEX.TXT"));
}

/* PSP_OPTIMIZED.BIN: its sectors take the place of the disc's, all others stay; each wrong bit in its head or list switches it off as a whole */
static void optimized_test(void)
{
    static const uint32_t list[3][3] = { { 505, 3, 1 }, { 508, 1, 4 }, { 1000, 2, 5 } };
    static uint8_t file[7 * SECTOR], b[600 * SECTOR], want[1201 * SECTOR];
    uint32_t *head = (uint32_t *)(file + 24);
    int i, at, size;

    good_data();
    memcpy(want, s_art, sizeof want);
    memcpy(file, "OPSOPT 1SCES-50490", 18);
    memcpy(file + 40, list, sizeof list);
    head[0] = 1000, head[1] = 3, head[2] = 7, head[3] = crc(0, (const uint8_t *)list, sizeof list);
    for (i = SECTOR; i < 7 * SECTOR; i++)
        file[i] = i * 7 ^ i >> 8;
    for (i = 0; i < 3; i++)
        memcpy(want + list[i][0] * SECTOR, file + list[i][2] * SECTOR, list[i][1] * SECTOR);
    CHECK(!disc_open(s_dir) && !disc_optimized(s_dir, "SCES-50490", 1), "there is no such file");
    save("PSP_OPTIMIZED.BIN", file, sizeof file);
    CHECK(disc_optimized(s_dir, "SCES-50490", 0) == 1000, "looked at");
    CHECK(!disc_read(505, 1, b) && !memcmp(b, s_art + 505 * SECTOR, SECTOR), "it is used without being switched on");
    CHECK(disc_optimized(s_dir, "SCES-50490", 1) == 1000, "switched on");
    for (i = 0; i < 20000; i++) {
        at = 500 * SECTOR + i * 7919 % (12 * SECTOR), size = i * 104729 % (6 * SECTOR) + 1;
        if (i & 1)
            at += 494 * SECTOR; /* over the border of two files, too */
        if (at / SECTOR >= 994 && at + size > 1006 * SECTOR)
            continue;
        CHECK((at / SECTOR >= 900 && at < 1000 * SECTOR) || (disc_pread(at, b, size) == size && !memcmp(b, want + at, size)), "bytes %d %d", at, size);
    }
    CHECK(!disc_read(500, 400, b) && !memcmp(b, want + 500 * SECTOR, 400 * SECTOR), "a long read over all of them");
    CHECK(!disc_optimized(s_dir, "SCES-50492", 1), "of another disc");
    for (i = 0; i < (40 + (int)sizeof list) * 8; i++) {
        const int form = i / 8 >= 24 && i / 8 < 28, tail = i / 8 >= 19 && i / 8 < 24; /* for which PSP; behind the end of the disc's name */

        file[i / 8] ^= 1 << i % 8;
        save("PSP_OPTIMIZED.BIN", file, sizeof file);
        file[i / 8] ^= 1 << i % 8;
        CHECK(form || tail || !disc_optimized(s_dir, "SCES-50490", 1), "wrong bit %d is not noticed", i);
    }
    save("PSP_OPTIMIZED.BIN", file, sizeof file - 1);
    CHECK(!disc_optimized(s_dir, "SCES-50490", 1) && !disc_read(505, 1, b) && !memcmp(b, s_art + 505 * SECTOR, SECTOR), "cut off");
    disc_close();
    unlink(in_dir("PSP_OPTIMIZED.BIN"));
    for (i = 0; i < DATA_FILES; i++)
        unlink(in_dir(data_files[i].name));
    unlink(in_dir("INDEX.TXT"));
    puts("  PSP_OPTIMIZED.BIN");
}

/* the real disc: a read is the image's, or it touches the sectors before the game's files, of which only a part was taken */
static void data_test(const char *image, const char *folder)
{
    uint64_t seed = 20261225;
    int64_t size;
    int i, r, absent = 0;

    s_image = open(image, O_RDONLY);
    CHECK(s_image >= 0, "%s: cannot be read", image);
    r = disc_open(folder);
    CHECK(r == DISC_OK, "disc_open: %d %s", r, disc_error());
    if (s_failed)
        return;
    size = disc_size();
    for (i = 0; i < 6000; i++) {
        int n;
        int64_t pos;

        seed = seed * 6364136223846793005ULL + 1442695040888963407ULL;
        n = 1 + (int)((seed >> 33) % (1u << (seed >> 13) % 21));
        pos = (int64_t)((seed >> 11) * 0x9E3779B97F4A7C15ULL >> 1) % size;
        if (i < 600)
            pos %= 4000 * SECTOR;
        if (pos + n > size)
            n = (int)(size - pos);
        CHECK(pread(s_image, s_b, n, pos) == n, "image read");
        r = disc_pread(pos, s_a, n);
        absent += r == DISC_ABSENT;
        CHECK(r == DISC_ABSENT ? pos < 2988 * SECTOR : r == n && !memcmp(s_a, s_b, n), "read of %d at %lld: %d", n, (long long)pos, r);
    }
    printf("%d reads, %d of them in sectors that were left out\n", i, absent);
    disc_close();
    close(s_image);
}

/* names and folders: the whole image from sector 16 on in one file, as the disc's folders lie in front of DATA_00.BIN */
static void folder_test(void)
{
    enum { FIRST = 16, REST = IMAGE - FIRST * SECTOR };
    const uint8_t *from = s_art + FIRST * SECTOR;
    uint32_t sector, size, c = 0;
    char other[32];
    int i, k, n;

    for (k = 0; k < 4; k++)
        c = crc(c, from + (REST / SECTOR - 1) * k / 3 * SECTOR, SECTOR);
    n = sprintf(s_index, "OPENSPIRA-DATA 1\ndisc SCES_504.90\nsectors %d\nfile DATA_00.BIN %d %08x %064d\nat %d %d\n", IMAGE / SECTOR, REST, c, 0, FIRST, REST / SECTOR);
    n += sprintf(s_index + n, "end %08x\n", crc(0, (uint8_t *)s_index, n));
    save("INDEX.TXT", s_index, n);
    save("DATA_00.BIN", from, REST);
    CHECK(!disc_open(s_dir), "open: %s", disc_error());
    find("\\SYSTEM.CNF;1", 30, 56);
    find("data/file119.bin", 400 + 1190, 219);
    find("\\DATA\\FILE039.BIN;1", 790, 139);
    find("\\DATA\\FILE040.BIN;1", 800, 140);
    not_found("\\SCES_504.92;1");
    not_found("\\DATA\\FILE120.BIN;1");
    not_found("\\SYSTEM.CNF;1\\FILE000.BIN;1");
    s_cut = 1;
    CHECK(disc_pread(100 * SECTOR - 10, other, 20) == DISC_READ, "a short read is an error");
    CHECK(disc_pread(-1, other, 1) == DISC_READ && disc_pread(0, other, -1) == DISC_READ && disc_pread(5, other, 0) == 0, "wrong arguments");
    CHECK(disc_pread(IMAGE - 1, other, 1) == 1 && disc_pread(IMAGE, other, 1) == 0 && disc_pread(5LL << 30, other, 20) == 0, "around the end");
    disc_close();
    CHECK(disc_pread(0, other, 1) == 0 && disc_find("\\SYSTEM.CNF;1", &sector, &size) == DISC_READ, "reads without a disc");
    CHECK(!disc_open(s_dir), "open");
    for (i = 0; i < 3000; i++) { /* noise in the folders: no crash, an end */
        static uint8_t art[64 * SECTOR];

        memcpy(art, s_art, sizeof art);
        for (n = 0; n < 1 + i % 40; n++)
            art[(20 + rand() % 4) * SECTOR + rand() % (i & 1 ? 700 : SECTOR)] = rand();
        n = open(in_dir("DATA_00.BIN"), O_WRONLY);
        CHECK(pwrite(n, art + FIRST * SECTOR, sizeof art - FIRST * SECTOR, 0) == sizeof art - FIRST * SECTOR, "write");
        close(n);
        s_reads = 0;
        disc_find("\\DATA\\FILE119.BIN;1", &sector, &size);
        disc_find("\\SYSTEM.CNF;1\\X", &sector, &size);
        CHECK(s_reads < 5000, "noise %d: %d reads", i, s_reads);
    }
    disc_close();
    unlink(in_dir("DATA_00.BIN"));
    unlink(in_dir("INDEX.TXT"));
    expect("empty folder", DISC_NOT_FOUND, "ffxprep.exe");
    strcat(s_dir, "nowhere/");
    expect("no folder", DISC_NOT_FOUND, "ffxprep.exe");
    s_dir[strlen(s_dir) - 8] = 0;
    save("INDEX.TXT", "", 0);
    expect("an empty index", DISC_BAD_INDEX, "INDEX.TXT");
    save("INDEX.TXT", s_art + 100, 3000);
    expect("an index of noise", DISC_BAD_INDEX, "INDEX.TXT");
}

int main(int argc, char **argv)
{
    s_a = malloc(BIG + 64);
    s_b = malloc(BIG + 64);
    if (argc == 3 && !strcmp(argv[1], "faults")) {
        snprintf(s_dir, sizeof s_dir - 20, "%s", argv[2]);
        make_image();
        folder_test();
        data_fault_test();
        optimized_test();
    } else if (argc == 4 && !strcmp(argv[1], "data")) {
        data_test(argv[2], argv[3]);
    } else {
        printf("usage: disc_test data <image> <folder/> | disc_test faults <temporary folder/>\n");
        return 2;
    }
    printf("%d checks, %d failed\n", s_checks, s_failed);
    return s_failed != 0;
}
