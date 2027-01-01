/* "Window Color" on the main menu's page "Config", as in the Windows version (docs/WINDOW_COLOR.md there): four colors, one for each corner, for the
 * menus' background, the message windows and the list of commands in battles; what lies between comes from the GE. It is an addition: when it is off, which is
 * how it begins, the game draws as always. The windows' alpha stays the game's own. Kept in config/settings.ini, not in the saves. */
#include "common.h"
#include "ffx/menu_aeon.h"
#include "ffx/menu_caption.h"
#include "ffx/menu_layout.h"
#include "ffx/menu_queue.h"
#include "ffx/menu_screens.h"
#include "ffx/menu_tk_ext.h"
#include "ffx/menu_tk_ui_ext.h"
#include "ffx/menu_track.h"
#include "ffx/op_pad.h"
#include "ffx/particle_entry.h"
#include "ffx/particle_tables.h"
#include "ffx/port_keys.h"
#include "ffx/tk_sprite.h"

void *TOAdpEasyShapeXYWHC2(void *list, int id, int x, int y, int w, int h, u32 leftColor, u32 rightColor);
void *TOAdpShapePartIndexXYWHC2(void *list, int id, int x, int y, int w, int h, int leftColor, int rightColor);
void TODrawBoxXYWHC2(int x, int y, int w, int h, u32 leftColor, u32 rightColor);
void TkMn2DrawCommonWindow(FlagRec *plate);
void TkMenuDrawRect(int x, int y, int w, int h, u32 colorLeft, u32 colorRight);

typedef struct { u8 corner[4][3]; } Colors; /* upper left, upper right, lower left, lower right: red, green, blue */

static const Colors s_ffx = { { { 0x19, 0, 0x31 }, { 0x34, 0, 0x66 }, { 0x19, 0, 0x31 }, { 0x34, 0, 0x66 } } }; /* the message window's own */
static const Colors s_ff7 = { { { 0, 88, 176 }, { 0, 0, 80 }, { 0, 0, 128 }, { 0, 0, 32 } } };
static const Colors s_xmas = { { { 176, 16, 32 }, { 0, 88, 40 }, { 0, 88, 40 }, { 112, 0, 16 } } };

int port_colors_on;
static Colors s_now = { { { 0x19, 0, 0x31 }, { 0x34, 0, 0x66 }, { 0x19, 0, 0x31 }, { 0x34, 0, 0x66 } } };

/* ---------------------------------------------------------------- the setting: "on 190031 340066 190031 340066" */

void port_colors_reset(void)
{
    port_colors_on = 0;
    s_now = s_ffx;
}

void port_colors_set(const char *text)
{
    int digits = 0;

    port_colors_reset();
    port_colors_on = text[0] == 'o' && text[1] == 'n' && text[2] == ' ';
    while (*text != 0 && *text != ' ') {
        text++;
    }
    for (; *text != 0 && digits < 24; text++) {
        int c = *text | 0x20, value = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
        u8 *to = &s_now.corner[digits / 6][digits % 6 / 2];

        if (value >= 0) {
            *to = digits++ % 2 == 0 ? value << 4 : *to | value;
        } else if (c != ' ') {
            break;
        }
    }
    if (digits != 24) { /* damaged */
        port_colors_reset();
    }
}

const char *port_colors_text(void)
{
    static const char digits[] = "0123456789abcdef";
    static char text[36];
    char *to = text;
    int i, k;

    *to++ = 'o';
    *to++ = port_colors_on ? 'n' : 'f';
    if (!port_colors_on) {
        *to++ = 'f';
    }
    for (i = 0; i < 4; i++) {
        *to++ = ' ';
        for (k = 0; k < 3; k++) {
            *to++ = digits[s_now.corner[i][k] >> 4];
            *to++ = digits[s_now.corner[i][k] & 15];
        }
    }
    *to = 0;
    return text;
}

/* ---------------------------------------------------------------- the windows */

/* The color at x, y of a window of w x h, over its two triangles (the edge between them runs from the upper right to the lower left).
 * full: what the GS takes for "as it is", 0x80 with a texture. */
