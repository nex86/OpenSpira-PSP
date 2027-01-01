/* See options.h */
#include "options.h"
#include "config.h"
#include "dialog.h"
#include "ge_dump.h"
#include "gfx.h"
#include "host.h"
#include "swap.h"
#include "mc.h"
#include "movie.h"
#include "pace.h"
#include "profile.h"
#include "psp_bin.h"
#include "snd.h"
#include "../game/include/ffx/port_keys.h"
#include <psppower.h>
#include <pspkernel.h>
#include "paths.h"
#include <psputility.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int option_show, option_rate, option_menu = 1, port_english;
static int s_save = 2 /* PSP saves */, s_clock = 3 /* 333 MHz */, s_record, s_changed, s_disc;

/* ---------------------------------------------------------------- the file */

void setting(const char *key, const char *value)
{
    if (strcmp(config_get(key, ""), value) && !config_set(key, value))
        s_changed = 1;
}

void options_save(void)
{
    if (s_changed && config_save())
        host_log("settings: not saved\n");
    s_changed = 0;
}

/* ---------------------------------------------------------------- the CPU's clock */

/* 0 = the system's own. 333 MHz is the highest that the firmware knows, and the highest here. */
static const int s_clocks[] = { 0, 222, 266, 333 };
#define CLOCKS (int)(sizeof s_clocks / sizeof *s_clocks)
static int s_cpuFirst, s_busFirst;

int clock_now(void) { return scePowerGetCpuClockFrequencyInt(); }

int power_clock_with_wlan(int pll, int cpu, int bus); /* mpeg_stubs.S */

static void clock_set(int cpu, int bus)
{
    int r;

    if (scePowerGetCpuClockFrequencyInt() == cpu && scePowerGetBusClockFrequencyInt() == bus)
        return;
    r = power_clock_with_wlan(cpu > bus * 2 ? cpu : bus * 2, cpu, bus);
    host_log("clock: %d / %d MHz wanted (%08x), %d / %d MHz now\n", cpu, bus, r, scePowerGetCpuClockFrequencyInt(), scePowerGetBusClockFrequencyInt());
}

void clock_apply(void)
{
    int mhz = s_clocks[s_clock];

    clock_set(mhz ? mhz : s_cpuFirst, mhz ? mhz / 2 : s_busFirst);
}

void clock_restore(void) { clock_set(s_cpuFirst, s_busFirst); }

void options_first(void)
{
    option_optimized = option_swap = host_small();
    s_cpuFirst = scePowerGetCpuClockFrequencyInt();
    s_busFirst = scePowerGetBusClockFrequencyInt();
}

/* ---------------------------------------------------------------- what a change does, and the longer texts */

static void show_changed(void)
{
    if (option_show)
        prof_on = 1; /* the waiting is measured with it */
}

static void record_changed(void) { prof_record(s_record); }

static void network_changed(void)
{
    if (debug_way == DEBUG_WLAN)
        debug_net_again();
}

static const char *network_name(int i)
{
    static char name[40];
    netData data;

    if (sceUtilityCheckNetParam(i + 1) || sceUtilityGetNetParam(i + 1, PSP_NETPARAM_NAME, &data) < 0)
        snprintf(name, sizeof name, "%d (not set up)", i + 1);
    else
        snprintf(name, sizeof name, "%d: %.24s", i + 1, data.asString);
    return name;
}

static char s_text[200];

static const char *clock_help(void)
{
    int now = clock_now(), wanted = s_clocks[s_clock], bus = scePowerGetBusClockFrequencyInt();

    if (wanted && abs(wanted - now) > 3)
        snprintf(s_text, sizeof s_text, "The custom firmware holds the clock at %d MHz (ARK: CPU Clock). Set it to Default there.", now);
    else
        snprintf(s_text, sizeof s_text, "Only while OpenSpira runs. Now %d MHz, bus %d MHz.", now, bus);
    return s_text;
}

static const char *movies_help(void)
{
    const int n = movie_file_count(s_disc);

    if (!movie_file_set)
        return "The disc's own movies, decoded by the CPU. The HD Remaster's is played only where ffxprep.exe has left the original out.";
    if (!n)
        return "There are none on the memory stick (gamedata/movies/HD, see ffxprep.exe): the disc's own movies are shown.";
    snprintf(s_text, sizeof s_text, "%d movies in gamedata/movies/HD, for the PSP's own video decoder. The others are the disc's.", n);
    return s_text;
}

