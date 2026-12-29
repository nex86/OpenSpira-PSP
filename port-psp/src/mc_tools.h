/* Cards and saves for the page TOOLS of the launcher (tools.h), before the game starts. A part of mc.c: no thread and no commands of the PS2's library,
 * each call is done when it returns. What it changes on a card becomes valid as a whole or not at all, as a save of the game does. */

enum { TOOL_FILES = 18 };           /* as many as MCMAN puts into a folder */
enum { AT_ONCE = RECORDS - 13 };    /* KB; the rest is for the folders and the FAT */

typedef struct { char name[33]; uint8_t *data; McDir info; } ToolFile;
typedef struct { char name[33]; McDir info; int count; ToolFile file[TOOL_FILES]; uint8_t *memory; } ToolFolder;

/* the files of a folder one by one, also the hidden ones, "." and ".." */
static int folder_next(int port, const char *path, int *index, McDir *e)
{
    int r;

    memset(e, 0, sizeof *e);
    s_hiddenToo = 1;
    r = card_list(port, path, index, e);
    s_hiddenToo = 0;
    return r;
}

/* all attributes, as they were on the other card; sceMcSetFileInfo has only some of them */
static int set_mode(int port, const char *path, int mode)
{
    Place p;
    int r = place(port, path, &p);

    if (!r)
        dir_entry(port, p.dir, p.node, 1)->mode = mode;
    return r;
}

static void copy_name(char *out, const char *name) { snprintf(out, 33, "%.32s", name); }

/* what a call answers; the changes of one that went wrong are gone */
static int tool_end(int port, int r)
{
    int large;

    if (r >= 0 && !s_error && (r = card_commit(port)) < 0)
        s_error = r;
    large = s_overflow;
    if (s_error)
        r = s_error;
    if (r < 0)
        card_rollback(port);
    if (r < 0 && large)
        r = MC_TOOL_LARGE;
    s_error = 0;
    return r;
}

int mc_tool_open(int port, const char *name)
{
    Card *card = &s_card[port];
    int fd, r;

    if (s_storage)
        return MC_DENIED; /* the game has its cards already */
    snprintf(s_tools[port], sizeof s_tools[port], "%s", name);
    s_image[port] = s_tools[port];
    memset(card, 0, sizeof *card);
    card->fd = -1;
    cache_drop(0);
    cache_drop(1);
    s_error = 0;
    fd = host_open(image_path(port, ""), 0); /* a missing one is not made here */
    if (fd >= 0)
        host_close(fd);
    r = fd < 0 || card_mount(port) ? s_error ? s_error : MC_NOCARD : card->formatted ? MC_OK : MC_NOFORMAT;
    s_error = 0;
    return r;
}

void mc_tool_close(void)
{
    int port;

    for (port = 0; port < 2; port++)
        if (s_image[port]) {
            card_eject(port);
            s_image[port] = NULL;
        }
}

int mc_tool_free(int port) { return s_card[port].free; }

static int tool_read(int port, const char *folder, const char *file, void *data, int size)
{
    File f = { .port = port };
    char path[80];
    int r;

    snprintf(path, sizeof path, "/%s/%s", folder, file);
    r = card_open(&f, path, O_READ);
    if (r >= 0)
        r = card_read(&f, data, size);
    if (s_error)
        r = s_error;
    s_error = 0;
    return r;
}

static int tool_there(int port, const char *folder)
{
    char path[40];
    Place p;

    snprintf(path, sizeof path, "/%s", folder);
    return place(port, path, &p) == MC_OK;
}

/* ---------------------------------------------------------------- what the PS2's browser shows: Shift-JIS with wide letters */

