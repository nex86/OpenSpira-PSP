/* Figures that the GE moves itself (gfx_skin.c) */
#pragma once
#include "gfx_model.h"

/* corners in the order in which they are drawn, for which the same few bones are enough */
typedef struct {
    uint8_t bones, size;            /* size: of a vertex */
    uint16_t corners;
    uint8_t bone[8];                /* of the skin's table */
    uint32_t type;                  /* the GE's vertex type */
    const uint8_t *vertices;
    const uint32_t *list;           /* PRIM commands */
    const uint16_t (*loose)[2];     /* corners at places that change, with the numbers of these: cloth */
    int looseCorners;
} SkinBatch;
/* One line of the cache. back: from the figure's place of rest to the bone, its columns; the box around the bone's vertices there, lo > hi: none */
typedef struct { float back[4][3]; int16_t lo[3], hi[3]; uint16_t number[2]; } __attribute__((aligned(64))) SkinBone; /* number: of the bone, and of the one that the figure hangs on, in the game's table */
typedef struct { float m[4][4]; } __attribute__((aligned(16))) SkinMatrix;
typedef struct { int16_t place[3]; uint16_t vertex; uint8_t bone[8], weight[8], bones; } __attribute__((aligned(4))) SkinPlace; /* weight: 128 is 1 */
typedef struct Skin {
    struct Skin *next;
    const SourceModel *key;         /* 0 = not valid any more */
    uint32_t used;                  /* frame */
    int cloth, form, bytes, bones, batches, runs, hanging, loose, room; /* hanging: vertices of the body that hold the cloth; room: bytes for each picture */
    const SkinBone *bone;
    const SkinBatch *batch;
    const SkinPlace *hold;
    const uint16_t *looseVertex;
    SkinMatrix *kept;               /* with cloth: the matrices and the box of the last figure, from skin_hold for skin_send */
    const Figure *keptFor;
    uint32_t keptFrame;
    FigureRun run[];                /* lo to hi - 1: its batches */
} Skin;

extern int skin_bytes, model_bytes; /* of all */
void drop_models(int most);
Skin *skin_of(const Figure *f, const void *file, int model, int cloth, int form); /* form: 1, 2 = simpler ones for far away */
void skin_forget(const void *from, const void *to);
void skin_move(Skin *s, const Figure *f, const void *bones);                    /* where the bones are now */
void skin_box(const Skin *s, const Figure *f, float *lo, float *hi);            /* these three: after skin_move */
void skin_hold(const Skin *s, const Figure *f);                                 /* moves the vertices that hold the cloth */
void skin_send(const Skin *s, const Figure *f);                                 /* what the GE needs for this picture */
void skin_draw(const Skin *s, const FigureRun *run);
void skin_drawn(void);
