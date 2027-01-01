/* port: a second heap for the files of figures on a PSP-1000, in the fixed memory of effects, movies and menus (EE_ADDR(0x1B00000), 5 MB), of which a
 * place without them uses nothing. The game's heaps have numbers, and 1 is free outside its debug mode: a block knows its heap, so that freeing and
 * moving work as they are. Only files that the cache (chr/cache.c) knows lie here, they can be moved at the end of each picture. */
#include "common.h"
#include "ffx/chr_cmd.h"
#include "ffx/atel_chr_cmd.h"
#include "ffx/atel_actor_table.h"
#include "ffx/chr_gs_packet.h"
#include "ffx/chr_fx_slot.h"
#include "ffx/particle_work_ext.h"
#include "ffx/menu_work_addr.h"
#include "ffx/menu_screens.h"
#include "port_script.h"

void host_log(const char *format, ...);
extern int port_heap_watch;
void port_store_test(int start);
void host_fatal(const char *format, ...);
int host_small(void);
int movie_file_long(void); /* src/movie_file.c */
void *Sg_MemGet(s32 tail, s32 heap, s32 kind, s32 size, void *name);
void Sg_MemInit(int id, uptr start, uptr end);
void *user_mallocTail(s32 size, s32 heap, u8 *name, s32 line);
s32 Sg_MemGetMaxFree(s32 mode);
s32 port_close_gaps(void); /* port_heap.c */
s32 port_make_room(void);
s32 port_make_more_room(void);
s32 Cache_OverFlow(void);
void Cache_FreeEntry(void *entry);
void Ch_MemRelinkBack(R0Heap *heap);
void Ch_MoveChrBlk(ParamTbl *to, ParamTbl *from);
void Ch_MgrpMove(sptr to, sptr from);

#define STORE EE_ADDR(0x1B00000)
#define STORE_END EE_ADDR(0x1D00000)
#define MOVIES EE_ADDR(0x1BC8000) /* a movie needs the memory from here to 0x1E00000 on a PSP-1000 (movie/movie_str.c, src/movie_file.c), from 0x1B00000 on otherwise */
#define BATTLE EE_ADDR(0x1F60000) /* in a battle the store is at the end of the menus' packets: the battle's own take a small part (menu_work_addr.h) */
#define BATTLE_END EE_ADDR(0x2000000)
#define PARTICLES (496 << 10) /* of g_OpPartHeapBuf: the particles of the effects are at its end, and seldom need more than the rest */
#define KIND 7 /* user_malloc's 6 */

enum { CLOSED, OPEN, CLOSING };
static uptr s_begin, s_end; /* of the store that is open */
int port_battle_store;
static u8 s_gather; /* the store takes what has to leave the far one */
static u8 s_leaving; /* a battle begins, and the files are still in the places that it needs */
static u8 s_state, s_room, s_movies, s_battle; /* s_room: this place has no effects of its own; s_movies: but movies, the store is smaller */

static R0Blk *block(void *p) { return (R0Blk *)p - 1; }
static R0Blk *s_bridge; /* from the particles' memory to the other part, as in port_ranges.c */
static int inside(void *p) { return (uptr)p > s_begin && (uptr)p < s_end; }

/* A third heap, where the menus work (EE_ADDR(0x1E00000), 1 MB, and the end of their packets), while nobody needs it: when a menu opens, what is in it goes to the swap file,
 * and comes back when it closes. It gets the files that the other heaps have no good place for. */
#define FAR EE_ADDR(0x1E00000)
#define FAR_END EE_ADDR(0x1F00000)
#define FAR_MOVIES EE_ADDR(0x1FA0000) /* a movie's texts are behind it, and the movie itself in front of FAR */
#define KEPT (700 << 10) /* so much of the heap stays free, if it can, for what is not a file */
enum { AWAY = CLOSING + 1 };
int swap_on(void); /* src/swap.h */
int swap_put(int place, const void *memory, int size);
int swap_get(int place, void *memory, int size);
enum { SWAP_MENUS = 1, SWAP_PACKETS, SWAP_CODE = 4 };
void port_clip_tidy(void); /* chr/port_clip.c */
s32 Ch_ReadSync(s32 unused);

static u8 s_far, s_farMovies, s_there; /* s_there: this place's event file is known */
static R0Blk *s_farBridge;
static uptr far_end(void) { return s_farMovies ? FAR_MOVIES : BATTLE_END; }
static int far_has(void *p) { return s_far != CLOSED && (uptr)p > FAR && (uptr)p < far_end(); }
int port_store_has(void *payload) { return inside(payload) || far_has(payload); }
/* Blitzball, which has the longest script by far, and no battles: anything may lie there that finds no place in the heap */
int port_store_all(void) { return s_far == OPEN && port_script_bytes() > 2 << 20; }
/* While a menu is open, its program may be at the start of the store (src/parts.c): what was there is in the swap file, and nobody looks into the store */
enum { CODES = 2, CODE_MOST = 192 << 10 };
static int s_code[CODES], s_codes; /* bytes */
static u8 s_menuOpen;
int port_store_away(void *payload) { return (s_far == AWAY && far_has(payload)) || (s_codes > 0 && inside(payload)); }
int port_packets_short; /* the menus' packets have less memory, 384 KB */

/* What is still free here gets the map's vertices in the form that the GE reads faster (src/gfx_map_fast.h), and before that the moving textures of a large map
 * (yi/port_map_stream.c), which would come from the memory stick each time. Whoever asks for memory gets it back before that; a second later it is tried again. */
