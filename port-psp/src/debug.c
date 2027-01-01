/* Small debugging aids, all off without these lines in config/settings.ini or config/debug.cfg:
 *   start                the game starts at once, without the launcher; jump and tour do that, too
 *   jump <room> <entry>  goes there from the logos instead of waiting for the title
 *   story <n>            sets the game's story progress before the jump: the room's script then plays the events of that time
 *   party <a> <b> <c>  these three fight (0 Tidus, 1 Yuna, 2 Auron, 3 Kimahri, 4 Wakka, 5 Lulu, 6 Rikku, 7 Seymour, 8 and up the aeons), all have joined
 *   then <room> <entry> <story>  a second jump, 90 frames after the room has changed: for a room with the save that was loaded in the first one
 *   battle <field> <scene> <n>  starts a battle n frames after the jump, e.g. "battle bsil05 1 150"
 *   full                 everybody in the party, all commands and items
 *   tour <a> <b> <n> <s> goes through the rooms a, a + s..b, n frames each (tools/psp_tour.py); btour the same with battles, 0..817 as in disc group 0xE
 *   autosave <s>         an autosave every s seconds instead of every 5 minutes (save_mode=psp)
 *   stour <a> <b> <n> <s>  loads the saves of the rows a..b, which are counted from 0 (save_mode=raw or psp, all_regions=on), n frames each
 *   roam <a> <b> <n> <m> <story>  puts the player on up to m places of the ground of the rooms a..b, n frames each, and logs pictures with nothing in them
 *   auto <n>             presses X every n-th frame
 *   fast                 does not wait for the picture rate (for an emulator with a faster CPU)
 *   watch                writes to the log what the battle does
 *   movie <number> <n> <flags>  plays one of the disc's movies n frames after the jump; from 104 on: loads the movie for the screens in the room.
 *                        Flags as in the rooms' scripts: 10000 = the figures stand in front of it (32, 46, 70, 72)
 *   originals            plays the disc's movies and never the HD Remaster's
 *   smallmovies          plays the HD Remaster's movies as on a PSP-1000
 *   menu <mode> <n>      opens a menu n frames after the jump: 80000 + a character = its name, 80020 = a word, 100000 load, 200000 save;
 *                        up to 4 of these lines
 *   trace <n>            (built with TRACE=1) writes the packets of the n-th frame after the jump to gfx.txt
 *   profile              records the last 1024 frames; the menu writes them to logs/profile_<n>.csv (tools/psp_debug.py report)
 *   drawlimit <n>        at most n pictures a second are ready, for tests of the time without them (pace.h); each minute a line in the log
 *   profile_ge           the same, and the GE gets each frame in one piece: "ge_wait" is the time that it needs
 *   debugging=<way>      stick, wlan or usb: a recording, and the connection to a PC, see record.c and debug_link.c. More lines for it:
 *   wlan_profile=<n>     the connection in the PSP's network settings, 1 = the first (without this line)
 *   wlan_code=<text>     letters and digits; without this line the PSP makes one up and writes it to settings.txt
 *   wlan_address=<a.b.c.d>  listens on this address instead of the connection's (127.0.0.1 in an emulator)
 *   usb_kind=1           another form of the USB port, if the PC does not take the usual one (usblink/usblink.h)
 *   effects <first> <last> <caster> <target>  casts the battle effects of these files (numbers in disc group 0x11) one after the other;
 *                        numbers from 8192 (0x2000) on are commands: items 2xxx, the party's 3xxx, the enemies' 4xxx and 6xxx
 *   commands             logs the effects of all commands
 *   crash <n> <kind>     n frames after the jump, to test the reports of crash.c: 0 = reads at address 0 (goes on), a second later jumps to a bad
 *                        address; 1 = host_fatal; 2 = an endless loop (logs/hang.log after 20 seconds);
 *                        3 = as 0 in an emulator, which has no faults
 *   casts                uses the commands of config/casts.txt in battles, see debug_casts()
 *   standby <every> <for>  each <every> ms (a bit more or less) the program is told of a standby and <for> ms later of its end, in an emulator,
 *                        which has none; the system's 4 MB have other contents then. every = 0: whenever a movie takes them, that is while it is opened
 *   nodamage <n>         1 = the enemies lose no HP, 2 = the party, 3 = nobody; 4 more = the enemies have 1 HP
 *   limits <0 or 1>      1 = the overdrive gauges of the party and the aeons are always full in a battle
 *   play                 each frame the game's state in debug_look, and the commands of debug_do (game/src/game/port_debug.c)
 *   memory <KB>          takes this much memory away at the start: 4096 leaves as much as a PSP gives (the emulator has 4 MB more)
 *   heapsize <KB>        the game's own heap gets so much instead of 17 MB
 *   sound <KB>           the small form of the sound module, as on a PSP-1000, with this much memory for the samples; 0 = the full form
 *   small_gfx <n>        the renderer as on a PSP-1000, also on others: 1 the compact GS memory + 2 the smaller sizes (plan.c) + 4 a GE with 2 MB; 0 = nothing of it
 *   forget <n> [<from>]  every n pictures, from picture <from> on, all that the renderer can make again is lost (gfx_forget): the pictures must stay the same
 *   stop <n>             the game stands still n frames after the jump's first picture with a scene: two runs then show the same one, if nothing in it is by chance
 *   heap                 for each room or battle of a tour, otherwise every 200 frames: what the game's own heap needs
 *   figures <0 or 1>     1 = the figures get only the memory that they use, as on a PSP-1000 (game/src/game/chr/port_memory.c), 0 = not even there
 *   heap                 for each room or battle of a tour: what the game's own heap needs
 *   mapform <0 to 2>     the map's packets get a short form while a room loads: 0 = never, 1 = small vertices, 2 = with an index, too, and a
 *                        battle's map is read as on a PSP-1000 (gfx_map_short.h)
 *   usage <s>            every s seconds: free memory, the textures' memory, the stacks
 *   sample               calls debug_sample() about 1000 times a second, where tools/ppsspp.py stops for its profile
 *   overdrive <command> <n>  opens the input window of an overdrive n frames after the jump (in a battle): 3060..3063 Tidus,
 *                        3064..3067 Auron, 3078..308A Lulu */
