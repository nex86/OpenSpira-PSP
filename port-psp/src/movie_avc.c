/* The firmware's decoders, see movie_avc.h.
 *
 * On the PSP the pictures go to the decoder as they are in the MP4 file: the way of the firmware's own video player (mpeg_vsh.prx). Where that is
 * missing, as in PPSSPP, and on a PSP-1000, which has too little memory for it, they are packed as the games' movies are (PMF: an MPEG program stream
 * in a ring buffer). */
#include "movie_avc.h"
#include "gfx_int.h"
#include "snd.h"
#include <pspiofilemgr.h>
#include <pspkernel.h>
#include <psputility_avmodules.h>
#include <kubridge.h>
#include <stdio.h>
#include <string.h>

typedef struct { int packets, unknown[4]; uint8_t *data; int (*callback)(void *, int, void *); void *argument; int unknown2[2]; void *mpeg; } Ring;
typedef struct { const uint8_t *sps; int spsBytes; const uint8_t *pps; int ppsBytes, prefix; const uint8_t *picture; int bytes, first; } Nal;
typedef struct { int unknown[2], width, height, unknown2[6]; } Info;
typedef struct { void *plane[8]; int unknown[3]; } Yuv;
typedef struct { int unknown[4]; const Info *info; int unknown2[6]; const Yuv *yuv; int unknown3[12]; } Detail;
typedef struct { int height, width, mode[2]; void *plane[8]; } Csc; /* in blocks of 16 pixels */

int sceMpegInit(void);
void sceMpegFinish(void);
int sceMpegQueryMemSize(int mode);
int sceMpegCreate(void **mpeg, void *memory, int bytes, Ring *ring, int width, int mode, uint32_t top);
void sceMpegDelete(void **mpeg);
int sceMpegInitAu(void **mpeg, void *stream, void *au);
int sceMpegGetAvcNalAu(void **mpeg, const Nal *nal, void *au);
int sceMpegAvcDecode(void **mpeg, void *au, int width, void *out, int *count);
int sceMpegAvcDecodeMode(void **mpeg, int mode[2]);
int sceMpegAvcDecodeDetail2(void **mpeg, Detail **detail);
void *sceMpegMallocAvcEsBuf(void **mpeg);
int sceMpegRingbufferConstruct(Ring *ring, int packets, void *data, int bytes, int (*callback)(void *, int, void *), void *argument);
int sceMpegRingbufferQueryMemSize(int packets);
int sceMpegRingbufferPut(Ring *ring, int packets, int available);
int sceMpegRingbufferAvailableSize(Ring *ring);
void *sceMpegRegistStream(void **mpeg, int type, int number);
int sceMpegGetAvcAu(void **mpeg, void *stream, void *au, int *attribute);
int sceMpegBaseCscAvc(void *out, int zero, int width, const Csc *csc);
int sceAudiocodecCheckNeedMem(uint32_t *codec, int type);
int sceAudiocodecInit(uint32_t *codec, int type);
int sceAudiocodecDecode(uint32_t *codec, int type);
int sceAudiocodecGetEDRAM(uint32_t *codec, int type);
int sceAudiocodecReleaseEDRAM(uint32_t *codec);

#define MODE 4                  /* pictures up to 480 x 272 */
#define TOP 0x200000            /* the decoder's own memory at the start */
#define STREAM 0x10000          /* in it: where it puts a picture's data */
#define WORK 0x20000            /* its library's memory behind it */
#define PACKET 2048
#define PACKETS 100

static uint8_t s_au[64] __attribute__((aligned(64)));
static Ring s_ring;
static void *s_mpeg, *s_stream;
static int s_open, s_first, s_errors, s_sound; /* s_sound: the sound module had the Media Engine */
static int s_small;
static int s_vsh, s_nal; /* mpeg_vsh.prx is there; the pictures go to it as they are in the file */
static Mp4 s_file;
static uint8_t *s_memory;

