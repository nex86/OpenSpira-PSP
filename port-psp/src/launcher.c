/* What of the launcher is always in memory: the game stands still, standby and the ways out of the program. Its menus are in launcher_menu.c and are loaded when they are
 * opened. No PS2 counterpart. */
#include "launcher_own.h"
#include "lent.h"
#include "config.h"
#include "crash.h"
#include "gfx.h"
#include "host.h"
#include "mc.h"
#include "movie.h"
#include "options.h"
#include "parts.h"
#include "../game/include/ffx/port_keys.h"
#include "record.h"
#include "snd.h"
#include "ui.h"
#include <pspkernel.h>
#include <psploadexec.h>
#include <psppower.h>
#include <stdio.h>
#include <string.h>
#include <systemctrl.h>

/* ---------------------------------------------------------------- the game stands still; standby and the end */

static int s_holds, s_holdSema;

void launcher_hold(int reason, int on)
{
    int before, quiet;

    host_sema_wait(s_holdSema); /* the callback thread comes at any time */
    before = s_holds;
    s_holds = on ? before | reason : before & ~reason;
    quiet = (s_holds & ~(HOLD_PAGE | HOLD_DIALOG)) != 0;
    if (!before && s_holds) {
        host_vsync_hold(1);
        movie_pause(1);
    }
    if (quiet != ((before & ~(HOLD_PAGE | HOLD_DIALOG)) != 0))
        snd_pause(quiet);
    if (before && !s_holds) {
        movie_pause(0);
        host_vsync_hold(0);
    }
    host_sema_signal(s_holdSema);
}

int launcher_holds(void) { return s_holds; }
void launcher_pause(int on) { launcher_hold(HOLD_DUMP, on); }
void launcher_page(int on) { launcher_hold(HOLD_DIALOG, on); }

/* Before standby all accesses end; after it the files are opened again when they are used next (host_pread), and the clock is set again.
 * The firmware waits until this callback has begun, not until it is done, and a scePowerLock in here would wait until the standby is over. The Media
 * Engine has its own way (mefirm/mefirm.c). */
static volatile int s_asleep; /* 1 = the switch was pushed, 2 = the standby has begun */
static uint32_t s_pushed;

static void awake(const char *how)
{
    s_asleep = 0;
    host_io_hold(0);
    lent_sleep(0); /* reads the swap file */
    movie_file_power(1);
    launcher_hold(HOLD_STANDBY, 0);
    host_log("standby: %s\n", how);
}

void launcher_power(int flags)
{
    if (flags & (PSP_POWER_CB_SUSPENDING | PSP_POWER_CB_STANDBY | PSP_POWER_CB_POWER_SWITCH)) {
        int before = s_asleep;

        s_pushed = host_time_us();
        s_asleep = flags & (PSP_POWER_CB_SUSPENDING | PSP_POWER_CB_STANDBY) ? 2 : before ? before : 1;
        if (before)
            return;
        lent_sleep(1); /* while the game still runs: its thread comes to the end of a picture */
        launcher_hold(HOLD_STANDBY, 1);
        movie_file_power(0);
        host_io_hold(1);
        host_log("standby\n");
    } else if (flags & PSP_POWER_CB_RESUME_COMPLETE) {
        clock_apply();
        if (s_asleep)
            awake("ended");
    }
}

/* each second, from the thread that watches the program: the switch was pushed, but no standby came. Something in the firmware can refuse it. */
void launcher_watch(void)
{
    if (s_asleep == 1 && host_time_us() - s_pushed > 6000000)
        awake("did not come");
}

/* the program is started anew with a word for its launcher: "launcher" opens it, "start" goes straight into the game */
static char s_arguments[256 + 24];
const char *launcher_word = "launcher", *launcher_told;
static const char *s_other;

/* the program's path, and behind it the other arguments; returns only if it cannot be started */
static void run(char *arguments, int size)
{
    struct SceKernelLoadExecParam param = { sizeof param, size, arguments, NULL };
    struct SceKernelLoadExecVSHParam vsh = { .size = sizeof vsh, .args = size, .argp = arguments, .key = "game" };
    int r;

    host_log("launcher: %s\n", arguments);
    r = sceKernelLoadExec(arguments, &param);
    host_log("launcher: LoadExec %08x\n", r); /* only an error comes back: then the way of the custom firmware's own menus */
    r = sctrlKernelLoadExecVSHMs2(arguments, &vsh);
    host_log("launcher: LoadExecVSH %08x\n", r);
}

