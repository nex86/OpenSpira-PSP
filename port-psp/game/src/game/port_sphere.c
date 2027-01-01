/* Saving and loading where the player is, and loading at the save spheres.
 *
 * A save sphere asks with a choice of the scripts, which begins with "Save". It gets "Load" above that. The script never hears of it: it is told that the player chose
 * "Cancel".
 *
 * L + Select does anywhere in the field what a sphere does: sound, healing, the choice that its script makes by the story and the map, and its two journeys.
 * The same in the ports for PS2 and Xbox. */
#include "common.h"
#include "ffx/port_keys.h"
#include "ffx/globals.h"
#include "ffx/funcs_battle.h"
#include "ffx/funcs_atel.h"
#include "ffx/funcs_menu.h"
#include "ffx/funcs_platform.h"
#include "ffx/funcs_misc.h"
#include "ffx/chr_cmd.h"
#include "ffx/menu_popup.h"
#include "ffx/menu_screens.h"
#include "ffx/menu_queue.h"
#include "ffx/menu_work_addr.h"
#include "ffx/atel_misc_ext.h"
#include "ffx/atel_chr_cmd.h"
#include "ffx/atel_actor_table.h"
#include "ffx/atel_expansion.h"
#include "ffx/atel_rumble.h"
#include "ffx/particle_tables.h"
#include "ffx/op_pad.h"

u8 *TOGetTableKind2Data(int i);
void host_log(const char *format, ...);
void *malloc(unsigned long size);
void free(void *p);
int Native_006a_MsgOpen(Actor *a, AtelOpState *op, ScriptCtx *ctx);

enum { ANCHOR_CENTER = 4 };                      /* of meswin_main.c */
enum { WINDOW = TO_MESSAGE_SLOTS - 1, WAITS = 90 /* steps */, BLACK = 10, TEXT_BYTES = 0x80 };

static s8 s_asked;                              /* by the buttons */
static u32 s_since;                             /* steps */
static volatile s8 s_read;                      /* a button has answered the note */
static s8 s_open, s_loads;
static s8 s_jumps;                              /* steps until the loaded game begins */
static struct {                                 /* its place: the script of the sphere goes on until then */
    AtelEventSnapshot snapshot;
    u16 entry, eventId;
} s_place;
static s8 s_cancel[TO_MESSAGE_SLOTS];           /* of the script, for windows that got a "Load". -1: others */
static u8 s_text[2][TEXT_BYTES];

/* Each sample of the first controller. */
void port_sphere_pad(const TkControlerHist *pad)
{
    if (pad->trig & (OP_PAD_CIRCLE | OP_PAD_CROSS)) {
        s_read = 1;
    }
}

int port_sphere_open(void) { return s_open != 0 || s_jumps != 0 || s_asked != 0; }

/* ---- the choice of a save sphere */

/* The codes of a choice: a line begins with 10 3n for the answer n, 03 ends it. */
static int with_load(const u8 *from, u8 *to)
{
    /* "Save", "Speichern." and the Japanese word, each with the end of its line; then what stands above it */
    static const struct {
        u8 length, save[11], load[8];
    } words[] = {
        { 5, { 0x62, 0x70, 0x85, 0x74, 0x03 }, { 0x5B, 0x7E, 0x70, 0x73, 0x03 } },
        { 11, { 0x62, 0x7F, 0x74, 0x78, 0x72, 0x77, 0x74, 0x81, 0x7D, 0x48, 0x03 }, { 0x5B, 0x70, 0x73, 0x74, 0x7D, 0x48, 0x03 } },
        { 4, { 0xC9, 0x3C, 0xE4, 0x03 }, { 0xFB, 0x3C, 0xD7, 0x03 } },
    };
    int word, i;

    if (from == 0 || from[0] != 0x09 || from[1] != 0x30 || from[2] != 0x10 || from[3] != 0x30) {
        return 0;
    }
    for (word = 0; memcmp(from + 4, words[word].save, words[word].length) != 0;) {
        if (++word == sizeof(words) / sizeof(words[0])) {
            return 0;
        }
    }
    memcpy(to, from, 4);
    to += 4;
    for (i = 0; words[word].load[i] != 0; i++) {
        *to++ = words[word].load[i];
    }
    for (i = 2; i < TEXT_BYTES - 16; i++) {
        *to++ = from[i] + (i > 2 && from[i - 1] == 0x10 && (i == 3 || from[i - 2] == 0x03));
        if (from[i] == 0) {
            return 1;
        }
    }
    return 0;
}

