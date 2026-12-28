/* The main loop's wait for its next step, in the place of TkSyncV(2) (port, see src/pace.h). TkSyncV forgets how late a step was and waits
 * for a vertical blank in any case: steps of 34 ms would take 50. Here the next one begins at once; the time that is missing is kept for
 * Auto Frameskip, and without it only up to one blank. */
#include "common.h"
#include "ffx/globals.h"
#include "ffx/funcs_op.h"
#include "ffx/platform_cd.h"

extern volatile u8 g_CdBGRequest;
extern int pace_goes_on;
extern volatile int port_skipping;
int pace_next(int late);
void pace_draw(void);
void gfx_idle(int waits);
void host_delay(int us);
void prof_in(void);
void prof_out(int part);
int pad_feed(int wanted, int blanks);
s32 TkSyncV(s32 a);
void cd_wait(void);

/* what TkSyncV does besides waiting */
static void go_on(int wanted, int blanks)
{
    TkSyncVDI();
    g_TkGsCsrSaved = g_TkGsCsrLatest;
    TkSyncVStub();
    g_TkSyncVCounter = 1;
    TkSyncVEI();
    g_TkLastSyncVCounter = pad_feed(wanted, blanks);
    TkSetSoundSyncVFlag();
    TkSetSoundSyncVFlag2();
    TkSetSoundSyncVFlag3();
    TkSndClearKickFlag();
}

/* In the place of TkSyncV(0) while the game stands still until its files are there. A file takes several turns, and most of the time went
 * by with waiting for the next vertical blank. */
void pace_load(void)
{
    cd_wait();
    if (g_TkSyncVCounter > 1) {
        go_on(1, g_TkSyncVCounter - 1);
    }
}

/* The main loop and the menus' loop go on with the files only once in each step, and a file takes several turns (read, unpack). This is the
 * second time: in the main loop at the start of a step, because what the last one began is finished by now; in the menus' loop after the
 * scripts, so that a file is read while the step waits for its end. */
void pace_files(void)
{
    int i;

    for (i = 0; i < 0x40 && !g_CdChannels[i].active; i++) {
    }
    if (i < 0x40 && !sceCdSync(1) && !g_CdBGRequest) {
        FileReadMain();
    }
}

void pace_sync(void)
{
    static s32 before; /* blanks that this step began too late */
    s32 late, passed;  /* g_TkSyncVCounter is 1 when a step begins on time */
    int i;

    if (port_skipping) { /* as fast as it goes */
        go_on(2, 2);
        before = 0;
        pace_next(0);
        host_delay(2000); /* the game's background thread has a lower priority: it loads effects while this one waits */
        return;
    }
    pace_goes_on = g_SgDispMode == 0;
    if (!pace_goes_on) { /* a movie has its own clock */
        TkSyncV(2);
        before = 0;
        pace_next(0);
        pace_draw();
        return;
    }
    gfx_idle(1);
    while (g_TkSyncVCounter < 2) {
        WaitSema(TkGetSyncVSema());
    }
    gfx_idle(2);
    prof_in();
    for (i = 0; i < 20 && g_CdBGRequest != 0 && g_TkSyncVCounter >= 3; i++) { /* nothing below waits when every step is late: */
        host_delay(1000); /* a file is unpacked in a thread with a lower priority, which the next room waits for */
    }
    prof_out(30);
    while (g_TkSyncVCounter < 3) {
        WaitSema(TkGetSyncVSema());
    }
    gfx_idle(0);
    g_TkGsCsrSaved = g_TkGsCsrLatest;
    TkSyncVStub();
    TkSyncVDI();
    late = g_TkSyncVCounter - 3;
    passed = late + 2 - before; /* held buttons repeat in real time */
    before = late = pace_next(late);
    g_TkSyncVCounter = 1 + late;
    TkSyncVEI();
    g_TkLastSyncVCounter = pad_feed(2, passed < 1 ? 1 : passed);
    TkSetSoundSyncVFlag();
    TkSetSoundSyncVFlag2();
    TkSetSoundSyncVFlag3();
    TkSndClearKickFlag();
}