#include "host.h"
#include "crash.h"
#include "movie.h"
#include "gfx.h"
#include "ee_mem.h"
#include "pace.h"
#include "plan.h"
#include "profile.h"
#include "launcher.h"
#include "paths.h"
#include "snd.h"
#include "config.h"
#include "../game/include/ffx/port_keys.h"
#include <pspkernel.h>
#include <psppower.h>
#include <pspsuspend.h>
#include <psputils.h>
#include <stdio.h>
#include <string.h>

void AtelSetEventJump2(int map, int entry, int mode);
typedef struct { int16_t id, encounters, base; char name[8]; } BattleField; /* BattleFieldEntry; encounters: place of its table */
const BattleField *MsBtlListField(int i);
int MsBattleLabelExe(int label, int byScript, int kind);
int TkCdSize(int group, int file);
int Sg_MenuSetReserve(int mode);
int TkGetNowEventJumpId(void);
int TkGetNowEventJumpIndex(void);
void MsDebugFullMember(void);
void MsSetSavePartyMember(int a, int b, int c);
void MsDebugFullCommand(void);
void MsDebugFullItem(void);
void MsGetChrPos(int id, float *out);
void MsGetChrBtlPos(int id, float *out);

static int s_profiler, s_auto, s_watch, s_map = -1, s_entry, s_tries, s_trace = -1, s_jumped, s_scene, s_battleFrame = -1, s_full;
int debug_effects(int first, int last, int caster, int target);
int debug_commands(void);
int debug_casts(void);
void debug_no_damage(int who);
void debug_limits(void);

