/* The way of the game's effect models (game/src/game/op/port_model.c) to the renderer (src/gfx.c): the GE's vertices at once, instead of a GIF
 * packet that the renderer takes apart again. */
#pragma once

typedef struct { float u, v; unsigned int c; float x, y, z; } GfxVertex;
typedef struct {
    GfxVertex *out, *end;       /* the next vertex; end: from here on no face with 6 vertices has room */
    float uv[4];                /* u, v of 1 = the whole texture: scale, then add */
    float at[2];                /* of the screen on the GS's plane */
    int textured, fogged, alphaScale, alphaAdd, bright;
    unsigned int fogColor;
} GfxFaces;

int gfx_faces_perspective(void); /* the camera's depth is known: textures can be drawn with perspective. -1 = PRIM does not come from the tag */
/* The depth of what is drawn with perspective, z + perW / w, comes from the last room or figure. A screen without them says it itself, perW 0: the same for all
 * of it, however far away it is. (0, 0) = again the one from before */
void gfx_depth_of(float z, float perW);
/* space: x, y and z are x * w, y * w and w. color: of the first primitive's last vertex. Returns 0 if nothing is drawn with this state,
 * else there is room for GFX_MOST vertices: a face with 4 corners that was cut at 5 sides, as triangles */
#define GFX_MOST 21
int gfx_faces_begin(GfxFaces *f, unsigned long long tag, unsigned int color, int space);
void gfx_faces_end(const GfxFaces *f);
/* The same for lines, two vertices each, and for strips of <corners> vertices each; prim: the GS's PRIM. gfx_registers: n writes of the GS's registers,
 * each the value, two words, then the number and an unused one. gfx_far_textures: from now on they may come from their smaller copies, as far ones of a room */
enum { GFX_LINES = 2, GFX_STRIPS = 4 };
int gfx_batch_begin(GfxFaces *f, int kind, int corners, int prim, unsigned int color);
void gfx_registers(const unsigned int *writes, int n);
void gfx_far_textures(int on);
/* The middle colors of a texture's 16 x 16 parts, row by row, TEX0 as the game has it. Returns 0 if they are the same as at the last call with this <known> */
int gfx_texture_colors(unsigned long long tex0, unsigned int *known, unsigned int *colors);
extern int gfx_skip;
extern float gfx_depth_unit;      /* GS depth -> the GE's of this picture */

/* The effects' ordering tables (op_2B1E08.c) have 4156 entries, and a few of them get packets. Whoever puts one into an entry says so here. The other
 * entries stay as they are, a tag that leads to the next entry: nobody has to write them again or to read them. The end tags count as used. */
#define GFX_BUCKETS 0x103C
extern unsigned int gfx_buckets[(GFX_BUCKETS + 31) / 32]; /* a bit for each entry */
extern unsigned int gfx_table;                            /* the address of the first, or: */
#define GFX_NO_TABLE 0x80000000                           /* nobody has written them yet */
static inline void gfx_bucket_used(const void *bucket)
{
    unsigned int i = ((unsigned int)bucket - gfx_table) >> 4;

    gfx_buckets[i >> 5] |= 1u << (i & 31);
}

/* Faces in the ordering table: each is a DMA tag, the quadword (GFX_FACE, address of the settings, corners, 0) and two quadwords for each corner.
 * A model's faces share the settings. Never larger than the game's own packets: they lie in the same memory. */
#define GFX_FACE 0x4F534643
/* All faces of a group behind each other: the quadword (GFX_FACES, PRIM | corners << 16, faces, GFX_DEEP) and the corners as above. Their settings
 * are in the packet before them. */
#define GFX_FACES 0x4F534644
#define GFX_DEEP 1      /* the corners' distances differ by more than 2 %: textures need perspective */
#define GFX_ANY_DEPTH 2 /* they differ at all */
/* Quads of a 2D shape (op_shape_draw): the quadword (GFX_SHAPES, PRIM, quads, 0), two unused ones, and a GfxShape for each. CLAMP is 5 (the edge). */
#define GFX_SHAPES 0x4F534645
typedef struct {
    unsigned int tex0[2], alpha[2];
    float u, v, right, low;         /* of the corners, 1 = the whole texture */
    unsigned short at[4][2];        /* the corners, 1/16 */
    float z[4];                     /* as the GE's vertices have it: * gfx_depth_unit */
    unsigned int c, fog, sort, unused; /* sort: the last corner's z, 1/16; op_shape_draw looks for it there */
} GfxShape;
typedef struct {
    unsigned int prim;
    unsigned char reg[4];           /* 0 = none, its value is 0 then */
    unsigned int value[3][2];
    int scroll[2], space;           /* these three: for GFX_LINK. space: 1 = with perspective, 4 = u and v are 1/16 of a texel of 1024 and 2048 texels too
                                     * large, without scroll; the renderer adds 2 when it has seen them */
    unsigned int frame;
} GfxSettings;
typedef struct { float x, y, z, q; float u, v; unsigned int c; int fog; } GfxCorner;

/* Faces in the ordering table whose vertices the GE reads as the effects' models wrote them. In the table each is one quadword, a DMA tag that brings nothing,
 * as an empty entry is, but with GFX_LINK: the tag, the address of the next one, that of the vertices (GfxLinked), that of the settings. */
#define GFX_LINK 0x04000000
#define GFX_LINK_QUAD 0x01000000    /* 4 corners, otherwise 3 */
#define GFX_LINK_OPAQUE 0x02000000  /* the third corner's alpha was 128 or more */
#define GFX_IS_EMPTY(tag) (((tag) & 0x7C00FFFF) == 0x20000000)
#define GFX_IS_LINK(tag) (((tag) & 0x7C00FFFF) == (0x20000000 | GFX_LINK))
typedef struct { unsigned short u, v; unsigned int c; float x, y, z; } GfxLinked; /* u, v: 0x8000 more than in the model, the GE's have no sign */
/* How the renderer makes the colors for these settings, as far as it knows from the last time; 0 = it does not, the face has to be a GFX_FACE */
int gfx_links_known(const GfxSettings *s, GfxFaces *f);
void *gfx_links_room(int bytes);    /* whole lines of the cache, which live until the GE has drawn the picture; 0 = none left */
void gfx_links_written(const void *from, int bytes);