static const char *assets_help(void)
{
    return !psp_bin_count() ? "There are none (PSP.BIN): start ffxprep.exe again with your disc image. Until then title and logos are the disc's, stretched."
         : psp_bin_on ? "Title, logos and end pictures that ffxprep.exe has adapted to the PSP's wide screen. A change shows when they are loaded the next time."
                      : "Title, logos and end pictures are the disc's, stretched to the PSP's wide screen. A change shows when they are loaded the next time.";
}

int option_optimized, option_optimized_there, option_optimized_used;

static const char *small_help(void)
{
    if (!option_optimized_there)
        return "PSP_OPTIMIZED.BIN is not there: ffxprep.exe makes it, \"Optimize assets for PSP\".";
    snprintf(s_text, sizeof s_text, "Smaller textures for less memory and more speed. The figures' were made for the %s. From the next start of the game on.",
             option_optimized_there == 1000 ? "PSP-1000" : "PSP-2000 and 3000");
    return s_text;
}

static const char *debug_help(void)
{
    if (debug_way < DEBUG_USB)
        return debug_way ? "Everything that happens is written to logs/record_1.log."
                         : "For tests: writes down everything that happens, on the memory stick and live on a PC, also when the game stops.";
    snprintf(s_text, sizeof s_text, "%s", debug_text);
    return s_text;
}

static const char *below_name(int v)
{
    static char name[12];

    snprintf(name, sizeof name, "%d fps", v + 1);
    return name;
}

static const char *below_help(void)
{
    if (!pace_on)
        return "Works only with Auto Frameskip: from which frame rate on it leaves pictures out.";
    if (pace_below >= (option_rate ? 24 : 29))
        return "Auto Frameskip leaves out pictures as soon as the game is too slow.";
    snprintf(s_text, sizeof s_text, "Auto Frameskip starts when the game falls below %d pictures a second. Above that every picture is shown, and the game runs a bit slower.", pace_below + 1);
    return s_text;
}

static void rate_changed(void);
static void option_set(int id, int v);

static void cheats_changed(void) { port_cheats_forget(); } /* what was asked for does not happen any more */

/* ---------------------------------------------------------------- the list */

typedef struct {
    const char *label, *key;                /* a key that ends with '_' is one for each disc; 0 = not in the file */
    int *value, choices;
    const char *const *names, *const *words; /* what is shown, what the file has; 0 = percent, the number */
    const char *(*name)(int), *(*text)(void); /* instead of names, of help */
    void (*changed)(void);
    const char *help;
    int ends;                               /* names, but the first one does not follow the last one */
} Option;

#define NAMES(...) (const char *const[]){ __VA_ARGS__ }
static const char *const s_onoff[] = { "Off", "On" }, *const s_offon[] = { "off", "on" };
#define SWITCH s_onoff, s_offon
#define LEVELS 4, NAMES("Off", "High quality", "Medium", "Low"), NAMES("off", "high", "medium", "low")
#define SIGHT 11, NAMES("25 m", "50 m", "75 m", "100 m", "125 m", "150 m", "175 m", "200 m", "300 m", "400 m", "Unlimited"), \
    NAMES("25", "50", "75", "100", "125", "150", "175", "200", "300", "400", "unlimited"), .ends = 1
#define CHEAT(id, label, key, text) [OPT_CHEATS + CHEAT_##id] = { label, "cheat_" key, &port_cheat[CHEAT_##id], 2, SWITCH, .help = text }
#define TUNE(i) &gfx_tune[i], TUNES, 0, 0
#define VOLUME(i) &snd_level[i], 11, 0, 0, .changed = snd_levels