enum { FAST = 0x10000, FASTS = 48, CALM = 30, FAST_LEFT = 1 << 20 }; /* so much stays free in the game's own heap */
int vu1_fast(void *block, int bytes);
int vu1_fast_turn(void);
void vu1_fast_drop(void);
int port_map_frame_keep(void *memory);
int port_map_frame_has(const void *data);
void *port_map_frame_gone(void);
void mem_sources_gone(int (*gone)(const void *data)); /* src/gfx.h */
static void **s_fast; /* the last block: its first word is the one before it */
static s32 s_fastCount, s_fastFull, s_frames, s_framesFull, s_calm;

static s32 fast_drop(void)
{
    void *p;

    s_calm = 0;
    if (s_fastCount == 0 && s_frames == 0) {
        return 0;
    }
    if (port_heap_watch) {
        host_log("store: %d KB of the map's vertices go, and %d moving textures\n", (int)s_fastCount * (FAST >> 10), (int)s_frames);
    }
    vu1_fast_drop();
    if (s_frames > 0) {
        mem_sources_gone(port_map_frame_has);
    }
    while ((p = port_map_frame_gone()) != 0) {
        Sg_MemFree(p, -1);
    }
    while ((p = s_fast) != 0) {
        s_fast = *s_fast;
        Sg_MemFree(p, -1);
    }
    s_fastCount = s_frames = 0;
    return 1;
}

/* port_make_more_room: 1 = there is more now */
s32 port_store_fast_drop(void) { return fast_drop(); }

static int empty(void)
{
    int i;

    for (i = 0; i < 100; i++) {
        if (g_CacheHandleList[i]->payload != 0 && inside(g_CacheHandleList[i]->payload)) {
            return 0;
        }
    }
    return 1;
}

static void *get(int heap, int size)
{
    if (heap == 1 && s_codes > 0) {
        return 0;
    }
    Sg_MemSetErrorIgnore(1);
    return Sg_MemGet(1, heap, KIND, size, 0);
}

/* The last way out: there would be enough memory, but in pieces. All files that can move go to the swap file, and come back in an order in which they fit, with the
 * new one. It takes about a second on a memory stick. 0 = there is no such order (then the files are gone, and so is the program), or no swap file. */
enum { FILES = 64, TRIES = 600, SWAP_MAP = 3, SWAP_MAP_BYTES = 6 << 20 }; /* src/swap.h */
int swap_piece(int place, int at, void *memory, int size, int write);
int port_map_swapped(void); /* yi/port_map_stream.c */
void gfx_forget(void);
u32 host_time_us(void);
static int size_of(const void *payload);

static int any_source(const void *data) { return 1; }

static void *pack(int size)
{
    static struct { CacheEntry *file; void *from, *to; int size, at; u32 info; } f[FILES + 1]; /* the last one is the new one */
    const u32 start = host_time_us();
    u8 order[FILES + 1];
    u32 random = 1;
    int i, k, n = 0, at = (port_map_swapped() + 63) & ~63, tries;

    if (!swap_on() || s_codes > 0 || s_far == AWAY || s_far == CLOSING || s_state == CLOSING) {
        return 0;
    }
    gfx_forget();
    mem_sources_gone(any_source);
    for (i = 0; i < 100 && n < FILES; i++) {
        CacheEntry *const h = g_CacheHandleList[i];

        if (h->payload == 0 || h->notYet || h->locked || at + size_of(h->payload) > SWAP_MAP_BYTES) {
            continue;
        }
        f[n].file = h, f[n].from = h->payload, f[n].size = size_of(h->payload), f[n].at = at, f[n].info = block(h->payload)->info;
        if (swap_piece(SWAP_MAP, at, h->payload, f[n].size, 1) < 0) {
            return 0;
        }
        at += (f[n++].size + 63) & ~63;
    }
    for (i = 0; i < n; i++) {
        Sg_MemFree(f[i].from, -1);
    }
    f[n].size = size, f[n].from = 0;
    for (i = 0; i <= n; i++) { /* the largest first */
        for (k = i; k > 0 && f[order[k - 1]].size < f[i].size; k--) {
            order[k] = order[k - 1];
        }
        order[k] = i;
    }
    for (tries = 0; tries < TRIES; tries++) {
        const int far_first = tries & 1;

        for (i = 0; i <= n; i++) {
            const int now = f[order[i]].size;
            void *p = s_state == OPEN ? get(1, now) : 0;

            p = p || !far_first || s_far != OPEN ? p : get(2, now);
            p = p ? p : get(0, now);
            p = p || far_first || s_far != OPEN ? p : get(2, now);
            f[order[i]].to = p;
            for (k = 0; k < n && (p != f[k].from || k == order[i]); k++) { /* the game finds them by their old places: nobody may get another one's */
            }
            if (p == 0 || k < n) {
                i += p != 0;
                break;
            }
        }
        if (i > n && k == n) {
            break;
        }
        while (--i >= 0) {
            Sg_MemFree(f[order[i]].to, -1);
        }
        for (i = tries & 1 ? 2 : 0; i > 0; i--) { /* two of them change their turns */
            int a, b;

            random = random * 1103515245 + 12345, a = (random >> 16) % (n + 1);
            random = random * 1103515245 + 12345, b = (random >> 16) % (n + 1);
            k = order[a], order[a] = order[b], order[b] = k;
        }
    }
    host_log("store: %d files, %d KB, have new places after %d tries, %d ms\n", n, (at - port_map_swapped()) >> 10, tries + 1, (int)(host_time_us() - start) / 1000);
    if (tries == TRIES) {
        host_fatal("This place needs more memory than is left: %d KB more.", (size + 1023) >> 10);
    }
    for (i = 0; i < n; i++) {
        if (swap_piece(SWAP_MAP, f[i].at, f[i].to, f[i].size, 0) < 0) {
            host_fatal("The swap file on the memory stick cannot be read.");
        }
        block(f[i].to)->info = f[i].info;
        f[i].file->payload = f[i].to;
    }
    for (i = 0; i < n; i++) {
        if (f[i].file->kind == 1) {
            Ch_MoveChrBlk(f[i].to, f[i].from);
        } else if (f[i].file->kind == 2) {
            Ch_MgrpMove((sptr)f[i].to, (sptr)f[i].from);
        }
    }
    return f[n].to;
}

