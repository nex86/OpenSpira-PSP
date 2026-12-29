/* port: for src/debug.c, what it needs from the game's structures */
#include "common.h"
#include "ffx/yi_map.h"
#include "ffx/globals.h"
#include "ffx/funcs_battle.h"
#include "ffx/funcs_atel.h"
#include "ffx/atel_expansion.h"
#include "ffx/port_keys.h"
#include "ffx/menu_work_addr.h"
#include "ffx/id_map.h"

void host_log(const char *format, ...);
void snd_quiet(int on);
int MsBattleGetNum(void);
int MovieIsActive(void);
extern s32 g_SgMenuPendingId;
extern s8 g_SgDispMode;

int debug_load(int row, int *story)
{
    int mc_slot_file(int slot, void *data, int size);
    void TkMenuCopyLoadedSave(SaveData *dst, SaveFile *src);
    int TkCalcCrc16(int size, u8 *data);
    SaveFile *f = MENU_SAVE_FILE;
    SaveData *r = TkGetSaveEventAddress();
    u16 sum;

    if (mc_slot_file(row, f, sizeof *f) != 0) {
        return -1;
    }
    sum = f->body.checksum;
    f->body.checksum = 0;
    if (sum != 0 && sum != (u16)TkCalcCrc16(sizeof f->body, (u8 *)&f->body)) {
        return -2;
    }
    TkMenuCopyLoadedSave(r, f);
    TkRefreshSoundMode();
    TkRefreshHDD();
    *story = r->eventVars.fields.storyProgress;
    AtelSetEventJump2(-1, 0, 0);
    return r->resume.eventId;
}

void debug_story(int progress)
{
    TkGetSaveEventAddress()->eventVars.fields.storyProgress = progress;
}

/* For a test that plays the game from outside (word `play`, through the emulator's debugger): it reads debug_look and writes debug_do, the number
 * of the command last. 1 = the player stands at x, y, z (floats); 2 = the event of an actor or a place, as if the player had caused it: actor,
 * event (0 talk, 1 scout, 2 push, 3 touch, 4 cross, 5 enter, 6 leave); 3 = one hit is enough for every enemy, and the party has 9999 HP;
 * 5 = the sound is back after a skip that the test has ended */
volatile int debug_do[8];
int debug_look[24];

extern uptr g_OpScratchStack[32];
extern s8 g_OpScratchStackIdx;

/* the stack of blocks in the scratchpad is empty between two steps; what an effect does not give back is missing until the game stops */
static void scratchpad(void)
{
    static int last;

    if (g_OpScratchStackIdx != last) {
        last = g_OpScratchStackIdx;
        if (last > 0) {
            host_log("debug: %d blocks of the scratchpad are not free, the last one has %x bytes\n", (int)last,
                     (int)(g_OpScratchStack[last] - g_OpScratchStack[last - 1]));
        }
    }
}

void debug_jump_enable(void)
{
    g_AtelCurCtrlWork->flags.init.eventJump = 1;
}

