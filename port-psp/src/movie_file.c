/* The movies that ffxprep.exe converted: MOVIES/PS2 and MOVIES/HD with index.txt (ffxprep/Index.cs), MP4 files with H.264 and AAC.
 *
 * The game plays them as its own: game/src/game/movie/movie_port.c gives it a stream with the same number of pictures, but without their data.
 * Here a thread of low priority reads the file ahead, has the firmware decode pictures and sound, and brings the sound to 48 kHz for movie.c,
 * whose clock (the sound that was heard) also chooses the picture. All that it needs besides the pictures lies in the 4 MB that the system lends
 * to programs until a dialog or standby needs them. */
#include "movie.h"
#include "movie_avc.h"
#include "disc.h"
#include "gfx_int.h"
#include "launcher.h"
#include <math.h>
#include <pspkernel.h>
#include <pspsuspend.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LENT 0x400000
#define MOOV_AT AVC_MEMORY              /* the file's index */
#define MOOV_BYTES 0x90000
#define CAMERA_AT (MOOV_AT + MOOV_BYTES)
#define CAMERA_BYTES 0x14000
#define WINDOW_AT (CAMERA_AT + CAMERA_BYTES)
#define WINDOW (LENT - WINDOW_AT)       /* a part of the file */
#define STEP 0x10000                    /* read at once */
#define AHEAD 0x60000

#define PLACES 6
#define BLOCK 7680                      /* samples of the sound at 48 kHz, 256 left, 256 right; four pictures of the game */
#define GAME_PICTURE (BLOCK / 4)
#define TAPS 8
#define PHASES 160                      /* 44100 : 48000 = 147 : 160 */

typedef struct { uint8_t *colors; volatile int number, ready; } Place;

static struct {
    int movie;                          /* the game's number of the movie */
    uint32_t sector;                    /* of the disc's own */
    const char *wrong;                  /* with the last converted file */
    int set;                            /* SETS: the original */
    int pictures;                       /* that the game counts, 25 a second */
    char path[320];
    int fd;
    uint32_t bytes, moovAt, moovBytes;
    int rate, scale, delay, cue;        /* the index' line */
    Mp4 mp4;
    uint8_t *lent;
    int cameras, narrow;
} s;

static const char *const s_sets[] = { "PS2", "HD" };
enum { PS2, HD, SETS };

static Place s_place[PLACES], *volatile s_shown;
static int s_places;
static volatile int s_run, s_idle, s_wanted, s_bad;
static volatile int s_started;          /* the game has started the movie: the thread may work on it */
static volatile int s_sleep;            /* 1 = closed for a standby, 2 = the standby is over, the thread opens it again */
static int s_work, s_done;              /* semaphores: something to do, something is done */
static int s_own;                       /* a semaphore: who opens, closes or starts the file; the standby comes from another thread at any time */
static SceUID s_thread;
static struct { int decoded, late, bad, anew; uint32_t time, longest, read, reads, readTime; } s_stats;

/* ---------------------------------------------------------------- the part of the file that is in the memory */

static struct { uint32_t at, bytes; } s_window; /* place in the file, on a multiple of 64 */

static uint32_t next_place(const Mp4Track *t) /* the lowest place that is still needed */
{
    Mp4Track copy = *t;
    uint64_t at;
    uint32_t bytes;

    return copy.count && mp4_next(&copy, &at, &bytes) ? (uint32_t)at : s.bytes;
}

