/* Parts of the program that are in memory only while they are used: the debugging connection (debug_link.c, debug_net.c, debug_usb.c) while the player
 * has chosen WLAN or USB, the screenshot (shot.c) while one is made, the framedump (ge_dump.c) while one is taken. They lie behind the battle effects in
 * data/overlays.bin (tools/parts.py), linked against this program: they use its functions and variables as if they were in it. It uses theirs only
 * through the structures below, and nothing of theirs may be in use when their work is over, texts neither. What belongs to the player's choices is in
 * parts.c. */
#pragma once
#include <stdint.h>

enum { PART_DEBUG, PART_SHOT, PART_DUMP, PARTS }; /* as in the Makefile */
#define PART __attribute__((section(".part"), used)) const /* the structure that a part begins with */

typedef struct { void (*wlan)(void), (*usb)(void); } DebugPart;     /* each returns when the player has chosen something else */
typedef struct { int (*step)(void); } ShotPart;                     /* both after each step of the game's thread; 0 = the work is over */
typedef struct {
    int (*step)(void);
    void (*list)(const uint32_t *from, const uint32_t *end), (*scene)(void), (*state)(const uint32_t *at, int kind, int ctx, int prim);
} DumpPart;

extern volatile int debug_net_anew; /* the WLAN connection begins anew */
void debug_wlan(void);              /* debug_net.c */
void debug_usb(void);               /* debug_usb.c */
