/* The firmware's decoders for the HD movies: H.264 pictures (sceMpeg) and AAC or ATRAC3plus sound (sceAudiocodec), both on the Media Engine. One thread
 * uses them at a time. */
#pragma once
#include <stdint.h>
#include "movie_mp4.h"

#define AVC_WIDTH 512                                   /* pixels from line to line in an output picture, 32 bits each; small: 16 bits (5650) */
#define AVC_BYTES(small) (AVC_WIDTH * 272 * ((small) ? 2 : 4))

/* 0 = ready, else what does not work. small: the pictures go to the decoder as those of the PSP's games (PMF), which needs less memory.
 * memory: AVC_MEMORY bytes on a multiple of 4 MB; small: AVC_SMALL bytes on a multiple of 64 */
const char *avc_open(const Mp4 *m, uint8_t *memory, int small);
#define AVC_MEMORY 0x260000
#define AVC_SMALL 0x58000
void avc_close(void);

typedef uint8_t *(*AvcNext)(uint32_t *bytes, int *key); /* the next picture's data as in the file, which stay until the next call; 0 = no more */
                                                       /* (Mp4.prefix 0: the next pack of a PMF, key = a picture begins in it) */
int avc_picture(AvcNext next, uint8_t *out);            /* 1 = the next picture is in out (0: it is not wanted), 0 = none came, < 0 = an error */

int avc_holds(void);                                    /* 1 = it still needs the last picture's data, of which it has taken only a part (a program stream) */
void avc_moved(uint32_t bytes);                         /* they lie so much earlier now */
int avc_jumps(void);                                    /* 1 = the next picture may be any that needs none before it (not as a program stream: some wait in it) */
int avc_again(int anew);                                /* after an error: the next picture comes with its parameters; anew: to a new decoder. 0 = ready */

int aac_open(int rate);                                 /* 0 = ready */
int at3_open(const uint8_t *frame);                     /* ATRAC3plus; frame: one with its head of 8 bytes */
int at3_frame(const uint8_t *in, uint32_t bytes, int16_t *out); /* such a frame; 2048 samples left and right into 8192 bytes on a multiple of 64 */
int aac_frame(const uint8_t *in, uint32_t bytes, int16_t *out); /* 1024 samples left and right into 4096 bytes on a multiple of 64; 0 = none came */
