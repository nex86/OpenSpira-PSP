/* The launcher, after the one of the H700 version (src/OpenSpira.H700/H700StartMenu.cs): the same colors and rows, as far as they have a
 * meaning on the PSP. Its pages are also those of the menu while playing, and of the setup at the first start. What the settings are and do is
 * in options.c. Drawn with the GE in through mode (ui.c), on the pictures that gfx_menu_begin prepares. No PS2 counterpart. */
#include "launcher.h"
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

enum { SELECT = 0x0100, START = 0x0800, UP = 0x1000, RIGHT = 0x2000, DOWN = 0x4000, LEFT = 0x8000, CIRCLE = 0x20, CROSS = 0x40, L = 4, R = 8, CHORD = SELECT | START };

static uint16_t s_last;

/* one blank later: the buttons that were pressed since the last call; a direction repeats while it is held */
static uint16_t keys(void)
{
    static int held;
    uint16_t now, hit;

    sceDisplayWaitVblankStart();
    now = host_buttons();
    hit = now & ~s_last;
    if (now != s_last)
        held = 0;
    else if (++held >= 24 && held % 7 == 0)
        hit |= now & (UP | RIGHT | DOWN | LEFT);
    s_last = now;
    return hit;
}

/* ---------------------------------------------------------------- the game stands still; standby and the end */

enum { HOLD_MENU = 1, HOLD_STANDBY = 2, HOLD_END = 4 };
static int s_holds, s_holdSema;

static void hold(int reason, int on)
{
    int before;

    host_sema_wait(s_holdSema); /* the callback thread comes at any time */
    before = s_holds;
    s_holds = on ? before | reason : before & ~reason;
    if (!before && s_holds) {
        host_vsync_hold(1);
        movie_pause(1);
        snd_pause(1);
    } else if (before && !s_holds) {
        snd_pause(0);
        movie_pause(0);
        host_vsync_hold(0);
    }
    host_sema_signal(s_holdSema);
}

int launcher_holds(void) { return s_holds; }

/* Before standby all accesses end; after it the files are opened again when they are used next (host_pread), and the clock is set again.
 * The firmware waits until this callback has begun, not until it is done, and a scePowerLock in here would wait until the standby is over. The Media
 * Engine has its own way (mefirm/mefirm.c). */
static volatile int s_asleep; /* 1 = the switch was pushed, 2 = the standby has begun */
static uint32_t s_pushed;

static void awake(const char *how)
{
    s_asleep = 0;
    host_io_hold(0);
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
        hold(HOLD_STANDBY, 1);
        movie_file_power(0);
        host_io_hold(1);
        host_log("standby\n");
    } else if (flags & PSP_POWER_CB_RESUME_COMPLETE) {
        clock_awake();
        if (s_asleep)
            awake("ended");
    }
}

/* each second, from the thread that watches the program: the switch was pushed, but no standby came. Something in the firmware can refuse it. */
void launcher_watch(void)
{
    clock_watch();
    if (s_asleep == 1 && host_time_us() - s_pushed > 6000000)
        awake("did not come");
}

/* the program is started anew with a word for its launcher: "launcher" opens it, "start" goes straight into the game */
static char s_arguments[256 + 16];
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
       ROW_GIVE /* the first of the rows that give something, in the order of GIVE_... */, MOST_ROWS = 28 };
typedef struct { const char *name; signed char rows[MOST_ROWS]; /* the last one is END */ } Page;
#define END -1

