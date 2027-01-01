/* The memory of the figures. The original has for each one what it could ever need; a PSP-1000 has not enough for that (port_small_figures):
 *   bones     320 bytes each, of which the port uses 128 (types_chr.h)
 *   curves    9 for each bone with 40 bytes each; small: as many as its motions have (port_motion.c)
 *   vertices  positions and normals for the CPU, though the GE moves nearly all figures; small: from the time on when the CPU needs them, or an effect
 *             that gets their address, until the figure is gone or a battle puts it away. Those with cloth have their positions always
 *   copies    the pool has each Chr twice, the second time for a battle; small: these are there only during a battle */
#include "common.h"
#include "ffx/chr_cmd.h"
#include "ffx/atel_chr_cmd.h"
#include "ffx/atel_actor_table.h"
#include "ffx/globals.h"
#include "ffx/port_memory.h"
#include "ffx/mdc_model.h"

extern s32 g_SgMemErrorIgnore;
s32 Cache_OverFlow(void);
void op_mdc_mem_transfer(void);
void *user_mallocTail(s32 size, s32 heap, u8 *name, s32 line);

s32 port_small_figures;
s32 port_keeps_places; /* for Cache_OverFlow: what is in use stays where it is */

void *port_malloc(s32 size)
{
    void *p;

    port_keeps_places = 1;
    do {
        g_SgMemErrorIgnore = 1; /* no space: 0 */
        p = user_malloc(size, 6, "", -1);
    } while (p == 0 && Cache_OverFlow() == 0);
    port_keeps_places = 0;
    if (p != 0) {
        Sg_MemSetType(p, 1);
        memset(p, 0, size);
    }
    return p;
}

/* The model's positions and normals are there for the CPU, as Ch_ModelCreatePacket makes them. must: an effect will have their address: then even
 * if others have to move for them, as with every other memory of the game. Otherwise it returns 0 without memory */
s32 port_vectors(Chr *chr, s32 model, s32 must)
{
    s32 i, k, made = 0;

    for (k = 0; k < 2; k++) {
        ChrEnt *ent = &chr->ents[model];
        const s32 count = k ? ent->data->normalCount : ent->data->vertexCount;
        const s16 *from;
        Vec4 *to;

        if ((k ? ent->normals : ent->positions) != 0) {
            continue;
        }
        made = 1;
        to = port_malloc(count * sizeof(Vec4));
        if (to == 0) {
            host_log("figure %04x: no memory for %d vertices\n", chr->id, count);
            if (!must) {
                return 0;
            }
            to = user_malloc(count * sizeof(Vec4), 6, "", -1);
            Sg_MemSetType(to, 1);
            ent = &chr->ents[model];
            if ((k ? ent->normals : ent->positions) != 0) { /* op_mdc_mem_transfer was here in the meantime */
                user_free(to, 6);
                continue;
            }
        }
        from = k ? DISC_GET(s16, ent->data->normals) : DISC_GET(s16, ent->data->positions);
        for (i = 0; i < count; i++, from += 3) {
            to[i].x = from[0];
            to[i].y = from[1];
            to[i].z = from[2];
            to[i].w = 1.0f;
            if (k) {
                sceVu0Normalize(&to[i], &to[i]);
            }
        }
        if (k) {
            ent->normals = to, ent->turned = 0;
        } else {
            ent->positions = to;
        }
    }
#ifdef FIGURE_CHECK
    if (made) {
        port_check_vectors(chr, model);
    }
#endif
    return 1;
}

/* ---- the copies of the characters during a battle: their addresses are behind the pool */

static Chr **copies(void) { return (Chr **)&g_ChrPool[g_ChrPoolCount]; }

s32 port_pool_size(s32 n) { return n * (port_small_figures ? sizeof(Chr) + sizeof(Chr *) : 2 * sizeof(Chr)); }

void port_pool_begin(void)
{
    if (port_small_figures) {
        memset(copies(), 0, g_ChrPoolCount * sizeof(Chr *));
    }
}

static s32 in_pool(const Chr *chr) { return chr >= g_ChrPool && chr < g_ChrPool + g_ChrPoolCount; }

/* The copies come while the place's map is still there, with the battle's tables: then nothing is left. So they are in the pool's own places that no figure has,
 * from the end, and not active; the game takes them from the beginning. FIGURES of them stay for it: a battle has far fewer */
#define FIGURES 48

static Chr *unused_place(void)
{
    s32 i, k;

    for (i = g_ChrPoolCount - 1; i >= FIGURES; i--) {
        for (k = 0; k < g_ChrPoolCount && copies()[k] != &g_ChrPool[i]; k++) {
        }
        if (!g_ChrPool[i].active && k == g_ChrPoolCount) {
            return &g_ChrPool[i];
        }
    }
    return 0;
}

Chr *port_copy(Chr *chr)
{
    Chr **const copy = &copies()[chr - g_ChrPool];

    if (*copy == 0) {
        *copy = unused_place();
    }
    if (*copy == 0) {
        *copy = user_mallocTail(sizeof(Chr), 6, (u8 *)"copy", -1); /* it cannot move: at the end, where it does not divide the memory of the map */
    }
    **copy = *chr;
    (*copy)->active = 0;
    return *copy;
}

void port_copies_free(void)
{
    s32 i;

    for (i = 0; port_small_figures && g_ChrPool != 0 && i < g_ChrPoolCount; i++) {
        if (!in_pool(copies()[i])) {
            user_free(copies()[i], 6);
        }
        copies()[i] = 0;
    }
}

/* for the debug line "heap" */
void port_figures_report(void)
{
    s32 bones = 0, curves = 0, vectors = 0, cloth = 0, pool = 0, figures = 0, with = 0, i;
    const Chr *chr;

    if (g_ChrPool == 0) {
        return;
    }
    for (chr = g_ChrPool; chr != g_ChrPool + g_ChrPoolCount; chr++) {
        if (!chr->active || chr->ents == 0) {
            continue;
        }
        figures++;
        bones += Sg_MemGetSize((u8 *)chr->slots), curves += Sg_MemGetSize((u8 *)chr->channels);
        for (i = 0; i < chr->hdr->modelCount; i++) {
            const ChrEnt *ent = &chr->ents[i];
            const s32 size = Sg_MemGetSize((u8 *)ent->positions) + Sg_MemGetSize((u8 *)ent->normals);

            vectors += size, cloth += ent->data->groupCount != 0 ? size : 0;
            with += ent->normals != 0;
        }
    }
    pool = Sg_MemGetSize((u8 *)g_ChrPool);
    for (i = 0; port_small_figures && i < g_ChrPoolCount; i++) {
        pool += in_pool(copies()[i]) ? 0 : Sg_MemGetSize((u8 *)copies()[i]);
    }
    host_log("heap: %d figures: bones %d KB, curves %d KB, vertices %d KB (%d KB of models with cloth; %d models for the CPU), pool %d KB\n", figures,
             bones >> 10, curves >> 10, vectors >> 10, cloth >> 10, with, pool >> 10);
#ifdef FIGURE_CHECK
    port_check_report();
#endif
}
