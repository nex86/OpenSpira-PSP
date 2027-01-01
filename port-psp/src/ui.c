/* Text and boxes of the port's own menus (launcher.c, options.c), drawn with sceGu* in through mode on the pictures that gfx_menu_begin
 * prepares, and the lines over the game's picture (osd_*): those of the option "Show", and at the start what is missing. */
#include "ui.h"
#include "ee_mem.h"
#include "gfx.h"
#include "host.h"
#include "launcher.h"
#include "load.h"
#include "options.h"
#include "pace.h"
#include "profile.h"
#include "record.h"
#include "../game/include/ffx/port_keys.h"
#include <pspgu.h>
#include <pspkernel.h>
#include <psppower.h>
#include <stdio.h>
#include <string.h>
#include "launcher_font.h"

typedef struct { int16_t u, v; uint32_t color; int16_t x, y, z; } Corner;
#define CORNER (GU_TEXTURE_16BIT | GU_COLOR_8888 | GU_VERTEX_16BIT | GU_TRANSFORM_2D)

void ui_rect(int x, int y, int w, int h, uint32_t color)
{
    Corner *c = sceGuGetMemory(2 * sizeof *c);

    c[0] = (Corner){ 0, 0, color, x, y, 0 };
    c[1] = (Corner){ 0, 0, color, x + w, y + h, 0 };
    sceGuDisable(GU_TEXTURE_2D);
    sceGuDrawArray(GU_SPRITES, CORNER, 2, 0, c);
}

static int glyph(char c) { return c > ' ' && c <= '~' ? c - ' ' : 0; }

int ui_text_width(const char *text, int n)
{
    int w = 0;

    for (; n-- && *text; text++)
        w += s_glyph[glyph(*text)].advance;
    return w;
}

/* half: the size in halves, 2 = as the font is */
void ui_text_part(int x, int y, int half, uint32_t color, const char *text, int n)
{
    static const uint32_t __attribute__((aligned(16))) levels[16] = { /* white, coverage in alpha */
        0x00FFFFFF, 0x11FFFFFF, 0x22FFFFFF, 0x33FFFFFF, 0x44FFFFFF, 0x55FFFFFF, 0x66FFFFFF, 0x77FFFFFF,
        0x88FFFFFF, 0x99FFFFFF, 0xAAFFFFFF, 0xBBFFFFFF, 0xCCFFFFFF, 0xDDFFFFFF, 0xEEFFFFFF, 0xFFFFFFFF };
    Corner *c = sceGuGetMemory(2 * n * sizeof *c);
    int i, count = 0;

    for (i = 0; i < n; i++) {
        int g = glyph(text[i]), u = s_glyph[g].x, v = s_glyph[g].row * FONT_CELL;

        if (g) {
            c[count++] = (Corner){ u, v, color, x, y, 0 };
            c[count++] = (Corner){ u + s_glyph[g].width, v + FONT_CELL, color, x + s_glyph[g].width * half / 2, y + FONT_CELL * half / 2, 0 };
        }
        x += s_glyph[g].advance * half / 2;
    }
    sceGuEnable(GU_TEXTURE_2D);
    sceGuClutMode(GU_PSM_8888, 0, 0xFF, 0);
    sceGuClutLoad(2, levels);
    sceGuTexMode(GU_PSM_T4, 0, 0, 0);
    sceGuTexImage(0, FONT_WIDTH, FONT_HEIGHT, FONT_WIDTH, s_font);
    sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);
    sceGuTexFilter(half == 2 ? GU_NEAREST : GU_LINEAR, half == 2 ? GU_NEAREST : GU_LINEAR);
    sceGuTexWrap(GU_CLAMP, GU_CLAMP);
    if (count)
        sceGuDrawArray(GU_SPRITES, CORNER, count, 0, c);
}

void ui_text(int x, int y, uint32_t color, const char *s) { ui_text_part(x, y, 2, color, s, strlen(s)); }

