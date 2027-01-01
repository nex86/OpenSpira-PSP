/* The cheats of the port's menu while playing: what they do. The same as in the ports for PS2 and Xbox (port_boosters.c there), after OpenSpira's PC version. None of them is on by
 * itself, all stand below one main switch, and the game's code asks them only beside its own conditions (game/patches.py). Where the game has a way for the effect
 * already, an ability of equipment or a function of its developers, that one is used. */
#include "common.h"
#include "ffx/globals.h"
#include "ffx/funcs_battle.h"
#include "ffx/funcs_atel.h"
#include "ffx/funcs_menu.h"
#include "ffx/funcs_platform.h"
#include "ffx/funcs_misc.h"
#include "ffx/funcs_abm.h"
#include "ffx/types_abm.h"
#include "ffx/abmap_ids.h"
#include "ffx/atel_expansion.h"
#include "ffx/atel_actor_table.h"
#include "ffx/battle_party_stats.h"
#include "ffx/battle_excel.h"
#include "ffx/battle_number_event.h"
#include "ffx/port_keys.h"

void host_log(const char *format, ...);
void MsSetWeaponName(SaveEquipment *r);
int MsDamageCheckDeath(int a, int b, int c, int d);
void MsSubHP(int a, BtlChr *c, int n, int x, int y, int flags, int z);
int TkSndIsStandbyVoice(void);
int TkSndIsReadVoice(void);
extern s32 g_SgMenuPendingId;

int port_cheat[CHEATS], port_cheats_on;

enum { PARTY = 8, SEYMOUR = 7, EVERYBODY = (1 << 7) - 1 /* the bits of the party without Seymour */, OURS = 18, FIRST_MONSTER = 0x14, LAST_MONSTER = 0x1B, BAD = 0x80 }; /* 0 to 7 the party, 8 to 17 the aeons */
enum { QUIET = 15 }; /* steps in a row in which the player walks before something happens */

static int ours(int id) { return id >= 0 && id < OURS; }
static int on(int cheat) { return port_cheats_on ? port_cheat[cheat] : 0; }

int port_cheat_party(int cheat) { return on(cheat); }

/* ---------------------------------------------------------------- what was asked for in the menu and has not happened yet */

static u32 s_waiting; /* a bit for each GIVE_ */

int port_waits(int what) { return port_cheats_on && s_waiting >> what & 1; }

static int take(int what)
{
    int was = port_waits(what);

    s_waiting &= was ? ~(1u << what) : ~0u;
    return was;
}

void port_cheats_forget(void) { s_waiting = 0; }

static int no_team(void);

/* 0: no game is going on, 1: in the field, 2: in a battle */
static int place(void)
{
    int room = AtelGetNowEventJumpId();

    if (!(AtelGetCtrlWork(0)->flags.u & 1) || room == 0x17 || room == 0x15C || room == 0x15D || port_reset) {
        return 0;
    }
    return MsBattleCheck() != 0 ? 2 : 1;
}

/* a sentence for the player, 0 = it may be asked for now */
const char *port_refuses(int what)
{
    return !port_cheats_on ? "The cheats are off." : !place() ? "Not here: only while playing."
         : what == GIVE_BLITZ && no_team() ? "Not yet: the Besaid Aurochs have no players."
         : !port_waits(what) ? 0
         : what == GIVE_WIN ? (place() == 2 ? "The enemies fall when the next action begins." : "The enemies of the next battle will fall.")
         : "This happens as soon as the menu is closed.";
}

void port_give(int what)
{
    if (port_refuses(what) == 0) {
        s_waiting |= 1u << what;
    }
}

/* ---------------------------------------------------------------- asked by the game's battles */

int port_cheat_on(int n, int id) { return ours(id) && on(n) != 0; }

/* the damage of a hit, or the healing if it is negative; what: 0 HP, 1 MP, 2 the turn */
int port_cheat_damage(int target, int what, int damage) { return what == 0 && damage > 0 && port_cheat_on(CHEAT_LIFE, target) ? 0 : damage; }

/* flags: of the game's table of states */
int port_cheat_safe(int target, int flags) { return (flags & BAD) != 0 && port_cheat_on(CHEAT_LIFE, target); }

/* a hit that does any damage takes all HP */
int port_cheat_kills(int caster, int target) { return target >= FIRST_MONSTER && port_cheat_on(CHEAT_KILL, caster); }