/* for a file of a figure: here, or at the end of the heap; what nobody uses leaves both */
void *port_store_tail(int size, int heap, const char *name, int line)
{
    void *p = 0;

    fast_drop();
    while (host_small() && !p) {
        if (s_state == OPEN) {
            p = get(1, size);
        }
        if (!p && s_far == OPEN && Sg_MemGetMaxFree(0) < size + KEPT) {
            p = get(2, size);
        }
        p = p ? p : get(0, size);
        if (!p && port_make_more_room() == 0) {
            break;
        }
    }
    p = p || !host_small() ? p : pack(size);
    return p ? p : user_mallocTail(size, heap, (u8 *)name, line);
}

/* at the end of the heap, without moving anything; 0 = no place */
void *port_store_block(int size)
{
    void *p = s_gather ? get(1, size) : 0;

    p = p ? p : get(0, size);

    p = p || s_far != OPEN ? p : get(2, size);
    if (!p && fast_drop()) {
        p = get(0, size);
        p = p || s_far != OPEN ? p : get(2, size);
    }
    return p;
}

/* in a battle, and in a place with effects (there is no store then, which has its menus here), the start of the particles' memory is the first part of the game's heap (port_ranges.c), if nothing is there: the battle's tables go to it, and
 * do not lie between the large free parts when the map and the figures come */
static void lend_particles(void)
{
    HHead *h = &g_OpPartHeapMgr.main;
    HBlk *old = h->first, *b = (HBlk *)(g_OpPartHeapBuf + PARTICLES);
    R0Heap *heap = &g_SgMemHeaps[0];
    R0Blk *first = (R0Blk *)g_OpPartHeapBuf, *next = first + 2, *to = (R0Blk *)heap->first;

    if (s_bridge || (u8 *)old != g_OpPartHeapBuf || old->used || (u8 *)old->next < (u8 *)(b + 2) || (uptr)to < (uptr)b) {
        return;
    }
    *b = *old;
    b->next->prev = b;
    h->first = b;
    if (h->cur == old) {
        h->cur = b;
    }
    s_bridge = (R0Blk *)b - 1;
    memset(first, 0, 3 * sizeof *first);
    memset(s_bridge, 0, sizeof *s_bridge);
    first->flags = KIND; /* the search from the end needs a used block at the start */
    first->end = next;
    next->next = first;
    next->end = s_bridge;
    s_bridge->flags = KIND;
    s_bridge->next = next;
    s_bridge->end = to;
    to->next = s_bridge;
    heap->first = heap->free_min = (MemBlk *)first;
}

/* after that, as soon as nobody has anything there */
static void return_particles(void)
{
    HHead *h = &g_OpPartHeapMgr.main;
    HBlk *b = (HBlk *)g_OpPartHeapBuf, *next = h->first;
    R0Heap *heap = &g_SgMemHeaps[0];
    R0Blk *first = (R0Blk *)g_OpPartHeapBuf, *to;

    if (!s_bridge) {
        return;
    }
    Ch_MemRelinkBack(heap);
    if ((first->end->flags & 15) != 0 || first->end->end != s_bridge) {
        return;
    }
    to = s_bridge->end;
    to->next = 0;
    heap->first = (MemBlk *)to;
    if ((uptr)heap->free_min < (uptr)to) {
        heap->free_min = heap->first;
    }
    s_bridge = 0;
    memset(b, 0, sizeof *b);
    b->next = next;
    next->prev = b;
    if (!next->used) {
        b->next = next->next;
        b->next->prev = b;
        h->cur = h->cur == next ? b : h->cur;
    }
    h->first = b;
}

/* op_effect_init: the heap of the particles anew, without what is lent */
void port_particles_init(void *buffer, int size)
{
    const int lent = s_bridge ? PARTICLES : 0;

    pppInitEnv(&g_OpPartHeapMgr, 0, (u8 *)buffer + lent, size - lent);
}

/* before a place's event file is read: what the last place has borrowed goes back, or the file would lie there and keep it */
void port_store_next(void)
{
    fast_drop();
    if (!s_battle) {
        return_particles();
        if (s_bridge) {
            host_log("store: the particles' memory is still in use\n");
        }
    }
}

