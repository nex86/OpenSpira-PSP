/* The curves of a character's motion for ch_111B50.c. The original goes four times through all ChrFcurve (nine for each bone, 40 bytes each):
 * SG_StepChannels, Ch_MotionApply, Ch_MotionCalcHokan, Ch_AnimCopy2. Here a frame is one pass over the animated ones, which lie behind each other in the
 * same memory with the next of their packed deltas. The bones get the same values. */
#include "common.h"
#include "ffx/chr_cmd.h"
#include "ffx/atel_chr_cmd.h"
#include "ffx/chr_gs_packet.h"
#include "ffx/atel_actor_table.h"
#include "ffx/chr_fx_slot.h"
#include "ffx/port_memory.h"

typedef struct { u32 w[2]; } __attribute__((packed)) Ahead;
typedef struct {
    s8 *cursor;                 /* packed deltas that are not in ahead */
    Ahead ahead;
    s16 value, previous;        /* previous: of the frame before */
    s16 delta, current;         /* current: what the bone has */
    u8 repeat, left;            /* frames that go on with the same delta; bytes of ahead */
    u16 place;                  /* of the float in the bones, in words; from NOWHERE on: no bone gets it */
} Curve;
typedef struct { s8 *data; u16 channel; } Source;   /* all of a curve's packed deltas */
typedef struct { s16 current, target; } Value;      /* of all channels, of those with a curve only while another motion blends in */
typedef struct {
    s32 count;                  /* curves */
    s32 room;                   /* for so many */
    const ChrBoneRemap *remap;  /* the curves' places are for this one */
    u8 placed;                  /* 0: they have none, or other channels wait for the bones */
    u8 reached;                 /* the curves are where they shall be: current is target, too */
#ifdef FIGURE_CHECK
    void *twin;
#endif
} __attribute__((aligned(16))) Head;
typedef struct { Head *head; Curve *curves; Source *sources; Value *values; u16 *changed; } Motion; /* changed: a bit for each channel that its bone does not have */

#define NOWHERE 0xFFE0
#define WORDS (sizeof(ChrSlot) / 4)
_Static_assert(sizeof(Curve) == 24 && sizeof(ChrSlot) == 128, "sizes");
_Static_assert(sizeof(Head) + 9 * (sizeof(Curve) + sizeof(Source) + sizeof(Value)) + 2 <= 9 * sizeof(ChrFcurve), "the memory of the ChrFcurve");

static inline Motion motion_of(const Chr *chr)
{
    Motion m;

    m.head = (Head *)chr->channels;
    m.curves = (Curve *)(m.head + 1);
    m.sources = (Source *)&m.curves[m.head->room];
    m.values = (Value *)&m.sources[m.head->room];
    m.changed = (u16 *)&m.values[chr->hdr->boneCount * 9];
    return m;
}

static inline int next_byte(Curve *c)
{
    if (c->left == 0) {
        c->ahead = *(const Ahead *)c->cursor;
        c->cursor += 8;
        c->left = 8;
    }
    return ((const s8 *)&c->ahead)[8 - c->left--];
}

static inline void step(Curve *c)
{
    if (c->repeat != 0) {
        c->repeat--;
    } else {
        int d = next_byte(c);

        if (!(d & 0x80)) {
            c->delta = (s32)((u32)d << 25) >> 25;
        } else if (d & 0x40) {
            c->delta = (d & 0x3F) | next_byte(c) << 6;
        } else {
            c->repeat = d & 0x3F;
        }
    }
    c->previous = c->value;
    c->value += c->delta;
}

static inline void go_on(Curve *c, const Source *s, int rewind, int steps)
{
    if (rewind) {
        int before = c->value;

        c->cursor = s->data;
        c->repeat = c->left = 0;
        c->value = c->delta = 0;
        step(c);
        c->previous = before;
    }
    for (; steps > 0; steps--) {
        step(c);
    }
}

/* part: of the way from the frame before, in 256ths */
static inline s16 between(const Curve *c, int part, int angle)
{
    int a = c->previous, b = c->value, d;

    if (part == 0) {
        return b;
    }
    if (angle) {
        a &= 0xFFF, b &= 0xFFF;
        if (b - a >= 0x800) {
            a += 0x1000;
        }
        if (b - a < -0x7FF) {
            b += 0x1000;
        }
    }
    d = b - a;
    return a + (d * part >> 8);
}

