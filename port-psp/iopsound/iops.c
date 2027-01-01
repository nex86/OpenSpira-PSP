/* The sound processor's program around the sequencer: the game's commands, the tables of banks, sequences and effects, the
 * allocation of the SPU's memory and the loader. After the driver of the game's own disc (decompilation: iop/iopsound, func_x);
 * the threads, DMA and CD functions of the IOP are replaced: one render thread, one loader thread.
 *
 * Threads: the render thread runs iops_tick and with it every command of the game and all of driver.c, on the PSP on the other CPU (the Media
 * Engine), whose cache knows nothing of this one's. The loader takes everything with os_own() before it touches tables or the SPU's memory layout. The
 * game's thread only writes the command ring, the transfer buffers (the game waits for the end of a load before it writes there again) and reads
 * single words. What is used without os_own() lies in Shared (S): no CPU ever has it in its cache.
 * The other CPU cannot write to the game's memory or call the system either. What iops_tick has to say there (os_remote) stands in S until iops_after. */
#include "system.h"
#include <stdarg.h>

Driver iop_drv;
const IopsHost *iop_host;
#define D (&iop_drv)
#define LOG(...) say(__VA_ARGS__)

/* ------------------------------------------------------------------ memory, by the sizes that the main program gives */
static IopsSizes s_size;
static u8 *s_spuRam;  /* from SPU_RAM_LOW on */
static u8 *s_heap;    /* bank headers, sequences, effects */
static u8 *s_music;   /* D_05CB70: sequences, effects, bank headers on their way */
static u8 *s_wave;    /* D_06D3F0: battle banks, battle streams, a movie's sound; NULL = the game's memory is read, it keeps them until they are done */
static u8 *s_shout;   /* D_09E3F0: all shouts, or the one that was called last */
static u8 *s_voice;   /* D_019384: ring of the voice stream, two halves */
#define VOICE_RING 0x8000
#define WAVE_SIZE 0x31000
static s32 s_waveInfo[0x5000 / 4] __attribute__((aligned(64))); /* D_0192F4: sector of each bank */
static struct { u32 sector, size; } s_musicInfo[0x800 / 8] __attribute__((aligned(64))); /* D_0192F8 */

#define ADDRESS(p) ((u32)(uintptr_t)(p))
#define WAVE_AT (s_wave ? ADDRESS(s_wave) : 0x10000u) /* only a number, if there is no such memory */

/* ------------------------------------------------------------------ what both CPUs use at the same time */
#define PACKETS 256
typedef struct { u8 what; s32 a, b; } Job;
typedef struct {
    u32 ring[PACKETS][8];              /* commands: in is the game's, out the tick's */
    volatile u32 in, out;
    Job job[32];                       /* for the loader: jobNew is the tick's, jobIn what the loader may see, jobOut the loader's */
    volatile u32 jobNew, jobIn, jobOut;
    volatile u32 halfNew, half, halfDone; /* the half of the voice ring that wants data: number of the request * 2 + half */
    volatile s32 voiceSector;          /* the loader's */
    volatile u32 voiceNext;            /* D_018754[1] +6c: offset of the next 16 KB */
    volatile int voicePending;         /* D_018710: the start of a voice is being read */
    /* one shout from the disc: cryNew is the number of the tick's request, cryIn what the loader may see, cryDone the one that it has read */
    volatile u32 cryNew, cryIn, cryDone, crySector;
    volatile s32 cryLine, cryPan, cryVolume;
    volatile int cryPending;
    struct { volatile u32 start, want; volatile s32 cut; } tail[8]; /* long samples that play from the disc: number of the note, parts that it wants */
    volatile u32 tailNew, tailIn, tailDone;
    const u8 *volatile from[2];        /* without s_wave: what the game sent there, and to its offset 0x10000 */
    volatile u32 fromSize[2];
    volatile s32 waveBase, musicBase;  /* first sectors of wave_wd.dat and music.dat */
    volatile u32 count;                /* D_018718 */
    volatile u32 unknown[4];           /* functions and commands that were reported already */
    u32 *status;                       /* g_SqsIopStatus in the game's memory: 0 what is going on, 1 errors */
    /* the driver's state for the game's questions, after each tick */
    volatile u32 songs, effects, voice, shout, straight;
    volatile s32 serial[DRV_SE_TRACKS];
    /* what the other CPU has to say, for iops_after */
    volatile u32 lateWords, late[16], lateClear[2], lateSet[2], lateLogs;
    struct { const char *format; uintptr_t a[5]; } log[8];
} __attribute__((aligned(64))) Shared;
static Shared s_shared;
#define S ((Shared *)os_uncached(&s_shared))

static void say(const char *format, ...) { /* five words at most */
    uintptr_t a[5];
    va_list list;
    va_start(list, format);
    for (int i = 0; i < 5; i++) a[i] = va_arg(list, uintptr_t);
    va_end(list);
    if (!os_remote()) {
        iop_host->log(format, a[0], a[1], a[2], a[3], a[4]);
        return;
    }
    const u32 n = S->lateLogs;
    if (n == 8) return;
    S->log[n].format = format;
    for (int i = 0; i < 5; i++) S->log[n].a[i] = a[i];
    S->lateLogs = n + 1;
}

/* ------------------------------------------------------------------ status words in the game's memory (func_00EFBC) */
enum { ST_BATTLE = 0, ST_WAVE = 1, ST_SEBLOCK = 12, ST_SEP = 13, ST_VOICE_READY = 20, ST_SHOUT = 21, ST_VOICE = 22, ST_STRAIGHT = 23 };
static u32 s_noStatus[16] __attribute__((aligned(64)));

static void status(int word, u32 value) { /* not the first two */
    if (os_remote()) {
        S->late[word] = value;
        S->lateWords |= 1u << word;
    } else S->status[word] = value;
}
static u32 bits(int word, u32 clear, u32 set) { /* of the first two, from both threads; what was there before */
    if (os_remote()) {
        S->lateClear[word] |= clear;
        S->lateSet[word] = (S->lateSet[word] & ~clear) | set;
        return 0;
    }
    if (clear) __sync_fetch_and_and(&S->status[word], ~clear);
    return __sync_fetch_and_or(&S->status[word], set);
}
static void flag(int bit, int on) { bits(0, on ? 0 : 1u << bit, on ? 1u << bit : 0); }
static void clear_error(int bit) { bits(1, 1u << bit, 0); }
static void errors(u32 set) {
    static const char *const text[32] = {
        "bank of a music or effect is not loaded", "not a bank", 0, "number of a bank out of range", "no room for a bank in the SPU's memory",
        "battle bank damaged", "battle bank too large", 0, "music is not loaded", "not a music", "music too large", "no such music",
        0, "no room for a music", 0, 0, "no such effect", "effect data damaged", "size of an effect damaged", 0, "voice stream is not ready",
        "not a voice stream", 0, 0, 0, 0, 0, 0, "unknown byte in a sequence", 0, 0, "disc"};
    set &= ~bits(1, 0, set);
    for (int bit = 0; set && !os_remote(); bit++, set >>= 1)
        if (set & 1) LOG("sound: error %d: %s\n", bit, text[bit] ? text[bit] : "");
}
void iop_error(int bit) { errors(1u << bit); }
static int first_time(int n) {
    volatile u32 *w = &S->unknown[(n >> 5) & 3];
    const u32 bit = 1u << (n & 31);
    if (*w & bit) return 0;
    *w |= bit;
    return 1;
}

u32 iops_count(void) { return S->count; }
static void finished(void) {
    const u32 n = S->count + 1;
    S->count = n;
    iop_host->standby(n);
}

/* the loader may see the new jobs */
static void publish(void) {
    if (S->jobIn == S->jobNew && S->half == S->halfNew && S->cryIn == S->cryNew && S->tailIn == S->tailNew) return;
    __sync_synchronize();
    S->jobIn = S->jobNew;
    S->half = S->halfNew;
    S->cryIn = S->cryNew;
    S->tailIn = S->tailNew;
    os_wake_loader();
}

void iops_after(void) {
    for (u32 i = 0, w = S->lateWords; w; i++, w >>= 1)
        if (w & 1) S->status[i] = S->late[i];
    S->lateWords = 0;
    if (S->lateClear[0] | S->lateSet[0]) bits(0, S->lateClear[0], S->lateSet[0]);
    if (S->lateClear[1]) bits(1, S->lateClear[1], 0);
    if (S->lateSet[1]) errors(S->lateSet[1]);
    for (int i = 0; i < 2; i++) S->lateClear[i] = S->lateSet[i] = 0;
    for (u32 i = 0; i < S->lateLogs; i++)
        iop_host->log(S->log[i].format, S->log[i].a[0], S->log[i].a[1], S->log[i].a[2], S->log[i].a[3], S->log[i].a[4]);
    S->lateLogs = 0;
    publish();
}

/* ------------------------------------------------------------------ first fit in an area; the list ends with size 0 */
#define BLOCKS 256
typedef struct { u32 at, size; } Block;
static Block s_spuBlock[BLOCKS + 2], s_heapBlock[BLOCKS + 2];

