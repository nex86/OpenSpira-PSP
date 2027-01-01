/* The player of the HD movies (src/movie_file.c) with a clock of its own: does the decoder get each picture and each frame of sound as it
 * is in the file, also when it is slow and nothing is read ahead? Arguments: a file of ffxprep.exe, us for a picture, KB/s of the memory stick,
 * the number of a picture after which the decoder gives nothing until it gets a key picture with its parameters (-1 = never), and "stream": the
 * pictures go as a program stream, as in the emulator, and cannot jump; or "small": that, with the memory and the places that a PSP-1000 has. */
#define _GNU_SOURCE
#include "../src/movie_file.c"
#include <stdarg.h>
#include <sys/mman.h>

int ee_region = 0x90;
static uint64_t s_clock;
static int s_cost, s_speed, s_blocks, s_wrong, s_given, s_fault, s_dead, s_again, s_wrongSound, s_jumps = 1;
static FILE *s_in;
static uint8_t *s_same;
static Mp4 s_right;

uint32_t host_time_us(void) { return s_clock; }
void host_delay(int us) { s_clock += us; }
void host_log(const char *format, ...) { va_list a; va_start(a, format); vprintf(format, a); va_end(a); }
void host_fatal(const char *format, ...) { puts(format); exit(1); }
int host_pread(int fd, int64_t at, void *to, int n)
{
    (void)fd;
    s_clock += 1500 + (uint64_t)n * 1000000 / (s_speed * 1024);
    return fseek(s_in, at, SEEK_SET) ? -1 : (int)fread(to, 1, n, s_in);
}
static int64_t played(void) { return s_clock * 48 / 1000; } /* samples */
int movie_audio_room(void) { return s_blocks < 3 + played() / BLOCK; }
int16_t *movie_sound_place(void) { static int16_t place[BLOCK * 2]; return place; }
void movie_sound_done(void) { s_blocks++; }

static int same(uint64_t at, uint32_t n, const uint8_t *p) { return at + n <= s.bytes && !memcmp(s_same + at, p, n); }
int aac_frame(const uint8_t *in, uint32_t n, int16_t *out)
{
    (void)out;
    uint64_t at = 0;
    uint32_t bytes = 0;

    mp4_seek(&s_right.sound, s.mp4.sound.next - 1);
    mp4_next(&s_right.sound, &at, &bytes);
    s_wrongSound += n != bytes || !same(at, n, in);
    s_clock += 1000;
    return 1;
}
int avc_again(int anew) { (void)anew; s_again = 1; return 0; }
int avc_jumps(void) { return s_jumps; }
int avc_picture(AvcNext next, uint8_t *out)
{
    uint32_t n, bytes = 0, number;
    uint64_t at = 0;
    int key;
    uint8_t *p = next(&n, &key);

    if (!p) {
        return -2;
    }
    number = s.mp4.video.next - 1;
    s_given++;
    mp4_seek(&s_right.video, number);
    mp4_next(&s_right.video, &at, &bytes);
    if (n != bytes || !same(at, n, p)) {
        s_wrong++;
    }
    s_clock += out ? s_cost : s_cost * 3 / 4;
    s_dead |= (int)number == s_fault;
    s_dead &= !(key && s_again);
    s_again = 0;
    return !s_dead;
}

