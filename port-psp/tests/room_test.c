/* Host test of src/gfx_room.h (make test-room): the places of the textures, against a search that looks at all of them. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TEXTURES 512
typedef struct { uint8_t *data; uint32_t size, used; } Texture;
static Texture s_textures[TEXTURES];
static uint32_t ge_frame, s_forgotten, s_looks;
static int s_syncs;
static int ge_reads(uint32_t used) { return s_looks++, used == ge_frame; }
static void ge_sync(void) { s_syncs++; }
static void forget(Texture *t);
#include "../src/gfx_room.h"

static int stays(int i, uint32_t keep) { return ge_frame - s_textures[i].used < keep; }

static void leaves(int i)
{
    if (ge_reads(s_textures[i].used))
        ge_sync();
    forget(&s_textures[i]);
}

static void forget(Texture *t)
{
    s_forgotten++;
    t->data = 0;
    ring_leave(t - s_textures);
}

/* the place that is right: the first one from pos on, once around, without a texture that is in use */
static int right_place(const Ring *r, uint32_t size, uint32_t keep, uint32_t *place)
{
    uint32_t at = r->pos;
    int i, wrapped = 0;

    for (;;) {
        uint32_t next = 0;

        if (at + size > r->size) {
            if (wrapped++)
                return 0;
            at = 0;
        }
        for (i = 0; i < TEXTURES; i++) {
            const Texture *t = &s_textures[i];
            uint32_t from = (uint32_t)(t->data - r->base);

            if (t->data && s_ringOf[i] == r - s_ring + 1 && from < at + size && from + t->size > at && ge_frame - t->used < keep && from + t->size > next)
                next = from + t->size;
        }
        if (!next)
            return *place = at, 1;
        at = next;
    }
}

static void check(void)
{
    int ring, i, last, n[2] = { 0, 0 };

    for (ring = 0; ring < 2; ring++) {
        const Ring *r = &s_ring[ring];
        uint32_t end = 0, next = r->next >= 0 ? s_textures[r->next].data - r->base : r->size;

        for (last = -1, i = r->first; i >= 0; last = i, i = s_right[i]) {
            uint32_t from = s_textures[i].data - r->base;

            assert(s_ringOf[i] == ring + 1 && s_left[i] == last && from >= end && from + s_textures[i].size <= r->size);
            end = from + s_textures[i].size;
            assert(end <= r->pos ? from < next : from >= next);
            n[ring]++;
        }
        assert(r->last == last);
    }
    for (i = 0; i < TEXTURES; i++)
        n[0] -= s_ringOf[i] == 1, n[1] -= s_ringOf[i] == 2, assert(!s_ringOf[i] == !s_textures[i].data);
    assert(!n[0] && !n[1]);
}

static void clear(uint32_t ge, uint32_t main_)
{
    static uint8_t *memory[2];

    memset(s_textures, 0, sizeof s_textures);
    memset(s_ringOf, 0, sizeof s_ringOf);
    ring_start(&s_ring[RING_MAIN], memory[0] = realloc(memory[0], main_), main_);
    ring_start(&s_ring[RING_GE], memory[1] = realloc(memory[1], ge), ge);
}

static uint8_t *make(int i, uint32_t size)
{
    if (s_textures[i].data)
        forget(&s_textures[i]);
    s_textures[i].size = size;
    s_textures[i].used = ge_frame;
    s_textures[i].data = ring_place(RING_GE, i, 90);
    if (!s_textures[i].data)
        s_textures[i].data = ring_place(RING_MAIN, i, 0);
    return s_textures[i].data;
}

int main(void)
{
    enum { KB = 1024 };
    int i, round, step, found = 0, none = 0;

    /* 48 textures of 32 KB that are in use, the ring stands at its end: the first free place is behind them */
    clear(1648 * KB, 8192 * KB);
    ge_frame = 1000;
    for (i = 0; i < 48; i++)
        assert(make(i, 32 * KB) == s_ring[RING_GE].base + i * 32 * KB);
    s_ring[RING_GE].pos = 1648 * KB, s_ring[RING_GE].next = -1;
    assert(make(48, 32 * KB) == s_ring[RING_GE].base + 1536 * KB);
    check();
    assert(make(49, 100 * KB) == s_ring[RING_MAIN].base); /* 80 KB are left */
    assert(make(50, 80 * KB) == s_ring[RING_GE].base + 1568 * KB);
    ge_frame += 89;
    assert(make(51, 32 * KB) == s_ring[RING_MAIN].base + 100 * KB); /* still in use */
    ge_frame += 1;
    assert(make(52, 40 * KB) == s_ring[RING_GE].base && !s_textures[0].data && !s_textures[1].data && s_textures[2].data);
    check();
    assert(!ring_place(RING_GE, (s_textures[60].size = 1649 * KB, 60), 90));

    srand(1);
    for (round = 0; round < 25; round++) {
        clear((400 + rand() % 1700) * KB & ~63, (2048 + rand() % 4096) * KB);
        for (step = 0; step < 4000; step++) {
            uint32_t size = (rand() % 8 ? 64 + rand() % 0x4000 : rand() % 0x40000) + 63 & ~63, place = 0, rings = s_ring[RING_GE].size;
            int n = rand() % 4 ? step % TEXTURES : rand() % TEXTURES, k, fits;
            uint32_t used[TEXTURES];

            ge_frame += rand() % (1 + round % 12) == 0;
            for (i = rand() % 40; i > 0; i--)
                s_textures[(step - rand() % 90 + TEXTURES * 9) % TEXTURES].used = ge_frame;
            if (s_textures[n].data)
                forget(&s_textures[n]);
            fits = size <= rings && right_place(&s_ring[RING_GE], size, 90, &place);
            for (k = 0; k < TEXTURES; k++)
                used[k] = s_textures[k].data && s_ringOf[k] == 2 && ge_frame - s_textures[k].used < 90;
            used[n] = 0;
            make(n, size);
            assert(fits ? s_textures[n].data == s_ring[RING_GE].base + place : s_ringOf[n] == 1);
            for (k = 0; k < TEXTURES; k++)
                assert(!used[k] || s_textures[k].data);
            found += fits, none += !fits;
            if (step % 16 == 0 || round < 4)
                check();
        }
    }
    printf("room_test: %d places in the GE's memory, %d in the main memory, as the search through all textures finds them\n", found, none);
    return 0;
}
