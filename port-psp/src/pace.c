/* Auto Frameskip (experimental), an option of the port. The game counts its time in steps of two vertical blanks, 30 or 25 a second. Each
 * step runs whole, with input, scripts, battle, effects and sound. If one ends more than a step late, the next one is not drawn: the
 * renderer drops the drawings and keeps what lasts (GS registers, uploads). There is no pattern; as soon as the time is enough,
 * each step is drawn again. With pace_below nothing is left out, and a slow game slows down as without the option, until fewer pictures a
 * second than that would be drawn. */
#include "pace.h"
#include "dialog.h"
#include "gfx.h"
#include "host.h"
#include "options.h"

#define STEP 2      /* vertical blanks */
#define MOST 3      /* steps without a picture, one after the other */
#define LIMIT 8     /* blanks that are caught up; behind that the game stood still (loading) or the PSP is too slow */

#define STAYS 60    /* steps for which it goes on at least, so that it does not flicker around the limit */

int pace_goes_on, pace_on, pace_below = 29, gfx_skip, pace_left_out, pace_limit;
struct PaceStats pace_stats;
static int s_skips;

static void test_report(void)
{
    static struct PaceStats first;
    static uint32_t since;
    uint32_t now = host_time_us();

    if (pace_stats.steps < 400) { /* the start and its loading */
        return;
    }
    if (!since || now - since >= 60000000) {
        if (since) {
            unsigned steps = pace_stats.steps - first.steps, skipped = pace_stats.skipped - first.skipped;

            host_log("pace: %u ms, %u steps, %u pictures, %u overloads, option %d, at most %d pictures a second\n", (unsigned)(now - since) / 1000, steps,
                     steps - skipped, pace_stats.overloads - first.overloads, pace_on, pace_limit);
        }
        since = now;
        first = pace_stats;
    }
}

/* Is the game slower than the player wants it to be before pictures are left out? By the time of the steps that are drawn: that is what each would take
 * without the option. */
static int too_slow(int late)
{
    static uint32_t last;
    static int average, stays;
    const uint32_t now = host_time_us();
    const int took = now - last, step = option_rate ? 40000 : 33367, most = 1000000 / (pace_below + 1);

    last = now;
    if (!pace_on || most <= step) {
        average = step, stays = 0;
        return pace_on;
    }
    if (!pace_left_out && late <= LIMIT && !port_skipping) {
        average += (took - average) / 4;
    }
    if (average > most) {
        stays = STAYS;
    } else if (stays && (stays > 1 || average < (most * 15 / 16 > step + step / 64 ? most * 15 / 16 : step + step / 64))) {
        stays--;
    }
    return stays != 0;
}

int pace_next(int late)
{
    const int on = too_slow(late);

    pace_stats.steps++;
    if (late > LIMIT) {
        late = 0;
        pace_stats.overloads++;
    }
    pace_left_out = gfx_skip = port_skipping || (on && !dialog_open && late >= STEP && s_skips < MOST);
    s_skips = gfx_skip && !port_skipping ? s_skips + 1 : 0;
    pace_stats.skipped += gfx_skip;
    if (pace_limit) {
        test_report();
    }
    return on || late < 1 ? late : 1; /* without the option a short delay is made up for, not more */
}

void pace_draw(void) { gfx_skip = s_skips = 0; }

void pace_ready(void)
{
    static uint32_t last;

    if (pace_limit) {
        int left = (int)(last + 1000000 / pace_limit - host_time_us());

        if (left > 0 && left <= 1000000) {
            host_delay(left);
        }
        last = host_time_us();
    }
}