static inline s16 approach(int current, int target, int n, int angle)
{
    int d;

    if (!angle) {
        d = target - current;
        return n == 1 ? target : d != 0 ? current + d / n : current;
    }
    current &= 0xFFF;
    d = (current - target) & 0xFFF;
    if (d >= 0x800) {
        d -= 0x1000;
    }
    return current - (n == 1 ? d : d / n);
}

static inline void to_bone(float *bones, int place, int value, float scale)
{
    int j = place & (WORDS - 1);
    float v = (float)value;

    if (j < 4) {
        v = v * 3.141592f * (1.0f / 2048.0f);
        while (v > 3.141592f) {
            v -= 3.141592f * 2.0f;
        }
        while (v < -3.141592f) {
            v += 3.141592f * 2.0f;
        }
    } else {
        v *= j < 8 ? scale : 1.0f / 4096.0f;
    }
    bones[place] = v;
}

static int place_of(const Chr *chr, int bone, int j)
{
    const ChrBoneRemap *remap = chr->boneRemap;

    j += j / 3;
    if (remap != 0) {
        if (bone >= remap->count || (remap->indices + bone)[0] == 0xFFFF) {
            return NOWHERE + j;
        }
        bone = (remap->indices + bone)[0];
    }
    return bone * WORDS + j;
}

/* while the last motion turns into this one, and the first time with other bones: all channels */
static __attribute__((noinline)) void frame_of_all(Chr *chr, const Motion *m, int rewind, int steps, int part)
{
    const int n = chr->hokanFrames, bones = chr->hdr->boneCount;
    const float scale = chr->param->motionScale;
    int i, j;

    for (i = 0; i < m->head->count; i++) {
        Curve *c = &m->curves[i];
        const int k = m->sources[i].channel, angle = k % 9 < 3;
        Value *v = &m->values[k];

        go_on(c, &m->sources[i], rewind, steps);
        v->current = c->current;
        v->target = between(c, part, angle);
        if (chr->flags.raw & 0x10000) {
            v->current = approach(v->current, v->target, n, angle);
            m->changed[k / 9] |= 1 << k % 9;
        }
    }
    if (!(chr->flags.raw & 0x10000)) {
        for (i = 0; i < bones; i++) {
            for (j = 0; j < 9; j++) {
                Value *v = &m->values[i * 9 + j];

                v->current = approach(v->current, v->target, n, j < 3);
            }
            m->changed[i] = 0x1FF;
        }
        if (n == 1) {
            chr->flags.raw |= 0x10000;
        }
    }
    for (i = 0; i < bones; i++) {
        if (place_of(chr, i, 0) < NOWHERE) {
            for (j = 0; j < 9; j++) {
                if (m->changed[i] >> j & 1) {
                    to_bone((float *)chr->slots, place_of(chr, i, j), m->values[i * 9 + j].current, scale);
                }
            }
            m->changed[i] = 0;
        }
    }
    for (i = 0; i < m->head->count; i++) {
        const int k = m->sources[i].channel;

        m->curves[i].current = m->values[k].current;
        m->curves[i].place = place_of(chr, k / 9, k % 9);
    }
    m->head->remap = chr->boneRemap;
    m->head->placed = 1;
    m->head->reached = 0;
}

s32 port_rests(Chr *chr); /* port_figure.c */