static const struct { uint16_t code; char letter; } s_wide[] = {
    { 0x8140, ' ' }, { 0x8143, ',' }, { 0x8144, '.' }, { 0x8145, '.' }, { 0x8146, ':' }, { 0x8147, ';' }, { 0x8148, '?' }, { 0x8149, '!' }, { 0x8142, '.' },
    { 0x8151, '_' }, { 0x815B, '-' }, { 0x815C, '-' }, { 0x815D, '-' }, { 0x815E, '/' }, { 0x8166, '\'' }, { 0x8165, '\'' }, { 0x8168, '"' }, { 0x8167, '"' },
    { 0x8169, '(' }, { 0x816A, ')' }, { 0x816D, '[' }, { 0x816E, ']' }, { 0x817B, '+' }, { 0x817C, '-' }, { 0x8181, '=' }, { 0x8193, '%' }, { 0x8195, '&' },
    { 0x8196, '*' }, { 0x8194, '#' }, { 0x8197, '@' } };

/* in plain letters; returns how many of them this port's font does not have */
static int plain_title(char *out, int room, const uint8_t *title, int size)
{
    int at = 0, n = 0, missing = 0;
    unsigned i;

    while (at < size && title[at] && n < room - 1) {
        int c = title[at++];

        if ((c >= 0x81 && c < 0xA0) || (c >= 0xE0 && c < 0xFD)) {
            c = c << 8 | (at < size ? title[at] : 0);
            at++;
            for (i = 0; i < sizeof s_wide / sizeof *s_wide && s_wide[i].code != c; i++) {}
            c = c >= 0x824F && c <= 0x8258 ? c - 0x824F + '0' : c >= 0x8260 && c <= 0x8279 ? c - 0x8260 + 'A' : c >= 0x8281 && c <= 0x829A ? c - 0x8281 + 'a'
              : i < sizeof s_wide / sizeof *s_wide ? s_wide[i].letter : 0;
        }
        if (c < ' ' || c > '~')
            missing++;
        else if (n || c != ' ')
            out[n++] = c;
    }
    while (n && out[n - 1] == ' ')
        n--;
    out[n] = 0;
    return missing;
}

static uint8_t *wide_letter(uint8_t *out, int c)
{
    unsigned i;

    for (i = 0; i < sizeof s_wide / sizeof *s_wide && s_wide[i].letter != c; i++) {}
    c = c >= '0' && c <= '9' ? c - '0' + 0x824F : c >= 'A' && c <= 'Z' ? c - 'A' + 0x8260 : c >= 'a' && c <= 'z' ? c - 'a' + 0x8281
      : i < sizeof s_wide / sizeof *s_wide ? s_wide[i].code : 0x8140;
    *out++ = c >> 8;
    *out++ = c;
    return out;
}

/* ---------------------------------------------------------------- the saves of a card */

enum { ICON_SYS = 0x3C4, TITLE = 0xC0, TITLE_SIZE = 0x44, SECOND_LINE = 0x20, ICONS = 0x104 };

/* a folder of this game: "BESCES-50490FF090600", of any release */
static int is_game(const char *folder) { return is_card_name(folder) && !strncmp(folder + 14, "0906", 4); }

static void describe(int port, McToolSave *save)
{
    static uint8_t sys[TITLE + TITLE_SIZE];
    uint32_t head[8];
    char path[40];
    int index = 0, good, missing;
    McDir e;

    s_error = 0; /* of the one before */
    snprintf(path, sizeof path, "/%s", save->folder);
    save->kb = 1;
    while (folder_next(port, path, &index, &e) > 0) {
        save->kb += (e.size + CLUSTER - 1) / CLUSTER;
        save->files += !(e.mode & ATTR_DIR);
    }
    save->kb += save->files / 2;
    good = tool_read(port, save->folder, "icon.sys", sys, sizeof sys) == sizeof sys && !memcmp(sys, "PS2D", 4);
    if (is_game(save->folder)) {
        save->number = atoi(save->folder + 18) + 1;
        save->good = tool_read(port, save->folder, save->folder, head, sizeof head) == sizeof head && ((uint8_t *)head)[0x1D] == 1;
        save->seconds = save->good ? (int)head[4] : 0;
        if (good) /* the game's title has the time in its first line and the place in the second one */
            plain_title(save->title, sizeof save->title, sys + TITLE + SECOND_LINE, TITLE_SIZE - SECOND_LINE);
        return;
    }
    missing = 0;
    if (good) { /* two lines; icon.sys has the place of the break */
        int first = sys[6] < TITLE_SIZE ? sys[6] & ~1 : TITLE_SIZE, n;

        missing = plain_title(save->title, sizeof save->title - 2, sys + TITLE, first);
        n = strlen(save->title);
        if (n)
            save->title[n++] = ' ';
        missing += plain_title(save->title + n, sizeof save->title - n, sys + TITLE + first, TITLE_SIZE - first);
        for (n = strlen(save->title); n && save->title[n - 1] == ' '; n--)
            save->title[n - 1] = 0;
    }
    if (!save->title[0] || missing > (int)strlen(save->title))
        snprintf(save->title, sizeof save->title, "%s", save->folder);
}