static const Option s_options[OPTIONS] = {
    [OPT_SAVES] = { "Save mode", "save_mode", &s_save, 3, NAMES("Memory card", "Raw files", "PSP saves"), NAMES("card", "raw", "psp") },
    [OPT_AUTOSAVE] = { "Autosave", "autosave", &port_autosave, 2, SWITCH,
        .help = "Every 5 minutes, as soon as the player walks around, and after each boss. It has a place of its own and never touches the other saves." },
    [OPT_PROMPTS] = { "Text Prompts", "text_prompts", &dialog_names, 2, NAMES("GAME", "PSP VSH OSK"), NAMES("game", "psp") },
    [OPT_HOTKEYS] = { "Hotkeys", "hotkeys", &pad_keys_on, 2, SWITCH,
        .help = "Select + Start: Advanced Config, L + R + Select: screenshot. Always: L + Start: Advanced Config, L + Select: save and load, Start in a scene: skip it." },
    [OPT_CLOCK] = { "CPU clock", "cpu", &s_clock, CLOCKS, NAMES("System Default", "222 MHz", "266 MHz", "333 MHz"), NAMES("default", "222", "266", "333"), .text = clock_help, .changed = clock_apply },
    [OPT_RATE] = { "Frame rate", "fps_", &option_rate, 2, NAMES("30", "25 (PAL, as on the PS2)"), NAMES("30", "25"),
        .changed = rate_changed,
        .help = "Pictures a second. 30: the speed of the American version. 25: the PAL disc's own, a sixth slower." },
    [OPT_MENU] = { "Advanced Settings Style", "menu_design", &option_menu, 2, NAMES("SIMPLE", "FFX"), NAMES("simple", "ffx"),
        .help = "The look of the menu that L + Start opens while playing. FFX: like the game's own Config menu, with its sounds and the music." },
    [OPT_LANGUAGE] = { "Language", "international_language", &port_english, 2, NAMES("Japanese", "English"), NAMES("japanese", "english"),
        .help = "Of the whole game: texts, menus, help and names. A new game does not ask for it any more. The voices are the same in both." },
    [OPT_SKIP] = { "Auto Frameskip", "skip_", &pace_on, 2, SWITCH,
        .help = "Leaves out pictures when the game gets too slow, so that it keeps its speed. From when on: see Frameskip below." },
    [OPT_SKIP_BELOW] = { "Frameskip below", "skip_below_", &pace_below, 30, 0, NAMES("1", "2", "3", "4", "5", "6", "7", "8", "9", "10", "11", "12", "13", "14", "15", "16", "17", "18", "19",
        "20", "21", "22", "23", "24", "25", "26", "27", "28", "29", "30"), .name = below_name, .ends = 1, .text = below_help },
    [OPT_BRIGHTNESS] = { "Brightness", "brightness", TUNE(0), .help = "Of the game's picture. 100%: as the game has it. Other values cost a little speed." },
    [OPT_CONTRAST] = { "Contrast", "contrast", TUNE(1), .help = "Of the game's picture. 100%: as the game has it. Other values cost a little speed." },
    [OPT_GAMMA] = { "Gamma", "gamma", TUNE(2), .help = "Makes the dark parts of the picture lighter or darker. 100%: as the game has it. Other values cost a little speed." },
    [OPT_LOD_MESH] = { "Mesh LOD", "lod_mesh", &gfx_lod[LOD_MESH], LEVELS,
        .help = "Distant ground, rocks and houses with fewer polygons. Off: all as on the PS2. High: only far away; Low: from near on, the fastest." },
    [OPT_LOD_VEGETATION] = { "Vegetation LOD", "lod_vegetation", &gfx_lod[LOD_VEGETATION], LEVELS,
        .help = "Distant vegetation stands still and gets less. Off: all as on the PS2. High: only far away; Low: from near on, the fastest." },
    [OPT_LOD_FIGURES] = { "Object LOD", "lod_objects", &gfx_lod[LOD_FIGURES], LEVELS,
        .help = "Distant people, monsters and things with fewer polygons, tiny ones not at all. Off: all as on the PS2. High: only far away." },
    [OPT_LOD_GRID] = { "Sphere Grid LOD", "lod_sphere_grid", &gfx_lod_grid, LEVELS,
        .help = "The Sphere Grid with fewer details when one zooms out. Off: all as on the PS2. High: only at the smallest size; Low: always, the fastest." },
    [OPT_SIGHT_VEGETATION] = { "Vegetation distance", "distance_vegetation", &gfx_sight[0], SIGHT,
        .help = "How far one sees grass and trees. The vegetation fades in and out softly at the end. Less is faster." },
    [OPT_SIGHT_FIGURES] = { "Object distance", "distance_objects", &gfx_sight[1], SIGHT,
        .help = "How far one sees characters, NPCs, monsters and things; large ones from farther away. They fade in and out softly. Less is faster." },
    [OPT_ASSETS] = { "Use PSP adapted graphics", "psp_assets", &psp_bin_on, 2, SWITCH, .text = assets_help },
    [OPT_SMALL] = { "Use PSP optimized assets", "psp_optimized", &option_optimized, 2, SWITCH, .text = small_help },
    [OPT_SWAP] = { "Use a swap file", "swap_file", &option_swap, 2, SWITCH,
        .help = "swap.bin on the memory stick, 12 MB: memory that is seldom used goes there, also during standby. Off: large places can stop. From the next start of the game on." },
    [OPT_MOVIES] = { "Movies", "movies_", &movie_file_set, 2, NAMES("PS2 (disc)", "HD Remaster"), NAMES("iso", "hd"), .text = movies_help },
    [OPT_MASTER] = { "Master", "sound_master", &snd_master, 11, 0, 0, .changed = snd_levels, .help = "Volume of everything." },
    [OPT_MUSIC] = { "Music", "sound_music", VOLUME(0), .help = "Volume of the music." },
    [OPT_EFFECTS] = { "Effects", "sound_effects", VOLUME(1), .help = "Volume of steps, menus, battles and surroundings." },
    [OPT_VOICES] = { "Voices", "sound_voices", VOLUME(2), .help = "Volume of the spoken words outside of the movies." },
    [OPT_FILMS] = { "Movies", "sound_movies", VOLUME(3), .help = "Volume of the movies: their music, effects and voices." },
    [OPT_OUTPUT] = { "Output", "sound_output", &snd_mono, 2, NAMES("Stereo", "Mono"), NAMES("stereo", "mono"), .changed = snd_levels,
        .help = "Mono: the same on both sides, for one earphone." },
    [OPT_SPEED] = { "Game speed", "boost_speed", &boost_speed, 3, NAMES("1x", "2x", "4x"), NAMES("1", "2", "4"),
        .help = "The whole game runs faster, but not its movies. How much of it the PSP manages depends on the place." },
    [OPT_CHARGE] = { "Supercharge", "boost_charge", &boost_charge, 2, SWITCH,
        .help = "HP, MP and the overdrive gauge of the party and the aeons are full at the start of each turn." },
    [OPT_ENCOUNTERS] = { "Random battles", "boost_encounters", &boost_encounters, 3, NAMES("Normal", "None", "Twice as many"), NAMES("normal", "none", "double"),
        .help = "Battles of the story always take place." },
    [OPT_AUTO] = { "Auto-Battle", "boost_auto", &boost_auto, 2, SWITCH, .help = "The party attacks by itself." },
    [OPT_MAP] = { "Map in the corner", "boost_map", &boost_map, 2, SWITCH, .help = "On: as the game's own Config menu has it." },
    [OPT_SHOW] = { "Show", "show", &option_show, 4, NAMES("Nothing", "Frame rate", "Details", "Details + Perfmon"), NAMES("off", "fps", "details", "perfmon"), .changed = show_changed,
        .help = "Over the picture: pictures a second. Details: work for each step, clock, memory, place. Perfmon: also the load of CPU, GE and Media Engine." },
    [OPT_DEBUG] = { "Debugging", "debugging", &debug_way, 4, NAMES("Off", "Memory stick", "USB", "WLAN"), NAMES("off", "stick", "usb", "wlan"),
        .text = debug_help, .changed = debug_switch },
    [OPT_NETWORK] = { "Network", "wlan_profile", &debug_net_profile, 9, 0, NAMES("1", "2", "3", "4", "5", "6", "7", "8", "9"), .name = network_name,
        .changed = network_changed, .help = "The PSP's infrastructure connection for debugging over WLAN." },
    [OPT_RECORD] = { "Record speed", 0, &s_record, 2, SWITCH, .changed = record_changed,
        .help = "Notes the time of each part of each step. The next time the menu opens it goes to logs/profile_<n>.csv." },
    [OPT_DUMP] = { "Save GE framedump L1+R1+START", "framedump", &ge_dump_keys, 2, SWITCH,
        .help = "L + R + Start saves one picture with all graphics data and memory as logs/frame_<time>.dump, about 30 MB, to find faults. The game stops for that long." },
    [OPT_REGIONS] = { "Saves of all regions", "all_regions", &mc_regions, 2, SWITCH,
        .help = "Lists for loading also show the saves of other versions of the game, such as those in saves/SLPS-25088. They are never changed." },
    [OPT_FREECAM] = { "Free Camera", "free_camera", &freecam_wanted, 2, SWITCH,
        .help = "L + Up + Triangle while you play: fly with the nub, the four signs look around, L and R up and down." },
    [OPT_CHEATS_ON] = { "Cheats", "cheats", &port_cheats_on, 2, SWITCH, .changed = cheats_changed, .help = "The main switch: while it is off, the cheats below have no effect." },
    CHEAT(LIFE, "Party Invincible", "invincible", "No damage and no bad status for the party and the aeons."),
    CHEAT(RISE, "Auto-Life", "auto_life", "Who falls gets up again, each time."),
    CHEAT(HASTE, "Auto-Haste", "haste", "The party and the aeons always have Haste."),
    CHEAT(SHIELD, "Auto-Protect and Shell", "protect_shell", "The party and the aeons always have both."),
    CHEAT(REGEN, "Auto-Regen", "regen", "The party and the aeons always have Regen."),
    CHEAT(DAMAGE, "Always 9999 Damage", "damage", "Each hit and healing of the party and the aeons is 9999."),
    CHEAT(BREAK, "Break Damage Limit", "break_damage", "Up to 99999, as with the ability. From the next battle on."),
    CHEAT(CRITICAL, "Always Critical Hits", "critical", "Where an attack can be a critical hit."),
    CHEAT(HIT, "Always Hit", "always_hit", "No attack of the party and the aeons misses."),
    CHEAT(KILL, "One-Hit Kills", "one_hit", "Each hit of the party and the aeons defeats a monster. Bosses, too."),
    CHEAT(MP, "No MP Cost", "mp", "Magic and abilities of the party and the aeons are free."),
    CHEAT(OVERDRIVE, "Overdrive Always Full", "overdrive", "For the party and the aeons."),
    CHEAT(FIRST, "Always First Strike", "first_strike", "The party has the first turns, from the next battle on."),
    CHEAT(TURN, "Always Your Turn", "always_turn", "The party acts again and again, the monsters never."),
    CHEAT(ESCAPE, "Always Escape", "escape", "Flee and Escape work, unless the battle forbids it."),
    CHEAT(AP3, "Triple AP", "triple_ap", "For everybody in the party who gets some."),
    CHEAT(AP, "99,999 AP", "ap_99999", "For each monster, for all who get AP from it."),
    CHEAT(SHARE, "AP for the Whole Party", "shared_ap", "Also for those who took no turn, unless knocked out."),
    CHEAT(GIL, "Double Gil", "double_gil", "As with the ability Gillionaire."),
    CHEAT(OVERKILL, "Always Overkill", "overkill", "More AP and items for each monster."),
    CHEAT(DROP, "Monsters Drop Items", "drop_items", "All that have something to drop, always."),
    CHEAT(DROP_GEAR, "Monsters Drop Equipment", "drop_equipment", "All that have something to drop, always."),
    CHEAT(STEAL, "Always Steal", "always_steal", "Each time, and as often as you like from the same monster."),
    CHEAT(THIEF, "Steal Rare Items", "master_thief", "As with the ability Master Thief."),
    CHEAT(TEN, "A Capture Counts Ten", "capture_ten", "One capture is enough for each kind of monster."),
    CHEAT(ITEMS, "Unlimited Items", "items", "Used items stay. Sold ones do not."),
    CHEAT(QUARTER, "Customize for a Quarter", "customize", "A weapon's ability needs only a quarter of the items."),
    CHEAT(WALK, "Walk Faster", "walk_faster", "Twice as fast in the field."),
    CHEAT(GOALS, "Blitzball: No Goals", "no_goals", "The goals of the other team do not count."),
};

