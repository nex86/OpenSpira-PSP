/* The cheats of the port's menu while playing, after those of OpenSpira's Windows version (GameCheats.cs, BattleCheats.cs, MenuKaizou.QuarterCost).
 * None of them is on by itself, and the game's code asks them only beside its own conditions (game/patches.py). Where the game has a way
 * for the effect already, an ability of equipment or a function of its developers, that one is used. */
#include "common.h"
#include "ffx/globals.h"
#include "ffx/funcs_battle.h"
#include "ffx/funcs_atel.h"
#include "ffx/funcs_menu.h"
#include "ffx/funcs_platform.h"
#include "ffx/atel_expansion.h"
#include "ffx/port_keys.h"

void host_log(const char *format, ...);
void MsSetWeaponName(SaveEquipment *r);
int MsDamageCheckDeath(int a, int b, int c, int d);
void MsSubHP(int a, BtlChr *c, int n, int x, int y, int flags, int z);

int port_cheat[CHEATS];
static int s_learn, s_gear, s_win;

enum { PARTY = 8, OURS = 18, FIRST_MONSTER = 0x14, LAST_MONSTER = 0x1B, BAD = 0x80 }; /* 0 to 7 the party, 8 to 17 the aeons */

/* ---------------------------------------------------------------- asked by the game's battles */

/* the damage of a hit, or the healing if it is negative; what: 0 HP, 1 MP, 2 the turn */
int port_cheat_damage(int target, int what, int damage)
{
    return port_cheat[CHEAT_LIFE] && target >= 0 && target < OURS && what == 0 && damage > 0 ? 0 : damage;
}

/* flags: of the game's table of states */
int port_cheat_safe(int target, int flags) { return port_cheat[CHEAT_LIFE] && target >= 0 && target < OURS && (flags & BAD) != 0; }

int port_cheat_on(int cheat, int id) { return port_cheat[cheat] && id >= 0 && id < OURS; }

/* the abilities of the equipment have just been put together */
void port_cheat_gear(int id, u16 *flags)
{
    if (id < 0 || id >= OURS) {
        return;
    }
    flags[0] |= port_cheat[CHEAT_FIRST] << BTL_AB0_FIRST_STRIKE;
    flags[1] |= port_cheat[CHEAT_AP3] << BTL_AB1_TRIPLE_AP | port_cheat[CHEAT_GIL] << BTL_AB1_GILLIONAIRE | port_cheat[CHEAT_THIEF] << BTL_AB1_MASTER_THIEF;
}

/* a member of the party who has not fought gets his share, too */
int port_cheat_share(int id) { return port_cheat[CHEAT_SHARE] && id < PARTY && MsGetSavePlyJoin(id) != 0; }