static int s_party[3] = { -1 };
static int s_effects[4] = { -1 }, s_commands, s_casts, s_noDamage, s_limits, s_then[4] = { -1 };
int port_place(int *n, float *at);
void TOBtlInitTidusLimitWindow(void);
void TOBtlOpenTidusLimitWindow(int kind);
void TOBtlInitAuronLimitWindow(void);
void TOBtlOpenAuronLimitWindow(int kind);
void TOBtlInitLuluLimitWindow(void);
void TOBtlOpenLuluLimitWindow(int command);

extern int port_heap_watch; /* game/src/game/port_heap.c */
extern int port_small_figures; /* game/src/game/chr/port_memory.c */
void port_heap_report(const char *what);

static int s_crash = -1, s_crashKind;
static int s_overdrive, s_overdriveFrame = -1, s_menu[4], s_menuFrame[4], s_menus;
static char s_field[8];
static int s_tour = -1, s_last, s_stay, s_step = 1, s_left, s_battles, s_loads;
static uint16_t s_pad;
static int s_padFrames;
static volatile int s_hold, s_held, s_run;
volatile uint32_t debug_frames;
int debug_trace; /* 1 = this frame */
int debug_start;

void MovieStartById(int id, int flags);
void MovieReleaseStartHold(void);
int MovieCheckEndAndRelease(void);
void AtelSetOnMemoryMovieFileWait(int id, int flags);
void debug_story(int progress); /* game/src/game/port_debug.c */
void debug_play(void);
void debug_roam_set(int first, int last, int frames, int most, int story);
void debug_roam(void);
void debug_jump_enable(void);
extern volatile int debug_do[8]; /* 4 = a jump: room, entry, story */
static int s_story, s_play, s_roam[5];
static int s_movie, s_movieFrame = -1, s_movieFlags;

static void movie(void) /* what a room's script does */
{
    if (s_movie >= 0x68) {
        if (!s_jumped && (int)debug_frames == 29) {
            AtelSetOnMemoryMovieFileWait(s_movie, 0x880); /* the flags of all scripts */
        }
    } else if (s_jumped && s_movieFrame >= 0 && (int)debug_frames - s_jumped == s_movieFrame) {
        host_log("debug: movie %d\n", s_movie);
        MovieStartById(s_movie, s_movieFlags);
        MovieReleaseStartHold();
    } else if (s_jumped && s_movieFrame >= 0 && (int)debug_frames - s_jumped > s_movieFrame && MovieCheckEndAndRelease()) {
        host_log("debug: the movie has ended\n");
        s_movieFrame = -1;
    }
}

__attribute__((noinline)) void debug_sample(void) { __asm__ volatile(""); } /* the debugger's stop */

static void sampler(void *unused)
{
    uint32_t r = 1;

    (void)unused;
    for (;;) {
        r = r * 1103515245 + 12345;
        host_delay(700 + (r >> 16) % 600);
        debug_sample();
    }
}

static int s_standby, s_standbyFor, s_forget, s_forgetFrom, s_stop = -1, s_begun;

static void standby(void *unused) /* what the PSP does, seen from the program */
{
    uint32_t r = 1;
    int n;

    (void)unused;
    for (n = 1;; n++) {
        void *memory = 0;
        int size = 0, e;

        r = r * 1103515245 + 12345;
        host_delay(s_standby * 500 + (r >> 16) % 1000 * s_standby);
        while (!s_standby && sceKernelVolatileMemTryLock(0, &memory, &size) >= 0) {
            sceKernelVolatileMemUnlock(0);
            host_delay(2000);
        }
        if (!s_standby)
            host_delay((r >> 16) % 250 * 1000);
        launcher_power(PSP_POWER_CB_POWER_SWITCH);
        host_delay(100000 + (r >> 20) * 100);
        launcher_power(PSP_POWER_CB_SUSPENDING);
        e = sceKernelVolatileMemTryLock(0, &memory, &size);
        if (e < 0) {
            host_log("debug: standby %d: the 4 MB are still in use, a PSP would stand still here (%08x)\n", n, e);
        } else {
            memset(memory, 0xA5, size);
            sceKernelDcacheWritebackInvalidateRange(memory, size);
            sceKernelVolatileMemUnlock(0);
        }
        host_delay(s_standbyFor * 1000);
        launcher_power(PSP_POWER_CB_RESUME_COMPLETE);
        if (!s_standby)
            host_delay(3000000);
    }
}