static u32 color_at(int x, int y, int w, int h, u32 alpha, int full)
{
    const int upper = x * h + y * w <= w * h;
    const u8 *from = s_now.corner[upper ? 0 : 3], *across = s_now.corner[upper ? 1 : 2], *down = s_now.corner[upper ? 2 : 1];
    u32 color = alpha & 0xFF000000;
    int k;

    if (!upper) {
        x = w - x;
        y = h - y;
    }
    for (k = 0; k < 3; k++) {
        int v = from[k] + (across[k] - from[k]) * x / w + (down[k] - from[k]) * y / h;

        v = v < 0 ? 0 : v > 255 ? 255 : v;
        color |= (u32)(v * full / 255) << 8 * k;
    }
    return color;
}

/* for the port's own menu (src/look.c): red, green, blue from the lowest byte; upper left, upper right, lower left, lower right. 0 = the game's colors */
int port_colors_corners(unsigned to[4])
{
    int i;

    for (i = 0; i < 4; i++) {
        to[i] = s_now.corner[i][0] | s_now.corner[i][1] << 8 | s_now.corner[i][2] << 16;
    }
    return port_colors_on;
}

/* Four corners that are written already, in the order of a strip; first and step: words */
static void paint(u32 *at, int step, const int rect[4], int w, int h, u32 left, u32 right, int full)
{
    int i;

    w = w < 1 ? 1 : w;
    h = h < 1 ? 1 : h;
    for (i = 0; i < 4; i++, at += step) {
        u32 color = color_at(rect[0] + (i & 1 ? rect[2] : 0), rect[1] + (i & 2 ? rect[3] : 0), w, h, i & 1 ? right : left, full);

        if (step == 4) { /* A+D: the register's value in the packet's other half */
            at[0] = color;
        } else {
            at[0] = color & 0xFF;
            at[1] = color >> 8 & 0xFF;
            at[2] = color >> 16 & 0xFF;
            at[3] = color >> 24;
        }
    }
}

/* The four pieces of the frame as TOMkpWindowPlain and TOAdpWindowFrame draw them, each with its part of the colors */
void *port_window(void *list, int x, int y, int w, int h, u32 left, u32 right)
{
    static const u8 shapes[4] = { MENU_SHAPE_WINDOW_TOP_LEFT, MENU_SHAPE_WINDOW_TOP, MENU_SHAPE_WINDOW_LEFT, MENU_SHAPE_WINDOW_BODY };
    const MenuShapePart *corner = TOGetEasyShapeAdrs(MENU_SHAPE_WINDOW_TOP_LEFT)->parts;
    const int narrow = w < 16; /* it is just opening */
    int i;

    for (i = 0; i < 4; i += narrow ? 2 : 1) {
        int part[4] = { i & 1 ? corner->w : 0, i & 2 ? corner->h : 0, i & 1 ? w - corner->w : narrow ? w : corner->w, i & 2 ? h - corner->h : corner->h };
        void *next = narrow ? TOAdpShapePartIndexXYWHC2(list, shapes[i], x, y + part[1], w, part[3], left, left)
                            : TOAdpEasyShapeXYWHC2(list, shapes[i], x + part[0], y + part[1], i & 1 ? part[2] : 0, i & 2 ? part[3] : 0, left, right);

        if (next != list) { /* its last twelve quadwords: color, texture, place of each corner */
            paint((u32 *)next - 48, 12, part, w, h, left, right, 0x80);
        }
        list = next;
    }
    return list;
}

/* a plate that is a window: those in the message windows' colors */
void *port_plate_window(void *list, FlagRec *plate)
{
    const s16 *r = plate->rect;

    if (port_colors_on && plate->color0 == g_TOSeqWindowColor0 && plate->color1 == g_TOSeqWindowColor1) {
        return port_window(list, r[0], r[1], r[2], r[3], plate->color0, plate->color1);
    }
    return TOAdpWindowFrame(list, r[0], r[1], r[2], r[3], plate->color0, plate->color1);
}

