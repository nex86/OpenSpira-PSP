/* The page "Config" of the main menu: first the windows' colors (port_colors.c), then the game's own rows, below them those of the port that a player would look for there: volumes, autosave,
 * hotkeys and boosters. They are the same settings as in the port's own menu (src/options.c), in the words and letters of the disc. The
 * last row sets all of this page back, the others of the port's menu stay. The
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

enum { GAMES_ROWS = 7, OWN = 0x1000, SHOWN = 8 };

typedef struct {
    char title[2][20], help[2][72]; /* English, German; in the game's code as soon as the page was opened */
    char values[3][2][12];          /* none = "ON" and "OFF" of the game's own rows, or a volume */
} Words;

/* in the order of CONFIG_... ; umlauts in the game's code */
static Words s_words[CONFIG_ROWS] = {
    { { "Music", "Musik" }, { "Volume of the music.", "Lautst\xBDrke der Musik." } },
    { { "Effects", "Effekte" }, { "Volume of the sound effects.", "Lautst\xBDrke der Ger\xBDusche." } },
    { { "Voices", "Stimmen" }, { "Volume of the voices.", "Lautst\xBDrke der Stimmen." } },
    { { "Movies", "Filme" }, { "Volume of the movies.", "Lautst\xBDrke der Filme." } },
    { { "Autosave", "Autospeichern" }, { "Saves every 5 minutes and after each boss.", "Speichert alle 5 Minuten und nach jedem Boss." } },
    { { "Hotkeys", "Tastenk\xCFrzel" }, { "L+SELECT: skip, L+Up+Triangle: free camera. Always L+START: menu.",
        "L+SELECT: weiter, L+Oben+Dreieck: Kamera. Immer L+START: Men\xCF." } },
    { { "Game speed", "Spieltempo" }, { "The whole game runs faster, but not its movies.", "Das ganze Spiel l\xBDuft schneller, nur die Filme nicht." },
        { { "1x", "1x" }, { "2x", "2x" }, { "4x", "4x" } } },
    { { "Supercharge", "Volle Kraft" }, { "HP, MP and Overdrive are full at the start of each turn.", "HP, MP und Ekstase sind zu Beginn jedes Zuges voll." } },
    { { "Random battles", "Zufallsk\xBDmpfe" }, { "Battles of the story always take place.", "K\xBDmpfe der Handlung finden immer statt." },
        { { "Normal", "Normal" }, { "None", "Keine" }, { "Double", "Doppelt" } } },
    { { "Auto-Battle", "Auto-Kampf" }, { "The party attacks by itself.", "Die Gruppe greift von selbst an." } },
};

void port_colors_open(void);
int port_colors_draw(void);
u8 *port_colors_title(int help);
void port_colors_preview(int x, int y, int w, int h);

enum { RESET = CONFIG_ROWS, COLORS, ITEMS }; /* the row behind the settings, and the first one */
static Words s_reset = { { "Default settings", "Standardwerte" }, { "Sets back all settings on this page.", "Setzt alle Einstellungen dieser Seite zur\xCF" "ck." },
    { { "Press X", "X dr\xCF" "cken" }, { "X: sure?", "X: sicher?" }, { "Done", "Fertig" } } };
static int s_asked; /* 1 = X was pressed, 2 = done */

static MenuConfigItem s_items[ITEMS];
static MenuConfigItem *s_list[GAMES_ROWS + ITEMS];
static int s_top, s_moved, s_german;

static void in_code(char *text)
{
    for (; *text != 0; text++) {
        *text = port_code_of(*text);
    }
}

static void words_in_code(Words *w)
{
    int k;

    for (k = 0; k < 2; k++) {
        in_code(w->title[k]);
        in_code(w->help[k]);
        in_code(w->values[0][k]);
        in_code(w->values[1][k]);
        in_code(w->values[2][k]);
    }
}

static Words *words_of(int row) { return row == RESET ? &s_reset : &s_words[row]; }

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
        for (i = 0; i < CONFIG_ROWS; i++) {
            words_in_code(&s_words[i]);
        }
        words_in_code(&s_reset);
    }
    s_german = port_german();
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
    s_asked = 0;
    g_TkMenuConfigRowList = s_list;
    g_TkMenuConfigRows = n;
    s_top = 0;
}

u8 *port_config_text(int id) { return id == OWN + COLORS ? port_colors_title(0) : id >= OWN ? (u8 *)words_of(id - OWN)->title[s_german] : TkMenuConfigMes(id); }

/* a volume moves on while the button is held */
u32 port_config_pad(u32 pressed, u32 repeated)
{
    MenuConfigItem *item = g_TkMenuConfigRowList[g_TkMenuConfigCursor];

    return item->title >= OWN && item->count > 3 ? repeated : pressed;
}

/* the first row that is shown; called once for each picture */
int port_config_top(void)
{
    int row = g_TkMenuConfigCursor, top = s_top;

    if (row < top) {
        top = row;
    } else if (row >= top + SHOWN) {
        top = row - SHOWN + 1;
    }
    s_moved = top != s_top;
    s_top = top;
    return top;
}

void port_config_scroll_bar(void)
{
    /* right of the blue strip, which would hide it */
    TkMn2DrawVertBar(496, g_TkMenuConfigRowPlate.rect[1], 8, SHOWN * (g_TkMenuConfigRowStepY - 5) - 5, s_top, SHOWN,
                     g_TkMenuConfigRows);
}

/* The stroke below the chosen word is drawn from left to right when it comes to another place, but not when the whole list has moved. */
void port_config_bar(int row, int x, int y, int width)
{
    (s_moved ? TkMn2DrawWindowEntryBar : TkMn2DrawEntryBar)(row % 16, x, y, width);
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
        TkMenuSetHelpMessage(words == 0 ? port_colors_title(1) : (u8 *)words->help[s_german]);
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
        in_code(number);
        TkMn2DrawRect(left, y + 8, BAR, 6, 0x80504840, 0x80504840);
        if (percent > 0) {
            TkMn2DrawRect(left, y + 8, BAR * percent / 100, 6, 0x802068C8, 0x803098F0);
        }
        TkMn2DrawMesL(left + BAR + 14, y, (u8 *)number, 0);
        return 1;
    }
    for (i = 0; i < item->count; i++) {
        u8 *text = item->count == 1 ? (u8 *)words->values[s_asked][s_german] : item->count == 2 ? TkMenuConfigMes(g_TkMenuConfigRowListOtherLangNoHdd[1]->options[i].msg) : (u8 *)words->values[i][s_german];
        int width = TkMn2StringWidth(text), at = x + (i + 1) * w / (item->count + 1) - width / 2;

        TkMn2DrawMesL(at, y, text, 0);
        if (i == item->selection && item->count > 1) {
            port_config_bar(row, at, y, width);
        }
    }
    return 1;
}
