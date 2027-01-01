/* Skipping a scene, played by the engine or as a movie.
 *
 * Start in a scene shows "(Hold Triangle to skip)" in the corner. Triangle held for two seconds skips it, Start again takes the words
 * away and does what it does in the game: pause. While they are there the game gets neither of the two buttons.
 *
 * Skipping does not jump: the scripts run on in silence behind a black picture, six steps for each picture, without
 * waiting for voices and movies, and texts are clicked away. So everything that a scene sets is set. It ends where the
 * player has something to do. The same in the ports for PS2 and Xbox. */
#include "common.h"
#include "ffx/port_keys.h"
#include "ffx/globals.h"
#include "ffx/funcs_battle.h"
#include "ffx/funcs_atel.h"
#include "ffx/funcs_menu.h"
#include "ffx/funcs_platform.h"
#include "ffx/funcs_misc.h"
#include "ffx/atel_ids.h"
#include "ffx/atel_expansion.h"
#include "ffx/atel_movie.h"
#include "ffx/menu_layout.h"
#include "ffx/menu_popup.h"
#include "ffx/menu_screens.h"
#include "ffx/menu_queue.h"
#include "ffx/chr_cmd.h"
#include "ffx/particle_tables.h"
#include "ffx/yi_map.h"
#include "ffx/op_pad.h"

void *TOGetFreeBuffAdrs(void);
int MovieGetTotalFrames(void);
void SndStartStream(void);

void host_log(const char *format, ...);
u32 host_time_us(void);
void snd_quiet(int on);
void launcher_skip_picture(void);
void SndStopStream(void);
extern s8 g_SgDispMode;

enum { TITLE = 0x17, LOGOS = 0x15C, LOGOS_2 = 0x15D, BLITZBALL = 62 };
enum { DRIVER_WAITS = 15 /* pictures */, SKIP_STEPS = 6, SKIP_MOST = 30 * 60 * 20, SECOND = 1000000, HOLD = 2 * SECOND, SHOWN = 5 * SECOND };
/* the same on every disc: only cross and circle are exchanged in the west */
enum { HOLDS = OP_PAD_TRIANGLE, HOLD_SIGN = MENU_SHAPE_PAD_TRIANGLE };

volatile int port_skipping;
static volatile s8 s_scene, s_ask, s_text;      /* a scene that can be skipped; the player wants or stops it; a text waits */
static u32 s_shown, s_held;                     /* since when, us; 0: not. The controller comes once or twice in a step: no use to count that */
static u32 s_seconds;                           /* for how long the words stay */
static u16 s_hidden;                            /* buttons that the game does not get until they are up again */
static int s_busy, s_steps, s_played;                   /* s_played: steps until a script counts as one that does not read buttons */

void SndSqsAllVoiceTerminate(void);

/* A minigame reads the buttons itself all the time. 0x46 and 0x4D are left out: ordinary scenes have them, too. */
void port_skip_native(u32 native)
{
    if ((native >= 0x44 && native <= 0x53 && native != 0x46 && native != 0x47 && native != 0x4D) || (native >= 0x24F && native <= 0x252)) {
        if (s_played == 0) {
            host_log("a script reads the buttons: %x\n", native);
        }
        s_played = 60;
    }
}

static void mask(TkControlerHist *pad, int buttons)
{
    pad->held &= ~buttons;
    pad->trig &= ~buttons;
    pad->trigR &= ~buttons;
    pad->rept &= ~buttons;
    pad->rept2 &= ~buttons;
    pad->buttonsStick &= ~buttons;
}

/* Each sample of the first controller. While a scene is skipped the buttons are those of port_skip_buttons(), and Start is port_skip_stop(). */
void port_skip_pad(TkControlerHist *pad)
{
    u32 now = host_time_us() | 1;
    int held = pad->held, start = pad->trig & held & OP_PAD_START && !(held & OP_PAD_L1);

    if (port_skipping) {
        s_shown = s_held = 0;
        s_hidden = 0xFFFF;                      /* what is held when it ends */
        return;
    }
    s_hidden &= held;
    if (!s_scene || g_SgMenuPendingId != -1) {
        s_shown = s_held = 0;
    } else if (start && s_shown == 0) {
        s_shown = now;
        s_seconds = SHOWN;
        s_hidden |= OP_PAD_START;
    } else if (start) {
        s_shown = s_held = 0;
    }
    if (s_shown != 0) {
        s_hidden |= held & (OP_PAD_START | HOLDS);
        if (!(held & HOLDS)) {
            s_held = 0;
        } else {
            s_held = s_held != 0 ? s_held : now;
            s_shown = now;                      /* a second more after it was let go */
            s_seconds = SECOND;
        }
        if (s_held != 0 && now - s_held >= HOLD) {
            s_ask = 1;
            s_shown = s_held = 0;
        } else if (now - s_shown > s_seconds) {
            s_shown = 0;
        }
        mask(pad, OP_PAD_START | HOLDS);
    }
    mask(pad, s_hidden);
}

/* The PSP's buttons of a step while a scene is skipped (src/pad.c): the one that confirms, let go in between, where a text waits for it. */
int port_skip_buttons(void)
{
    static int turn;

    turn ^= 1;
#ifdef FFX_TARGET_JP_INTL
    return turn && s_text ? 0x20 : 0;
#else
    return turn && s_text ? 0x40 : 0;
#endif
}

