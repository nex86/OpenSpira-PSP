/* Where the time of the frames goes, measured on the PSP itself (profile.c). Off: one test of prof_on at each place. */
#pragma once
#include <stdint.h>

/* Up to 21 the numbers are those of the game's own meter (Counters_Flush in the main loop), and some that game/patches.py adds. They get the
 * time since the last one, without the time of the inner parts below, wherever these happen. */
enum { PROF_REST, PROF_DEBUG, PROF_FIGURES, PROF_MENUS, PROF_MAP, PROF_FIELD, PROF_MOVIE = 7, PROF_DMA, PROF_EFFECTS = 0xB, PROF_EFFECTS_DRAW,
       PROF_BATTLE = 16, PROF_SCRIPTS, PROF_MESSAGES, PROF_MOTION, PROF_BONES, PROF_CAMERA,
       PROF_UPLOAD, PROF_TEXTURE, PROF_GE_WAIT, PROF_IDLE, PROF_WAIT, PROF_SKIN, PROF_CLOTH, PROF_PACK, PROF_LOADING, PROF_PARTS };

/* what is counted in each step: characters whose vertices and normals were made, figures put into the GE's form and those that needed it twice,
 * waits for room in the GE's vertices and in its list, pictures that the GE got whole and that the display then showed, all 512 pages of the GS
 * memory looked through for uploads, pictures read back, empty entries of the effects' table */
enum { COUNT_SKINS, COUNT_NORMALS, COUNT_PACKS, COUNT_REPACKS, COUNT_FULL_VERTICES, COUNT_FULL_LIST, COUNT_SUBMITTED, COUNT_SWITCHED, COUNT_PAGES, COUNT_READBACKS,
       COUNT_EMPTY, PROF_COUNTS };
extern uint32_t prof_count[PROF_COUNTS]; /* since the start */

extern int prof_on;
extern int prof_idling;             /* the game waits for its next frame: also PROF_WAIT is PROF_IDLE */
enum { TEXTURES_SMALLER, TEXTURES_WHOLE, TEXTURES_TINY };
extern int prof_textures;           /* far ones smaller as always; not so; all are 8 x 8: what the GE's reading of them costs */
extern int prof_bias;               /* 1/16 of a size: more = smaller ones nearer */
extern int prof_hold_ge;            /* the GE gets its list only at the end: PROF_GE_WAIT is all of its time then */
typedef struct { uint32_t start, inner, sample; } ProfMark;
ProfMark prof_begin_(void);
uint32_t prof_end_(int part, ProfMark m); /* the microseconds since prof_begin */
static inline ProfMark prof_begin(void) { return prof_on ? prof_begin_() : (ProfMark){ 0, 0, 0 }; }
static inline uint32_t prof_end(int part, ProfMark m) { return prof_on && m.start ? prof_end_(part, m) : 0; }
void prof_flush(int part);
void prof_in(void);                 /* prof_begin and prof_end for the game's files, one in the other */
void prof_out(int part);
void prof_frame(void);              /* at the end of a frame, in the game's thread */
int prof_game_thread(void);
typedef struct { uint32_t part[PROF_PARTS], frames; } ProfSum; /* where a reader was the last time */
uint32_t prof_work(ProfSum *last, char *text, int size); /* a frame's average microseconds of work since then, all waiting left out; text: the largest parts */

void prof_record(int on);           /* begins with an empty list; the last 1024 frames are kept */
int prof_text(int (*put)(const char *text)); /* the list as text, see tools/psp_debug.py; stops the recording. put: 0 = go on */
void prof_save(void);               /* the same to logs/profile_<n>.csv, then the recording goes on */