/* An action begins: the only moment at which the game itself lets anybody fall who was not hit (Regen on a zombie). */
void port_cheat_action(void)
{
    int i;

    if (!s_win) {
        return;
    }
    s_win = 0;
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

/* instead of MsSaveItemUse where an item is used up, not where it is sold: 0 = there was one */
int port_item_use(int item, int change)
{
    if (!port_cheat[CHEAT_ITEMS]) {
        return MsSaveItemUse(item, change);
    }
    return change > 0 || MsGetSaveItemNum(item) >= -change ? 0 : -1;
}

/* the items for an ability of a weapon */
int port_cost(int amount) { return port_cheat[CHEAT_QUARTER] ? (amount + 3) / 4 : amount; }

/* ---------------------------------------------------------------- once */

static void restore(void)
{
    int i;

    for (i = 0; i < OURS; i++) {
        PartySlot *p = MsGetSavePlayerPtr(i);

        if (MsGetSavePlyJoin(i) != 0) {
            p->hp = p->maxHp;
            p->mp = p->maxMp;
            p->recoveryBattles = 0;
            p->overdrive = p->overdriveMax;
        }
    }
    for (i = 0; MsBattleCheck() != 0 && MsGetChrTop() != 0 && i < OURS; i++) {
        BtlChr *c = MsGetChr(i);

        if (c->condition.bytes.death == 0 && c->params.maxHp > 0 && c->params.currentHp > 0) {
            c->params.currentHp = c->params.maxHp;
            c->params.currentMp = c->params.maxMp;
            c->params.overdrive = c->params.maxOverdrive;
        }
    }
}

/* every piece that the game hands out somewhere, unless there is one like it; some places stay free for what is found later */
static void all_gear(void)
{
    enum { TABLE = 0x1A, PLACES = 200, FREE = 20, KEY = 4 };
    ExcelTable *table;
    int size, i, n, k, used = 0, added = 0;

    GetCD()->f10(0xD);
    size = GetCD()->f14(TABLE);
    Sg_MemSetAlign(0x40);
    table = user_malloc(size, 5, "cheat", -1);
    if (table == 0) {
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
        SaveEquipment w, *to = 0;
        int abilities = 0;

        if (from->owner > 6) {
            continue;
        }
        __builtin_memset(&w, 0, sizeof w);
        w.occupied = 1;
        w.flags = from->flags;
        w.owner = from->owner;
        w.kind = from->kind;
        w.equippedBy = 0xFF;
        w.damageFormula = from->damageFormula;
        w.attackPower = from->attackPower;
        w.critBonus = from->critBonus;
        for (k = 0; k < 4; k++) {
            w.abilities[k] = from->abilities[k] != 0 ? from->abilities[k] : 0xFF;
            abilities += w.abilities[k] != 0xFF;
        }
        w.slots = from->slots > abilities ? from->slots : abilities;
        for (k = 0; k < PLACES; k++) {
            SaveEquipment *e = &g_SaveData.equipment[k];

            if (e->occupied == 0) {
                to = to != 0 ? to : e;
            } else if (e->owner == w.owner && e->kind == w.kind && e->attackPower == w.attackPower && !__builtin_memcmp(e->abilities, w.abilities, sizeof w.abilities)) {
                break;
            }
        }
        if (k == PLACES && to != 0) {
            MsSetWeaponName(&w);
            *to = w;
            used++;
            added++;
        }
    }
    user_free(table, 5);
    host_log("cheat: %d of %d pieces of equipment added, %d places used\n", added, n, used);
}

int port_give(int what)
{
    int i, battle = MsBattleCheck() != 0;

    if (!(AtelGetCtrlWork(0)->flags.u & 1) || AtelGetNowEventJumpId() == 0x17 /* the first screen */ || port_reset) {
        return -1;
    }
    if (what == GIVE_WIN) {
        s_win = battle;
        return battle ? 0 : -1;
    }
    if (what == GIVE_LIFE) {
        restore();
        return 0;
    }
    if (battle || ((what == GIVE_ABILITIES || what == GIVE_GEAR) && port_in_menu())) {
        return -1;
    }
    switch (what) {
    case GIVE_ITEMS: MsDebugFullItem(); break;
    case GIVE_GIL: MsDebugFullGill(); break;
    case GIVE_ABILITIES: s_learn = 1; break; /* these two read a file of the disc: only when the port's menu lets the game's threads run again */
    case GIVE_GEAR: s_gear = 1; break;
    case GIVE_AEONS: MsDebugFullSummon(); break;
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
            case GIVE_MODES: p->learnedModeMask |= 0xFFFFF; break;
            }
        }
    }
    if (what == GIVE_AEONS || what == GIVE_HPMP || what == GIVE_STATS) {
        MsSetSaveParamAll();
        restore();
    }
    host_log("cheat: %d\n", what);
    return 0;
}

/* before each step of the main loop */
void port_cheat_step(void)
{
    int i, battle = MsBattleCheck() != 0;

    if (s_learn) {
        s_learn = 0;
        MsDebugFullCommand();
        MsSetSaveParamAll();
    }
    if (s_gear) {
        s_gear = 0;
        all_gear();
    }
    if (!battle) {
        s_win = 0;
    }
    for (i = 0; battle && port_cheat[CHEAT_OVERDRIVE] && MsGetChrTop() != 0 && i < OURS; i++) {
        BtlChr *c = MsGetChr(i);

        if (c->condition.bytes.death == 0 && c->params.overdrive < c->params.maxOverdrive) {
            c->params.overdrive = c->params.maxOverdrive;
        }
    }
}