#ifdef FIGURE_CHECK /* port_figure_check.c; the real functions are behind */
#define Ch_MotionFrame motion_frame
#define Ch_MotionSetupFcurve motion_setup
#define Ch_MotionMoveData motion_move
static
#endif
/* Ch_MotionApply, Ch_MotionCalcHokan and Ch_AnimCopy2 */
void Ch_MotionFrame(Chr *chr)
{
    const int now = chr->motionFrame, part = now & 0xFF, end = (chr->vm.frameEnd + 1) >> 8;
    int frame = (now + 0x1FF) >> 8, steps = 0, rewind;
    const float scale = chr->param->motionScale;
    Motion m;
    Curve *c, *last;

    chr->appliedFrame = now;
    if (chr->flags.raw & 0x10000 && port_rests(chr)) {
        return; /* the next one goes on from the frame before */
    }
    if (frame > end) {
        if (chr->vm.loopsLeft == 1) {
            frame = end;
        } else {
            frame -= chr->vm.frameLength >> 8;
        }
    }
    rewind = frame < chr->channelFrame;
    if (rewind) {
        chr->channelFrame = 1;
    }
    if (chr->channelFrame < frame) {
        steps = frame - chr->channelFrame;
        chr->channelFrame = frame;
    }
    if (chr->hdr->boneCount == 0) {
        return;
    }
    m = motion_of(chr);
    if (!(chr->flags.raw & 0x10000) || chr->hokanFrames != 1 || !m.head->placed || m.head->remap != chr->boneRemap) {
        frame_of_all(chr, &m, rewind, steps, part);
        return;
    }
    m.head->reached = 1;
    for (c = m.curves, last = c + m.head->count; c < last; c++) {
        const int place = c->place, angle = (place & (WORDS - 1)) < 4;

        go_on(c, &m.sources[c - m.curves], rewind, steps);
        c->current = approach(c->current, between(c, part, angle), 1, angle);
        if (place < NOWHERE) {
            to_bone((float *)chr->slots, place, c->current, scale);
        }
    }
}

typedef struct {
    s16 h00;
    s16 boneCount;
    s16 fps;
    s16 eventCount;
    s32 bitsOffset;
    s32 dataOffset;
    s32 eventsOffset;
} MotionHeader;

/* ---- the memory of the curves. Small (port_small_figures): for the motion with the most of them among all those that the character can play, which are
 * in the memory before one begins (SG_AddMotionGroup). So it has to grow only when more are loaded, not in the middle of a fight. */

static s32 size_of(s32 bones, s32 room)
{
    return sizeof(Head) + room * (sizeof(Curve) + sizeof(Source)) + bones * (9 * sizeof(Value) + 2);
}

static s32 curves_of(const MotionHeader *hdr, s32 bones)
{
    const u32 *bits = (const u32 *)((const u8 *)hdr + hdr->bitsOffset); /* two for each channel, 3: a curve */
    s32 left = (hdr->boneCount < bones ? hdr->boneCount : bones) * 9, n = 0;

    for (; left > 0; left -= 16) {
        u32 w = *bits++;

        w &= w >> 1 & (left < 16 ? 0x55555555U >> (32 - left * 2) : 0x55555555U);
        w = (w & 0x33333333) + (w >> 2 & 0x33333333);
        w = (w + (w >> 4)) & 0x0F0F0F0F;
        n += w * 0x01010101 >> 24;
    }
    return n;
}

/* Ch_SetSequence: its own motions, and those of characters whose bones it knows */
static s32 can_play(const Chr *chr, s32 group)
{
    const ChrParam *p = chr->param;
    s32 i;

    if (chr->id == group) {
        return 1;
    }
    for (i = 0; p->identity.flagsWord & 1 && p->boneRemaps != 0 && i < p->boneRemapCount; i++) {
        if (DISC_PTR(ChrBoneRemap, p->boneRemaps[i])->group == group) {
            return 1;
        }
    }
    return 0;
}

/* the most curves of a motion; file: of this one, 0 = of all that are loaded */
static s32 room_for(const Chr *chr, sptr file)
{
    s32 i, k, n, most = 0;

    for (i = 0; i < 100; i++) {
        const ChrVmRes *res = g_ChrSequences[i].res;

        if (res == 0 || (file != 0 && g_ChrSequences[i].group != file) || !can_play(chr, g_ChrSequences[i].id)) {
            continue;
        }
        for (k = 0; k < res->recCount; k++) {
            const MotionHeader *hdr = DISC_PTR(MotionHeader, DISC_PTR(ChrVmRec, res->recs)[k].arg);

            /* one that is read when it begins has only an entry (port_clip.c), with the number for all its bones */
            n = hdr == 0 ? 0 : *(const u32 *)hdr == ('C' | 'L' << 8 | 'I' << 16 | 'P' << 24) ? ((const s32 *)hdr)[3] : curves_of(hdr, chr->hdr->boneCount);
            most = n > most ? n : most;
        }
    }
    return most;
}