/* breaks the lines at spaces */
void ui_text_lines(int x, int y, int w, int lines, uint32_t color, const char *s)
{
    while (*s && lines-- > 0) {
        int n = 0, end = 0;

        while (s[n] && s[n] != '\n' && ui_text_width(s, n + 1) <= w)
            if (s[++n] == ' ' || s[n] == '\n' || !s[n])
                end = n;
        if (!end || !lines)
            end = n;
        ui_text_part(x, y, 2, color, s, end);
        y += FONT_CELL;
        s += end;
        while (*s == ' ' || *s == '\n')
            s++;
    }
}

int ui_dim; /* the next rows cannot be used */

void ui_row(int x, int y, int w, int h, int at, int selected, int choices, const char *label, const char *value)
{
    if (selected)
        ui_rect(x + 4, y, w - 8, h, BAR);
    y += (h - FONT_CELL) / 2 - 1;
    ui_text(x + 14, y + 1, ui_dim ? DIM : selected ? WHITE : GREY, label);
    if (!value)
        return;
    if (selected && choices > 1 && !ui_dim) {
        ui_text(x + at, y + 1, GOLD, "<");
        ui_text(x + w - 20, y + 1, GOLD, ">");
    }
    ui_text(x + at + 14, y + 1, ui_dim ? DIM : selected ? GOLD : WHITE, value);
}

void ui_slider(int x, int y, int w, int part, int selected)
{
    const int at = (w - 4) * part / 100;

    ui_rect(x, y, w, 4, DIM);
    ui_rect(x, y, at + 2, 4, selected ? GOLD : GREY);
    ui_rect(x + at, y - 3, 4, 10, selected ? GOLD : WHITE);
}

/* ---------------------------------------------------------------- over the game's picture */

extern volatile uint8_t g_FFXVideoMode; /* the game's: 0 = 60 Hz, 1 = 50 Hz */
static char s_osd[11][80];
static int s_osdLines;
static const char *s_note[3]; /* two faults, and what helps */
static int s_noted; /* times that they are shown, 0.5 s each */

static void osd_line(const char *text) { snprintf(s_osd[s_osdLines++], sizeof *s_osd, "%s", text); }

void osd_note(const char *what, const char *help)
{
    s_note[s_note[0] != 0] = what;
    s_note[2] = help;
    s_noted = 30;
}

/* what takes the most time of a step: " map 8123 figures 6011" as "map 8.1  figures 6.0 ms" */
static void osd_parts(void)
{
    static ProfSum sum;
    char parts[160], name[24], line[80];
    const char *p = parts;
    unsigned us;
    int i, n, k = 0;

    prof_work(&sum, parts, sizeof parts);
    for (i = 0; i < 4 && sscanf(p, " %23s %u%n", name, &us, &n) == 2; i++, p += n)
        k += snprintf(line + k, sizeof line - k, "%s %u.%u  ", name, us / 1000, us / 100 % 10);
    if (k) {
        snprintf(line + k - 1, sizeof line - k + 1, "ms");
        osd_line(line);
    }
}

static const char *percent(int n, char text[8])
{
    snprintf(text, 8, n < 0 ? "-" : "%d%%", n);
    return text;
}

/* the rest of "Details + Perfmon"; time, steps, pictures: since the last call */
static void osd_load(uint32_t time, int steps, int pictures)
{
    static struct GfxStats last;
    char line[80], text[3][8];
    Load load;
    uint32_t wait;

    load_read(&load, time);
    if (gfx_stats.frames - last.frames > 60) { /* it was off: these are not the numbers of this time */
        last = gfx_stats;
        return;
    }
    snprintf(line, sizeof line, "CPU %s  GE %s  ME %s  bus %d MHz", percent(load.cpu, text[0]), percent(load.ge, text[1]), percent(load.me, text[2]),
             scePowerGetBusClockFrequencyInt());
    osd_line(line);
    osd_parts();
    wait = (gfx_stats.waitTime - last.waitTime) / steps / 100;
    snprintf(line, sizeof line, "waits for the GE %u.%u ms  sound %u.%u ms", (unsigned)wait / 10, (unsigned)wait % 10, (unsigned)(load.sound / steps / 1000),
             (unsigned)(load.sound / steps / 100 % 10));
    osd_line(line);
    pictures = pictures ? pictures : 1;
    snprintf(line, sizeof line, "%u draws  %u vertices  %u textures", (unsigned)((gfx_stats.prims - last.prims) / pictures),
             (unsigned)((gfx_stats.vertices - last.vertices) / pictures), (unsigned)((gfx_stats.textures - last.textures) / pictures));
    osd_line(line);
    last = gfx_stats;
}

