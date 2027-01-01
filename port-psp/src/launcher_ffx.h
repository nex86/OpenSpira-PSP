/* The menu while playing, a part of launcher.c, whose pages, rows and texts it shows, in the look of the game's page Config (look.c) or in this program's own. It behaves as
 * that page does, and as the same menu of the ports for PS2 and Xbox: up and down choose a row, left and right its value, cross the next value or what the row does, circle
 * or Start go back; L and R turn the pages. What happens once asks first. The music goes on, the menu clicks. */
#include "look.h"

enum { TABS_X = 16, TABS_W = 428, TABS_Y = 24, TABS_TEXT = 1, ROWS_Y = 44, GAP = 2, NAME_END = 22 /* the brushed end of the plate */, BAR_X = 465, BAR_W = 8, EDGE = 12, ARROW = 8, WINDOW_EDGE = 8,
       WINDOW_TEXT = 350 /* at most */ };
enum { CLICK_CURSOR = 1, CLICK_NOT = 3, CLICK_BACK = 4 };

static int s_music; /* the sound goes on: 0 while a movie stands still */

static void click(int n)
{
    if (s_music)
        snd_click(n);
}

/* below a chosen word: drawn from left to right, as the game does it */
static void stroke(int x, int y, int w, uint32_t since)
{
    const int steps = w / 13 + 2, at = (host_time_us() - since) / 20000 + 1;

    if (at < steps) {
        s_ffx.moves = 1;
        w = w * at * at / (steps * steps);
    }
    look_stroke(x, y, w);
}

static void middle(int x, int w, int y, int color, const char *text) { look_text(x + (w - look_width(text)) / 2, y, color, text); }

static void ffx_value(int id, int x, int w, int y, int color, uint32_t since)
{
    const int slider = option_slider(id), n = play_choices(id), number = play_choice(id, 0) ? 0 : strchr(play_value(id), '%') ? 38 : 62;
    int i, all = 0, end = x, even = 1, left = x, gap;

    if (slider) {
        look_gauge(x + EDGE, y + 4, w - 2 * EDGE - number, n > 1 ? play_at(id) * 100 / (n - 1) : 0);
        look_text(x + w - EDGE - look_width(play_value(id)), y, color, play_value(id));
        return;
    }
    for (i = 0; play_choice(id, 0) && i < n; i++)
        all += look_width(play_choice(id, i)) + 10;
    if (!all || all > w) { /* only the chosen one */
        look_text(x + ARROW, y, color, "<");
        look_text(x + w - ARROW - look_width(">"), y, color, ">");
        middle(x, w, y, color, play_value(id));
        return;
    }
    for (i = 0; i < n; i++) { /* as on the page Config, if the words have room there: the middle of each at the same part of the width */
        const int wide = look_width(play_choice(id, i)), at = x + (i + 1) * w / (n + 1) - wide / 2;

        even &= at >= end + 10 && at + wide <= x + w - 5;
        end = at + wide;
    }
    gap = (w - all) / n;
    for (i = 0; i < n; i++) {
        const int wide = look_width(play_choice(id, i)), at = even ? x + (i + 1) * w / (n + 1) - wide / 2 : left + gap / 2 + 5;

        look_text(at, y, color, play_choice(id, i));
        if (i == play_at(id))
            stroke(at, y, wide, since);
        left += gap + wide + 10;
    }
}

static int parts_of(const char *text, int wide)
{
    char part[200];
    int n = 0;

    for (; *text; n++)
        text += look_words(text, wide, part, sizeof part);
    return n;
}

/* The bar has one line: a longer text comes in parts of about the same length. */
static void ffx_help(const char *text)
{
    enum { PART_US = 3000000, BRUSHED = 26 };
    const struct menu_disc *d = look_measures();
    const int x = look_x(d->help_plate.x + d->help_text.x), y = look_y(d->help_plate.y + d->help_text.y);
    int wide = look_x(d->help_plate.x + d->help_plate.w) - x - BRUSHED, n = parts_of(text, wide), at;
    char part[200] = "";

    while (n > 1 && wide > 100 && parts_of(text, wide - 6) == n)
        wide -= 6;
    for (at = n ? (host_time_us() - s_ffx.helpAt) / PART_US % n : 0; *text && at >= 0; at--)
        text += look_words(text, wide, part, sizeof part);
    look_text(x, y, LOOK_WHITE, part);
}