static int by_folder(const void *a, const void *b)
{
    const McToolSave *x = a, *y = b;

    return !x->number != !y->number ? !x->number - !y->number : strcmp(x->folder, y->folder); /* those of this game first */
}

int mc_tool_saves(int port, McToolSave **list)
{
    int index = 0, n = 0, room = 0, i, r;
    McToolSave *all = NULL;
    McDir e;

    s_error = 0;
    *list = NULL;
    while (memset(&e, 0, sizeof e), (r = card_list(port, "/", &index, &e)) > 0) {
        if (!(e.mode & ATTR_DIR))
            continue;
        if (n == room) {
            McToolSave *more = realloc(all, (room += 32) * sizeof *more);

            if (!more) {
                free(all);
                return MC_HANDLES;
            }
            all = more;
        }
        memset(&all[n], 0, sizeof *all);
        copy_name(all[n++].folder, e.name);
    }
    if (s_error || r < 0) {
        r = s_error ? s_error : r;
        free(all);
        s_error = 0;
        return r;
    }
    for (i = 0; i < n; i++)
        describe(port, &all[i]);
    if (n)
        qsort(all, n, sizeof *all, by_folder);
    s_error = 0;
    *list = all;
    return n;
}

int mc_tool_read(int port, const char *folder, void *data) { return tool_read(port, folder, folder, data, SAVE_SIZE) == SAVE_SIZE ? MC_OK : MC_DAMAGED; }

int mc_tool_delete(int port, const char *folder)
{
    char path[40], file[80];
    int index = 0, r;
    McDir e;

    s_error = 0;
    snprintf(path, sizeof path, "/%s", folder);
    if (!*folder)
        return MC_NOENTRY;
    while ((r = folder_next(port, path, &index, &e)) > 0) {
        if (index <= 2)
            continue; /* "." and ".." */
        snprintf(file, sizeof file, "%s/%.32s", path, e.name);
        r = card_remove(port, file);
        if (r < 0)
            break;
    }
    if (r >= 0)
        r = card_remove(port, path);
    return tool_end(port, r);
}

/* ---------------------------------------------------------------- a save that goes onto a card */

static int folder_take(int port, const char *name, ToolFolder *t)
{
    char path[40];
    int index = 0, size = 0, kb = 0, i, r;
    uint8_t *to;
    McDir e;

    memset(t, 0, sizeof *t);
    copy_name(t->name, name);
    snprintf(path, sizeof path, "/%s", name);
    while ((r = folder_next(port, path, &index, &e)) > 0) {
        if (index == 1)
            t->info = e; /* "." has what is noted of the folder */
        if (index <= 2)
            continue;
        if (e.mode & ATTR_DIR || t->count == TOOL_FILES)
            return MC_DENIED; /* no game does this */
        copy_name(t->file[t->count].name, e.name);
        t->file[t->count++].info = e;
        size += e.size;
        kb += (e.size + CLUSTER - 1) / CLUSTER;
    }
    if (r < 0)
        return r;
    if (kb > AT_ONCE)
        return MC_TOOL_LARGE;
    t->memory = to = malloc(size + 1);
    if (!to)
        return MC_HANDLES;
    for (i = 0; i < t->count; to += t->file[i++].info.size) {
        t->file[i].data = to;
        if (tool_read(port, name, t->file[i].name, to, t->file[i].info.size) != (int)t->file[i].info.size)
            return MC_DAMAGED;
    }
    return MC_OK;
}