void debug_play(void)
{
    EvGameState *g = AtelGetCtrlWork(0);
    volatile float *at = (volatile float *)&debug_do[1];
    int i, place[4], *to = debug_look;

    switch (debug_do[0]) {
    case 1:
        AtelSetPos3d(g->getActor(g->controlledActorId), 1, at[0], at[1], at[2]);
        break;
    case 2:
        i = AtelEventSystemRequestDirectMain(g->controlledActorId, debug_do[1], debug_do[2], ATEL_REQUIRE_FREE_LEVEL, -1);
        host_log("debug: event %d of %d: %d\n", debug_do[2], debug_do[1], i);
        break;
    case 3:
        for (i = 0; i < 31 && MsBattleGetNum() != 0 && MsBattleChrStart(); i++) {
            BtlChr *c = MsGetChr(i);

            if (i >= 20 && c->params.currentHp > 1) {
                c->params.currentHp = 1;
            } else if (i < 18 && c->params.currentHp > 0) {
                c->params.currentHp = c->params.maxHp = 9999;
            }
        }
        break;
    case 5:
        snd_quiet(0);
        break;
    }
    debug_do[0] = 0;
    scratchpad();
    to[1] = port_place(place, (float *)&to[12]);
    to[2] = place[0];
    to[3] = place[1];
    to[4] = place[2];
    to[5] = place[3];
    to[6] = MsBattleCheck();
    to[7] = port_free();
    to[8] = to[9] = to[10] = 0;
    for (i = 0; i < 8; i++) {
        AtelMessageWindow *w = &g_AtelMesWinWorks[0][i];

        if (w->status == 1 || w->status == 2) {
            to[8] |= 1 << i;
            to[9] |= (w->flags & 0x42) != 0 ? 1 << i : 0;
            to[10] = (uptr)(TkGetSavedLang() != 0 && w->alternateMessage != 0 ? w->alternateMessage : w->message);
        }
    }
    to[11] = MovieIsActive();
    to[15] = g_SgMenuPendingId;
    to[16] = g_SgDispMode;
    to[17] = g->flags.w;
    to[18] = AtelGetNowEventJumpId();
    to[0]++;
}

/* ---------------------------------------------------------------- roam: the player goes to all the ground of a room */

#define MOST_GROUND 3000

float sqrtf(float x);
void *calloc(unsigned int n, unsigned int size);
int gfx_look_filled(void); /* gfx_ge.c: of the last picture, how many of its 896 depths something has been drawn on; -1 = no picture */
int TkCdSize(int group, int file);
int Sg_IdFindTriangle(float *pos);
int Sg_GetPlayerPos(float *at);
extern GuideTri *g_SgIdTriangles;
extern GuideVtx *g_SgIdVertices;
extern s32 g_SgIdTriangleCount;

static struct Roam {
    int state, room, last, frames, most, story; /* most: places in each room, spread evenly */
    int count, next, at, wait, late, left, least, empty;
    u16 order[MOST_GROUND];
    /* frames = 0: the player walks there, <most> units in a frame, and does not visit what is near his way */
    u16 way[MOST_GROUND], from[MOST_GROUND];
    u8 seen[MOST_GROUND], done[MOST_GROUND];
    int steps, half;
    float to[3];
} *s_roam; /* 0 = no test: static memory is short, see tools/prx_rules.py */

void debug_roam_set(int first, int last, int frames, int most, int story)
{
    s_roam = calloc(1, sizeof *s_roam);
    if (s_roam == 0) {
        return;
    }
    s_roam->room = first - 1;
    s_roam->last = last;
    s_roam->frames = frames;
    s_roam->most = most;
    s_roam->story = story;
}

/* the triangles that can be reached from the player's, each one next to the one before as far as possible */
static int ground(void)
{
    u8 *seen = s_roam->done;
    u16 *open = s_roam->from;
    float at[4];
    int n = 0, k = 0, i, start;

    if (g_SgIdTriangles == 0 || g_SgIdTriangleCount > MOST_GROUND || Sg_GetPlayerPos(at)) {
        return 0;
    }
    for (i = 0; i < 3; i++) {
        at[i] *= g_SgIdScale;
    }
    at[1] -= 20 * g_SgIdScale; /* y grows downwards */
    start = Sg_IdFindTriangle(at);
    if (start < 0) {
        start = 0;
    }
    memset(seen, 0, MOST_GROUND);
    open[k++] = start;
    seen[start] = 1;
    while (k > 0) {
        int t = open[--k];

        s_roam->order[n++] = t;
        for (i = 0; i < 3; i++) {
            int to = g_SgIdTriangles[t].neighbor[i];

            if (to >= 0 && to < g_SgIdTriangleCount && !seen[to]) {
                seen[to] = 1;
                open[k++] = to;
            }
        }
    }
    return n;
}