/* A script opens a window. */
void port_sphere_choice(int id, AtelMessageWindow *w, int flags)
{
    int first, other;

    id &= TO_MESSAGE_SLOTS - 1;
    s_cancel[id] = -1;
    if (!(flags & ATEL_MSG_CHOICE) || w->options >> 8 < 2) {
        return;
    }
    first = with_load((u8 *)w->message, s_text[0]);
    other = with_load((u8 *)w->alternateMessage, s_text[1]);
    if (!first && !other) {
        return;
    }
    s_cancel[id] = w->cancelChoice >= 0 ? w->cancelChoice : (w->options >> 8) - 1;
    w->message = first ? (char *)s_text[0] : w->message;
    w->alternateMessage = other ? (char *)s_text[1] : w->alternateMessage;
    w->options += 0x100;
    w->initialChoice = (w->initialChoice < 0 ? 0 : w->initialChoice) + 1;
    w->cancelChoice = s_cancel[id] + 1;
}

/* The player has chosen. Returns what the script hears. */
int port_sphere_chosen(int id, int choice)
{
    id &= TO_MESSAGE_SLOTS - 1;
    if (s_cancel[id] < 0 || choice < 0) {
        return choice;
    }
    if (choice == 0) {
        host_log("load at a save sphere\n");
        s_loads = 1;
        Sg_MenuSetReserve(TK_MENU_MODE_LOAD);
        return s_cancel[id];
    }
    return choice - 1;
}

/* ---- L + Select */

/* The texts are those of the sphere in room 67. */
enum { SAVE, AIRSHIP, BLITZBALL, CANCEL };
enum { FEW_PLAYERS = 45, SPHERE_ROOM = 67, ROOM_FILES = 0x12, EVENT_GROUP = 0xC, BLITZ_ROOM = 347, TEAM = 6 };
enum { SOUND_SPHERE = 0x80000032, SOUND_JOURNEY = 0x80000048, SOUND_NOT = 0x80000003 };
static u8 *s_file;                               /* only while its texts are copied */
#define SPHERE_FILE s_file
#ifdef FFX_TARGET_JP_INTL
enum { SPHERE_TEXT = -1 };                      /* this disc has one text less in front of them */
#else
enum { SPHERE_TEXT = 0 };
#endif

static u8 s_sphere_text[2][2][0x100];            /* choice and note; Japanese and English */
static const u8 *s_actions;
static s8 s_players;                            /* of the Besaid Aurochs */

static const u8 *sphere_kind(int story, int map)
{
    static const u8 kinds[][5] = {              /* the text, what its lines do */
        { 41, SAVE, CANCEL }, { 44, SAVE, BLITZBALL, CANCEL }, { 46, SAVE, CANCEL }, { 48, SAVE, AIRSHIP, BLITZBALL, CANCEL },
        { 49, SAVE, BLITZBALL, CANCEL }, { 50, SAVE, AIRSHIP, CANCEL }
    };
    int kind = 0;

    if (story >= 2875) {
        kind = map >= 380 && map <= 401 ? 4 : map >= 580 && map <= 589 ? 5 : 3;
    } else if (story >= 2400) {
        kind = map >= 485 && map <= 522 ? 2 : 1;
    } else if (story >= 1530 && story <= 2385) {
        kind = 2;
    } else if (story >= 730 && story < 1530) {
        kind = 1;
    }
    return kinds[kind];
}