static void block_insert(Block *b, u32 at, u32 size) {
    int i = 0, n = 0;
    while (b[n].size) n++;
    if (n == BLOCKS) return;
    while (b[i].size && b[i].at < at) i++;
    memmove(b + i + 1, b + i, sizeof(Block) * (size_t)(n - i));
    b[i].at = at;
    b[i].size = size;
}
static void block_remove(Block *b, u32 at) {
    int n = 0;
    while (b[n].size) n++;
    for (int i = 0; i < n; i++)
        if (b[i].at == at) {
            memmove(b + i, b + i + 1, sizeof(Block) * (size_t)(n - i));
            return;
        }
}
/* the address, or ~0 */
static u32 block_alloc(Block *b, u32 size, u32 end) {
    u32 at = 0;
    int i = 0;
    for (; b[i].size && b[i].at < at + size; i++) at = b[i].at + b[i].size;
    if (i >= BLOCKS || size == 0 || at + size > end) return ~0u;
    block_insert(b, at, size);
    return at;
}
static u32 block_gap(const Block *b, u32 end) { /* largest gap behind a block */
    u32 max = 0;
    for (; b->size; b++) {
        const u32 from = b->at + b->size, to = b[1].size ? b[1].at : end;
        if (to - from > max) max = to - from;
    }
    return max;
}

static void *heap_alloc(u32 size) { /* func_009948 */
    const u32 at = block_alloc(s_heapBlock, (size + 3) & ~3u, s_size.heap);
    return at == ~0u ? NULL : s_heap + at;
}
static void heap_free(const void *p) { if (p) block_remove(s_heapBlock, (u32)((const u8 *)p - s_heap)); }

/* ------------------------------------------------------------------ banks (D_019308) */
#define BANKS 128
#define FIXED_BANKS 16
#define SPU_END 0x200000u
typedef struct { s32 id, lru; WdHead *head; } Bank; /* lru: 0 = in use, else age */
static Bank s_bank[BANKS];
static s32 s_wanted[32]; /* D_06CE70: banks that the next load command fetches */
static int s_nWanted;

static u32 head_size(const WdHead *h) { return ((h->instruments + 3) & ~3u) * 4 + h->regions * 32 + 32; }

static int bank_find(int id) { /* func_009BB0 */
    for (int i = 0; i < BANKS; i++)
        if (s_bank[i].head && s_bank[i].id == id) return i;
    return -1;
}
const WdHead *iop_bank(int id) {
    const int i = bank_find(id);
    return i < 0 ? NULL : s_bank[i].head;
}
const WdHead *iop_bank_slot(int slot) { return (unsigned)slot < BANKS ? s_bank[slot].head : NULL; }

static void voice_refill(void);

/* ------------------------------------------------------------------ long samples without a loop, in the small form
 * 16 pieces of music are recordings of up to 977 KB, others have single ones. Only the beginning of such a sample is loaded. Its last block has the
 * flags of a loop, and the voice's loop address is a ring behind the bank's samples, where the loader puts one part after the other. */
#define TAIL_MIN 0x10000u  /* a shorter sample is not worth its ring */
#define TAIL_HEAD 0x4000u
#define TAIL_HALF 0x4000u  /* of a ring: 0.6 s at the usual pitch */
#define TAILS 8
#define CUTS 8             /* in a bank */
#define TAIL_RINGS 4       /* for each bank */
typedef struct { const WdHead *head; s32 id; u32 at, rings; /* in the bank's memory */ s32 count; u32 pos, end; /* in its file */ } Cut;
typedef struct { int on, cut, ring, voice, half; u32 number; } Tail;
static Cut s_cut[CUTS * 4];
/* lines of the cache of their own: what the tick writes, and what the loader writes without os_own() */
static struct { Tail tail[TAILS]; u32 number, read; } __attribute__((aligned(64))) s_tails;
static struct { u32 start[TAILS], parts[TAILS], seen; } __attribute__((aligned(64))) s_tailLoad;
#define s_tail s_tails.tail

static u32 tail_ring(const Cut *c, int ring) { return c->head->spu_addr + c->rings + (u32)ring * TAIL_HALF * 2; }

u32 iop_tail_start(int voice, u32 ssa, int tied) { /* the loop address for a note with such a sample */
    int cut = 0, free = -1, old = -1;
    while (cut < CUTS * 4 && !(s_cut[cut].head && s_cut[cut].head->spu_addr + s_cut[cut].at == (ssa & ~15u))) cut++;
    if (cut == CUTS * 4) return ssa;
    const Cut *c = &s_cut[cut];
    u32 used = 0;
    for (int i = 0; i < TAILS; i++) {
        Tail *t = &s_tail[i];
        if (t->on && t->voice == voice) {
            if (tied && t->cut == cut) return tail_ring(c, t->ring); /* it goes on */
            t->on = 0;
        }
        if (!t->on) free = i;
        else if (s_cut[t->cut].head == c->head) {
            used |= 1u << t->ring;
            if (old < 0 || (s32)(t->number - s_tail[old].number) < 0) old = i;
        }
    }
    int ring = 0;
    while (used >> ring & 1) ring++;
    if (ring >= c->count || free < 0) { /* the oldest note ends */
        if (old < 0) return SILENT_STOP;
        if (first_time(0x60)) LOG("sound: too many long samples of bank %d at once\n", (int)c->id);
        spu_koff(D->spu, s_tail[old].voice / 24, 1u << s_tail[old].voice % 24);
        spu_set_lsa(D->spu, s_tail[old].voice, SILENT_STOP);
        free = old;
        ring = s_tail[old].ring;
    }
    s_tail[free] = (Tail){4, cut, ring, voice, 0, ++s_tails.number};
    S->tail[free].cut = cut;
    S->tail[free].want = 2;
    S->tail[free].start = S->tail[free].start + 1;
    S->tailNew = S->tailNew + 1;
    return tail_ring(c, ring);
}

static void tail_service(void) { /* each interrupt: when a voice has left a half of its ring, that one gets the next part */
    if (S->tailDone != s_tails.read) {
        s_tails.read = S->tailDone;
        os_refresh();
    }
    for (int i = 0; i < TAILS; i++) {
        Tail *t = &s_tail[i];
        if (!t->on) continue;
        const Cut *c = &s_cut[t->cut];
        const SpuVoice *v = &D->spu->v[t->voice];
        if (t->on > 1 && v->env_phase == ENV_OFF) { /* the note begins with the next interrupt */
            t->on--;
            continue;
        }
        if (!c->head || v->env_phase == ENV_OFF || (v->ssa & ~15u) != c->head->spu_addr + c->at) {
            t->on = 0;
            continue;
        }
        const u32 off = v->addr - tail_ring(c, t->ring);
        if (off >= TAIL_HALF * 2 || (int)(off / TAIL_HALF) == t->half) continue;
        t->half ^= 1;
        S->tail[i].want = S->tail[i].want + 1;
        S->tailNew = S->tailNew + 1;
    }
}

static void bank_lock(Bank *b) { /* func_009B74, func_009B28 */
    if (!b->lru) return;
    for (int i = 0; i < BANKS; i++)
        if (s_bank[i].lru > b->lru) s_bank[i].lru--;
    b->lru = 0;
}

static void bank_free(Bank *b) { /* func_009C14 */
    if (b->id < 0) return;
    WdHead *head = b->head;
    const int id = b->id;
    bank_lock(b);
    b->id = -1;
    b->head = NULL;
    if (head && bank_find(id) < 0) { /* no other slot has it */
        if (head->spu_addr) block_remove(s_spuBlock, head->spu_addr);
        for (int i = 0; i < CUTS * 4; i++)
            if (s_cut[i].head == head) s_cut[i].head = NULL;
        heap_free(head);
    }
}

/* func_00B5EC */
void iop_bank_use(int what, int id) {
    const int i = bank_find(id);
    if (what & 5) {
        if (what & 1) {
            extern int iop_sep_uses(int bank);
            if (iop_sep_uses(id)) return;
        } else
            for (int k = 0; k < 2; k++)
                if (D->song[k].active && D->song[k].bank == id) return;
        if (i < FIXED_BANKS || s_bank[i].lru) return;
        for (int k = FIXED_BANKS; k < BANKS; k++)
            if (s_bank[k].lru) s_bank[k].lru++;
        s_bank[i].lru = 1;
    } else if (i >= FIXED_BANKS) bank_lock(&s_bank[i]);
}

/* A music that fades out still holds its sequence and its bank. When a scene is skipped or the game runs at two or four times its speed, the next one
 * comes before the fade has ended (its time is the sound's): the loader waits for that. Called with os_own(); 0 = no fade, or it takes too long */
static int fade_wait(int *waited) {
    int i = 0;
    while (i < 2 && !(D->song[i].active && D->song[i].fade_cnt && (D->song[i].flags & 0x10000))) i++;
    if (i == 2 || ++*waited > 500) return 0;
    os_own(0);
    voice_refill();
    os_sleep(10000);
    os_own(1);
    return 1;
}

/* In the small form there is often no room for two pieces at once. The one that plays ends then, else the next one would not be heard at all. 0 = it would
 * not help, or they end already */
