#include "movie_pmf.h"
#include <string.h>

#define PICTURE 3000                    /* 1/90000 s */
#define BEGIN 90000                     /* the first picture's time */
#define DELAY 2416                      /* the sound's first frame is so many samples earlier (Pmf.cs) */
#define SOUND_AHEAD 45000               /* so much before its picture the sound lies in the file */

static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
static uint32_t key_time(const Pmf *p, uint32_t i) { return be32(p->keys + i * 10 + 2); }

const char *pmf_open(Pmf *p, const uint8_t *header, uint32_t bytes, uint32_t fileBytes)
{
    uint32_t at, i;

    memset(p, 0, sizeof *p);
    if (bytes < PMF_PACK || memcmp(header, "PSMF0014", 8) || be32(header + 8) != bytes || bytes % PMF_PACK || fileBytes % PMF_PACK || fileBytes <= bytes
        || header[0x82] != 0xE0 || header[0x8E] != 480 / 16 || header[0x8F] != 272 / 16 || header[0x92] != 0xBD) {
        return "it is not a file of ffxprep.exe";
    }
    at = be32(header + 0x86);
    p->keyCount = be32(header + 0x8A);
    if (at < 0xA2 || at > bytes || !p->keyCount || p->keyCount > (bytes - at) / 10) {
        return "damaged index";
    }
    p->keys = header + at;
    p->begin = p->video = p->sound = bytes;
    p->end = fileBytes;
    for (i = 0; i < p->keyCount; i++) { /* so that nothing leads out of the file later */
        if (key_time(p, i) < BEGIN || be32(p->keys + i * 10 + 6) >= (fileBytes - bytes) / PMF_PACK || (i ? key_time(p, i) <= key_time(p, i - 1) : key_time(p, 0) != BEGIN)) {
            return "damaged index";
        }
    }
    return 0;
}

/* A pack's data: 0xE0 a picture, 0xBD sound (0: neither). data, end: places in it. time: 0 = it has none */
static int pack(const uint8_t *b, uint32_t *data, uint32_t *end, uint32_t *time)
{
    uint32_t length = b[18] << 8 | b[19];

    *data = 23 + b[22];
    *end = 20 + length;
    *time = b[21] & 0x80 ? (uint32_t)(b[23] & 14) << 29 | b[24] << 22 | (b[25] & 0xFE) << 14 | b[26] << 7 | b[27] >> 1 : 0;
    return be32(b) != 0x1BA || b[14] || b[15] || b[16] != 1 || *end > PMF_PACK || *data + (b[17] == 0xBD ? 4 : 0) > *end ? 0 : b[17];
}

uint8_t *pmf_picture(Pmf *p, PmfBytes get, int *begins)
{
    uint32_t data, end, time;

    while (p->video < p->end) {
        uint8_t *b = get(p->video, PMF_PACK);

        if (!b) {
            return 0;
        }
        p->video += PMF_PACK;
        if (pack(b, &data, &end, &time) == 0xE0) {
            *begins = time != 0;
            return b;
        }
    }
    return 0;
}

static int sound_bytes(Pmf *p, PmfBytes get, uint8_t *to, uint32_t n) /* 1 = they are all there */
{
    uint32_t data, end, time, k;

    while (n) {
        const uint8_t *b = p->sound < p->end ? get(p->sound, PMF_PACK) : 0;

        if (!b) {
            return 0;
        }
        if (pack(b, &data, &end, &time) != 0xBD || (p->inside && p->inside >= end)) {
            p->sound += PMF_PACK;
            p->inside = 0;
            continue;
        }
        if (!p->inside) {
            p->inside = data + 4;
        }
        k = end - p->inside < n ? end - p->inside : n;
        memcpy(to, b + p->inside, k);
        p->inside += k;
        to += k;
        n -= k;
    }
    return 1;
}

int pmf_sound(Pmf *p, PmfBytes get, uint8_t *frame)
{
    int bytes;

    if (!sound_bytes(p, get, frame, 8)) {
        return 0;
    }
    bytes = (((frame[2] & 3) << 8 | frame[3]) + 1) * 8;
    if (frame[0] != 0x0F || frame[1] != 0xD0 || bytes + 8 > PMF_FRAME || !sound_bytes(p, get, frame + 8, bytes)) {
        p->sound = p->end; /* damaged: it is silent from here on */
        return 0;
    }
    return bytes + 8;
}

static uint32_t key_at(const Pmf *p, uint32_t time) /* the number of the last one up to this time */
{
    uint32_t low = 0, high = p->keyCount;

    while (high - low > 1) {
        uint32_t middle = (low + high) / 2;

        if (key_time(p, middle) <= time) {
            low = middle;
        } else {
            high = middle;
        }
    }
    return low;
}

uint32_t pmf_key(const Pmf *p, uint32_t picture)
{
    return (key_time(p, key_at(p, BEGIN + picture * PICTURE)) - BEGIN) / PICTURE;
}

static uint32_t key_place(const Pmf *p, uint32_t time) { return p->begin + be32(p->keys + key_at(p, time) * 10 + 6) * PMF_PACK; }

void pmf_seek_picture(Pmf *p, uint32_t key) { p->video = key_place(p, BEGIN + key * PICTURE); }

void pmf_seek_sound(Pmf *p, PmfBytes get, uint32_t frame)
{
    static uint8_t skipped[PMF_FRAME];
    uint32_t data, end, time = BEGIN + (uint32_t)((uint64_t)frame * PMF_SAMPLES * 90000 / 44100), back = SOUND_AHEAD + 90000, now = 0;

    p->sound = time > BEGIN + back ? key_place(p, time - back) : p->begin;
    p->inside = 0;
    if (p->sound > p->begin) { /* the next pack of sound tells its first frame */
        while (p->sound < p->end) {
            const uint8_t *b = get(p->sound, PMF_PACK);

            if (!b) {
                return;
            }
            if (pack(b, &data, &end, &time) == 0xBD && time) {
                now = (((uint64_t)(time - BEGIN) * 44100 + 45000) / 90000 + DELAY + PMF_SAMPLES / 2) / PMF_SAMPLES;
                p->inside = data + 4 + (b[data + 2] << 8 | b[data + 3]);
                break;
            }
            p->sound += PMF_PACK;
        }
    }
    while (now < frame && pmf_sound(p, get, skipped)) {
        now++;
    }
}
