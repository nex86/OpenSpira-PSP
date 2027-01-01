/* The launcher, after the one of the H700 version (src/OpenSpira.H700/H700StartMenu.cs): the same colors and rows, as far as they have a
 * meaning on the PSP. Its pages are also those of the menu while playing, and of the setup at the first start. What the settings are and do is
 * in options.c. Drawn with the GE in through mode (ui.c), on the pictures that gfx_menu_begin prepares. No PS2 counterpart. */
#include "launcher.h"
#include "lent.h"
#include "config.h"
#include "dialog.h"
#include "disc.h"
#include "ee_mem.h"
#include "gfx.h"
#include "crash.h"
#include "host.h"
#include "mc.h"
#include "movie.h"
#include "options.h"
#include "pace.h"
#include "profile.h"
#include "psp_bin.h"
#include "record.h"
#include "snd.h"
#include "ui.h"
#include "memory_check.h"
#include "savedata.h"
#include "../game/include/ffx/port_keys.h"
#include "paths.h"
#include <pspdisplay.h>
#include <pspkernel.h>
#include <psploadexec.h>
#include <psppower.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <systemctrl.h>

extern volatile uint8_t g_FFXVideoMode; /* the game's: 0 = 60 Hz, 1 = 50 Hz */

/* ---------------------------------------------------------------- buttons */

enum { SELECT = 0x0100, START = 0x0800, UP = 0x1000, RIGHT = 0x2000, DOWN = 0x4000, LEFT = 0x8000, CIRCLE = 0x20, CROSS = 0x40, TRIANGLE = 0x10, L = 4, R = 8, CHORD = SELECT | START };

static uint16_t s_last;
static int s_again; /* the last ones are only repeats */

/* one blank later: the buttons that were pressed since the last call; a direction repeats while it is held */
static uint16_t keys(void)
{
    static int held;
    uint16_t now, hit;

    lent_rest(1);
    sceDisplayWaitVblankStart();
    lent_rest(0);
    now = host_buttons();
    hit = now & ~s_last;
    s_again = !hit;
    if (now != s_last)
        held = 0;
    else if (++held >= 24 && held % 7 == 0)
        hit |= now & (UP | RIGHT | DOWN | LEFT);
    s_last = now;
    return hit;
}

/* ---------------------------------------------------------------- the game stands still; standby and the end */

enum { HOLD_MENU = 1, HOLD_STANDBY = 2, HOLD_END = 4, HOLD_DUMP = 8, HOLD_PAGE = 16 /* a menu, but the sound goes on */, HOLD_DIALOG = 32 /* as well */ };
static int s_holds, s_holdSema;

static void hold(int reason, int on)
{
    int before, quiet;

    host_sema_wait(s_holdSema); /* the callback thread comes at any time */
    before = s_holds;
    s_holds = on ? before | reason : before & ~reason;
    quiet = (s_holds & ~(HOLD_PAGE | HOLD_DIALOG)) != 0;
    if (!before && s_holds) {
        host_vsync_hold(1);
        movie_pause(1);
    }
    if (quiet != ((before & ~(HOLD_PAGE | HOLD_DIALOG)) != 0))
        snd_pause(quiet);
    if (before && !s_holds) {
        movie_pause(0);
        host_vsync_hold(0);
    }
    host_sema_signal(s_holdSema);
}

int launcher_holds(void) { return s_holds; }
void launcher_pause(int on) { hold(HOLD_DUMP, on); }
void launcher_page(int on) { hold(HOLD_DIALOG, on); }

/* Before standby all accesses end; after it the files are opened again when they are used next (host_pread), and the clock is set again.
 * The firmware waits until this callback has begun, not until it is done, and a scePowerLock in here would wait until the standby is over. The Media
 * Engine has its own way (mefirm/mefirm.c). */
static volatile int s_asleep; /* 1 = the switch was pushed, 2 = the standby has begun */
static uint32_t s_pushed;

static void awake(const char *how)
{
    s_asleep = 0;
    host_io_hold(0);
    lent_sleep(0); /* reads the swap file */
    movie_file_power(1);
    hold(HOLD_STANDBY, 0);
    host_log("standby: %s\n", how);
}

void launcher_power(int flags)
{
    if (flags & (PSP_POWER_CB_SUSPENDING | PSP_POWER_CB_STANDBY | PSP_POWER_CB_POWER_SWITCH)) {
        int before = s_asleep;

        s_pushed = host_time_us();
        s_asleep = flags & (PSP_POWER_CB_SUSPENDING | PSP_POWER_CB_STANDBY) ? 2 : before ? before : 1;
        if (before)
            return;
        lent_sleep(1); /* while the game still runs: its thread comes to the end of a picture */
        hold(HOLD_STANDBY, 1);
        movie_file_power(0);
        host_io_hold(1);
        host_log("standby\n");
    } else if (flags & PSP_POWER_CB_RESUME_COMPLETE) {
        clock_apply();
        if (s_asleep)
            awake("ended");
    }
}

/* each second, from the thread that watches the program: the switch was pushed, but no standby came. Something in the firmware can refuse it. */
void launcher_watch(void)
{
    if (s_asleep == 1 && host_time_us() - s_pushed > 6000000)
        awake("did not come");
}

/* the program is started anew with a word for its launcher: "launcher" opens it, "start" goes straight into the game */
static char s_arguments[256 + 24];
static const char *s_word = "launcher", *s_told, *s_other;

/* the program's path, and behind it the other arguments; returns only if it cannot be started */
static void run(char *arguments, int size)
{
    struct SceKernelLoadExecParam param = { sizeof param, size, arguments, NULL };
    struct SceKernelLoadExecVSHParam vsh = { .size = sizeof vsh, .args = size, .argp = arguments, .key = "game" };
    int r;

    host_log("launcher: %s\n", arguments);
    r = sceKernelLoadExec(arguments, &param);
    host_log("launcher: LoadExec %08x\n", r); /* only an error comes back: then the way of the custom firmware's own menus */
    r = strncmp(arguments, "ef0:", 4) ? sctrlKernelLoadExecVSHMs2(arguments, &vsh) : sctrlKernelLoadExecVSHEf2(arguments, &vsh);
    host_log("launcher: LoadExecVSH %08x\n", r);
}