static int music_ends(u32 size) {
    u32 room = SPU_END;
    int n = 0;
    if (s_size.samples == SPU_RAM_HIGH) return 0;
    for (const Block *b = s_spuBlock; b->size; b++) room -= b->size;
    for (int i = 0; i < 2; i++) {
        const WdHead *h = D->song[i].active ? iop_bank(D->song[i].bank) : NULL;
        if (h) room += h->size;
    }
    for (int i = 0; i < 2 && room >= size; i++) {
        if (!D->song[i].active || (D->song[i].flags & 0x10000)) continue;
        drv_song_fade_out(D, D->song[i].id, 30);
        n++;
    }
    return n;
}

/* func_0095C4: a piece at a given address; whatever is there goes */
static void spu_take(u32 at, u32 size) {
    for (Block *b = s_spuBlock; b->size;) {
        if (b->at >= at + size || b->at + b->size <= at) {
            b++;
            continue;
        }
        const u32 hit = b->at;
        for (int i = 0; i < BANKS; i++)
            if (s_bank[i].head && s_bank[i].head->spu_addr == hit) bank_free(&s_bank[i]);
        block_remove(s_spuBlock, hit);
        b = s_spuBlock;
    }
    block_insert(s_spuBlock, at, size);
}

/* func_009D04 and func_0150C0: the original plans all moves and lets a thread copy; here each one is done at once */
static void bank_move(Bank *b, u32 to) {
    WdHead *h = b->head;
    const u32 from = h->spu_addr;
    block_remove(s_spuBlock, from);
    spu_take(to, h->size);
    memmove(D->ram + to, D->ram + from, h->size);
    iop_spu_sync(D->ram + to, h->size);
    drv_bank_moved(D, from, to, h->size);
    h->spu_addr = to;
}

static Bank *bank_at(u32 at) { /* func_009D50 with mode 2 */
    for (int i = 0; i < BANKS; i++)
        if (s_bank[i].head && s_bank[i].head->size && s_bank[i].head->spu_addr == at) return &s_bank[i];
    return NULL;
}
static Bank *bank_fitting(u32 above, u32 max) { /* mode 0: the largest one behind an address that is not larger than max */
    Bank *best = NULL;
    u32 size = 0;
    for (int i = 0; i < BANKS; i++) {
        const WdHead *h = s_bank[i].head;
        if (h && h->spu_addr > above && h->size <= max && h->size > size) {
            best = &s_bank[i];
            size = h->size;
        }
    }
    return best;
}
static int bank_sounds(const WdHead *h) { /* func_015008 */
    for (int i = 0; i < DRV_VOICES; i++) {
        const u32 at = D->spu->v[i].addr;
        if (spu_envx(D->spu, i) > 0 && at >= h->spu_addr && at < h->spu_addr + h->size) return 1;
    }
    return 0;
}

/* func_009EDC (slide 0: fills each gap with the largest bank that fits) and func_00A038 (slide 1: moves the silent bank behind a
 * gap down); the largest gap afterwards */
static u32 spu_compact(int slide) {
    const Block *b = s_spuBlock;
    u32 cur = 0;
    do {
        u32 gap = b->at - cur;
        while (gap == 0 && b->size) {
            cur = b->at + b->size;
            b++;
            if (b->size) gap = b->at - cur;
        }
        if (gap && !slide) {
            Bank *k = bank_fitting(cur, gap);
            if (k) bank_move(k, cur);
        } else if (gap && b->size && b->at > 0x21fff) {
            Bank *k = bank_at(b->at);
            if (k && !bank_sounds(k->head)) bank_move(k, cur);
        }
        cur = b->at + b->size;
        b++;
    } while (b->size && b < s_spuBlock + BLOCKS);
    return block_gap(s_spuBlock, SPU_END);
}

/* func_00A200: makes the last large gap larger by moving its neighbours into the topmost gap */
static u32 spu_widen(u32 want) {
    int p = 0;
    while (s_spuBlock[p + 1].size) p++;
    if (!s_spuBlock[p].size || s_spuBlock[p].at <= 0x22000) goto out;
    u32 to, room;
    for (p--;; p--) {
        if (p < 0 || s_spuBlock[p].at <= 0x22000) goto out;
        to = s_spuBlock[p].at + s_spuBlock[p].size;
        room = s_spuBlock[p + 1].at - to;
        if (room) break;
    }
    int best = -1;
    u32 max = 0;
    for (p--; p >= 0 && s_spuBlock[p].at >= 0x22000; p--) {
        const u32 gap = s_spuBlock[p + 1].at - (s_spuBlock[p].at + s_spuBlock[p].size);
        if (gap > max) {
            max = gap;
            best = p;
        }
    }
    while (best >= 0 && room && s_spuBlock[best].at >= 0x22000) {
        const Block low = s_spuBlock[best], high = s_spuBlock[best + 1];
        if (!high.size || high.at - (low.at + low.size) >= want) break;
        const int up = low.size < high.size ? room >= high.size : room < low.size && room >= high.size;
        if (!up && room < low.size) break;
        const Block take = up ? high : low;
        Bank *k = bank_at(take.at);
        if (!k || take.at >= to) break;
        bank_move(k, to);
        to += take.size;
        room -= take.size;
        if (!up) best--;
    }
out:
    return block_gap(s_spuBlock, SPU_END);
}

#define FOR_MUSIC (-2) /* in place of a slot: any one, and the bank is a music's */

/* func_00A7A0: room for a bank; returns the slot's head in the heap or NULL. Called with os_own() */
static WdHead *bank_place(int slot, const WdHead *file, int id) {
    const u32 size = head_size(file);
    Bank *b;
    if (slot < 0) {
        for (b = s_bank + FIXED_BANKS; b < s_bank + BANKS && b->head; b++) {}
        if (b == s_bank + BANKS) {
            LOG("sound: no free slot for bank %d\n", id);
            return NULL;
        }
    } else {
        b = &s_bank[slot & 15];
        if (b->head) bank_free(b);
    }
    u32 fixed = file->spu_addr;
    if (fixed && (fixed < 0x7100 || fixed >= s_size.samples || file->size > s_size.samples - fixed)) { /* bank 127 has 88af900 there */
        LOG("sound: bank %d has the address %x\n", id, (unsigned)fixed);
        fixed = 0;
    }
    for (int tried = 0, waited = 0;;) {
        u32 at;
        if (fixed) {
            at = fixed;
            spu_take(at, file->size);
        } else at = block_alloc(s_spuBlock, file->size, SPU_END);
        if (at != ~0u) {
            WdHead *h = heap_alloc(size);
            if (h) {
                memcpy(h, file, size);
                h->id = (s16)id;
                h->spu_addr = at;
                b->id = id;
                b->lru = 0;
                b->head = h;
                return h;
            }
            block_remove(s_spuBlock, at);
        }
        /* func_00A6D0: the bank that has been out of use for the longest time goes */
        Bank *old = NULL;
        for (int i = FIXED_BANKS; i < BANKS; i++)
            if (s_bank[i].lru > (old ? old->lru : 0)) old = &s_bank[i];
        if (old) {
            bank_free(old);
            continue;
        }
        u32 gap = 0;
        for (; tried < 4 && gap < file->size; tried++)
            gap = tried == 1 ? spu_compact(1) : tried == 2 ? spu_widen(file->size) : spu_compact(0);
        if (gap < file->size) { /* also when all was tried and there is room, but none in the heap */
            if (fade_wait(&waited) || (slot == FOR_MUSIC && music_ends(file->size))) {
                tried = 0;
                continue;
            }
            LOG("sound: bank %d needs %u bytes of the SPU's memory, largest gap %u\n", id, (unsigned)file->size, (unsigned)block_gap(s_spuBlock, SPU_END));
            iop_error(4);
            return NULL;
        }
    }
}

static void want(int id) { /* func_013F30 */
    const int i = bank_find(id);
    if (i >= 0) {
        bank_lock(&s_bank[i]);
        return;
    }
    for (int k = 0; k < s_nWanted; k++)
        if (s_wanted[k] == id) return;
    if (s_nWanted < 32) s_wanted[s_nWanted++] = id;
}
static void unwant(int id) { /* func_014004 */
    int n = 0;
    for (int k = 0; k < s_nWanted; k++)
        if (s_wanted[k] != id) s_wanted[n++] = s_wanted[k];
    s_nWanted = n;
}

/* ------------------------------------------------------------------ sequences (D_019338): two */
typedef struct { s32 id, lru; u32 size; BgmHead *head; } Bgm;
static Bgm s_bgm[2];

static Bgm *bgm_find(int id) {
    for (int i = 0; i < 2; i++)
        if (s_bgm[i].size && s_bgm[i].id == id) return &s_bgm[i];
    return NULL;
}
static void bgm_free(Bgm *b) { /* func_00C0AC */
    iop_bank_use(4, b->head->bank);
    heap_free(b->head);
    *b = (Bgm){-1, 0, 0, NULL};
}
void iop_bgm_use(int on, int id) { /* func_00C1C8 */
    Bgm *b = bgm_find(id);
    if (!b) return;
    if (on) {
        if (!b->lru) return;
        for (int i = 0; i < 2; i++)
            if (s_bgm[i].lru > b->lru) s_bgm[i].lru--;
        b->lru = 0;
        return;
    }
    for (int k = 0; k < 2; k++)
        if (D->song[k].active && D->song[k].id == id) return;
    if (b->lru) return;
    for (int i = 0; i < 2; i++)
        if (s_bgm[i].lru) s_bgm[i].lru++;
    b->lru = 1;
}
void iop_bgm_clear(int id) { /* func_00C7A4 */
    for (int i = 0; i < 2; i++) {
        Bgm *b = &s_bgm[i];
        if (b->size && (id == -1 || b->id == id) && b->id != D->song[0].id && b->id != D->song[1].id) bgm_free(b);
    }
}

