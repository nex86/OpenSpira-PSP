/* port: what the game's heap (main/mem.c) needs, for the debug line "heap". Files of figures that nobody uses stay in it as a cache
 * (chr/cache.c) until the space is needed: they are counted apart. */
#include "common.h"
#include "ffx/chr_cmd.h"
#include "ffx/atel_chr_cmd.h"
#include "ffx/atel_actor_table.h"
#include "ffx/chr_gs_packet.h"
#include "ffx/chr_fx_slot.h"

void host_log(const char *format, ...);
void host_fatal(const char *format, ...);
void port_figures_report(void);
int host_small(void);
void *calloc(unsigned long count, unsigned long size);

int port_heap_watch;
int port_heap_loading; /* a map comes, which has nearly all free memory for that time: this does not count */
int port_particles_left; /* so many times an effect of a place was left out of a picture, its packets had no space (pppField.c) */
int port_store_used(void);
extern int port_particles_most, port_particles_heap; /* port_store.c */
int port_heap_bridge(const void *block); /* port_ranges.c */
void port_store_test(int start);
void port_clip_report(void); /* chr/port_clip.c */
static int s_store, s_kinds[16], s_most, s_cached, s_lowest = 0x7FFFFFFF;

static int block_size(void *p) { return (int)((u8 *)((R0Blk *)p - 1)->end - (u8 *)p) + 16; }

/* who asked for the last blocks of 1 KB or more */
static struct Name { void *block; char name[44]; } *s_names; /* 512 */
static int s_name;

/* after each allocation */
void port_heap_note(void *block, const char *name)
{
    int kinds[16] = { 0 }, cached = 0, used = 0, i;
    R0Blk *b = block;

    s_names = s_names ? s_names : calloc(512, sizeof *s_names);
    if (s_names && (u8 *)b->end - (u8 *)b >= 1024) {
        s_names[s_name].block = b;
        sprintf(s_names[s_name].name, "%.40s", name);
        s_name = (s_name + 1) % 512;
    }
    for (b = (R0Blk *)g_SgMemHeaps[0].first; b && (b->flags & 15) != 15; b = b->end) {
        kinds[b->flags & 15] += port_heap_bridge(b) ? 0 : (u8 *)b->end - (u8 *)b;
    }
    if (port_heap_loading) {
        return;
    }
    for (i = 0; i < 100; i++) {
        CacheEntry *h = g_CacheHandleList[i];

        if (h && h->payload && !h->inUse && !h->notYet && (h->state.w & 7) != 7) {
            cached += block_size(h->payload);
        }
    }
    for (i = 1; i < 15; i++) {
        used += kinds[i];
    }
    if (port_store_used() > s_store) {
        s_store = port_store_used();
    }
    if (kinds[0] + cached < s_lowest) { /* cached files go when the space is needed */
        s_lowest = kinds[0] + cached;
    }
    if (used - cached > s_most) {
        s_most = used - cached;
        s_cached = cached;
        for (i = 0; i < 16; i++) {
            s_kinds[i] = kinds[i];
        }
    }
}

/* the figure that has this block */
static void owner_of(const void *block)
{
    Chr *c;
    s32 i;

    for (c = g_ChrPool; c != 0 && c != g_ChrPool + g_ChrPoolCount; c++) {
        const char *what = !c->active ? 0 : c->slots == block ? "bones" : c->channels == block ? "curves" : c->ents == block ? "models" : c->collisionWork == block ? "collision" : 0;

        for (i = 0; c->active && !what && c->ents != 0 && i < c->hdr->modelCount; i++) {
            what = c->ents[i].positions == block ? "positions" : c->ents[i].normals == block ? "normals" : 0;
        }
        if (what) {
            host_log(" [%s of %04x, flags %08x %08x]", what, c->id, (unsigned)(c->flags.raw >> 32), (unsigned)c->flags.raw);
            return;
        }
    }
}