void launcher_leave(int restart)
{
    const char *s_program = s_arguments;
    int size = strlen(s_arguments) + 1;

    hold(HOLD_END, 1);
    movie_file_end();
    mc_shutdown();
    snd_stop();
    record_flush();
    host_io_hold(1);
    if (option_show > 1)
        crash_log();
    clock_restore();
    lent_end();
    if (restart && s_other) { /* another program beside this one, which starts this one again: it gets its name and the word */
        static char all[sizeof s_arguments * 2];
        int n = snprintf(all, sizeof all, "%s%s", host_dir(), s_other) + 1;

        memcpy(all + n, s_program, size);
        n += size;
        strcpy(all + n, s_word);
        run(all, n + strlen(s_word) + 1);
    }
    if (restart) {
        strcpy(s_arguments + size, s_word);
        run(s_arguments, size + strlen(s_word) + 1);
    }
    sceKernelExitGame();
    for (;;)
        sceKernelSleepThread();
}

void launcher_other(const char *name)
{
    s_other = name;
    launcher_restart();
}

void launcher_restart(void)
{
    s_word = "start";
    launcher_leave(1);
}

/* ---------------------------------------------------------------- the pages: rows with a setting, or with something that they do */

enum { ROW_START = OPTIONS, ROW_GAME, ROW_LOOK, ROW_NEXT, ROW_BACK, ROW_RESUME, ROW_DEFAULTS, ROW_RESET, ROW_LAUNCHER, ROW_EXIT, ROW_RETRY, ROW_CARD1, ROW_CARD2, ROW_NEW_CARD,
       ROW_TOOL_CARD, ROW_TOOL_IMPORT, ROW_TOOL_MANAGE, ROW_TOOL_NEW, ROW_TOOL_MEMORY, ROW_TOOL_SETUP,
       ROW_GIVE /* the first of the rows that give something, in the order of GIVE_... */, MOST_ROWS = 40 };
typedef struct { const char *name; short rows[MOST_ROWS]; /* the last one is END */ } Page;
#define END -1

#define PAGE_SOUND { "SOUND", { OPT_MUSIC, OPT_EFFECTS, OPT_VOICES, OPT_FILMS, OPT_OUTPUT, END } }
#define PAGE_DEBUG { "DEBUG", { OPT_CLOCK, OPT_SHOW, OPT_RECORD, OPT_DUMP, OPT_REGIONS, OPT_DEBUG, OPT_NETWORK, END } }
#define ON(cheat) OPT_CHEATS + CHEAT_##cheat
#define BOOSTERS OPT_SPEED, OPT_CHARGE, OPT_ENCOUNTERS, OPT_AUTO, OPT_MAP
static const Page s_startPages[] = {
    { "GAME", { ROW_START, ROW_GAME, OPT_LANGUAGE, OPT_SAVES, OPT_AUTOSAVE, ROW_CARD1, ROW_CARD2, ROW_NEW_CARD, OPT_PROMPTS, OPT_HOTKEYS, OPT_MENU, ROW_EXIT, END } },
    { "GRAPHICS", { OPT_RATE, OPT_SKIP, OPT_SKIP_BELOW, OPT_LOD_MESH, OPT_LOD_VEGETATION, OPT_LOD_FIGURES, OPT_LOD_GRID, OPT_SIGHT_VEGETATION, OPT_SIGHT_FIGURES, OPT_ASSETS, OPT_SMALL, OPT_SWAP, OPT_MOVIES, END } },
    PAGE_SOUND, { "BOOST", { BOOSTERS, END } },
    { "TOOLS", { ROW_TOOL_CARD, ROW_TOOL_IMPORT, ROW_TOOL_MANAGE, ROW_TOOL_NEW, ROW_TOOL_MEMORY, ROW_TOOL_SETUP, END } }, PAGE_DEBUG };
/* The menu while playing: the pages, their rows, names and behaviour are the same in the ports for PS2, PSP and Xbox. What only a PSP has stands before the last rows. */
#define DO(what) ROW_GIVE + GIVE_##what
static const Page s_playPages[] = {
    { "GAME", { OPT_REGIONS, OPT_AUTOSAVE, OPT_PROMPTS, OPT_HOTKEYS, ROW_LAUNCHER, ROW_EXIT, ROW_RESET, ROW_DEFAULTS, END } },
    { "GRAPHICS", { OPT_BRIGHTNESS, OPT_CONTRAST, OPT_GAMMA, OPT_SKIP, OPT_SKIP_BELOW, OPT_LOD_MESH, OPT_LOD_VEGETATION, OPT_LOD_FIGURES, OPT_LOD_GRID, OPT_SIGHT_VEGETATION, OPT_SIGHT_FIGURES, OPT_ASSETS, OPT_SMALL, OPT_SWAP, OPT_MOVIES,
        ROW_DEFAULTS, END } },
    { "SOUND", { OPT_MASTER, OPT_EFFECTS, OPT_MUSIC, OPT_VOICES, OPT_FILMS, OPT_OUTPUT, ROW_DEFAULTS, END } },
    { "BOOST", { BOOSTERS, ROW_DEFAULTS, END } },
    { "CHEATS", {
        OPT_CHEATS_ON, ON(LIFE), ON(RISE), ON(HASTE), ON(SHIELD), ON(REGEN), ON(DAMAGE), ON(BREAK), ON(CRITICAL), ON(HIT), ON(KILL), ON(MP),
        ON(OVERDRIVE), ON(FIRST), ON(TURN), ON(ESCAPE), OPT_ENCOUNTERS, DO(WIN), ON(AP3), ON(AP), ON(SHARE), ON(GIL), ON(OVERKILL), ON(DROP),
        ON(DROP_GEAR), ON(STEAL), ON(THIEF), ON(TEN), ON(ITEMS), ON(QUARTER), ON(WALK), ON(GOALS),
        ROW_DEFAULTS, END } },
    { "UNLOCK", {
        OPT_CHEATS_ON, DO(LIFE), DO(HPMP), DO(STATS), DO(LEVELS), DO(GRID), DO(ABILITIES), DO(MODES), DO(PARTY), DO(SEYMOUR), DO(AEONS), DO(YOJIMBO),
        DO(ITEMS), DO(BEST), DO(GEAR), DO(SLOTS), DO(KEYS), DO(PRIMERS), DO(GIL), DO(CAPTURES), DO(LIGHTNING), DO(BLITZ),
        ROW_DEFAULTS, END } },
    { "DEBUG", { OPT_FREECAM, OPT_CLOCK, OPT_DEBUG, OPT_NETWORK, OPT_RECORD, OPT_DUMP, OPT_SHOW, ROW_DEFAULTS, END } } };