static void read_settings(const char *path)
{
    char line[80], way[8];
    FILE *f;
    int n;

    f = fopen(path, "r");
    if (!f)
        return;
    while (fgets(line, sizeof line, f)) {
        sscanf(line, "movie %d %d %x", &s_movie, &s_movieFrame, (unsigned *)&s_movieFlags);
        if (s_menus < 4) {
            s_menus += sscanf(line, "menu %x %d", (unsigned *)&s_menu[s_menus], &s_menuFrame[s_menus]) == 2;
        }
        if (sscanf(line, "jump %d %d", &s_map, &s_entry) > 0)
            s_tries = 250;
        sscanf(line, "trace %d", &s_trace);
        sscanf(line, "story %d", &s_story);
        sscanf(line, "battle %7s %d %d", s_field, &s_scene, &s_battleFrame);
        if (sscanf(line, "tour %d %d %d %d", &s_tour, &s_last, &s_stay, &s_step) >= 3) {
            s_map = -1;
            s_tries = 0;
        }
        s_loads |= sscanf(line, "stour %d %d %d %d", &s_tour, &s_last, &s_stay, &s_step) >= 3;
        s_battles |= sscanf(line, "btour %d %d %d %d", &s_tour, &s_last, &s_stay, &s_step) >= 3;
        sscanf(line, "auto %d", &s_auto);
        sscanf(line, "autosave %d", &port_autosave_seconds);
        sscanf(line, "overdrive %x %d", (unsigned *)&s_overdrive, &s_overdriveFrame);
        sscanf(line, "crash %d %d", &s_crash, &s_crashKind);
        s_full |= !strncmp(line, "full", 4);
        sscanf(line, "party %d %d %d", &s_party[0], &s_party[1], &s_party[2]);
        movie_file_original |= !strncmp(line, "originals", 9);
        movie_file_small |= !strncmp(line, "smallmovies", 11);
        s_watch |= !strncmp(line, "watch", 5);
        s_play |= !strncmp(line, "play", 4);
        if (!strncmp(line, "fast", 4)) {
            host_vsync_fast();
        }
        sscanf(line, "sound %d", &snd_samples);
        s_profiler |= !strncmp(line, "profile", 7);
        sscanf(line, "drawlimit %d", &pace_limit);
        sscanf(line, "lod %d %d %d %d %d %d", &gfx_lod[LOD_MESH], &gfx_lod[LOD_VEGETATION], &gfx_lod[LOD_FIGURES], &gfx_sight[0], &gfx_sight[1], &gfx_lod_grid);
        if (sscanf(line, "memory %d", &n) == 1) {
            host_memory_take(n);
        }
        sscanf(line, "small_gfx %d", &plan_small);
        sscanf(line, "forget %d %d", &s_forget, &s_forgetFrom);
        sscanf(line, "stop %d", &s_stop);
        if (sscanf(line, "usage %d", &n) == 1) {
            host_usage(n);
        }
        sscanf(line, "mapform %d", &gfx_map_short);
        port_heap_watch |= !strncmp(line, "heap", 4);
        sscanf(line, "heapsize %d", &ee_heapKb);
        sscanf(line, "figures %d", &port_small_figures);
        prof_hold_ge |= !strncmp(line, "profile_ge", 10);
        if (sscanf(line, "debugging=%7[a-z]", way) == 1)
            debug_way = !strcmp(way, "stick") ? DEBUG_STICK : !strcmp(way, "wlan") ? DEBUG_WLAN : !strcmp(way, "usb") ? DEBUG_USB : DEBUG_OFF;
        sscanf(line, "usb_kind=%d", &debug_usb_kind);
        if (sscanf(line, "wlan_profile=%d", &debug_net_profile) == 1)
            debug_net_profile--;
        sscanf(line, "wlan_code=%15[0-9A-Za-z]", debug_code);
        sscanf(line, "wlan_address=%15[0-9.]", debug_net_address);
        sscanf(line, "effects %d %d %d %d", &s_effects[0], &s_effects[1], &s_effects[2], &s_effects[3]);
        s_commands |= !strncmp(line, "commands", 8);
        s_casts |= !strncmp(line, "casts", 5);
        sscanf(line, "nodamage %d", &s_noDamage);
        sscanf(line, "limits %d", &s_limits);
#ifdef EDGE_CHECK
        {
            extern int edge_point[3];

            sscanf(line, "point %d %d %d", &edge_point[0], &edge_point[1], &edge_point[2]);
        }
#endif
        if (sscanf(line, "standby %d %d", &s_standby, &s_standbyFor) == 2) {
            host_thread_start(host_thread_create(standby, 1, 0x2000, "standby"), 0);
        }
        sscanf(line, "then %d %d %d", &s_then[0], &s_then[1], &s_then[2]);
        if (sscanf(line, "roam %d %d %d %d %d", &s_roam[0], &s_roam[1], &s_roam[2], &s_roam[3], &s_roam[4]) >= 4) {
            debug_roam_set(s_roam[0], s_roam[1], s_roam[2], s_roam[3], s_roam[4]);
            debug_start = 1;
        }
        debug_start |= !strncmp(line, "start", 5) || s_map >= 0 || s_tour >= 0;
        if (!strncmp(line, "sample", 6)) {
            host_thread_start(host_thread_create(sampler, 1, 0x1000, "sample"), 0);
        }
    }
    fclose(f);
}

