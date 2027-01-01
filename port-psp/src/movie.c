/* The player behind the game's movie files. The game keeps the disc's stream, the states, the texts and the camera; game/patches.py sends
 * here what it gave to the IPU, to the GS and to the sound processor. A thread of low priority decodes some pictures ahead, the sound that
 * was heard gives the time, and the GE puts the three planes of a picture together. */
#include "movie.h"
#include "gfx_int.h"
#include <pspkernel.h>
#include <string.h>

#define PICTURES 4
#define BLOCKS 3
#define RATE 48000
#define NOBODY_READS 200000             /* microseconds: then the system's clock counts on */
#define HALF_FRAME (RATE / 50)          /* of the game: a picture comes with the frame that is nearest to its time */

enum { FREE, WAITING, DECODING, DONE };
typedef struct { uint8_t *planes; const uint8_t *chunk, *reference; int number, state, width, mixed; } Picture;

static Picture s_picture[PICTURES];
static Picture *s_shown, *s_reference;  /* s_reference: the last intra picture, also one that waits */
static int s_pictures, s_height, s_current, s_next;
static const uint8_t *s_intra, *s_inter, *s_matrix; /* s_matrix: the one that the decoder has */
static int s_lock, s_work, s_done;      /* semaphores: this file's variables, a job for the decoder, the end of a job */
static SceUID s_decoder;
static struct { IpuStream *stream; const uint8_t *intra; int width, height, format, result; void *out; } s_tiles;
static struct { int decoded, mixed, late, bad; uint32_t time, longest; } s_stats;

static int16_t *s_ring;                 /* BLOCKS blocks; block n is in the place n % BLOCKS */
static int s_block[BLOCKS], s_nextBlock, s_blockFrames, s_volume;
static int s_running, s_read, s_buffer; /* frames: read so far, size of the reader's buffer */
static int s_heard;                     /* frames heard at the time s_time */
static uint32_t s_time;

/* ---------------------------------------------------------------- pictures */

static void matrices(const uint8_t *intra, const uint8_t *inter)
{
    if (s_matrix != intra) {
        ipu_matrices(intra, inter);
        s_matrix = intra;
    }
}

static int decoder(SceSize size, void *args)
{
    (void)size;
    (void)args;
    host_float_mode();
    ipu_init();
    for (;;) {
        Picture *p = 0;
        uint32_t start;
        int i, bad;

        host_sema_wait(s_work);
        if (s_tiles.stream) {
            matrices(s_tiles.intra, s_tiles.intra);
            s_tiles.result = ipu_tiles(s_tiles.stream, s_tiles.width, s_tiles.height, s_tiles.format, s_tiles.out);
            sceKernelDcacheWritebackAll();
            s_tiles.stream = 0;
            host_sema_signal(s_done);
            continue;
        }
        host_sema_wait(s_lock);
        for (i = 0; i < s_pictures; i++) {
            if (s_picture[i].state == WAITING && (!p || s_picture[i].number < p->number)) {
                p = &s_picture[i];
            }
        }
        if (p && p->chunk[8] && p->number < s_current) { /* its time is over, and no other picture needs it */
            p->state = FREE;
            s_stats.late++;
            p = 0;
        }
        if (p) {
            p->state = DECODING;
        }
        host_sema_signal(s_lock);
        if (p) {
            matrices(s_intra, s_inter);
            start = host_time_us();
            bad = ipu_picture(p->chunk, p->reference, p->planes);
            p->mixed = ipu_mixed(p->planes, p->width, s_height);
            sceKernelDcacheWritebackRange(p->planes, IPU_PICTURE_BYTES(p->width, s_height));
            start = host_time_us() - start;
            if (bad && s_stats.bad++ < 8) {
                host_log("movie: picture %d has a wrong code\n", p->number);
            }
            s_stats.decoded++;
            s_stats.mixed += p->mixed;
            s_stats.time += start;
            s_stats.longest = start > s_stats.longest ? start : s_stats.longest;
            p->state = DONE;
        }
        host_sema_signal(s_done);
    }
    return 0;
}

static void begin(void)
{
    if (!s_decoder) {
        s_lock = host_sema_create(1, 1);
        s_work = host_sema_create(0, PICTURES + 1);
        s_done = host_sema_create(0, 1);
        s_decoder = sceKernelCreateThread("movie", decoder, 0x60, 0x4000, PSP_THREAD_ATTR_USER | PSP_THREAD_ATTR_VFPU, NULL);
        if (s_decoder < 0) {
            host_fatal("thread for the movies: %08x", s_decoder);
        }
        sceKernelStartThread(s_decoder, 0, NULL);
    }
}