static void *heap_need(u32 size) { /* a sequence that does not play gives its memory, if there is no other */
    void *p = heap_alloc(size);
    for (int i = 0; i < 2 && !p; i++) {
        if (!s_bgm[i].size || !s_bgm[i].lru) continue;
        bgm_free(&s_bgm[i]);
        p = heap_alloc(size);
    }
    return p;
}

/* func_00C348: a copy of a sequence in the heap, in the place of the older one */
static BgmHead *bgm_store(BgmHead *file) {
    for (int tried = 0, waited = 0; tried < 2; tried++) {
        Bgm *b = NULL;
        for (int i = 0; i < 2 && !b; i++)
            if (!s_bgm[i].size) b = &s_bgm[i];
        if (!b) {
            for (int i = 0; i < 2; i++)
                if (s_bgm[i].lru > (b ? b->lru : 0)) b = &s_bgm[i];
            if (!b) { /* both are in use */
                if (!fade_wait(&waited)) return NULL;
                tried = -1;
                continue;
            }
            bgm_free(b);
            continue;
        }
        file->size = (file->size + 3) & ~3u;
        BgmHead *copy = heap_need(file->size);
        if (!copy) {
            iop_error(13);
            return NULL;
        }
        memcpy(copy, file, file->size);
        for (int i = 0; i < 2; i++)
            if (s_bgm[i].lru) s_bgm[i].lru++;
        *b = (Bgm){file->id, 1, file->size, copy};
        return copy;
    }
    return NULL;
}

/* ------------------------------------------------------------------ effects: the block with the common ones, the separate ones */
#define SEPS 192
typedef struct { char magic[8]; u32 w08; u32 size; s32 offset[]; } SeBlockHead; /* w08 >> 16: number of effects */
typedef struct { u32 magic[2]; s32 id; u32 size; u8 body[]; } SepHead;
typedef struct { s32 id; u32 size; SepHead *data; } Sep;
static SeBlockHead *s_seBlock;
static Sep s_sep[SEPS];

static int effect_bank(const u8 *body) { return body[1] | (body[2] << 8); }

int iop_sep_uses(int bank);
int iop_sep_uses(int bank) {
    for (int i = 0; i < SEPS; i++)
        if (s_sep[i].size && effect_bank(s_sep[i].data->body) == bank) return 1;
    return 0;
}
static Sep *sep_find(s32 id) {
    for (int i = 0; i < SEPS; i++)
        if (s_sep[i].size && s_sep[i].id == id) return &s_sep[i];
    return NULL;
}
static void sep_free(Sep *s) { /* func_00B8D4 */
    const int bank = effect_bank(s->data->body);
    drv_se_stop(D, s->id);
    heap_free(s->data);
    *s = (Sep){-1, 0, NULL};
    iop_bank_use(1, bank);
}
/* func_00BC2C: all (-1), one, or all but those of a list */
static void sep_clear(s32 id, const s32 *keep, int n) {
    for (int i = 0; i < SEPS; i++) {
        Sep *s = &s_sep[i];
        if (!s->size) continue;
        if (!keep) {
            if (id == -1 || s->id == (s32)((u32)id | 0x80000000u)) sep_free(s);
            continue;
        }
        int k = 0;
        while (k < n && s->id != (s32)((u32)keep[k] | 0x80000000u)) k++;
        if (k == n) sep_free(s);
        else iop_bank_use(2, effect_bank(s->data->body));
    }
}

static const u8 *seblock_entry(int n, const u8 **end) { /* NULL = the block has no such effect */
    const SeBlockHead *b = s_seBlock;
    const int count = b ? (s16)(b->w08 >> 16) : 0;
    if (n < 0 || n >= count || b->offset[n] == -1) return NULL;
    if (end) *end = (const u8 *)b + b->size;
    return (const u8 *)&b->offset[count] + b->offset[n];
}

/* func_0079A0, func_007A84 */
static void effect_start(int separate, s32 serial, s32 id, int pan, int volume) {
    const u8 *data, *end = NULL;
    clear_error(16);
    if (separate) {
        id = (s32)((u32)id | 0x80000000u);
        const Sep *s = sep_find(id);
        data = s ? s->data->body : NULL;
        if (s) end = (const u8 *)s->data + s->size;
    } else data = seblock_entry(id, &end);
    if (data) drv_se_start(D, data, end, serial, id, pan, volume);
    else iop_error(16);
}

/* ------------------------------------------------------------------ loader */
enum { J_DONE, J_BANK, J_WANTED, J_BATTLE, J_MUSIC, J_MUSIC_READ, J_SEBLOCK, J_SEPS, J_VOICE };

static void job(int what, s32 a, s32 b) {
    const u32 n = S->jobNew;
    if (n - S->jobOut == 32) { /* the game waits after each command, so this cannot come from it */
        LOG("sound: too many load commands\n");
        return;
    }
    S->job[n % 32] = (Job){(u8)what, a, b};
    S->jobNew = n + 1;
    if (!os_remote()) publish();
}

void iop_stream_half(int half) {
    S->halfNew = (S->halfNew & ~1u) + 2 + (u32)half;
    if (!os_remote()) publish();
}

static int disc(s64 pos, void *to, u32 size) {
    for (int i = 0; i < 3; i++) {
        if (iop_host->read(pos, to, (int)size) == 0) return 1;
        os_sleep(10000);
    }
    iop_error(31);
    return 0;
}

/* ------------------------------------------------------------------ shouts from the disc */
#define CRIES 64
static struct { s32 at[CRIES + 1], n; } __attribute__((aligned(64))) s_cry; /* where each line begins in the file, and the end; lines of the cache of its own */

void iops_shouts(u32 sector, u32 size) {
    s_cry.n = 0;
    if (!disc((s64)sector * 2048, s_cry.at, CRIES * 4)) return;
    const int n = s_cry.at[0] / 4; /* the first line follows the table */
    if (n < 1 || n > CRIES) return;
    s_cry.at[n] = (s32)size;
    S->crySector = sector;
    s_cry.n = n;
}

static void cry_read(void) {
    while (S->cryIn != S->cryDone) {
        const u32 n = S->cryIn;
        const s32 line = S->cryLine;
        const u32 at = line >= 0 && line < s_cry.n ? (u32)s_cry.at[line] : 0, size = at ? (u32)s_cry.at[line + 1] - at : 0;
        s_shout[0] = 0;
        if (size >= 32 && size <= s_size.shouts) disc((s64)S->crySector * 2048 + at, s_shout, size);
        iop_spu_sync(s_shout, s_size.shouts);
        S->cryDone = n;
    }
}

static void tail_read(void) {
    const u32 in = S->tailIn;
    if (in == s_tailLoad.seen) return;
    s_tailLoad.seen = in;
    for (int i = 0; i < TAILS; i++) {
        if (s_tailLoad.start[i] != S->tail[i].start) {
            s_tailLoad.start[i] = S->tail[i].start;
            s_tailLoad.parts[i] = 0;
        }
        for (; s_tailLoad.parts[i] < S->tail[i].want && s_tailLoad.start[i] == S->tail[i].start; s_tailLoad.parts[i]++) {
            const u32 n = s_tailLoad.parts[i], half = n & 1;
            os_own(1);
            const Cut c = s_cut[S->tail[i].cut];
            int ring = s_tail[i].ring;
            os_own(0);
            const u32 from = c.pos + n * TAIL_HALF;
            if (!c.head || from >= c.end) continue;
            const u32 size = c.end - from < TAIL_HALF ? c.end - from : TAIL_HALF;
            u8 *to = D->ram + tail_ring(&c, ring) + half * TAIL_HALF;
            disc((s64)(S->waveBase + s_waveInfo[c.id]) * 2048 + from, to, size);
            if (half && from + size < c.end) to[TAIL_HALF - 16 + 1] |= 3; /* back to the ring's begin */
            iop_spu_sync(to, size);
            S->tailDone = S->tailDone + 1;
        }
    }
}

static void voice_refill(void) {
    cry_read();
    tail_read();
    const u32 half = S->half;
    if (half == S->halfDone) return;
    S->halfDone = half;
    const u32 at = S->voiceNext;
    u8 *to = s_voice + (half & 1) * 0x4000;
    S->voiceNext = at + 0x4000;
    disc((s64)S->voiceSector * 2048 + at, to, 0x4000);
    iop_spu_sync(to, 0x4000);
}

/* long reads in pieces, so that a voice that plays gets its data in between */
static int disc_long(s64 pos, u8 *to, u32 size) {
    while (size) {
        const u32 n = size < 0x8000 ? size : 0x8000;
        voice_refill();
        if (!disc(pos, to, n)) return 0;
        pos += n;
        to += n;
        size -= n;
    }
    return 1;
}