void debug_init(void)
{
    char path[300];
    int fd;

    port_small_figures = host_small();
    gfx_map_short = host_small();
    config_path(path, sizeof path);
    read_settings(path);
    snprintf(path, sizeof path, "%s%s" NAME_COMMANDS_OLD, host_dir(), path_dir(DIR_CONFIG));
    if ((fd = host_open(path, 0)) > 0) {
        host_close(fd);
        host_log("debug: commands in %s" NAME_COMMANDS_OLD " are not used any more, only those in " NAME_COMMANDS "\n", path_dir(DIR_CONFIG));
    }
    snprintf(path, sizeof path, "%s%s" NAME_COMMANDS, host_dir(), path_dir(DIR_CONFIG));
    read_settings(path);
    if (s_tries || s_trace >= 0)
        host_log("debug: jump %d %d, trace %d\n", s_map, s_entry, s_trace);
    prof_on = debug_start;
    if (s_profiler)
        prof_record(1);
}

void debug_jump(int map, int entry)
{
    s_map = map;
    s_entry = entry;
    s_tries = 250; /* frames: a room can only be left while its events run */
}

void debug_pad(int buttons, int frames)
{
    s_padFrames = 0;
    s_pad = buttons;
    s_padFrames = frames;
}

int port_free(void);
int debug_buttons(void) /* roam does not talk to people */
{
    return (s_padFrames > 0 ? s_pad : 0) | (s_auto && debug_frames % s_auto < 2 && !(s_roam[3] && port_free()) ? 0x0040 : 0);
}

int debug_hold(int on)
{
    int i;

    s_hold = on;
    for (i = 0; on && !s_held && i < 300; i++)
        host_delay(10000);
    if (on && !s_held)
        s_hold = 0; /* the PC is told that it did not work: then it must not come later */
    return s_held;
}