static int folder_put(int port, const ToolFolder *t)
{
    char path[40], file[80];
    int r, i;

    s_error = 0;
    snprintf(path, sizeof path, "/%s", t->name);
    r = card_mkdir(port, path);
    for (i = 0; r >= 0 && i < t->count; i++) {
        const McDir *info = &t->file[i].info;
        File f = { .port = port, .mode = O_WRITE | O_CREATE };

        snprintf(file, sizeof file, "%s/%s", path, t->file[i].name);
        r = card_open(&f, file, f.mode);
        if (r >= 0)
            r = card_write(&f, t->file[i].data, info->size);
        if (r >= 0)
            r = card_flush(&f);
        if (r >= 0 && info->modified.year)
            r = card_set(port, file, info, 1 | 2);
        if (r >= 0 && info->mode)
            r = set_mode(port, file, info->mode);
    }
    if (r >= 0 && t->info.modified.year)
        r = card_set(port, path, &t->info, 1 | 2);
    if (r >= 0 && t->info.mode)
        r = set_mode(port, path, t->info.mode);
    return tool_end(port, r);
}

/* the number for a new save of a release ("BESCES-50490FF"), from 1: the wanted one or the lowest that is free; 0 = there are 99 */
static int number_for(int port, const char *release, int wanted)
{
    char name[33];
    int i;

    for (i = 0; i <= CARD_ROWS; i++) {
        int number = i ? i : wanted;

        if (number < 1 || number > CARD_ROWS)
            continue;
        snprintf(name, sizeof name, "%.14s0906%02d", release, number - 1);
        if (!tool_there(port, name))
            return number;
    }
    return 0;
}

/* The game's names for this number: of the folder, the save file, whose fifth byte has it too, and the icon, and the title in icon.sys. */
static void renumber(ToolFolder *t, int number)
{
    char icon[16];
    int i, k;

    snprintf(icon, sizeof icon, "010906%02d.ico", number - 1);
    for (i = 0; i < t->count; i++) {
        ToolFile *f = &t->file[i];

        if (!strcmp(f->name, t->name)) {
            snprintf(f->name + 18, sizeof f->name - 18, "%02d", number - 1);
            if (f->info.size > 4)
                f->data[4] = number - 1;
        } else if (strlen(f->name) == strlen(icon) && !strncmp(f->name, icon, 6) && !strcmp(f->name + 8, ".ico")) {
            strcpy(f->name, icon);
        } else if (!strcmp(f->name, "icon.sys") && f->info.size >= ICON_SYS) {
            uint8_t *title = f->data + TITLE;

            for (k = 0; k < 3; k++)
                memcpy(f->data + ICONS + k * 0x40, icon, strlen(icon) + 1);
            for (k = 0; k + 6 <= SECOND_LINE; k += 2)
                if (title[k] == 0x81 && title[k + 1] == 0x6D) { /* [ */
                    wide_letter(wide_letter(title + k + 2, '0' + number / 10), '0' + number % 10);
                    break;
                }
        }
    }
    snprintf(t->name + 18, sizeof t->name - 18, "%02d", number - 1);
}