#define PAGE_SOUND { "SOUND", { OPT_MUSIC, OPT_EFFECTS, OPT_VOICES, OPT_FILMS, OPT_OUTPUT, END } }
#define PAGE_DEBUG { "DEBUG", { OPT_CLOCK, OPT_SHOW, OPT_RECORD, OPT_REGIONS, OPT_DEBUG, OPT_NETWORK, END } }
#define ON(cheat) OPT_CHEATS + CHEAT_##cheat
#define BOOSTERS OPT_SPEED, OPT_CHARGE, OPT_ENCOUNTERS, OPT_AUTO, OPT_MAP
static const Page s_startPages[] = {
    { "GAME", { ROW_START, ROW_GAME, OPT_SAVES, OPT_AUTOSAVE, ROW_CARD1, ROW_CARD2, ROW_NEW_CARD, OPT_PROMPTS, OPT_HOTKEYS, ROW_EXIT, END } },
    { "GRAPHICS", { OPT_RATE, OPT_SKIP, OPT_SKIP_BELOW, OPT_LOD_MESH, OPT_LOD_VEGETATION, OPT_LOD_FIGURES, OPT_LOD_GRID, OPT_SIGHT_VEGETATION, OPT_SIGHT_FIGURES, OPT_ASSETS, OPT_MOVIES, END } },
    PAGE_SOUND, { "BOOST", { BOOSTERS, END } }, PAGE_DEBUG };
static const Page s_playPages[] = {
    { "GAME", { ROW_RESUME, OPT_AUTOSAVE, OPT_PROMPTS, OPT_HOTKEYS, ROW_DEFAULTS, ROW_RESET, ROW_LAUNCHER, ROW_EXIT, END } },
    { "GRAPHICS", { OPT_SKIP, OPT_SKIP_BELOW, OPT_LOD_MESH, OPT_LOD_VEGETATION, OPT_LOD_FIGURES, OPT_LOD_GRID, OPT_SIGHT_VEGETATION, OPT_SIGHT_FIGURES, OPT_ASSETS, OPT_MOVIES, END } },
    PAGE_SOUND, { "BOOST", { BOOSTERS, END } },
    { "CHEATS", { ROW_GIVE + GIVE_WIN, ROW_GIVE + GIVE_LIFE, ON(LIFE), ON(DAMAGE), ON(MP), ON(OVERDRIVE), ON(FIRST), ON(AP3), ON(SHARE), ON(GIL), ON(THIEF), ON(DROP), ON(DROP_GEAR),
        ON(TEN), ON(ITEMS), ON(QUARTER), ROW_GIVE + GIVE_HPMP, ROW_GIVE + GIVE_STATS, ROW_GIVE + GIVE_LEVELS, ROW_GIVE + GIVE_ABILITIES, ROW_GIVE + GIVE_MODES,
        ROW_GIVE + GIVE_AEONS, ROW_GIVE + GIVE_ITEMS, ROW_GIVE + GIVE_GEAR, ROW_GIVE + GIVE_PRIMERS, ROW_GIVE + GIVE_GIL, END } },
    PAGE_DEBUG };
static const Page s_setupPages[] = {
    { "Game", { ROW_GAME, ROW_LOOK, ROW_NEXT, END } },
    { "Save format", { OPT_SAVES, OPT_AUTOSAVE, ROW_CARD1, ROW_CARD2, ROW_NEW_CARD, ROW_NEXT, ROW_BACK, END } },
    { "Movies", { OPT_MOVIES, ROW_NEXT, ROW_BACK, END } },
    { "Basic settings", { OPT_CLOCK, OPT_RATE, OPT_SKIP, OPT_PROMPTS, OPT_HOTKEYS, ROW_NEXT, ROW_BACK, END } },
    { "Review", { ROW_START, ROW_GAME, OPT_SAVES, OPT_MOVIES, OPT_CLOCK, OPT_RATE, OPT_SKIP, OPT_PROMPTS, OPT_HOTKEYS, ROW_BACK, END } } };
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

/* ---------------------------------------------------------------- the memory cards, only before the game starts */

enum { CARDS = 64 };
static char s_cards[CARDS][MC_CARD_NAME]; /* the images in memorycards/ */
static int s_cardCount;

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
        return !strcmp(config_get("save_mode", "card"), "card");
    return row != ROW_NEXT || s_usable;
}

