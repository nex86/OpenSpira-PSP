/* The renderer's memory: how large its parts are on a PSP-1000 and on the others, and the one place that they come from. */
#pragma once
#include <stdint.h>

typedef struct {
    int commands;               /* words for the lists of two pictures (gfx_ge.c) */
    int vertices;               /* bytes for the vertices of two pictures (gfx_ge.c) */
    int ring, ringMost, rest;   /* decoded textures (gfx_mem.c): at least, at most, and what then has to stay free; ringMost = 0: always the least */
    int models;                 /* of all figures at once, in the C library's heap */
    int distant;                /* the map's distant form, 0 = there is none (gfx_lod.h) */
    int half;                   /* 1 = the scene's large textures are always half as wide and high, see mem_half() */
    int thin;                   /* 1 = of the GS memory's pictures only bits 24 to 31 are kept, see gfx_mem.c */
} Plan;
extern Plan plan;

/* For a test, before plan_init(): PLAN_* of what is as on a PSP-1000, -1 = by the model. The debug line small_gfx */
enum { PLAN_THIN = 1, PLAN_SIZES = 2, PLAN_VRAM = 4 }; /* PLAN_VRAM: the GE has 2 MB */
extern int plan_small;
void plan_init(void);

/* AGAIN: gfx_forget() drops what is in it, and it is made again when it is needed. STAYS: nobody could make it again */
enum { PLAN_STAYS, PLAN_AGAIN };
void *plan_memory(const char *name, int size, int kind); /* whole lines of the cache, never given back; ends the program if there is no room */
void plan_spoil(void); /* for a test, after gfx_forget(): the memory that can be made again has lost everything */