int mc_tool_copy(const char *folder, char *name)
{
    ToolFolder *t = malloc(sizeof *t);
    int r = t ? folder_take(0, folder, t) : MC_HANDLES, number;

    if (r >= 0 && is_game(folder)) {
        number = number_for(1, folder, atoi(folder + 18) + 1);
        if (number)
            renumber(t, number);
        else
            r = MC_TOOL_NUMBERS;
    } else if (r >= 0 && tool_there(1, folder)) {
        r = MC_TOOL_THERE;
    }
    if (r >= 0)
        r = folder_put(1, t);
    if (r >= 0)
        strcpy(name, t->name);
    if (t)
        free(t->memory);
    free(t);
    return r;
}

/* the place comes from the PSP's side in UTF-8, and the wide letters have no accents */
static void place_letters(char *out, int room, const char *place)
{
    static const char other[] = "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYTsaaaaaaaceeeeiiiidnooooo:ouuuuyty"; /* U+00C0 ... */
    int n = 0;

    for (; *place && n < room - 1; place++) {
        int c = *(const uint8_t *)place, next = *(const uint8_t *)(place + 1);

        if (c == 0xC3 && next >= 0x80 && next < 0xC0) {
            c = other[next - 0x80];
            place++;
            next &= 0x5F;
            if ((next == 0x04 || next == 0x16 || next == 0x1C) && n < room - 2) { /* as the German disc writes them there: Hoehle */
                out[n++] = c;
                c = 'e';
            } else if (next == 0x1F && n < room - 2) {
                out[n++] = c;
            }
        }
        if (c >= ' ' && c <= '~')
            out[n++] = c;
    }
    out[n] = 0;
}

/* the title as the game writes it (MenuSave_DicText): "FF10 [07]  12:34" and the place */
static void title(uint8_t *out, int number, int seconds, const char *place)
{
    char text[TITLE_SIZE / 2];
    int hours = seconds / 3600, i;

    snprintf(text, sizeof text, "FF10 [%02d] %3d:%02d%s", number, hours > 999 ? 999 : hours < 0 ? 0 : hours, seconds / 60 % 60, place);
    for (i = 0; text[i]; i++)
        out = wide_letter(out, text[i]);
}

int mc_tool_import(int region, int wanted, const void *save, const char *place, const McToolIcon *icon)
{
    ToolFolder *t = calloc(1, sizeof *t);
    uint8_t *sys = calloc(1, ICON_SYS + SAVE_SIZE), *data = sys + ICON_SYS;
    int number = 0, r = MC_HANDLES;
    char letters[17];

    if (t && sys) {
        snprintf(t->name, sizeof t->name, "%sFF090600", region_info(region)->card);
        number = number_for(0, t->name, wanted);
        r = number ? MC_OK : MC_TOOL_NUMBERS;
    }
    if (r >= 0) {
        memcpy(data, save, SAVE_SIZE);
        if (icon->size)
            t->file[t->count++] = (ToolFile){ "01090600.ico", icon->data, { .size = icon->size } }; /* the order in which the game writes them */
        t->file[t->count++] = (ToolFile){ "icon.sys", sys, { .size = ICON_SYS } };
        t->file[t->count] = (ToolFile){ "", data, { .size = SAVE_SIZE } };
        strcpy(t->file[t->count++].name, t->name);
        memcpy(sys, "PS2D", 4);
        sys[6] = SECOND_LINE;
        sys[0xC] = 0x60;
        memcpy(sys + 0x10, icon->colors, sizeof icon->colors);
        place_letters(letters, sizeof letters, place);
        title(sys + TITLE, number, (int)((const uint32_t *)save)[4], letters);
        renumber(t, number);
        r = folder_put(0, t);
    }
    free(sys);
    free(t);
    return r < 0 ? r : number;
}

/* ---------------------------------------------------------------- the PSP's savedata folders without the game */

void mc_tool_folders(int on)
{
    static int regions;

    if (on) {
        regions = mc_regions;
        mc_regions = 1;
        s_storage = &s_filesStorage;
    } else {
        mc_regions = regions;
        s_storage = NULL;
        free(s_saves.list);
        memset(&s_saves, 0, sizeof s_saves);
        s_saving = s_away = 0;
    }
    s_saves.psp = on;
}
