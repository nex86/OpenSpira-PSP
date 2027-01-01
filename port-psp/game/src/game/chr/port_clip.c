/* port: on a PSP-1000 the big groups of motions are in the memory only with what begins a motion. The curves of a motion are read from PSP_OPTIMIZED.BIN
 * (ffxprep/Motions.cs) when a figure begins it, and stay until their place is needed for others. They lie in the end of g_OpEffectPacketBuf: the packets
 * of a picture's effects need 19 KB of its 960, 77 with some attacks (and have 96 here), only the sphere grid fills it with a file, afterwards the motions in use are read again. */
#include "common.h"
#include "ffx/chr_cmd.h"
#include "ffx/atel_chr_cmd.h"
#include "ffx/chr_gs_packet.h"
#include "ffx/atel_actor_table.h"
#include "ffx/particle_work_ext.h"

extern u8 g_OpEffectPacketBuf[];
void *memmove(void *to, const void *from, unsigned int bytes);
void host_log(const char *format, ...);
void host_fatal(const char *format, ...);
int host_small(void);
unsigned host_time_us(void);
int disc_clips(unsigned key, int *at);
int disc_clip_read(int at, void *buf, int size);
void *port_store_tail(int size, int heap, const char *name, int line);
void *port_store_block(int size);
s32 port_make_more_room(void);
s32 port_motion_inside(const Chr *chr, uptr from, uptr to);
void ChN_AddEventMgrp(sptr a, int b);
extern s16 g_ChrRomModuleByKind[];

enum { SCENES = 12 }; /* the disc's module with the motions of the places */
enum { MAGIC = 'C' | 'L' << 8 | 'I' << 16 | 'P' << 24, FIRST = 0x18000, BYTES = 0xF0000 - FIRST, CLIPS = 64 };
typedef struct { s32 magic, at, size, curves; } Entry; /* in the group where the motion was */
typedef struct { s32 at, size, place; u32 turn; u8 *own; } Clip; /* place: in the memory; in its order. turn: when it was begun last. own: some scenes have single motions of up to
                                                                 * 670 KB; what does not fit is in the heap until no one plays it, and last in the order */
static Clip s_clip[CLIPS];
static s32 s_clips, s_reads, s_kb, s_longest;
static s32 s_packets, s_from; /* the most bytes of the effects' packets; where the motions begin since those were more than FIRST */
static u32 s_turn, s_us;

static u8 *memory(const Clip *c) { return c->own ? c->own : g_OpEffectPacketBuf + FIRST + c->place; }

/* does it play one that is not in its group? */
s32 port_clip_of(const Chr *chr)
{
    s32 i;

    for (i = s_clips - 1; i >= 0 && s_clip[i].own != 0; i--) {
        if (port_motion_inside(chr, (uptr)s_clip[i].own, (uptr)s_clip[i].own + s_clip[i].size)) {
            return 1;
        }
    }
    return port_motion_inside(chr, (uptr)g_OpEffectPacketBuf + FIRST, (uptr)g_OpEffectPacketBuf + FIRST + BYTES);
}

static int used(const Clip *c)
{
    const Chr *chr;

    for (chr = g_ChrPool; chr != 0 && chr != g_ChrPool + g_ChrPoolCount; chr++) {
        if (chr->active != 0 && port_motion_inside(chr, (uptr)memory(c), (uptr)memory(c) + c->size)) {
            return 1;
        }
    }
    return 0;
}

static void drop(int i)
{
    if (s_clip[i].own != 0) {
        user_free(s_clip[i].own, 6);
    }
    s_clips--;
    memmove(&s_clip[i], &s_clip[i + 1], (s_clips - i) * sizeof *s_clip);
}

/* those that have memory of their own, and that nobody uses */
void port_clip_tidy(void)
{
    int i;

    for (i = s_clips - 1; i >= 0 && s_clip[i].own != 0; i--) {
        if (!used(&s_clip[i])) {
            drop(i);
        }
    }
}

static void load(const Clip *c)
{
    const unsigned start = host_time_us();
    unsigned us;

    if (disc_clip_read(c->at, memory(c), (c->size + 511) & ~511) != 0) {
        host_fatal("PSP_OPTIMIZED.BIN: a motion cannot be read (%d, %d bytes).", (int)c->at, (int)c->size);
    }
    us = host_time_us() - start;
    s_reads++, s_kb += c->size >> 10, s_us += us;
    if ((s32)us > s_longest) {
        s_longest = us;
    }
}