int debug_held(void) { return s_held; }

int debug_step(int frames)
{
    int i;

    s_run = frames > 0 ? frames : 1;
    s_hold = 0;
    for (i = 0; (s_run || !s_held) && i < 300 + frames * 10; i++)
        host_delay(10000);
    if (!s_held)
        s_run = 0;
    return s_held;
}

static void start_battle(void)
{
    int i;

    for (i = 0; i == 0 || MsBtlListField(i) != MsBtlListField(0); i++) {
        if (!strncmp(MsBtlListField(i)->name, s_field, sizeof s_field)) {
            host_log("debug: battle %s %d\n", s_field, s_scene);
            MsBattleLabelExe(MsBtlListField(i)->id << 16 | s_scene, 0, 0);
            return;
        }
    }
    host_log("debug: no battle field %s\n", s_field);
}

/* The state of the battle, a line for each change; the offsets are those of GameState and BtlChr on the PS2 */
static void watch(void)
{
    static uint8_t old[31][8];
    static uint32_t oldAll[4];
    extern const uint8_t state[] __asm__("btl"), figures[] __asm__("g_MsBtlChrMemBase"); /* the game's */
    const uint8_t *btl = state, *chr = figures;
    uint32_t all[4];
    int i;

    memcpy(&chr, chr, sizeof chr);
    if (!chr) {
        return;
    }
    memcpy(&all[0], btl + 0x10, 4);
    all[1] = btl[0x3A0] | btl[0x3A0 + 2] << 8 | btl[0x3A0 + 3] << 16 | (uint32_t)btl[0x3A0 + 4] << 24;
    all[2] = btl[0x3A0 + 0x1170] | btl[0x3A0 + 0x1171] << 8;
    memcpy(&all[3], btl + 0x210F, 4);
    if (memcmp(all, oldAll, sizeof all)) {
        memcpy(oldAll, all, sizeof all);
        host_log("[%d] battle: phase %x, first command %08x, queue %x, actors %08x\n", (int)debug_frames, (unsigned)all[0], (unsigned)all[1], (unsigned)all[2],
                 (unsigned)all[3]);
    }
    for (i = 0; i < 31; i++) {
        float at[4], to[4];

        if ((int)debug_frames % 40 == 0 && chr[i * 0xC50 + 0xA96]) {
            MsGetChrPos(i, at);
            MsGetChrBtlPos(i, to);
            host_log("[%d] actor %02x: at %.1f %.1f %.1f, wants %.1f %.1f %.1f, motion %x, adjust %d\n", (int)debug_frames, i, (double)at[0], (double)at[1], (double)at[2],
                     (double)to[0], (double)to[1], (double)to[2], chr[i * 0xC50 + 0xB0], chr[i * 0xC50 + 0x1C8]);
        }
    }
    for (i = 0; i < 31; i++) {
        const uint8_t *c = chr + i * 0xC50;
        uint8_t now[8] = { c[0xAB0], c[0xABB], c[0xF3], c[0x1CE], c[0xAB2], c[0xA96], c[0xAA6], c[0xAD3] };

        if (memcmp(now, old[i], 8)) {
            memcpy(old[i], now, 8);
            host_log("[%d] actor %02x: action %d, effect %d, hit end %d, sleep %d, AB2 %d, on %d, cues %d, hits %d\n", (int)debug_frames, i, now[0], now[1], now[2],
                     now[3], now[4], now[5], now[6], now[7]);
        }
    }
}

static void prepare(void)
{
    if (s_full) {
        MsDebugFullMember();
        MsDebugFullCommand();
        MsDebugFullItem();
        s_full = 0;
    }
    if (s_party[0] >= 0) {
        MsDebugFullMember();
        MsSetSavePartyMember(s_party[0], s_party[1], s_party[2]);
    }
}