static const Page s_setupPages[] = {
    { "Game", { ROW_GAME, OPT_LANGUAGE, ROW_LOOK, ROW_NEXT, END } },
    { "Save format", { OPT_SAVES, OPT_AUTOSAVE, ROW_CARD1, ROW_CARD2, ROW_NEW_CARD, ROW_NEXT, ROW_BACK, END } },
    { "Movies", { OPT_MOVIES, ROW_NEXT, ROW_BACK, END } },
    { "Graphics", { OPT_RATE, OPT_SKIP, OPT_SKIP_BELOW, OPT_ASSETS, OPT_SMALL, OPT_SWAP, OPT_LOD_MESH, OPT_LOD_VEGETATION, OPT_LOD_FIGURES, OPT_LOD_GRID, ROW_NEXT, ROW_BACK, END } },
    { "Sound", { OPT_OUTPUT, OPT_MUSIC, OPT_EFFECTS, OPT_VOICES, OPT_FILMS, ROW_NEXT, ROW_BACK, END } },
    { "Buttons and system", { OPT_PROMPTS, OPT_HOTKEYS, OPT_MENU, OPT_CLOCK, ROW_NEXT, ROW_BACK, END } },
    { "Review", { ROW_START, ROW_GAME, OPT_LANGUAGE, OPT_SAVES, OPT_AUTOSAVE, ROW_CARD1, ROW_CARD2, OPT_MOVIES, OPT_RATE, OPT_SKIP, OPT_SKIP_BELOW, OPT_ASSETS, OPT_SMALL, OPT_SWAP, OPT_OUTPUT, OPT_PROMPTS,
        OPT_HOTKEYS, OPT_MENU, OPT_CLOCK, ROW_BACK, END } } };
#define COUNT(array) ((int)(sizeof(array) / sizeof *(array)))

typedef struct {
    const Page *pages;
    int count, page, row[COUNT(s_playPages)];
    const char *footer, *message;   /* message: instead of the row's help */
    enum { STARTING, PLAYING, SETUP } kind;
} Menu;

enum { GAMES = 8 };
static char s_game[GAMES][64];      /* folders in gamedata/, "" = gamedata/ itself */
static int s_games, s_chosen, s_lost; /* lost: the chosen one is not there */
static int s_usable;                /* the chosen disc */
static char s_name[40], s_note[240], s_missing[160], s_serial[16]; /* SCES-50490 */
static int s_region;

/* ---------------------------------------------------------------- the memory cards, only before the game starts */

enum { CARDS = 64 };
static char s_cards[CARDS][MC_CARD_NAME]; /* the images in memorycards/ */
static int s_cardCount;
static int s_toolCard;              /* the one that the page TOOLS works with */

static void find_cards(void) { s_cardCount = mc_cards(s_cards, CARDS); }

static int card_in(int slot) /* -1 = the slot's card is not there */
{
    const char *name = mc_card_name(slot);
    int i;

    for (i = 0; i < s_cardCount && strcasecmp(s_cards[i], name); i++) {}
    return i == s_cardCount || (slot && i == card_in(0)) ? -1 : i; /* one card cannot be in both */
}

static const char *card_text(int slot)
{
    static char text[MC_CARD_NAME + 8];

    if (card_in(slot) >= 0)
        return mc_card_name(slot);
    if (slot)
        return "None";
    snprintf(text, sizeof text, "%.40s (new)", mc_card_name(0));
    return text;
}

/* the next card that is not in the other slot; slot 2 can also be empty */
static void card_step(int slot, int step)
{
    int lowest = slot ? -1 : 0, at = card_in(slot), other = card_in(!slot), i;

    for (i = 0; i <= s_cardCount; i++) {
        at += step;
        if (at >= s_cardCount)
            at = lowest;
        else if (at < lowest)
            at = s_cardCount - 1;
        if (at < 0 || at != other)
            break;
    }
    if (i <= s_cardCount && (slot || s_cardCount))
        setting(slot ? "card2" : "card1", at < 0 ? "none" : s_cards[at]);
}

/* into slot 1 if that has none, otherwise into slot 2: the card that is used stays where it is */
static const char *card_new(void)
{
    static char text[120];
    char name[MC_CARD_NAME];
    int slot = card_in(0) >= 0;

    if (host_free_kb() < 9 * 1024)
        return "The memory stick has no room for a card: 9 MB are needed.";
    if (mc_card_new(name))
        return "The card could not be made. Is the memory stick full or locked?";
    if (!strcasecmp(mc_card_name(!slot), name)) /* the usual one of the other slot, which was not there */
        setting("card2", "none");
    setting(slot ? "card2" : "card1", name);
    find_cards();
    snprintf(text, sizeof text, "%s is new, formatted and in slot %d.%s", name, slot + 1, s_cardCount > 1 ? " The other cards stay in memorycards/." : "");
    return text;
}

static int there(int row)
{
    if (row < OPTIONS)
        return option_there(row);
    if (row >= ROW_CARD1 && row <= ROW_NEW_CARD)
        return !strcmp(config_get("save_mode", "psp"), "card");
    return row != ROW_NEXT || s_usable;
}

