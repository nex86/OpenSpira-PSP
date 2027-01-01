/* The page "Config" of the main menu: first the game's own rows, below them three of the port, the same as in the ports for PS2 and Xbox: the windows' colors
 * (port_colors.c), the port's own menu, which L + Start opens, too, and the defaults of everything. In the letters and the language of the disc. The list is longer
 * than the screen now and moves with the cursor. The PS2's row "Vibration" is not there: a PSP has none. */
#include "common.h"
#include "ffx/menu_aeon.h"
#include "ffx/menu_tk_ui_ext.h"
#include "ffx/particle_entry.h"
#include "ffx/menu_tk_ext.h"
#include "ffx/particle_tables.h"
#include "ffx/tk_sprite.h"
#include "ffx/op_pad.h"
#include "ffx/port_keys.h"
#include "port_menu.h"

enum { GAMES_ROWS = 7 /* and on the International disc its language */, OWN = 0x1000 };
enum { SOUND_CURSOR = 0x80000001 };

/* In the game's code as soon as the page was opened; this file's strings are compiled as Shift-JIS (Makefile). Umlauts are in the game's code already. */
static struct { char title[LANGUAGES][32], help[LANGUAGES][72]; } s_words[CONFIG_ROWS] = {
    [CONFIG_COLORS] = { { "Window Color", "Fensterfarbe", "ウィンドウカラー" }, { "Your own colors for the windows and the background.", "Eigene Farben f\xCFr die Fenster und den Hintergrund.", "ウィンドウと背景の色を変更します" } },
    [CONFIG_ADVANCED] = { { "Advanced Config", "Advanced Config", "Ａｄｖａｎｃｅｄ　Ｃｏｎｆｉｇ" }, { "Graphics, sound, boosters, cheats and debug functions.", "Grafik, Ton, Booster, Cheats und Debug-Funktionen.", "グラフィック　サウンド　ブースト　チートなどの設定です" } },
    [CONFIG_DEFAULTS] = { { "Restore Defaults", "Standardwerte", "初期設定" }, { "Resets all options of this menu.", "Setzt alle Optionen dieses Men\xCFs zur\xCF" "ck.", "このメニューの設定をすべて元に戻します" } },
};
static char s_question[LANGUAGES][3][40] = {    /* its lines */
    { "Set all options of this menu to their", "defaults? This also resets all Advanced", "Config. Your saves do not change." },
    { "Alle Optionen dieses Men\xCFs zur\xCF" "ck-", "setzen? Auch alles in Advanced Config.", "Die Spielst\xBDnde bleiben, wie sie sind." },
    { "すべての設定を元に戻しますか？", "Ａｄｖａｎｃｅｄ　Ｃｏｎｆｉｇも", "元に戻ります" },
};
static char s_answers[LANGUAGES][2][12] = { { "Yes", "No" }, { "Ja", "Nein" }, { "はい", "いいえ" } };

void port_colors_open(void);
int port_colors_draw(void);

static MenuConfigItem s_items[CONFIG_ROWS];
static MenuConfigItem *s_list[GAMES_ROWS + 1 + CONFIG_ROWS];
static int s_games, s_top, s_moved, s_closed, s_asks;

/* The language of the texts now: the row "Language" changes it while the page is open. The words of each get into the game's code when it is needed first. */
static int language(void)
{
    static u8 s_ready[LANGUAGES];
    const int k = port_language();
    int i;

    if (!s_ready[k]) {
        s_ready[k] = 1;
        for (i = 0; i < CONFIG_ROWS; i++) {
            port_text(s_words[i].title[k], k);
            port_text(s_words[i].help[k], k);
            port_text(s_question[k][i], k);
        }
        port_text(s_answers[k][0], k);
        port_text(s_answers[k][1], k);
    }
    return k;
}

static void nothing(MenuConfigItem *item) { (void)item; }

static int row_of(MenuConfigItem *item) { return item->title - OWN; }

/* The three lines in one text, a line ends with 3 in the game's code. */
static void ask(void)
{
    static u8 text[3 * 40 + 4];
    const int in = language();
    int i, n = 0, k;

    for (i = 0; i < 3; i++) {
        for (k = 0; s_question[in][i][k] != 0; k++) {
            text[n++] = s_question[in][i][k];
        }
        text[n++] = i < 2 ? 3 : 0;
    }
    s_asks = 1;
    TkMenuOpenSubCmdWindow(text, (u8 *)s_answers[in][0], (u8 *)s_answers[in][1]);
}

