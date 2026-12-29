/* The page TOOLS of the launcher: the saves on the memory cards, and copies of them from and to the PSP's own savedata. A part of launcher.c. A save
 * is only copied: the one that it comes from stays as it is, and nothing is overwritten on a card. The cards' side is mc_tools.h. */

enum { SAVE_BYTES = 0x64F8, NUMBER_AT = 9 /* in SCES50490007 */ };

int sa_meth01dec(const uint8_t *src, uint8_t *dst, int32_t *size); /* the game's: files that are packed with method 1 */

static const char *card_error(int r)
{
    switch (r) {
    case MC_TOOL_LARGE: return "This save is too large to be copied in one go (more than 240 KB).";
    case MC_TOOL_THERE: return "The other card has a save of this game with the same name already. It was not touched.";
    case MC_TOOL_NUMBERS: return "The card has 99 saves of this version already.";
    case -2: return "This card is not formatted. The game formats it when it is in a slot.";
    case -3: return "There is not enough room on the card. Nothing was changed.";
    case -4: return "This save is not there any more.";
    case -5: return "This save is protected or not made as games make them. Nothing was changed.";
    case -7: return "Not enough memory. Nothing was changed.";
    case -11: return "The card cannot be opened. Is the file in memorycards/ still there?";
    case -12: return "The save or the card is damaged. Nothing was changed.";
    }
    return "The memory stick cannot be read or written. Nothing was changed.";
}

/* ---------------------------------------------------------------- lists: of saves, of cards, of what can be done */

typedef struct {
    const char *title, *footer, *note;  /* note: instead of about() */
    int count, column;                  /* the place of right() */
    const char *(*left)(int), *(*right)(int), *(*about)(int);
} List;

static void list_draw(const List *l, int at)
{
    enum { X = 24, Y = 57, PW = W - 2 * X, SHOWN = 11, STEP = 14 };
    int top = l->count <= SHOWN || at < SHOWN / 2 ? 0 : at - SHOWN / 2 > l->count - SHOWN ? l->count - SHOWN : at - SHOWN / 2, i;

    gfx_menu_begin(0);
    draw_head(X);
    ui_text(X, 36, WHITE, l->title);
    ui_rect(X, Y - 3, PW, 2, GOLD);
    ui_rect(X, Y, PW, 163, PANEL);
    for (i = top; i < l->count && i < top + SHOWN; i++)
        ui_row(X, Y + 3 + (i - top) * STEP, PW - (l->count > SHOWN ? 10 : 0), STEP, l->column, i == at, 0, l->left(i), l->right ? l->right(i) : NULL);
    if (l->count > SHOWN) {
        ui_rect(X + PW - 7, Y + 3, 4, SHOWN * STEP, BACK);
        ui_rect(X + PW - 7, Y + 3 + SHOWN * STEP * top / l->count, 4, SHOWN * STEP * SHOWN / l->count, GOLD);
    }
    ui_text_lines(X, 221, PW, 2, l->note ? GOLD : GREY, l->note ? l->note : l->about && l->count ? l->about(at) : "");
    ui_text(X, 253, DIM, l->footer);
    gfx_menu_leave();
}

/* the chosen line, or -1 = back */
static int list_choose(const List *l, int at)
{
    List now = *l;

    s_last = 0xFFFF;
    for (;;) {
        uint16_t hit;

        at = at >= now.count ? now.count - 1 : at;
        at = at < 0 ? 0 : at;
        list_draw(&now, at);
        gfx_menu_flip(0);
        while (!(hit = keys())) {}
        now.note = NULL;
        if (hit & CIRCLE)
            return -1;
        if (!now.count)
            continue;
        if (hit & CROSS)
            return at;
        if (hit & (UP | DOWN))
            at = (at + (hit & DOWN ? 1 : now.count - 1)) % now.count;
        if (hit & (LEFT | L))
            at = at > 10 ? at - 10 : 0;
        if (hit & (RIGHT | R))
            at += 10;
    }
}

/* something is shown while it is done */
static void busy(const char *title, const char *text)
{
    List l = { .title = title, .footer = "", .note = text };

    list_draw(&l, 0);
    gfx_menu_flip(0);
}

/* ---------------------------------------------------------------- the PSP's lists */

/* 2 = done, 3 = left without, 0 = not possible */
static int psp_list(int save, void *file, int region, const char *title)
{
    List l = { .title = title, .footer = "" };
    int r, slot, before = ee_region;

    ee_region = region;
    mc_tool_folders(1);
    while ((r = savedata_step(save, file, &slot)) == 1) {
        list_draw(&l, 0);
        dialog_draw();
        gfx_menu_flip(0);
    }
    mc_tool_folders(0);
    ee_region = before;
    s_last = 0xFFFF;
    return r;
}

/* ---------------------------------------------------------------- what the PS2's browser shows of a save: from the player's own disc */

