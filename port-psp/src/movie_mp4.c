/* ISO/IEC 14496-12 (boxes), -14 (AAC in MP4), -15 (H.264 in MP4); only what ffxprep.exe's files have. */
#include "movie_mp4.h"
#include <string.h>

static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
static uint32_t be16(const uint8_t *p) { return p[0] << 8 | p[1]; }

typedef struct { const uint8_t *p, *end; } Box;

/* the first box of this type in b; its content, or p = 0 */
static Box box(Box b, const char *type)
{
    while (b.p && b.end - b.p >= 8) {
        uint32_t n = be32(b.p);

        if (n < 8 || n > (uint32_t)(b.end - b.p)) {
            break;
        }
        if (!memcmp(b.p + 4, type, 4)) {
            return (Box) { b.p + 8, b.p + n };
        }
        b.p += n;
    }
    return (Box) { 0, 0 };
}

/* a table with a count at the offset head - 4, and entries of so many bytes; 0 = it does not fit */
static const uint8_t *table(Box b, uint32_t head, uint32_t entry, uint32_t *count)
{
    if (!b.p || b.end - b.p < (int)head) {
        return 0;
    }
    *count = be32(b.p + head - 4);
    return *count <= (uint32_t)(b.end - b.p - head) / entry ? b.p + head : 0;
}

void mp4_seek(Mp4Track *t, uint32_t number)
{
    uint32_t before = 0, i;

    t->next = number < t->count ? number : t->count;
    t->chunk = t->group = t->inChunk = 0;
    t->at = 0;
    while (t->group < t->groupCount) {
        const uint8_t *g = t->groups + t->group * 12;
        uint32_t first = be32(g) - 1, each = be32(g + 4);
        uint32_t end = t->group + 1 < t->groupCount ? be32(g + 12) - 1 : t->chunkCount;
        uint32_t all = (end - first) * each;

        if (t->next - before < all) {
            t->chunk = first + (t->next - before) / each;
            t->inChunk = (t->next - before) % each;
            break;
        }
        before += all;
        t->group++;
    }
    for (i = 0; !t->oneSize && i < t->inChunk; i++) {
        t->at += be32(t->sizes + (t->next - t->inChunk + i) * 4);
    }
    t->at += (uint64_t)t->oneSize * t->inChunk;
}

int mp4_next(Mp4Track *t, uint64_t *at, uint32_t *bytes)
{
    const uint8_t *c;

    if (t->next >= t->count || t->chunk >= t->chunkCount) {
        return 0;
    }
    c = t->chunks + t->chunk * (t->wide ? 8 : 4);
    *bytes = t->oneSize ? t->oneSize : be32(t->sizes + t->next * 4);
    *at = (t->wide ? (uint64_t)be32(c) << 32 | be32(c + 4) : be32(c)) + t->at;
    t->at += *bytes;
    t->next++;
    if (++t->inChunk >= be32(t->groups + t->group * 12 + 4)) {
        t->inChunk = 0;
        t->at = 0;
        t->chunk++;
        if (t->group + 1 < t->groupCount && t->chunk >= be32(t->groups + (t->group + 1) * 12) - 1) {
            t->group++;
        }
    }
    return 1;
}

uint32_t mp4_key(const Mp4Track *t, uint32_t number)
{
    uint32_t low = 0, high = t->keyCount;

    if (!t->keys) {
        return number;
    }
    while (high - low > 1) {
        uint32_t middle = (low + high) / 2;

        if (be32(t->keys + middle * 4) - 1 <= number) {
            low = middle;
        } else {
            high = middle;
        }
    }
    return t->keyCount ? be32(t->keys + low * 4) - 1 : 0;
}

