/* port: on a PSP-1000 the game's heap (main/mem.c) also has the parts of the PS2's fixed memory that nobody uses. They lie below the heap. Its blocks are
 * linked by their addresses, so between two parts there is a block in use, from the end of the one to the start of the next: a bridge. */
#include "common.h"
#include "ffx/chr_cmd.h"
#include "ffx/atel_chr_cmd.h"
#include "ffx/atel_actor_table.h"

void host_log(const char *format, ...);
int host_small(void);
void Sg_MemInit(int id, uptr start, uptr end);

/* of the effects' packets and the scripts behind them, the bits of the pads, the stacks that the PSP's threads have elsewhere (ee_sdk.c) */
extern u8 g_OpEffectPacketBuf[], g_OpScratchStackIdx[], g_TkPadButtonBitTable[], g_SaReadBuf[], g_OpuEtHeapBuf[], g_TkThreadStacks[];
extern u8 g_OpuCurrentScriptEnd[] __asm__("g_OpuCurrentScriptSub");
#define PACKETS 0xF0000
#define BRIDGE 7 /* user_malloc's 6 */
enum { PARTS = 5 };
static R0Blk *s_bridges[PARTS];

/* the scripts of the effects have a heap of 384 KB, and use 36 (op/op_effect.c) */
int port_script_heap(void) { return host_small() ? 0x20000 : 0x60000; }

int port_store_bridge(const void *block); /* port_store.c */

int port_heap_bridge(const void *block)
{
    int i;

    for (i = 0; i < PARTS && s_bridges[i] != block; i++) {
    }
    return i < PARTS || port_store_bridge(block);
}

void port_heap_init(void)
{
    struct { uptr from, to; } part[PARTS] = {
        { (uptr)g_OpEffectPacketBuf + PACKETS, (uptr)g_OpScratchStackIdx }, { (uptr)g_OpuCurrentScriptEnd + 4, (uptr)g_TkPadButtonBitTable },
        { (uptr)g_SaReadBuf, (uptr)g_SaReadBuf + 0x4000 }, { (uptr)g_OpuEtHeapBuf + 0x20000, (uptr)g_OpuEtHeapBuf + 0x60000 },
        { (uptr)g_TkThreadStacks, (uptr)g_TkThreadStacks + 0x3000 } };
    R0Blk *b, *bridge, *next, *last;
    int i, bytes = 0;

    for (i = 0; i < PARTS; i++) {
        part[i].from = (part[i].from + 63) & ~63;
        part[i].to &= ~63;
        /* in the order of their addresses, and none larger than it is known to be */
        if (!host_small() || part[i].to <= part[i].from || part[i].to - part[i].from > 0x40000 || part[i].to > (i < PARTS - 1 ? part[i + 1].from : (uptr)ee_heap)) {
            Sg_MemInit(0, (uptr)ee_heap, (uptr)ee_heapEnd);
            if (host_small()) {
                host_log("heap: part %d is not where it should be\n", i);
            }
            return;
        }
    }
    Sg_MemInit(0, part[0].from, (uptr)ee_heapEnd);
    b = (R0Blk *)part[0].from;
    last = b->end;
    for (i = 0; i < PARTS; i++) {
        bytes += part[i].to - part[i].from;
        bridge = (R0Blk *)(part[i].to - sizeof *bridge);
        next = (R0Blk *)(i < PARTS - 1 ? part[i + 1].from : (uptr)ee_heap);
        memset(bridge, 0, sizeof *bridge);
        memset(next, 0, sizeof *next);
        b->end = bridge;
        bridge->next = b;
        bridge->flags = BRIDGE;
        bridge->end = next;
        next->next = bridge;
        s_bridges[i] = bridge;
        b = next;
    }
    b->end = last;
    last->next = b;
    host_log("heap: %d KB more in %d parts\n", bytes >> 10, PARTS);
}