/* The first file of the group 0x2A, for which the game asks when it saves. The tables are those of libmscd.c. */
static void *icon_load(int *size)
{
    enum { FILE_TABLE = 280, GROUPS = 344, GROUP = 0x2A, PACKED = 0x400000, MOST = 0x10000 };
    uint32_t entry[2] = { 0, 0 }, unpacked;
    int16_t first = -1;
    uint8_t *data, *out;
    int length;

    *size = 0;
    if (disc_pread(GROUPS * 2048 + GROUP * 2, &first, 2) != 2 || first < 0
        || disc_pread(FILE_TABLE * 2048 + first * 4, entry, sizeof entry) != sizeof entry)
        return NULL;
    length = (int)((entry[1] & 0x3FFFFF) - (entry[0] & 0x3FFFFF)) * 2048 - (int)(entry[0] >> 24) * 8;
    if (!(entry[0] & PACKED) || length < 8 || length > MOST)
        return NULL;
    data = malloc(length + 64);
    if (!data || disc_pread((int64_t)(entry[0] & 0x3FFFFF) * 2048, data, length) != length) {
        free(data);
        return NULL;
    }
    memcpy(&unpacked, data + 1, 4);
    out = data[0] == 1 && unpacked <= MOST ? malloc(unpacked + 64) : NULL;
    if (out)
        sa_meth01dec(data, out, (int32_t *)size);
    free(data);
    if (out && *size != (int)unpacked) {
        *size = 0;
        free(out);
        out = NULL;
    }
    return out;
}

/* light and colors, which the game's program has */
static int icon_colors(uint8_t *colors, int size)
{
    extern uint8_t g_MenuSaveIconSysBgColors[];

    if (ee_load())
        return -1;
    memcpy(colors, g_MenuSaveIconSysBgColors, size);
    return 0;
}

static const char *tool_import(void)
{
    static const char title[] = "Import a PSP save";
    static char text[200];
    const char *card = s_cards[s_toolCard];
    McToolIcon icon;
    uint8_t *save;
    int r, region, wanted;

    if (!s_usable)
        return "This needs the game's disc image in gamedata/: the save's picture on a PS2 comes from it.";
    busy(title, "Reading the memory card...");
    r = mc_tool_open(0, card);
    if (r < 0) {
        mc_tool_close();
        return card_error(r);
    }
    save = malloc(SAVE_BYTES);
    if (!save || icon_colors(icon.colors, sizeof icon.colors)) {
        free(save);
        mc_tool_close();
        return "The game's program on the disc cannot be read.";
    }
    r = psp_list(0, save, ee_region, title);
    if (r == 2) {
        region = region_find(savedata_folder);
        wanted = atoi(savedata_folder + NUMBER_AT); /* 0 = the autosave */
        busy(title, "Writing to the memory card...");
        icon.data = icon_load(&icon.size);
        r = mc_tool_import(region, wanted, save, port_save_place, &icon);
        if (r > 0)
            snprintf(text, sizeof text, "Done: it is save %02d of %s on %s.%s", r, region_info(region)->serial, card, icon.size ? "" : " It has no picture there.");
        free(icon.data);
    } else {
        snprintf(text, sizeof text, r ? "Nothing was imported." : "The PSP's list of saves cannot be opened.");
        r = 1;
    }
    free(save);
    mc_tool_close();
    return r > 0 ? text : card_error(r);
}

/* ---------------------------------------------------------------- the saves of a card */

static McToolSave *s_list;
static char s_line[120];

static const char *save_left(int i)
{
    const McToolSave *s = &s_list[i];

    if (!s->number)
        return s->title;
    snprintf(s_line, sizeof s_line, "[%02d] %s", s->number, s->good ? s->title : "damaged");
    return s_line;
}

static const char *save_right(int i)
{
    static char value[40];
    const McToolSave *s = &s_list[i];

    if (s->number && s->good)
        snprintf(value, sizeof value, "%.10s  %d:%02d", s->folder + 2, s->seconds / 3600, s->seconds / 60 % 60);
    else
        snprintf(value, sizeof value, "%.10s", s->folder + 2);
    return value;
}

static const char *save_about(int i)
{
    snprintf(s_line, sizeof s_line, "%s, %d KB. The card has %d KB free.", s_list[i].folder, s_list[i].kb, mc_tool_free(0));
    return s_line;
}

static const char *card_left(int i) { return s_cards[i]; }

/* the release of a save as a PSP folder names it; 0 = there is no such folder for it */
static int release_of(const char *folder)
{
    int region = region_find(folder + 2);

    return region ? region : mc_regions ? ee_region : 0;
}

static const char *tool_export(const McToolSave *s)
{
    static char text[160];
    int region, r;
    uint8_t *save;

    if (s_usable)
        ee_region = region_find(s_serial);
    region = release_of(s->folder);
    if (!region)
        return "Only saves of the versions that OpenSpira plays have a place there. With 'Saves of all regions' (DEBUG) others are taken, too.";
    save = malloc(SAVE_BYTES);
    if (!save || !s->good || mc_tool_read(0, s->folder, save)) {
        free(save);
        return "The save on the card is damaged.";
    }
    savedata_given = save;
    snprintf(port_save_place, PLACE_SIZE, "%s", s->title);
    r = psp_list(1, save, region, "Export as PSP save");
    savedata_given = NULL;
    free(save);
    if (r == 2)
        snprintf(text, sizeof text, "Done: it is PSP save %d of %s. The one on the card stays.", atoi(savedata_folder + NUMBER_AT), region_info(region)->serial);
    else
        snprintf(text, sizeof text, r ? "Nothing was exported." : "The PSP's list of saves cannot be opened.");
    return text;
}