/* the row, its help */
static const char *const s_gives[GIVES][2] = {
    [GIVE_WIN] = { "Win the Battle", "All enemies fall when the next action begins, or in the next battle." },
    [GIVE_LIFE] = { "Restore Everybody", "HP, MP and Overdrive of the party and the aeons." },
    [GIVE_HPMP] = { "Max HP and MP", "9999 and 999, or more with the Break Limit abilities." },
    [GIVE_STATS] = { "Max Stats (255)", "Strength, magic, luck and all others, for the party." },
    [GIVE_LEVELS] = { "99 Sphere Levels", "For each member of the party." },
    [GIVE_GRID] = { "Complete Sphere Grid", "All nodes for the seven of the party, all locks open." },
    [GIVE_ABILITIES] = { "Learn All Abilities", "Everybody in the party, and the aeons what they can learn." },
    [GIVE_MODES] = { "Learn Overdrive Modes", "All of them, for everybody in the party." },
    [GIVE_PARTY] = { "Whole Party", "Tidus, Yuna, Auron, Kimahri, Wakka, Lulu and Rikku. Scenes may still change it." },
    [GIVE_SEYMOUR] = { "Get Seymour", "He has no Sphere Grid. Only for fun: the story does not expect him." },
    [GIVE_AEONS] = { "Get All Aeons", "Yuna can summon them from the next battle on." },
    [GIVE_YOJIMBO] = { "Yojimbo Likes You", "The highest compatibility: Zanmato is more likely." },
    [GIVE_ITEMS] = { "Get All Items", "99 of each item." },
    [GIVE_BEST] = { "Get the Best Equipment", "A weapon and an armour for each, with the best abilities." },
    [GIVE_GEAR] = { "Get All Equipment", "The weapons and armour that the game hands out. 20 places stay free." },
    [GIVE_SLOTS] = { "Four Slots Everywhere", "All your weapons and armour have four slots." },
    [GIVE_KEYS] = { "Get Celestial Items", "The mirror, all crests and all sigils for the celestial weapons." },
    [GIVE_PRIMERS] = { "Get All Primers", "The whole language of the Al Bhed is translated." },
    [GIVE_GIL] = { "Get the Most Gil", "999,999,999 gil." },
    [GIVE_CAPTURES] = { "Capture All Monsters", "Ten of each, for the owner of the Monster Arena." },
    [GIVE_LIGHTNING] = { "Lightning Prizes", "200 bolts dodged: the chest in the travel agency is full." },
    [GIVE_BLITZ] = { "Best Blitzball Team", "Level 99 and all techniques for the players you have now." },
};

/* the small window of the menu while playing, and what its last picture showed */
static struct {
    enum { ROWS, QUESTION, SAY } window;
    const char *text;
    int act, yes;                   /* of the question */
    int top, page, row, value;
    uint32_t pageAt, valueAt, helpAt; /* since then the strokes grow, and the help is there */
    const char *help;
    int moves, pictures;
} s_ffx;

static int page_usual(const Menu *m) /* everything on this page is at its default */
{
    const short *row = m->pages[m->page].rows;

    for (; *row != END; row++)
        if (*row < OPTIONS ? option_there(*row) && !option_usual(*row) : *row >= ROW_GIVE && port_waits(*row - ROW_GIVE))
            return 0;
    return 1;
}

static void page_defaults(const Page *p)
{
    int i;

    for (i = 0; p->rows[i] != END; i++)
        if (p->rows[i] < OPTIONS && option_there(p->rows[i]))
            option_reset(p->rows[i]);
        else if (p->rows[i] >= ROW_GIVE) /* nothing waits any more */
            port_cheats_forget();
}

/* "Restore Defaults" on the game's page Config: all of the pages while playing, and the windows' colors. Saves and the save mode stay. */
void config_defaults(void)
{
    int i;

    for (i = 0; i < COUNT(s_playPages); i++)
        page_defaults(&s_playPages[i]);
    port_colors_reset();
    config_colors();
    options_save();
}

/* a row of the menu while playing that has nothing to do now is grey and its help says why */
static int usable(const Menu *m, int row)
{
    return m->kind != PLAYING || (row < OPTIONS ? play_usable(row) : row >= ROW_GIVE ? !port_refuses(row - ROW_GIVE) : row == ROW_DEFAULTS ? !page_usual(m) : row != ROW_RESET || !port_title());
}

static const char *label(const Menu *m, int row)
{
    static const char *const names[] = { "Start Game", "Game", "Look again", "Next", "Back", "Resume", "Default Settings", "Soft Reset", "Return to Launcher", "Exit",
        "Retry", "Memory card 1", "Memory card 2", "New memory card",
        "Memory card", "Import PSP save", "Manage saves", "New memory card", "Memory check", "Setup assistant" };

    if (row == ROW_START)
        return !s_usable ? "Look again" : m->kind == SETUP ? "Save & Start Game" : "Start Game";
    return row < OPTIONS ? (m->kind == PLAYING ? play_label(row) : option_label(row)) : row >= ROW_GIVE ? s_gives[row - ROW_GIVE][0] : names[row - ROW_START];
}

static const char *help(const Menu *m, int row)
{
    if (row < OPTIONS)
        return m->kind == PLAYING ? play_help(row) : option_help(row);
    if (row >= ROW_GIVE) {
        const char *why = port_refuses(row - ROW_GIVE);

        return why ? why : s_gives[row - ROW_GIVE][1];
    }
    switch (row) {
    case ROW_START: return m->kind == SETUP ? "Hold L while starting OpenSpira to reopen the launcher." : s_lost ? s_missing : s_note;
    case ROW_GAME: case ROW_LOOK: case ROW_NEXT: return s_lost ? s_missing : s_note;
    case ROW_RESUME: return "Back to the game.";
    case ROW_DEFAULTS: return page_usual(m) ? "Everything on this page is at its default." : "Sets the rows of this page to their defaults.";
    case ROW_RESET: return port_title() ? "This is the title screen already." : "Back to the title screen.";
    case ROW_LAUNCHER: return "Ends the game and starts the launcher.";
    case ROW_EXIT: return m->kind == PLAYING ? "Ends the game." : "";
    case ROW_CARD1: return card_in(0) < 0 ? "This card is not in memorycards/ yet. The game makes and formats it when it looks for saves." : "The card image in the first slot, from memorycards/.";
    case ROW_CARD2: return "The card image in the second slot, from memorycards/.";
    case ROW_NEW_CARD: return "Makes a formatted card of 8 MB in memorycards/ and puts it into a slot. Cards that are there are never changed by this.";
    case ROW_TOOL_CARD: return s_cardCount ? "The card image from memorycards/ that the tools below work with." : "There is no card in memorycards/ yet. 'New memory card' makes one.";
    case ROW_TOOL_IMPORT: return "Copies a save of the PSP's own savedata onto this memory card. The PSP save stays.";
    case ROW_TOOL_MANAGE: return "The saves on this card: copy them to another card, delete them, or make PSP saves of them.";
    case ROW_TOOL_NEW: return "Makes a formatted card of 8 MB in memorycards/. The slots of the game stay as they are.";
    case ROW_TOOL_MEMORY: return memory_says();
    case ROW_TOOL_SETUP: return "Leads through the important settings once more, as at the first start. What you have set stays until you change it.";
    }
    return "";
}