/* the row, its help, what it says when it is done */
static const char *const s_gives[GIVES][3] = {
    [GIVE_WIN] = { "Win this battle", "All enemies fall when the next action begins.", "The enemies fall when the next action begins." },
    [GIVE_LIFE] = { "Restore HP, MP and Overdrive", "Of everybody, also during a battle. Nobody who is knocked out in a battle.", "Done." },
    [GIVE_HPMP] = { "Highest HP and MP", "9999 and 999 for the party; 99999 and 9999 with Break HP Limit and Break MP Limit.", "Done: the highest HP and MP." },
    [GIVE_STATS] = { "Highest attributes", "Strength, magic, defense, agility, luck and the others 255 for the party.", "Done: all attributes 255." },
    [GIVE_LEVELS] = { "99 sphere levels", "For each member of the party.", "Done: 99 sphere levels." },
    [GIVE_ABILITIES] = { "Learn all abilities", "Everyone in the party.", "Done: all abilities." },
    [GIVE_MODES] = { "Learn all Overdrive modes", "Everyone in the party.", "Done: all Overdrive modes." },
    [GIVE_AEONS] = { "Get all aeons", "Yuna can summon them from the next battle on.", "Done: all aeons." },
    [GIVE_ITEMS] = { "Get all items", "99 of each item.", "Done: 99 of each item." },
    [GIVE_GEAR] = { "Get all equipment", "Weapons and armor that are found somewhere in the game, as long as there is room. 20 places stay free.", "Done: weapons and armor." },
    [GIVE_PRIMERS] = { "Get all Al Bhed primers", "The whole language of the Al Bhed is translated.", "Done: all Al Bhed primers." },
    [GIVE_GIL] = { "Get the most gil", "999,999,899 gil.", "Done: 999,999,899 gil." },
};

static const char *label(const Menu *m, int row)
{
    static const char *const names[] = { "Start Game", "Game", "Look again", "Next", "Back", "Resume", "Default settings", "Soft Reset", "Return to Launcher", "Exit",
        "Retry", "Memory card 1", "Memory card 2", "New memory card" };

    if (row == ROW_START)
        return !s_usable ? "Look again" : m->kind == SETUP ? "Save & Start Game" : "Start Game";
    return row < OPTIONS ? option_label(row) : row >= ROW_GIVE ? s_gives[row - ROW_GIVE][0] : names[row - ROW_START];
}

static const char *help(const Menu *m, int row)
{
    if (row < OPTIONS)
        return option_help(row);
    if (row >= ROW_GIVE)
        return s_gives[row - ROW_GIVE][1];
    switch (row) {
    case ROW_START: return m->kind == SETUP ? "Hold L while starting OpenSpira to reopen the launcher." : s_lost ? s_missing : s_note;
    case ROW_GAME: case ROW_LOOK: case ROW_NEXT: return s_lost ? s_missing : s_note;
    case ROW_RESUME: return "Back to the game.";
    case ROW_DEFAULTS: return "All settings on all pages of this menu as they were at first, cheats off. Saves and the save mode stay.";
    case ROW_RESET: return "To the first screen of the game. Everything since the last save is lost.";
    case ROW_LAUNCHER: return "Everything since the last save is lost.";
    case ROW_EXIT: return m->kind == PLAYING ? "Everything since the last save is lost." : "";
    case ROW_CARD1: return card_in(0) < 0 ? "This card is not in memorycards/ yet. The game makes and formats it when it looks for saves." : "The card image in the first slot, from memorycards/.";
    case ROW_CARD2: return "The card image in the second slot, from memorycards/.";
    case ROW_NEW_CARD: return "Makes a formatted card of 8 MB in memorycards/ and puts it into a slot. Cards that are there are never changed by this.";
    }
    return "";
}

static int row_at(const Menu *m, int place) { return m->pages[m->page].rows[place]; }

extern const char build_commit[], build_time[]; /* made by the Makefile */

