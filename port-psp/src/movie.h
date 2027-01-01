/* The disc's movies: the picture decoder in the place of the PS2's IPU (movie_ipu.c) and the player behind the game's movie
 * functions (movie.c). Format: docs/FFX_IPU_FORMAT.md. */
#pragma once
#include <stdint.h>

/* --- movie_ipu.c. A picture is three 8-bit planes one after the other, Y then Cb and Cr with half the width and height, each in the
 * GE's order for textures (blocks of 16 bytes x 8 rows), so that the GE reads what the decoder writes. */
#define IPU_PICTURE_BYTES(w, h) ((w) * (h) * 3 / 2)     /* w, h: pixels; w a multiple of 32, h of 16 */
void ipu_init(void);                                    /* in the thread that decodes: tables, VFPU constants */
void ipu_matrices(const uint8_t *intra, const uint8_t *inter);  /* 64 bytes each, row by row */
int ipu_picture(const uint8_t *chunk, const uint8_t *reference, uint8_t *out); /* a movie file's chunk; 0 = done. reference: the last intra picture */

/* the IPU's command IDEC with the quantiser 1 at the start, for the movies on textures: only intra macroblocks. out: the planes as above,
 * or 16 x 16 tiles of colors (alpha 0x80, with 16 bits 0). pos goes behind the picture, on its start code; the command FDEC adds the bits
 * that it skips. */
enum { IPU_RGB32, IPU_RGB16, IPU_PLANES };
typedef struct { const uint8_t *data; uint32_t bytes, control /* IPU_CTRL */, pos /* bits */; } IpuStream;
int ipu_mixed(const uint8_t *luma, int width, int height);   /* the picture's even and odd lines are of two moments */
int ipu_tiles(IpuStream *s, int width, int height, int format, void *out); /* 0 = done */
uint32_t ipu_next(const IpuStream *s);      /* the pos behind the start code after the picture at pos, without decoding it */

/* YCbCr -> RGB of the IPU: 9-bit fractions as in the EE User's Manual: 1.164, 1.594, 0.391, 0.813, 2.016 */
enum { IPU_Y = 0x95, IPU_RCR = 0xCC, IPU_GCB = 0x32, IPU_GCR = 0x68, IPU_BCB = 0x102 }; /* / 128 */

/* --- movie.c, for the game's movie files (game/patches.py). Pictures have the number that the game counts. The stream's sound is
 * 48 kHz stereo in blocks of blockBytes, one for four pictures; it gives the time. */
void movie_memory(uint8_t *start, uint8_t *end, int width, int height, int blockBytes); /* for sound and pictures, which it forgets */
void movie_start(const uint8_t *intra, const uint8_t *inter); /* a movie from its first picture; the matrices stay in use */
void movie_show(int number);                /* the picture to show from now on */
int movie_picture(int number, const uint8_t *chunk); /* decoded in the background, in the order of the numbers. 0 = no room now */
void movie_release(const uint8_t *start, int size); /* the chunks there are about to be overwritten */
int movie_due(int number);                  /* 1 = its time has come; the clock runs from the first call on */
void movie_stop(void);                      /* sound and clock, until movie_due is called again */
void movie_pause(int on);                   /* the whole game stands still, see launcher.h */
void movie_close(void);                     /* the game's memory is not used any more */
void movie_draw(void);                      /* the newest picture that is ready, into the frame of the GE */
void movie_tiles(IpuStream *s, const uint8_t *intra, int width, int height, int format, void *out); /* ipu_tiles, waits for it */
void movie_background(const IpuStream *chunk, int number, const uint8_t *intra, int width, int height, uint8_t *planes); /* planes: for two pictures */
void movie_background_end(void);
void movie_draw_planes(const uint8_t *planes, int width, int height, int how); /* how: PLANES_... */

/* --- movie_file.c: the movies that ffxprep.exe converted. movie.c passes on what the game asks of it while one plays */
extern int movie_file_original;             /* config/debug.cfg: the disc's own movies and nothing else */
extern int movie_file_small;                /* config/debug.cfg: as on a PSP-1000 */
extern int movie_file_set;                  /* the player's choice: 0 = the disc's own (IPU), 1 = the HD Remaster's (MP4) */
int movie_file_count(int disc);             /* HD movies on the memory stick; disc: region.h */
int movie_file_begin(int movie, uint32_t sector); /* number of the game, the place of the disc's; 1 = the HD Remaster's plays instead */
int movie_file_on(void);
int movie_file_again(void);                 /* 1 = the firmware could not decode it: the disc's was chosen */
int movie_file_pictures(void);              /* as the game counts them: 25 a second, 30 on the USA and International discs */
int movie_file_width(int number);           /* of the disc's picture */
int movie_file_wide(void);                  /* 1 = 16:9, made of the whole width of the disc's 4:3 picture and the middle of its height */
const uint8_t *movie_file_camera(int number); /* 48 bytes, 0 = it has none */
void movie_file_memory(uint8_t *start, uint8_t *end);
int movie_file_ready(void);
void movie_file_halt(void);
void movie_file_start(void);
void movie_file_wait(void);                 /* for the first picture and the beginning of the sound */
void movie_file_time(int now);              /* samples */
void movie_file_draw(void);
void movie_file_end(void);
void movie_file_power(int on);              /* 0 before standby, 1 after it */
int16_t *movie_sound_place(void);           /* the next block's */
void movie_sound_done(void);

int movie_audio_room(void);                 /* the next block can be taken */
void movie_audio_block(const int16_t *block, int number); /* units of 256 samples left, 256 right */
void movie_audio_volume(int volume);        /* 0..0x7F */

/* for the sound module's output: the movie's sound, 48 kHz, left and right; silence where there is none yet. 0 = no movie plays, nothing written.
 * The pictures follow what is read here. They count with two buffers of delay: the one that plays and the one just written. */
int movie_audio_read(int16_t *stereo, int frames);
