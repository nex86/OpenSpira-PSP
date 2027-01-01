/* What launcher.c and its menus (launcher_menu.c) have together */
#pragma once
#include "launcher.h"

enum { HOLD_MENU = 1, HOLD_STANDBY = 2, HOLD_END = 4, HOLD_DUMP = 8, HOLD_PAGE = 16 /* a menu, but the sound goes on */, HOLD_DIALOG = 32 /* as well */ };
void launcher_hold(int reason, int on);
extern const char *launcher_word, *launcher_told; /* the word for the next start of the program; that of this one, 0 = none */
void launcher_stretched(void);