static int read_on(uint32_t need) /* need: from here on the data stays, too. 0 = the end of the file, no more room, or an error */
{
    uint8_t *window = s.lent + WINDOW_AT;
    uint32_t at, n, start;

    if (s_window.bytes + STEP > WINDOW) {
        uint32_t video = next_place(&s.mp4.video), sound = next_place(&s.mp4.sound), keep = video < sound ? video : sound;

        keep = (keep < need ? keep : need) & ~63;
        if (keep <= s_window.at) {
            return 0;
        }
        keep = keep - s_window.at < s_window.bytes ? keep - s_window.at : s_window.bytes;
        memmove(window, window + keep, s_window.bytes - keep);
        s_window.at += keep;
        s_window.bytes -= keep;
        if (s_window.bytes + STEP > WINDOW) {
            return 0;
        }
    }
    at = s_window.at + s_window.bytes;
    n = at >= s.bytes ? 0 : s.bytes - at < STEP ? s.bytes - at : STEP;
    if (!n) {
        return 0;
    }
    start = host_time_us();
    if (host_pread(s.fd, at, window + s_window.bytes, n) != (int)n) {
        if (!s_stats.bad++) {
            host_log("movie: %s cannot be read at %u\n", s.path, (unsigned)at);
        }
        return 0;
    }
    s_stats.readTime += host_time_us() - start;
    s_stats.read += n;
    s_stats.reads++;
    s_window.bytes += n;
    return 1;
}

/* The sound is decoded further ahead than the pictures: what lies between them is read and stays, the pictures need it next. To begin the window anew
 * for each of them in turn would read the file three times, and a movie that is late once would stay late. */
static uint8_t *file_bytes(uint32_t at, uint32_t n) /* 0 = they are not there */
{
    int anew = at < s_window.at || at > s_window.at + WINDOW; /* after a jump */

    if (at + n > s.bytes) {
        return 0;
    }
    for (;; anew = 1) {
        if (anew) {
            s_window.at = at & ~63;
            s_window.bytes = 0;
        }
        while (at + n > s_window.at + s_window.bytes && read_on(at)) {}
        if (at + n <= s_window.at + s_window.bytes) {
            return s.lent + WINDOW_AT + (at - s_window.at);
        }
        if (anew) {
            return 0;
        }
    }
}

/* ---------------------------------------------------------------- sound */

typedef struct {
    int16_t in[2][TAPS + 1024];         /* the last TAPS samples of the frame before, then a frame */
    int at, phase, left, skip;          /* left: samples behind in[at + TAPS / 2] that are there */
    uint32_t frame, block;              /* the next ones */
} SoundState;
static SoundState s_sound;
static int16_t s_filter[PHASES][TAPS];
static int16_t s_frame[2048] __attribute__((aligned(64)));

static void filter_init(void)
{
    int p, i;

    for (p = 0; p < PHASES && !s_filter[PHASES - 1][TAPS / 2]; p++) {
        float w[TAPS], sum = 0;

        for (i = 0; i < TAPS; i++) {
            float x = i - (TAPS / 2 - 1) - (float)p / PHASES, a = (float)M_PI * x;

            w[i] = (fabsf(x) < 0.0001f ? 1 : sinf(a) / a) * (0.5f + 0.5f * cosf(a / (TAPS / 2)));
            sum += w[i];
        }
        for (i = 0; i < TAPS; i++) {
            s_filter[p][i] = lrintf(w[i] / sum * 16384);
        }
    }
}

static void sound_frame(void)
{
    uint64_t at;
    uint32_t bytes;
    uint8_t *data;
    int i;

    for (i = 0; i < 2; i++) {
        memmove(s_sound.in[i], s_sound.in[i] + 1024, TAPS * 2);
    }
    data = s.mp4.sound.count && mp4_next(&s.mp4.sound, &at, &bytes) ? file_bytes(at, bytes) : 0;
    if (data && aac_frame(data, bytes, s_frame)) {
        for (i = 0; i < 1024; i++) {
            s_sound.in[0][TAPS + i] = s_frame[i * 2];
            s_sound.in[1][TAPS + i] = s_frame[i * 2 + 1];
        }
    } else { /* behind the end; and the decoder gives nothing for the first two */
        memset(s_sound.in[0] + TAPS, 0, 2048);
        memset(s_sound.in[1] + TAPS, 0, 2048);
    }
    s_sound.frame++;
}

static int clip(int v) { return v < -32768 ? -32768 : v > 32767 ? 32767 : v; }