/* one of four places in a triangle: its middle, and near each corner */
static void place_in(int t, int part, float *at)
{
    int i;

    at[0] = at[1] = at[2] = 0;
    for (i = 0; i < 3; i++) {
        const GuideVtx *v = &g_SgIdVertices[g_SgIdTriangles[t].v[i]];
        const float share = (part == 0 ? 1 / 3.0f : part == i + 1 ? 0.8f : 0.1f) / g_SgIdScale;

        at[0] += v->x * share;
        at[1] += v->y * share;
        at[2] += v->z * share;
    }
}

/* the middle between two triangles that touch each other */
static void between(int a, int b, float *at)
{
    const GuideTri *t = &g_SgIdTriangles[a];
    int i, k;

    for (i = 0; i < 2 && t->neighbor[i] != b; i++) {}
    for (k = 0; k < 3; k++) {
        at[k] = ((const s16 *)&g_SgIdVertices[t->v[i]])[k] / (2 * g_SgIdScale) + ((const s16 *)&g_SgIdVertices[t->v[(i + 1) % 3]])[k] / (2 * g_SgIdScale);
    }
}

static void near_is_seen(const float *at)
{
    float c[3];
    int i;

    for (i = 0; i < g_SgIdTriangleCount; i++) {
        if (!s_roam->seen[i]) {
            place_in(i, 0, c);
            s_roam->seen[i] = (c[0] - at[0]) * (c[0] - at[0]) + (c[2] - at[2]) * (c[2] - at[2]) < 15 * 15;
        }
    }
}

/* s_roam->way: from the triangle s_roam->at to the nearest one that is not seen, the last step first; 0 = there is none */
static int find_way(void)
{
    u8 *done = s_roam->done;
    int head = 0, tail = 0, i;
    u16 *open = s_roam->order;

    memset(done, 0, MOST_GROUND);
    open[tail++] = s_roam->at;
    done[s_roam->at] = 1;
    while (head < tail) {
        int t = open[head++];

        if (!s_roam->seen[t]) {
            for (s_roam->steps = 0; t != s_roam->at; t = s_roam->from[t]) {
                s_roam->way[s_roam->steps++] = t;
            }
            s_roam->seen[s_roam->steps ? s_roam->way[0] : s_roam->at] = 1;
            return s_roam->steps;
        }
        for (i = 0; i < 3; i++) {
            int to = g_SgIdTriangles[t].neighbor[i];

            if (to >= 0 && to < g_SgIdTriangleCount && !done[to]) {
                done[to] = 1;
                s_roam->from[to] = t;
                open[tail++] = to;
            }
        }
    }
    return 0;
}

/* one frame of the walk; 0 = everything is seen */
static int walk(float *at)
{
    float left = s_roam->most, d[3], size;
    int i;

    Sg_GetPlayerPos(at);
    s_roam->next++;
    while (left > 0) {
        for (i = 0; i < 3; i++) {
            d[i] = s_roam->to[i] - at[i];
        }
        size = sqrtf(d[0] * d[0] + d[2] * d[2]);
        if (s_roam->half >= 0 && size > left) {
            for (i = 0; i < 3; i++) {
                at[i] += d[i] * left / size;
            }
            break;
        }
        if (s_roam->half >= 0) {
            memcpy(at, s_roam->to, sizeof d);
            left -= size;
        }
        if (s_roam->half == 1) { /* on the edge: on to the middle of the next one */
            s_roam->at = s_roam->way[--s_roam->steps];
            place_in(s_roam->at, 0, s_roam->to);
            s_roam->half = 0;
            continue;
        }
        near_is_seen(at);
        if (s_roam->steps == 0 && find_way() == 0) {
            return 0;
        }
        between(s_roam->at, s_roam->way[s_roam->steps - 1], s_roam->to);
        s_roam->half = 1;
    }
    return 1;
}

