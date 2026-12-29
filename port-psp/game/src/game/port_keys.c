/* Hotkeys, soft reset and boosters of the port. The PS2's game has none of them; as far as possible they use what it does have: its soft reset,
 * its developers' speed-up (g_SgExecFrames), its message window, its berserk command. The rules for skipping a scene and for the Save Sphere are
 * those of OpenSpira's Windows version (GameWindow.SkipStep, SaveSphereAnywhere.cs). */
#include "common.h"
#include "ffx/globals.h"
#include "ffx/yi_map.h"
#include "ffx/funcs_battle.h"
#include "ffx/funcs_atel.h"
#include "ffx/funcs_menu.h"
#include "ffx/funcs_platform.h"
#include "ffx/atel_expansion.h"
#include "ffx/atel_movie.h"
#include "ffx/movie_work.h"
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
void launcher_skip_picture(void);
void snd_quiet(int on);
void *malloc(unsigned long size);
void free(void *p);
u8 AtelGetOverlayStatus(void);
void AtelResetForSoftReset(void);
int MovieGetTotalFrames(void);
void TOSetWindowRGBA(s32 id, u8 r, u8 g, u8 b, u8 a);
void TOSetSelectMessageWindow(int id, int cursor, int cancelCursor, int requiredChoices);
u8 *TOGetTableKind2Data(int id);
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

volatile int port_reset, port_skipping;
int boost_speed, boost_charge, boost_encounters, boost_auto, boost_map = 1;

enum { TITLE = 0x17, SKIP_STEPS = 6 };

static EvGameState *field(void) { return AtelGetCtrlWork(0); }

/* a message window that is open; choice: only one with something to choose */
static int window_open(int choice)
{
    int i;

    for (i = 0; i < 8; i++) {
        AtelMessageWindow *w = &g_AtelMesWinWorks[0][i];

        if ((w->status == 1 || w->status == 2) && (!choice || (w->flags & 0x42) != 0)) {
            return 1;
        }
    }
    return 0;
}

/* the player walks: an event's scripts run, the character listens to the stick, nothing else goes on */
int port_free(void)
{
    EvGameState *g = field();

    return (g->flags.u & 3) == 3 && Sg_GetPlayer() != 0 && MsBattleCheck() == 0 && MovieIsActive() == 0 && g_SgDispMode == 0 && !window_open(0);
}