static void sound_block(int16_t *out)
{
    int i, k, c, n;

    for (i = 0; i < BLOCK; i += 256, out += 512) {
        for (k = 0; k < 256; k++) {
            while (s_sound.at >= 1024) {
                s_sound.at -= 1024;
                sound_frame();
                if (s_sound.skip) {
                    n = s_sound.skip < 1024 ? s_sound.skip : 1024;
                    s_sound.skip -= n;
                    s_sound.at += n;
                }
            }
            for (c = 0; c < 2; c++) {
                const int16_t *in = s_sound.in[c] + s_sound.at + 1, *f = s_filter[s_sound.phase];

                out[k + c * 256] = clip((in[0] * f[0] + in[1] * f[1] + in[2] * f[2] + in[3] * f[3] + in[4] * f[4] + in[5] * f[5] + in[6] * f[6] + in[7] * f[7] + 8192) >> 14);
            }
            s_sound.phase += 147;
            if (s_sound.phase >= PHASES) {
                s_sound.phase -= PHASES;
                s_sound.at++;
            }
        }
    }
    s_sound.block++;
}

/* ---------------------------------------------------------------- the thread */

static uint8_t *next_picture(uint32_t *bytes, int *key)
{
    uint32_t number = s.mp4.video.next;
    uint8_t *data;
    uint64_t at;
    int tries;

    if (!mp4_next(&s.mp4.video, &at, bytes)) {
        return 0;
    }
    *key = mp4_key(&s.mp4.video, number) == number;
    for (tries = 0; !(data = file_bytes(at, *bytes)) && tries < 3; tries++) {
        host_delay(20000);
    }
    return data;
}

/* next: the number of the picture that comes next out of the decoder; again: up to this one they were shown already, before standby */
static struct { int next, again, skipped, errors, none, begun; } s_video;

/* on from another picture that needs none before it */
static void go_to(int key)
{
    s_stats.late += key - s_video.next;
    s_video.next = key;
    mp4_seek(&s.mp4.video, key);
}

/* The decoder gave an error, or nothing any more: without a new beginning it may stay so to the movie's end, while the sound goes on. It begins at
 * the next picture that needs none before it, from the second time on as a new one. */
static void begin_anew(int r)
{
    int key = s.mp4.video.next, wanted = mp4_key(&s.mp4.video, s_wanted < (int)s.mp4.video.count ? s_wanted : (int)s.mp4.video.count - 1);

    if (s_video.begun < 8) {
        host_log("movie: no picture %d (%d), the decoder begins anew\n", s_video.next, r);
    }
    key = key > wanted ? key : wanted;
    while (key < (int)s.mp4.video.count && (int)mp4_key(&s.mp4.video, key) != key) {
        key++;
    }
    go_to(key);
    s_video.none = 0;
    s_stats.anew++;
    if (++s_video.begun > 6 || avc_again(s_video.begun > 1)) {
        s_bad = 1; /* another set, or the disc's */
    }
}

static int picture(void) /* 0 = nothing to do now */
{
    Place *to = 0, *shown = s_shown;
    uint32_t start = host_time_us();
    int i, r;

    if (s_video.next >= (int)s.mp4.video.count) {
        return 0;
    }
    if (avc_jumps() && s_video.next >= s_video.again && s_video.next + s.rate / s.scale / 2 < s_wanted) { /* far too late: leave out what nobody will see */
        const int key = mp4_key(&s.mp4.video, s_wanted < (int)s.mp4.video.count ? s_wanted : (int)s.mp4.video.count - 1);

        if (key > (int)s.mp4.video.next) {
            go_to(key);
        }
    }
    if (s_video.next < s_video.again) {
    } else if (s_video.next < s_wanted && s_video.skipped < 3) { /* a later one has its time already */
        s_video.skipped++;
        s_stats.late++;
    } else {
        for (i = 0; i < s_places && !to; i++) {
            if (!s_place[i].ready || (shown && s_place[i].number < shown->number)) {
                to = &s_place[i];
            }
        }
        if (!to) {
            return 0;
        }
        to->ready = 0;
        s_video.skipped = 0;
    }
    r = avc_picture(next_picture, to ? to->colors : 0);
    if (r == 1) {
        if (to) {
            to->number = s_video.next;
            to->ready = 1;
        }
        s_video.next++;
        s_video.errors = s_video.none = s_video.begun = 0;
        s_stats.decoded++;
        start = host_time_us() - start;
        s_stats.time += start;
        s_stats.longest = start > s_stats.longest ? start : s_stats.longest;
    } else if (avc_jumps() && s.mp4.video.next < s.mp4.video.count) {
        s_stats.bad += r < 0;
        if (r < 0 || ++s_video.none > 4) {
            begin_anew(r);
        }
    } else if (r == -2) {
        s_bad |= !s_stats.decoded;
        s_video.next = s.mp4.video.count;
    } else if (r < 0) {
        s_video.next++;
        s_stats.bad++;
        if (++s_video.errors == 12) {
            s_bad = 1;
        }
    }
    return 1;
}