/* the large window behind the names' letters has other colors */
void port_name_window(FlagRec *plate)
{
    FlagRec window = *plate;

    if (port_colors_on) {
        window.color0 = g_TOSeqWindowColor0;
        window.color1 = g_TOSeqWindowColor1;
    }
    TkMn2DrawCommonWindow(&window);
}

/* a part of the menus' background, which is as large as the screen; packet: where the rectangle was put, behind a quadword */
static void paint_back(GsAdPacket *packet, int x, int y, int w, int h, u32 left, u32 right)
{
    const int part[4] = { x, y, w, h };

    paint((u32 *)&packet[2].reg, 4, part, MENU_SCREEN_W, MENU_SCREEN_H, left, right, 255);
}

void port_menu_back(u32 left, u32 right)
{
    GsAdPacket *packet = g_TkMenuPacketPtr;

    TkMenuDrawRect(0, 0, MENU_SCREEN_W, MENU_SCREEN_H, left, right);
    if (port_colors_on && (left & 0xFFFFFF) != 0) { /* black: the help */
        paint_back(packet, 0, 0, MENU_SCREEN_W, MENU_SCREEN_H, left, right);
    }
}

void port_menu_part(int x, int y, int w, int h, u32 left, u32 right)
{
    GsAdPacket *packet = g_TkMn2DrawCursor;

    TkMn2DrawRect(x, y, w, h, left, right);
    if (port_colors_on) {
        paint_back(packet, x, y, w, h, left, right);
    }
}

/* the list of commands in a battle */
void port_list_box(int x, int y, int w, int h, u32 left, u32 right)
{
    const int all[4] = { 0, 0, w, h }, enabled = g_TOAddPktEnabled;

    g_TOAddPktEnabled = 0; /* what is written stays here until it has its colors */
    TODrawBoxXYWHC2(x, y, w, h, left, right);
    g_TOAddPktEnabled = enabled;
    if (port_colors_on) {
        paint((u32 *)g_TOPktCursor - 32, 8, all, w, h, left, right, 255);
    }
    TOCtrlPkt();
}

/* ---------------------------------------------------------------- the editor */

/* one text behind the other; in the game's code as soon as the page was opened, umlauts are in it already */
enum { T_TITLE, T_HELP, T_CORNER, T_RED, T_CORNERS = T_RED + 3, T_COMMANDS = T_CORNERS + 4, T_HELP_MODE = T_COMMANDS + 5, T_HELP_CORNER, T_HELP_VALUE, T_HELP_COMMANDS };
static char s_english[] = "Window Color\0Set the colors of the window backgrounds.\0Corner\0Red\0Green\0Blue\0Top left\0Top right\0Bottom left\0Bottom right\0"
    "Apply\0Cancel\0FFX\0FF7\0XMAS\0Turn the custom window colors on or off.\0Choose a corner and confirm to change its color.\0"
    "Left / Right change the value (hold: faster).\0Keep these window colors.\0Discard the changes.\0Restore the original FFX colors.\0"
    "Use the original Final Fantasy VII window colors.\0Use festive Christmas window colors.";
static char s_deutsch[] = "Fensterfarbe\0Farben der Fensterhintergr\xCFnde einstellen.\0Ecke\0Rot\0Gr\xCFn\0Blau\0Oben links\0Oben rechts\0Unten links\0Unten rechts\0"
    "\xB8" "bernehmen\0Abbrechen\0FFX\0FF7\0XMAS\0Eigene Fensterfarben ein- oder ausschalten.\0Ecke w\xBDhlen und best\xBDtigen, um ihre Farbe zu \xBDndern.\0"
    "Links / Rechts \xBDndern den Wert (halten: schneller).\0Diese Fensterfarben \xCF" "bernehmen.\0\xA6nderungen verwerfen.\0Originalfarben von FFX wiederherstellen.\0"
    "Fensterfarben von Final Fantasy VII verwenden.\0Festliche Weihnachtsfarben verwenden.";