static void to_room(void)
{
    s_roam->half = -1;
    s_roam->steps = 0;
    if (s_roam->story) {
        debug_story(s_roam->story);
    }
    debug_jump_enable();
    AtelSetEventJump2(s_roam->room, 0, 0);
    s_roam->wait = 60;
    s_roam->late = 0;
}

static void next_room(void)
{
    if (s_roam->count > 0) {
        host_log("roam: room %d: %d of %d places, the emptiest picture %d of 896, %d empty\n", s_roam->room, s_roam->next, s_roam->count, s_roam->least, s_roam->empty);
    }
    do {
        s_roam->room++;
    } while (s_roam->room <= s_roam->last && (TkCdSize(12, s_roam->room * 18) <= 2048 || s_roam->room == 23));
    if (s_roam->room > s_roam->last) {
        host_log("roam: end\n");
        s_roam->state = 2;
        return;
    }
    host_log("roam: room %d\n", s_roam->room);
    s_roam->count = s_roam->next = s_roam->empty = s_roam->left = 0;
    s_roam->least = 896;
    to_room();
}

/* Each frame. A room whose scene does not end by itself (the word `auto` helps) is left out; an exit leads back to the entrance. */
void debug_roam(void)
{
    EvGameState *g = AtelGetCtrlWork(0);
    float at[3];
    int n;

    if (s_roam == 0) {
        return;
    }
    if (s_roam->state != 1) { /* 0 = not begun, 2 = done */
        if (s_roam->state == 0) {
            s_roam->state = 1;
            next_room();
        }
        return;
    }
    if (s_roam->wait > 0) {
        s_roam->wait--;
        return;
    }
    if (AtelGetNowEventJumpId() != s_roam->room) {
        if (++s_roam->left > 40 || s_roam->count == 0) {
            host_log("roam: room %d leads to %d\n", s_roam->room, AtelGetNowEventJumpId());
            next_room();
        } else {
            to_room();
        }
        return;
    }
    if (!port_free()) {
        if (++s_roam->late > 900) {
            host_log("roam: room %d: the player is not free, %d of %d places, flags %x\n", s_roam->room, s_roam->next, s_roam->count, (unsigned)g->flags.w);
            next_room();
        }
        return;
    }
    s_roam->late = 0;
    if (s_roam->count == 0) {
        s_roam->count = 4 * ground();
        memset(s_roam->seen, 0, sizeof s_roam->seen);
        if (s_roam->count == 0) {
            host_log("roam: room %d has no ground\n", s_roam->room);
            next_room();
            return;
        }
    } else {
        n = gfx_look_filled();
        if (n >= 0 && n < s_roam->least) {
            s_roam->least = n;
        }
        if (n >= 0 && n < 90 && s_roam->empty < 40) {
            Sg_GetPlayerPos(at);
            host_log("roam: room %d triangle %d: %d of 896 at %d %d %d\n", s_roam->room, s_roam->at, n,
                     (int)at[0], (int)at[1], (int)at[2]);
            if (s_roam->empty++ < 3) {
                host_log("tour: picture %d_%d\n", s_roam->room, s_roam->empty);
            }
        }
    }
    if (s_roam->frames == 0) {
        if (s_roam->half < 0) { /* the way begins here */
            s_roam->at = ground() ? s_roam->order[0] : 0;
        }
        if (!walk(at) || s_roam->next > 6000) {
            next_room();
            return;
        }
        AtelSetPos3d(g->getActor(g->controlledActorId), 1, at[0], at[1], at[2]);
        return;
    }
    if (s_roam->next >= s_roam->count) {
        next_room();
        return;
    }
    s_roam->at = s_roam->order[s_roam->next / 4];
    place_in(s_roam->at, s_roam->next % 4, at);
    s_roam->next += s_roam->count > s_roam->most ? (s_roam->count + s_roam->most - 1) / s_roam->most : 1;
    AtelSetPos3d(g->getActor(g->controlledActorId), 1, at[0], at[1], at[2]);
    s_roam->wait = s_roam->frames;
}