static int emulator(void)
{
    static int is = -1;
    uint32_t out = 0;

    if (is < 0) {
        is = sceIoDevctl("kemulator:", 3, NULL, 0, &out, sizeof out) >= 0;
    }
    return is;
}

static int modules(void) /* 0 = loaded */
{
    static int state = 1;
    int id, status = 0, r;

    if (state <= 0) {
        return state;
    }
    r = sceUtilityLoadAvModule(PSP_AV_MODULE_AVCODEC);
    if (r < 0) {
        host_log("movie: the firmware's decoders: %08x\n", r);
        return state = -1;
    }
    if (!emulator()) {
        id = kuKernelLoadModule("flash0:/kd/mpeg_vsh.prx", 0, NULL);
        r = id < 0 ? id : sceKernelStartModule(id, 0, NULL, &status, NULL);
        s_vsh = r >= 0;
    }
    if (!s_vsh) {
        host_log("movie: the firmware has no movie player (%08x)\n", r);
        r = sceUtilityLoadAvModule(PSP_AV_MODULE_MPEGBASE);
        if (r < 0) {
            host_log("movie: the firmware's movie library: %08x\n", r);
            return state = -1;
        }
    }
    return state = 0;
}

/* the firmware's program runs on the Media Engine again */
static int firmware(void)
{
    s_sound = snd_on_second_cpu();
    return snd_second_cpu(0) < 0;
}

/* ---------------------------------------------------------------- pictures as a program stream */

static struct {
    const uint8_t *part[3];     /* what is left of the picture: the start of a new one, its parameters, its data */
    uint32_t left[3], number;
    int begins, ahead, ended;
    AvcNext next;
    uint8_t head[256];
} s_pack;

static int pack_next(void) /* 1 = there is a picture to pack */
{
    static const uint8_t delimiter[] = { 0, 0, 0, 1, 9, 0xF0 }, start[] = { 0, 0, 0, 1 };
    uint32_t bytes, i, n;
    uint8_t *data;
    int key;

    if (s_pack.left[0] || s_pack.left[1] || s_pack.left[2]) {
        return 1;
    }
    if (s_pack.ended || !(data = s_pack.next(&bytes, &key))) {
        s_pack.ended = 1;
        return 0;
    }
    s_pack.part[0] = delimiter;
    s_pack.left[0] = sizeof delimiter;
    if (key) {
        uint8_t *p = s_pack.head;

        memcpy(p, start, 4);
        memcpy(p + 4, s_file.sps, s_file.spsBytes);
        p += 4 + s_file.spsBytes;
        memcpy(p, start, 4);
        memcpy(p + 4, s_file.pps, s_file.ppsBytes);
        s_pack.part[1] = s_pack.head;
        s_pack.left[1] = 8 + s_file.spsBytes + s_file.ppsBytes;
    }
    for (i = 0; i + 4 <= bytes; i += n + 4) { /* the lengths become start codes */
        n = data[i] << 24 | data[i + 1] << 16 | data[i + 2] << 8 | data[i + 3];
        memcpy(data + i, start, 4);
        if (n > bytes - i - 4) {
            break;
        }
    }
    s_pack.part[2] = data;
    s_pack.left[2] = bytes;
    s_pack.begins = 1;
    return 1;
}

int avc_holds(void) { return s_pack.left[2] != 0; }
void avc_moved(uint32_t bytes) { s_pack.part[2] -= bytes; }