static int row_at(const Menu *m, int place) { return m->pages[m->page].rows[place]; }

/* the small window in this program's own look */
static void draw_window(void)
{
    enum { WIDE = 340, LINE = 15, EDGE = 10 };
    const int question = s_ffx.window == QUESTION;
    const char *t = s_ffx.text;
    int lines = question ? 4 : 1, x = (W - WIDE) / 2, y, i;

    for (i = 0; t[i]; i++)
        lines += t[i] == '\n';
    lines += !question && ui_text_width(t, -1) > WIDE - 2 * EDGE;
    y = (H - lines * LINE) / 2 - EDGE;
    ui_rect(x - 2, y - 2, WIDE + 4, lines * LINE + 2 * EDGE + 4, GOLD);
    ui_rect(x, y, WIDE, lines * LINE + 2 * EDGE, BACK);
    y += EDGE;
    if (!question) {
        ui_text_lines(x + EDGE, y, WIDE - 2 * EDGE, lines, WHITE, t);
        return;
    }
    while (*t) {
        int n = strcspn(t, "\n");

        ui_text_part(x + EDGE, y, 2, WHITE, t, n);
        t += n + (t[n] != 0);
        y += LINE;
    }
    y += LINE / 2;
    for (i = 0; i < 2; i++, y += LINE) {
        if (i == !s_ffx.yes)
            ui_rect(W / 2 - 40, y, 80, LINE, BAR);
        ui_text(W / 2 - 12, y, i == !s_ffx.yes ? GOLD : GREY, i ? "No" : "Yes");
    }
}

extern const char build_commit[], build_time[]; /* made by the Makefile */

static void draw_head(int x)
{
    char title[60];

    ui_rect(0, 0, W, H, BACK);
    ui_text_part(x, 6, 3, GOLD, "OpenSpira-PSP", 13);
    snprintf(title, sizeof title, "%s, commit %s", VERSION, build_commit);
    ui_text(W - x - ui_text_width(title, -1), 3, DIM, title);
    ui_text(W - x - ui_text_width(build_time, -1), 17, DIM, build_time);
}

static void draw(const Menu *m)
{
    enum { Y = 57, NOTE = 221, MOST_SHOWN = 11 };
    const int X = m->kind == PLAYING ? 8 : 24, PW = W - 2 * X; /* over the game it takes the whole screen */
    const Page *p = &m->pages[m->page];
    const int row = row_at(m, m->row[m->page]);
    int i, n, y = Y + 3, rows = 0, at = 128, step, top = 0, right = 0;
    char title[60];

    gfx_menu_begin(m->kind == PLAYING ? 1 : 0);
    draw_head(X);
    if (m->kind == SETUP) {
        snprintf(title, sizeof title, "Setup %d of %d: %s", m->page + 1, m->count, p->name);
        ui_text(X, 36, WHITE, title);
    } else {
        int x = X + 22;

        if (m->count > 1) {
            ui_text(X, 36, DIM, "L");
            ui_text(W - X - ui_text_width("R", -1), 36, DIM, "R");
        }
        for (i = 0; i < m->count; i++) {
            int w = ui_text_width(m->pages[i].name, -1);

            if (i == m->page)
                ui_rect(x, 35, w + 16, 19, BAR);
            ui_text(x + 8, 36, i == m->page ? WHITE : GREY, m->pages[i].name);
            x += w + 22;
        }
    }
    ui_rect(X, Y - 3, PW, 2, GOLD);
    ui_rect(X, Y, PW, 163, PANEL);
    for (i = 0; p->rows[i] != END; i++)
        if (there(p->rows[i])) {
            const char *text = label(m, p->rows[i]);

            if (i == m->row[m->page])
                top = rows - MOST_SHOWN / 2;
            rows++;
            if ((p->rows[i] < OPTIONS || p->rows[i] == ROW_CARD1 || p->rows[i] == ROW_TOOL_CARD || p->rows[i] >= ROW_GIVE) && ui_text_width(text, -1) + 38 > at)
                at = ui_text_width(text, -1) + 38;
        }
    step = rows > 10 ? 14 : rows > 8 ? 16 : 19;
    if (rows > MOST_SHOWN) { /* the list moves with the cursor */
        const int height = MOST_SHOWN * step;

        top = top < 0 ? 0 : top > rows - MOST_SHOWN ? rows - MOST_SHOWN : top;
        right = 10;
        ui_rect(X + PW - 7, y, 4, height, BACK);
        ui_rect(X + PW - 7, y + height * top / rows, 4, height * MOST_SHOWN / rows, GOLD);
    } else {
        top = 0;
    }
    for (i = n = 0; p->rows[i] != END && n < top + MOST_SHOWN; i++) {
        int id = p->rows[i], choices = 0, slider = 0;
        const char *value = 0;

        if (!there(id) || n++ < top)
            continue;
        if (id < OPTIONS) {
            value = m->kind == PLAYING ? play_value(id) : option_value(id);
            choices = m->kind == PLAYING ? play_choices(id) : option_choices(id);
            slider = option_slider(id);
        } else if (id >= ROW_GIVE) {
            value = port_waits(id - ROW_GIVE) ? "Waiting" : "Once";
        } else if (id == ROW_GAME) {
            value = s_name;
            choices = s_games;
        } else if (id == ROW_TOOL_CARD) {
            value = s_cardCount ? s_cards[s_toolCard] : "None";
            choices = s_cardCount;
        } else if (id == ROW_CARD1 || id == ROW_CARD2) {
            value = card_text(id - ROW_CARD1);
            choices = s_cardCount + (id == ROW_CARD2);
        }
        ui_dim = !usable(m, id);
        ui_row(X, y, PW - right, step, at, i == m->row[m->page], choices, label(m, id), value);
        ui_dim = 0;
        if (slider)
            ui_slider(X + PW - 110, y + step / 2 - 2, 80, slider, i == m->row[m->page]);
        y += step;
    }
    ui_text_lines(X, NOTE, PW, 2, m->message || ((s_lost || !s_usable) && row >= ROW_START && row <= ROW_NEXT) ? GOLD : GREY, m->message ? m->message : help(m, row));
    if (m->footer)
        ui_text_part(X, 253, 2, DIM, m->footer, strlen(m->footer));
    if (m->kind == PLAYING && s_ffx.window != ROWS)
        draw_window();
    gfx_menu_show(m->kind == PLAYING ? 1 : 0);
}