int debug_battle(int n, char *name); /* starts the n-th battle of the disc, writes its field and scene to name (16 bytes); 0 = there is none */
int debug_battle_end(void);
int debug_battle_loads(void); /* 0 = there is none */
int debug_load(int row, int *story); /* the save's room; -1 = there is none, -2 = it is damaged */

static void tour(void)
{
    static ProfSum work;
    static char name[16];
    char parts[200];
    int i;

    if (s_battles && s_left == s_stay && debug_battle_loads()) {
        return;
    }
    if (s_left > 0) {
        s_left--;
        if (s_left == 2 && port_heap_watch) {
            port_heap_report(name);
        }
        if (s_left == 100) {
            prof_work(&work, parts, sizeof parts);
        } else if (s_left == 40) {
            i = prof_work(&work, parts, sizeof parts);
            host_log("tour: %d us%s\n", i, parts);
            host_log("tour: picture %d\n", s_tour - s_step);
        }
        if (s_left == 1 && !s_battles) {
            host_log("tour: now in room %d\n", TkGetNowEventJumpId());
        }
        return;
    }
    if (s_battles) {
        static int waited;

        if (debug_battle_end() || ++waited < 45) { /* back in the room */
            return;
        }
        waited = 0;
        if (s_tour > s_last || !debug_battle(s_tour, name)) {
            host_log("tour: end\n");
            s_left = 1 << 30;
            return;
        }
        host_log("tour: room %d %s\n", s_tour, name);
        s_tour += s_step;
    } else if (s_loads) {
        int story = 0;

        while (s_tour <= s_last && (i = debug_load(s_tour, &story)) < 0) {
            host_log("tour: no save in row %d: %d\n", s_tour, i);
            s_tour += s_step;
        }
        if (s_tour > s_last) {
            host_log("tour: end\n");
            s_left = 1 << 30;
            return;
        }
        host_log("tour: room %d a save in room %d, story %d\n", s_tour, i, story);
        s_tour += s_step;
    } else {
        while (s_tour <= s_last && (TkCdSize(12, s_tour * 18) <= 2048 || s_tour == 23)) { /* 23 is the title: a menu that no jump leaves */
            s_tour++;
        }
        if (s_tour > s_last) {
            host_log("tour: end\n");
            s_left = 1 << 30;
            return;
        }
        snprintf(name, sizeof name, "%d", s_tour);
        host_log("tour: room %d (%d bytes)\n", s_tour, TkCdSize(12, s_tour * 18));
        AtelSetEventJump2(s_tour, 0, 0);
        s_tour += s_step;
    }
    s_left = s_stay;
}

static void open_overdrive(void)
{
    host_log("debug: overdrive %x\n", s_overdrive);
    if (s_overdrive < 0x3064) {
        TOBtlInitTidusLimitWindow();
        TOBtlOpenTidusLimitWindow(0x20 + 0x10 * (s_overdrive - 0x3060));
    } else if (s_overdrive < 0x3068) {
        TOBtlInitAuronLimitWindow();
        TOBtlOpenAuronLimitWindow(0x22 + 0x10 * (s_overdrive - 0x3064));
    } else {
        TOBtlInitLuluLimitWindow();
        TOBtlOpenLuluLimitWindow(s_overdrive);
    }
}

/* once per frame, in the game's main thread */
static void crash_test(int frame)
{
    static volatile int *volatile nothing;

    if (!frame && s_crashKind == 0) {
        host_log("crash test: address 0 gives %d\n", *nothing);
    } else if (!frame && s_crashKind == 1) {
        host_fatal("a test of the report");
    } else if (!frame && s_crashKind == 3) {
        crash_pretend();
    } else if (!frame) {
        for (;;) {}
    } else if (frame == 30 && s_crashKind == 0) {
        host_log("crash test: %d\n", *(volatile int *)0x50000000);
    }
}