static char s_nihongo[] = "ウィンドウカラー\0ウィンドウの背景の色を変更します\0位置\0レッド\0グリーン\0ブルー\0左上\0右上\0左下\0右下\0"
    "決定\0キャンセル\0ＦＦⅩ\0ＦＦ７\0ＸＭＡＳ\0ウィンドウカラーを使うかどうか　設定します\0色を変える位置を選んで決定してください\0"
    "左右で数を変更します　おしつづけると速くなります\0このウィンドウカラーに決定します\0変更をキャンセルします\0ＦＦⅩの初期設定に戻します\0"
    "ＦＦ７のウィンドウカラーにします\0クリスマスのウィンドウカラーにします"; /* compiled as Shift-JIS (Makefile) */

static u8 *text_of(int n)
{
    static char *s_texts[LANGUAGES][T_HELP_COMMANDS + 5]; /* each stays where it is, its code may be shorter */
    const int language = port_language();
    char **texts = s_texts[language];

    if (texts[0] == 0) {
        char *text = language == LANGUAGE_JAPANESE ? s_nihongo : language == LANGUAGE_GERMAN ? s_deutsch : s_english;
        int i;

        for (i = 0; i < T_HELP_COMMANDS + 5; i++) {
            char *next = text + strlen(text) + 1;

            port_text(text, language);
            texts[i] = text;
            text = next;
        }
    }
    return (u8 *)texts[n];
}

u8 *port_colors_title(int help) { return text_of(help ? T_HELP : T_TITLE); }

/* place: 0 = on or off, 1..4 = the corners, 5..9 = the commands */
static struct { Colors before; u8 on, open, place, corner, values, channel, byHand, held, way, since; } s_edit;

void port_colors_open(void)
{
    s_edit.before = s_now;
    s_edit.on = port_colors_on;
    s_edit.open = s_edit.place = 1;
    s_edit.corner = s_edit.values = s_edit.channel = s_edit.byHand = 0;
}

static void leave(void)
{
    s_edit.open = 0;
    config_colors();
}

static void toggle(void)
{
    port_colors_on = !port_colors_on;
    s_edit.byHand = 1;
}

static void change_value(int way)
{
    u8 *value = &s_now.corner[s_edit.corner][s_edit.channel];
    int key = s_edit.channel * 2 + (way > 0), now;

    s_edit.held = key == s_edit.way && s_edit.since < 8 ? s_edit.held + (s_edit.held < 20) : 0;
    s_edit.way = key;
    s_edit.since = 0;
    now = *value + way * (s_edit.held < 8 ? 1 : s_edit.held < 20 ? 5 : 15);
    now = now < 0 ? 0 : now > 255 ? 255 : now;
    SndSepPlaySimple(now != *value ? 0x80000001 : 0x80000003);
    *value = now;
    if (!s_edit.byHand) {
        port_colors_on = 1;
    }
}

/* one step of the page while the editor is open; 0 = it is not */
int port_colors_step(u32 pressed, u32 repeated)
{
    static const struct { u8 first, count; } rows[4] = { { 0, 1 }, { 1, 2 }, { 3, 2 }, { 5, 5 } };
    int up = ((repeated & OP_PAD_DOWN) != 0) - ((repeated & OP_PAD_UP) != 0), across = ((repeated & OP_PAD_RIGHT) != 0) - ((repeated & OP_PAD_LEFT) != 0);
    int row, column;

    if (!s_edit.open) {
        return 0;
    }
    s_edit.since += s_edit.since < 100;
    if (s_edit.values) {
        if (pressed & (OP_PAD_CIRCLE | OP_PAD_CROSS)) {
            SndSepPlaySimple(pressed & OP_PAD_CROSS ? 0x80000004 : 0x80000001);
            s_edit.values = 0;
        } else if (up != 0) {
            SndSepPlaySimple(0x80000001);
            s_edit.channel = (s_edit.channel + up + 3) % 3;
        } else if (across != 0) {
            change_value(across);
        }
        return 1;
    }
    if (pressed & OP_PAD_CROSS) { /* what was changed stays; only the command "Cancel" drops it */
        SndSepPlaySimple(0x80000004);
        leave();
        return 1;
    }
    row = s_edit.place == 0 ? 0 : s_edit.place <= 2 ? 1 : s_edit.place <= 4 ? 2 : 3;
    column = s_edit.place - rows[row].first;
    if (up != 0) {
        SndSepPlaySimple(0x80000001);
        row = (row + up) & 3;
        s_edit.place = rows[row].first + (column < rows[row].count ? column : rows[row].count - 1);
    } else if (across != 0) {
        SndSepPlaySimple(0x80000001);
        if (row == 0) {
            toggle();
        } else {
            s_edit.place = rows[row].first + (column + across + rows[row].count) % rows[row].count;
        }
    }
    if (s_edit.place >= 1 && s_edit.place <= 4) {
        s_edit.corner = s_edit.place - 1;
    }
    if (pressed & OP_PAD_CIRCLE) {
        SndSepPlaySimple(0x80000001);
        switch (s_edit.place) {
        case 0:
            toggle();
            break;
        case 5:
            leave();
            break;
        case 6:
            s_now = s_edit.before;
            port_colors_on = s_edit.on;
            leave();
            break;
        case 7:
            port_colors_reset();
            break;
        case 8:
        case 9:
            s_now = s_edit.place == 8 ? s_ff7 : s_xmas;
            port_colors_on = 1;
            break;
        default:
            s_edit.values = 1;
            s_edit.channel = 0;
        }
    }
    return 1;
}