/* finds a bank's long samples; the header in s_music then describes the shorter bank. part: what stays in memory of the file's samples */
typedef struct { u32 from, size; } Part;
static int bank_cut(WdHead *file, s64 pos, int id, Part *part, Cut *cut) {
    const u32 head = head_size(file), all = file->size;
    WdRegion *const r = (WdRegion *)((u8 *)file + head) - file->regions;
    int n = 0, most = 0;
    u32 gone = 0, size = all;
    for (int i = 0; i < CUTS * 4 && most < CUTS; i++) most += !s_cut[i].head; /* only the loader fills them */
    part[0].from = 0;
    for (u32 at = 0; at < all && s_size.samples < SPU_RAM_HIGH;) { /* each sample from the first on */
        u32 next = all, looped = 0;
        for (u32 i = 0; i < file->regions; i++) {
            const u32 k = r[i].smp_off & ~15u;
            if (k > at && k < next) next = k;
            if (k == at) looped |= r[i].loop_off | (r[i].flags & 0x10);
        }
        u8 last[16];
        if (!looped && next - at >= TAIL_MIN && n < most && disc(pos + head + next - 16, last, 16) && last[1] == 1) {
            part[n].size = at + TAIL_HEAD - part[n].from;
            part[n + 1].from = next;
            cut[n++] = (Cut){NULL, id, at - gone, 0, 0, head + at + TAIL_HEAD, head + next};
            gone += next - at - TAIL_HEAD;
        }
        at = next;
    }
    part[n].size = all - part[n].from;
    const u32 rings = n < TAIL_RINGS / 2 ? (u32)n * 2 : TAIL_RINGS; /* a note may still fade out when the next one begins */
    if (gone <= rings * TAIL_HALF * 2) return part[0].size = all, 0;
    for (u32 i = 0; i < file->regions; i++) {
        const u32 k = r[i].smp_off & ~15u;
        for (int c = n - 1; c >= 0; c--) {
            if (k + head + TAIL_HEAD == cut[c].pos) r[i].flags |= REGION_TAIL;
            if (k >= part[c + 1].from) {
                r[i].smp_off -= part[c + 1].from - (cut[c].at + TAIL_HEAD);
                break;
            }
        }
    }
    size = (all - gone + 63) & ~63u;
    for (int c = 0; c < n; c++) {
        cut[c].rings = size;
        cut[c].count = (s32)rings;
    }
    file->size = size + rings * TAIL_HALF * 2;
    return n;
}

/* func_00AAA8 */
static int bank_load(int slot, int id) {
    os_own(1);
    if (slot >= 0 && s_bank[slot].id != id) bank_free(&s_bank[slot]);
    int i = bank_find(id);
    if (i >= 0) {
        if (slot >= 0 && i != slot) {
            s_bank[slot].id = id;
            s_bank[slot].head = s_bank[i].head;
            i = slot;
        }
        bank_lock(&s_bank[i]);
        os_own(0);
        return 1;
    }
    os_own(0);
    if (id < 0 || id >= (int)(sizeof s_waveInfo / 4)) {
        iop_error(3);
        return 0;
    }
    const s64 pos = (s64)(S->waveBase + s_waveInfo[id]) * 2048;
    WdHead *file = (WdHead *)s_music;
    if (!disc_long(pos, s_music, 0x1000)) return 0;
    if (file->magic != 0x4457 || head_size(file) > s_size.buffer) {
        LOG("sound: bank %d at sector %d is not a bank\n", id, (int)(pos / 2048));
        iop_error(1);
        return 0;
    }
    const u32 head = head_size(file);
    if (head > 0x1000 && !disc_long(pos + 0x1000, s_music + 0x1000, head - 0x1000)) return 0;
    Part part[CUTS + 1];
    Cut cut[CUTS];
    const int cuts = bank_cut(file, pos, id, part, cut);
    os_own(1);
    const WdHead *h = bank_place(slot, file, id);
    const u32 to = h ? h->spu_addr : 0;
    for (int i = 0, k = 0; h && k < cuts; i++)
        if (!s_cut[i].head) {
            s_cut[i] = cut[k++];
            s_cut[i].head = h;
        }
    os_own(0);
    if (!h) return 0;
    int ok = 1;
    u32 at = to;
    for (int i = 0; i <= cuts && ok; i++) {
        ok = disc_long(pos + head + part[i].from, D->ram + at, part[i].size);
        at += part[i].size;
        if (i < cuts) D->ram[at - 16 + 1] |= 3; /* to the ring */
    }
    iop_spu_sync(D->ram + to, at - to);
    if (!ok) {
        os_own(1);
        bank_free(&s_bank[bank_find(id)]);
        os_own(0);
    }
    return ok;
}

static void battle_bank(void) { /* func_00B1E0 */
    const u8 *from = s_wave ? s_wave : S->from[0];
    const u32 most = s_wave ? WAVE_SIZE : S->fromSize[0];
    WdHead *file = (WdHead *)from;
    if (!s_wave) { /* the header is changed below */
        const u32 head = most >= sizeof *file ? head_size(file) : 0;
        file = (WdHead *)s_music;
        file->magic = 0;
        if (head <= most && head <= s_size.buffer) memcpy(s_music, from, head);
    }
    const int id = file->id;
    os_own(1);
    const int i = bank_find(id);
    if (i >= 0) bank_lock(&s_bank[i]);
    else if (file->magic != 0x4457) iop_error(5);
    else {
        file->size = (file->size + 63) & ~63u;
        const u32 head = head_size(file);
        const WdHead *h = bank_place(-1, file, id);
        if (h) {
            u32 size = file->size;
            if (head + size > most) {
                if (s_wave) iop_error(6); /* else the size was rounded up, and the game's data ends earlier */
                size = head < most ? most - head : 0;
            }
            memcpy(D->ram + h->spu_addr, from + head, size);
            iop_spu_sync(D->ram + h->spu_addr, size);
        }
    }
    unwant(id);
    os_own(0);
}

/* func_00C43C, func_00C564: a sequence from the buffer or from the disc, then its bank */
static void music_load(int id, int read) {
    BgmHead *file = (BgmHead *)s_music;
    int bank = -1;
    os_own(1);
    Bgm *b = read ? bgm_find(id) : NULL;
    os_own(0);
    if (read && !b) {
        const u32 n = (u32)id < sizeof s_musicInfo / 8 ? s_musicInfo[id].size : 0;
        if (n == 0 || n > 0xffff || n > s_size.buffer) {
            iop_error(n ? 10 : 11);
            return;
        }
        if (!disc_long((s64)(S->musicBase + (s32)s_musicInfo[id].sector) * 2048, s_music, n)) return;
    }
    os_own(1);
    if (!b) {
        clear_error(9);
        if (file->magic != 0x204d4742 || file->size > s_size.buffer) iop_error(9);
        else b = bgm_find(file->id);
    }
    if (b) { /* func_00BFE8: the most recent one of those that do not play */
        if (b->lru) {
            for (int i = 0; i < 2; i++)
                if (s_bgm[i].lru && s_bgm[i].lru < b->lru) s_bgm[i].lru++;
            b->lru = 1;
        }
        for (int i = 0; i < 2; i++) /* at two or four times the speed it still fades out here and would be gone at the end of that */
            if (D->song[i].active && D->song[i].id == b->id && (D->song[i].flags & 0x10000)) D->song[i].flags |= 0x20000;
        bank = b->head->bank;
    } else if (!(S->status[1] >> 9 & 1)) {
        const BgmHead *h = bgm_store(file);
        if (h) bank = h->bank;
    }
    os_own(0);
    if (bank >= 0) bank_load(FOR_MUSIC, bank);
}

static void seblock_store(void) { /* func_00BE50 */
    SeBlockHead *file = (SeBlockHead *)s_music;
    os_own(1);
    heap_free(s_seBlock);
    file->size = (file->size + 3) & ~3u;
    s_seBlock = file->size <= s_size.buffer ? heap_alloc(file->size) : NULL;
    if (s_seBlock) memcpy(s_seBlock, file, file->size);
    else iop_error(13);
    os_own(0);
}

static void seps_store(s32 left) { /* func_0149F4, func_00BB90, func_00BA1C */
    u8 *p = s_music;
    clear_error(17);
    while (left > 16) {
        SepHead *file = (SepHead *)p;
        const s32 size = (s32)file->size;
        if (file->magic[0] != 0x65536553 || file->magic[1] != 0x20202070) {
            iop_error(17);
            break;
        }
        if (size <= 0 || (size & 3) || size > left) {
            iop_error(18);
            break;
        }
        const s32 id = (s32)((u32)file->id | 0x80000000u);
        os_own(1);
        const Sep *s = sep_find(id);
        if (!s) {
            for (int i = 0; i < SEPS && !s; i++) {
                if (s_sep[i].size) continue;
                SepHead *copy = heap_need((u32)size);
                if (!copy) break;
                memcpy(copy, file, (size_t)size);
                s_sep[i] = (Sep){id, (u32)size, copy};
                s = &s_sep[i];
            }
        }
        if (s) want(effect_bank(s->data->body));
        os_own(0);
        if (!s) {
            iop_error(13);
            break;
        }
        left -= size;
        p += size;
    }
}

