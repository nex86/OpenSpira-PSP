/* Hotkeys, soft reset and boosters of the port. The PS2's game has none of them; as far as possible they use what it does have: its soft reset,
 * its developers' speed-up (g_SgExecFrames), its berserk command. Skipping scenes: port_skip.c, saving and loading anywhere: port_sphere.c, cheats:
 * port_cheats.c. */
#include "common.h"
#include "ffx/globals.h"
#include "ffx/yi_map.h"
#include "ffx/funcs_battle.h"
#include "ffx/funcs_atel.h"
#include "ffx/funcs_menu.h"
#include "ffx/funcs_platform.h"
#include "ffx/atel_expansion.h"
#include "ffx/port_keys.h"

void host_log(const char *format, ...);
u32 host_time_us(void);
void mc_step(void);
int mc_autosave(void *data);
int mc_autosaving(void);
extern int picture_wanted;
void picture_ask(void);
void port_save_pack(void *file);
void launcher_restart(void);        /* the whole program, straight into the game */
void *malloc(unsigned long size);
void free(void *p);
u8 AtelGetOverlayStatus(void);
void AtelResetForSoftReset(void);
int MsBattleGetNum(void);
int AtelGetHyoukaMenuEnable(void);   /* 1 = the main menu may open */
int TkSndIsStandbyVoice(void);
int TkSndIsReadVoice(void);
int Sg_GetPlayerPos(float *out);
extern s32 g_SgMenuPendingId;
extern s8 g_SgDispMode;

extern volatile int freecam_on;       /* src/freecam.c */
int freecam_switch(int on);
void freecam_step(void);

volatile int port_reset;
int boost_speed, boost_charge, boost_encounters, boost_auto, boost_map = 1;

enum { TITLE = 0x17 };

static EvGameState *field(void) { return AtelGetCtrlWork(0); }

static int window_open(void) /* a message window */
{
    int i;

    for (i = 0; i < 8; i++) {
        AtelMessageWindow *w = &g_AtelMesWinWorks[0][i];

        if (w->status == 1 || w->status == 2) {
            return 1;
        }
    }
    return 0;
}

/* the player walks: an event's scripts run, the character listens to the stick, nothing else goes on */
int port_free(void)
{
    EvGameState *g = field();

    return (g->flags.u & 3) == 3 && Sg_GetPlayer() != 0 && MsBattleCheck() == 0 && MovieIsActive() == 0 && g_SgDispMode == 0 && !window_open();
}

/* ---------------------------------------------------------------- soft reset */

/* The first screen begins with the maker's name when its script finds its variables as they are after the start; the PS2's soft reset leaves
 * them and comes to the screen's menu. A new or loaded game sets all of them. */
void port_reset_done(void)
{
    if (port_reset) {
        SaveData *r = TkGetSaveEventAddress();

        __builtin_memset(&r->eventVars, 0, sizeof r->eventVars);
        r->location.eventId = r->location.entry = r->location.map = r->location.mapParam = 0;
        port_reset = 0;
    }
}

static void reset_step(void)
{
    static int waited;
    EvGameState *g = field();
    int overlay = AtelGetOverlayStatus();

    if (!port_reset) {
        waited = 0;
        return;
    }
    /* in a battle MsBattleProcess ends it (TkCheckSoftWareReset); in the field without the original's look at the script's permission */
    if (MsBattleCheck() == 0 && (g->flags.u & 1) && !(g->flags.u & 0x83000000) && !(g->eventFlags.w & 2) && (overlay < 1 || overlay > 3)
        && AtelGetNowEventJumpId() != 0x15C && AtelGetNowEventJumpId() != 0x15D && g_SgMenuPendingId == -1) {
        host_log("soft reset\n");
        AtelResetForSoftReset();
    } else if (++waited == 300) { /* ten seconds: Blitzball, or a battle that does not come to its next turn */
        launcher_restart();
    }
}

/* ---------------------------------------------------------------- the autosave (save_mode=psp, src/mc.c) */

int port_autosave = 1, port_autosave_seconds = 300;
static int s_waited, s_quiet, s_shot, s_boss; /* seconds; steps in which it could save; steps since the picture was asked for; a boss was fought */

void port_autosave_later(void) { s_waited = s_boss = 0; }

