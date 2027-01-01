/* The player's settings that the launcher and the menu while playing share: their names, their lines in config/settings.ini and what a change
 * does. The rows and pages are in launcher.c. */
#pragma once
#include "../game/include/ffx/port_keys.h"

enum { OPT_SAVES, OPT_AUTOSAVE, OPT_PROMPTS, OPT_HOTKEYS, OPT_CLOCK, OPT_RATE, OPT_LANGUAGE, OPT_MENU, OPT_SKIP, OPT_SKIP_BELOW, OPT_BRIGHTNESS, OPT_CONTRAST, OPT_GAMMA, OPT_LOD_MESH, OPT_LOD_VEGETATION, OPT_LOD_FIGURES, OPT_LOD_GRID, OPT_SIGHT_VEGETATION, OPT_SIGHT_FIGURES, OPT_ASSETS, OPT_SMALL, OPT_SWAP, OPT_MOVIES, OPT_MASTER, OPT_MUSIC, OPT_EFFECTS, OPT_VOICES, OPT_FILMS, OPT_OUTPUT,
       OPT_SPEED, OPT_CHARGE, OPT_ENCOUNTERS, OPT_AUTO, OPT_MAP, OPT_SHOW, OPT_DEBUG, OPT_NETWORK, OPT_RECORD, OPT_DUMP, OPT_REGIONS, OPT_FREECAM, OPT_CHEATS_ON /* the main switch */,
       OPT_CHEATS /* the first of them, in the order of CHEAT_... */, OPTIONS = OPT_CHEATS + CHEATS };

extern int option_show;                     /* over the game's picture: 0 nothing, 1 pictures a second, 2 more, 3 also the load */
extern int option_menu;                     /* the menu while playing: 0 = this program's own look, 1 = that of the game's Config */
extern int option_rate;                     /* 0 = 30 pictures a second, 1 = 25 */

extern int option_optimized;                /* the figures of PSP_OPTIMIZED.BIN; as usual only on a PSP-1000 */
extern int option_optimized_there, option_optimized_used; /* for which PSP that file is, 0 = none; whether this game runs with it */

void options_first(void);                   /* before a clock is set */
void options_load(void);                    /* after config_load and debug_init */
void options_disc(const char *serial);      /* SCES-50490: some lines are for one disc. 0 = none, these options are not there */
void options_save(void);                    /* writes the file if something has changed */
void setting(const char *key, const char *value);

int option_there(int id);
const char *option_label(int id);
const char *option_value(int id);
const char *option_help(int id);            /* valid until the next call */
int option_choices(int id);
void option_step(int id, int step);         /* 1 or -1 */
void option_reset(int id);                  /* as it is without a settings file */
int option_slider(int id);                  /* it has two ends: 0 = no, otherwise where it is, 1 to 100 */
const char *option_choice(int id, int i);   /* the word for one of its choices; 0 = there are too many, or it is a slider */
int option_at(int id);
void options_reset(void);                   /* all of them, and the windows' colors */
int option_alive(int id);                   /* its help changes by itself */
int option_usual(int id);                   /* it is as without a settings file */

/* The same for the menu while playing, whose names, words and order are those of the ports for PS2 and Xbox. The launcher keeps its own. */
const char *play_label(int id);
const char *play_help(int id);              /* or why it cannot be changed now */
const char *play_value(int id);
const char *play_choice(int id, int i);
int play_choices(int id);
int play_at(int id);
int play_usable(int id);
void play_step(int id, int step, int round); /* round: also a slider goes on at its other end */

void clock_apply(void);
int clock_now(void);                       /* MHz */
void clock_restore(void);                   /* as it was at the start */
