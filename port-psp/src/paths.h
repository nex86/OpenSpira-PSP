/* Where everything lies in the program's folder (host_dir()); see LAYOUT.md. Also for the programs beside it: boot/, check/, bench/, iopsound/, tests/.
 * No functions here that need the C library: boot/boot.c has none. */
#ifndef PATHS_H
#define PATHS_H

#define PATH_PROGRAM "OpenSpira.prx"
#define PATH_MODULE(name) "modules/" name ".prx"
#ifndef PATH_OVERLAYS                         /* the program for another release than PAL has its own, see the Makefile */
#define PATH_OVERLAYS "data/overlays.bin"
#endif
#define PATH_TOOLS "tools/"                   /* programs for measurements and tests, which this one starts and which start it again */
#define PATH_LOGS "logs/"

#define LOG_START PATH_LOGS "startup.log"     /* only if the file is there already: boot/boot.c, src/psp_main.c */
#define LOG_LAST PATH_LOGS "openspira.log"
#define LOG_CRASH PATH_LOGS "crash.log"
#define LOG_HANG PATH_LOGS "hang.log"
#define LOG_RECORD PATH_LOGS "record_%d.log"
#define LOG_PROFILE PATH_LOGS "profile_%d.csv"
#define LOG_BENCH PATH_LOGS "benchmark.log"
#define LOG_TEST PATH_LOGS "test.log"

/* in the folder of the settings */
#define NAME_SETTINGS "settings.ini"
#define NAME_SETTINGS_OLD "settings.txt"      /* before December 2026; it is copied once and stays */
#define NAME_COMMANDS "debug.cfg"             /* the commands of src/debug.c */
#define NAME_COMMANDS_OLD "debug.txt"         /* is not read any more: what it asked for was a test of that time */

/* The folders with the player's things. Older versions wrote them with capitals: on a memory stick that is the same folder, elsewhere the one that is there is used. */
enum { DIR_CONFIG, DIR_GAMEDATA, DIR_SAVES, DIR_CARDS, DIRS };
#define DIR_NAMES { "config/", "gamedata/", "saves/", "memorycards/" }

void paths_init(void);              /* first of all: which of them are there, and makes config/ and logs/ */
const char *path_dir(int which);    /* with / at the end */

/* The program's folder for another program that lies in it or in its folder tools/, with / at the end; "" = the name is too long. */
static inline void path_root(char *root, int size, const char *program)
{
    int i, end = 0, before = 0;

    for (i = 0; program[i] && i < size - 1; i++) {
        root[i] = program[i];
        if (program[i] == '/') {
            before = end;
            end = i + 1;
        }
    }
    if (program[i])
        end = 0;
    for (i = 0; end - before == (int)sizeof PATH_TOOLS - 1 && i < end - before && (root[before + i] | 32) == (PATH_TOOLS[i] | 32); i++) {}
    root[i == (int)sizeof PATH_TOOLS - 1 ? before : end] = 0;
}

#endif