static u16 s_added[OURS][2]; /* the abilities that no equipment of theirs has */
static u16 s_states[OURS];   /* the same for the states that never end */

/* the abilities of the equipment have just been put together */
void port_cheat_gear(int id, u16 *flags)
{
    int k;
    u16 want[2];

    if (!ours(id)) {
        return;
    }
    want[0] = on(CHEAT_FIRST) << BTL_AB0_FIRST_STRIKE;
    want[1] = on(CHEAT_AP3) << BTL_AB1_TRIPLE_AP | on(CHEAT_GIL) << BTL_AB1_GILLIONAIRE | on(CHEAT_THIEF) << BTL_AB1_MASTER_THIEF
        | on(CHEAT_BREAK) << BTL_AB1_BREAK_DAMAGE_LIMIT;
    for (k = 0; k < 2; k++) {
        s_added[id][k] = want[k] & ~flags[k];
        flags[k] |= want[k];
    }
}

/* the states of the equipment have just been put together */
void port_cheat_states(int id, u16 *timed)
{
    u16 want = on(CHEAT_HASTE) << BTL_HASTE | on(CHEAT_REGEN) << BTL_REGEN | (on(CHEAT_SHIELD) ? 1 << BTL_PROTECT | 1 << BTL_SHELL : 0);

    if (ours(id)) {
        s_states[id] = want & ~*timed;
        *timed |= want;
    }
}

/* the same when one of them is switched during a battle: nothing of it stays */
static void gear_step(void)
{
    static int before;
    int now = on(CHEAT_FIRST) | on(CHEAT_AP3) << 1 | on(CHEAT_GIL) << 2 | on(CHEAT_THIEF) << 3 | on(CHEAT_BREAK) << 4
        | on(CHEAT_HASTE) << 5 | on(CHEAT_SHIELD) << 6 | on(CHEAT_REGEN) << 7;
    int i;

    if (now != before && MsBattleCheck() != 0 && MsGetChrTop() != 0) {
        for (i = 0; i < OURS; i++) {
            BtlChr *c = MsGetChr(i);
            u16 *flags = c->params.abilityFlags;

            if (c->inUse == 0) {
                continue;
            }
            flags[0] &= ~s_added[i][0];
            flags[1] &= ~s_added[i][1];
            port_cheat_gear(i, flags);
            if ((now ^ before) >> 5) {
                MsResetAutoStatus(c);
                c->params.baseAutoStatus.timed &= ~s_states[i];
                port_cheat_states(i, &c->params.baseAutoStatus.timed);
                MsSetAutoStatus(c);
                MsStatusEffectCheck(i);
            }
        }
    }
    before = now;
}

/* The scripts set the speeds of the player. What they set is kept, and comes back when the cheat is off. */
static void walk_faster(void)
{
    static float *const speeds[4] = { &g_SgPlayerSpeed1, &g_SgPlayerSpeed2, &g_SgPlayerSpeed12, &g_SgPlayerSpeed13 };
    static float theirs[4], faster[4];
    int i;

    for (i = 0; i < 4; i++) {
        float *speed = speeds[i];

        if (on(CHEAT_WALK)) {
            if (*speed != faster[i]) {
                theirs[i] = *speed;
                faster[i] = *speed * 2.0f;
                *speed = faster[i];
            }
        } else if (faster[i] != 0.0f) {
            if (*speed == faster[i]) {
                *speed = theirs[i];
            }
            faster[i] = 0.0f;
        }
    }
}

/* What only the event scripts use has no names in the code. The places are those of the script variables. */
enum { LIGHTNING_WON = 0x3F4, LIGHTNING_BEST = 0x400, BLITZ_TEAMS = 0xC74, BLITZ_TECHS_1 = 0x11EC, BLITZ_TECHS_2 = 0x12DC, BLITZ_SLOTS = 0x157E, BLITZ_LEVELS = 0x15BA,
    BLITZ_NAMES = 0x1606, BLITZ_GOALS = 0x163F /* of the other team */, BLITZ_PLAYERS = 60, AUROCHS = 5 };

static u8 *script_byte(int at) { return (u8 *)&g_SaveData + at; }