static void draw(const Menu *m)
{
    enum { Y = 57, NOTE = 221, MOST_SHOWN = 11 };
    const int X = m->kind == PLAYING ? 8 : 24, PW = W - 2 * X; /* over the game it takes the whole screen */
    const Page *p = &m->pages[m->page];
    const int row = row_at(m, m->row[m->page]);
    int i, n, y = Y + 3, rows = 0, at = 128, step, top = 0, right = 0;
    char title[60];

    gfx_menu_begin(m->kind == PLAYING ? 1 : 0);
    ui_rect(0, 0, W, H, BACK);
    ui_text_part(X, 6, 3, GOLD, "OpenSpira-PSP", 13);
    snprintf(title, sizeof title, "%s, commit %s", VERSION, build_commit);
    ui_text(W - X - ui_text_width(title, -1), 3, DIM, title);
    ui_text(W - X - ui_text_width(build_time, -1), 17, DIM, build_time);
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
            if ((p->rows[i] < OPTIONS || p->rows[i] == ROW_CARD1) && ui_text_width(text, -1) + 38 > at)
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
            value = option_value(id);
            choices = option_choices(id);
            slider = option_slider(id);
        } else if (id == ROW_GAME) {
            value = s_name;
            choices = s_games;
        } else if (id == ROW_CARD1 || id == ROW_CARD2) {
            value = card_text(id - ROW_CARD1);
            choices = s_cardCount + (id == ROW_CARD2);
        }
        ui_row(X, y, PW - right, step, at, i == m->row[m->page], choices, label(m, id), value);
        if (slider)
            ui_slider(X + PW - 110, y + step / 2 - 2, 80, slider, i == m->row[m->page]);
        y += step;
    }
    ui_text_lines(X, NOTE, PW, 2, m->message || ((s_lost || !s_usable) && row >= ROW_START && row <= ROW_NEXT) ? GOLD : GREY, m->message ? m->message : help(m, row));
    if (m->footer)
        ui_text_part(X, 253, 2, DIM, m->footer, strlen(m->footer));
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
    return hit & CROSS || (step && id == ROW_GAME) ? id : END;
}

/* what is shown may change without a button: the state of the WLAN connection */
static int alive(const Menu *m)
{
    static int count;
    int id = row_at(m, m->row[m->page]);

    return id < OPTIONS && option_alive(id) && ++count % 30 == 0;
}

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

