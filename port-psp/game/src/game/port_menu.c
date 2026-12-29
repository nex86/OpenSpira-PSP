/* For the port's menu in the look of the game's Config: how that page is made and where its letters and shapes are. See port_menu.h. */
#include "common.h"
#include "ffx/menu_aeon.h"
#include "ffx/menu_caption.h"
#include "ffx/menu_layout.h"
#include "ffx/menu_queue.h"
#include "ffx/menu_tk_ui_ext.h"
#include "ffx/menu_track.h"
#include "ffx/particle_entry.h"
#include "ffx/tk_sprite.h"
#include "port_menu.h"

extern int g_TOCursorColorHand;
extern int g_TkMenuMainPlateAColor0, g_TkMenuMainPlateAColor1, g_TkMenuMainPlateBColor0, g_TkMenuMainPlateBColor1;
extern const char g_TOSeqKeyColMenuBg0[], g_TOSeqKeyColMenuBg1[];
int FFXGetHddEnable(void);
void *TOGetMenuTexAdrs(void);
void *TOGetClutPackAdrs(void);
int port_quiet;
volatile int port_menu_closed;

enum { MENU_DATA = 1 /* the bank of the menus' scenes and measures; it is there from the start */, COMMANDS = 16, RECTANGLE = 4 };

static void color(const void *left, const void *right, unsigned *to) { to[0] = TkMn2SeqGetColor(left), to[1] = TkMn2SeqGetColor(right); }

static struct menu_box box_of(const void *name) {
    struct menu_box b;
    TkMn2SeqGetRect(name, &b);
    return b;
}

static struct menu_place place_of(const void *name) {
    struct menu_place p;
    TkMn2SeqGetPos(name, &p);
    return p;
}

/* What a scene of the sequencer (tk_20EC90.c) shows in the end: the last rectangle of each of its tracks. It does not matter whether it runs, and nothing is written. */
static void bands_of(const void *name, struct menu_disc *d) {
    const u8 *root = (const u8 *)TkMenuGetSceneDataAdrs(MENU_DATA);
    const MenuScene *scene = TkMenuGetSceneRecord(MENU_DATA, TkMenuGetSceneHandle(MENU_DATA, name));
    const MenuTrackGroup *group;
    const s32 *commands;
    int i, n;
    if (scene == 0)
        return;
    group = (const MenuTrackGroup *)(root + (scene->groupAndFlags & 0x3FFFFFFF));
    commands = (const s32 *)(root + ((const MenuSceneBank *)root)->commandTable);
    for (i = 0; i < group->count; i++) {
        const u16 *at = (const u16 *)(root + commands[group->tracks[i].idAndFlags & 0x3FFFFFFF]);
        const UiPrim *last = 0;
        for (n = 0; n < COMMANDS; n++) {
            int kind = *at & UI_PRIM_KIND;
            if (kind == RECTANGLE)
                last = (const UiPrim *)at;
            if (kind == 0 || kind == 8 || kind > 10)    /* the end, or again from the start */
                break;
            at += g_TkMenuSceneOpLengthTable[kind];
        }
        if (last != 0 && d->bands < MENU_BANDS) {
            struct menu_band *b = &d->band[d->bands++];
            int moved = (last->flags & UI_PRIM_SCREEN) != 0;
            b->box.x = last->x + moved * scene->x, b->box.y = last->y + moved * scene->y, b->box.w = last->x2, b->box.h = last->y2;
            b->left = last->col0, b->right = last->col1;
        }
    }
}

int port_menu_disc(struct menu_disc *d) {
    const MenuFont *font = &g_TOFonts[4 /* the Latin one, also on the International disc in Japanese */];
    int disk = FFXGetHddEnable() == 1;  /* then Config has one row more, and puts them closer together */
    if (font->pixels == 0 || font->widths == 0 || TOGetMenuTexAdrs() == 0 || TOGetClutPackAdrs() == 0 || TkMenuGetSceneDataAdrs(MENU_DATA) == 0)
        return 0;
    d->font = (const u8 *)font->pixels, d->widths = (const u8 *)font->widths;
    d->sheet = (const u8 *)TOGetMenuTexAdrs(), d->palettes = (const u32 *)TOGetClutPackAdrs();
    d->shapes = (const u32 *)&g_TOShapeBank0;
    d->hand = g_TOCursorColorHand;
    d->window[0] = g_TOSeqWindowColor0, d->window[1] = g_TOSeqWindowColor1;

    color(g_TOSeqKeyColMenuBg0, g_TOSeqKeyColMenuBg1, d->ground);
    d->bands = 0;
    bands_of(&g_TkMenuConfigSeqScene4, d), bands_of(&g_TkMenuConfigSeqScene17, d);

    d->help_back_plate = (struct menu_box){ g_TOHelpWinX, g_TOHelpWinY, g_TOHelpWinW }, d->help_plate = (struct menu_box){ g_TOHelpPlateX, g_TOHelpPlateY, g_TOHelpPlateW };
    d->help_back[0] = g_TOHelpWinColor0, d->help_back[1] = g_TOHelpWinColor1, d->help[0] = g_TOHelpPlateColor0, d->help[1] = g_TOHelpPlateColor1;
    d->help_text = (struct menu_place){ g_TOHelpTextOfsX, g_TOHelpTextOfsY };

    d->name_plate = box_of(disk ? g_TkMenuConfigSeqRectCnameplt : g_TkMenuConfigSeqRectCnamepltNonHdd);
    d->step = TkMn2SeqGetNum(disk ? g_TkMenuConfigSeqNumCnameplt : g_TkMenuConfigSeqNumCnamepltNonHdd) - 5;       /* as MenuConfig_DrawOptionRow has it */
    color(g_TkMenuConfigSeqColCnameplt0, g_TkMenuConfigSeqColCnameplt1, d->name);
    d->name_text = place_of(g_TkMenuConfigSeqPosCname);
    d->value_plate = box_of(g_TkMenuConfigSeqRectCchoplt), d->value_at = place_of(g_TkMenuConfigSeqPosCchoplt);
    color(g_TkMenuConfigSeqColHelpplt0, g_TkMenuConfigSeqColHelpplt1, d->value);

    /* the name of the place at the bottom of the main menu */
    d->title_back_plate = (struct menu_box){ g_TkMenuMainPlateAX, g_TkMenuMainPlateAY, g_TkMenuMainPlateAW }, d->title_plate = (struct menu_box){ g_TkMenuMainPlateBX, g_TkMenuMainPlateBY, g_TkMenuMainPlateBW };
    d->title_back[0] = g_TkMenuMainPlateAColor0, d->title_back[1] = g_TkMenuMainPlateAColor1, d->title[0] = g_TkMenuMainPlateBColor0, d->title[1] = g_TkMenuMainPlateBColor1;
    d->title_text = (struct menu_place){ g_TkMenuMainPlateBTextOfsX, g_TkMenuMainPlateBTextOfsY };
    return 1;
}