/* The first word of each of the game's own rows is what a new game has. The language stays. */
static void all_defaults(void)
{
    int i;

    config_defaults();
    for (i = 0; i < GAMES_ROWS; i++) {
        s_list[i]->selection = 0;
        s_list[i]->apply(s_list[i]);
    }
    for (i = 0; i < s_games; i++) {             /* whether a row can be used depends on others */
        s_list[i]->initialize(s_list[i]);
    }
}

/* one step of the page: 1 = the question is open and has the buttons */
int port_config_step(void)
{
    Task *window;
    int yes;

    if (!s_asks) {
        return 0;
    }
    window = TOMenuGetYesNoWindow();
    if (window != 0 && window->selectionStep == 0) {
        return 1;
    }
    yes = window != 0 && window->selectionStep > 0 && window->results[0] == 0;
    TOMenuCloseYesNoWindow();
    s_asks = 0;
    if (yes) {
        all_defaults();
    }
    return 1;
}

/* the button that confirms; 1 = it was for a row of the port */
int port_config_confirm(u32 pressed)
{
    if (!(pressed & OP_PAD_CIRCLE)) {
        return 0;
    }
    switch (row_of(g_TkMenuConfigRowList[g_TkMenuConfigCursor])) {
    case CONFIG_COLORS: port_colors_open(); return 1;
    case CONFIG_ADVANCED: pad_menu_request(1); return 0; /* its click comes when it is there */
    case CONFIG_DEFAULTS: ask(); return 1;
    }
    return 0;
}

/* before the page is opened: its list instead of the game's */
void port_config_rows(void)
{
    int i;

    __builtin_memcpy(s_list, g_TkMenuConfigRowListOtherLangNoHdd, GAMES_ROWS * sizeof *s_list);
    s_games = GAMES_ROWS;
#ifdef FFX_TARGET_JP_INTL
    s_list[s_games++] = g_TkMenuConfigRowListJpNoHdd[8]; /* English or Japanese: the game reads the texts anew when the page closes */
#endif
    for (i = 0; i < CONFIG_ROWS; i++) {
        s_items[i] = (MenuConfigItem){ .title = OWN + i, .count = 1, .initialize = nothing, .apply = nothing, .enabled = 1 };
        s_list[s_games + i] = &s_items[i];
    }
    s_closed = port_menu_closed;
    s_asks = s_top = 0;
    g_TkMenuConfigRowList = s_list;
    g_TkMenuConfigRows = s_games + CONFIG_ROWS;
}

u8 *port_config_text(int id) { return id >= OWN ? (u8 *)s_words[id - OWN].title[language()] : TkMenuConfigMes(id); }

/* left and right have nothing to change on a row of the port */
int port_config_plain(void) { return g_TkMenuConfigRowList[g_TkMenuConfigCursor]->title >= OWN; }

/* the first row that is shown; called once for each picture */
int port_config_top(void)
{
    int i, row = g_TkMenuConfigCursor, top = s_top;

    if (s_closed != port_menu_closed) { /* the port's menu was open: what these rows show may depend on it */
        s_closed = port_menu_closed;
        for (i = 0; i < s_games; i++) {
            s_list[i]->initialize(s_list[i]);
        }
    }
    if (row < top) {
        top = row;
    } else if (row >= top + CONFIG_SHOWN) {
        top = row - CONFIG_SHOWN + 1;
    }
    s_moved = top != s_top;
    s_top = top;
    return top;
}

void port_config_scroll_bar(void)
{
    /* right of the blue strip, which would hide it */
    TkMn2DrawVertBar(496, g_TkMenuConfigRowPlate.rect[1], 8, CONFIG_SHOWN * (g_TkMenuConfigRowStepY - 5) - 5, s_top, CONFIG_SHOWN,
                     g_TkMenuConfigRows);
}

/* The stroke below the chosen word is drawn from left to right when it comes to another place, but not when the whole list has moved. */
void port_config_bar(int row, int x, int y, int width)
{
    (s_moved ? TkMn2DrawWindowEntryBar : TkMn2DrawEntryBar)(row % 16, x, y, width);
}

int port_config_wider(MenuConfigItem *item) { return item->title >= OWN && language() == LANGUAGE_JAPANESE ? 40 : 0; }

/* the rows of the port have nothing beside their names */
int port_config_alone(MenuConfigItem *item, int row)
{
    if (item->title < OWN) {
        return 0;
    }
    if (row == g_TkMenuConfigCursor) {
        TkMenuSetHelpMessage((u8 *)s_words[row_of(item)].help[language()]);
    }
    return 1;
}