/* for the debug line "heap": all large blocks, and what the files are */
static void list_heap(int heap)
{
    R0Blk *b;
    int i, before = 0;

    for (b = (R0Blk *)g_SgMemHeaps[heap].first; b && (b->flags & 15) != 15; b = b->end) {
        const int size = (u8 *)b->end - (u8 *)b;

        if (port_heap_bridge(b)) {
            before = 0;
            continue;
        }
        if (size < 24 * 1024 && before < 200 * 1024) { /* or what divides a large free part */
            before = 0;
            continue;
        }
        before = (b->flags & 15) == 0 ? size : 0;
        host_log("heap: %08x %5d KB, kind %d, info %08x", (unsigned)(uptr)b, size >> 10, (int)b->flags & 15, (unsigned)b->info);
        for (i = 511; i >= 0 && s_names && (b->flags & 15) != 0; i--) {
            if (s_names[(s_name + i) % 512].block == b) {
                host_log(", %s", s_names[(s_name + i) % 512].name);
                break;
            }
        }
        if ((b->flags & 15) == 7) {
            owner_of(b + 1);
        }
        for (i = 0; i < 100; i++) {
            const CacheEntry *h = g_CacheHandleList[i];

            if (h && h->payload == b + 1) {
                host_log(": %s %x%s%s", h->kind == 1 ? "figure" : "motions", (unsigned)h->id, h->inUse ? ", used" : "", h->notYet ? ", being read" : "");
            }
        }
        host_log("\n");
    }
}

static void list_blocks(void)
{
    int i;

    for (i = 0; i < 3; i++) {
        list_heap(i);
    }
    host_log("figures:");
    for (i = 0; g_ChrPool != 0 && i < g_ChrPoolCount; i++) {
        if (g_ChrPool[i].active) {
            host_log(" %04x", g_ChrPool[i].id);
        }
    }
    host_log("\n");
}

/* Closes the gaps between the figures' memory, returns the number of moves. The game does so only after a figure has gone or come, not after a map or a battle
 * has: then a small block may divide the largest free part. With little memory this looks each time */
s32 port_close_gaps(void)
{
    if (host_small()) {
        Ch_MemMoveSetTrigger();
    }
    return Ch_MemMove_Over();
}

s32 Cache_OverFlow(void);
s32 Ch_ReadSync(s32 unused);

static s32 being_read(void)
{
    s32 i, n = 0;

    for (i = 0; i < 100; i++) {
        n += g_CacheHandleList[i]->payload != 0 && g_CacheHandleList[i]->notYet;
    }
    return n;
}

/* Something does not fit: gaps are closed, or a file goes that nobody uses. 0 = there is nothing more to do. A place reads all its figures ahead, and none of them can go
 * before it is there; with little memory this waits for them. One that is gone is read again when it is needed (Ch_BlkCreate) */
int port_store_up(void);
int port_store_move(void);
s32 port_store_fast_drop(void);

s32 port_make_room(void)
{
    if (port_close_gaps() != 0 || Cache_OverFlow() == 0) {
        return 1;
    }
    if (!host_small() || being_read() == 0) {
        return 0;
    }
    Ch_ReadSync(0);
    return being_read() == 0;
}

/* the same for the heap, when that was not enough */
s32 port_make_more_room(void) { return (host_small() && port_store_fast_drop()) || port_make_room() != 0 || (host_small() && (port_store_up() || port_store_move())); }

/* nothing can move or go any more */
void port_heap_full(s32 size)
{
    R0Blk *b;
    s32 unused = 0, largest = 0;

    for (b = (R0Blk *)g_SgMemHeaps[0].first; b && (b->flags & 15) != 15; b = b->end) {
        if ((b->flags & 15) == 0) {
            const s32 n = (u8 *)b->end - (u8 *)b - 16;

            unused += n;
            largest = n > largest ? n : largest;
        }
    }
    if (port_heap_watch) {
        list_blocks();
    }
    host_fatal("This place needs more memory than is left: %d KB more, %d KB are free, %d KB in one piece.", (int)(size + 1023) >> 10, (int)unused >> 10, (int)largest >> 10);
}

/* the most since the last call */
void port_heap_report(const char *what)
{
    int i;

    port_store_test(0);
    port_clip_report();

    if (s_most) {
        if (s_lowest < 128 * 1024) {
            list_blocks();
        }
        host_log("heap: %s: %d KB needed, %d KB cached then, least free %d KB; by kind", what, s_most >> 10, s_cached >> 10, s_lowest >> 10);
        for (i = 1; i < 15; i++) {
            if (s_kinds[i]) {
                host_log(" %d:%d", i, s_kinds[i] >> 10);
            }
        }
        host_log("; store %d KB; particle packets %d KB, %d left out; effects' particles %d KB, %d from the heap\n", s_store >> 10, g_pppFpPacketPeak >> 10,
                 port_particles_left, port_particles_most >> 10, port_particles_heap);
        port_figures_report();
    }
    port_particles_left = port_particles_most = port_particles_heap = 0;
    s_most = s_store = 0;
    s_lowest = 0x7FFFFFFF;
}