/* Moves in the menu and changes its settings. Returns the row that is to do something, or END. */
static int menu_keys(Menu *m, uint16_t hit)
{
    int *place = &m->row[m->page], step = hit & RIGHT ? 1 : hit & LEFT ? -1 : 0, rows = 0, id;

    m->message = 0;
    if (hit & ~(LEFT | RIGHT)) /* not at each step */
        options_save();
    if (m->kind != SETUP && hit & (L | R)) {
        m->page = (m->page + (hit & R ? 1 : m->count - 1)) % m->count;
        place = &m->row[m->page];
        step = 0;
        hit = 0;
    }
    while (m->pages[m->page].rows[rows] != END)
        rows++;
    if (hit & (UP | DOWN))
        do {
            *place = (*place + (hit & DOWN ? 1 : rows - 1)) % rows;
        } while (!there(row_at(m, *place)));
    while (!there(row_at(m, *place)))
        *place = (*place + 1) % rows;
    id = row_at(m, *place);
    if (id < OPTIONS) {
        if (hit & CROSS)
            step = 1;
        if (step)
            option_step(id, step);
        return END;
    }
    if (id == ROW_CARD1 || id == ROW_CARD2) {
        if (step || hit & CROSS)
            card_step(id - ROW_CARD1, step ? step : 1);
        return END;
    }
    if (id == ROW_TOOL_CARD) {
        if (s_cardCount && (step || hit & CROSS))
            s_toolCard = (s_toolCard + (step < 0 ? s_cardCount - 1 : 1)) % s_cardCount;
        return END;
    }
    return hit & CROSS || (step && id == ROW_GAME) ? id : END;
}

/* what is shown may change without a button: the state of the WLAN connection */
static int alive(const Menu *m)
{
    static int count;
    int id = row_at(m, m->row[m->page]);

    return id < OPTIONS && option_alive(id) && ++count % 30 == 0;
}

#include "tools.h"

/* ---------------------------------------------------------------- the menu while playing */

void launcher_movie(const char *text)
{
    static const Page page = { "MOVIE", { ROW_RETRY, ROW_LAUNCHER, END } };
    Menu m = { &page, 1, .footer = "X: choose", .kind = PLAYING };
    int act;

    hold(HOLD_MENU, 1);
    s_last = 0xFFFF;
    do {
        uint16_t hit;

        m.message = text;
        draw(&m);
        while (!(hit = keys())) {}
        act = menu_keys(&m, hit);
    } while (act != ROW_RETRY && act != ROW_LAUNCHER);
    if (act == ROW_LAUNCHER)
        launcher_leave(1);
    gfx_menu_end();
    pad_flush();
    hold(HOLD_MENU, 0);
}

static volatile int s_black;

void launcher_skip_picture(void) { s_black = 1; }

#include "launcher_ffx.h"

void launcher_frame(void)
{
    static Menu m = { s_playPages, COUNT(s_playPages), .footer = "X: choose    Left / Right: change    L / R: page    O: back", .kind = PLAYING };
    static int waited;
    static int last; /* where L + Start closed it */
    int act, ffx, first;

    if ((uint32_t)(sceKernelGetSystemTimeWide() / 1000000) - pad_used < 900)
        scePowerTick(PSP_POWER_TICK_ALL); /* no dark display or standby in the long scenes without buttons, but still when nobody plays */
    if (s_black) { /* a scene is skipped: a black picture until the next one is drawn */
        s_black = 0;
        gfx_menu_begin(0);
        ui_text(W - 24 - ui_text_width("Skipping...", -1), H - 34, WHITE, "Skipping...");
        gfx_menu_show(0);
    }
    if (!pad_menu_waits() || (!gfx_preview_keep() && ++waited < 30)) /* the picture behind it comes with the next one */
        return;
    waited = 0;
    pad_menu_requested();
    ffx = option_menu && look_open();
    s_music = ffx && pace_goes_on; /* a movie stands still with its sound */
    if (s_music && !port_quiet)
        snd_hush(1);
    hold(s_music ? HOLD_PAGE : HOLD_MENU, 1);
    s_last = 0xFFFF; /* what is held now does nothing here */
    host_memory_report("in the menu");
    prof_save();
    m.message = 0;
    first = pad_menu_first();
    m.page = first ? 0 : last;
    memset(m.row, 0, sizeof m.row);
    act = play_menu(&m, ffx);
    last = first ? last : m.page;
    options_save();
    if (act == ROW_LAUNCHER || act == ROW_EXIT)
        launcher_leave(act == ROW_LAUNCHER);
    if (act == ROW_RESET) {
        port_reset = 1;
        if (port_in_menu())
            launcher_restart(); /* the game's menus have a loop of their own: the field would take the reset up after them only */
    }
    if (!ffx)
        gfx_menu_end();
    pad_flush();
    port_menu_closed++;
    hold(s_music ? HOLD_PAGE : HOLD_MENU, 0);
    if (s_music && !port_quiet) /* else the game's own pause lets them go on */
        snd_hush(0);
}

/* ---------------------------------------------------------------- the games in gamedata/ */