static int step(void) /* 0 = nothing to do now */
{
    if (movie_audio_room()) {
        sound_block(movie_sound_place());
        movie_sound_done();
        return 1;
    }
    if (picture()) {
        return 1;
    }
    return s_window.at + s_window.bytes < next_place(&s.mp4.video) + AHEAD && read_on(s.bytes);
}

static void wake(void);

static int player(SceSize size, void *args)
{
    (void)size;
    (void)args;
    for (;;) {
        host_sema_wait(s_work);
        if (s_run && s_sleep == 2) {
            wake();
        }
        if (!s_started || s_sleep) {
            s_run = 0;
        }
        while (s_run) {
            s_idle = 0;
            if (!step()) {
                host_sema_signal(s_done);
                host_sema_wait(s_work);
            } else {
                host_sema_signal(s_done);
            }
        }
        s_idle = 1;
        host_sema_signal(s_done);
    }
    return 0;
}

static void player_stop(void)
{
    s_run = 0;
    while (s_thread && !s_idle) {
        host_sema_signal(s_work);
        host_sema_wait(s_done);
    }
}

/* ---------------------------------------------------------------- files */

static int file_text(const char *path, char **text) /* its size; 0 = it is not there */
{
    int fd = host_open(path, 0), n = fd < 0 ? 0 : (int)host_size(fd);

    *text = n > 0 && n < 0x10000 ? malloc(n + 1) : 0;
    if (*text && host_pread(fd, 0, *text, n) != n) {
        free(*text);
        *text = 0;
    }
    if (fd >= 0) {
        host_close(fd);
    }
    if (*text) {
        (*text)[n] = 0;
    }
    return *text ? n : 0;
}

static uint32_t crc32(const uint8_t *p, int n)
{
    uint32_t c = ~0u;
    int k;

    while (n-- > 0) {
        c ^= *p++;
        for (k = 0; k < 8; k++) {
            c = c >> 1 ^ (0xEDB88320 & -(c & 1));
        }
    }
    return ~c;
}

static int for_disc(int disc, const char *discs) /* "SCES,SLUS" or "SCES_504.90": starts of the discs' names */
{
    char name[16];

    snprintf(name, sizeof name, "%s", region_info(disc)->file);
    while (*discs) {
        size_t n = strcspn(discs, ",");

        if (n && !strncmp(name, discs, n)) {
            return 1;
        }
        discs += n + (discs[n] == ',');
    }
    return 0;
}

static char *index_text(int set, char **stop) /* a whole index, to be freed; 0 = there is none */
{
    static const char *const names[] = { "index.txt", "index.txt.new", "index.txt.old" };
    int i;

    for (i = 0; i < 3; i++) {
        char *text, *end;
        int n;

        snprintf(s.path, sizeof s.path, "%sMOVIES/%s/%s", host_dir(), s_sets[set], names[i]);
        n = file_text(s.path, &text);
        end = n ? strstr(text, "\nend ") : 0;
        if (!end || strncmp(text, "OPENSPIRA-MOVIES 1\n", 19) || strtoul(end + 5, 0, 16) != crc32((uint8_t *)text, end + 1 - text)) {
            free(text);
            continue;
        }
        *stop = end;
        return text;
    }
    return 0;
}