static void sphere_text(int which, int number)
{
    AtelEventHeader *event = (AtelEventHeader *)SPHERE_FILE;
    int i;

    for (i = 0; i < 2; i++) {
        int at = i == 1 && event->alternateTextOffset != 0 ? event->alternateTextOffset : event->textOffset;

        strncpy((char *)s_sphere_text[which][i], AtelGetTextEntryString((AtelTextEntry *)(SPHERE_FILE + at), number + SPHERE_TEXT),
                sizeof(s_sphere_text[which][i]) - 1);
    }
}

/* An element of the sixth variable of the script. */
static int team_players(void)
{
    ScrBlobQ *script = (ScrBlobQ *)(SPHERE_FILE + ((AtelEventHeader *)SPHERE_FILE)->scriptOffset);
    ActorHdr *first = (ActorHdr *)((u8 *)script + script->actorOffsets[0]);
    u32 variable;
    u8 *at;

    if (first->varDescriptorCount <= 5) {
        return TEAM;
    }
    variable = ((u32 *)((u8 *)script + first->varDescriptorsOffset))[5];
    at = g_SaveData.eventVars.bytes + (variable & 0xFFFFFF);
    switch (variable >> 28) {
    case 0:
    case 1:
        return at[5];
    case 2:
    case 3:
        return ((u16 *)at)[5];
    case 4:
    case 5:
        return ((s32 *)at)[5];
    }
    return TEAM;
}

static void open_window(int which, int options, int flags)
{
    AtelMessageWindow *w = AtelGetMesWinWork(WINDOW);
    ScriptCtx stack;

    memset(&stack, 0, sizeof(stack));
    memset(w, 0, sizeof(*w));
    w->message = (char *)s_sphere_text[which][0];
    w->alternateMessage = (char *)s_sphere_text[which][1];
    w->options = options;
    w->col.w = 0x50000080;
    w->alignment = ANCHOR_CENTER;
    w->x = MENU_SCREEN_W / 2;
    w->y = MENU_SCREEN_H / 2;
    w->cancelChoice = (options >> 8) - 1;
    AtelPushStackInteger(0, &stack, WINDOW);
    AtelPushStackInteger(0, &stack, flags);
    Native_006a_MsgOpen(0, 0, &stack);
    s_open = which + 1;
}

static void open_choice(void)
{
    int lines, i;
    u8 *memory = malloc(TkCdSize(EVENT_GROUP, SPHERE_ROOM * ROOM_FILES) + 0x840);

    if (memory == 0) {
        host_log("save sphere: no memory\n");
        SndSepPlaySimple(SOUND_NOT);
        return;
    }
    s_file = (u8 *)(((uptr)memory + 63) & ~63);
    s_actions = sphere_kind(g_SaveData.eventVars.fields.storyProgress, g_SaveData.location.map);
    TkCdRead(EVENT_GROUP, SPHERE_ROOM * ROOM_FILES, SPHERE_FILE);
    sphere_text(0, *s_actions);
    sphere_text(1, FEW_PLAYERS);
    s_players = team_players();
    free(memory);
    for (lines = 1; s_actions[lines] != CANCEL; lines++) {
    }
    s_actions++;
    /* a save goes on where the player came into this room */
    g_SaveData.resume.entry = AtelGetNowEventJumpIndex();
    g_SaveData.resume.eventId = AtelGetNowEventJumpId();
    TkBackupEventJump(&g_SaveData);
    SndSepPlaySimple(SOUND_SPHERE);
    for (i = 0; i < 18; i++) {
        PartySlot *one = MsGetSavePlayerPtr(i);

        one->recoveryBattles = 0;
        one->hp = (u32)one->hp > (u32)one->maxHp ? one->hp : one->maxHp;
        one->mp = (u32)one->mp > (u32)one->maxMp ? one->mp : one->maxMp;
    }
    AtelUcOff();
    host_log("save sphere: text %d, %d players\n", s_actions[-1], s_players);
    open_window(0, lines << 8, ATEL_MSG_CHOICE);
}

