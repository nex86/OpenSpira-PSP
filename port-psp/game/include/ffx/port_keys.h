/* port: hotkeys, soft reset, boosters and cheats: what the options (src/options.c) and the buttons (src/pad.c) want of the game */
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

enum { KEY_SPHERE = 1, KEY_FREECAM = 2 };
int pad_hotkeys(void);       /* those pressed since the last call */
extern int pad_keys_on;      /* the option "Hotkeys" */
extern int freecam_wanted;   /* the option "Free Camera": the buttons switch it */

void port_step(void);        /* before each step of the main loop */
void port_pad_seen(void);    /* the step is done more than once: the buttons that were just pressed count for the first time only */
void port_turn(void);        /* a turn begins */

/* port_skip.c: Start in a scene, then Triangle held for two seconds. The same in the ports for PS2 and Xbox, as the two files below. */
int port_skip_step(void);    /* the steps for this picture, 0 = as always */
int port_movie_picture(int number);
int port_skip_buttons(void); /* for src/pad.c, while a scene is skipped */
void port_skip_stop(void);
#ifdef FFX_PARTIAL_EE        /* files with the game's headers */
void port_skip_native(u32 native);
void port_skip_draw(void);
struct TkControlerHist;
void port_skip_pad(struct TkControlerHist *pad);

/* port_sphere.c: L + Select, and "Load" at the save spheres */
struct AtelMessageWindow;
void port_sphere_pad(const struct TkControlerHist *pad);
void port_sphere_choice(int id, struct AtelMessageWindow *window, int flags);
int port_sphere_chosen(int id, int choice);
void port_sphere_menu_closed(void);
#endif
void port_sphere_step(int asked);
int port_sphere_open(void);

/* the rows of the port on the main menu's page "Config" (port_config.c) */
enum { CONFIG_COLORS, CONFIG_ADVANCED, CONFIG_DEFAULTS, CONFIG_ROWS };
void config_leave(void);      /* src/options.c: writes the file if something has changed */
void config_defaults(void);  /* src/launcher.c: everything of the menu while playing, and the windows' colors */
#ifdef FFX_TARGET_JP_INTL
enum { CONFIG_SHOWN = 9 };   /* rows of the page "Config" that the disc has the places for */
#else
enum { CONFIG_SHOWN = 8 };
#endif
enum { LANGUAGE_ENGLISH, LANGUAGE_GERMAN, LANGUAGE_JAPANESE, LANGUAGES };
int port_language(void);     /* of the disc in use; the International one has two */
extern int port_english;     /* the option "Language" of the International disc; Config of the main menu changes it, too */
void config_language(int english); /* src/options.c: the row "Language" of the page "Config" */
void port_letters_keep(void); /* port_words.c: the Japanese letters of the disc are in the game's table now */
int port_asks_language(const char *text); /* port_language.c: 1 = the question of a new game that the option has answered */
void port_text(char *text, int language); /* port_words.c: from the letters of our sources into the game's code, in place */
int port_code_of(int c);      /* port_words.c: the code of an ASCII character in the game's texts */
#ifdef FFX_PARTIAL_EE
u8 *port_ascii(u8 *to, int room, const char *from); /* English words, for the Japanese font, too */
#endif

/* "Window Color" (port_colors.c) */
extern int port_colors_on;
void port_colors_set(const char *text); /* as in config/settings.ini */
const char *port_colors_text(void);
void port_colors_reset(void);
void config_colors(void);    /* they have changed (src/options.c) */

/* port_cheats.c, in the order of the menu's pages. All of them stand below the main switch. */
enum { CHEAT_LIFE, CHEAT_RISE, CHEAT_HASTE, CHEAT_SHIELD, CHEAT_REGEN, CHEAT_DAMAGE, CHEAT_BREAK, CHEAT_CRITICAL, CHEAT_HIT, CHEAT_KILL, CHEAT_MP, CHEAT_OVERDRIVE, CHEAT_FIRST, CHEAT_TURN,
       CHEAT_ESCAPE, CHEAT_AP3, CHEAT_AP, CHEAT_SHARE, CHEAT_GIL, CHEAT_OVERKILL, CHEAT_DROP, CHEAT_DROP_GEAR, CHEAT_STEAL, CHEAT_THIEF, CHEAT_TEN, CHEAT_ITEMS, CHEAT_QUARTER, CHEAT_WALK,
       CHEAT_GOALS, CHEATS };
extern int port_cheat[CHEATS], port_cheats_on;
enum { GIVE_WIN, GIVE_LIFE, GIVE_HPMP, GIVE_STATS, GIVE_LEVELS, GIVE_GRID, GIVE_ABILITIES, GIVE_MODES, GIVE_PARTY, GIVE_SEYMOUR, GIVE_AEONS, GIVE_YOJIMBO, GIVE_ITEMS, GIVE_BEST, GIVE_GEAR,
       GIVE_SLOTS, GIVE_KEYS, GIVE_PRIMERS, GIVE_GIL, GIVE_CAPTURES, GIVE_LIGHTNING, GIVE_BLITZ, GIVES };
void port_give(int what);    /* it happens once: in a battle at once if it can, else when the player walks around again */
const char *port_refuses(int what); /* why it cannot be asked for now, a sentence for the player; 0 = it can */
int port_waits(int what);    /* asked for, and not done yet */
void port_cheats_forget(void);
void port_cheat_step(void);
int port_walks(void);        /* the player walks, and files can be read */
int port_cheat_damage(int target, int what, int damage);
int port_cheat_safe(int target, int flags);
int port_cheat_on(int cheat, int id);
int port_cheat_party(int cheat);
int port_cheat_share(int id);
int port_cheat_kills(int caster, int target);
void port_cheat_action(void);
int port_item_use(int item, int change);
int port_cost(int amount);
#ifdef FFX_PARTIAL_EE
void port_cheat_gear(int id, u16 *flags);
void port_cheat_states(int id, u16 *timed);
#endif

/* for the options */
int port_free(void);         /* the player walks */
int port_title(void);        /* the first screen, or the companies' names before it */
int port_in_menu(void);      /* a menu, a shop, the sphere grid */
int port_place(int *n, float *at); /* n: room, entrance, story, battle; 1 = there is a player, at x, y, z */