static int index_line(int set) /* 1 = the index has this movie, and its file is there */
{
    char *end, *text = index_text(set, &end), *line, discs[40], file[40];
    int found = 0, sound, movie;
    unsigned bytes, crc;

    for (line = text; line && line < end && !found; line = strchr(line, '\n'), line += line != 0) {
        found = sscanf(line, "movie %d %39s %39s %u %x %d %d %d %d %d %d", &movie, discs, file, &bytes, &crc, &s.pictures, &s.rate, &s.scale, &sound, &s.delay, &s.cue) == 11
            && movie == s.movie && for_disc(ee_region, discs) && s.rate > 0 && s.scale > 0;
    }
    free(text);
    if (found) {
        s.bytes = bytes;
        snprintf(s.path, sizeof s.path, "%sMOVIES/%s/%s", host_dir(), s_sets[set], file);
    }
    return found;
}

int movie_file_count(int set, int disc) /* while no movie plays */
{
    static int known[2] = { -1, -1 }, of; /* the start's; the memory stick does not change while the program runs */
    char *end, *text, *line, discs[40];
    int movie;

    if (of != disc) {
        of = disc;
        known[0] = known[1] = -1;
    }
    if (known[set] < 0) {
        known[set] = 0;
        text = index_text(set, &end);
        for (line = text; line && line < end; line = strchr(line, '\n'), line += line != 0) {
            known[set] += sscanf(line, "movie %d %39s", &movie, discs) == 2 && for_disc(disc, discs);
        }
        free(text);
    }
    return known[set];
}

/* the file's box "moov" comes before the pictures and the sound */
static const char *index_open(void)
{
    static uint8_t head[64] __attribute__((aligned(64)));
    uint32_t at = 0, n;

    s.fd = host_open(s.path, 0);
    if (s.fd < 0) {
        return "it is not there";
    }
    if (host_size(s.fd) != (int64_t)s.bytes) {
        return "it has another size than in the index";
    }
    for (;;) {
        if (at + 16 > s.bytes || host_pread(s.fd, at, head, 16) != 16) {
            return "it has no index";
        }
        n = head[0] << 24 | head[1] << 16 | head[2] << 8 | head[3];
        if (!memcmp(head + 4, "moov", 4)) {
            break;
        }
        if (n < 8 || n > s.bytes - at) {
            return "it has no index";
        }
        at += n;
    }
    s.moovAt = at + 8;
    s.moovBytes = n - 8;
    if (n < 8 || s.moovBytes > MOOV_BYTES || host_pread(s.fd, s.moovAt, s.lent + MOOV_AT, s.moovBytes) != (int)s.moovBytes) {
        return "its index cannot be read";
    }
    return 0;
}

/* MOVIES/SCES_504.90.CAM, see ffxprep/Camera.cs. Only these movies have figures of the game over their picture. */
static int needs_camera(int movie) { return movie == 32 || movie == 46 || movie == 50 || movie == 70 || movie == 72; }

static const char *camera_open(void)
{
    static uint8_t head[12 + 16 * 12] __attribute__((aligned(64)));
    char path[320];
    int fd, i, n = 0;

    s.cameras = 0;
    s.narrow = 0;
    if (!needs_camera(s.movie)) {
        return 0;
    }
    snprintf(path, sizeof path, "%sMOVIES/%s.CAM", host_dir(), region_info(ee_region)->file);
    fd = host_open(path, 0);
    if (fd < 0 || host_pread(fd, 0, head, sizeof head) != sizeof head || memcmp(head, "OPSCAM 1", 8) || (n = *(uint32_t *)(head + 8)) > 16) {
        n = 0;
    }
    for (i = 0; i < n; i++) {
        const uint16_t *e = (const uint16_t *)(head + 12 + i * 12);

        if (e[0] == s.movie && e[1] * 48 <= CAMERA_BYTES && host_pread(fd, *(const uint32_t *)(e + 4), s.lent + CAMERA_AT, e[1] * 48) == e[1] * 48) {
            s.cameras = e[1];
            s.narrow = e[2];
        }
    }
    if (fd >= 0) {
        host_close(fd);
    }
    return s.cameras ? 0 : "the file with the cameras of its figures is missing; ffxprep.exe makes it";
}