static const char *game_folder(int i)
{
    static char path[360];

    snprintf(path, sizeof path, "%s%s%s%s", host_dir(), path_dir(DIR_GAMEDATA), s_game[i], s_game[i][0] ? "/" : "");
    return path;
}

static int has_game(int i)
{
    char path[400];
    int fd;

    snprintf(path, sizeof path, "%sINDEX.TXT", game_folder(i));
    fd = host_open(path, 0);
    if (fd < 0)
        return 0;
    host_close(fd);
    return 1;
}

static void find_games(void)
{
    const char *last = config_get("game", "");
    HostEntry e;
    int d, found = !last[0];

    s_games = s_chosen = s_lost = 0;
    s_game[0][0] = 0;
    if (has_game(0))
        s_games = 1;
    d = host_dir_open(game_folder(0));
    while (d >= 0 && s_games < GAMES && host_dir_next(d, &e))
        if (e.folder) {
            strcpy(s_game[s_games], e.name);
            if (has_game(s_games)) {
                if (!strcmp(e.name, last)) {
                    s_chosen = s_games;
                    found = 1;
                }
                s_games++;
            }
        }
    if (d >= 0)
        host_dir_close(d);
    if (s_games && !found) {
        snprintf(s_missing, sizeof s_missing, "The game in gamedata/%.60s is not there any more. Choose another one.", last);
        s_lost = 1;
    }
    if (!s_games) { /* so that disc_open says what is missing */
        s_game[0][0] = 0;
        s_games = 1;
    }
}

/* the name of the disc's program from "BOOT2 = cdrom0:\SCES_504.90;1", e.g. SCES_504.90. 0 = found */
static int read_serial(char *name, int size)
{
    static char __attribute__((aligned(64))) buf[2048];
    uint32_t sector, bytes;
    char *at;
    int n;

    if (disc_find("\\SYSTEM.CNF;1", &sector, &bytes) || disc_read(sector, 1, buf))
        return -1;
    buf[bytes < sizeof buf ? bytes : sizeof buf - 1] = 0;
    at = strstr(buf, "cdrom0:");
    if (!at)
        return -1;
    at += strspn(at + 7, "\\/") + 7;
    n = strcspn(at, "; \r\n");
    if (n >= size)
        return -1;
    memcpy(name, at, n);
    name[n] = 0;
    return 0;
}

static void open_game(void)
{
    const char *folder = game_folder(s_chosen) + strlen(host_dir());
    char program[24];

    s_usable = 0;
    options_disc(0);
    strcpy(s_name, "Not usable");
    if (disc_open(game_folder(s_chosen))) {
        snprintf(s_note, sizeof s_note, "%s (folder %s).", disc_error(), folder);
        return;
    }
    if (read_serial(program, sizeof program)) {
        snprintf(s_note, sizeof s_note, "The image in %s is not a PlayStation 2 game disc.", folder);
        return;
    }
    s_region = region_file(program);
    if (!s_region) {
        snprintf(s_note, sizeof s_note, "%s (folder %s) is not supported. OpenSpira needs Final Fantasy X as SCES_504.90 (UK), SCES_504.92 (German), "
                 "SLUS_203.12 (USA) or SLPS_250.88 (International).", program, folder);
        return;
    }
    s_usable = 1;
    strcpy(s_name, region_info(s_region)->name);
    strcpy(s_serial, region_info(s_region)->serial);
    options_disc(s_serial);
    psp_bin_open(game_folder(s_chosen));
    option_optimized_there = disc_optimized(game_folder(s_chosen), s_serial, 0);
    snprintf(s_note, sizeof s_note, "%s in %s", program, folder);
}

static void look_again(Menu *m) /* the player put files on the memory stick */
{
    m->message = "Looking for a game...";
    draw(m);
    m->message = 0;
    find_games();
    open_game();
}

/* so that the next start needs no menu; another disc in the same place does */
static void save_choice(void)
{
    setting("game", s_game[s_chosen]);
    setting("disc", s_serial);
    setting("setup", "done");
    options_save();
}

/* 0 = the game's data are there */
static int start_game(void)
{
    if (!debug_start)
        save_choice();
    options_save();
    if (!region_here(s_region)) { /* another program is for this disc: boot/boot.c loads it */
        static char word[24];

        if (s_told && strchr(s_told, '=')) { /* it was to do so already */
            s_usable = 0;
            snprintf(s_note, sizeof s_note, "The file %s is missing or damaged. Copy the whole folder OPENSPIRA again.", region_info(s_region)->program);
            return -1;
        }
        snprintf(word, sizeof word, "start=%s", s_serial);
        s_word = word;
        launcher_leave(1);
    }
    option_optimized_used = option_optimized && disc_optimized(game_folder(s_chosen), s_serial, 1);
    if (ee_load()) {
        s_usable = 0;
        snprintf(s_note, sizeof s_note, "The game's program on the disc is damaged or changed. Copy the disc image again.");
        return -1;
    }
    g_FFXVideoMode = region_pal(s_region) ? option_rate : 0;
    if (psp_bin_on && !psp_bin_count())
        osd_note("Title, logos and map are stretched: PSP.BIN is missing.", "Start ffxprep.exe again with your disc image, it adds the file.");
    host_log("launcher: %s, %s pictures a second, frameskip %s, saves %s, movies %s, clock %s, hotkeys %s\n", s_note, option_value(OPT_RATE), option_value(OPT_SKIP),
             option_value(OPT_SAVES), option_value(OPT_MOVIES), option_value(OPT_CLOCK), option_value(OPT_HOTKEYS));
    return 0;
}

/* ---------------------------------------------------------------- the start: straight into the game, the launcher, or the setup */

