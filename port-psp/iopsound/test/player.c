/* The player that driver.c comes from, with its own SPU2 and tables: the reference of the test. build.sh hides all but the four player_ functions. */
#include "spu2.c"
#include "engine.c"
#include "formats.c"
#include "driver.c"

static Engine s_engine;
static EngCtl s_ctl = {.loop = 1, .gain = ENG_GAIN_ONE};

int player_open(const u8 *bgm, size_t bgmSize, const u8 *wd, size_t wdSize) { return eng_load(&s_engine, bgm, bgmSize, wd, wdSize); }
int player_render(s16 *out) {
    s_engine.gain_target = s_ctl.gain;
    return eng_render(&s_engine, &s_ctl, out);
}
void player_close(void) { eng_unload(&s_engine); }
const Spu *player_spu(void) { return &s_engine.spu; }