static void sound_begin(void)
{
    memset(&s_sound, 0, sizeof s_sound);
    s_sound.at = 1024 + TAPS / 2; /* then the frame's first sample is under the filter's middle */
    s_sound.skip = s.mp4.sound.count ? (s.mp4.delay ? s.mp4.delay : s.delay) + s.cue * 441 / 10 : 0;
}

static const char *file_open(void) /* with the memory; 0 = ready */
{
    const char *wrong = index_open();

    if (!wrong) {
        wrong = mp4_open(&s.mp4, s.lent + MOOV_AT, s.moovBytes);
    }
    if (!wrong && (s.mp4.width != 480 || s.mp4.height != 272 || (s.mp4.sound.count && s.mp4.sound.rate != 44100))) {
        wrong = "it is not a file of ffxprep.exe";
    }
    if (!wrong) {
        wrong = camera_open();
    }
    if (!wrong) {
        wrong = avc_open(&s.mp4, s.lent);
    }
    if (!wrong && s.mp4.sound.count && aac_open(44100)) {
        wrong = "its sound cannot be decoded";
    }
    s_window.at = s_window.bytes = 0;
    return wrong;
}

static int borrow(void) /* the system's 4 MB; 0 = they are there */
{
    void *memory = 0;
    int size = 0, r = s.lent ? 0 : sceKernelVolatileMemTryLock(0, &memory, &size);

    if (r >= 0 && !s.lent) {
        if (size < LENT || ((uintptr_t)memory & (LENT - 1))) {
            sceKernelVolatileMemUnlock(0);
            r = -1;
        } else {
            s.lent = memory;
        }
    }
    if (r < 0) {
        host_log("movie: no memory for a converted movie: %08x\n", r);
    }
    return r < 0;
}

static void file_close(void)
{
    avc_close();
    if (s.fd >= 0) {
        host_close(s.fd);
        s.fd = -1;
    }
    if (s.lent) {
        sceKernelVolatileMemUnlock(0);
        s.lent = 0;
    }
}

/* ---------------------------------------------------------------- for the game */

int movie_file_set, movie_file_original;
static int s_on;
/* what to try for each choice; SETS = the disc's. The rest is for a movie that is not there, or that the decoder does not play */
static const uint8_t s_orders[3][3] = { { SETS, PS2, HD }, { PS2, SETS, HD }, { HD, PS2, SETS } };

int movie_file_on(void) { return s_on; }
int movie_file_pictures(void) { return s_on ? (s.pictures * 25 * s.scale + s.rate - 1) / s.rate : 0; }

/* In a standby meanwhile the callback waits until the file is open: only then it can give back the 4 MB, and without that the PSP would neither sleep nor go on */
static int begin_with(int set)
{
    host_sema_wait(s_own);
    if (index_line(set) && !borrow()) {
        const char *wrong = file_open();

        if (!wrong) {
            s.set = set;
            host_log("movie: %d from MOVIES/%s: %u pictures, %d/%d a second, %u frames of sound\n", s.movie, s_sets[set], (unsigned)s.mp4.video.count, s.rate, s.scale,
                     (unsigned)s.mp4.sound.count);
            s_on = 1;
            host_sema_signal(s_own);
            return 1;
        }
        host_log("movie: %s: %s\n", s.path, wrong);
        s.wrong = wrong;
        file_close();
    }
    host_sema_signal(s_own);
    return 0;
}

/* ffxprep.exe can leave it out */
static int on_disc(void)
{
    static uint8_t first[2048] __attribute__((aligned(64)));

    return !s.sector || !disc_read(s.sector, 1, first);
}

/* From this one of the order on. When there is none of them the player is asked: it is never passed over */
static int choose(int i)
{
    for (;; i++) {
        const int set = i < 3 ? s_orders[movie_file_set][i] : SETS;
        char text[200];

        if (set == SETS ? on_disc() : s.movie >= 0 && !movie_file_original && begin_with(set)) {
            break;
        }
        if (i < 3) {
            continue;
        }
        snprintf(text, sizeof text, "Movie %d cannot be played. The disc's was left out by ffxprep.exe, and the converted one: %s.", s.movie, s.wrong ? s.wrong : "it is not there");
        host_log("movie: %s\n", text);
        launcher_movie(text);
        s.wrong = 0;
        i = -1;
    }
    if (s.set == SETS) {
        host_log("movie: %d from the disc\n", s.movie);
    }
    return s.set != SETS;
}