/* after each step of the game's thread */
void osd_step(int drawn)
{
    static uint32_t since, idle;
    static int steps, pictures;
    uint32_t now = host_time_us(), time = now - since;
    char line[80];
    int n[4];
    float at[3];

    record_step(drawn);
    steps++;
    pictures += drawn;
    if (time < 500000)
        return;
    s_osdLines = 0;
    if (option_show && time < 5000000) {
        uint32_t work = time - (gfx_stats.idleTime - idle);
        int k = snprintf(line, sizeof line, "%u.%u fps", (unsigned)(pictures * 10000000ull / time / 10), (unsigned)(pictures * 10000000ull / time % 10));

        if (pace_goes_on) /* the steps of the main loop: the game's own time */
            k += snprintf(line + k, sizeof line - k, "  speed %u%%", (unsigned)(steps * 100000000ull / time / (g_FFXVideoMode ? 25 : 30)));
        osd_line(line);
        if (option_show > 1) {
            snprintf(line, sizeof line, "%u.%u ms a step  %d MHz", (unsigned)(work / steps / 1000), (unsigned)(work / steps / 100 % 10), clock_now());
            osd_line(line);
            snprintf(line, sizeof line, "%u KB free, most %u KB", (unsigned)sceKernelTotalFreeMemSize() / 1024, (unsigned)sceKernelMaxFreeMemSize() / 1024);
            osd_line(line);
            if (port_place(n, at))
                snprintf(line, sizeof line, "room %d/%d story %d  %.0f %.0f %.0f", n[0], n[1], n[2], (double)at[0], (double)at[1], (double)at[2]);
            else
                snprintf(line, sizeof line, "room %d/%d story %d battle %d/%d", n[0], n[1], n[2], n[3] >> 16, n[3] & 0xFFFF);
#ifdef EDGE_CHECK
            extern uint32_t ge_frame;
            extern float gfx_depth_unit;

            snprintf(line + strlen(line), sizeof line - strlen(line), "  picture %u, depth x %.0f", (unsigned)ge_frame, (double)(gfx_depth_unit * 256));
#endif
            osd_line(line);
            if (option_show > 2)
                osd_load(time, steps, pictures);
        }
    }
    if (s_noted) {
        for (int i = 0; i < 3; i++)
            if (s_note[i])
                osd_line(s_note[i]);
        s_noted--;
    }
    since = now;
    idle = gfx_stats.idleTime;
    steps = pictures = 0;
}

static const char *volatile s_message;
static volatile uint32_t s_messageAt;

int osd_message(const char *text)
{
    static char own[80]; /* it may come from a part of the program that is gone soon (parts.h) */
    const int was = s_message != 0;

    s_messageAt = host_time_us();
    if (text) {
        snprintf(own, sizeof own, "%s", text);
    }
    s_message = text ? own : 0;
    return was;
}

void osd_draw(void)
{
    const char *message = s_message;
    int i;

    if (message && host_time_us() - s_messageAt > 2000000)
        s_message = message = 0;
    if (!s_osdLines && !message)
        return;
    gfx_over_begin();
    if (message) {
        ui_rect(4, 268 - FONT_CELL, ui_text_width(message, -1) + 8, FONT_CELL, 0xB0000000);
        ui_text(8, 268 - FONT_CELL, WHITE, message);
    }
    for (i = 0; i < s_osdLines; i++) {
        ui_rect(4, 4 + i * FONT_CELL, ui_text_width(s_osd[i], -1) + 8, FONT_CELL, 0xB0000000);
        ui_text(8, 4 + i * FONT_CELL, WHITE, s_osd[i]);
    }
    gfx_over_end();
}