/* waits until no picture with a chunk in this memory waits or is decoded; the ones that are late are left out */
void movie_release(const uint8_t *start, int size)
{
    int i, busy;

    begin();
    do {
        busy = 0;
        host_sema_wait(s_lock);
        for (i = 0; i < s_pictures; i++) {
            Picture *p = &s_picture[i];

            busy |= (p->state == WAITING || p->state == DECODING) && p->chunk >= start && p->chunk < start + size;
        }
        host_sema_signal(s_lock);
        if (busy) {
            host_sema_wait(s_done);
        }
    } while (busy);
}

static void forget_pictures(void)
{
    int i;

    begin();
    host_sema_wait(s_lock);
    for (i = 0; i < s_pictures; i++) {
        if (s_picture[i].state == WAITING) {
            s_picture[i].state = FREE;
        }
    }
    host_sema_signal(s_lock);
    movie_release(0, 0x7FFFFFFF);
    s_shown = s_reference = 0;
    s_pictures = 0;
}

void movie_memory(uint8_t *start, uint8_t *end, int width, int height, int blockBytes)
{
    /* the movies 32 and 70 begin with 512 pixels in a line and go on with 640 */
    int bytes = IPU_PICTURE_BYTES(width == 512 ? 640 : width, height), i;

    if (movie_file_ready() && movie_file_on()) {
        return;
    }
    forget_pictures();
    s_ring = (int16_t *)(((uintptr_t)start + 63) & ~63);
    s_blockFrames = blockBytes / 4;
    start = (uint8_t *)s_ring + BLOCKS * blockBytes;
    if (movie_file_on()) {
        movie_file_memory(start, end);
        return;
    }
    for (i = 0; i < PICTURES && end - start >= bytes; i++, start += bytes) {
        s_picture[i] = (Picture) { .planes = start };
    }
    if (i < 3) {
        host_fatal("no memory for a movie of %d x %d", width, height);
    }
    s_pictures = i;
    s_height = height;
    host_log("movie: %d x %d, sound from %x, pictures from %x: %d of %d KB, %d KB left\n", width, height, (unsigned)(uintptr_t)s_ring - (unsigned)ee_host(0x1B00000), (unsigned)((uintptr_t)start - i * bytes) - (unsigned)ee_host(0x1B00000), i, bytes >> 10, (int)(end - start) >> 10);
}

static int heard(void);

/* a converted movie may have more pictures than the game counts: the sound's time chooses, but never outside of the game's picture */
static void file_time(void)
{
    int first = s_current * (s_blockFrames / 4) - HALF_FRAME, now = 0, last = first + s_blockFrames / 4 - 1;

    host_sema_wait(s_lock);
    if (s_running) {
        now = heard();
    }
    host_sema_signal(s_lock);
    movie_file_time(now < first ? first : now > last ? last : now);
}

void movie_show(int number)
{
    s_current = number;
    if (movie_file_on()) {
        file_time();
    }
}

/* a place for a new picture, with the lock: an empty one, or the oldest that is neither shown nor needed */
static Picture *place(int intra)
{
    Picture *best = 0;
    int i, k;

    for (i = 0; i < s_pictures; i++) {
        Picture *p = &s_picture[i];
        int needed = p == s_shown || (p == s_reference && !intra) || p->number >= s_current;

        if (p->state == FREE) {
            return p;
        }
        for (k = 0; k < s_pictures; k++) {
            needed |= (s_picture[k].state == WAITING || s_picture[k].state == DECODING) && s_picture[k].reference == p->planes;
        }
        if (p->state == DONE && !needed && (!best || p->number < best->number)) {
            best = p;
        }
    }
    return best;
}

int movie_picture(int number, const uint8_t *chunk)
{
    int intra = chunk[8] == 0;
    Picture *p;

    if (number < s_next) {
        return 1;
    }
    if (!intra && !s_reference) {
        host_log("movie: picture %d has nothing to start from\n", number);
        return 1;
    }
    for (;;) {
        host_sema_wait(s_lock);
        p = place(intra);
        if (p) {
            p->state = WAITING;
            p->number = number;
            p->chunk = chunk;
            p->width = chunk[11] * 16;
            if (intra) {
                s_reference = p;
            }
            p->reference = s_reference->planes;
        }
        host_sema_signal(s_lock);
        if (p || !intra || number != s_current) {
            break;
        }
        host_sema_wait(s_done); /* the pictures up to the next intra picture need this one */
    }
    if (p) {
        host_sema_signal(s_work);
    } else if (number != s_current) {
        return 0;
    } else {
        s_stats.late++;
    }
    s_next = number + 1;
    return 1;
}

static void tiles_done(void)
{
    while (s_tiles.stream) {
        host_sema_wait(s_done);
    }
    if (s_tiles.result && s_stats.bad++ < 8) {
        host_log("movie: wrong code in a picture for a texture\n");
    }
    s_tiles.result = 0;
}