int movie_file_begin(int movie, uint32_t sector)
{
    if (!s_thread) {
        s_work = host_sema_create(0, 1);
        s_done = host_sema_create(0, 1);
        s_own = host_sema_create(1, 1);
        filter_init();
        s_thread = sceKernelCreateThread("movie file", player, 0x60, 0x4000, PSP_THREAD_ATTR_USER | PSP_THREAD_ATTR_VFPU, NULL);
        if (s_thread < 0) {
            host_fatal("thread for the movies: %08x", s_thread);
        }
        s_idle = 1;
        sceKernelStartThread(s_thread, 0, NULL);
    }
    movie_file_end();
    memset(&s, 0, sizeof s);
    memset(&s_video, 0, sizeof s_video);
    s_sound.frame = 0;
    s_places = s_sleep = s_started = 0;
    s.fd = -1;
    s.set = SETS;
    s.movie = movie;
    s.sector = sector;
    return choose(0);
}

/* after standby, in the player's thread: the memory's content is lost, the files are closed */
static void wake(void)
{
    int next = s_video.next, tries, fd = -1;
    const char *wrong;

    for (tries = 0; s_run && tries < 100 && borrow(); tries++) {
        host_delay(50000);
    }
    for (tries = 0; s_run && tries < 100 && (fd = host_open(s.path, 0)) < 0; tries++) { /* the memory stick may not be ready yet */
        host_delay(50000);
    }
    if (fd >= 0) {
        host_close(fd);
    }
    if (!s_run) { /* the next standby, or the end */
        return;
    }
    wrong = s.lent ? file_open() : "no memory";
    if (wrong) {
        host_log("movie: it does not go on after standby: %s\n", wrong);
        s.mp4.video.count = s.mp4.sound.count = 0;
        s.cameras = 0;
        s_bad = 1; /* another set, or the disc's */
        s_sleep = 0;
        return;
    }
    s_video.again = next;
    s_video.next = next < (int)s.mp4.video.count ? mp4_key(&s.mp4.video, next) : s.mp4.video.count;
    mp4_seek(&s.mp4.video, s_video.next);
    if (s.mp4.sound.count) {
        uint32_t frame = s_sound.frame, first = frame < 3 ? 0 : frame - 3;
        SoundState now = s_sound;

        mp4_seek(&s.mp4.sound, first);
        for (; first < frame; first++) { /* the decoder needs the ones before */
            sound_frame();
        }
        s_sound = now;
    }
    s_sleep = 0;
}

int movie_file_wide(void) { return s_on && s.set == HD; }

void movie_file_power(int on)
{
    if (!s_thread) {
        return;
    }
    host_sema_wait(s_own);
    if (s_on && !on) {
        player_stop();
        file_close();
        s_sleep = 1;
    } else if (s_on && s_sleep == 1) {
        s_sleep = 2;
        s_run = 1;
        s_idle = 0;
        host_sema_signal(s_work);
    }
    host_sema_signal(s_own);
}

/* the file is open, also after a standby, and stays so until s_own is given back */
static void own_open(void)
{
    for (;;) {
        host_sema_wait(s_own);
        if (!s_sleep) {
            return;
        }
        if (s_sleep == 2 && s_idle) { /* it was stopped meanwhile */
            s_run = 1;
            s_idle = 0;
            host_sema_signal(s_work);
        }
        host_sema_signal(s_own);
        host_delay(5000);
    }
}

int movie_file_again(void) /* the decoder gave nothing: the next one in the order */
{
    int i = 0;

    if (!s_on || !s_bad) {
        return 0;
    }
    host_sema_wait(s_own);
    player_stop();
    file_close();
    s_on = s_sleep = s_started = 0;
    s_bad = s_places = 0;
    host_sema_signal(s_own);
    s.wrong = "the PSP's decoder does not play it";
    while (s_orders[movie_file_set][i] != s.set) {
        i++;
    }
    s.set = SETS;
    choose(i + 1);
    return 1;
}