/* what has to be so in each step */
static void hold(void)
{
    int i;

    for (i = 0; on(CHEAT_RISE) && MsBattleCheck() != 0 && MsGetChrTop() != 0 && i < OURS; i++) {
        BtlChr *c = MsGetChr(i);

        if (c->inUse != 0 && c->condition.bytes.death == 0 && c->params.currentHp > 0) {
            c->params.statusFlags2 |= 1 << BTL_ST2_AUTO_LIFE;
        }
    }
    walk_faster();
    if (on(CHEAT_GOALS)) {
        *script_byte(BLITZ_GOALS) = 0;
    }
}

/* a member of the party who has not fought gets his share, too */
int port_cheat_share(int id) { return id < PARTY && on(CHEAT_SHARE) && MsGetSavePlyJoin(id) != 0; }

/* instead of MsSaveItemUse where an item is used up, not where it is sold: 0 = there was one */
int port_item_use(int item, int change)
{
    if (!on(CHEAT_ITEMS)) {
        return MsSaveItemUse(item, change);
    }
    return change > 0 || MsGetSaveItemNum(item) >= -change ? 0 : -1;
}

/* the items for an ability of a weapon */
int port_cost(int amount) { return on(CHEAT_QUARTER) ? (amount + 3) / 4 : amount; }

static void fill(int overdrive_only)
{
    int i;

    for (i = 0; MsGetChrTop() != 0 && i < OURS; i++) {
        BtlChr *c = MsGetChr(i);

        if (c->condition.bytes.death != 0) {
            continue;
        }
        if (overdrive_only) {
            if (c->params.overdrive < c->params.maxOverdrive) {
                c->params.overdrive = c->params.maxOverdrive;
            }
        } else if (c->params.maxHp > 0 && c->params.currentHp > 0) {
            c->params.currentHp = c->params.maxHp;
            c->params.currentMp = c->params.maxMp;
            c->params.overdrive = c->params.maxOverdrive;
        }
    }
}

void port_turn(void) /* one begins, of the party or of a monster */
{
    if (boost_charge) {
        fill(0);
    }
}

static int s_winning; /* until the battle is over: who rises again or comes later falls, too */

/* An action begins: the only moment at which the game itself lets anybody fall who was not hit (Regen on a zombie). */
void port_cheat_action(void)
{
    int i;

    if (take(GIVE_WIN)) {
        host_log("cheat: the enemies fall\n");
        s_winning = 1;
    }
    if (!s_winning) {
        return;
    }
    for (i = FIRST_MONSTER; i <= LAST_MONSTER; i++) {
        BtlChr *c = MsGetChr(i);
        int hp = c->params.currentHp;

        if (c->inUse != 0 && c->participation.bytes.active != 0 && hp > 0 && (c->condition.packed & BATTLE_DEATH_OR_STONE_MASK) == 0) {
            c->captureOnDeath = 0;
            c->actionSourceId = i;
            MsSubHP(i, c, hp, hp, 0, 1, 1);
            MsDamageCheckDeath(i, i, 0, 1);
        }
    }
}

/* ---------------------------------------------------------------- once */

static u32 joined(void) /* a bit for each */
{
    int i;
    u32 all = 0;

    for (i = 0; i < OURS; i++) {
        all |= (MsGetSavePlyJoin(i) != 0) << i;
    }
    return all;
}

static void restore(u32 who)
{
    int i;

    for (i = 0; i < OURS; i++) {
        PartySlot *p = MsGetSavePlayerPtr(i);

        if (who >> i & 1) {
            p->hp = p->maxHp;
            p->mp = p->maxMp;
            p->recoveryBattles = 0;
            p->overdrive = p->overdriveMax;
        }
    }
    if (MsBattleCheck() != 0) {
        fill(0);
    }
}

/* other values of the party: what is worked out from them, in a battle by the way of a change of equipment (Native_7079_btlResetWeapon) */
static void values_changed(void)
{
    int i;

    MsSetSaveParamAll();
    for (i = 0; MsBattleCheck() != 0 && MsGetChrTop() != 0 && i < OURS; i++) {
        BtlChr *c = MsGetChr(i);

        if (c->inUse != 0) {
            MsResetAutoStatus(c);
            MsSetRamChrParam(i);
            MsSetChrWeak(i, -1);
            MsSetAutoStatus(c);
            MsStatusEffectCheck(i);
        }
    }
}

/* What the PC version teaches: the Sphere Grid to the party, whatever aeons can learn to those who can learn it (not the Magus Sisters), the Overdrives of the
 * party but Rikku's, whose Mix is not learned. The developers' function gives everything to everybody. */