static void ffx_tabs(const Menu *m)
{
    const int y = TABS_Y + TABS_TEXT, l = look_width("L"), r = look_width("R");
    int i, x = TABS_X + 14 + l, room = TABS_W - 28 - l - r;

    look_plate(LOOK_COMMANDS, TABS_X, TABS_Y, TABS_W, 0);
    look_text(TABS_X + 14, y, LOOK_YELLOW, "L");
    look_text(TABS_X + TABS_W - 14 - r, y, LOOK_YELLOW, "R");
    for (i = 0; i < m->count; i++)
        room -= look_width(m->pages[i].name);
    for (i = 0; i < m->count; i++) {
        const int gap = room / (m->count + 1 - i), wide = look_width(m->pages[i].name);

        x += gap, room -= gap;
        look_text(x, y, LOOK_WHITE, m->pages[i].name);
        if (i == m->page)
            stroke(x, y, wide, s_ffx.pageAt);
        x += wide;
    }
}

static void ffx_page(const Menu *m)
{
    const struct menu_disc *d = look_measures();
    const Page *p = &m->pages[m->page];
    const int left = look_x(d->name_plate.x), textX = left + look_x(d->name_text.x), textY = look_y(d->name_text.y), step = look_y(d->step), titleY = look_y(d->title_plate.y),
              end = look_x(d->name_plate.x + d->value_at.x + d->value_plate.w), shown = (titleY + 1 - ROWS_Y) / step;
    int i, n, rows = 0, at = 0, nameW = look_x(d->name_plate.w), y = ROWS_Y;

    for (i = 0; p->rows[i] != END; i++)
        if (there(p->rows[i])) {
            const int need = textX - left + look_width(label(m, p->rows[i])) + NAME_END;

            nameW = need > nameW ? need : nameW;
            at = i == m->row[m->page] ? rows : at;
            rows++;
        }
    if (s_ffx.page != m->page)
        s_ffx.top = 0;
    s_ffx.top = at < s_ffx.top ? at : at >= s_ffx.top + shown ? at - shown + 1 : s_ffx.top;
    s_ffx.top = s_ffx.top > rows - shown ? rows > shown ? rows - shown : 0 : s_ffx.top;

    look_page();
    if (s_ffx.page != m->page)
        s_ffx.page = m->page, s_ffx.pageAt = host_time_us(), s_ffx.row = -1;
    ffx_tabs(m);
    for (i = n = 0; p->rows[i] != END && n < s_ffx.top + shown; i++) {
        const int id = p->rows[i], chosen = i == m->row[m->page], color = usable(m, id) ? LOOK_WHITE : LOOK_GREY;

        if (!there(id) || n++ < s_ffx.top)
            continue;
        look_plate(LOOK_NAME, left, y, nameW, 0);
        look_text(textX, y + textY, color, label(m, id));
        if (chosen)
            look_hand(textX, y + textY);
        if (id < OPTIONS) {
            if (chosen) {
                if (id != s_ffx.row)
                    s_ffx.valueAt = 0;
                else if (option_at(id) != s_ffx.value)
                    s_ffx.valueAt = host_time_us();
                s_ffx.row = id, s_ffx.value = option_at(id);
            }
            look_plate(LOOK_VALUE, left + nameW + GAP, y + look_y(d->value_at.y), end - left - nameW - GAP, look_y(d->value_plate.h));
            ffx_value(id, left + nameW + GAP, end - left - nameW - GAP, y + look_y(2 * d->value_at.y), color, chosen && s_ffx.valueAt ? s_ffx.valueAt : s_ffx.pageAt);
        } else if (id >= ROW_GIVE) {
            look_plate(LOOK_VALUE, left + nameW + GAP, y + look_y(d->value_at.y), end - left - nameW - GAP, look_y(d->value_plate.h));
            middle(left + nameW + GAP, end - left - nameW - GAP, y + look_y(2 * d->value_at.y), color, port_waits(id - ROW_GIVE) ? "Waiting" : "Once");
        }
        y += step;
    }
    look_bar(BAR_X, ROWS_Y, BAR_W, shown * step - 4, s_ffx.top, shown, rows);
    look_plate(LOOK_TITLE, look_x(d->title_plate.x), titleY, look_x(d->title_plate.w), 0);
    look_text(look_x(d->title_plate.x + d->title_text.x), look_y(d->title_plate.y + d->title_text.y), LOOK_WHITE, "Advanced Config");
    look_text(end - look_width(VERSION), look_y(d->title_plate.y + d->title_text.y), LOOK_WHITE, VERSION);
}