static const char *tool_copy(const McToolSave *s)
{
    static char text[160];
    List l = { "Copy to which card?", "X: choose    O: back", .count = s_cardCount, .left = card_left };
    char name[33];
    int to, r;

    if (s_cardCount < 2)
        return "There is no other card in memorycards/. 'New memory card' on the page TOOLS makes one.";
    to = list_choose(&l, !s_toolCard);
    if (to < 0)
        return NULL;
    if (to == s_toolCard)
        return "This is the card that the save is on.";
    busy("Copy to another card", "Copying...");
    r = mc_tool_open(1, s_cards[to]);
    if (r >= 0)
        r = mc_tool_copy(s->folder, name);
    if (r < 0)
        return card_error(r);
    if (s->number)
        snprintf(text, sizeof text, "Done: it is save %02d on %s.", atoi(name + 18) + 1, s_cards[to]);
    else
        snprintf(text, sizeof text, "Done: it is on %s, too.", s_cards[to]);
    return text;
}

static const char *no_yes(int i) { return i ? "Yes, delete it" : "No"; }

static const char *tool_delete(const McToolSave *s, int *gone)
{
    static char title[80];
    List l = { title, "X: choose    O: back", "It is deleted from the card for good.", 2, .left = no_yes };
    int r;

    if (s->number)
        snprintf(title, sizeof title, "Delete [%02d] %s?", s->number, s->title);
    else
        snprintf(title, sizeof title, "Delete %s?", s->title);
    if (list_choose(&l, 0) != 1)
        return NULL;
    busy(title, "Deleting...");
    r = mc_tool_delete(0, s->folder);
    *gone = r >= 0;
    return r < 0 ? card_error(r) : "Deleted.";
}

static const char *act_name(int i)
{
    static const char *const names[] = { "Copy to another card", "Delete", "Export as PSP save" };

    return names[i];
}

static const char *act_about(int i)
{
    return i == 2 ? "The PSP's own list opens. There you choose a new save or one that is overwritten."
         : i == 1 ? "Removes the save from this card." : "The save stays on this card. Nothing on the other card is overwritten.";
}

static const char *tool_manage(void)
{
    static char title[MC_CARD_NAME + 40];
    const char *note = NULL;
    int at = 0, r;

    for (;;) {
        List l = { title, "X: choose    Left / Right: 10 lines    O: back", .column = 240, .left = save_left, .right = save_right, .about = save_about };
        int gone = 0, act;

        busy(s_cards[s_toolCard], "Reading the memory card...");
        r = mc_tool_open(0, s_cards[s_toolCard]);
        if (r >= 0)
            r = mc_tool_saves(0, &s_list);
        if (r < 0)
            break;
        l.count = r;
        while (!gone) { /* the list is as it was read */
            List acts = { title, "X: choose    O: back", .left = act_name, .about = act_about };

            snprintf(title, sizeof title, "%.40s: %d saves", s_cards[s_toolCard], l.count);
            l.note = note ? note : l.count ? NULL : "There are no saves on this card.";
            note = NULL;
            at = list_choose(&l, at);
            if (at < 0)
                break;
            snprintf(title, sizeof title, "%.60s", save_left(at));
            acts.count = s_list[at].number ? 3 : 2;
            act = list_choose(&acts, 0);
            note = act == 0 ? tool_copy(&s_list[at]) : act == 1 ? tool_delete(&s_list[at], &gone) : act == 2 ? tool_export(&s_list[at]) : NULL;
        }
        free(s_list);
        s_list = NULL;
        mc_tool_close();
        if (!gone)
            return NULL;
    }
    mc_tool_close();
    return card_error(r);
}

static const char *tool_new(void)
{
    static char text[80];
    char name[MC_CARD_NAME];

    if (host_free_kb() < 9 * 1024)
        return "The memory stick has no room for a card: 9 MB are needed.";
    if (mc_card_new(name))
        return "The card could not be made. Is the memory stick full or locked?";
    find_cards();
    for (s_toolCard = 0; s_toolCard < s_cardCount - 1 && strcmp(s_cards[s_toolCard], name); s_toolCard++) {}
    snprintf(text, sizeof text, "%s is new and formatted.", name);
    return text;
}

static const char *tool_run(int row)
{
    if (row == ROW_TOOL_NEW)
        return tool_new();
    find_cards();
    if (s_toolCard >= s_cardCount)
        s_toolCard = 0;
    if (!s_cardCount)
        return "There is no card in memorycards/ yet. 'New memory card' makes one.";
    return row == ROW_TOOL_IMPORT ? tool_import() : tool_manage();
}