/* What Ch_SetMotionSeq begins: a motion in the memory, or an entry for one that is to be read */
void *port_clip(void *motion)
{
    const Entry *e = motion;
    s32 size, i, place;
    u8 *own = 0;

    if (e == 0 || e->magic != MAGIC) {
        return motion;
    }
    for (i = 0; i < s_clips; i++) {
        if (s_clip[i].at == e->at) {
            s_clip[i].turn = ++s_turn;
            return memory(&s_clip[i]);
        }
    }
    port_clip_tidy();
    size = (e->size + 511) & ~511;
    for (;;) {
        s32 oldest = -1;

        for (i = 0, place = s_from; i < s_clips && s_clip[i].own == 0 && s_clip[i].place - place < size; i++) { /* the first gap */
            const s32 end = s_clip[i].place + ((s_clip[i].size + 511) & ~511);

            place = end > place ? end : place;
        }
        if (s_clips < CLIPS && ((i < s_clips && s_clip[i].own == 0) || BYTES - place >= size)) {
            break;
        }
        for (i = 0; i < s_clips; i++) {
            if ((oldest < 0 || s_clip[i].turn < s_clip[oldest].turn) && !used(&s_clip[i])) {
                oldest = i;
            }
        }
        if (oldest < 0) {
            while (s_clips < CLIPS && (own = port_store_block(size)) == 0 && port_make_more_room() != 0) {
            }
            if (own == 0) {
                host_fatal("Too little memory for the motions of %d figures at once (%d KB more).", (int)s_clips, (int)size >> 10);
            }
            i = s_clips, place = BYTES;
            break;
        }
        drop(oldest);
    }
    memmove(&s_clip[i + 1], &s_clip[i], (s_clips - i) * sizeof *s_clip);
    s_clips++;
    s_clip[i] = (Clip){ e->at, e->size, place, ++s_turn, own };
    load(&s_clip[i]);
    return memory(&s_clip[i]);
}

/* Ch_MgrpRead: 1 = the group is there, without its motions */
s32 port_clip_group(s32 id, s32 group, s32 file)
{
    const s32 key = group << 16 | id;
    s32 at, size;
    void *mem;

    if (!host_small() || (size = disc_clips((u32)g_ChrRomModuleByKind[id >> 12 & 0xF] << 16 | file, (int *)&at)) == 0) {
        return 0;
    }
    mem = port_store_tail(((size + 0x8F) & ~0x7F) - 0x10, 6, "", -1);
    if (disc_clip_read(at, mem, size) != 0) {
        host_fatal("PSP_OPTIMIZED.BIN: a group of motions cannot be read (%x).", (unsigned)key);
    }
    Sg_MemSetType(mem, 3);
    Cache_Entry(2, key, mem);
    return 1;
}

/* Ch_RomReadEventMGRP: the motions of a place */
void *port_clip_scene(s32 file, s32 number)
{
    s32 at, size;
    void *mem;

    if (!host_small() || (size = disc_clips(SCENES << 16 | file, (int *)&at)) == 0) {
        return 0;
    }
    Sg_MemSetAlign(0x40);
    mem = user_malloc((size + 0x3F) & ~0x3F, 6, "", -1);
    if (disc_clip_read(at, mem, size) != 0) {
        host_fatal("PSP_OPTIMIZED.BIN: the motions of a place cannot be read (%d).", (int)file);
    }
    Sg_MemSetType(mem, 3);
    ChN_AddEventMgrp((sptr)mem, number);
    return mem;
}

/* the sphere grid was in this memory */
static u8 s_lost;
void port_clip_lost(void) { s_lost = 1; }
void port_clip_again(void)
{
    s32 i;

    for (i = s_lost ? s_clips - 1 : -1; i >= 0; i--) {
        if (used(&s_clip[i])) {
            load(&s_clip[i]);
        } else {
            drop(i);
        }
    }
    s_lost = 0;
}

/* The effects' packets of a picture are made; op_main.c begins again. Where they were over motions, these are read again if a figure still plays them, after
 * each such picture, and no other motion comes there. */
void port_clip_packets(void)
{
    const s32 n = g_OpEffectPacketCursor - g_OpEffectPacketBuf;
    s32 i;

    if (n < 0 || n > FIRST + BYTES) {
        return;
    }
    if (n > s_packets) {
        s_packets = n;
        if (n > FIRST) {
            host_log("motions: the effects' packets have %d bytes\n", (int)n);
            s_from = (n - FIRST + 0x3FFF) & ~0x1FFF;
        }
    }
    for (i = n > FIRST ? s_clips - 1 : -1; i >= 0; i--) {
        if (s_clip[i].own == 0 && s_clip[i].place < n - FIRST) {
            if (used(&s_clip[i])) {
                load(&s_clip[i]);
            } else {
                drop(i);
            }
        }
    }
}

/* for the debug line "heap" */
void port_clip_report(void)
{
    s32 i, kb = 0, now = 0;

    for (i = 0; i < s_clips; i++) {
        kb += s_clip[i].size >> 10;
        now += used(&s_clip[i]) ? s_clip[i].size >> 10 : 0;
    }
    host_log("effects' packets: up to %d bytes\n", (int)s_packets);
    if (s_reads) {
        host_log("motions: %d in the memory, %d KB, %d KB of them in use; read %d, %d KB, %u us each, the longest %d us\n", (int)s_clips, (int)kb, (int)now, (int)s_reads, (int)s_kb,
                 (unsigned)(s_us / s_reads), (int)s_longest);
    }
}