/* the game marks them for the list of turns: "BOSS", "BOSS 1" to "BOSS 8" (the others are "MON A" to "MON H", or have a face) */
static int boss_there(void)
{
    int i;

    for (i = 0; MsGetChrTop() != 0 && i < 31; i++) {
        BtlChr *c = MsGetChr(i);

        if (c->chrNum != 0xFFFF && c->ctbListOn != 0 && (c->params.iconType == 0x15 || c->params.iconType == 0x16)) {
            return 1;
        }
    }
    return 0;
}

static void autosave_step(void)
{
    static u32 last;
    u32 now = host_time_us();
    SaveData *r = TkGetSaveEventAddress();
    void *file;

    if (now - last >= 1000000) {
        s_waited += now - last < 2000000; /* not the time in a menu */
        last = now;
        if (!s_boss && MsBattleGetStatus() != 0 && boss_there()) {
            s_boss = 1;
            host_log("autosave: after this boss\n");
        }
    }
    if (AtelGetNowEventJumpId() == TITLE) {
        s_waited = s_boss = 0;
    }
    if (!port_autosave || (s_waited < port_autosave_seconds && !s_boss)) {
        return;
    }
    /* a whole second in which the player walks and may open the main menu: no scene, battle, minigame or change of the room */
    if (!port_free() || AtelGetHyoukaMenuEnable() != 1 || g_SgMenuPendingId != -1 || port_reset || port_skipping || port_sphere_open()
        || TkSndIsStandbyVoice() || TkSndIsReadVoice()) {
        s_quiet = s_shot = 0;
        return;
    }
    if (++s_quiet < 30 || mc_autosaving()) {
        return;
    }
    if (s_shot++ == 0) {
        picture_ask();
    }
    if (picture_wanted && s_shot < 30) {
        return;
    }
    s_quiet = s_shot = 0;
    file = malloc(sizeof(SaveFile));
    if (file != 0) {
        /* it goes on where the player came into this room */
        __typeof__(r->resume) resume = r->resume;
        __typeof__(r->snapshot) snapshot = r->snapshot;

        r->resume.entry = AtelGetNowEventJumpIndex();
        r->resume.eventId = AtelGetNowEventJumpId();
        TkBackupEventJump(r);
        port_save_pack(file);
        r->resume = resume;
        r->snapshot = snapshot;
        if (mc_autosave(file) == 0) {
            host_log("autosave: room %d, %s\n", AtelGetNowEventJumpId(), s_boss ? "a boss is defeated" : "time");
            s_waited = s_boss = 0;
            return;
        }
        free(file);
    }
    s_waited = port_autosave_seconds > 30 ? port_autosave_seconds - 30 : 0; /* another time, a boss as soon as it can be */
}

/* ---------------------------------------------------------------- the menu */

void port_pad_seen(void)
{
    int i;

    for (i = 0; i > -2 && !port_skipping; i--) {
        TkControlerHist *h = Pad_GetFrame(0, 0, i);

        h->trig = h->trigR = h->rept = h->rept2 = 0;
    }
}

int port_title(void)
{
    int room = AtelGetNowEventJumpId();

    return room == TITLE || room == 0x15C || room == 0x15D;
}

int port_in_menu(void)
{
    return g_SgMenuPendingId != -1;
}

/* room, entrance, story, battle; where the player stands. 0 = no player */
int port_place(int *n, float *at)
{
    SaveData *r = TkGetSaveEventAddress();

    n[0] = r->location.eventId;
    n[1] = r->location.entry;
    n[2] = r->eventVars.fields.storyProgress;
    n[3] = MsBattleGetNum();
    return Sg_GetPlayer() != 0 && !Sg_GetPlayerPos(at);
}

/* ---------------------------------------------------------------- */

void port_step(void)
{
    int keys = pad_hotkeys(), skips;

    if (freecam_on ? (keys & KEY_FREECAM) || port_reset || !freecam_wanted
                   : (keys & KEY_FREECAM) && !port_reset && !port_in_menu() && MovieIsActive() == 0 && g_SgDispMode == 0 && AtelGetNowEventJumpId() != TITLE) {
        freecam_switch(!freecam_on);
        keys = 0;
    }
    if (freecam_on) {
        keys = 0;
    }
    freecam_step();
    mc_step();
    port_cheat_step();
    reset_step();
    skips = port_skip_step();
    if (!skips) {
        autosave_step();
        port_sphere_step(keys & KEY_SPHERE);
    }
    g_SgExecFrames = skips ? skips : MovieIsActive() || g_SgDispMode != 0 ? 1 : 1 << boost_speed;
}