void launcher_leave(int restart)
{
    const char *s_program = s_arguments;
    int size = strlen(s_arguments) + 1;

    launcher_hold(HOLD_END, 1);
    movie_file_end();
    mc_shutdown();
    snd_stop();
    record_flush();
    host_io_hold(1);
    if (option_show > 1)
        crash_log();
    if (debug_leave)
        debug_leave();
    clock_restore();
    lent_end();
    if (restart && s_other) { /* another program beside this one, which starts this one again: it gets its name and the word */
        static char all[sizeof s_arguments * 2];
        int n = snprintf(all, sizeof all, "%s%s", host_dir(), s_other) + 1;

        memcpy(all + n, s_program, size);
        n += size;
        strcpy(all + n, launcher_word);
        run(all, n + strlen(launcher_word) + 1);
    }
    if (restart) {
        strcpy(s_arguments + size, launcher_word);
        run(s_arguments, size + strlen(launcher_word) + 1);
    }
    sceKernelExitGame();
    for (;;)
        sceKernelSleepThread();
}

void launcher_other(const char *name)
{
    s_other = name;
    launcher_restart();
}

void launcher_restart(void)
{
    launcher_word = "start";
    launcher_leave(1);
}

/* ---------------------------------------------------------------- the menus: a PSP with 64 MB keeps them once they are loaded */

static const MenuPart *s_menu;
static int s_users;

static const MenuPart *menu(void)
{
    if (!s_menu)
        s_menu = part_load(PART_MENU);
    s_users += s_menu != 0;
    return s_menu;
}

static void menu_done(void)
{
    if (!--s_users && host_small()) {
        s_menu = 0;
        part_drop(PART_MENU);
    }
}

void launcher_run(void)
{
    const MenuPart *m = menu();

    if (!m)
        host_fatal("The launcher cannot be loaded from data/overlays.bin: the file is missing, damaged or of another version. Copy the whole folder OPENSPIRA again.");
    m->start();
    menu_done();
}

void launcher_movie(const char *text)
{
    const MenuPart *m = menu();

    if (!m)
        host_fatal("%s", text);
    m->movie(text);
    menu_done();
}

void config_defaults(void)
{
    const MenuPart *m = menu();

    if (!m) {
        osd_message("Not enough memory for this here.");
        return;
    }
    m->defaults();
    menu_done();
}

/* its texts are shown while the game runs */
void launcher_stretched(void)
{
    osd_note("Title, logos and map are stretched: PSP.BIN is missing.", "Start ffxprep.exe again with your disc image, it adds the file.");
}

static volatile int s_black;

void launcher_skip_picture(void) { s_black = 1; }

void launcher_frame(void)
{
    static int waited, last;
    const MenuPart *m;

    if ((uint32_t)(sceKernelGetSystemTimeWide() / 1000000) - pad_used < 900)
        scePowerTick(PSP_POWER_TICK_ALL); /* no dark display or standby in the long scenes without buttons, but still when nobody plays */
    if (s_black) { /* a scene is skipped: a black picture until the next one is drawn */
        s_black = 0;
        gfx_menu_begin(0);
        ui_text(W - 24 - ui_text_width("Skipping...", -1), H - 34, WHITE, "Skipping...");
        gfx_menu_show(0);
    }
    if (!pad_menu_waits() || (!gfx_preview_keep() && ++waited < 30)) /* the picture behind it comes with the next one */
        return;
    waited = 0;
    pad_menu_requested();
    m = menu();
    if (!m) {
        osd_message("Not enough memory for the menu here.");
        return;
    }
    m->play(&last);
    menu_done();
}

void launcher_init(const char *program, const char *word)
{
    snprintf(s_arguments, sizeof s_arguments - 16, "%s", program);
    launcher_told = word;
    s_holdSema = host_sema_create(1, 1);
    options_first();
}