/* a window in the middle, as large as its text */
static void ffx_window(void)
{
    char part[200];
    const char *t;
    int wide = 0, high = 0, w, h, x, y;

    for (t = s_ffx.text; *t; high += LOOK_LINE) {
        t += look_words(t, WINDOW_TEXT, part, sizeof part);
        wide = look_width(part) > wide ? look_width(part) : wide;
    }
    w = wide + 2 * WINDOW_EDGE, h = high + 2 * WINDOW_EDGE + (s_ffx.window == QUESTION ? 38 : 0), x = (W - w) / 2, y = (H - h) / 2;
    look_window(x, y, w, h);
    look_window(x, y, w, h); /* twice: through one the rows of the page could still be read */
    y += WINDOW_EDGE;
    for (t = s_ffx.text; *t; y += LOOK_LINE) {
        t += look_words(t, WINDOW_TEXT, part, sizeof part);
        look_text(x + WINDOW_EDGE, y, LOOK_WHITE, part);
    }
    if (s_ffx.window == QUESTION) {
        x = (W - look_width("Yes")) / 2;
        look_text(x, y + 6, LOOK_WHITE, "Yes");
        look_text(x, y + 22, LOOK_WHITE, "No");
        look_hand(x, s_ffx.yes ? y + 6 : y + 22);
    }
}

static void ffx_draw(const Menu *m)
{
    const char *text = help(m, row_at(m, m->row[m->page]));

    if (text != s_ffx.help || s_ffx.page != m->page)
        s_ffx.help = text, s_ffx.helpAt = host_time_us();
    s_ffx.moves = 0;
    look_begin();
    gfx_menu_begin(0);
    ffx_page(m);
    ffx_help(text);
    if (s_ffx.window != ROWS)
        ffx_window();
    look_rect(0, 0, 0, 0, 0, 0);
    gfx_menu_show(0);
    s_ffx.pictures++;
}

/* ---------------------------------------------------------------- brightness, contrast, gamma */

static int is_tune(int id) { return id >= OPT_BRIGHTNESS && id <= OPT_GAMMA; }

/* While one of them moves, the menu is away: the game's picture as it was when the menu opened, with the new setting, and the slider. It comes back two
 * seconds after the last step or with any other button. */
static void preview(int id, int step, int ffx)
{
    enum { X = 60, Y = 236, WIDE = 360, HIGH = 22, AT = 100, NUMBER = 40 };
    uint32_t since = host_time_us();

    for (;;) {
        uint16_t hit;

        if (step) {
            option_step(id, step);
            if (ffx)
                click(CLICK_CURSOR);
            gfx_preview();
            if (ffx) {
                look_begin();
                gfx_menu_begin(2);
                look_plate(LOOK_VALUE, X, Y, WIDE, HIGH);
                look_text(X + EDGE, Y + 5, LOOK_WHITE, option_label(id));
                look_gauge(X + AT, Y + 9, WIDE - AT - EDGE - NUMBER, option_at(id) * 100 / (option_choices(id) - 1));
                look_text(X + WIDE - EDGE - look_width(option_value(id)), Y + 5, LOOK_WHITE, option_value(id));
                look_rect(0, 0, 0, 0, 0, 0);
                s_ffx.pictures++;
            } else {
                gfx_menu_begin(2);
                ui_rect(X, Y, WIDE, HIGH, PANEL);
                ui_row(X, Y, WIDE, HIGH, AT, 1, option_choices(id), option_label(id), option_value(id));
                ui_slider(X + WIDE - 180, Y + HIGH / 2 - 2, 150, option_slider(id), 1);
            }
            gfx_menu_show(ffx ? 0 : 1);
            since = host_time_us();
        }
        hit = keys();
        step = hit & RIGHT ? 1 : hit & LEFT ? -1 : 0;
        if ((hit && !step) || (!hit && !(s_last & (LEFT | RIGHT)) && host_time_us() - since > 2000000))
            break;
    }
    options_save();
}

/* ---------------------------------------------------------------- */

static void play_draw(const Menu *m, int ffx)
{
    if (ffx)
        ffx_draw(m);
    else
        draw(m);
}

static void say(const char *text) { s_ffx.window = SAY, s_ffx.text = text; }

static void ask(int act)
{
    static char text[120];

    s_ffx.window = QUESTION, s_ffx.text = text;
    s_ffx.act = act, s_ffx.yes = 0;
    if (act >= ROW_GIVE)
        snprintf(text, sizeof text, "%s?%s", s_gives[act - ROW_GIVE][0], act <= ROW_GIVE + GIVE_LIFE ? "" : "\nYour next save keeps the result.");
    else
        snprintf(text, sizeof text, "%s", act == ROW_DEFAULTS ? "Set this page to its defaults?" : act == ROW_RESET ? "Return to the title screen?\nProgress that was not saved is lost."
                 : act == ROW_LAUNCHER ? "Return to the launcher?\nProgress that was not saved is lost." : "Exit the game?\nProgress that was not saved is lost.");
}