void port_skip_stop(void) { s_ask = 1; }

/* A message window; choice: only one with something to choose. */
static int window_open(int choice)
{
    int i;

    for (i = 0; i < 8; i++) {
        AtelMessageWindow *w = &g_AtelMesWinWorks[0][i];

        if ((w->status == 1 || w->status == 2) && (!choice || (w->flags & (ATEL_MSG_CHOICE | 0x40)) != 0)) {
            return 1;
        }
    }
    return 0;
}

static int controls(void)                       /* the character listens to the stick */
{
    return (AtelGetCtrlWork(0)->flags.u & 3) == 3 && Sg_GetPlayer() != 0 && MovieIsActive() == 0 && g_SgDispMode == 0;
}

static const char *ending(void)
{
    int room = AtelGetNowEventJumpId();

    return MsBattleCheck() != 0 ? "a battle" : window_open(1) ? "a choice" : g_SgMenuPendingId != -1 ? "a menu"
           : controls() && !window_open(0) ? "the player's control" : room == TITLE || room == LOGOS || room == LOGOS_2 ? "the title"
           : s_played != 0 ? "a game" : s_steps > SKIP_MOST ? "20 minutes" : 0;
}

/* Before each step of the main loop. Returns the steps for this picture, 0: as always. */
int port_skip_step(void)
{
    const char *why;
    u32 flags = AtelGetCtrlWork(0)->flags.u;

    s_played -= s_played != 0;
    if (!port_skipping) {
        s_steps = 0;
        s_scene = flags & 1 && AtelGetNowEventJumpId() != BLITZBALL && !controls() && ending() == 0;
        if (s_ask && s_scene) {
            host_log("skip: room %d, %s\n", AtelGetNowEventJumpId(), MovieIsActive() ? "movie" : "scene");
            snd_quiet(1);
            if (TkSndIsStandbyVoice() != 0) {   /* prepared: the sound driver is busy until it was started */
                SndStartStream();
            }
            SndStopStream();
            launcher_skip_picture();
            port_skipping = 1;
        }
        s_ask = 0;
        return port_skipping ? SKIP_STEPS : 0;
    }
    s_steps += SKIP_STEPS;
    /* The driver waits for the end of all sounds before it moves its memory, and the scripts wait for the driver. Muted ones stand still and never end. */
    s_busy = g_SndStandbyBusy != 0 ? s_busy + 1 : 0;
    if (s_busy == DRIVER_WAITS) {
        SndSqsAllVoiceTerminate();
        s_busy = 0;
    }
    s_text = window_open(0);
    why = s_ask ? "the player" : ending();
    if (why == 0) {
        return SKIP_STEPS;
    }
    s_ask = s_scene = s_text = 0;
    port_skipping = 0;
    SndStopStream();
    snd_quiet(0);
    host_log("skip: ended by %s after %d steps, room %d\n", why, s_steps, AtelGetNowEventJumpId());
    return 1;
}

/* The scripts wait for a picture of the movie. */
int port_movie_picture(int number)
{
    int last = port_skipping && g_MovieReady != 0 ? MovieGetTotalFrames() : 0;

    return last > number && last < 0xFFFF ? last : number;
}

/* Over a finished picture: the words. A skipped scene has no pictures (src/pace.c), the screen is black. */
void port_skip_draw(void)
{
    enum { RIGHT = MENU_SCREEN_W - 28, TOP = MENU_SCREEN_H - 58, SIGN = 20, TALL = 24, PLATE = 0x60000000, WHITE = 0x80E0E0E0 };
    static u8 words[2][32];                     /* before and after the sign */
    int side = g_SgDispMode == 0 || g_SgDispMode == 6 ? 0 : -8;       /* into the corner of a movie, which is narrower than the screen */
    int first, all, x;

    if (port_skipping || s_shown == 0) {
        return;
    }
    port_ascii(words[0], sizeof(words[0]), "(Hold ");
    port_ascii(words[1], sizeof(words[1]), " to skip)");
    first = TkMn2StringWidth(words[0]);
    all = first + SIGN + TkMn2StringWidth(words[1]);
    x = RIGHT + side - all;
    TOSetAddPkt();
    TOTransTexture();
    TOSetPktBuffAdrs((sptr)TOGetFreeBuffAdrs(), 0x4000, 0x1800);
    TOOpenPktbuff();
    TOMakePktScissor(0, 0, MENU_SCREEN_W + 128 - 1, MENU_SCREEN_H - 1);   /* a movie's picture is 640 points wide, and x = 0 is 64 of them inside */
    TOBtlInitGS();
    TODrawBoxXYWHC2(x - 8, TOP - 3, all + 16, TALL + 6, PLATE, PLATE);
    if (s_held != 0) {
        TODrawBoxXYWHC2(x - 8, TOP + TALL + 1, (all + 16) * ((host_time_us() - s_held) / 1000) / (HOLD / 1000), 2, WHITE, WHITE);
    }
    TOMkpBaseMesFont(words[0], x, TOP, 0);
    TOMkpShapeXY(HOLD_SIGN, x + first, TOP);
    TOMkpBaseMesFont(words[1], x + first + SIGN, TOP, 0);
    TOClosePktbuff();
    TODrawKick();
    TOInitAddPkt();
}
