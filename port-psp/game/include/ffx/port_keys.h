/* port: hotkeys, soft reset and boosters: what the options (src/options.c) and the buttons (src/pad.c) want of the game */
#pragma once

extern int boost_speed;      /* 0 = as always, 1 = twice, 2 = four times */
extern int boost_charge;     /* HP, MP and the overdrive gauge are full at the start of each turn */
extern int boost_encounters; /* 0 = as always, 1 = none, 2 = twice as many */
extern int boost_auto;       /* the party attacks by itself */
extern int boost_map;        /* 0 = the map in the corner stays away */

extern volatile int port_reset;    /* 1 = back to the first screen as soon as the game can */
void port_reset_done(void);        /* the jump there is on its way */
extern volatile int port_skipping; /* a movie or a scene runs on unseen and unheard */

extern int port_autosave, port_autosave_seconds; /* the option; the time from one to the next */
void port_autosave_later(void);    /* the player has saved or loaded */

enum { KEY_SKIP = 1, KEY_LOAD = 2, KEY_SPHERE = 4, KEY_FREECAM = 8 };
int pad_hotkeys(void);       /* those pressed since the last call */
extern int pad_keys_on;      /* the option "Hotkeys" */

void port_step(void);        /* before each step of the main loop */
void port_pad_seen(void);    /* the step is done more than once: the buttons that were just pressed count for the first time only */
void port_turn(void);        /* a turn begins */
int port_movie_picture(int number);
int port_skip_buttons(void);

/* the rows of the port on the main menu's page "Config" (port_config.c) */
enum { CONFIG_MUSIC, CONFIG_EFFECTS, CONFIG_VOICES, CONFIG_MOVIES, CONFIG_AUTOSAVE, CONFIG_HOTKEYS, CONFIG_SPEED, CONFIG_CHARGE, CONFIG_ENCOUNTERS, CONFIG_AUTO, CONFIG_ROWS, CONFIG_RESET };
int config_row(int row, int step); /* 0, 1, -1: changes the setting; returns what it is now, -1 = there is no such setting. CONFIG_ROWS: writes the file; CONFIG_RESET: all of them as they are without a file */
#ifdef FFX_TARGET_JP_INTL
enum { CONFIG_SHOWN = 9 };   /* rows of the page "Config" that the disc has the places for */
#else
enum { CONFIG_SHOWN = 8 };
#endif
enum { LANGUAGE_ENGLISH, LANGUAGE_GERMAN, LANGUAGE_JAPANESE, LANGUAGES };
int port_language(void);     /* of the disc in use; the International one has two */
extern int port_english;     /* the option "Language" of the International disc */
int port_asks_language(const char *text); /* port_language.c: 1 = the question of a new game that the option has answered */
void port_text(char *text, int language); /* port_words.c: from the letters of our sources into the game's code, in place */
int port_code_of(int c);      /* port_words.c: the code of an ASCII character in the game's texts */

/* "Window Color" (port_colors.c) */
extern int port_colors_on;
void port_colors_set(const char *text); /* as in config/settings.ini */
const char *port_colors_text(void);
void port_colors_reset(void);
void config_colors(void);    /* they have changed (src/options.c) */

/* port_cheats.c */
enum { CHEAT_LIFE, CHEAT_DAMAGE, CHEAT_MP, CHEAT_OVERDRIVE, CHEAT_FIRST, CHEAT_AP3, CHEAT_SHARE, CHEAT_GIL, CHEAT_THIEF, CHEAT_DROP, CHEAT_DROP_GEAR, CHEAT_TEN, CHEAT_ITEMS,
       CHEAT_QUARTER, CHEATS };
extern int port_cheat[CHEATS];
enum { GIVE_WIN, GIVE_LIFE, GIVE_HPMP, GIVE_STATS, GIVE_LEVELS, GIVE_ABILITIES, GIVE_MODES, GIVE_AEONS, GIVE_ITEMS, GIVE_GEAR, GIVE_PRIMERS, GIVE_GIL, GIVES };
int port_give(int what);     /* for the menu's rows; -1 = not here */
void port_cheat_step(void);
int port_cheat_damage(int target, int what, int damage);
int port_cheat_safe(int target, int flags);
int port_cheat_on(int cheat, int id);
int port_cheat_share(int id);
void port_cheat_action(void);
int port_item_use(int item, int change);
int port_cost(int amount);

/* for the options */
int port_free(void);         /* the player walks */
int port_in_menu(void);      /* a menu, a shop, the sphere grid */
int port_place(int *n, float *at); /* n: room, entrance, story, battle; 1 = there is a player, at x, y, z */
