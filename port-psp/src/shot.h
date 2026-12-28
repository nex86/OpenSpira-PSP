/* A picture of the screen on the memory stick, PICTURE/OPENSPIRA/screen_DD-MM-HH-MM-SS.png: L + R + SELECT with "Hotkeys" on (pad.c). */
#pragma once

extern volatile int shot_wanted;
void shot_step(void); /* after each step of the game's thread, in its menus and movies, too */