static void all_abilities(void)
{
    u16 kept[OURS][6], shared[16];
    int i, k, count;
    BattleUpgrade *grow = MsGetRomSummonGrow(&count);

    for (i = 0; i < OURS; i++) {
        __builtin_memcpy(kept[i], MsGetSavePlayerPtr(i)->commandBits, sizeof kept[i]);
    }
    __builtin_memcpy(shared, g_SaveData.party.sharedCommandBits, sizeof shared);
    MsDebugFullCommand();
    for (i = PARTY - 1; i < OURS; i++) { /* Seymour, too, keeps what he has */
        __builtin_memcpy(MsGetSavePlayerPtr(i)->commandBits, kept[i], sizeof kept[i]);
    }
    __builtin_memcpy(g_SaveData.party.sharedCommandBits, shared, sizeof shared);
    for (k = 0; k < count && grow[k].isStat == 0; k++) {
        for (i = PARTY; i < OURS; i++) {
            if (grow[k].targetMask >> (i - PARTY) & 1) {
                MsSetSaveCommand(i, grow[k].resultId, 1);
            }
        }
    }
    for (k = 0x3060; k <= 0x30CA; k++) {
        BattleActionData *c = &MsGetRomPlyCommand(k & 0xFFF, 0)->action;

        if (c->commandGroup == 4 && (c->menuFlags & 7) == 0 && c->commandOwner <= 5) {
            MsSetSaveCommand(c->commandOwner, k, 1);
        }
    }
    MsSetSaveParamAll();
}

enum { PLACES = 200, FREE = 20, NOBODY = 0xFF, NO_ABILITY = 0xFF };

/* 1: it is there now, 0: there is one like it or no place */
static int add_gear(SaveEquipment *w)
{
    SaveEquipment *to = 0;
    int k;

    for (k = 0; k < PLACES; k++) {
        SaveEquipment *e = &g_SaveData.equipment[k];

        if (e->occupied == 0) {
            to = to != 0 ? to : e;
        } else if (e->owner == w->owner && e->kind == w->kind && e->flags == w->flags && e->damageFormula == w->damageFormula && e->attackPower == w->attackPower
                   && e->critBonus == w->critBonus && !__builtin_memcmp(e->abilities, w->abilities, sizeof w->abilities)) {
            return 0;
        }
    }
    if (to == 0) {
        return 0;
    }
    MsSetWeaponName(w);
    *to = *w;
    return 1;
}

/* a weapon and an armour for each with the best abilities, as somebody could customize them */
static void best_gear(void)
{
    static const u16 abilities[2][4] = {
        { 0x8019, 0x800F, 0x8013, 0x8001 }, /* Break Damage Limit, Triple Overdrive, Triple AP, First Strike */
        { 0x8017, 0x8080, 0x8056, 0x800A }  /* Break HP Limit, Ribbon, Auto-Haste, Auto-Phoenix */
    };
    int who, kind, added = 0;

    for (who = 0; who < SEYMOUR; who++) {
        for (kind = 0; kind < 2; kind++) {
            SaveEquipment w;

            __builtin_memset(&w, 0, sizeof w);
            w.occupied = 1;
            w.owner = who;
            w.kind = kind;
            w.equippedBy = NOBODY;
            w.damageFormula = 1;
            w.attackPower = 16;
            w.critBonus = 3;
            w.slots = 4;
            __builtin_memcpy(w.abilities, abilities[kind], sizeof w.abilities);
            added += add_gear(&w);
        }
    }
    host_log("cheat: %d of the best pieces of equipment added\n", added);
}

/* all nodes for all seven, and all locks open. Empty nodes stay as they are: they can still be filled */
static void all_nodes(void)
{
    enum { ALL = 0x7F, NOTHING = 0xFF };
    SaveSphereGrid *grid = MsGetSaveAbilityMap();
    int i;

    for (i = 0; i < (int)(sizeof grid->nodes / sizeof grid->nodes[0]); i++) {
        SaveSphereNode *node = &grid->nodes[i];
        int flags;

        if (node->content == NOTHING) {
            continue;
        }
        flags = abmap_get_node_param(node->content, 0)->flags;
        if (flags & ABM_NODE_LOCKED) {
            node->content = ABM_PARAM_EMPTY;
        } else if (flags != 0) {
            node->activatedBy |= ALL;
        }
    }
    __builtin_memset(grid->linkTraversed, ALL, sizeof grid->linkTraversed);
    TkMenuUpdateAllPara();
}