/* ---------------------------------------------------------------- one of them */

static const char *key_of(const Option *o)
{
    static char key[40];
    size_t n = o->key ? strlen(o->key) : 0;

    if (!n)
        return 0;
    if (o->key[n - 1] != '_')
        return o->key;
    if (!s_disc)
        return 0;
    snprintf(key, sizeof key, "%.20s%s", o->key, region_info(s_disc)->serial);
    return key;
}

static uint8_t s_usual[OPTIONS]; /* what the program begins with */

/* those that are for each disc: the movies are the HD Remaster's if there are any; pictures are left out below 25 a second of 30, below 20 of 25 */
static int usual(int id)
{
    const char *key = s_options[id].key;

    if (!key || key[strlen(key) - 1] != '_')
        return s_usual[id];
    return id == OPT_SKIP ? 1 : id == OPT_SKIP_BELOW ? (option_rate ? 20 : 25) - 1 : id == OPT_MOVIES && s_disc && movie_file_count(s_disc) > 0;
}

static void read_option(const Option *o)
{
    const char *key = key_of(o), *is = key ? config_get(key, "") : "";
    int i;

    if (!is[0])
        return;
    for (i = 0; i < o->choices; i++)
        if (o->words ? !strcmp(o->words[i], is) : atoi(is) == i * 10) {
            *o->value = i;
            break;
        }
}

