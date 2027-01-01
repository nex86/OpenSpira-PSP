/* The PSP's buttons as the PS2's controller.
 *   nub = left stick, L / R = L1 / R1, the others as they are
 *   SELECT held + L / R = L2 / R2 (lists by pages, turn order, tilt of the sphere grid); L3, R3 and the right stick have no other use in
 *   the game than its developers' tools and Lulu's overdrive, which takes the nub (game/patches.py)
 *   L held, then START = the port's own menu, L held, then SELECT = saving and loading as at a save sphere (port_sphere.c): always, and the game sees neither.
 *   SELECT held first keeps its meaning. START in a scene: Triangle held for two seconds skips it (port_skip.c)
 *   With "Hotkeys" on:
 *     SELECT + START the port's menu, too
 *     L, R and SELECT together, in any order: a screenshot (shot.c). So SELECT waits a moment for the second shoulder button
 *     L + UP + TRIANGLE the free camera on and off, if "Free Camera" is on; while it is there it has all the buttons but SELECT and START (freecam/freecam.c)
 *   With "Save GE framedump" on, whatever "Hotkeys" is: L, R and START together, in any order: a file with all of the GE's picture (ge_dump.c). Then
 *     START waits a moment for the second shoulder button, too
 * The PSP's program needs more than the two vertical blanks of a PS2 frame, so the buttons are collected 50 times a second and given to
 * the game once a frame: a short press between two frames is not lost, and none counts twice. */
#include "dialog.h"
#include "freecam.h"
#include "ge_dump.h"
#include "host.h"
#include "pace.h"
#include "shot.h"
#include "../game/include/ffx/port_keys.h"
#include <math.h>
#include <pspctrl.h>
#include <pspkernel.h>
#include <string.h>

#define SELECT 0x0100
#define START 0x0800
#define DEAD 24.0f /* of 128: a worn nub does not come back to its middle */
#define FULL 112.0f
#define START_WAIT 5 /* polls that START waits for a SELECT, and SELECT for the other shoulder button */

static uint16_t s_now, s_given;            /* held at the last poll, held as the game knows it */
static uint16_t s_on = 0, s_off = 0xFFFF;  /* seen pressed, seen released since the game last looked */
static unsigned s_ignore;                  /* PSP buttons that do not count until they are let go */
static int s_select, s_start, s_l, s_r, s_combo;
static int s_wait, s_waits; /* polls since L + SELECT or START, and which key that is, 0 = the menu */
static volatile int s_menu, s_first, s_keys;
int pad_keys_on, freecam_wanted;
volatile uint32_t pad_used;
static uint8_t s_stick[8][2] = { { 0x80, 0x80 } };
static unsigned s_sticks;
static HostPad s_out = { 0, 0x80, 0x80, 0x80, 0x80 }, s_free;

static void stick(int x, int y, uint8_t *out)
{
    float r, f;

    x -= 128;
    y -= 128;
    r = sqrtf((float)(x * x + y * y));
    if (r <= DEAD) {
        x = y = 0;
    } else {
        f = (r - DEAD) * (128.0f / (FULL - DEAD)) / r;
        x = (int)(x * f);
        y = (int)(y * f);
    }
    out[0] = x < -128 ? 0 : x > 127 ? 255 : x + 128;
    out[1] = y < -128 ? 0 : y > 127 ? 255 : y + 128;
}

/* L or R: which PS2 button it is stays until it is let go. */
static int shoulder(int down, int was, int shift, int one, int two)
{
    if (!down || was) {
        return down ? was : 0;
    }
    if (shift) {
        s_select = 2;
        return two;
    }
    return one;
}

static uint16_t mapped(unsigned buttons)
{
    static const struct { unsigned psp; uint16_t ps2; } map[] = {
        { PSP_CTRL_UP, 0x1000 }, { PSP_CTRL_RIGHT, 0x2000 }, { PSP_CTRL_DOWN, 0x4000 }, { PSP_CTRL_LEFT, 0x8000 },
        { PSP_CTRL_TRIANGLE, 0x0010 }, { PSP_CTRL_CIRCLE, 0x0020 }, { PSP_CTRL_CROSS, 0x0040 }, { PSP_CTRL_SQUARE, 0x0080 },
        { PSP_CTRL_LTRIGGER, 4 }, { PSP_CTRL_RTRIGGER, 8 }, { PSP_CTRL_SELECT, SELECT }, { PSP_CTRL_START, START },
    };
    uint16_t held = 0;
    unsigned i;

    for (i = 0; i < sizeof map / sizeof *map; i++)
        held |= buttons & map[i].psp ? map[i].ps2 : 0;
    return held;
}

uint16_t host_buttons(void)
{
    SceCtrlData pad;

    sceCtrlPeekBufferPositive(&pad, 1);
    return mapped(pad.Buttons) | debug_buttons();
}

static void combine(int key)
{
    if (key) {
        s_keys |= key;
    } else {
        s_menu = 1;
    }
    s_ignore |= PSP_CTRL_SELECT | PSP_CTRL_START | PSP_CTRL_LTRIGGER | PSP_CTRL_RTRIGGER;
    s_wait = 0;
}