int port_in_battle(void) { return s_battle; } /* on a PSP-1000 */
/* for the packets of a place's effects: 269 KB were the most. Where the map has left little for the figures, they get half: 96 KB, and 64 that stay free */
int port_particle_packets(void)
{
    const int most = (fast_drop(), Sg_MemGetMaxFree(0)), bytes = most < (2050 << 10) ? 0x28000 : 0x50000;

    host_log("particles: %d KB for their packets, %d KB were free\n", bytes >> 10, most >> 10);
    return bytes;
}
int port_store_bridge(const void *b) { return b && b == s_bridge; }

/* the particles' memory is full (eiProg/pppMain.c): from the heap, if it has some */
int port_particles_most, port_particles_heap; /* for the debug line "heap" */

/* A map's particles have 256 KB, and many maps ask for more behind them, up to 752: on a PSP-1000 it comes when the first part is full, or as much of it as there is. */
extern HBlk *g_pppFpHeapBlock;
extern HeapMgr g_pppFpHeapMgr;
static int s_laterBytes;

int port_particles_later(int size) /* pppSetFpPdt */
{
    s_laterBytes = host_small() ? size : 0;
    return s_laterBytes != 0;
}

static void more_particles(int size)
{
    int bytes = s_laterBytes;

    s_laterBytes = 0;
    for (; bytes > size + 1024 && g_pppFpHeapBlock == 0; bytes /= 2) {
        Sg_MemSetErrorIgnore(1);
        g_pppFpHeapBlock = Sg_MemGet(1, 0, 9, bytes, "FP Heap"); /* user_malloc's 8 */
        if (g_pppFpHeapBlock != 0) {
            pppCreateHeap(&g_pppFpHeapMgr.sub, g_pppFpHeapBlock, bytes);
        }
    }
    host_log("particles: %d KB more\n", g_pppFpHeapBlock != 0 ? bytes * 2 >> 10 : 0);
}

void *port_particles_alloc(HHead *h, void *p, int size)
{
    if (h != &g_OpPartHeapMgr.main) {
        if (p == 0 && s_laterBytes != 0 && h == &g_pppFpHeapMgr.main) {
            more_particles(size);
        }
        return p;
    }
    if (p) {
        const int n = (u8 *)h->last - (u8 *)p;

        port_particles_most = n > port_particles_most ? n : port_particles_most;
    } else if (s_bridge && (p = get(0, size)) != 0) {
        port_particles_heap++;
    }
    return p;
}

int port_particles_free(HHead *h, void *p)
{
    if (h != &g_OpPartHeapMgr.main || ((u8 *)p > g_OpPartHeapBuf && (u8 *)p < (u8 *)h->last)) {
        return 0;
    }
    Sg_MemFree(p, -1);
    return 1;
}

static void open_it(void)
{
    if (s_state == CLOSED) {
        port_battle_store = port_packets_short = s_battle;
        s_begin = s_battle ? BATTLE : STORE;
        s_end = s_battle ? BATTLE_END : s_movies ? MOVIES : STORE_END;
        Sg_MemInit(1, s_begin, s_end);
        Sg_MemGet(0, 1, KIND, 16, 0); /* the search from the end needs a used block at the start */
    }
    s_state = OPEN;
}

static int size_of(const void *payload) { return (u8 *)block((void *)payload)->end - (u8 *)payload; }

static void move_to(CacheEntry *h, void *to)
{
    void *const from = h->payload;

    memcpy(to, from, size_of(from));
    block(to)->info = block(from)->info;
    h->payload = to;
    if (h->kind == 1) {
        Ch_MoveChrBlk(to, from);
    } else if (h->kind == 2) {
        Ch_MgrpMove((sptr)to, (sptr)from);
    }
    Sg_MemFree(from, -1);
}

/* The heap is full: one of its files goes to a free place behind it, so that the free parts come together. The game closes only the gaps right behind a file
 * (Ch_MemMove). 0 = there is none */
int port_store_up(void)
{
    const int largest = Sg_MemGetMaxFree(0);
    int i;

    for (i = 0; i < 100; i++) {
        CacheEntry *const h = g_CacheHandleList[i];
        R0Blk *b;
        void *to;

        if (h->payload == 0 || h->notYet || h->locked || port_store_has(h->payload)) {
            continue;
        }
        to = get(0, size_of(h->payload)); /* the last place where it fits */
        if (to && (uptr)to > (uptr)h->payload) {
            move_to(h, to);
            return 1;
        }
        if (to) {
            Sg_MemFree(to, -1);
        }
        for (b = block(h->payload)->next; b && (b->flags & 15) == 0; b = b->next) {} /* next is the one before it */
        if (b) {
            const uptr start = (uptr)b->end;

            for (b = block(h->payload)->end; (b->flags & 15) == 0; b = b->end) {}
            if ((int)((uptr)b - start) - size_of(h->payload) - 2 * (int)sizeof *b > largest) { /* to the first place where it fits: then the parts on both sides are one, larger than any now */
                Sg_MemSetErrorIgnore(1);
                to = Sg_MemGet(0, 0, KIND, size_of(h->payload), 0);
                if (to) {
                    move_to(h, to);
                    return 1;
                }
            }
        }
    }
    return 0;
}