void options_load(void)
{
    int i;

    if (atoi(config_get("cpu", "")) > 333) /* of versions up to 0.1.11 */
        setting("cpu", "333");
    if (!config_get("save_mode", "")[0]) /* before 0.1.12 a memory card was the default, which the file did not say: who plays already finds the saves again */
        setting("save_mode", !strcmp(config_get("setup", ""), "done") ? "card" : "psp");
    for (i = 0; i < OPTIONS; i++) {
        s_usual[i] = *s_options[i].value;
        read_option(&s_options[i]); /* one that is not in the file stays as the program has it */
        if (s_options[i].changed)
            s_options[i].changed();
    }
    port_colors_set(config_get("window_colors", ""));
    options_save();
}

void options_disc(const char *serial)
{
    int i;

    s_disc = serial ? region_find(serial) : 0;
    if (s_disc) { /* the index is read now, not from the menu during a movie */
        movie_file_count(s_disc);
    }
    for (i = 0; i < OPTIONS; i++)
        if (s_options[i].key && s_options[i].key[strlen(s_options[i].key) - 1] == '_') {
            *s_options[i].value = usual(i);
            read_option(&s_options[i]);
        }
}

void config_leave(void) { options_save(); }
void config_language(int english) { option_set(OPT_LANGUAGE, english); }

