/* Auto Frameskip: the game's steps keep their time, pictures are left out where there is not enough of it. */
#pragma once

extern int pace_goes_on;        /* a step that was late does not wait for the next blank; off during movies */
extern int pace_on;             /* the player's choice; may change between two steps */
extern int pace_below;          /* and from which rate on: 0 to 29 = below 1 to 30 pictures a second */
extern volatile int port_skipping; /* the player skips a scene (game/src/game/port_keys.c): no step is drawn, none waits */
extern int gfx_skip;            /* this step runs as always, but nothing of it is drawn */
extern int pace_left_out;       /* the same, but for the whole step: gfx_skip ends early when the game waits in the middle of one (loading) */
extern struct PaceStats { unsigned steps, skipped, overloads; } pace_stats;

int pace_next(int late);        /* late: vertical blanks of the PS2 since this step's time was over. The next step begins; returns how late it is */
void pace_draw(void);           /* what comes now is drawn */
void pace_ready(void);          /* tests: a picture may not be ready before its time, see pace_limit */
extern int pace_limit;          /* tests: at most so many pictures a second, 0 = all */
