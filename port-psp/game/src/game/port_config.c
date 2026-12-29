/* The page "Config" of the main menu: first the windows' colors (port_colors.c), then the game's own rows, below them those of the port that a player would look for there: volumes, autosave,
 * hotkeys and boosters. They are the same settings as in the port's own menu (src/options.c), in the words and letters of the disc. The
 * row before the last sets all of this page back, the others of the port's menu stay; the last one opens that menu. The
 * list is longer than the screen now and moves with the cursor. The PS2's row "Vibration" is not there: a PSP has none. */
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

enum { GAMES_ROWS = 7, OWN = 0x1000 };

typedef struct {
    char title[LANGUAGES][28], help[LANGUAGES][72]; /* in the game's code as soon as the page was opened; this file's strings are compiled as Shift-JIS (Makefile) */
    char values[3][LANGUAGES][12];          /* none = "ON" and "OFF" of the game's own rows, or a volume */
} Words;

/* in the order of CONFIG_... ; umlauts in the game's code. The International disc confirms with the circle: words_in_code() changes the X. */
static Words s_words[CONFIG_ROWS] = {
    { { "Music", "Musik", "音楽" }, { "Volume of the music.", "Lautst\xBDrke der Musik.", "音楽の音量を変更します" } },
    { { "Effects", "Effekte", "効果音" }, { "Volume of the sound effects.", "Lautst\xBDrke der Ger\xBDusche.", "効果音の音量を変更します" } },
    { { "Voices", "Stimmen", "ボイス" }, { "Volume of the voices.", "Lautst\xBDrke der Stimmen.", "ボイスの音量を変更します" } },
    { { "Movies", "Filme", "ムービー" }, { "Volume of the movies.", "Lautst\xBDrke der Filme.", "ムービーの音量を変更します" } },
    { { "Autosave", "Autospeichern", "オートセーブ" }, { "Saves every 5 minutes and after each boss.", "Speichert alle 5 Minuten und nach jedem Boss.", "５分ごとと　ボスを倒したあとに　自動でセーブします" } },
    { { "Hotkeys", "Tastenk\xCFrzel", "ショートカット" }, { "L+SELECT: skip, L+Up+Triangle: free camera. Always L+START: menu.",
        "L+SELECT: weiter, L+Oben+Dreieck: Kamera. Immer L+START: Men\xCF.",
        "Ｌ＋ＳＥＬＥＣＴ：スキップ　Ｌ＋ＳＴＡＲＴ：設定" } },
    { { "Game speed", "Spieltempo", "ゲームスピード" }, { "The whole game runs faster, but not its movies.", "Das ganze Spiel l\xBDuft schneller, nur die Filme nicht.", "ゲーム全体が速くなります　ムービーはそのままです" },
        { { "1x", "1x", "１倍" }, { "2x", "2x", "２倍" }, { "4x", "4x", "４倍" } } },
    { { "Supercharge", "Volle Kraft", "フルパワー" }, { "HP, MP and Overdrive are full at the start of each turn.", "HP, MP und Ekstase sind zu Beginn jedes Zuges voll.", "ターンの始めにＨＰとＭＰとオーバードライブが最大になります" } },
    { { "Random battles", "Zufallsk\xBDmpfe", "エンカウント" }, { "Battles of the story always take place.", "K\xBDmpfe der Handlung finden immer statt.", "イベントのバトルはかならず発生します" },
        { { "Normal", "Normal", "ふつう" }, { "None", "Keine", "なし" }, { "Double", "Doppelt", "２倍" } } },
    { { "Auto-Battle", "Auto-Kampf", "オートバトル" }, { "The party attacks by itself.", "Die Gruppe greift von selbst an.", "パーティが自動で攻撃します" } },
};

void port_colors_open(void);
int port_colors_draw(void);
u8 *port_colors_title(int help);
void port_colors_preview(int x, int y, int w, int h);

enum { RESET = CONFIG_ROWS, COLORS, ADVANCED, ITEMS }; /* the row behind the settings, the first one, the last one */
static Words s_reset = { { "Default settings", "Standardwerte", "初期設定" }, { "Sets back all settings on this page.", "Setzt alle Einstellungen dieser Seite zur\xCF" "ck.", "このページの設定をすべて元に戻します" },
    { { "Press X", "X dr\xCF" "cken", "決定" }, { "X: sure?", "X: sicher?", "もういちど" }, { "Done", "Fertig", "完了" } } };