static void join(int who)
{
    if (MsGetSavePlyJoin(who) == 0) {
        MsSetSavePlyJoin(who, 1);
    }
}

static int no_team(void) { return script_byte(BLITZ_TEAMS)[AUROCHS] == 0; }

static void blitz(void) /* the players that the Besaid Aurochs have now */
{
    enum { TECHS = 0x7FFFFFFE, MOST = 8 };
    int i;

    for (i = 0; i < script_byte(BLITZ_TEAMS)[AUROCHS] && i < MOST; i++) {
        int player = script_byte(BLITZ_NAMES + AUROCHS * MOST)[i];

        if (player < BLITZ_PLAYERS) {
            *script_byte(BLITZ_LEVELS + player) = 99;
            *script_byte(BLITZ_SLOTS + player) = 5;
            *(u32 *)script_byte(BLITZ_TECHS_1 + player * 4) |= TECHS;
            *(u32 *)script_byte(BLITZ_TECHS_2 + player * 4) |= TECHS;
        }
    }
}

/* every piece that the game hands out somewhere, unless there is one like it; some places stay free for what is found later */
static void all_gear(void)
{
    enum { TABLE = 0x1A };
    ExcelTable *table;
    int size, i, n, k, used = 0, added = 0;

    GetCD()->f10(0xD);
    size = GetCD()->f14(TABLE);
    Sg_MemSetAlign(0x40);
    table = user_malloc(size, 5, "cheat", -1);
    if (table == 0) {
        host_log("cheat: no memory for the equipment, %d bytes\n", size);
        return;
    }
    GetCD()->readFile(TABLE, table, 0, 0);
    GetCD()->f8(0);
    for (i = 0; i < PLACES; i++) {
        used += g_SaveData.equipment[i].occupied != 0;
    }
    n = MsGetExcelDataNum(table, 0);
    for (i = 0; i < n && used < PLACES - FREE; i++) {
        FieldEquipment *from = MsGetExcelData(table->ranges[0].firstId + i, table, 0);
        SaveEquipment w;
        int abilities = 0;

        if (from->owner > 6) {
            continue;
        }
        __builtin_memset(&w, 0, sizeof w);
        w.occupied = 1;
        w.flags = from->flags;
        w.owner = from->owner;
        w.kind = from->kind;
        w.equippedBy = NOBODY;
        w.damageFormula = from->damageFormula;
        w.attackPower = from->attackPower;
        w.critBonus = from->critBonus;
        for (k = 0; k < 4; k++) {
            w.abilities[k] = from->abilities[k] != 0 ? from->abilities[k] : NO_ABILITY;
            abilities += w.abilities[k] != NO_ABILITY;
        }
        w.slots = from->slots > abilities ? from->slots : abilities;
        if (add_gear(&w)) {
            used++;
            added++;
        }
    }
    user_free(table, 5);
    host_log("cheat: %d of %d pieces of equipment added, %d places used\n", added, n, used);
}