static void load_wanted(void) {
    for (;;) {
        os_own(1);
        const int n = s_nWanted, id = s_wanted[0];
        os_own(0);
        if (!n) break;
        bank_load(-1, id);
        os_own(1);
        unwant(id);
        os_own(0);
    }
}

void iops_loader(void) {
    os_wait_loader();
    voice_refill();
    if (S->jobIn == S->jobOut) return;
    const Job j = S->job[S->jobOut % 32];
    const int bit = j.what == J_BATTLE ? ST_BATTLE : j.what == J_SEBLOCK ? ST_SEBLOCK : j.what == J_SEPS ? ST_SEP :
                    j.what == J_BANK || j.what == J_WANTED ? ST_WAVE : -1;
    if (bit >= 0) flag(bit, 1);
    switch (j.what) {
    case J_BANK: bank_load(j.a, j.b); break;
    case J_WANTED: load_wanted(); break;
    case J_BATTLE: battle_bank(); break;
    case J_MUSIC: music_load(-1, 0); break;
    case J_MUSIC_READ: music_load(j.a, 1); break;
    case J_SEBLOCK: seblock_store(); break;
    case J_SEPS:
        seps_store(j.a);
        if (j.b) load_wanted();
        break;
    case J_VOICE: /* func_014BA4 */
        S->voiceSector = j.a;
        S->voiceNext = (u32)j.b * 2048 + 0x8000;
        S->halfDone = S->half;
        disc((s64)j.a * 2048 + j.b * 2048, s_voice, VOICE_RING);
        iop_spu_sync(s_voice, VOICE_RING);
        S->voicePending = 0;
        break;
    }
    if (bit >= 0) flag(bit, 0);
    S->jobOut = S->jobOut + 1;
    finished();
    if (j.what == J_VOICE) flag(ST_VOICE_READY, 1);
}

/* ------------------------------------------------------------------ straight stream: the sound of a movie, PCM in two halves */
static struct { int on; u32 area, pos; DrvRamp vol; } __attribute__((aligned(64))) s_straight /* its line of the cache is its own */ = {0, 0xc800, 0, {0x7fff000, 0, 0}};

static void straight_status(void) {
    const u32 half = s_straight.pos / (s_straight.area / 4 / 2);
    status(4, half & 1);
    status(8, (u32)s_straight.vol.val >> 12);
    status(9, (half & 1) << 24 | (WAVE_AT + s_straight.pos / 256 * 1024));
}
static void straight_stop(int keep) { /* func_00E9A0 */
    s_straight.on = 0;
    if (!keep) s_straight.pos = 0;
    flag(ST_STRAIGHT, 0);
    straight_status();
}
static s32 straight_level(int volume) { return (volume ? ((volume + 1) << 8) - 1 : 0) << 12; }

/* 512 bytes left, 512 bytes right, at 48 kHz */
void iops_mix(s32 *mix, int frames) {
    if (!s_straight.on) return;
    const s32 vol = s_straight.vol.val >> 12;
    const u32 total = s_straight.area / 4, half = s_straight.pos / (total / 2);
    for (int i = 0; i < frames; i++) {
        const s16 *p = (const s16 *)(s_wave + s_straight.pos / 256 * 1024) + s_straight.pos % 256;
        *mix++ += (p[0] * vol) >> 15;
        *mix++ += (p[256] * vol) >> 15;
        if (++s_straight.pos >= total) s_straight.pos = 0;
    }
    if (s_straight.pos / (total / 2) != half) straight_status();
}

/* ------------------------------------------------------------------ commands: packets of 8 words, done at the next interrupt */
#define CMD_SEP_CLEAR 0x100 /* functions 9 and 10 of the RPC server: they take effect in order with the commands */
#define CMD_SEP_KEEP 0x101

static int packets(u32 cmd) { return cmd == 0x34 ? 4 : cmd == 0x0e ? 2 : 1; }

static void put(const void *data, int n) { /* n packets, all at once */
    const u8 *p = data;
    const u32 in = S->in;
    while (in - S->out > PACKETS - (u32)n) os_sleep(1000);
    for (int i = 0; i < n; i++) memcpy(S->ring[(in + (u32)i) % PACKETS], p + i * 32, 32);
    __sync_synchronize();
    S->in = in + (u32)n;
}

/* func_0111F4: sequence and bank are there */
static const Bgm *music_ready(int id) {
    clear_error(8);
    clear_error(0);
    const Bgm *b = bgm_find(id);
    if (!b) {
        LOG("sound: music %d is not loaded\n", id);
        iop_error(8);
        return NULL;
    }
    if (!iop_bank(b->head->bank)) {
        iop_error(0);
        return NULL;
    }
    return b;
}

static void music_start(const Bgm *b, int measure) {
    if (!drv_song_start(D, b->head, iop_bank(b->head->bank), measure)) LOG("sound: music %d is damaged\n", (int)b->id);
}

/* 0x16 start, 0x17 from a measure on, 0x18 while the old one ends, 0x19 cross fade */
static void music_command(int cmd, int id, int arg) {
    DrvSong *s = D->song;
    for (int i = 0; i < 2; i++)
        if (s[i].id == id) s[i].flags &= ~0x20000u;
    if (cmd == 0x19 && s[1].id == id) { /* back to the one before */
        if (!D->cross.cnt) return;
        drv_song_swap(D);
        if (arg) {
            const s32 x = 512 - (D->cross.val >> 12);
            D->cross = (DrvRamp){x << 12, ((512 - x) << 12) / arg, arg};
        }
        return;
    }
    if (s[0].id == id || s[1].id == id) return;
    const Bgm *b = music_ready(id);
    if (!b) {
        if (cmd == 0x19) drv_song_fade_out(D, s[0].id, arg);
        return;
    }
    if (cmd == 0x18 || (cmd == 0x19 && arg)) drv_song_swap(D);
    if (cmd == 0x19 && arg) D->cross = (DrvRamp){0, 0x200000 / arg, arg};
    music_start(b, cmd == 0x17 ? arg : 0);
}

static s32 tempo_value(s8 v) { return (v > 0 ? (v << 8) + 255 : v * 256) * 4096; }

static void ramp_to(DrvRamp *r, s32 value, int frames) { /* frames of 1/60 s, func_009148 and func_009298 */
    if (D->se_step != 120) frames = frames * 60 / 50;
    if (frames < 1) frames = 1;
    r->step = ((value | 0x800) - r->val) / frames;
    r->cnt = frames;
}

static void voice_start(int pan, int volume) { /* func_00DEE4 */
    if (S->voicePending) iop_error(20);
    else {
        clear_error(20);
        clear_error(21);
        if (s_voice[0] != 'V' || s_voice[1] != 'S') iop_error(21);
        else {
            straight_stop(0);
            flag(ST_VOICE_READY, 0);
            if (drv_stream_start(D, 1, s_voice, 0, pan, volume)) flag(ST_VOICE, 1);
        }
    }
}

static void memory_stream(int n, const u8 *data, const u8 *end, int pan, int volume) { /* func_00E54C, func_00E6D0 */
    if (!data || data + 32 > end || data[0] != 'V' || data[1] != 'S') {
        LOG("sound: no stream in the %s buffer\n", n ? "battle" : "shout");
        return;
    }
    straight_stop(0);
    flag(ST_VOICE_READY, 0);
    if (drv_stream_start(D, n, data, 1, pan, volume)) flag(n ? ST_VOICE : ST_SHOUT, 1);
}

static void reverb_set(const s32 *a) { /* 0x0a, func_014240: core, mode, depth, delay and feedback of the modes 7 and 8 */
    const s16 depth = (s16)a[2];
    if ((a[1] == 7 || a[1] == 8) && first_time(0x0a)) LOG("sound: TODO_STUB delay %d and feedback %d of echo mode %d\n", (int)a[3], (int)a[4], (int)a[1]);
    for (int c = 0; c < 2; c++) {
        if (a[0] == !c) continue; /* 0 or 1: this core only */
        drv_reverb_mode(D, c, a[1]);
        spu_set_evol(D->spu, c, depth, depth);
    }
    job(J_DONE, 0, 0);
}