/* The hotkeys may read files now: a voice that waits for its scene keeps the disc, and the game does not read past it (as in its soft reset). */
static int may_read(void)
{
    if (!port_free()) {
        return 0;
    }
    if (TkSndIsStandbyVoice() || TkSndIsReadVoice()) {
        SndSepPlaySimple(0x80000003);
        return 0;
    }
    return 1;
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

/* ---------------------------------------------------------------- skip */

static int s_steps;

static const char *skip_end(void)
{
    if (MsBattleCheck() != 0) {
        return "battle";
    }
    if (window_open(1)) {
        return "a choice";
    }
    if (g_SgMenuPendingId != -1) {
        return "a menu";
    }
    if (port_free()) {
        return "the player's control";
    }
    if (AtelGetNowEventJumpId() == TITLE && MovieIsActive() == 0) {
        return "the title";
    }
    return s_steps > 30 * 60 * 20 / SKIP_STEPS ? "20 minutes" : 0;
}

static void skip_step(int asked)
{
    const char *why;

    if (!port_skipping) {
        if (!asked || !(field()->flags.u & 1) || skip_end() != 0) {
            return;
        }
        s_steps = 0;
        host_log("skip: room %d, %s\n", AtelGetNowEventJumpId(), MovieIsActive() ? "movie" : "scene");
        snd_quiet(1);
        SndStopStream();
        launcher_skip_picture();
        port_skipping = 1;
        return;
    }
    s_steps++;
    why = asked ? "the player" : skip_end();
    if (why != 0) {
        port_skipping = 0;
        SndStopStream();
        snd_quiet(0);
        host_log("skip: ended by %s after %d steps, room %d\n", why, s_steps * SKIP_STEPS, AtelGetNowEventJumpId());
    }
}

/* the scripts wait for a picture of the movie */
int port_movie_picture(int number)
{
    int last = port_skipping && g_MovieReady != 0 ? MovieGetTotalFrames() : 0;

    return last > 0 && last < 0xFFFF && last > number ? last : number;
}

/* the buttons of a step while a scene is skipped: X, let go in between, where a text waits for it */
int port_skip_buttons(void)
{
    static int turn;

    turn ^= 1;
    return turn && window_open(0) ? 0x40 : 0;
}

/* ---------------------------------------------------------------- a saved game, from the field */

static int s_loading;

static void load_step(int asked)
{
    static u16 entry, id;
    SaveData *r = TkGetSaveEventAddress();

    if (s_loading) { /* the list was open during the last step */
        s_loading = 0;
        if (r->resume.eventId != 0xFFFF) {
            host_log("load: to room %d\n", r->resume.eventId);
            SndMusicVolumeFadeOut(AtelGetMusicNumber(), 30);
            AtelRegistMusicNumber(-1);
            AtelSetEventJump2(-1, 0, 0);
        } else {
            r->resume.entry = entry;
            r->resume.eventId = id;
        }
    } else if (asked && may_read()) {
        entry = r->resume.entry;
        id = r->resume.eventId;
        r->resume.eventId = 0xFFFF; /* a save has a room there */
        s_loading = 1;
        Sg_MenuSetReserve(0x100000);
    }
}

/* ---------------------------------------------------------------- the Save Sphere */

enum { SAVE, AIRSHIP, BLITZBALL, CANCEL, WINDOW = 7, ROOM = 67 /* bsil0600: its sphere has all the texts */ };
static int s_sphere, s_members; /* 0 closed, 1 the choice, 2 a note */
static u8 s_acts[4], s_text[3][2][400]; /* choice, note; English setting off and on */

static void sphere_text(int slot, const AtelEventHeader *ev, int number)
{
    const int at[2] = { ev->textOffset, ev->alternateTextOffset != 0 ? ev->alternateTextOffset : ev->textOffset };
    int k, i;

    for (k = 0; k < 2; k++) {
        const u8 *from = (u8 *)AtelGetTextEntryString((AtelTextEntry *)((u8 *)ev + at[k]), number);

        for (i = 0; i < (int)sizeof s_text[0][0] - 1 && from[i] != 0; i++) {
            s_text[slot][k][i] = from[i];
        }
        s_text[slot][k][i] = 0;
    }
}

static void sphere_window(int slot, int options, int flags)
{
    AtelMessageWindow *w = AtelGetMesWinWork(WINDOW);

    w->message = (char *)s_text[slot][0];
    w->alternateMessage = (char *)s_text[slot][1];
    w->options = options;
    w->x = 256;
    w->y = 208;
    w->alignment = 4;
    w->mode = 0;
    w->messageType = 0;
    w->col.w = 0x50000080;
    w->initialChoice = 0;
    w->cancelChoice = (options >> 8) - 1;
    w->status = 1;
    w->requiredChoices = 1;
    w->flags = flags = AtelSetUpMesWin(w, flags);
    TOInitMessageWindow(WINDOW);
    TOSetWindowRGBA(WINDOW, w->col.c[2], w->col.c[1], w->col.c[0], w->col.c[3]);
    TOSetMessageWindowType(WINDOW, w->mode, w->messageType | w->extraTypeFlags);
    TOSetMessageAuto(WINDOW, (u8 *)w->message, (u8 *)w->alternateMessage);
    TOSetMessageWindowPosition(WINDOW, w->alignment, w->x, w->y);
    TOSetMessageWindowPriority(WINDOW, WINDOW);
    TOSetMessageWindowFocus(WINDOW);
    if (flags & 2) {
        TOSetSelectMessageWindow(WINDOW, w->initialChoice, w->cancelChoice, w->requiredChoices);
    }
    TOOpenMessageWindow(WINDOW);
}

/* the choice that the sphere's own script makes by the story and the map */
static int sphere_kind(int story, int map)
{
    static const u8 kinds[][5] = { /* text, rows */
        { 41, SAVE, CANCEL }, { 44, SAVE, BLITZBALL, CANCEL }, { 46, SAVE, CANCEL }, { 48, SAVE, AIRSHIP, BLITZBALL, CANCEL },
        { 49, SAVE, BLITZBALL, CANCEL }, { 50, SAVE, AIRSHIP, CANCEL } };
    int k = 0;

    if (story >= 2875) {
        k = map >= 380 && map <= 401 ? 4 : map >= 580 && map <= 589 ? 5 : 3;
    } else if (story >= 2400) {
        k = map >= 485 && map <= 522 ? 2 : 1;
    } else if (story >= 1530 && story <= 2385) {
        k = 2;
    } else if (story >= 730 && story < 1530) {
        k = 1;
    }
    __builtin_memcpy(s_acts, &kinds[k][1], 4);
    return kinds[k][0];
}

static void sphere_open(void)
{
    SaveData *r = TkGetSaveEventAddress();
    int size = TkCdSize(0xC, ROOM * 0x12), number, i, options;
    AtelEventHeader *ev = malloc(size + 0x840);
    u8 *place;
    ScrBlobQ *script;
    ActorHdr *first;

    if (ev == 0) {
        host_log("save sphere: no memory for %d bytes\n", size);
        SndSepPlaySimple(0x80000003);
        return;
    }
    place = (u8 *)ev;
    ev = (AtelEventHeader *)(((uptr)place + 63) & ~63);
    TkCdRead(0xC, ROOM * 0x12, ev);
    number = sphere_kind(r->eventVars.fields.storyProgress, r->location.map);
    options = AtelGetTextEntryOptions((AtelTextEntry *)((u8 *)ev + ev->textOffset), number);
    sphere_text(0, ev, number);
    sphere_text(1, ev, 45); /* not enough players for Blitzball */
    /* the players that the team has: element 5 of the sixth variable, in the part of the save that belongs to the scripts */
    script = (ScrBlobQ *)((u8 *)ev + ev->scriptOffset);
    first = (ActorHdr *)((u8 *)script + script->actorOffsets[0]);
    s_members = 6;
    if (first->varDescriptorCount > 5) {
        u32 v = ((u32 *)((u8 *)script + first->varDescriptorsOffset))[5];
        u8 *at = r->eventVars.bytes + (v & 0xFFFFFF);

        switch (v >> 28) {
        case 0: case 1: s_members = at[5]; break;
        case 2: case 3: s_members = ((u16 *)at)[5]; break;
        case 4: case 5: s_members = ((s32 *)at)[5]; break;
        }
    }
    free(place);
    r->resume.entry = AtelGetNowEventJumpIndex(); /* where a save goes on: here, not beside a sphere */
    r->resume.eventId = AtelGetNowEventJumpId();
    TkBackupEventJump(r);
    SndSepPlaySimple(0x80000032);
    for (i = 0; i < 18; i++) {
        PartySlot *p = MsGetSavePlayerPtr(i);

        p->recoveryBattles = 0;
        p->hp = (u32)p->hp > (u32)p->maxHp ? p->hp : p->maxHp;
        p->mp = (u32)p->mp > (u32)p->maxMp ? p->mp : p->maxMp;
    }
    AtelUcOff();
    sphere_window(0, options, 2);
    s_sphere = 1;
    host_log("save sphere: text %d, options %x, %d players\n", number, options, s_members);
}

static void sphere_jump(int room, int entry)
{
    SndSepPlaySimple(0x80000048);
    AtelSetMapFadeFrames(15);
    AtelSetMapFadeType(0);
    AtelSetEventJump2(room, entry, 1);
    AtelSetMapFadeFrames(0);
}

static void sphere_step(int asked)
{
    AtelMessageWindow *w = &g_AtelMesWinWorks[0][WINDOW];
    int story, act;

    if (s_sphere == 0) {
        if (asked && may_read()) {
            sphere_open();
        }
        return;
    }
    if (w->status == 0 && s_sphere != 0 && TOGetWindowStatus(WINDOW) == 0) { /* the room was left, or another part closed it */
        s_sphere = 0;
        AtelUcOn();
        return;
    }
    if (w->status != 2 || TOGetMessageStatus(WINDOW) != 3) {
        return;
    }
    if (s_sphere == 2) {
        AtelCloseMesWinWork(WINDOW);
        return;
    }
    if (TOGetTableKind(WINDOW) != 2) {
        return;
    }
    act = TOGetTableKind2Byte7(WINDOW) > 0 ? *TOGetTableKind2Data(WINDOW) : 3;
    act = act < 4 ? s_acts[act] : CANCEL;
    AtelCloseMesWinWork(WINDOW);
    story = TkGetSaveEventAddress()->eventVars.fields.storyProgress;
    host_log("save sphere: choice %d\n", act);
    if (act == BLITZBALL && s_members < 6) {
        sphere_window(1, 0, 0);
        s_sphere = 2;
        return;
    }
    s_sphere = 0;
    AtelUcOn();
    if (act == SAVE) {
        Sg_MenuSetReserve(0x200000);
    } else if (act == BLITZBALL) {
        sphere_jump(347, 0);
    } else if (act == AIRSHIP) {
        SndMusicVolumeFadeOut(AtelGetMusicNumber(), 60);
        AtelRegistMusicNumber(-1);
        sphere_jump(story > 3120 ? 374 : story == 2970 ? 255 : 194, 1);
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
    if (!port_free() || AtelGetHyoukaMenuEnable() != 1 || g_SgMenuPendingId != -1 || port_reset || port_skipping || s_loading || s_sphere != 0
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

/* ---------------------------------------------------------------- boosters */

void port_turn(void)
{
    int i;

    if (!boost_charge) {
        return;
    }
    for (i = 0; i < 18; i++) {
        BtlChr *c = MsGetChr(i);

        if (c->condition.bytes.death == 0 && c->params.maxHp > 0 && c->params.currentHp > 0) {
            c->params.currentHp = c->params.maxHp;
            c->params.currentMp = c->params.maxMp;
            c->params.overdrive = c->params.maxOverdrive;
        }
    }
}

void port_pad_seen(void)
{
    int i;

    for (i = 0; i > -2 && !port_skipping; i--) {
        TkControlerHist *h = Pad_GetFrame(0, 0, i);

        h->trig = h->trigR = h->rept = h->rept2 = 0;
    }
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
    int keys = pad_hotkeys();

    if (freecam_on ? (keys & KEY_FREECAM) || port_reset || !pad_keys_on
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
    skip_step(keys & KEY_SKIP);
    if (!port_skipping) {
        autosave_step();
        load_step(keys & KEY_LOAD);
        sphere_step(keys & KEY_SPHERE);
    }
    g_SgExecFrames = port_skipping ? SKIP_STEPS : MovieIsActive() || g_SgDispMode != 0 ? 1 : 1 << boost_speed;
}