/* the button that confirms, on a row; 0 = not possible, the window says why */
static int press(const Menu *m, int id)
{
    if (!usable(m, id)) {
        say(help(m, id));
        return 0;
    }
    if (id < OPTIONS)
        play_step(id, 1, 1);
    else
        ask(id);
    return 1;
}

static void move(Menu *m, int by)
{
    int *place = &m->row[m->page], rows = 0;

    while (row_at(m, rows) != END)
        rows++;
    do {
        *place = (*place + rows + by) % rows;
    } while (!there(row_at(m, *place)));
}

static void turn(Menu *m, int by)
{
    m->page = (m->page + m->count + by) % m->count;
    if (!there(row_at(m, m->row[m->page])))
        move(m, 1);
}

/* Returns the row that ends it: ROW_RESUME, ROW_RESET, ROW_LAUNCHER, ROW_EXIT */
static int play_menu(Menu *m, int ffx)
{
    /* the International disc confirms with the circle, as all games from Japan */
    const uint16_t yes = ffx && ee_region == REGION_INT ? CIRCLE : CROSS, no = ffx && ee_region == REGION_INT ? CROSS : CIRCLE;
    uint32_t drawn;
    int act = END, turned = 0; /* L, which is still held, has turned the page */

    s_ffx.window = ROWS;
    s_ffx.page = -1;
    s_ffx.pictures = 0;
    turn(m, 0);
    click(CLICK_CURSOR);
    play_draw(m, ffx);
    drawn = host_time_us();
    while (act == END) {
        uint16_t hit = keys();
        const int id = row_at(m, m->row[m->page]);

        turned = turned && (s_last & L);
        if (!hit) {
            if (ffx ? s_ffx.moves || host_time_us() - drawn > 250000 : alive(m)) { /* the help goes on */
                play_draw(m, ffx);
                drawn = host_time_us();
            }
            continue;
        }
        if (!(hit & (LEFT | RIGHT))) /* not at each step */
            options_save();
        if (s_ffx.window == SAY) {
            if (hit & (yes | no | START)) {
                s_ffx.window = ROWS;
                click(CLICK_BACK);
            }
        } else if (s_ffx.window == QUESTION) {
            if (hit & (UP | DOWN | LEFT | RIGHT)) {
                s_ffx.yes = !s_ffx.yes;
                click(CLICK_CURSOR);
            } else if (hit & (yes | no | START)) {
                const int does = hit & yes && !(hit & (no | START)) && s_ffx.yes;

                s_ffx.window = ROWS;
                click(does ? CLICK_CURSOR : CLICK_BACK);
                if (does && s_ffx.act == ROW_DEFAULTS)
                    page_defaults(&m->pages[m->page]);
                else if (does && s_ffx.act >= ROW_GIVE)
                    port_give(s_ffx.act - ROW_GIVE);
                else if (does)
                    act = s_ffx.act;
            }
        } else if (hit & (no | START)) {
            if (hit & START && turned) /* L + Start, which also closes: L came first */
                turn(m, 1);
            click(CLICK_BACK);
            act = ROW_RESUME;
        } else if (hit & (L | R)) {
            turn(m, hit & R ? 1 : -1);
            turned = !(hit & R);
            click(CLICK_BACK);
        } else if (hit & (UP | DOWN)) {
            move(m, hit & DOWN ? 1 : -1);
            click(CLICK_CURSOR);
        } else if (hit & (LEFT | RIGHT)) {
            const int step = hit & RIGHT ? 1 : -1;

            if (id < OPTIONS && is_tune(id)) {
                preview(id, step, ffx);
            } else if (id < OPTIONS && (!s_again || option_slider(id))) { /* only volumes and numbers go on while it is held */
                const int before = option_at(id);

                play_step(id, step, 0);
                if (option_at(id) != before)
                    click(CLICK_CURSOR);
            }
        } else if (hit & yes) {
            click(press(m, id) ? CLICK_CURSOR : CLICK_NOT);
        }
        if (act == END || act == ROW_RESUME) {
            play_draw(m, ffx);
            drawn = host_time_us();
        }
    }
    options_save();
    if (ffx && s_ffx.pictures & 1) /* the game's two pictures are in their turn again */
        ffx_draw(m);
    return act;
}