const uint8_t *movie_file_camera(int number) /* valid until the next call */
{
    static uint8_t camera[48];
    int there;

    if (!s_on || !needs_camera(s.movie)) {
        return 0;
    }
    own_open();
    there = s.cameras;
    if (there) {
        memcpy(camera, s.lent + CAMERA_AT + (number < there ? number : there - 1) * 48, sizeof camera);
    }
    host_sema_signal(s_own);
    return there ? camera : 0;
}

int movie_file_width(int number) /* of the disc's picture, the game goes by it */
{
    return needs_camera(s.movie) && (number < s.narrow) ? 512 : 640;
}

int movie_file_ready(void) { return s_places; } /* it has its memory */

void movie_file_memory(uint8_t *start, uint8_t *end)
{
    int i;

    start = (uint8_t *)(((uintptr_t)start + 63) & ~63);
    for (i = 0; i < PLACES && end - start >= AVC_BYTES; i++, start += AVC_BYTES) {
        s_place[i] = (Place) { start, 0, 0 };
    }
    if (i < 3) {
        host_fatal("no memory for a converted movie");
    }
    s_places = i;
    s_shown = 0;
}

void movie_file_halt(void)
{
    s_started = 0;
    player_stop();
}

void movie_file_start(void) /* from its first picture */
{
    int i;

    own_open();
    player_stop();
    memset(&s_stats, 0, sizeof s_stats);
    memset(&s_video, 0, sizeof s_video);
    mp4_seek(&s.mp4.video, 0);
    if (s.mp4.sound.count) {
        mp4_seek(&s.mp4.sound, 0);
    }
    sound_begin();
    for (i = 0; i < s_places; i++) {
        s_place[i].ready = 0;
    }
    s_shown = 0;
    s_wanted = 0;
    s_bad = !s.mp4.video.count; /* it did not open after a standby */
    s_started = s_run = 1;
    s_idle = 0;
    host_sema_signal(s_work);
    host_sema_signal(s_own);
}

void movie_file_time(int now) /* samples at 48 kHz */
{
    s_wanted = (int)((int64_t)(now + GAME_PICTURE / 2) * s.rate / (48000 * s.scale));
    host_sema_signal(s_work);
}

void movie_file_draw(void)
{
    Place *best;
    int i, last;

    for (;;) {
        best = s_shown;
        last = s_wanted < (int)s.mp4.video.count ? s_wanted : (int)s.mp4.video.count - 1;
        for (i = 0; i < s_places; i++) {
            Place *p = &s_place[i];

            if (p->ready && p->number <= last && (!best || p->number > best->number)) {
                best = p;
            }
        }
        if (best || s_bad || !s_run) {
            break;
        }
        host_sema_signal(s_work);
        host_sema_wait(s_done); /* the first one */
    }
    if (best) {
        s_shown = best;
        gfx_picture(best->colors);
    }
}

/* the first picture and the beginning of the sound are there */
void movie_file_wait(void)
{
    while (!s_bad && (movie_audio_room() || !s_place[0].ready)) {
        host_sema_signal(s_work);
        host_sema_wait(s_done);
    }
}

void movie_file_end(void)
{
    if (!s_on) {
        return;
    }
    host_sema_wait(s_own);
    player_stop();
    file_close();
    s_on = s_sleep = s_started = 0;
    s_shown = 0;
    host_sema_signal(s_own);
    if (s_stats.decoded) {
        host_log("movie: %d pictures, %d not shown because they were late, %d bad, %d new beginnings, %u us each, %u at most; %u KB in %u reads, %u us each\n", s_stats.decoded, s_stats.late,
                 s_stats.bad, s_stats.anew, (unsigned)(s_stats.time / s_stats.decoded), (unsigned)s_stats.longest, (unsigned)s_stats.read / 1024, (unsigned)s_stats.reads,
                 (unsigned)(s_stats.reads ? s_stats.readTime / s_stats.reads : 0));
    }
}