void config_colors(void) { setting("window_colors", port_colors_text()); }

int port_language(void) { return ee_region == REGION_DE ? LANGUAGE_GERMAN : ee_region == REGION_INT && !port_english ? LANGUAGE_JAPANESE : LANGUAGE_ENGLISH; }

int option_there(int id) { return (!s_options[id].key || key_of(&s_options[id]) != 0) && (id != OPT_AUTOSAVE || s_save == 2 /* PSP saves */)
        && (id != OPT_RATE || region_pal(s_disc)) && (id != OPT_LANGUAGE || s_disc == REGION_INT) && (id != OPT_SWAP || host_small())
        && (id != OPT_NETWORK || host_wlan()); }
const char *option_label(int id) { return s_options[id].label; }
int option_choices(int id) { return s_options[id].choices - (id == OPT_DEBUG && !host_wlan()); } /* WLAN is the last one */
int option_slider(int id)
{
    const Option *o = &s_options[id];

    return o->ends || (!o->names && !o->name) ? 1 + *o->value * 99 / (o->choices - 1) : 0;
}

const char *option_choice(int id, int i)
{
    const Option *o = &s_options[id];

    return o->names && !o->ends && o->choices <= 4 ? o->names[i] : 0;
}

int option_at(int id) { return *s_options[id].value; }

int option_alive(int id) { return id == OPT_DEBUG; }

const char *option_value(int id)
{
    static char percent[8];
    const Option *o = &s_options[id];

    if (o->name)
        return o->name(*o->value);
    if (o->names)
        return o->names[*o->value];
    snprintf(percent, sizeof percent, "%d %%", *o->value * 10);
    return percent;
}

const char *option_help(int id)
{
    static const char *const saves[] = { "PlayStation 2 memory cards: images in memorycards/, as PCSX2 uses them. A missing one is made and formatted.",
        "Single save files without a card, in saves/ and the disc's serial number.", "Folders in PSP/SAVEDATA/. The PSP's own lists load and save them." };

    if (id == OPT_SAVES)
        return saves[s_save];
    if (id == OPT_PROMPTS)
        return dialog_names ? "Names are typed with the PSP's on-screen keyboard." : "Names are typed in the game's own window.";
    return s_options[id].text ? s_options[id].text() : s_options[id].help;
}

static void option_set(int id, int v)
{
    const Option *o = &s_options[id];
    char number[8];
    const char *key = key_of(o);

    *o->value = v;
    snprintf(number, sizeof number, "%d", v * 10);
    if (key)
        setting(key, o->words ? o->words[v] : number);
    if (o->changed)
        o->changed();
}