static void command(const u32 *packet) {
    const int cmd = (int)packet[0];
    s32 a[7];
    memcpy(a, packet + 1, sizeof a);
    const s32 id = a[1] | ((a[0] & 1) ? (s32)0x80000000u : 0); /* of the effect commands */
    switch (cmd) {
    case 0x00:
        drv_silence(D);
        if (S->cryPending) { /* a shout that is still being read does not begin after it */
            S->cryPending = 0;
            flag(ST_SHOUT, 0);
        }
        break;
    case 0x01: case 0x02: break; /* mode of the CD drive, digital output */
    case 0x03: drv_play_mode(D, a[0]); break;
    case 0x04: D->se_step = a[0] ? 100 : 120; break;
    case 0x05: break; /* moving banks off: never needed */
    case 0x06: D->link_all = a[0] != 0; break;
    case 0x07:
        D->no_reverb = !a[0];
        if (D->no_reverb)
            for (int c = 0; c < 2; c++) spu_set_evol(D->spu, c, 0, 0);
        else D->g_upd |= 4;
        break;
    case 0x08:
        D->scale_enable = a[0];
        for (int i = 0; i < 2; i++)
            for (int k = 0; D->song[i].active && k < D->song[i].ntracks; k++) D->song[i].tracks[k].scale = a[0] ? D->song[i].scale : NULL;
        break;
    case 0x09: drv_pause(D, (u32)a[0], a[1]); break;
    case 0x0a: reverb_set(a); break;
    case 0x0b:
        for (int c = 0; c < 2; c++)
            if (a[0] != !c) spu_set_evol(D->spu, c, (s16)a[1], (s16)a[1]);
        break;
    case 0x0c: D->stream_reverb = a[0]; break;
    case 0x0d: /* func_00B4A8: one bank, all, or all that are not in use */
        if (a[0] >= 0) {
            const int i = bank_find(a[0]);
            if (i >= 0) bank_free(&s_bank[i]);
        } else
            for (int i = FIXED_BANKS; i < BANKS; i++)
                if (a[0] == -1 || (a[0] == -2 && s_bank[i].lru > 0)) bank_free(&s_bank[i]);
        break;
    case 0x0e:
        for (int i = 0; i < FIXED_BANKS; i++) bank_free(&s_bank[i]);
        break;
    case 0x0f: job(J_BANK, a[0], a[1]); break;
    case 0x10: job(J_WANTED, 0, 0); break;
    case 0x11: job(J_BATTLE, 0, 0); break;
    case 0x12: drv_song_stop(D, a[0]); break;
    case 0x13: iop_bgm_clear(a[0]); break;
    case 0x14: job(J_MUSIC, 0, 0); break;
    case 0x15: job(J_MUSIC_READ, a[0], 0); break;
    case 0x16: case 0x17: case 0x18: case 0x19: music_command(cmd, a[0], a[1]); break;
    case 0x1a:
        if (a[0] < 0) memset(D->replay, 0, sizeof D->replay);
        else D->replay[a[0] & 0xff] = 0;
        break;
    case 0x1b:
        if (D->song[0].active && !(D->song[0].flags & 0x40000)) D->replay[D->song[0].id & 0xff] = (u16)D->song[0].measure;
        break;
    case 0x1c: drv_song_volume(D, a[0], a[1]); break;
    case 0x1d:
        if (a[1]) drv_song_ramp(D, a[0], a[1], a[2]);
        else drv_song_volume(D, a[0], a[2]);
        break;
    case 0x1e: D->tempo_mod = (DrvRamp){tempo_value((s8)a[0]), 0, 0}; break;
    case 0x1f:
        if (a[0]) ramp_to(&D->tempo_mod, tempo_value((s8)a[1]), a[0]);
        else D->tempo_mod = (DrvRamp){tempo_value((s8)a[1]), 0, 0};
        break;
    case 0x20: drv_pitch(D, (s16)a[0] * 4096); break;
    case 0x21:
        if (a[0]) ramp_to(&D->pitch, (s16)a[1] * 4096, a[0]);
        else drv_pitch(D, (s16)a[1] * 4096);
        break;
    case 0x22: drv_mute_tracks(D, (u32)a[0], (u32)a[1]); break;
    case 0x23: D->multi = a[0] & 7; break;
    case 0x24: drv_song_fade_out(D, a[0], a[1] ? a[1] : 1); break;
    case 0x25: drv_se_stop(D, id); break;
    case 0x26: job(J_SEBLOCK, 0, 0); break;
    case 0x27: if (a[0] > 0) job(J_SEPS, a[0], a[1]); break;
    case 0x28: { /* the bank of a common effect */
        const u8 *body = seblock_entry(a[0], NULL);
        if (a[1]) {
            if (body) job(J_BANK, -1, effect_bank(body));
            else job(J_DONE, 0, 0);
        } else if (body) want(effect_bank(body));
        break;
    }
    case 0x29: case 0x2a:
        effect_start(a[0] & 1, a[1], a[2], a[3], a[4]);
        D->song[2].step = cmd == 0x2a ? a[5] + 1 : 1;
        break;
    case 0x2b: drv_se_set(D, SE_VOLUME, id, 0, a[2]); break;
    case 0x2c: drv_se_set(D, SE_VOLUME, id, a[2], a[3]); break;
    case 0x2d: drv_se_set(D, SE_PAN, id, 0, a[2]); break;
    case 0x2e: drv_se_set(D, SE_PAN, id, a[2], a[3]); break;
    case 0x2f: drv_se_set(D, SE_PITCH, id, 0, (s16)a[2]); break;
    case 0x30: drv_se_set(D, SE_PITCH, id, a[2], (s16)a[3]); break;
    case 0x31: drv_se_set(D, SE_FADE_OUT, id, a[2] ? a[2] : 1, 0); break;
    case 0x32: drv_stream_stop(D, 1); break;
    case 0x33: straight_stop(a[0]); break;
    case 0x34: /* func_00DDA0 */
        drv_stream_stop(D, 1);
        flag(ST_VOICE_READY, 0);
        if ((a[2] & 0xff) && first_time(0x34)) LOG("sound: voices by file name are for the development kit\n");
        S->voicePending = 1;
        s_voice[0] = 0;
        job(J_VOICE, a[0], a[1]);
        break;
    case 0x35: voice_start(a[0], a[1]); break;
    case 0x36:
        if (s_wave) memory_stream(1, s_wave + (a[0] & 1) * 0x10000, s_wave + WAVE_SIZE, a[1], a[2]);
        else memory_stream(1, S->from[a[0] & 1], S->from[a[0] & 1] + S->fromSize[a[0] & 1], a[1], a[2]);
        break;
    case 0x37: {
        if (S->crySector) { /* the loader fetches it, and shout_start() goes on. The one before ends here, its data goes */
            drv_stream_stop(D, 0);
            S->cryLine = a[0];
            S->cryPan = a[1];
            S->cryVolume = a[2];
            S->cryPending = 1;
            S->cryNew = S->cryNew + 1;
            flag(ST_SHOUT, 1);
            if (!os_remote()) publish();
            break;
        }
        const s32 *at = (const s32 *)s_shout;
        const u32 off = (u32)a[0] < 0x400 ? (u32)at[a[0]] : ~0u;
        if (off < s_size.shouts) memory_stream(0, s_shout + off, s_shout + s_size.shouts, a[1], a[2]);
        break;
    }
    case 0x38: /* func_00EB80: 1 PCM, 2 AC-3 for the digital output, which nothing can decode here */
        if ((a[0] & 2) && first_time(0x38)) LOG("sound: TODO_STUB AC-3 of a movie\n");
        if (!(a[0] & 1) || !s_wave) break;
        s_straight.on = 1;
        flag(ST_STRAIGHT, 1);
        straight_status();
        break;
    case 0x39: job(J_DONE, 0, 0); break; /* digital output on or off */
    case 0x3a: case 0x3b: { /* volume of the voice */
        const int volume = cmd == 0x3a ? a[0] : a[1], frames = cmd == 0x3a ? 0 : a[0];
        const s32 to = (volume ? ((volume + 1) << 7) - 1 : 0) << 12;
        DrvRamp *r = &D->st[1].vol;
        if (frames) *r = (DrvRamp){r->val, ((to | 0x800) - r->val) / frames, frames};
        else {
            *r = (DrvRamp){to, 0, 0};
            drv_stream_volume(D, 1);
        }
        break;
    }
    case 0x3c: case 0x3d: { /* its place */
        const int frames = cmd == 0x3c ? 0 : a[0];
        const s32 to = ((cmd == 0x3c ? a[0] : a[1]) + 64) << 12;
        DrvRamp *r = &D->st[1].pan;
        if (frames) *r = (DrvRamp){r->val, (to - r->val) / frames, frames};
        else {
            *r = (DrvRamp){to, 0, 0};
            drv_stream_volume(D, 1);
        }
        break;
    }
    case 0x3e: case 0x3f: { /* volume of a movie */
        const int frames = cmd == 0x3e ? 0 : a[0];
        const s32 to = straight_level(cmd == 0x3e ? a[0] : a[1]);
        DrvRamp *r = &s_straight.vol;
        *r = frames ? (DrvRamp){r->val, ((to | 0x800) - r->val) / frames, frames} : (DrvRamp){to, 0, 0};
        break;
    }
    case 0x40:
        if (a[0] >= 2048 && a[0] <= WAVE_SIZE) {
            s_straight.area = (u32)a[0] & ~2047u;
            s_straight.pos = 0;
        }
        break;
    case CMD_SEP_CLEAR: sep_clear(a[0], NULL, 0); break;
    case CMD_SEP_KEEP: sep_clear(0, a, 7); break;
    default:
        if (first_time(cmd & 0x7f)) LOG("sound: unknown command %02x\n", (unsigned)cmd);
    }
}

static void shout_start(void) {
    S->cryPending = 0;
    os_refresh();
    memory_stream(0, s_shout, s_shout + s_size.shouts, S->cryPan, S->cryVolume);
    if (!D->st[0].on) flag(ST_SHOUT, 0);
}

/* one interrupt: func_000CD0 */
void iops_levels(const int *level) { drv_levels(D, level); }