/* at each vertical blank of the PS2, in its thread */
void pad_poll(void)
{
    const unsigned both = PSP_CTRL_SELECT | PSP_CTRL_START, view = PSP_CTRL_UP | PSP_CTRL_TRIANGLE, shot = PSP_CTRL_LTRIGGER | PSP_CTRL_RTRIGGER | PSP_CTRL_SELECT,
                   dump = PSP_CTRL_LTRIGGER | PSP_CTRL_RTRIGGER | PSP_CTRL_START;
    SceCtrlData pad;
    unsigned b, i;
    uint16_t held = 0, tap = 0;

    if (dialog_open) { /* the system's dialog has the buttons; pad_flush ends this */
        s_now = s_on = 0;
        s_off = 0xFFFF;
        s_stick[0][0] = s_stick[0][1] = 0x80;
        s_sticks = 1;
        return;
    }
    sceCtrlPeekBufferPositive(&pad, 1);
    s_ignore &= pad.Buttons;
    b = pad.Buttons & ~s_ignore;
    if (pad_keys_on && (b & shot) == shot) {
        shot_wanted = 1;
        s_ignore |= shot;
        b &= ~s_ignore;
        s_select = s_wait = 0;
    }
    if (ge_dump_keys && (b & dump) == dump) {
        ge_dump_wanted = 1;
        s_ignore |= dump;
        b &= ~s_ignore;
        s_start = s_wait = 0;
    }
    if ((b & both) && !s_select && !s_start && !s_combo && s_l == 4) {
        s_waits = b & PSP_CTRL_START ? 0 : KEY_SPHERE;
        if ((ge_dump_keys || !(b & PSP_CTRL_START)) && ++s_wait < START_WAIT) {
            b &= ~both;
        } else {
            combine(s_waits);
            b &= ~s_ignore;
        }
    } else if (s_wait) { /* let go before that */
        combine(s_waits);
        b &= ~s_ignore;
    }
    if (freecam_wanted && (s_l == 4 || (!s_l && !s_select && (b & PSP_CTRL_LTRIGGER))) && (b & view) == view) {
        s_keys |= KEY_FREECAM;
        s_ignore |= view | PSP_CTRL_LTRIGGER;
        b &= ~s_ignore;
    }
    if (pad_keys_on && (b & both) == both && !s_combo) {
        s_combo = s_menu = 1;
    }
    if (s_combo) {
        s_combo = (b & both) != 0;
        s_select = s_start = 0;
        b &= ~both;
    }
    /* SELECT counts when it is let go, START a moment after it was pressed: before that it is not known what they are for */
    if (b & PSP_CTRL_SELECT) {
        s_select |= !s_select;
    } else {
        tap |= s_select == 1 ? SELECT : 0;
        s_select = 0;
    }
    if (b & PSP_CTRL_START) {
        s_start += s_start < START_WAIT;
        held |= s_start == START_WAIT ? START : 0;
    } else {
        tap |= s_start > 0 && s_start < START_WAIT ? START : 0;
        s_start = 0;
    }
    s_l = shoulder((b & PSP_CTRL_LTRIGGER) != 0, s_l, s_select, 4, 1);
    s_r = shoulder((b & PSP_CTRL_RTRIGGER) != 0, s_r, s_select, 8, 2);
    held |= s_l | s_r | debug_buttons() | mapped(b & ~(both | PSP_CTRL_LTRIGGER | PSP_CTRL_RTRIGGER));
    if (pad.Buttons & 0xFFFF) {
        pad_used = sceKernelGetSystemTimeWide() / 1000000;
    }
    s_now = held;
    s_on |= held | tap;
    s_off |= ~held;
    i = s_sticks < 7 ? s_sticks++ : 7;
    stick(pad.Lx, pad.Ly, s_stick[i]);
}

/* What the game reads next. It takes one or two samples a frame: the first is the past, buttons as before and the stick on its way, the
 * last one has the news. */
void pad_next(int last)
{
    int intr = sceKernelCpuSuspendIntr();
    unsigned n = s_sticks > 0 ? s_sticks - 1 : 0;
    uint16_t before = s_given;

    if (last) {
        s_given ^= (s_given & s_off) | (~s_given & s_on);
        s_on = s_now;
        s_off = ~s_now;
        memcpy(&s_out.lx, s_stick[n], 2);
        memcpy(s_stick[0], s_stick[n], 2);
        s_sticks = 0;
    } else {
        memcpy(&s_out.lx, s_stick[n / 2], 2);
    }
    s_out.buttons = s_given;
    s_free = s_out;
    if (freecam_on) {
        s_out = (HostPad){ 0, 0x80, 0x80, 0x80, 0x80 };
    }
    if (port_skipping) {
        if (s_given & ~before & START)
            port_skip_stop();
        s_out = (HostPad){ last ? port_skip_buttons() : 0, 0x80, 0x80, 0x80, 0x80 };
    }
    sceKernelCpuResumeIntr(intr);
}

void host_pad(HostPad *out) { *out = s_out; }
void pad_free(HostPad *out) { *out = s_free; }

int pad_hotkeys(void)
{
    int intr = sceKernelCpuSuspendIntr(), keys = s_keys;

    s_keys = 0;
    sceKernelCpuResumeIntr(intr);
    return keys;
}

/* L + START: 1 once, then only after both were let go */
int pad_menu_requested(void)
{
    int wanted = s_menu;

    s_menu = 0;
    return wanted;
}

int pad_menu_waits(void) { return s_menu; }
void pad_menu_request(int first) { s_first = first, s_menu = 1; } /* from the game's page Config */

int pad_menu_first(void) /* it opens on its first page */
{
    int first = s_first;

    s_first = 0;
    return first;
}

/* after a menu of the port: buttons that are still held are not the game's */
void pad_flush(void)
{
    int intr = sceKernelCpuSuspendIntr();
    SceCtrlData pad;

    sceCtrlPeekBufferPositive(&pad, 1);
    s_ignore = pad.Buttons;
    s_now = s_on = 0;
    s_off = 0xFFFF;
    s_select = s_start = s_l = s_r = s_combo = s_menu = s_keys = s_wait = shot_wanted = ge_dump_wanted = 0;
    sceKernelCpuResumeIntr(intr);
}