static void journey(int room, int entry)
{
    SndSepPlaySimple(SOUND_JOURNEY);
    AtelSetMapFadeFrames(15);
    AtelSetMapFadeType(0);
    AtelSetEventJump2(room, entry, 1);
    AtelSetMapFadeFrames(0);
}

static void step_choice(void)
{
    AtelMessageWindow *w = AtelGetMesWinWork(WINDOW);
    int story = g_SaveData.eventVars.fields.storyProgress;
    int note = s_open == 2;
    int action = CANCEL;

    if (w->status == TO_MSG_OPENING) {
        return;
    }
    if (w->status == TO_MSG_OPEN) {
        if (TOGetMessageStatus(WINDOW) != TO_MSG_DONE) {
            s_read = 0;
        }
        if (TOGetMessageStatus(WINDOW) != TO_MSG_DONE || (note ? !s_read : TOGetTableKind(WINDOW) != TO_INPUT_DONE)) {
            return;
        }
        if (!note && TOGetTableKind2Byte7(WINDOW) > 0) {
            action = s_actions[port_sphere_chosen(WINDOW, TOGetTableKind2Data(WINDOW)[0]) & 3];
        }
        AtelCloseMesWinWork(WINDOW);
    }
    if (action == BLITZBALL && s_players < TEAM) {
        open_window(1, 0, 0);
        return;
    }
    s_open = 0;
    AtelUcOn();
    if (action == SAVE) {
        Sg_MenuSetReserve(TK_MENU_MODE_SAVE);
    } else if (action == BLITZBALL) {
        journey(BLITZ_ROOM, 0);
    } else if (action == AIRSHIP) {
        SndMusicVolumeFadeOut(AtelGetMusicNumber(), 60);
        AtelRegistMusicNumber(-1);
        journey(story > 3120 ? 374 : story == 2970 ? 255 : 194, 1);
    }
}

/* ---- opening and closing */

/* The title goes on in this way after a save has been loaded. */
static void jump(void)
{
    EvGameState *before = AtelChangeCurrentCtrl(ATEL_EVENT_CTRL);

    g_SaveData.snapshot = s_place.snapshot;
    g_SaveData.resume.entry = s_place.entry;
    g_SaveData.resume.eventId = s_place.eventId;
    SndMusicVolumeFadeOut(AtelGetMusicNumber(), 30);
    AtelRegistMusicNumber(-1);
    AtelSetEventJump2(-1, 0, 0);
    AtelSetCurrentCtrl(before);
}

/* Before each step of the main loop; asked: by the buttons. */
void port_sphere_step(int asked)
{
    EvGameState *before;

    if (asked) {
        s_asked = 1;
        s_since = 0;
    }

    if (s_jumps != 0) {
        Yn_GuideMapSetDispProg(0);
        if (--s_jumps == 0) {
            jump();
        }
        s_asked = 0;
        return;
    }

    if (s_open) {
        before = AtelChangeCurrentCtrl(ATEL_EVENT_CTRL);
        step_choice();
        AtelSetCurrentCtrl(before);
    }
    if (s_asked == 0) {
        return;
    }
    if (port_walks()) {
        s_asked = 0;
        before = AtelChangeCurrentCtrl(ATEL_EVENT_CTRL);
        open_choice();
        AtelSetCurrentCtrl(before);
    } else if (++s_since > WAITS) {
        s_asked = 0;
    }
}

/* After a load the picture gets black and the window of the choice closes before the disc is read: the last one stays on the screen until the new place is
 * there. */
void port_sphere_menu_closed(void)
{
    if (s_loads && g_TkMenuSaveLoadDoneFlag != 0) {
        port_cheats_forget();
        Sg_FadeOut(1);
        s_jumps = BLACK;
        s_place.snapshot = g_SaveData.snapshot;
        s_place.entry = g_SaveData.resume.entry;
        s_place.eventId = g_SaveData.resume.eventId;
        s_open = 0;
    }
    s_loads = 0;
    s_asked = 0;
}
