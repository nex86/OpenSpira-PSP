/* The HD Remaster's movies as the PSP's games have theirs (PMF), made by ffxprep.exe (ffxprep/Pmf.cs): a header with the places of the pictures that need
 * no other, then packs of 2048 bytes, each with a part of one picture or with sound. Pictures go to the decoder in their packs. */
#pragma once
#include <stdint.h>

#define PMF_PACK 2048
#define PMF_SAMPLES 2048                /* of a frame of sound */
#define PMF_FRAME (1488 + 8)            /* the longest one, 256 kbit/s, with its head */

typedef uint8_t *(*PmfBytes)(uint32_t at, uint32_t bytes); /* a part of the file, valid until the next call; 0 = it cannot be read */

typedef struct {
    const uint8_t *keys;                /* in the header, 10 bytes each */
    uint32_t keyCount, begin, end;      /* places in the file */
    uint32_t video, sound;              /* the packs that are looked at next */
    uint32_t inside;                    /* so much of the sound's pack is taken, 0 = nothing was looked at */
} Pmf;

const char *pmf_open(Pmf *p, const uint8_t *header, uint32_t bytes, uint32_t fileBytes); /* 0 = good, else what is wrong */
uint8_t *pmf_picture(Pmf *p, PmfBytes get, int *begins); /* the next pack of a picture; begins: a new one. 0 = the end */
int pmf_sound(Pmf *p, PmfBytes get, uint8_t *frame);     /* the next frame with its head of 8 bytes: its length; 0 = the end */
uint32_t pmf_key(const Pmf *p, uint32_t picture);        /* the last picture up to this one that needs no other */
void pmf_seek_picture(Pmf *p, uint32_t key);
void pmf_seek_sound(Pmf *p, PmfBytes get, uint32_t frame);
