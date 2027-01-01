/* port: a battle begins on a PSP-1000. For some pictures the place, its figures and the battle's tables are all in the memory, and the breaking picture needs the
 * menus' (port_store.c). The game itself takes the place's figures away, but only when the battle's scene is there (AtelEventRemoveForBattle), and reads them again
 * after the battle. Here those that nobody sees go at once, in the same way, as many as it takes: a place has most of the party like that. */
#include "common.h"
#include "ffx/atel_expansion.h"
#include "ffx/atel_movie.h"
#include "ffx/atel_chr_cmd.h"
#include "ffx/atel_actor_table.h"
#include "ffx/chr_atel_ext.h"
#include "ffx/chr_motion_names.h"
#include "ffx/battle_ids.h"
#include "ffx/globals.h"

enum { ACTORS = 256, PARTY = 7, NEEDED = 768 * 1024 }; /* the battle's tables and some more */

Chr *Ch_WorkSwap(Chr *pool);
void AtelDisposeFPForBattle(Actor *a);
int host_small(void);
void host_log(const char *format, ...);

static u8 s_left[ACTORS];

int port_actor_left(int i) { return i < ACTORS && s_left[i]; }

static s32 bytes_of(s32 heap, s32 in_use)
{
    R0Blk *b;
    s32 n = 0, i;

    for (b = (R0Blk *)g_SgMemHeaps[heap].first; b && (b->flags & 15) != 15; b = b->end) {
        if (((b->flags & 15) != 0) == in_use) {
            n += (u8 *)b->end - (u8 *)b;
        }
    }
    for (i = 0; i < 100; i++) { /* files that can go */
        const CacheEntry *h = g_CacheHandleList[i];

        if (h->payload != 0 && !h->inUse && !h->notYet && (u8 *)h->payload > (u8 *)g_SgMemHeaps[heap].first && (u8 *)h->payload < (u8 *)g_SgMemHeaps[heap].last) {
            const s32 size = (u8 *)((R0Blk *)h->payload - 1)->end - (u8 *)h->payload;

            n += in_use ? -size : size;
        }
    }
    return n;
}

static s32 enough(void)
{
    return bytes_of(0, 0) >= NEEDED + (g_SgMemHeaps[2].first != 0 ? bytes_of(2, 1) : 0);
}

static s32 can_leave(const Actor *a, s32 n)
{
    s32 i;

    if (a->bindingType != ATEL_BIND_CHARACTER || a->character == 0 || a->bindingId == MODEL_SAVE_SPHERE || !Ch_GetHideEvent(a->character)
        || (a->flags34.w & ATEL_ACTOR_RUN_IN_BATTLE)
        || (a->flags38.raw & (ATEL_KEEP_BATTLE_POS | ATEL_KEEP_BATTLE_MOTION | ATEL_KEEP_BATTLE_POS_PARTY | ATEL_BATTLE_END_FORCE_SHOW | ATEL_KEEP_BATTLE_RESOURCE_HIDE))) {
        return 0;
    }
    for (i = 0; i < n; i++) { /* the motions are for all with this number */
        const Actor *other = AtelGetBasicWork(i);

        if (other != a && other->bindingType == ATEL_BIND_CHARACTER && other->character != 0 && other->bindingId == a->bindingId && !Ch_GetHideEvent(other->character)) {
            return 0;
        }
    }
    return 1;
}

/* as AtelEventSetUpForBattle and AtelEventRemoveForBattle do it */
static void leave(Actor *a)
{
    static const u8 groups[2][2] = { { 0, ATEL_SAVED_MGRP_0 }, { 2, ATEL_SAVED_MGRP_2 } }; /* field, swim */
    s32 i;

    a->config.bytes.savedFieldMode = Ch_GetFieldMode(a->character);
    a->savedGravityMode = Ch_GetGravMode(a->character);
    a->savedCharacter = Ch_WorkSwap(a->character);
    a->eventLinkFlags &= ~(ATEL_LINK_RELOAD_CHARACTER | ATEL_RELEASE_CHARACTER | ATEL_RELEASE_MOTION_GROUPS | ATEL_RELEASE_ATTACHMENT_0 | ATEL_RELEASE_ATTACHMENT_1);
    a->recoveryFlags = 0;
    a->savedHideEvent = 1;
    a->flags34.b.savedMotionGroups = 0;
    AtelDisposeFPForBattle(a);
    for (i = 0; i < 2; i++) {
        if (ChN_ExistSystemMGRP(a->bindingId, groups[i][0]) != 0) {
            a->flags34.b.savedMotionGroups |= groups[i][1];
            ChN_DisposeSystemMGRP(a->bindingId, groups[i][0]);
        }
    }
    for (i = 0; i < 2; i++) {
        if (a->attachments.bindings.parts.characters[i] != 0) {
            TkCh_Dispose(a->attachments.bindings.parts.characters[i]);
            ChN_DataDispose(a->attachments.modelIds[i], 0);
            a->attachments.bindings.parts.characters[i] = 0;
        }
    }
    TkCh_Dispose(a->character);
    ChN_DataDispose(a->bindingId, 0);
    a->character = 0;
}

void port_actors_leave(void)
{
    EvGameState *saved;
    s32 party, i, n, count = 0;

    memset(s_left, 0, sizeof s_left);
    if (!host_small()) {
        return;
    }
    saved = AtelChangeCurrentCtrl(ATEL_EVENT_CTRL);
    n = AtelGetCtrlWorkStatus(ATEL_EVENT_CTRL) == 0 ? 0 : AtelGetCtrlworkActorTotal(AtelGetCurCtrlWork());
    for (party = 0; party < 2; party++) { /* those the battle may want as well at last */
        for (i = 0; i < n && i < ACTORS && !enough(); i++) {
            Actor *a = AtelGetBasicWork(i);

            if ((a->bindingId >= 1 && a->bindingId <= PARTY) == party && can_leave(a, n)) {
                leave(a);
                s_left[i] = 1;
                count++;
            }
        }
    }
    AtelSetCurrentCtrl(saved);
    host_log("battle: %d figures that nobody sees are gone, %d KB can be used, the menus' memory has %d KB\n", (int)count, (int)bytes_of(0, 0) >> 10,
             g_SgMemHeaps[2].first != 0 ? (int)bytes_of(2, 1) >> 10 : 0);
}