/* The heap is full: its largest file that has a place in the other two goes there. 0 = there is none */
int port_store_move(void)
{
    CacheEntry *best = 0;
    void *to = 0;
    int i;

    if (s_state != OPEN && s_far != OPEN) {
        return 0;
    }
    fast_drop();
    for (i = 0; i < 100; i++) {
        CacheEntry *const h = g_CacheHandleList[i];
        void *p;

        if (h->payload == 0 || h->notYet || h->locked || port_store_has(h->payload) || (best && size_of(h->payload) <= size_of(best->payload))) {
            continue;
        }
        p = s_state == OPEN ? get(1, size_of(h->payload)) : 0;
        p = p || s_far != OPEN ? p : get(2, size_of(h->payload));
        if (p) {
            if (to) {
                Sg_MemFree(to, -1);
            }
            best = h;
            to = p;
        }
    }
    if (best) {
        move_to(best, to);
    }
    return best != 0;
}

/* the files that are used go to the heap, the others away; returns how many are still being read or made */
static int clear_out(int (*in)(void *))
{
    int i, left = 0;

    for (i = 0; i < 100; i++) {
        CacheEntry *h = g_CacheHandleList[i];

        if (h->payload != 0 && in(h->payload) && !h->inUse && !h->notYet && !h->locked) {
            Cache_FreeEntry(h);
            i = -1; /* freeing may turn the list */
        }
    }
    for (i = 0; i < 100; i++) {
        CacheEntry *h = g_CacheHandleList[i];
        void *from = h->payload, *to;
        int size;

        if (from == 0 || !in(from)) {
            continue;
        }
        if (h->notYet || h->locked) {
            left++;
            continue;
        }
        size = size_of(from);
        do {
            to = port_store_block(size);
        } while (to == 0 && !(port_close_gaps() == 0 && Cache_OverFlow() != 0));
        if (to == 0) {
            left++;
            continue;
        }
        move_to(h, to);
    }
    return left;
}

static int far_close(void)
{
    R0Blk *b;
    int left;

    if (s_far == CLOSED) {
        return 1;
    }
    fast_drop();
    s_far = CLOSING;
    port_clip_tidy();
    left = clear_out(far_has);
    for (b = (R0Blk *)g_SgMemHeaps[2].first; b && (b->flags & 15) != 15; b = b->end) {
        left += (b->flags & 15) != 0 && b != (R0Blk *)g_SgMemHeaps[2].first && b != s_farBridge;
    }
    if (left == 0) {
        s_far = CLOSED;
        port_packets_short = port_battle_store;
        g_SgMemHeaps[2].flag01 = 0;
        g_SgMemHeaps[2].first = g_SgMemHeaps[2].last = 0;
    }
    return left == 0;
}

static void far_open(void)
{
    R0Blk *first, *next = (R0Blk *)BATTLE, *last;

    if (s_far != CLOSED || !swap_on() || !s_there || s_battle || port_battle_store) {
        return;
    }
    s_farMovies = s_movies;
    Sg_MemInit(2, FAR, far_end());
    Sg_MemGet(0, 2, KIND, 16, 0);
    last = (R0Blk *)g_SgMemHeaps[2].last;
    first = ((R0Blk *)g_SgMemHeaps[2].first)->end; /* all that is free */
    s_farBridge = (R0Blk *)FAR_END - 1; /* between the two parts are the packets */
    memset(s_farBridge, 0, sizeof *s_farBridge);
    memset(next, 0, sizeof *next);
    s_farBridge->flags = next->flags = first->flags; /* with the heap's number */
    s_farBridge->flags |= KIND;
    first->end = s_farBridge;
    s_farBridge->next = first;
    s_farBridge->end = next;
    next->next = s_farBridge;
    next->end = last;
    last->next = next;
    port_packets_short = 1;
    s_far = OPEN;
    host_log("store: %d KB more, with the swap file\n", (int)(far_end() - BATTLE + FAR_END - FAR) >> 10);
}

/* One part: from its first block in use on. Its start has the free block in front of that, which is kept here. */
static struct { uptr from; int size; u8 start[64]; } s_part[2];
static void *s_later[64]; /* freed in the meantime */
static int s_laters;

static int part_out(int i, uptr begin, uptr end, int place)
{
    R0Blk *b;

    for (b = (R0Blk *)g_SgMemHeaps[2].first; b && ((uptr)b < begin || (b->flags & 15) == 0 || b == (R0Blk *)g_SgMemHeaps[2].first); b = b->end) {
    }
    s_part[i].from = (uptr)b < end ? (uptr)b & ~511 : end - 512;
    s_part[i].size = end - s_part[i].from;
    memcpy(s_part[i].start, (void *)begin, sizeof s_part[i].start);
    return swap_put(place, (void *)s_part[i].from, s_part[i].size);
}

static void all_read(void)
{
    int i;

    for (i = 0; i < 100; i++) {
        if (g_CacheHandleList[i]->payload != 0 && g_CacheHandleList[i]->notYet) {
            Ch_ReadSync(0);
            break;
        }
    }
}

/* a menu opens: nothing in there is drawn while it is */
static void far_out(void)
{
    int wrong;

    fast_drop();
    if (s_far == CLOSED) {
        return;
    }
    all_read();
    Ch_MemRelinkBack(&g_SgMemHeaps[2]);
    wrong = part_out(1, BATTLE, far_end(), SWAP_PACKETS) != 0 || part_out(0, FAR, FAR_END, SWAP_MENUS) != 0;
    if (wrong) { /* the stick is full or not there: all of it has to go to the heap */
        if (!far_close()) {
            host_fatal("This place needs more memory than is left: the swap file cannot be written. Is the memory stick full?");
        }
        return;
    }
    s_far = AWAY;
    port_packets_short = 0;
    g_SgMemHeaps[2].flag01 = 0;
}

