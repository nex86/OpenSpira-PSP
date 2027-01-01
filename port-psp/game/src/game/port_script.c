/* port: on a PSP-1000 the commands of long scripts are not in the memory (ffxprep/Scripts.cs): Blitzball has 4.6 MB of them. They are read from PSP_OPTIMIZED.BIN
 * in pages when the interpreter comes to them. Its places in them are addresses that no memory has, from PORT_SCRIPT on. */
#include "common.h"
#include "ffx/types.h"
#include "port_script.h"

void host_log(const char *format, ...);
void host_fatal(const char *format, ...);
int host_small(void);
unsigned host_time_us(void);
int disc_clips(unsigned key, int *at);
int disc_clip_read(int at, void *buf, int size);
void *TkMalloc(s32 size);
s32 TkCdSize(s32 group, s32 file);

enum { MAGIC = 'C' | 'L' << 8 | 'I' << 16 | 'P' << 24, EVENTS = 12 };
enum { PAGE = 4096, MORE = 512, SLOT = PAGE + MORE, SLOTS = 24, FEW = 12, LONG = 600 * 1024 }; /* MORE: a command of three bytes may begin at a page's end; FEW: the pages for a file below LONG */
static struct { u8 *slots; s32 count, at, size; s32 page[SLOTS]; u32 turn[SLOTS], now; s32 last; s32 reads; u32 us; } s;

int port_script_bytes(void) { return s.size; }

/* instead of reading the event file as it is; 0 = it has no such form */
void *port_script_event(int file)
{
    s32 at, size, hole, i, *entry;
    AtelEventHeader *event;
    ScrBlobQ *script;

    if (s.reads > 0) {
        host_log("script: %d pages read, %d us each\n", (int)s.reads, (int)(s.us / s.reads));
    }
    s.size = s.reads = s.us = 0;
    if (!host_small() || (size = disc_clips(EVENTS << 16 | file, (int *)&at)) == 0) {
        return 0;
    }
    size = (size + 63) & ~63;
    s.count = TkCdSize(EVENTS, file) < LONG ? FEW : SLOTS;
    event = TkMalloc(size + s.count * SLOT);
    if (disc_clip_read(at, event, size) != 0) {
        host_fatal("PSP_OPTIMIZED.BIN: the scripts of a place cannot be read (%d).", file);
    }
    script = (ScrBlobQ *)((u8 *)event + event->scriptOffset);
    hole = (event->scriptOffset + script->codeOffset + 15) & ~15;
    entry = (s32 *)((u8 *)event + hole);
    if (entry[0] != MAGIC) {
        host_fatal("PSP_OPTIMIZED.BIN: the scripts of a place are damaged (%d).", file);
    }
    s.at = entry[1], s.size = entry[2];
    s.slots = (u8 *)event + size;
    for (i = 0; i < SLOTS; i++) {
        s.page[i] = -1;
    }
    s.last = 0;
    script->codeOffset = PORT_SCRIPT - (uptr)script;
    host_log("script: %d KB in pages, %d KB in the memory\n", (int)s.size >> 10, (int)size >> 10);
    return event;
}

/* for port_store_room: all the commands, one part after the other; before the first one is run. The parts overlap. */
const u8 *port_script_part(int i, int *bytes)
{
    const s32 part = s.count * SLOT, at = i * (part - MORE);

    if (at >= s.size) {
        return 0;
    }
    *bytes = s.size - at < part ? s.size - at : part;
    if (disc_clip_read(s.at + at, s.slots, *bytes) != 0) {
        host_fatal("PSP_OPTIMIZED.BIN: the scripts of a place cannot be read.");
    }
    return s.slots;
}

const u8 *port_script_page(const u8 *pc)
{
    const s32 at = (uptr)pc - PORT_SCRIPT, page = at / PAGE;
    s32 i, old = 0, bytes;
    u32 start;

    if (s.page[s.last] == page) {
        return s.slots + s.last * SLOT + at % PAGE;
    }
    for (i = 0; i < s.count && s.page[i] != page; i++) {
        if (s.turn[i] < s.turn[old]) {
            old = i;
        }
    }
    if (i == s.count) {
        i = old;
        if (at >= s.size) {
            host_fatal("A script goes on behind its end (%x).", (unsigned)at);
        }
        bytes = s.size - page * PAGE;
        start = host_time_us();
        if (disc_clip_read(s.at + page * PAGE, s.slots + i * SLOT, bytes < SLOT ? bytes : SLOT) != 0) {
            host_fatal("PSP_OPTIMIZED.BIN: a script cannot be read. Is the memory stick there?");
        }
        s.us += host_time_us() - start;
        s.reads++;
        s.page[i] = page;
    }
    s.turn[i] = ++s.now;
    s.last = i;
    return s.slots + i * SLOT + at % PAGE;
}