static void give(int what)
{
    int i;
    u32 before = joined();

    switch (what) {
    case GIVE_LIFE: restore(before | EVERYBODY); break; /* a guest who fights may not have joined */
    case GIVE_ITEMS: /* what is there keeps its place */
        for (i = 0x2000; i < 0x2070; i++) {
            MsSaveItemUse(i, 99 - MsGetSaveItemNum(i));
        }
        break;
    case GIVE_GIL: MsSetGIL(999999999); break;
    case GIVE_GEAR: all_gear(); break;
    case GIVE_AEONS:
        MsDebugFullSummon();
        MsSetSaveParamAll();
        restore(joined() & ~before);
        break;
    case GIVE_ABILITIES: all_abilities(); break;
    case GIVE_KEYS: /* the Celestial Mirror, all crests and sigils, the Mark of Conquest */
        TkMsImportantSet(0xA003);
        for (i = 0xA023; i <= 0xA031; i++) {
            TkMsImportantSet(i);
        }
        break;
    case GIVE_PARTY:
        for (i = 0; i < SEYMOUR; i++) {
            join(i);
        }
        break;
    case GIVE_SEYMOUR: join(SEYMOUR); break;
    case GIVE_GRID:
        all_nodes();
        restore(before);
        break;
    case GIVE_BEST: best_gear(); break;
    case GIVE_SLOTS:
        for (i = 0; i < PLACES; i++) {
            SaveEquipment *e = &g_SaveData.equipment[i];
            int k;

            for (k = 0; e->occupied != 0 && k < 4; k++) {
                e->abilities[k] = e->abilities[k] != 0 ? e->abilities[k] : NO_ABILITY;
            }
            e->slots = e->occupied != 0 ? 4 : e->slots;
        }
        break;
    case GIVE_CAPTURES:
        for (i = 0; i < NkzGetMonsterListNum(); i++) {
            AddMonsterCapture(i, 10);
        }
        break;
    case GIVE_YOJIMBO: g_SaveData.party.yojimboCompatibility = 0xFF; break;
    case GIVE_LIGHTNING: /* the chest in the travel agency has a present for each bit */
        *script_byte(LIGHTNING_WON) = 0xFF;
        *(u16 *)script_byte(LIGHTNING_BEST) = 200;
        break;
    case GIVE_BLITZ: blitz(); break;
    case GIVE_PRIMERS:
        for (i = 0xA004; i <= 0xA01D; i++) {
            TkMsImportantSet(i);
        }
        break;
    default:
        for (i = 0; i < PARTY; i++) {
            PartySlot *p = MsGetSavePlayerPtr(i);

            if (i == PARTY - 1 && MsGetSavePlyJoin(i) == 0) { /* Seymour */
                continue;
            }
            switch (what) {
            case GIVE_HPMP: p->baseHp = 99999; p->baseMp = 9999; break;
            case GIVE_STATS: __builtin_memset(p->baseStats, 0xFF, sizeof p->baseStats); break;
            case GIVE_LEVELS: p->sphereLevels = 99; break;
            case GIVE_MODES: p->learnedModeMask |= i < PARTY - 1 ? 0xFFFFF : 0; break;
            }
        }
    }
    if (what == GIVE_HPMP || what == GIVE_STATS) {
        values_changed();
    }
    if (what == GIVE_HPMP) {
        restore(before | EVERYBODY);
    }
    if (what == GIVE_PARTY || what == GIVE_SEYMOUR) {
        MsSetSaveParamAll();
        restore(joined() & ~before);
        MsSaveEncountCheck();
    }
    host_log("cheat: %d done\n", what);
}

/* ---------------------------------------------------------------- the main loop */

/* The player walks, and no voice keeps the disc: some of them read a file. */
int port_walks(void) { return place() == 1 && port_free() && g_SgMenuPendingId == -1 && !TkSndIsStandbyVoice() && !TkSndIsReadVoice(); }

/* before each step of the main loop */
void port_cheat_step(void)
{
    /* what a battle takes: the others move the places of the items, read a file or change who fights */
    static const u8 at_once[] = { GIVE_LIFE, GIVE_HPMP, GIVE_STATS, GIVE_LEVELS, GIVE_MODES, GIVE_PRIMERS, GIVE_KEYS, GIVE_GIL };
    static int quiet, meant; /* "Win the Battle" waits, and this is the battle */
    int i, waits;

    gear_step();
    hold();
    if (!port_cheats_on || (s_waiting != 0 && !place())) {
        port_cheats_forget();
        s_winning = 0;
    }
    if (port_skipping) {
        return;
    }
    s_winning = s_winning && MsBattleCheck() != 0;
    if (MsBattleCheck() != 0) {
        meant = port_waits(GIVE_WIN);
    } else if (meant) { /* the last enemy fell by a hit before the next action began: not for another battle */
        take(GIVE_WIN);
        meant = 0;
    }
    if (on(CHEAT_OVERDRIVE) && MsBattleCheck() != 0) {
        fill(1);
    }
    waits = (s_waiting & ~(1u << GIVE_WIN)) != 0;
    for (i = 0; waits && place() == 2 && MsGetChrTop() != 0 && i < (int)sizeof at_once; i++) {
        if (take(at_once[i])) {
            give(at_once[i]);
        }
    }
    quiet = waits && port_walks() ? quiet + 1 : 0;
    for (i = 0; quiet > QUIET && i < GIVES; i++) {
        if (i != GIVE_WIN && take(i)) {
            give(i);
            quiet = 0; /* one after the other: some read a file */
        }
    }
}