static void part_in(int i, uptr begin, int place)
{
    if (swap_get(place, (void *)s_part[i].from, s_part[i].size) != 0) {
        host_fatal("The swap file on the memory stick cannot be read.");
    }
    memcpy((void *)begin, s_part[i].start, sizeof s_part[i].start);
}

static void far_in(void)
{
    if (s_far != AWAY) {
        return;
    }
    part_in(1, BATTLE, SWAP_PACKETS);
    part_in(0, FAR, SWAP_MENUS);
    g_SgMemHeaps[2].flag01 = 1;
    port_packets_short = 1;
    s_far = OPEN;
}

/* parts.c: a place for a program of the open menu, 0 = there is none */
void *port_code_place(int bytes)
{
    const uptr at = (s_state == CLOSED ? TK_FRAME_BACKUP_ADDR : STORE) + s_codes * CODE_MOST;

    if (!s_menuOpen || s_codes == CODES || bytes > CODE_MOST) {
        return 0;
    }
    if (s_state == CLOSED) { /* the PS2's menus keep the picture there; the port has it elsewhere (src/gfx_ge.c) */
        s_code[s_codes++] = 0;
        return (void *)at;
    }
    if (s_state != OPEN || s_begin != STORE || !swap_on()) {
        return 0;
    }
    fast_drop();
    all_read();
    bytes = (bytes + 511) & ~511;
    if (swap_put(SWAP_CODE + s_codes, (void *)at, bytes) != 0) {
        return 0;
    }
    s_code[s_codes++] = bytes;
    g_SgMemHeaps[1].flag01 = 0;
    return (void *)at;
}

void lazy_menu_closed(void); /* src/parts.c */

static void code_out(void)
{
    if (s_codes == 0) {
        return;
    }
    lazy_menu_closed();
    while (s_codes > 0) {
        s_codes--;
        if (s_code[s_codes] != 0 && swap_get(SWAP_CODE + s_codes, (void *)(STORE + s_codes * CODE_MOST), s_code[s_codes]) != 0) {
            host_fatal("The swap file on the memory stick cannot be read.");
        }
    }
    g_SgMemHeaps[1].flag01 = s_state != CLOSED;
}

/* Sg_MemFree: 1 = the block is in the swap file, and is freed when it comes back */
int port_store_later(void *payload)
{
    if (!port_store_away(payload)) {
        return 0;
    }
    if (s_laters == (int)(sizeof s_later / sizeof *s_later)) {
        host_fatal("port_store.c: too many blocks are freed while a menu is open.");
    }
    s_later[s_laters++] = payload;
    return 1;
}

int port_store_close(void)
{
    int left;

    if (s_state == CLOSED) {
        return 1;
    }
    fast_drop();
    s_state = CLOSING;
    left = clear_out(inside);
    if (left == 0) {
        s_state = CLOSED;
        s_begin = s_end = 0;
        port_battle_store = 0;
        port_packets_short = s_far == OPEN || s_far == CLOSING;
        g_SgMemHeaps[1].flag01 = 0; /* or the game goes on checking its blocks */
        g_SgMemHeaps[1].first = g_SgMemHeaps[1].last = 0;
    }
    return left == 0;
}

/* who needs that memory now; a place or a battle with effects has closed it long before */
void port_store_left(void);

static void empty_it(const char *what)
{
    if (!port_store_close()) {
        host_fatal("This place needs more memory than is left, for %s.", what);
    }
}

void port_store_need(const char *what)
{
    port_store_left();
    if (!port_battle_store) { /* an effect does not reach that one */
        empty_it(what);
    }
    if (s_battle && !far_close()) { /* a battle's effects may be larger than a place's */
        host_fatal("This place needs more memory than is left, for %s.", what);
    }
}

/* where a movie begins */
uptr port_movie_memory(void)
{
    if (!host_small()) {
        return STORE;
    }
    if (s_far != CLOSED && !s_farMovies && !far_close()) { /* a movie that the scripts did not show: its texts come there */
        host_fatal("This place needs more memory than is left, for a movie.");
    }
    s_movies = 1;
    if (s_state != CLOSED && (s_end > MOVIES || movie_file_long())) {
        empty_it("a movie");
    }
    if (movie_file_long()) {
        return STORE;
    }
    return MOVIES;
}

/* in the other two heaps, or in the game's own while that has enough */
static void *spare(s32 size)
{
    void *p = s_state == OPEN ? get(1, size) : 0;

    p = p || s_far != OPEN ? p : get(2, size);
    return p || Sg_MemGetMaxFree(0) < FAST_LEFT + size ? p : get(0, size);
}

static void fast_more(void)
{
    void *p;
    s32 i, size;

    if (s_calm < CALM) {
        s_fastFull = s_framesFull = 0;
        s_calm++;
        return;
    }
    if (s_state == CLOSING || s_far == CLOSING || s_far == AWAY || port_store_all()) {
        return;
    }
    while (!s_framesFull && (size = port_map_frame_keep(0)) != 0) {
        p = spare(size);
        if (p != 0) {
            port_map_frame_keep(p);
            s_frames++;
        }
        s_framesFull = p == 0;
        if (port_heap_watch && (p == 0 || port_map_frame_keep(0) == 0)) {
            host_log("store: %d moving textures%s\n", (int)s_frames, p == 0 ? ", the others stay in the file" : ", all");
        }
    }
    i = vu1_fast(0, 0);
    if (i == 2) {
        fast_drop();
    }
    if (i == 1 && s_fastFull) {
        vu1_fast_turn();
    }
    if (i != 1 || s_fastFull) {
        return;
    }
    for (i = 0; i < 100; i++) { /* a file that is on its way may need more */
        if (g_CacheHandleList[i]->payload != 0 && g_CacheHandleList[i]->notYet) {
            return;
        }
    }
    p = s_fastCount < FASTS ? spare(FAST) : 0;
    if (p == 0) {
        s_fastFull = 1;
        if (port_heap_watch) {
            host_log("store: %d KB for the map's vertices, more is not free\n", (int)s_fastCount * (FAST >> 10));
        }
        return;
    }
    *(void ***)p = s_fast;
    s_fast = p;
    s_fastCount++;
    vu1_fast((u8 *)p + 16, FAST - 16);
}

