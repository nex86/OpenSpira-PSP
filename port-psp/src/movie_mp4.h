/* The index of an MP4 file as ffxprep.exe makes it: one track of H.264 pictures in the order in which they are shown, one of AAC sound. Reads
 * the file's box "moov" where it lies in the memory, nothing is copied. */
#pragma once
#include <stdint.h>

typedef struct {
    uint32_t count;                     /* pictures, or frames of 1024 samples */
    uint32_t rate, step;                /* a picture or frame lasts step / rate seconds */
    uint32_t next;                      /* number of the one that mp4_next gives */
    const uint8_t *sizes, *chunks, *groups, *keys;
    uint32_t oneSize, chunkCount, groupCount, keyCount;
    uint32_t chunk, group, inChunk;     /* where next lies: numbers of its chunk, its group of chunks, and how many of the chunk come before it */
    uint64_t at;
    int wide;                           /* the chunks have 64-bit places */
} Mp4Track;

typedef struct {
    Mp4Track video, sound;              /* count 0: there is none */
    int width, height, prefix;          /* prefix: bytes of the length before each unit of a picture */
    const uint8_t *sps, *pps;
    int spsBytes, ppsBytes;
    int channels, delay;                /* delay: samples before the first that is to be heard */
} Mp4;

const char *mp4_open(Mp4 *m, const uint8_t *moov, uint32_t bytes); /* moov: the content of the box. 0 = good, else what is wrong */
int mp4_next(Mp4Track *t, uint64_t *at, uint32_t *bytes);           /* the place of the next one in the file; 0 = the end */
void mp4_seek(Mp4Track *t, uint32_t number);
uint32_t mp4_key(const Mp4Track *t, uint32_t number);               /* the last picture up to this one that needs no other */
