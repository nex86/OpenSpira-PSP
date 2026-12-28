/* The firmware's decoders for the converted movies: H.264 pictures (sceMpeg) and AAC sound (sceAudiocodec), both on the Media Engine. One thread
 * uses them at a time. */
#pragma once
#include <stdint.h>
#include "movie_mp4.h"

#define AVC_WIDTH 512                                   /* pixels from line to line in an output picture, 32 bits each */
#define AVC_BYTES (AVC_WIDTH * 272 * 4)

const char *avc_open(const Mp4 *m, uint8_t *memory);    /* memory: AVC_MEMORY bytes on a multiple of 4 MB. 0 = ready, else what does not work */
#define AVC_MEMORY 0x260000
void avc_close(void);

typedef uint8_t *(*AvcNext)(uint32_t *bytes, int *key); /* the next picture's data as in the file, which stay until the next call; 0 = no more */
int avc_picture(AvcNext next, uint8_t *out);            /* 1 = the next picture is in out (0: it is not wanted), 0 = none came, < 0 = an error */

int avc_jumps(void);                                    /* 1 = the next picture may be any that needs none before it (not as a program stream: some wait in it) */
int avc_again(int anew);                                /* after an error: the next picture comes with its parameters; anew: to a new decoder. 0 = ready */

int aac_open(int rate);                                 /* 0 = ready */
int aac_frame(const uint8_t *in, uint32_t bytes, int16_t *out); /* 1024 samples left and right into 4096 bytes on a multiple of 64; 0 = none came */