static void packet(uint8_t *p)
{
    static const uint8_t head[] = { 0, 0, 1, 0xBA, 0x44, 0, 4, 0, 4, 1, 1, 0x86, 0xA3, 0xF8, 0, 0, 1, 0xE0 };
    uint8_t *end = p + PACKET;
    uint32_t left = s_pack.left[0] + s_pack.left[1] + s_pack.left[2], room, fill, i, n;
    uint64_t time = 90000 + (uint64_t)s_pack.number * 90000 * s_file.video.step / s_file.video.rate;
    int stamp = s_pack.begins ? 5 : 0;

    memcpy(p, head, sizeof head);
    p += sizeof head;
    room = end - p - 5 - stamp;
    fill = left < room && room - left < 8 ? room - left : 0; /* too little for a packet of nothing */
    n = left < room - fill ? left : room - fill;
    p[0] = (3 + stamp + fill + n) >> 8;
    p[1] = 3 + stamp + fill + n;
    p[2] = 0x81;
    p[3] = stamp ? 0x80 : 0;
    p[4] = stamp + fill;
    p += 5;
    if (stamp) {
        p[0] = 0x21 | (time >> 29 & 14);
        p[1] = time >> 22;
        p[2] = 1 | time >> 14;
        p[3] = time >> 7;
        p[4] = 1 | time << 1;
        p += 5;
        s_pack.number++;
        s_pack.ahead++;
        s_pack.begins = 0;
    }
    memset(p, 0xFF, fill);
    p += fill;
    for (i = 0; i < 3 && n; i++) {
        uint32_t k = s_pack.left[i] < n ? s_pack.left[i] : n;

        memcpy(p, s_pack.part[i], k);
        s_pack.part[i] += k;
        s_pack.left[i] -= k;
        p += k;
        n -= k;
    }
    if (p < end) {
        n = end - p - 6;
        memcpy(p, "\0\0\1\xBE", 4);
        p[4] = n >> 8;
        p[5] = n;
        memset(p + 6, 0xFF, n);
    }
}

static int fill_ring(void *data, int packets, void *unused)
{
    int i;

    (void)unused;
    for (i = 0; i < packets && !s_file.prefix && !s_pack.ended; i++) { /* a PMF has the packs already */
        uint32_t bytes;
        int begins = 0;
        const uint8_t *from = s_pack.next(&bytes, &begins);

        if (!from) {
            s_pack.ended = 1;
            break;
        }
        memcpy((uint8_t *)data + i * PACKET, from, PACKET);
        s_pack.ahead += begins;
    }
    for (; i < packets && s_file.prefix && pack_next(); i++) {
        packet((uint8_t *)data + i * PACKET);
    }
    sceKernelDcacheWritebackRange(data, i * PACKET);
    return i;
}

static int packed_picture(AvcNext next, uint8_t *out)
{
    static uint8_t *s_unwanted;
    int count = 0, attribute, r, room;

    s_pack.next = next;
    while (s_pack.ahead < 5 && !s_pack.ended && (room = sceMpegRingbufferAvailableSize(&s_ring)) > 0 && sceMpegRingbufferPut(&s_ring, room < 8 ? room : 8, room) > 0) {}
    if (out) {
        s_unwanted = out;
    }
    if (!s_unwanted) {
        return 0;
    }
    r = sceMpegGetAvcAu(&s_mpeg, s_stream, s_au, &attribute);
    if (r >= 0) {
        sceKernelDcacheWritebackInvalidateAll(); /* the place where the last output was */
        r = sceMpegAvcDecode(&s_mpeg, s_au, AVC_WIDTH, &s_unwanted, &count);
    }
    if (r < 0) {
        return s_pack.ended ? -2 : -1;
    }
    s_pack.ahead -= s_pack.ahead > 0 && count > 0;
    return count > 0;
}

/* ---------------------------------------------------------------- */