static Words s_advanced = { { "Advanced Port Settings", "Erweiterte Einstellungen", "ポートの設定" }, { "All settings of OpenSpira. L+START opens them, too.", "Alle Einstellungen von OpenSpira. Auch mit L+START.", "ＯｐｅｎＳｐｉｒａの全設定を開きます　Ｌ＋ＳＴＡＲＴでも開きます" } };
static int s_closed;
static int s_asked; /* 1 = X was pressed, 2 = done */

static MenuConfigItem s_items[ITEMS];
static MenuConfigItem *s_list[GAMES_ROWS + ITEMS];
static int s_top, s_moved, s_language;

static void words_in_code(Words *w)
{
    int k = s_language;

    if (k == LANGUAGE_ENGLISH && TOGetFFXLang() == 0) { /* the International disc confirms with the circle */
        if (w == &s_reset) {
            w->values[0][k][6] = w->values[1][k][0] = 'O';
        }
    }
    port_text(w->title[k], k);
    port_text(w->help[k], k);
    port_text(w->values[0][k], k);
    port_text(w->values[1][k], k);
    port_text(w->values[2][k], k);
}

static Words *words_of(int row) { return row == RESET ? &s_reset : row == ADVANCED ? &s_advanced : &s_words[row]; }

static int row_of(MenuConfigItem *item) { return item->title - OWN; }

/* which of the row's words is chosen: ON is the left one on this page, OFF the right one */
static int chosen(MenuConfigItem *item)
{
    int value = config_row(row_of(item), 0);

    return item->count == 2 ? !value : value;
}

static void read_row(MenuConfigItem *item)
{
    item->selection = chosen(item);
    item->enabled = 1;
}

/* the page has moved the selection already, and round at the ends */
static void apply_row(MenuConfigItem *item)
{
    int row = row_of(item), step = item->selection - chosen(item);

    if (step > 1 || step < -1) {
        step = row <= CONFIG_MOVIES ? 0 : step > 0 ? -1 : 1;
    }
    if (step != 0) {
        config_row(row, step);
    }
    item->selection = chosen(item);
}

static void nothing(MenuConfigItem *item) { (void)item; }

static void read_colors(MenuConfigItem *item) { item->selection = !port_colors_on; }

static void apply_colors(MenuConfigItem *item)
{
    port_colors_on = !item->selection;
    config_colors();
}

/* X on the first row: its editor. On the last row, twice: all as it was. The first word of each of the game's own rows is what a new game has. */
int port_config_confirm(u32 pressed)
{
    int i, row = row_of(g_TkMenuConfigRowList[g_TkMenuConfigCursor]);

    if (row != RESET) {
        s_asked = 0;
        if (row == COLORS && (pressed & OP_PAD_CIRCLE)) {
            port_colors_open();
            return 1;
        }
        if (row == ADVANCED && (pressed & OP_PAD_CIRCLE)) {
            pad_menu_request(); /* its click comes when it is there */
        }
        return 0;
    }
    if (!(pressed & OP_PAD_CIRCLE) || s_asked == 2) {
        return 0;
    }
    if (++s_asked == 2) {
        config_row(CONFIG_RESET, 0);
        for (i = 0; i < g_TkMenuConfigRows; i++) {
            MenuConfigItem *item = s_list[i];

            if (item->title < OWN) {
                item->selection = 0;
                item->apply(item);
            }
            item->initialize(item);
        }
    }
    return 1;
}

/* before the page is opened: its list instead of the game's */
void port_config_rows(void)
{
    static int ready;
    int i, n = GAMES_ROWS + 1;

    if (!ready) {
        ready = 1;
        s_language = port_language(); /* stays as long as the program runs */
        for (i = 0; i < CONFIG_ROWS; i++) {
            words_in_code(&s_words[i]);
        }
        words_in_code(&s_reset);
        words_in_code(&s_advanced);
    }
    s_items[COLORS] = (MenuConfigItem){ .title = OWN + COLORS, .count = 2, .initialize = read_colors, .apply = apply_colors, .enabled = 1 };
    s_list[0] = &s_items[COLORS];
    __builtin_memcpy(s_list + 1, g_TkMenuConfigRowListOtherLangNoHdd, GAMES_ROWS * sizeof *s_list);
    for (i = 0; i < CONFIG_ROWS; i++) {
        MenuConfigItem *item = &s_items[i];

        if (config_row(i, 0) < 0) {
            continue;
        }
        item->title = OWN + i;
        item->count = i <= CONFIG_MOVIES ? 11 : s_words[i].values[0][0][0] != 0 ? 3 : 2;
        item->initialize = read_row;
        item->apply = apply_row;
        s_list[n++] = item;
    }
    s_items[RESET] = (MenuConfigItem){ .title = OWN + RESET, .count = 1, .initialize = nothing, .apply = nothing, .enabled = 1 };
    s_list[n++] = &s_items[RESET];
    s_items[ADVANCED] = (MenuConfigItem){ .title = OWN + ADVANCED, .count = 1, .initialize = nothing, .apply = nothing, .enabled = 1 };
    s_list[n++] = &s_items[ADVANCED];
    s_closed = port_menu_closed;
    s_asked = 0;
    g_TkMenuConfigRowList = s_list;
    g_TkMenuConfigRows = n;
    s_top = 0;
}