static void tiles_begin(IpuStream *s, const uint8_t *intra, int width, int height, int format, void *out)
{
    begin();
    tiles_done();
    s_tiles.intra = intra;
    s_tiles.width = width;
    s_tiles.height = height;
    s_tiles.format = format;
    s_tiles.out = out;
    s_tiles.stream = s;
    host_sema_signal(s_work);
}

void movie_tiles(IpuStream *s, const uint8_t *intra, int width, int height, int format, void *out)
{
    tiles_begin(s, intra, width, height, format, out);
    tiles_done();
}

/* The movie behind a room: each picture is decoded while the game goes on and comes one frame later. The decoder has the time that the game
 * does not need; where that is not enough, a picture is left out, but never two in a row. */
static struct {
    IpuStream stream;
    int at;                 /* number of the picture that the stream's pos belongs to */
    int late, place, shown; /* shown: 1 = the other place has a picture */
} s_back;

void movie_background(const IpuStream *chunk, int number, const uint8_t *intra, int width, int height, uint8_t *planes)
{
    int bytes = IPU_PICTURE_BYTES(width, height);

    if (gfx_skip) { /* the next call finds its picture by the number */
        return;
    }
    begin();
    if (s_tiles.stream == &s_back.stream && s_back.shown && !s_back.late) {
        s_back.late = 1;
    } else {
        if (s_back.stream.data) {
            tiles_done();
            s_back.at++;
            s_back.stream.pos += 32;
            s_back.shown = 1;
            s_back.place ^= 1;
        }
        if (s_back.stream.data != chunk->data || number < s_back.at) {
            s_back.stream = *chunk;
            s_back.at = 0;
        }
        for (; s_back.at < number; s_back.at++) {
            s_back.stream.pos = ipu_next(&s_back.stream);
        }
        s_back.late = 0;
        tiles_begin(&s_back.stream, intra, width, height, IPU_PLANES, planes + s_back.place * bytes);
        if (!s_back.shown) { /* the first one */
            tiles_done();
        }
    }
    movie_draw_planes(planes + (s_back.shown ? s_back.place ^ 1 : s_back.place) * bytes, width, height, PLANES_WIDE);
}

/* its memory is about to be used for something else */
void movie_background_end(void)
{
    if (s_back.stream.data) {
        tiles_done();
        memset(&s_back, 0, sizeof s_back);
    }
}

/* ---------------------------------------------------------------- sound and time */

static int heard(void) /* with the lock */
{
    uint32_t passed = host_time_us() - s_time;

    if (!s_running) {
        return s_heard;
    }
    if (passed > NOBODY_READS) {
        static int told;

        passed -= passed % 125;
        s_heard += passed / 125 * (RATE / 8000);
        s_time += passed;
        s_read = s_heard > s_read ? s_heard : s_read;
        if (!told++) {
            host_log("movie: nobody reads the sound, the system's clock gives the time\n");
        }
        passed = host_time_us() - s_time;
    }
    return s_heard + passed * (RATE / 8000) / 125;
}

int movie_audio_room(void)
{
    int old = s_block[s_nextBlock % BLOCKS];

    return old < 0 || old < s_read / s_blockFrames;
}

void movie_audio_block(const int16_t *block, int number)
{
    s_block[number % BLOCKS] = -1;
    memcpy(s_ring + number % BLOCKS * s_blockFrames * 2, block, s_blockFrames * 4);
    s_block[number % BLOCKS] = number;
    s_nextBlock = number + 1;
}

int16_t *movie_sound_place(void)
{
    s_block[s_nextBlock % BLOCKS] = -1;
    return s_ring + s_nextBlock % BLOCKS * s_blockFrames * 2;
}

void movie_sound_done(void)
{
    s_block[s_nextBlock % BLOCKS] = s_nextBlock;
    s_nextBlock++;
}

void movie_audio_volume(int volume) { s_volume = volume >= 0x7F ? 0x80 : volume; }

int movie_audio_read(int16_t *stereo, int frames)
{
    int left = frames, i;

    if (!s_running) {
        return 0;
    }
    host_sema_wait(s_lock);
    while (left > 0) {
        int block = s_read / s_blockFrames, at = s_read % s_blockFrames, n = 256 - (at & 255);
        const int16_t *in = s_ring + (block % BLOCKS * s_blockFrames + (at & ~255)) * 2 + (at & 255);

        n = n < left ? n : left;
        if (s_block[block % BLOCKS] == block) {
            for (i = 0; i < n; i++) {
                stereo[i * 2] = in[i] * s_volume >> 7;
                stereo[i * 2 + 1] = in[i + 256] * s_volume >> 7;
            }
        } else {
            memset(stereo, 0, n * 4);
        }
        stereo += n * 2;
        left -= n;
        s_read += n;
    }
    s_buffer = frames;
    s_heard = s_read - 2 * frames;
    s_time = host_time_us();
    host_sema_signal(s_lock);
    return 1;
}