void launcher_frame(void)
{
    static Menu m = { s_playPages, COUNT(s_playPages), .footer = "X: choose    Left / Right: change    L / R: page    O: back", .kind = PLAYING };
    int leave = -1, open = 1, act, asked = 0, i, k;

    if ((uint32_t)(sceKernelGetSystemTimeWide() / 1000000) - pad_used < 900)
        scePowerTick(PSP_POWER_TICK_ALL); /* no dark display or standby in the long scenes without buttons, but still when nobody plays */
    if (s_black) { /* a scene is skipped: a black picture until the next one is drawn */
        s_black = 0;
        gfx_menu_begin(0);
        gfx_menu_show(0);
    }
    if (!pad_menu_requested())
        return;
    hold(HOLD_MENU, 1);
    s_last = 0xFFFF; /* what is held now does nothing here */
    host_memory_report("in the menu");
    prof_save();
    m.message = 0;
    m.page = 0;
    memset(m.row, 0, sizeof m.row);
    draw(&m);
    while (open) {
        uint16_t hit = keys();

        if (hit & CIRCLE || (hit & CHORD && (s_last & CHORD) == CHORD))
            break;
        if (!hit) {
            if (alive(&m))
                draw(&m);
            continue;
        }
        act = menu_keys(&m, hit);
        if (act >= ROW_GIVE)
            m.message = !port_give(act - ROW_GIVE) ? s_gives[act - ROW_GIVE][2] : act == ROW_GIVE + GIVE_WIN ? "Not here: only during a battle." : "Not here: only in the field.";
        switch (act) {
        case ROW_RESUME: open = 0; break;
        case ROW_DEFAULTS:
            m.message = asked ? "Done: all settings of this menu are the usual ones." : "Press X again to set back all settings of this menu.";
            for (i = 0; asked && i < m.count; i++)
                for (k = 0; m.pages[i].rows[k] != END; k++)
                    if (m.pages[i].rows[k] < OPTIONS && there(m.pages[i].rows[k]))
                        option_reset(m.pages[i].rows[k]);
            options_save();
            asked = !asked;
            break;
        case ROW_RESET: port_reset = 1; open = 0; break;
        case ROW_LAUNCHER: leave = 1; open = 0; break;
        case ROW_EXIT: leave = 0; open = 0; break;
        }
        asked &= act == ROW_DEFAULTS;
        if (open)
            draw(&m);
    }
    options_save();
    if (leave >= 0)
        launcher_leave(leave);
    if (port_reset && port_in_menu())
        launcher_restart(); /* the game's menus have a loop of their own: the field would take the reset up after them only */
    gfx_menu_end();
    pad_flush();
    hold(HOLD_MENU, 0);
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
    static const struct { const char *program, *serial, *name; } known[] = {
        { "SCES_504.90", "SCES-50490", "Final Fantasy X (PAL, UK)" },
        { "SCES_504.92", "SCES-50492", "Final Fantasy X (PAL, German)" },
    };
    const char *folder = game_folder(s_chosen) + strlen(host_dir());
    char program[24];
    unsigned i;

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
    for (i = 0; i < sizeof known / sizeof *known && strcmp(known[i].program, program); i++) {}
    if (i == sizeof known / sizeof *known) {
        snprintf(s_note, sizeof s_note, "%s (folder %s) is not supported. OpenSpira needs Final Fantasy X as SCES_504.90 (UK) or SCES_504.92 "
                 "(German).", program, folder);
        return;
    }
    s_usable = 1;
    strcpy(s_name, known[i].name);
    strcpy(s_serial, known[i].serial);
    options_disc(s_serial);
    psp_bin_open(game_folder(s_chosen));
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

/* 0 = the game's data are there */
static int start_game(void)
{
    if (!debug_start) { /* so that the next start needs no menu; another disc in the same place does */
        setting("game", s_game[s_chosen]);
        setting("disc", s_serial);
        setting("setup", "done");
    }
    options_save();
    if (ee_load()) {
        s_usable = 0;
        snprintf(s_note, sizeof s_note, "The game's program on the disc is damaged or changed. Copy the disc image again.");
        return -1;
    }
    g_FFXVideoMode = option_rate;
    if (psp_bin_on && !psp_bin_count())
        osd_note("Title, logos and map are stretched: PSP.BIN is missing.", "Start ffxprep.exe again with your disc image, it adds the file.");
    host_log("launcher: %s, %s pictures a second, frameskip %s, saves %s, movies %s, clock %s, hotkeys %s\n", s_note, option_value(OPT_RATE), option_value(OPT_SKIP),
             option_value(OPT_SAVES), option_value(OPT_MOVIES), option_value(OPT_CLOCK), option_value(OPT_HOTKEYS));
    return 0;
}

/* ---------------------------------------------------------------- the start: straight into the game, the launcher, or the setup */

static void start_menu(int setup)
{
    static Menu m;

    m = setup ? (Menu){ s_setupPages, COUNT(s_setupPages), .footer = "X: choose     Left / Right: change     O: back", .kind = SETUP }
              : (Menu){ s_startPages, COUNT(s_startPages), .footer = "X: choose    Left / Right: change    L / R: page    START: play", .kind = STARTING };
    for (;;) {
        uint16_t hit;
        int act;

        draw(&m);
        while (!(hit = keys()) && !alive(&m)) {}
        if (!hit)
            continue;
        act = menu_keys(&m, hit);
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
        } else if (act == ROW_EXIT) {
            launcher_leave(0);
        }
    }
}

void launcher_run(void)
{
    const char *word = s_told ? s_told : "";
    int i, setup, direct, held = host_buttons() & L;

    options_load();
    find_games();
    open_game();
    if (!s_usable)
        host_log("launcher: %s\n", s_note);
    if (debug_start && s_usable && !start_game())
        return;
    setup = strcmp(config_get("setup", ""), "done") != 0;
    if (s_usable && !s_lost && !setup && strcmp(config_get("disc", s_serial), s_serial)) {
        snprintf(s_missing, sizeof s_missing, "Another disc than last time is in gamedata/%s: %s.", s_game[s_chosen], s_serial);
        s_lost = 1;
    }
    held |= host_buttons() & L; /* L held at the start opens the launcher; keys() counts it only after it was let go */
    direct = !setup && s_usable && !s_lost && (!strcmp(word, "start") || (strcmp(word, "launcher") && !held));
    s_last = 0xFFFF;
    if (!direct || start_game()) {
        find_cards();
        start_menu(setup);
    }
    for (i = 0; i < 2; i++) { /* black while the game loads */
        gfx_menu_begin(0);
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