u8 *port_config_text(int id) { return id == OWN + COLORS ? port_colors_title(0) : id >= OWN ? (u8 *)words_of(id - OWN)->title[s_language] : TkMenuConfigMes(id); }

/* a volume moves on while the button is held */
u32 port_config_pad(u32 pressed, u32 repeated)
{
    MenuConfigItem *item = g_TkMenuConfigRowList[g_TkMenuConfigCursor];

    return item->title >= OWN && item->count > 3 ? repeated : pressed;
}

/* the first row that is shown; called once for each picture */
int port_config_top(void)
{
    int i, row = g_TkMenuConfigCursor, top = s_top;

    if (s_closed != port_menu_closed) { /* the port's menu was open and may have changed them */
        s_closed = port_menu_closed;
        for (i = 0; i < g_TkMenuConfigRows; i++) {
            if (s_list[i]->title >= OWN) {
                s_list[i]->initialize(s_list[i]);
            }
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

/* "Advanced Port Settings" is longer than the other names and has nothing beside it */
int port_config_wider(MenuConfigItem *item) { return item->title == OWN + ADVANCED ? 40 : 0; }

int port_config_alone(MenuConfigItem *item, int row)
{
    if (item->title != OWN + ADVANCED) {
        return 0;
    }
    if (row == g_TkMenuConfigCursor) {
        TkMenuSetHelpMessage((u8 *)s_advanced.help[s_language]);
    }
    return 1;
}

/* the right half of a row of the port; plate: its window. 0 = it is one of the game's */
int port_config_values(MenuConfigItem *item, int row, FlagRec *plate)
{
    int i, x = plate->rect[0], y = plate->rect[1] + g_TkMenuConfigRowPos[1], w = g_TkMenuConfigRowRect[2];
    Words *words;

    if (item->title < OWN) {
        return 0;
    }
    if (item->title == OWN + COLORS) {
        words = 0;
        item->selection = !port_colors_on; /* the editor changes it, too */
        port_colors_preview(x + w - 36, plate->rect[1] + 3, 30, g_TkMenuConfigRowRect[3] - 6);
    } else {
        words = words_of(row_of(item));
    }
    if (row == g_TkMenuConfigCursor) {
        TkMenuSetHelpMessage(words == 0 ? port_colors_title(1) : (u8 *)words->help[s_language]);
    }
    if (item->count > 3) {
        enum { BAR = 120 };
        char number[8];
        int left = x + w / 2 - 80, percent = item->selection * 10;

        i = 0;
        if (percent >= 100) {
            number[i++] = '1';
        }
        if (percent >= 10) {
            number[i++] = '0' + percent / 10 % 10;
        }
        number[i++] = '0';
        number[i++] = '%';
        number[i] = 0;
        port_text(number, LANGUAGE_ENGLISH); /* digits and % have the same codes in Japanese */
        TkMn2DrawRect(left, y + 8, BAR, 6, 0x80504840, 0x80504840);
        if (percent > 0) {
            TkMn2DrawRect(left, y + 8, BAR * percent / 100, 6, 0x802068C8, 0x803098F0);
        }
        TkMn2DrawMesL(left + BAR + 14, y, (u8 *)number, 0);
        return 1;
    }
    for (i = 0; i < item->count; i++) {
        u8 *text = item->count == 1 ? (u8 *)words->values[s_asked][s_language] : item->count == 2 ? TkMenuConfigMes(g_TkMenuConfigRowListOtherLangNoHdd[1]->options[i].msg) : (u8 *)words->values[i][s_language];
        int width = TkMn2StringWidth(text), at = x + (i + 1) * w / (item->count + 1) - width / 2;

        TkMn2DrawMesL(at, y, text, 0);
        if (i == item->selection && item->count > 1) {
            port_config_bar(row, at, y, width);
        }
    }
    return 1;
}