/* at the end of each picture: nothing reads a file then */
void port_store_step(void)
{
    port_store_left();
    if (s_state == CLOSING && port_store_close() && !s_battle && s_room) {
        open_it();
    }
    if (s_far == CLOSING) {
        far_close();
    }
    if (s_state == CLOSED && s_battle && s_far == CLOSED) {
        open_it();
    }
    far_open();
    if (s_battle || (host_small() && !s_room)) {
        lend_particles();
    } else {
        return_particles();
    }
    if (host_small()) {
        fast_more();
    }
}

static void leave(void)
{
    fast_drop();
    if (s_state == OPEN) {
        s_state = CLOSING;
    }
}

/* A battle begins. First its own tables come: the largest, 324 KB for the effects, has to be there while the place is still seen (the picture that breaks),
 * and fits only where the particles were. Then the files go from the other places to what is left (port_store_left): the breaking picture draws from 0x1D00000 on,
 * far into the menus' memory. The store below that stays for some pictures, until the place's map has gone, and is as large as it can be: no movie comes now. */
static void grow(void)
{
    R0Blk *const last = (R0Blk *)g_SgMemHeaps[1].last, *const end = (R0Blk *)STORE_END - 1;

    if (s_state != OPEN || s_begin != STORE || s_end >= STORE_END) {
        return;
    }
    *end = *last;
    end->next = last;
    last->flags &= ~15;
    last->end = end;
    g_SgMemHeaps[1].last = (MemBlk *)end;
    s_end = STORE_END;
}

void port_store_leave(void)
{
    s_battle = host_small();
    if (s_battle) {
        lend_particles();
        s_leaving = 1;
    } else if (!port_battle_store) {
        leave();
    }
}

void port_store_left(void)
{
    if (!s_leaving) {
        return;
    }
    s_leaving = 0;
    grow();
    s_gather = s_state == OPEN && s_begin == STORE;
    if (!far_close()) {
        host_log("store: a battle begins, and figures are still in the menus' memory\n");
    }
    s_gather = 0;
    if (!port_battle_store) {
        leave();
    }
}

/* it has ended */
void port_store_back(void)
{
    s_battle = 0;
    if (port_battle_store) {
        leave();
    } else if (host_small() && s_room) {
        open_it();
    }
}

static void scan(const u8 *event, int size)
{
    int i;

    for (i = 0; i + 2 < size; i++) {
        if (event[i] == 0xD8 || event[i] == 0xB5) {
            if (event[i + 1] == 0xDB && event[i + 2] == 0) {
                s_room = 0;
            }
            s_movies |= (event[i + 1] == 0x4A && event[i + 2] == 1) || (event[i + 1] == 0 && event[i + 2] == 0xB0);
        }
    }
}

/* A new place, with its event file: closed if its scripts start an effect (call 00DB), smaller with a movie (B000), or a battle that ends
 * with one (014A). */
void port_store_room(const u8 *event, int size)
{
    const int before = s_movies;
    int i;

    if (!host_small()) {
        return;
    }
    s_room = 1, s_movies = 0;
    if (port_script_bytes() == 0) {
        const AtelEventHeader *const head = (const AtelEventHeader *)event;
        const ScrBlobQ *const script = (const ScrBlobQ *)(event + head->scriptOffset);
        const int from = head->scriptOffset + script->codeOffset;

        scan(event + from, script->codeBytes < (u32)(size - from) ? (int)script->codeBytes : size - from);
    }
    for (i = 0; (event = port_script_part(i, &size)) != 0; i++) {
        scan(event, size);
    }
    host_log("store: %s\n", !s_room ? "closed, effects" : s_movies ? "smaller, movies" : "open");
    if (s_battle && MsBattleGetStatus() != 0) { /* the store stays where the battle has it */
        return;
    }
    s_battle = 0;
    s_there = 1;
    if (s_far != CLOSED && s_farMovies != s_movies) {
        far_close();
    }
    far_open();
    if (port_battle_store) {
        leave();
    } else if (s_room && (s_movies == before || port_store_close())) { /* for another size it has to be empty */
        open_it();
    } else {
        leave();
    }
    if (port_heap_watch) {
        port_store_step();
        port_store_test(1);
    }
}

/* its bytes in use; the free blocks get together */
/* for the debug line "heap": which 32 KB of the fixed memory, without the menus' end, a closed place has changed */
#define TEST_WORDS 8192
static int s_testing;