/* its usual limit goes with it, one that the player has chosen stays */
static void rate_changed(void)
{
    if (s_disc && pace_below == (option_rate ? 25 : 20) - 1)
        option_reset(OPT_SKIP_BELOW);
}

void options_reset(void)
{
    int i;

    for (i = 0; i < OPTIONS; i++)
        if (option_there(i))
            option_reset(i);
    port_colors_reset();
    config_colors();
    options_save();
}

int option_usual(int id) { return *s_options[id].value == usual(id); }

void option_reset(int id)
{
    if (!option_usual(id))
        option_set(id, usual(id));
}

void option_step(int id, int step)
{
    const Option *o = &s_options[id];
    int v = *o->value + step, n = option_choices(id);

    if (option_slider(id)) {
        if (v < 0 || v >= n)
            return;
    } else {
        v = (v + n) % n;
    }
    option_set(id, v);
}

/* ---------------------------------------------------------------- the same in the menu while playing */

static const struct { short id; const char *label, *help; const char *const *names; int choices; } s_play[] = {
    { OPT_REGIONS, "Saves of All Regions", "On: the load screen also shows the saves of the other versions of the game. They are never changed.", 0, 0 },
    { OPT_LOD_VEGETATION, "Vegetation LOD", 0, 0, 0 },
    { OPT_SIGHT_VEGETATION, "Vegetation Distance", 0, 0, 0 },
    { OPT_SIGHT_FIGURES, "Object Distance", 0, 0, 0 },
    { OPT_SKIP_BELOW, "Frameskip Below", 0, 0, 0 },
    { OPT_ASSETS, "PSP Adapted Graphics", 0, 0, 0 },
    { OPT_SMALL, "PSP Optimized Assets", 0, 0, 0 },
    { OPT_SWAP, "Swap File", 0, 0, 0 },
    { OPT_EFFECTS, "Effects", "Volume of the sound effects.", 0, 0 },
    { OPT_VOICES, "Voices", "Volume of the voices.", 0, 0 },
    { OPT_FILMS, "Movies", "Volume of the movies, with their music and voices.", 0, 0 },
    { OPT_SPEED, "Game Speed", "The whole game runs faster, but not its movies.", 0, 0 },
    { OPT_CHARGE, "Supercharge", "HP, MP and Overdrive are full at the start of each turn.", 0, 0 },
    { OPT_ENCOUNTERS, "Random Battles", 0, NAMES("Normal", "None", "Double"), 0 },
    { OPT_MAP, "Map in the Corner", "On: as the game's own setting has it.", 0, 0 },
    { OPT_CLOCK, "CPU Clock", 0, 0, 0 },
    { OPT_RECORD, "Record Speed", 0, 0, 0 },
    { OPT_DUMP, "GE Framedump", 0, 0, 0 },
    { OPT_SHOW, "Info on Screen", "FPS: frames per second. All: also the number of the event and the position.", NAMES("Off", "FPS", "All"), 3 }, /* the launcher has one more */
};

static int play_of(int id)
{
    int i;

    for (i = (int)(sizeof s_play / sizeof *s_play) - 1; i >= 0 && s_play[i].id != id; i--) {}
    return i;
}

static int switched_off(int id) { return id >= OPT_CHEATS && !port_cheats_on; }

const char *play_label(int id)
{
    int i = play_of(id);

    return i >= 0 ? s_play[i].label : option_label(id);
}

const char *play_help(int id)
{
    int i = play_of(id);

    return switched_off(id) ? "The cheats are off." : i >= 0 && s_play[i].help ? s_play[i].help : option_help(id);
}

int play_usable(int id) { return !switched_off(id); }

int play_choices(int id)
{
    int i = play_of(id);

    return i >= 0 && s_play[i].choices ? s_play[i].choices : option_choices(id);
}

int play_at(int id) { return option_at(id) < play_choices(id) ? option_at(id) : play_choices(id) - 1; }

const char *play_choice(int id, int at)
{
    int i = play_of(id);

    return i >= 0 && s_play[i].names ? s_play[i].names[at] : option_choice(id, at);
}

const char *play_value(int id) { return play_choice(id, 0) ? play_choice(id, play_at(id)) : option_value(id); }

void play_step(int id, int step, int round)
{
    int n = play_choices(id), v = play_at(id) + step;

    if (!play_usable(id) || (option_slider(id) && !round && (v < 0 || v >= n)))
        return;
    option_set(id, (v + n) % n);
}
