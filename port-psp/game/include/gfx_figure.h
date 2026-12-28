/* The way of the game's characters (game/src/game/chr/port_figure.c) to the renderer (src/gfx_vu1.c): a whole model at once, instead of the packets
 * for VU1 that the renderer took apart again. */
#pragma once

enum { FIGURE_TEXTURED = 1, FIGURE_BOTH_SIDES = 2, FIGURE_REFLECTS = 4, FIGURE_FOG = 8, FIGURE_SHADOW = 16, FIGURE_SHADOW_TEXTURED = 32,
       FIGURE_SHADOW_HALF = 64 }; /* half: only each second line of the picture */
typedef struct {
    float screen[4][4], shadow[4][4];   /* model -> the GS's screen; the same for its shadow on the ground */
    float light[4][4];                  /* the directions of three lights in the model's space are its columns */
    const float (*colors)[4];           /* of these lights, and what is there without them */
    float shade[3], alpha;              /* times the material's color; 0..128 */
    const void *figure;                 /* ChrEnt */
    const unsigned int *materials;      /* addresses, the bytes 4 to 6 are the color */
    const void *textures;               /* ChrTextureInfo[] */
    unsigned int how, shadowColor;
    const void *file, *bones;           /* ChrHdr, ChrSlot[] */
    int model, cloth, moves, form;      /* which one of the file; the game moves its cloth; moves: the GE moves the rest (gfx_skin); form: gfx_figure_form */
} __attribute__((aligned(16))) GfxFigure;

/* A figure in ice (port_ice): first as usual in its light, then its normals, turned, are the places in a texture, whose colors are added */
typedef struct {
    float turn[4][4];
    unsigned long long texture;         /* TEX0 */
    float alpha;                        /* 0..128; that of the first drawing is in GfxFigure */
    int front;                          /* 1 = the front of the triangles, 0 = the back */
} __attribute__((aligned(16))) GfxIce;
void gfx_figure_ice(const GfxFigure *g, const GfxIce *ice);
/* The crystals around it (game/overlays/draw_three_pass_mesh.inc.c) */
#define GFX_CRYSTALS 20
typedef struct {
    float screen[4][4], turn[4][4];     /* model -> the GS's screen; normals -> the places in the reflection */
    const void *mesh[GFX_CRYSTALS];
    const float (*place[GFX_CRYSTALS])[4]; /* of each corner in the picture that shines through */
    unsigned long long picture, shine;  /* TEX0 */
    int alpha, shineAlpha;              /* 0..128 */
} __attribute__((aligned(16))) GfxCrystals;
void gfx_crystals(const GfxCrystals *c);
int gfx_figure_hidden(const void *figure, const void *screen); /* the picture shows nothing of it there */
void gfx_figure(const GfxFigure *g);
int gfx_skin(const void *figure, const void *file, int model, const void *bones, int cloth, int form); /* 0 = the game has to make this picture's vertices, others: only the loose ones of cloth */
int gfx_figure_shines(const void *figure);
float gfx_figure_size(const void *figure);
int gfx_figure_form(const void *figure, float pixels, int was); /* 1, 2: with fewer details */
float gfx_sight_figures(void);               /* from there on nothing is drawn */
float gfx_small_figures(void);               /* pixels: smaller ones are left out */
float gfx_stiff_figures(void);               /* pixels: the cloth of smaller ones does not move */
void gfx_upload(unsigned long long to, unsigned long long place, unsigned long long size, const void *data, int quadwords); /* BITBLTBUF, TRXPOS, TRXREG */
extern int gfx_skip;