s32 port_motion_size(const Chr *chr)
{
    const s32 bones = chr->hdr->boneCount;

    return port_small_figures ? size_of(bones, room_for(chr, 0)) : bones * 9 * (s32)sizeof(ChrFcurve);
}

/* the memory is there and has only zeros; size: of it */
void port_motion_begin(Chr *chr, s32 size)
{
    const s32 bones = chr->hdr->boneCount;

    if (bones != 0) {
        ((Head *)chr->channels)->room = port_small_figures ? (size - size_of(bones, 0)) / (s32)(sizeof(Curve) + sizeof(Source)) : bones * 9;
    }
}

static s32 grow(Chr *chr, s32 room)
{
    const Motion from = motion_of(chr);
    Motion to;
    void *work = port_malloc(size_of(chr->hdr->boneCount, room));

    if (work == 0) {
        return 0;
    }
    chr->channels = work;
    *(Head *)work = *from.head;
    ((Head *)work)->room = room;
    to = motion_of(chr);
    memcpy(to.curves, from.curves, from.head->count * sizeof(Curve));
    memcpy(to.sources, from.sources, from.head->count * sizeof(Source));
    memcpy(to.values, from.values, chr->hdr->boneCount * 9 * sizeof(Value));
    memcpy(to.changed, from.changed, chr->hdr->boneCount * 2);
    user_free(from.head, 6);
    Ch_MemMoveSetTrigger();
    return 1;
}

/* more motions are in the memory */
void port_motion_loaded(sptr file)
{
    Chr *chr;

    for (chr = g_ChrPool; port_small_figures && chr != 0 && chr != g_ChrPool + g_ChrPoolCount; chr++) {
        if (chr->active && chr->channels != 0 && chr->hdr->boneCount != 0) {
            const s32 room = room_for(chr, file);

            if (room > ((Head *)chr->channels)->room) {
                grow(chr, room);
            }
        }
    }
}

#ifdef FIGURE_CHECK
s32 port_motion_short;
static
#endif
void Ch_MotionSetupFcurve(Chr *chr, void *arg)
{
    const MotionHeader *hdr = arg;
    const u64 *bits;
    const u16 *data;
    u64 kinds = 0;
    Motion m;
    int bones, i;

    if (hdr == 0) {
        return;
    }
    bits = (const u64 *)((const u8 *)hdr + hdr->bitsOffset);
    data = (const u16 *)((const u8 *)hdr + hdr->dataOffset);
    bones = hdr->boneCount;
    chr->motionFps = hdr->fps;
    if (hdr->eventCount != 0) {
        chr->eventCount = hdr->eventCount;
        chr->events = (ChrMotionEvent *)((u8 *)arg + hdr->eventsOffset);
    } else {
        chr->events = 0;
    }
    chr->channelFrame = 1;
    if (chr->hdr->boneCount < bones) {
        bones = chr->hdr->boneCount;
    }
    if (chr->hdr->boneCount == 0) {
        return;
    }
    m = motion_of(chr);
    i = curves_of(hdr, bones);
    if (i > m.head->room) { /* a motion that no loaded file has */
#ifdef FIGURE_CHECK
        port_motion_short++;
#endif
        if (!grow(chr, i)) {
            host_log("figure %04x: no memory for %d curves, %d stay as they begin\n", chr->id, i, i - m.head->room);
        }
        m = motion_of(chr);
    }
    for (i = 0; i < m.head->count; i++) { /* those of the last motion */
        Value *v = &m.values[m.sources[i].channel];

        v->current = m.curves[i].current;
        if (m.head->reached) {
            v->target = v->current;
        }
    }
    m.head->count = m.head->placed = m.head->reached = 0;
    for (i = 0; i < bones * 9; i++) {
        Value *v = &m.values[i];

        if (i % 32 == 0) {
            kinds = *bits++;
        }
        switch ((u32)kinds & 3) {
        case 0:
            v->target = 0;
            break;
        case 1:
            v->target = 0x1000;
            break;
        case 2:
            v->target = *data++;
            break;
        case 3: {
            Curve none, *c = m.head->count < m.head->room ? &m.curves[m.head->count] : &none;

            if (c == &none) {
                c->cursor = (s8 *)(uptr)(data + 1);
                c->value = c->delta = 0;
                c->repeat = c->left = 0;
                step(c);
                v->target = c->value;
                data += (s16)*data / 2;
                break;
            }
            m.sources[m.head->count++] = (Source){ (s8 *)(uptr)(data + 1), i };
            c->cursor = (s8 *)(uptr)(data + 1);
            c->value = c->delta = 0;
            c->repeat = c->left = 0;
            c->current = v->current;
            step(c);
            c->previous = c->value;
            data += (s16)*data / 2;
            break;
        }
        }
        m.changed[i / 9] |= 1 << i % 9;
        kinds >>= 2;
    }
}