void debug_frame(void)
{
    debug_frames++;
    if (s_padFrames > 0)
        s_padFrames--;
    movie();
    if (s_forget && (int)debug_frames >= s_forgetFrom && debug_frames % s_forget == 0) {
        static int told;

        if (!told++) {
            host_log("debug: forgets from picture %u on\n", (unsigned)debug_frames);
        }
        gfx_forget();
        plan_spoil();
    }
    if (s_play) {
        if (debug_do[0] == 4) {
            debug_story(s_story = debug_do[3]);
            debug_jump(debug_do[1], debug_do[2]);
        }
        debug_play();
    }
    if (s_tries && debug_frames >= 30) {
        prepare();
        if (s_story) {
            debug_story(s_story);
        }
        if (s_tries < 100)
            debug_jump_enable(); /* the room's script forbids it (SetEventJumpEnable) */
        AtelSetEventJump2(s_map, s_entry, 0);
        s_jumped = debug_frames;
        if (TkGetNowEventJumpId() == s_map && TkGetNowEventJumpIndex() == s_entry)
            s_tries = 0;
        else if (--s_tries == 0)
            host_log("debug: no jump to room %d possible now\n", s_map);
    }
    if (s_jumped && s_then[0] >= 0) {
        int n[4];
        float at[4];

        port_place(n, at);
        if (n[0] != s_map && ++s_then[3] > 90) {
            if (s_then[2]) {
                debug_story(s_then[2]);
            }
            AtelSetEventJump2(s_then[0], s_then[1], 0);
            host_log("debug: on to room %d %d\n", s_then[0], s_then[1]);
            s_then[0] = -1;
        }
    }
    if (s_jumped && (int)debug_frames - s_jumped == s_battleFrame) {
        start_battle();
    }
    if (s_tour >= 0 && debug_frames >= (s_battles ? 90 : 30)) {
        prepare();
        tour();
    } else if (port_heap_watch && debug_frames % 200 == 0) {
        port_heap_report("now");
    }
    if (s_roam[3] && debug_frames >= 30) {
        prepare();
        debug_roam();
    }
    if (s_watch) {
        watch();
    }
    if (s_commands && s_battleFrame >= 0 && s_jumped && (int)debug_frames - s_jumped > s_battleFrame + 60) {
        s_commands = debug_commands();
    }
    if (s_noDamage) {
        debug_no_damage(s_noDamage);
    }
    if (s_limits && debug_battle_loads() == 0) {
        debug_limits();
    }
    if (s_casts && s_jumped && (int)debug_frames - s_jumped > 60) {
        s_casts = debug_casts();
    }
    if (s_effects[0] >= 0 && s_battleFrame >= 0 && s_jumped && (int)debug_frames - s_jumped > s_battleFrame + 100
        && !debug_effects(s_effects[0], s_effects[1], s_effects[2], s_effects[3])) {
        s_effects[0] = -1;
    }
    if (s_jumped && s_crash >= 0)
        crash_test((int)debug_frames - s_jumped - s_crash);
    if (s_jumped && (int)debug_frames - s_jumped == s_overdriveFrame) {
        open_overdrive();
    }
    for (int i = 0; s_jumped && i < s_menus; i++) {
        if ((int)debug_frames - s_jumped == s_menuFrame[i]) {
            Sg_MenuSetReserve(s_menu[i]);
        }
    }
    debug_trace = s_trace >= 0 && (int)debug_frames - s_jumped == s_trace;
    if (s_run && !--s_run)
        s_hold = 1;
    if (s_stop > 0 && s_jumped) {
        static uint32_t before;

        s_begun |= before && !s_tries && gfx_stats.vertices - before > 1000;
        before = gfx_stats.vertices;
        s_stop -= s_begun;
    } else if (!s_stop) {
        s_stop = -1;
        host_log("debug: stopped\n");
        s_hold = 1;
    }
    while (s_hold) {
        s_held = 1;
        host_delay(5000);
    }
    s_held = 0;
}