static int create(void) /* < 0 = an error */
{
    const int mode = s_nal ? MODE : 0, bytes = sceMpegQueryMemSize(mode);
    uint8_t *work = s_memory + (s_nal ? TOP : 0);
    int r = 0;

    memset(&s_ring, 0, sizeof s_ring);
    if (!s_nal) {
        int size = sceMpegRingbufferQueryMemSize(PACKETS);

        memset(&s_pack, 0, sizeof s_pack);
        r = size > AVC_SMALL - WORK ? -1 : sceMpegRingbufferConstruct(&s_ring, PACKETS, work + WORK, size, fill_ring, 0);
    }
    r = r < 0 ? r : bytes < 0 || bytes > WORK ? -1 : sceMpegCreate(&s_mpeg, work, bytes, &s_ring, AVC_WIDTH, mode, s_nal ? (uint32_t)s_memory : 0);
    if (r < 0) {
        host_log("movie: sceMpegCreate with %d bytes: %08x\n", bytes, r);
        return r;
    }
    s_open = 2;
    memset(s_au, 0xFF, sizeof s_au);
    if (s_nal) {
        r = sceMpegInitAu(&s_mpeg, s_memory + STREAM, s_au);
    } else {
        sceMpegAvcDecodeMode(&s_mpeg, (int[2]) { -1, s_small ? 0 : 3 }); /* 16 or 32 bits a pixel */
        s_stream = sceMpegRegistStream(&s_mpeg, 0, 0);
        r = sceMpegInitAu(&s_mpeg, sceMpegMallocAvcEsBuf(&s_mpeg), s_au);
    }
    if (r < 0) {
        host_log("movie: sceMpegInitAu: %08x\n", r);
    }
    return r;
}

int avc_jumps(void) { return s_nal; }

int avc_again(int anew)
{
    s_first = 1;
    if (!anew) {
        return 0;
    }
    if (s_open > 1) {
        sceMpegDelete(&s_mpeg);
        s_open = 1;
    }
    return create() < 0;
}

const char *avc_open(const Mp4 *m, uint8_t *memory, int small)
{
    int r;

    avc_close();
    if (firmware()) { /* first: the libraries may ask it when they start */
        return "the Media Engine does not start again";
    }
    if (modules()) {
        return "the firmware has no movie decoder for programs";
    }
    s_nal = s_vsh && !small && m->prefix;
    s_small = small;
    s_file = *m;
    s_first = 1;
    s_errors = 0;
    if (!s_nal && m->prefix && (m->prefix != 4 || 8 + m->spsBytes + m->ppsBytes > (int)sizeof s_pack.head)) {
        return "its pictures cannot be packed";
    }
    r = sceMpegInit();
    if (r < 0) {
        host_log("movie: sceMpegInit: %08x\n", r);
        return "the movie decoder does not start";
    }
    s_open = 1;
    s_memory = memory;
    if (create() < 0) {
        return "the movie decoder does not start";
    }
    return 0;
}

static uint32_t s_codec[80] __attribute__((aligned(64)));
static int s_codecOpen;

void avc_close(void)
{
    if (s_codecOpen) {
        sceAudiocodecReleaseEDRAM(s_codec);
        s_codecOpen = 0;
    }
    if (s_open > 1) {
        sceMpegDelete(&s_mpeg);
    }
    if (s_open) {
        sceMpegFinish();
    }
    s_open = 0;
    if (s_sound) {
        s_sound = 0;
        snd_second_cpu(1);
    }
}

static int failed(const char *what, int code)
{
    if (s_errors++ < 8) {
        host_log("movie: %s: %08x\n", what, code);
    }
    return -1;
}