int host_open(const char *p, int w) { (void)p; (void)w; return 1; }
void host_close(int fd) { (void)fd; }
int64_t host_size(int fd) { (void)fd; return s.bytes; }
const char *host_dir(void) { return ""; }
const char *path_dir(int i) { (void)i; return ""; }
const Region *region_info(int r) { (void)r; return 0; }
int region_pal(int r) { (void)r; return 1; }
int host_sema_create(int a, int b) { return a + b; }
int host_sema_wait(int a) { return a; }
int host_sema_signal(int a) { return a; }
int disc_read(uint32_t a, int b, void *c) { (void)a; (void)b; (void)c; return 0; }
void launcher_movie(const char *t) { (void)t; }
void gfx_picture(const uint8_t *p, int small) { (void)p; (void)small; }
const char *avc_open(const Mp4 *m, uint8_t *p, int small) { (void)m; (void)p; (void)small; return 0; }
int host_small(void) { return 0; }
static uint8_t *s_game; /* the game's 32 MB, where a pointer has 32 bits (MAP_32BIT) */
unsigned int ee_host(unsigned int a) { return (unsigned int)(uintptr_t)s_game + a; }
void avc_close(void) {}
int sceKernelVolatileMemTryLock(int a, void **p, int *n) { (void)a; (void)p; (void)n; return -1; }
int sceKernelVolatileMemUnlock(int a) { return a; }
SceUID sceKernelCreateThread(const char *a, SceKernelThreadEntry b, int c, int d, SceUInt e, SceKernelThreadOptParam *f) { (void)a; (void)b; (void)c; (void)d; (void)e; (void)f; return -1; }
int sceKernelStartThread(SceUID a, SceSize b, void *c) { (void)a; (void)b; (void)c; return -1; }
int aac_open(int r) { (void)r; return 0; }
int at3_open(const uint8_t *p) { (void)p; return -1; } /* PMF: tests/pmf_test.c */
int at3_frame(const uint8_t *p, uint32_t n, int16_t *out) { (void)p; (void)n; (void)out; return 0; }
int avc_holds(void) { return 0; }
void avc_moved(uint32_t n) { (void)n; }

int main(int n, char **a)
{
    static uint8_t colors[PLACES];
    int i, places = PLACES, last = -1, stood = 0, longest = 0, largest = 0;
    uint64_t since = 0, end;
    const char *wrong;

    if (n < 5 || !(s_in = fopen(a[1], "rb"))) {
        return 2;
    }
    s_cost = atoi(a[2]), s_speed = atoi(a[3]), s_fault = atoi(a[4]);
    s_jumps = n < 6;
    movie_file_small = n > 5 && !strcmp(a[5], "small");
    places = movie_file_small ? 4 : PLACES;
    fseek(s_in, 0, SEEK_END);
    s.bytes = ftell(s_in);
    s_same = malloc(s.bytes);
    rewind(s_in);
    i = fread(s_same, 1, s.bytes, s_in);
    s.lent = aligned_alloc(LENT, LENT);
    s_game = mmap(0, 0x2000000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_32BIT, -1, 0);
    s.fd = 1;
    wrong = index_open();
    wrong = wrong ? wrong : mp4_open(&s.mp4, s.lent + s.moov, s.moovBytes);
    if (wrong) {
        puts(wrong);
        return 2;
    }
    s_right = s.mp4;
    filter_init();
    s.rate = s.mp4.video.rate, s.scale = s.mp4.video.step;
    for (i = 0; i < places; i++) {
        s_place[i] = (Place) { colors + i, 0, 0 };
    }
    s_places = places, s_run = 1;
    sound_begin();
    s_clock = 0;
    end = (uint64_t)s.mp4.video.count * s.scale * 1000000 / s.rate;
    for (i = 0; i < (int)s.mp4.video.count; i++) {
        int bytes = s.mp4.video.sizes[i * 4 + 1] << 16 | s.mp4.video.sizes[i * 4 + 2] << 8 | s.mp4.video.sizes[i * 4 + 3];

        largest = bytes > largest ? bytes : largest;
    }
    while (s_clock < end && !s_bad) {
        movie_file_time(played());
        for (i = 0; i < places; i++) {
            if (s_place[i].ready && s_place[i].number <= s_wanted && s_place[i].number > last) {
                last = s_place[i].number;
                s_shown = &s_place[i];
                since = s_clock;
            }
        }
        stood = (s_clock - since) / 1000;
        longest = stood > longest ? stood : longest;
        if (!step()) {
            s_clock += 500;
        }
    }
    printf("%u pictures (largest %d), %d given, %d WRONG, %d wrong sound, %d late, last shown %d, stood still at most %d ms, read %.2f x the file%s\n", (unsigned)s.mp4.video.count, largest,
           s_given, s_wrong, s_wrongSound, s_stats.late, last, longest, (double)s_stats.read / s.bytes, s_bad ? ", GIVEN UP" : "");
    return s_wrong || s_wrongSound || longest > 1500;
}