#ifdef FIGURE_CHECK
static
#endif
/* the motion's data has moved */
void Ch_MotionMoveData(Chr *chr, sptr distance)
{
    int i;

    if (chr->hdr->boneCount != 0) {
        Motion m = motion_of(chr);

        for (i = 0; i < m.head->count; i++) {
            m.sources[i].data += distance;
            m.curves[i].cursor += distance;
        }
    }
}

/* does it play a motion that lies there? */
s32 port_motion_inside(const Chr *chr, uptr from, uptr to)
{
    if ((uptr)chr->events >= from && (uptr)chr->events < to) {
        return 1;
    }
    if (chr->hdr != 0 && chr->hdr->boneCount != 0 && chr->channels != 0) {
        const Motion m = motion_of(chr);

        return m.head->count != 0 && (uptr)m.sources[0].data >= from && (uptr)m.sources[0].data < to;
    }
    return 0;
}
#ifdef FIGURE_CHECK
#undef Ch_MotionFrame
#undef Ch_MotionSetupFcurve
#undef Ch_MotionMoveData
void port_check_bones(const Chr *chr, const ChrSlot *other);
static struct { const void *of; Head *channels; ChrSlot *slots; s32 bones; } s_twins[256];

/* does it again with the original's memory for the curves, and with the bones as they were */
static void twice(Chr *chr, void (*what)(Chr *chr, void *arg), void *arg)
{
    static Chr before, after;
    const s32 f = chr - g_ChrPool, bones = chr->hdr->boneCount;

    if (!port_small_figures || bones == 0 || f >= 256) {
        what(chr, arg);
        return;
    }
    if (s_twins[f].bones != bones || ((Head *)chr->channels)->twin != s_twins[f].channels) { /* a new character */
        user_free(s_twins[f].channels, 6), user_free(s_twins[f].slots, 6);
        s_twins[f].channels = port_malloc(bones * 9 * sizeof(ChrFcurve)), s_twins[f].slots = port_malloc(bones * sizeof(ChrSlot));
        s_twins[f].bones = bones;
        s_twins[f].channels->room = bones * 9;
        ((Head *)chr->channels)->twin = s_twins[f].channels;
    }
    before = *chr;
    memcpy(s_twins[f].slots, chr->slots, bones * sizeof(ChrSlot));
    what(chr, arg);
    after = *chr;
    *chr = before;
    chr->channels = (void *)s_twins[f].channels, chr->slots = s_twins[f].slots;
    what(chr, arg);
    chr->channels = after.channels, chr->slots = after.slots;
    if (memcmp(chr, &after, sizeof(Chr)) != 0) {
        host_log("check: figure %04x itself differs\n", chr->id);
    }
    *chr = after;
    port_check_bones(chr, s_twins[f].slots);
}

static void frame(Chr *chr, void *arg) { motion_frame(chr); }
static void move(Chr *chr, void *arg) { motion_move(chr, (sptr)arg); }
void Ch_MotionFrame(Chr *chr) { twice(chr, frame, 0); }
void Ch_MotionSetupFcurve(Chr *chr, void *arg) { twice(chr, motion_setup, arg); }
void Ch_MotionMoveData(Chr *chr, sptr distance) { twice(chr, move, (void *)distance); }
#endif