int avc_picture(AvcNext next, uint8_t *out)
{
    Nal nal = { s_file.sps, s_file.spsBytes, s_file.pps, s_file.ppsBytes, s_file.prefix, 0, 0, s_first ? 3 : 0 };
    Detail *detail = 0;
    uint32_t bytes;
    int key, count = 0, i, r;
    Csc csc;

    if (!s_nal) {
        return packed_picture(next, out);
    }
    nal.picture = next(&bytes, &key);
    if (!nal.picture) {
        return -2;
    }
    nal.bytes = bytes;
    sceKernelDcacheWritebackInvalidateAll(); /* the picture, its parameters, and the place where the last output was */
    r = sceMpegGetAvcNalAu(&s_mpeg, &nal, s_au);
    if (r) {
        return failed("a picture's data", r);
    }
    s_first = 0;
    r = sceMpegAvcDecode(&s_mpeg, s_au, AVC_WIDTH, NULL, &count);
    if (r < 0) {
        return failed("a picture", r);
    }
    if (count <= 0 || !out) {
        return count > 0;
    }
    r = sceMpegAvcDecodeDetail2(&s_mpeg, &detail);
    if (r < 0 || !detail || !detail->info || !detail->yuv) {
        return failed("a picture's planes", r);
    }
    csc = (Csc) { (detail->info->height + 15) >> 4, (detail->info->width + 15) >> 4, { 0, 0 }, { 0 } };
    for (i = 0; i < 8; i++) {
        csc.plane[i] = detail->yuv->plane[i];
    }
    if (csc.height > 17 || csc.width > 32) {
        return failed("a picture of another size", csc.width << 16 | csc.height);
    }
    r = sceMpegBaseCscAvc(out, 0, AVC_WIDTH, &csc);
    return r < 0 ? failed("a picture's colors", r) : 1;
}

/* ---------------------------------------------------------------- sound */

#define AT3PLUS 0x1000
#define AAC 0x1003
#define AAC_READS 0x600         /* the decoder reads as much, however long the frame is */

static int codec_open(int codec, int before, int rate) /* before, rate: the codec's first word of its own for the memory, and for the start */
{
    int r;

    memset(s_codec, 0, sizeof s_codec);
    s_codec[5] = codec == AT3PLUS;
    s_codec[10] = before;
    r = sceAudiocodecCheckNeedMem(s_codec, codec);
    if (r >= 0) {
        r = sceAudiocodecGetEDRAM(s_codec, codec);
        s_codecOpen = r >= 0;
    }
    if (r >= 0) {
        s_codec[10] = rate;
        r = sceAudiocodecInit(s_codec, codec);
    }
    if (r < 0) {
        host_log("movie: the sound's decoder: %08x\n", r);
    }
    return r < 0;
}

int aac_open(int rate) { return codec_open(AAC, 0, rate); }

int at3_open(const uint8_t *frame)
{
    const int form = frame[2] | frame[3] << 8;

    return codec_open(AT3PLUS, form, form);
}

static uint8_t s_in[AAC_READS] __attribute__((aligned(64)));

int at3_frame(const uint8_t *in, uint32_t bytes, int16_t *out)
{
    int r;

    if (!s_codecOpen || bytes <= 8 || bytes - 8 > sizeof s_in) {
        return 0;
    }
    memcpy(s_in, in + 8, bytes - 8);
    s_codec[6] = (uint32_t)s_in;
    s_codec[8] = (uint32_t)out;
    s_codec[12] = 0; /* the frame comes without its head */
    sceKernelDcacheWritebackInvalidateRange(s_in, sizeof s_in);
    sceKernelDcacheWritebackInvalidateRange(out, 8192);
    sceKernelDcacheWritebackInvalidateRange(s_codec, sizeof s_codec);
    r = sceAudiocodecDecode(s_codec, AT3PLUS);
    sceKernelDcacheInvalidateRange(out, 8192);
    return r >= 0;
}

int aac_frame(const uint8_t *in, uint32_t bytes, int16_t *out)
{
    int r;

    if (!s_codecOpen || bytes > AAC_READS) {
        return 0;
    }
    memcpy(s_in, in, bytes);
    memset(s_in + bytes, 0, AAC_READS - bytes);
    s_codec[6] = (uint32_t)s_in;
    s_codec[7] = bytes;
    s_codec[8] = (uint32_t)out;
    s_codec[9] = 4096;
    sceKernelDcacheWritebackInvalidateRange(s_in, sizeof s_in);
    sceKernelDcacheWritebackInvalidateRange(out, 4096);
    sceKernelDcacheWritebackInvalidateRange(s_codec, sizeof s_codec);
    r = sceAudiocodecDecode(s_codec, AAC);
    sceKernelDcacheInvalidateRange(out, 4096);
    return r >= 0;
}