/* the four colors as they are, over a rectangle of its own */
void port_colors_preview(int x, int y, int w, int h)
{
    GsAdPacket *packet = g_TkMn2DrawCursor;
    const int all[4] = { 0, 0, w, h };

    TkMn2DrawRect(x, y, w, h, 0x80000000, 0x80000000);
    paint((u32 *)&packet[2].reg, 4, all, w, h, 0x80000000, 0x80000000, 255);
}

static u8 *number_to(char *to, int n)
{
    if (n >= 100) {
        *to++ = '0' + n / 100;
    }
    if (n >= 10) {
        *to++ = '0' + n / 10 % 10;
    }
    *to++ = '0' + n % 10;
    *to = 0;
    return (u8 *)to;
}

static void option_box(int x, int y, int w)
{
    FlagRec box = g_TkMenuConfigRowPlate;

    box.rect[0] = x;
    box.rect[1] = y;
    box.rect[2] = w;
    box.rect[3] = g_TkMenuConfigRowRect[3];
    box.color0 = g_TkMenuConfigPlateColorA;
    box.color1 = g_TkMenuConfigPlateColorB;
    TkMn2DrawCommonWindow(&box);
}

/* Each of the eight rows is one of the page's plates: on or off; the four corners over two rows; red, green, blue; the corner's color; the commands. */
int port_colors_draw(void)
{
    const int step = g_TkMenuConfigRowStepY - 5, w = g_TkMenuConfigRowRect[2], h = g_TkMenuConfigRowRect[3], down = g_TkMenuConfigRowPos[1];
    const int left = g_TkMenuConfigRowPlate.rect[0], titles = left + g_TkMenuConfigOptionPos[0], x = left + g_TkMenuConfigRowPos[0];
    const u8 *color = s_now.corner[s_edit.corner];
    int row, i, width;

    if (!s_edit.open) {
        return 0;
    }
    for (row = 0; row < 8; row++) {
        FlagRec plate = g_TkMenuConfigRowPlate;
        int top, y, words, title = -1, here = 0;

        plate.rect[1] += row * step;
        top = plate.rect[1];
        y = top + down;       /* the box */
        words = y + down;     /* the texts in it */
        if (row != 2) {
            TkMn2DrawCommonPlateR(&plate);
        }
        switch (row) {
        case 0:
            title = T_TITLE;
            here = !s_edit.values && s_edit.place == 0;
            option_box(x, y, w);
            for (i = 0; i < 2; i++) {
                u8 *text = TkMenuConfigMes(g_TkMenuConfigRowListOtherLangNoHdd[1]->options[i].msg);
                int at;

                width = TkMn2StringWidth(text);
                at = x + (i + 1) * w / 3 - width / 2;
                TkMn2DrawMesL(at, words, text, 0);
                if (i == !port_colors_on) {
                    TkMn2DrawEntryBar(8, at, words, width);
                }
            }
            break;
        case 1: {
            int height = step + h;

            title = T_CORNER;
            plate.rect[1] += step;
            TkMn2DrawCommonPlateR(&plate);
            TkMn2DrawRect(x - 1, y - 1, w + 2, height + 2, 0x80101010, 0x80101010);
            port_colors_preview(x, y, w, height);
            for (i = 0; i < 4; i++) {
                u8 *text = text_of(T_CORNERS + i);
                int at, line = i < 2 ? y + 4 : y + height - 20;

                width = TkMn2StringWidth(text);
                at = i & 1 ? x + w - width - 12 : x + 30;
                TkMn2DrawMesL(at, line, text, 0);
                if (i == s_edit.corner && (s_edit.values || (s_edit.place >= 1 && s_edit.place <= 4))) {
                    TkMn2DrawEntryBar(9 + i / 2, at, line, width);
                    if (!s_edit.values) {
                        TkMn2DrawHandCursor(at, line, 0);
                    }
                }
            }
            break;
        }
        case 3:
        case 4:
        case 5: {
            const int channel = row - 3, value = color[channel], length = w - 90;
            char number[4];

            title = T_RED + channel;
            here = s_edit.values && s_edit.channel == channel;
            option_box(x, y, w);
            TkMn2DrawRect(x + 16, y + h / 2 - 3, length, 6, 0x80181818, 0x80181818);
            if (value > 0) {
                TkMn2DrawRect(x + 16, y + h / 2 - 3, length * value / 255, 6, 0x80000000, 0x80000000 | 0xFFu << 8 * channel);
            }
            number_to(number, value);
            TkMn2DrawMesL(x + w - 16 - TkMn2StringWidth((u8 *)number), words, (u8 *)number, !here);
            break;
        }
        case 6: {
            const u32 word = 0x80000000 | color[2] << 16 | color[1] << 8 | color[0];
            char values[24], *to = values;

            title = T_CORNERS + s_edit.corner;
            option_box(x, y, w);
            TkMn2DrawRect(x + 16, y + 4, 60, h - 8, word, word);
            for (i = 0; i < 3; i++) {
                __builtin_strcpy(to, port_language() == LANGUAGE_JAPANESE ? &"Ｒ　\0Ｇ　\0Ｂ　"[i * 5] : &"R \0G \0B "[i * 3]);
                port_text(to, port_language());
                to += strlen(to);
                to = (char *)number_to(to, color[i]);
                if (i < 2) {
                    *to++ = port_code_of(' ');
                    *to++ = port_code_of(' ');
                }
            }
            *to = 0;
            TkMn2DrawMesL(x + 92, words, (u8 *)values, 0);
            break;
        }
        case 7: {
            const int from = titles + 8, wide = x + w - from;
            int gap = wide, at;

            option_box(from, y, wide);
            for (i = 0; i < 5; i++) {
                gap -= TkMn2StringWidth(text_of(T_COMMANDS + i));
            }
            gap /= 6;
            at = from + gap;
            for (i = 0; i < 5; i++) {
                u8 *text = text_of(T_COMMANDS + i);

                width = TkMn2StringWidth(text);
                TkMn2DrawMesL(at, words, text, 0);
                if (!s_edit.values && s_edit.place == 5 + i) {
                    TkMn2DrawEntryBar(15, at, words, width);
                    TkMn2DrawHandCursor(at, words, 0);
                }
                at += width + gap;
            }
            break;
        }
        }
        if (title >= 0) {
            TkMn2DrawMesL(titles, top + g_TkMenuConfigOptionPos[1], text_of(title), 0);
            if (here) {
                TkMn2DrawHandCursor(titles, top + g_TkMenuConfigOptionPos[1], 0);
            }
        }
        TkMn2DrawKickSyncPacket2();
    }
    TkMenuSetHelpMessage(text_of(s_edit.values ? T_HELP_VALUE : s_edit.place == 0 ? T_HELP_MODE : s_edit.place >= 5 ? T_HELP_COMMANDS + s_edit.place - 5 : T_HELP_CORNER));
    return 1;
}