void port_store_test(int start)
{
    u32 *p = (u32 *)STORE;
    char line[130];
    int i, k;
    const int parts = s_far == CLOSED ? 128 : 96; /* up to FAR */

    if (start) {
        s_testing = s_state == CLOSED;
        for (i = 0; s_testing && i < parts * TEST_WORDS; i++) {
            p[i] = 0x5EED1E55;
        }
    } else if (s_testing) {
        for (i = 0; i < parts; i++) {
            for (k = 0; k < TEST_WORDS && p[i * TEST_WORDS + k] == 0x5EED1E55; k++) {
            }
            line[i] = k < TEST_WORDS ? '#' : '.';
        }
        line[i] = 0;
        host_log("store: 1B00000 %s\n", line);
    }
}

int port_store_used(void)
{
    R0Blk *b;
    int n = 0;

    if (s_state != CLOSED) {
        Ch_MemRelinkBack(&g_SgMemHeaps[1]);
    }
    for (b = s_state == CLOSED ? 0 : (R0Blk *)g_SgMemHeaps[1].first; b && (b->flags & 15) != 15; b = b->end) {
        n += b->flags & 15 ? (u8 *)b->end - (u8 *)b : 0;
    }
    if (s_far == OPEN || s_far == CLOSING) {
        Ch_MemRelinkBack(&g_SgMemHeaps[2]);
        for (b = (R0Blk *)g_SgMemHeaps[2].first; b && (b->flags & 15) != 15; b = b->end) {
            n += (b->flags & 15) != 0 && b != s_farBridge ? (u8 *)b->end - (u8 *)b : 0;
        }
    }
    return n;
}

/* ---------------------------------------------------------------- the menus and the pause while there are files

 * The menus keep 13 blocks of 64 KB of the GS's memory and the pictures of the faces where the files are. They fit in what the menus leave above, and in
 * the memory of the effects' particles, which a place without effects does not use. */
#define HEAP_BYTES (512 << 10) /* of g_OpPartHeapBuf */
int port_menu_narrow;
uptr port_menu_faces;
static u8 *s_last = 0; /* the last two blocks, and then the faces */

/* 0..12: the menus'; the pause has seven, from 3 on */
u8 *port_menu_block(int i)
{
    if (s_state == CLOSED) {
        return (u8 *)EE_ADDR(0x1B00000) + (i << 16);
    }
    return i < 3 ? (u8 *)EE_ADDR(0x1D00000) + (i << 16) : i < 11 ? (u8 *)EE_ADDR(0x1D80000) + ((i - 3) << 16) : s_last + ((i - 11) << 16);
}

void port_menu_open(void)
{
    int i;

    if (port_battle_store) {
        empty_it("a menu");
    }
    far_out();
    s_menuOpen = 1;
    port_menu_narrow = s_state != CLOSED;
    port_menu_faces = EE_ADDR(0x1C80000);
    if (!port_menu_narrow) {
        memset((void *)TK_VRAM_BACKUP_ADDR, 0, TK_WORK_SIZE);
        return;
    }
    s_last = s_bridge ? user_malloc(0x68000, 0, "menu", 1) : g_OpPartHeapBuf;
    for (i = 0; i < OP_PARTICLE_SLOTS; i++) {
        if (g_OpPartSlotKeys[i] != 0 && s_last == g_OpPartHeapBuf) {
            s_last = user_malloc(0x68000, 0, "menu", 1);
        }
    }
    port_menu_faces = (uptr)s_last + 0x20000;
    memset((void *)STORE_END, 0, EE_ADDR(0x2000000) - STORE_END);
}

/* Help, while a menu is open: its picture (0), its table of texts (1). 0: no place of their own */
sptr port_help_memory(int part)
{
    if (!host_small()) {
        return 0;
    }
    port_packets_short = 1; /* until the menu closes */
    return BATTLE + (part ? 0x42000 : 0);
}

void port_clip_again(void); /* chr/port_clip.c */

extern int g_TkMenuMainMode;
s8 AtelCheckMenuOtakaraFlag(void);
int AtelCheckCallbackQue(int queue);
s32 AtelExecCallbackQue(s32 queue);
void FileReadMain(void);
void pace_load(void);

/* The place's map and figures after a battle: the game reads them while the result is shown, and the memory for them is in the swap file and under
 * the menu until that closes.
 * So they wait for it. The menu, which otherwise closes when the place is ready, goes first then, and the rest is done behind the last, black picture. */
int port_figures_waiting;

int port_figures_wait(void)
{
    port_figures_waiting = s_far == AWAY && (g_TkMenuMainMode & TK_MENU_MODE_MASK) == TK_MENU_MODE_BTL_END;
    return port_figures_waiting;
}

static void read_figures(void)
{
    if (!port_figures_waiting) {
        return;
    }
    port_figures_waiting = 0;
    while (AtelCheckMenuOtakaraFlag() && AtelCheckCallbackQue(0)) {
        pace_load();
        FileReadMain();
        AtelExecCallbackQue(0);
    }
}

void port_menu_close(void)
{
    port_packets_short = port_battle_store;
    s_menuOpen = 0;
    code_out();
    far_in();
    while (s_laters > 0) {
        Sg_MemFree(s_later[--s_laters], -1);
    }
    port_packets_short |= s_far == OPEN || s_far == CLOSING;
    port_clip_again();
    if (port_menu_narrow && s_last != g_OpPartHeapBuf) {
        user_free(s_last, -1);
    } else if (port_menu_narrow) {
        pppInitEnv(&g_OpPartHeapMgr, 0, g_OpPartHeapBuf, HEAP_BYTES);
    }
    port_menu_narrow = 0;
    read_figures();
}