/* What has the memory now, and what could be switched off: nothing but the list, on the whole screen */
static void memory_show(void)
{
    enum { STEP = 16, SHOWN = H / STEP, AMOUNT = 318 /* its right side */, NOTE = 330 };
    const int count = memory_lines(), last = count > SHOWN ? count - SHOWN : 0;
    int top = 0, i;
    uint16_t hit = 0;

    s_last = 0xFFFF;
    while (count && !(hit & (CROSS | CIRCLE | START))) {
        gfx_menu_begin(0);
        ui_rect(0, 0, W, H, BACK);
        for (i = top; i < count && i < top + SHOWN; i++) {
            const int y = (i - top) * STEP, head = memory_head(i);
            const uint32_t color = head ? GOLD : memory_red(i) ? LIGHT_RED : WHITE;
            const char *amount = memory_right(i);

            if (head)
                ui_rect(0, y, W - 8, STEP, PANEL);
            ui_text(head ? 8 : 20, y, color, memory_left(i));
            ui_text(AMOUNT - ui_text_width(amount, -1), y, color, amount);
            ui_text(NOTE, y, GREY, memory_note(i));
        }
        if (last) {
            ui_rect(W - 5, 0, 4, H, PANEL);
            ui_rect(W - 5, H * top / count, 4, H * SHOWN / count, GOLD);
        }
        gfx_menu_show(0);
        while (!(hit = keys())) {}
        top += hit & DOWN ? 1 : hit & UP ? -1 : hit & (RIGHT | R) ? SHOWN - 1 : hit & (LEFT | L) ? 1 - SHOWN : 0;
        top = top < 0 ? 0 : top > last ? last : top;
    }
    s_last = 0xFFFF;
}

static void start_menu(int setup)
{
    static const Menu launcher = { s_startPages, COUNT(s_startPages), .footer = "X: choose   Left/Right: change   L/R: page   Triangle: defaults   START: play", .kind = STARTING };
    static Menu m;
    static const Menu assistant = { s_setupPages, COUNT(s_setupPages), .kind = SETUP };
    int asked = 0, once_more = 0;

    m = setup ? assistant : launcher;
    for (;;) {
        uint16_t hit;
        int act;

        if (setup)
            m.footer = m.page == m.count - 1 ? "X: choose   O: back   SELECT: save, open the launcher   START: play" : "X: choose     Left / Right: change     O: back";
        draw(&m);
        while (!(hit = keys()) && !alive(&m)) {}
        if (!hit)
            continue;
        if (setup && hit & SELECT && m.page == m.count - 1 && s_usable) {
            save_choice();
            setup = once_more = 0;
            m = launcher;
            m.message = "Your settings are saved.";
            continue;
        }
        act = menu_keys(&m, hit);
        if (!setup && hit & TRIANGLE) {
            m.message = asked ? "Done: all settings are the usual ones." : "Press Triangle again to set back all settings on all pages, also cheats and the save mode. Saves and memory cards stay.";
            if (asked)
                options_reset();
            asked = !asked;
            continue;
        }
        asked = 0;
        if (setup && hit & CIRCLE)
            act = ROW_BACK;
        if (hit & START)
            act = !setup || m.page == m.count - 1 ? ROW_START : ROW_NEXT;
        if (act == ROW_START && s_usable) {
            m.message = "Loading...";
            draw(&m);
            m.message = 0;
            if (!start_game())
                return;
        } else if (act == ROW_START || act == ROW_LOOK || (act == ROW_NEXT && !s_usable)) {
            look_again(&m);
        } else if (act == ROW_NEXT && m.page < m.count - 1) {
            m.page++;
        } else if (act == ROW_BACK && m.page > 0) {
            m.page--;
        } else if (act == ROW_BACK && once_more) {
            setup = once_more = 0;
            m = launcher;
        } else if (act == ROW_TOOL_MEMORY) {
            memory_show();
        } else if (act == ROW_TOOL_SETUP) {
            setup = once_more = 1;
            m = assistant;
            memory_show();
        } else if (act == ROW_GAME && setup && m.page == m.count - 1) {
            m.page = 0;
        } else if (act == ROW_GAME && s_games > 1) {
            s_chosen = (s_chosen + (hit & LEFT ? s_games - 1 : 1)) % s_games;
            s_lost = 0;
            open_game();
        } else if (act == ROW_NEW_CARD) {
            m.message = "Making and formatting a memory card...";
            draw(&m);
            m.message = card_new();
            options_save();
        } else if (act >= ROW_TOOL_IMPORT && act <= ROW_TOOL_NEW) {
            if (act == ROW_TOOL_NEW) {
                m.message = "Making and formatting a memory card...";
                draw(&m);
            }
            m.message = tool_run(act);
            s_last = 0xFFFF;
        } else if (act == ROW_EXIT) {
            launcher_leave(0);
        }
    }
}

void launcher_run(void)
{
    const char *word = s_told ? s_told : "";
    int i, setup, direct, seen, held = host_buttons() & L;

    options_load();
    find_games();
    open_game();
    if (!s_usable)
        host_log("launcher: %s\n", s_note);
    if (debug_start && s_usable && !start_game()) {
        memory_forget();
        return;
    }
    setup = strcmp(config_get("setup", ""), "done") != 0;
    if (s_usable && !s_lost && !setup && strcmp(config_get("disc", s_serial), s_serial)) {
        snprintf(s_missing, sizeof s_missing, "Another disc than last time is in gamedata/%s: %s.", s_game[s_chosen], s_serial);
        s_lost = 1;
    }
    held |= host_buttons() & L; /* L held at the start opens the launcher; keys() counts it only after it was let go */
    direct = !setup && s_usable && !s_lost && (!strncmp(word, "start", 5) || (strcmp(word, "launcher") && !held));
    s_last = 0xFFFF;
    seen = !strcmp(config_get("memory_seen", ""), "yes"); /* that it is only just enough is told once */
    if (setup || memory_state == MEMORY_SHORT || (memory_state == MEMORY_TIGHT && !seen))
        memory_show();
    if (seen != (memory_state == MEMORY_TIGHT)) {
        setting("memory_seen", seen ? "no" : "yes");
        options_save();
    }
    if (!direct || start_game()) {
        find_cards();
        start_menu(setup);
    }
    memory_forget();
    for (i = 0; i < 2; i++) { /* black while the game loads */
        gfx_menu_begin(0);
        ui_text(24, H - 34, memory_state == MEMORY_ENOUGH ? DIM : GOLD, memory_says());
        gfx_menu_show(0);
    }
}

void launcher_init(const char *program, const char *word)
{
    snprintf(s_arguments, sizeof s_arguments - 16, "%s", program);
    s_told = word;
    s_holdSema = host_sema_create(1, 1);
    options_first();
}