void iops_tick(void) {
    drv_interrupt(D);
    if (s_straight.vol.cnt && (D->count & 3) == 0) {
        s_straight.vol.cnt--;
        s_straight.vol.val += s_straight.vol.step;
    }
    const u32 in = S->in;
    if (in != S->out) os_refresh(); /* they may be about new data from the game */
    for (u32 out = S->out; out != in; S->out = out) {
        const u32 *p = S->ring[out % PACKETS];
        const int n = packets(p[0]);
        command(p);
        out += (u32)n;
    }
    if (S->cryPending && S->cryDone == S->cryNew) shout_start();
    const int voice = D->st[1].on, shout = D->st[0].on;
    drv_streams(D);
    tail_service();
    if (voice && !D->st[1].on) flag(ST_VOICE, 0);
    if (shout && !D->st[0].on) flag(ST_SHOUT, 0);
    status(5, (u32)D->st[0].on);
    status(6, (u32)D->st[1].on);
    const u32 effects = drv_se_mask(D);
    S->songs = (u32)(D->song[0].active | D->song[1].active);
    for (u32 i = 0; effects >> i; i++)
        if (effects >> i & 1) S->serial[i] = D->se[i].se_id;
    S->effects = effects;
    S->voice = (u32)D->st[1].on;
    S->shout = (u32)D->st[0].on | (u32)S->cryPending;
    S->straight = s_straight.on || s_straight.pos ? (s_straight.pos / (s_straight.area / 8) & 1) << 24 | (WAVE_AT + s_straight.pos / 256 * 1024) : WAVE_AT;
}

static u32 effect_plays(s32 id) { /* 24 - track or 0 */
    const u32 effects = S->effects;
    for (int i = 0; effects >> i; i++)
        if ((effects >> i & 1) && S->serial[i] == id) return (u32)(DRV_SE_TRACKS - i);
    return 0;
}

/* ------------------------------------------------------------------ the game's side: RPC server 0x1000 and DMA */
void iops_rpc(int fn, const void *send, int sendSize, void *receive, int receiveSize) {
    u32 b[16] = {0};
    if (fn == 0) { /* func_0105F4: commands, and what plays */
        const u8 *p = send;
        for (int left = sendSize / 32, n; left > 0; left -= n, p += n * 32) {
            u32 cmd;
            memcpy(&cmd, p, 4);
            n = packets(cmd);
            if (n > left) break;
            put(p, n);
        }
        b[0] = S->count;
        b[4] = S->songs;
        b[6] = S->effects != 0;
        b[12] = S->voice;
        b[13] = S->shout;
        goto out;
    }
    memcpy(b, send, (size_t)(sendSize < (int)sizeof b ? sendSize : (int)sizeof b));
    switch (fn) {
    case 1: /* func_010100 */
        if (b[0]) LOG("sound: the game asks for the files of the development kit\n");
        S->status = (u32 *)(uintptr_t)b[1];
        for (int i = 0; i < 16; i++) status(i, 0);
        b[0] = ADDRESS(s_music);
        b[1] = ADDRESS(s_waveInfo);
        b[2] = ADDRESS(s_musicInfo);
        b[3] = WAVE_AT;
        b[4] = ADDRESS(s_shout);
        break;
    case 4: S->waveBase = (s32)b[0]; break;
    case 5: S->musicBase = (s32)b[0]; break;
    case 8: b[0] = S->songs; break;
    case 9: case 10: {
        u32 packet[8] = {fn == 9 ? CMD_SEP_CLEAR : CMD_SEP_KEEP};
        memcpy(packet + 1, b, 28);
        if (fn == 10 && b[7] != b[0]) { /* eight numbers, seven fit: the eighth replaces an empty one */
            for (int i = 1; i < 8; i++)
                if ((packet[i] | 0x80000000u) == 0xffffffffu) {
                    packet[i] = b[7];
                    b[7] = ~0u;
                    break;
                }
            if ((b[7] | 0x80000000u) != 0xffffffffu) LOG("sound: effect %u is not kept\n", (unsigned)b[7]);
        }
        put(packet, 1);
        b[0] = 0;
        break;
    }
    case 12: b[0] = effect_plays((s32)b[0]); break;
    case 13: b[0] = effect_plays((s32)(b[0] | 0x80000000u)); break;
    case 14: b[0] = S->effects; break;
    case 15: b[0] = S->voice; break;
    case 16: b[0] = S->shout; break;
    case 18: b[0] = S->straight; break;
    case 19: b[0] = 0; break;
    case 25: {
        os_own(1);
        const WdHead *h = iop_bank((int)b[0]);
        b[0] = h ? h->spu_addr : 0;
        os_own(0);
        break;
    }
    default: /* 2, 3, 6, 7, 11: files of the development kit; 17 AC-3; the rest reports memory to the debug menus */
        if (first_time(0x40 + (fn & 63))) LOG("sound: TODO_STUB function %d\n", fn);
        b[0] = 0;
    }
out:
    if (receive && receiveSize > 0) memcpy(receive, b, (size_t)(receiveSize < (int)sizeof b ? receiveSize : (int)sizeof b));
}

void iops_transfer(const void *data, u32 address, int size) {
    const struct { u8 *at; u32 size; } window[] = { /* where the game may send data to */
        {s_music, s_size.buffer}, {s_shout, s_size.shouts}, {(u8 *)s_waveInfo, sizeof s_waveInfo}, {(u8 *)s_musicInfo, sizeof s_musicInfo}, {s_wave, s_size.battle}};
    if (!s_wave && size > 0 && (address == WAVE_AT || address == WAVE_AT + 0x10000)) {
        const int n = address != WAVE_AT;
        iop_spu_sync(data, (u32)size); /* the other CPU reads it, too */
        S->from[n] = data;
        S->fromSize[n] = (u32)size;
        return;
    }
    for (unsigned i = 0; i < sizeof window / sizeof *window; i++) {
        const u32 off = address - ADDRESS(window[i].at);
        if (off >= window[i].size) continue;
        if (size < 0 || off + (u32)size > window[i].size) {
            LOG("sound: transfer of %d bytes is too long\n", size);
            size = (int)(window[i].size - off);
        }
        memcpy(window[i].at + off, data, (size_t)size);
        iop_spu_sync(window[i].at + off, (u32)size);
        return;
    }
    LOG("sound: transfer to %08x\n", (unsigned)address);
}

/* ------------------------------------------------------------------ */
void iops_usage(IopsStats *s) {
    os_own(1);
    s->voices = 0;
    for (int i = 0; i < DRV_VOICES; i++) s->voices += spu_envx(D->spu, i) > 0;
    s->loaded = 0;
    for (const Block *b = s_spuBlock; b->size; b++)
        if (bank_at(b->at)) s->loaded += b->size;
    s->room = block_gap(s_spuBlock, SPU_END);
    os_own(0);
}

u32 iops_memory(const IopsSizes *z) {
    return ((z->samples - SPU_RAM_LOW + 63) & ~63u) + z->heap + z->buffer + z->battle + z->shouts + VOICE_RING + 2 * z->reverb;
}

static u8 *piece(u8 **at, u32 size) {
    u8 *p = *at;
    *at += size;
    return size ? p : NULL;
}

void iops_init(const IopsHost *host, Spu *spu, const IopsSizes *size, u8 *memory) { /* memory: all zeros, aligned to 64 */
    static const u8 silence[64] = {[0x10] = 0x0c, [0x11] = 3, [0x21] = 1, [0x31] = 7, /* D_018FD4 */
        0x77, 0x77, 0x77, 0x77, 0x77, 0x77, 0x77, 0x77, 0x77, 0x77, 0x77, 0x77, 0x77, 0x77};
    iop_host = host;
    s_size = *size;
    const u32 ram = (s_size.samples - SPU_RAM_LOW + 63) & ~63u;
    s_spuRam = piece(&memory, ram);
    s_heap = piece(&memory, s_size.heap);
    s_music = piece(&memory, s_size.buffer);
    s_wave = piece(&memory, s_size.battle);
    s_shout = piece(&memory, s_size.shouts);
    s_voice = piece(&memory, VOICE_RING);
    S->status = s_noStatus;
    S->straight = WAVE_AT;
    spu_init(spu, s_spuRam, ram, (s16 *)memory, (s32)(s_size.reverb / sizeof(s16)));
    spu_reverb_modes(host->tables->reverb);
    memcpy(s_spuRam + 0x5010 - SPU_RAM_LOW, silence, sizeof silence);
    iop_spu_sync(s_spuRam, 128);
    for (int i = 0; i < BANKS; i++) s_bank[i].id = -1;
    for (int i = 0; i < SEPS; i++) s_sep[i].id = -1;
    s_bgm[0].id = s_bgm[1].id = -1;
    /* func_0097A8: streams, two reverb areas */
    spu_take(0, 0x7100);
    spu_take(0x20000, 0x2000);
    spu_take(s_size.samples, SPU_END - s_size.samples); /* and what is not there */
    if (s_size.samples == SPU_RAM_HIGH) spu_take(0x20000 - 0xade0, 0xade0); /* spu2.c does not need it: a smaller memory has banks there */
    drv_init(D, spu, (u8 *)((uintptr_t)s_spuRam - SPU_RAM_LOW), host->tables->random);
}