static const char *track(Mp4 *m, Box trak)
{
    Box media = box(trak, "mdia"), head = box(media, "mdhd"), kind = box(media, "hdlr"), stbl = box(box(media, "minf"), "stbl");
    Box form = box(stbl, "stsd"), sizes = box(stbl, "stsz"), edit = box(box(trak, "edts"), "elst"), chunks = box(stbl, "stco");
    uint32_t n = 0, i;
    Mp4Track t = { 0 };
    const uint8_t *times = table(box(stbl, "stts"), 8, 8, &n);
    int video, sound;

    if (!head.p || head.end - head.p < 20 || head.p[0] || !kind.p || kind.end - kind.p < 12 || !form.p || form.end - form.p < 36 || !times || !n) {
        return "damaged index";
    }
    video = !memcmp(kind.p + 8, "vide", 4);
    sound = !memcmp(kind.p + 8, "soun", 4);
    if ((!video && !sound) || (video ? m->video.count : m->sound.count)) {
        return 0;
    }
    t.rate = be32(head.p + 12);
    t.step = be32(times + 4);
    t.wide = !chunks.p;
    if (t.wide) {
        chunks = box(stbl, "co64");
    }
    t.chunks = table(chunks, 8, t.wide ? 8 : 4, &t.chunkCount);
    t.groups = table(box(stbl, "stsc"), 8, 12, &t.groupCount);
    t.keys = table(box(stbl, "stss"), 8, 4, &t.keyCount);
    if (sizes.p && sizes.end - sizes.p >= 12) {
        t.oneSize = be32(sizes.p + 4);
        t.count = be32(sizes.p + 8);
        t.sizes = sizes.p + 12;
    }
    if (!t.count || (!t.oneSize && t.count > (uint32_t)(sizes.end - t.sizes) / 4) || !t.chunks || !t.groups || !t.groupCount || !t.rate || !t.step) {
        return "damaged index";
    }
    for (i = 0; i < t.groupCount; i++) { /* so that nothing leads out of the tables later */
        const uint8_t *g = t.groups + i * 12;
        uint32_t first = be32(g), after = i + 1 < t.groupCount ? be32(g + 12) : t.chunkCount + 1;

        if (!first || (!i && first != 1) || after <= first || after > t.chunkCount + 1 || !be32(g + 4) || be32(g + 4) > t.count) {
            return "damaged index";
        }
    }
    if (n != 1 && !(sound && n == 2)) { /* the last frame of the sound may be shorter */
        return "pictures of different length";
    }
    if (video) {
        Box entry = { form.p + 16, form.end }, config;
        const uint8_t *p;

        if (memcmp(form.p + 12, "avc1", 4) || entry.end - entry.p < 78) {
            return "not H.264";
        }
        m->width = be16(entry.p + 24);
        m->height = be16(entry.p + 26);
        entry.p += 78;
        config = box(entry, "avcC");
        p = config.p;
        if (!p || config.end - p < 11 || (p[5] & 31) != 1) {
            return "no head for its pictures";
        }
        m->prefix = (p[4] & 3) + 1;
        m->spsBytes = be16(p + 6);
        m->sps = p + 8;
        if (config.end - m->sps < m->spsBytes + 3) {
            return "no head for its pictures";
        }
        p = m->sps + m->spsBytes;
        m->ppsBytes = be16(p + 1);
        m->pps = p + 3;
        if (!p[0] || config.end - m->pps < m->ppsBytes) {
            return "no head for its pictures";
        }
        if (box(stbl, "ctts").p) {
            return "pictures in another order";
        }
        m->video = t;
    } else {
        if (memcmp(form.p + 12, "mp4a", 4) || t.step != 1024) {
            return "not AAC";
        }
        m->channels = be16(form.p + 32);
        if (edit.p && edit.end - edit.p >= 20 && !edit.p[0]) {
            m->delay = be32(edit.p + 12);
        }
        m->sound = t;
    }
    return 0;
}

const char *mp4_open(Mp4 *m, const uint8_t *moov, uint32_t bytes)
{
    Box b = { moov, moov + bytes };

    memset(m, 0, sizeof *m);
    while (b.end - b.p >= 8) {
        uint32_t n = be32(b.p);

        if (n < 8 || n > (uint32_t)(b.end - b.p)) {
            return "damaged index";
        }
        if (!memcmp(b.p + 4, "trak", 4)) {
            const char *wrong = track(m, (Box) { b.p + 8, b.p + n });

            if (wrong) {
                return wrong;
            }
        }
        b.p += n;
    }
    if (!m->video.count) {
        return "no pictures";
    }
    mp4_seek(&m->video, 0);
    if (m->sound.count) {
        mp4_seek(&m->sound, 0);
    }
    return 0;
}