int movie_due(int number)
{
    static int calls; /* without a frame of the game between them */
    int late;

    host_sema_wait(s_lock);
    if (!s_running) {
        s_heard = s_read - 2 * s_buffer;
        s_time = host_time_us();
        s_running = 1;
    }
    late = heard() - number * (s_blockFrames / 4);
    if (late > s_blockFrames * BLOCKS) { /* something stood still: go on from here instead of a jump */
        s_heard -= late;
        s_read = s_read > late ? s_read - late : 0;
        late = 0;
    }
    host_sema_signal(s_lock);
    if (late < -HALF_FRAME || ++calls > 8) {
        calls = 0;
        return 0;
    }
    return 1;
}

void movie_stop(void) { s_running = 0; }

/* the clock begins anew at the next movie_due, at the place where the sound stopped */
void movie_pause(int on)
{
    if (on) {
        s_running = 0;
    }
}

void movie_start(const uint8_t *intra, const uint8_t *inter)
{
    int i;

    begin();
    if (movie_file_on()) {
        movie_file_halt();
    }
    s_intra = intra;
    s_inter = inter;
    s_matrix = 0;
    s_current = s_next = 0;
    memset(&s_stats, 0, sizeof s_stats);
    for (i = 0; i < BLOCKS; i++) {
        s_block[i] = -1;
    }
    s_running = s_read = s_nextBlock = s_buffer = 0;
    if (movie_file_on()) {
        movie_file_start();
    }
}

void movie_close(void)
{
    movie_stop();
    movie_file_end();
    forget_pictures();
    if (s_stats.decoded) {
        host_log("movie: %d pictures, %d of two moments, %d too late, %d with wrong codes, %u us each, %u at most\n", s_stats.decoded, s_stats.mixed, s_stats.late, s_stats.bad,
                 (unsigned)(s_stats.time / s_stats.decoded), (unsigned)s_stats.longest);
    }
    s_stats.decoded = 0;
}

/* ---------------------------------------------------------------- drawing */

/* Colors of the values of a plane. R = Y + Cr, G = Y - Cb - Cr, B = Y + Cb with the IPU's factors; what is negative goes into a table of
 * its own, which the GE subtracts. In the order of gfx_planes */
enum { LUMA, CB_ADD, CR_ADD, CB_SUBTRACT, CR_SUBTRACT, TABLES };
static uint32_t s_colors[TABLES][256] __attribute__((aligned(64)));

static uint32_t half(int v) { return v <= 0 ? 0 : v >= 510 ? 255 : (v + 1) >> 1; }

static void color_tables(void)
{
    int i;

    for (i = 0; i < 256; i++) {
        int c = i - 128;

        s_colors[LUMA][i] = half((i - 16) * IPU_Y >> 6) * 0x010101;
        s_colors[CB_ADD][i] = half(c * IPU_BCB >> 6) << 16 | half(-c * IPU_GCB >> 6) << 8;
        s_colors[CB_SUBTRACT][i] = half(-c * IPU_BCB >> 6) << 16 | half(c * IPU_GCB >> 6) << 8;
        s_colors[CR_ADD][i] = half(c * IPU_RCR >> 6) | half(-c * IPU_GCR >> 6) << 8;
        s_colors[CR_SUBTRACT][i] = half(-c * IPU_RCR >> 6) | half(c * IPU_GCR >> 6) << 8;
    }
    sceKernelDcacheWritebackRange(s_colors, sizeof s_colors);
}

void movie_draw_planes(const uint8_t *planes, int width, int height, int how)
{
    if (!s_colors[LUMA][255]) {
        color_tables();
    }
    gfx_planes(planes, width, height, s_colors, how);
}

void movie_draw(void)
{
    Picture *best;
    int i, busy;

    if (movie_file_on()) {
        file_time();
        movie_file_draw();
        return;
    }
    for (;;) {
        host_sema_wait(s_lock);
        best = s_shown;
        busy = 0;
        for (i = 0; i < s_pictures; i++) {
            Picture *p = &s_picture[i];

            busy |= p->state == WAITING || p->state == DECODING;
            if (p->state == DONE && p->number <= s_current && (!best || p->number > best->number)) {
                best = p;
            }
        }
        s_shown = best;
        host_sema_signal(s_lock);
        if (best || !busy) {
            break;
        }
        host_sema_wait(s_done); /* the first one */
    }
    if (best) {
        movie_draw_planes(best->planes, best->width, s_height, best->mixed ? PLANES_MIXED : 0);
    }
}
