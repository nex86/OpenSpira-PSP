/* Shared by gfx.c (packets, GS registers, screen primitives), gfx_ge.c (the PSP's graphics engine), gfx_mem.c (GS memory, textures) and
 * gfx_vu1.c (figures, maps). */
#pragma once
#include "gfx.h"
#include "host.h"
#include "pace.h"
#include "profile.h"
#include <pspgu.h>
#include <stdint.h>

/* GS register numbers; reg[] keeps the last value of each */
enum { R_PRIM, R_RGBAQ, R_ST, R_UV, R_XYZF2, R_XYZ2, R_TEX0, R_TEX0_2, R_CLAMP, R_CLAMP_2, R_FOG, R_XYZF3 = 0x0C, R_XYZ3, R_TEX1 = 0x14,
       R_TEX2 = 0x16, R_XYOFFSET = 0x18, R_PRMODECONT = 0x1A, R_PRMODE, R_TEXCLUT, R_SCANMSK = 0x22, R_MIPTBP1 = 0x34, R_MIPTBP2 = 0x36,
       R_TEXA = 0x3B, R_FOGCOL = 0x3D, R_TEXFLUSH = 0x3F, R_SCISSOR, R_ALPHA = 0x42, R_DIMX = 0x44, R_DTHE, R_COLCLAMP, R_TEST, R_PABE = 0x49,
       R_FBA, R_FRAME = 0x4C, R_ZBUF = 0x4E, R_BITBLTBUF = 0x50, R_TRXPOS, R_TRXREG, R_TRXDIR };
extern uint64_t gs[0x64];
extern uint32_t gs_version;      /* changes with each register that a drawing depends on, and with new texture data */
extern uint32_t gs_textures;     /* how many of these changes were only TEX0, CLAMP, TEX1, the colors and new textures */
extern uint32_t gs_blends;       /* and how many only ALPHA */
#define BITS(v, at, n) ((unsigned)((v) >> (at)) & ((1u << (n)) - 1))

enum { CT32 = 0x00, CT24 = 0x01, CT16 = 0x02, CT16S = 0x0A, T8 = 0x13, T4 = 0x14, T8H = 0x1B, T4HL = 0x24, T4HH = 0x2C, Z32 = 0x30, Z24, Z16, Z16S = 0x3A };

/* picture: 512 x 416 GS pixels fill the screen. The game's cameras are wider by the same factor (WIDE_VIEW, game/patches.py), so that only menus
 * and other flat pictures are stretched. */
#define SCREEN_W 480
#define SCREEN_H 272
#define SCALE_Y (272.0f / 416.0f)
#define SCALE_X (480.0f / 512.0f)

/* a texture as the GE reads it */
typedef struct __attribute__((aligned(64))) Texture {
    uint32_t form;          /* PSM, and TEXA if its pixels depend on it. Not the place: the same pixels often lie at another one in the next frame */
    uint32_t region;        /* the first pixel in the GS's buffer and the size: x | y << 10 | log2 w << 20 | log2 h << 24 */
    uint32_t version;       /* made from the numbers of its blocks */
    uint32_t used, shown;   /* frame; a bit for each of the 32 up to that one: was it used? */
    uint32_t serial;        /* another one for each new texture, 0 = forgotten */
    uint8_t *data;
    uint32_t *clut;         /* 16 or 256 colors, 0 = direct color */
    uint8_t *small;         /* the first of the smaller copies */
    int16_t w, h, stride;   /* of what is at data: powers of two, pixels */
    int16_t needW, needH;   /* so much of it can be drawn (region clamp), the rest is not there */
    int16_t alpha;          /* the alpha of all its pixels (0x80 = 1), -1 = it is in the pixels */
    uint8_t format;         /* GU_PSM_* */
    uint8_t picture;        /* a picture that was drawn: 1 = coordinates need the screen's scale, 2 = a small one */
    uint8_t room, levels;   /* for so many smaller copies there is room; so many are there */
    uint8_t half;           /* 1 = data is half as wide and high as the game's texture, which needW, needH, left, top belong to; ge_uv knows it */
    int16_t left, top;      /* region clamp: the pixel of the coordinate 0, else 0 */
    int16_t chain;          /* of s_hash in gfx_mem.c */
    uint32_t *number;       /* those of its blocks, behind the data; 0 = its edges lie within blocks */
    uint32_t size;          /* bytes at data, with the numbers */
    uint32_t made;          /* frame: since then the pixels are the same */
} Texture;

/* ---- gfx_mem.c */
extern uint32_t gfx_sends;                              /* grows with each packet of the game: until the next one, nothing else has run */
void mem_init(void);
void mem_forget(void);
extern int ge_solid;                                    /* for ge_state: the texture lies on something in the scene, it is no part of a flat picture */
void mem_transfer_start(void);                          /* TRXDIR was written */
void mem_transfer(const void *data, int quadwords);     /* host -> GS */
int mem_map_colors(const uint32_t *packet);             /* the same for all palettes of the map; 0 = it is not that packet */
void mem_store(const uint64_t *regs, void *destination);
void mem_drawn(int base, int width, int w, int h, int alpha, const uint32_t *from, int stride); /* a small picture that the GE has drawn */
const Texture *mem_texture(uint64_t tex0, uint64_t clamp); /* tex0: from gs_tex0 */
typedef struct { const void *data, *clut; uint32_t serial, turn; int levels; } TextureNow; /* the same numbers = the GE's commands for it are the same */
void mem_texture_now(uint64_t tex0, uint64_t clamp, TextureNow *n);
extern uint32_t mem_gone;
uint64_t gs_tex0(int ctx);
uint32_t mem_changes(void);                             /* grows with each change */
uint32_t mem_page_changed(int page);                    /* mem_changes() after the last one in 8 KB */
uint32_t mem_page_state(int page);                      /* the same number = the same data */
void mem_colors(uint32_t *out16, uint64_t tex0);        /* the 16 colors of a 4-bit texture */
uint32_t mem_version(uint64_t tex0, int x, int y, int w, int h); /* the same number = the same pixels as before */
void mem_texels(uint64_t tex0, int x, int y, int w, int h); /* before the pixels of this part are read with: */
int mem_texel4(uint64_t tex0, int x, int y);

/* ---- text.c */
typedef struct { int16_t x, y, w, h, u, v; int set; uint32_t color; } TextSprite; /* the PSP's pixels; set: of palettes, -1 = any */
int text_sprite(TextSprite *t, uint64_t tex0, int edge, int x0, int y0, int x1, int y1, int u, int v, uint32_t color); /* 1/16 */
#define TEXT_MEMORY (512 * 16 * 16 / 2)
void text_memory(void *at); /* once, before the first letter */
void text_forget(void);     /* all letters are made again, see gfx_forget() */
const Texture *text_texture(int set);
void text_own_begin(void);
int text_own(const uint8_t *font, int n, int w, int *u, int *v);  /* a letter of 17 / 24 of its width and 12 rows, in white in the set -1 */
void mem_other_16(int psm, int other, int *x, int *y);  /* where the other 16-bit format has the same pixel */

/* ---- gfx_ge.c: the GE's list. The commands are numbers of the hardware */
enum { G_VADDR = 0x01, G_IADDR, G_PRIM = 0x04, G_CALL = 0x0A, G_RETURN, G_END, G_FINISH = 0x0F, G_BASE, G_VTYPE = 0x12, G_LIGHTING = 0x17, G_LIGHT, G_CLIP = 0x1C, G_CULL,
       G_TEXTURE, G_FOG, G_DITHER, G_BLEND, G_ALPHA_TEST, G_DEPTH_TEST, G_STENCIL_TEST, G_BONE = 0x2A, G_BONE_DATA, G_MORPH, G_WORLD = 0x3A, G_VIEW = 0x3C, G_PROJECTION = 0x3E, G_TEXTURE_MATRIX = 0x40, G_DEPTH_SIZE = 0x44, G_TEXTURE_SCALE = 0x48,
       G_TEXTURE_OFFSET = 0x4A, G_MATERIAL = 0x55, G_MATERIAL_ALPHA = 0x58, G_AMBIENT = 0x5C, G_LIGHT_POSITION = 0x63, G_LIGHT_COLOR = 0x90, G_FRONT = 0x9B,
       G_FRAME, G_FRAME_WIDTH, G_TEXTURE_AT = 0xA0, G_TEXTURE_WIDTH = 0xA8, G_CLUT = 0xB0, G_COPY_FROM = 0xB2, G_COPY_TO = 0xB4, G_TEXTURE_SIZE = 0xB8,
       G_TEXTURE_FROM = 0xC0, G_TEXTURE_LEVEL = 0xC8, G_TEXTURE_MODE = 0xC2, G_TEXTURE_FORMAT, G_CLUT_LOAD, G_CLUT_FORMAT, G_TEXTURE_FILTER, G_TEXTURE_WRAP, G_TEXTURE_FUNC = 0xC9, G_TEXTURE_FLUSH = 0xCB,
       G_TEXTURE_SYNC, G_FOG_END, G_FOG_SLOPE, G_FOG_COLOR, G_FRAME_FORMAT = 0xD2, G_SCISSOR = 0xD4, G_ALPHA_FUNC = 0xDB, G_STENCIL_FUNC, G_STENCIL_OP,
       G_DEPTH_FUNC, G_BLEND_FUNC, G_DITHER_MATRIX = 0xE2, G_DEPTH_MASK = 0xE7, G_MASK, G_MASK_ALPHA, G_COPY, G_COPY_FROM_AT, G_COPY_TO_AT,
       G_COPY_SIZE = 0xEE };
extern uint32_t *ge_at, ge_now[256]; /* the list's end; what the GE has, to send changes only */
/* the GE reads the memory, not the CPU's cache: writes back what is in there. As sceKernelDcacheWritebackRange, without a system call */
static inline void cache_out(const void *from, uint32_t size)
{
    uint32_t at = (uint32_t)from & ~63, end = (uint32_t)from + size;

    for (; at < end; at += 64)
        __asm__ volatile("cache 0x1a, 0(%0)" : : "r"(at) : "memory");
    __asm__ volatile("sync" : : : "memory");
}
static inline void ge_put(int command, uint32_t v) { *ge_at++ = (uint32_t)command << 24 | (v & 0xFFFFFF); }
static inline int ge_set(int command, uint32_t v)
{
    v &= 0xFFFFFF;
    if (ge_now[command] == v) {
        return 0;
    }
    ge_now[command] = v;
    ge_put(command, v);
    return 1;
}
static inline void ge_setf(int command, float f)
{
    union { float f; uint32_t u; } v = { f };

    ge_set(command, v.u >> 8);
}
/* vertices of 2D drawings: GS pixels -> pixels, or in view space */
#define V_FLAT (GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D)
#define V_SPACE (GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_3D)
#ifdef EDGE_CHECK /* gfx_edge_check.h */
#define EDGE_MARK(kind) ge_put(0, (kind) ? 0xED0000 | (kind) : 0) /* a NOP with a number: what follows would have been left out */
void edge_missing(int kind, const float (*v)[3], float near, int side, uint32_t at);
void edge_report(void);
void edge_depth(void);
float edge_area(const float (*v)[3], float wide, float high, float near);
#define EDGE_NOW (ge_frame % 6 == 0) /* the others are drawn without a look */
extern int edge_rejected;      /* the packet that the map gives now would have been left out */
#endif
void ge_init(void);
void ge_draw(int prim, uint32_t type, int size, int count, const void *vertices, const uint16_t *index); /* size: of a vertex */
void ge_draw_list(uint32_t type, const void *vertices, const uint32_t *list);
void ge_call(const uint32_t *list); /* without BASE in it */
void ge_reserve(int bytes);
int ge_most(void);
void *ge_vertices(int bytes);
void *ge_lines(int bytes);
void ge_vertices_end(const void *first, const void *end);
void ge_kick(void);
void ge_sync(void);
void ge_wait(void);            /* as ge_sync, but what ge_vertices has given away stays */
int ge_reads(uint32_t frame);
int ge_goes_on(void);          /* the picture is complete, and the GE still draws it */
void ge_third(uint32_t place); /* room for a third picture */
void ge_view(const ScePspFMatrix4 *m, uint32_t key);
void ge_flat(void); /* a projection for x and y in pixels of the screen, z as V_FLAT has it */
/* GS depth = zScale + zOffset / w; view space: (x - offset) * w, (y - offset) * w, w. map: what is nearer than the depth's scale is cut off */
void ge_projection(int map, float zScale, float zOffset);
extern float gfx_depth_unit;  /* GS depth -> the GE's, for vertices that are on the screen already; more than 65535 is 65535 for the GE */
void ge_depth_next(void);     /* a new picture: what is its scale of depth? */
/* GE state from the GS registers; ctx 0/1, prim: PRIM register bits. returns the passes: 0 = nothing to draw, 2 = draw again after ge_second_pass() */
int ge_state(int ctx, int prim);
/* small pictures (gfx_ge.c): the drawing goes to one; as often after its passes its vertices come once more, each time after ge_alpha_pass(); one has to go to mem_drawn() */
int ge_columns(void *vertices); /* a sprite without a texture as columns, at most GE_COLUMNS of them. Returns the number of vertices */
#define GE_COLUMNS 16
extern int ge_small, ge_alphaPasses, ge_sideWaits;
void ge_small_space(void);
void ge_alpha_pass(int k);
void ge_target(uint64_t frame);     /* FRAME changes */
void ge_sides_out(int lo, int hi);  /* the blocks are read from the GS memory */
int ge_map(int prim);
int ge_map_stays(void);
void ge_drawn(void);
void *ge_vertices_late(int bytes); /* for vertices that are drawn later in this picture: whole lines of the cache; 0 = no room */
void ge_late_over(void); /* a new picture: none of these are needed any more */
void ge_second_pass(void);
/* A state that ge_state has made, with the scale of the texture's coordinates: to come back to it while only textures, blending and PRIM change in between */
typedef struct {
    const void *of;         /* whose it is */
    uint32_t stamp, others; /* 0 = none */
    const Texture *t;
    float uv[4];
    int prim;
    int16_t scale;
    uint8_t add, bright, fogged, load, textures, colors, count; /* of the commands: for the texture's place, up to those for its colors, all */
    uint32_t command[21];
} __attribute__((aligned(64))) GeMade;
void ge_remember(GeMade *m, const void *of);
int ge_again(const GeMade *m, const void *of);
void ge_forget_state(void);
void ge_next_whole(void);
extern const Texture *ge_text;                          /* for ge_state: the characters of text.c instead of TEX0, 0 = no */
extern int ge_islands;                                  /* the same for a figure: its texture has its parts as islands, gfx_small.h */
extern int ge_distant;                                  /* for ge_state: a drawing of the scene, far textures may be smaller */
extern const Texture *ge_texture;                       /* the one that ge_state set, 0 = none */
extern float ge_uv[4];                                  /* texel -> GE texel: scale u, v, offset u, v */
extern int ge_fogged;
extern int ge_alpha;                                    /* for ge_state: the source alpha of the drawing, where a 16-bit picture gets it */
extern int ge_alphaScale, ge_alphaAdd;                  /* the texture's part of the vertices' alpha: * scale / 256 + add */
extern int ge_bright;                                   /* alpha above 0x80 makes the color brighter */
extern uint32_t ge_frame, ge_vertexPeak, ge_listPeak, ge_full; /* the highest fill (bytes, words); how often a buffer was full */
extern uint32_t ge_round;                               /* grows when the memory of ge_vertices is used again */
const Texture *ge_picture(uint64_t tex0, float *at);
void ge_picture_end(int lo, int hi);
int ge_picture_read(int base, int width, int psm, int x0, int y0, int w, int h, uint8_t *out);
void ge_depth_read(int x0, int y0, int w, int h, uint8_t *out);
void ge_show(int block);
void ge_show_nothing(void);                             /* the frame has no picture */
void ge_show_next(void);                                /* the display changes to the complete picture at the next blank */
void ge_guest(int begin);
__attribute__((cold)) void gfx_note(const char *what, uint32_t value);

/* ---- gfx.c */
void ge_flush(void);                                    /* draws the collected screen primitives */
void gfx_run_header(const uint32_t *tag, int quadwords);
void gs_map(uint64_t first, uint64_t last, uint64_t clamp);
void gs_map_alpha(uint32_t v);
void gs_write(int r, uint64_t v);                       /* a register, as from a packet */

/* ---- gfx_vu1.c */
void vu1_program(int at, const uint32_t *code, int instructions);
void vu1_call(int address);     /* MSCAL */
void vu1_continue(void);        /* MSCNT */
int vu1_static_batch(uint32_t *packet, int words, int *batches); /* UNPACK of a map batch's header: draws it from the packet itself */
#define MAP_SHORT 0x5D          /* a batch in the form of gfx_map_short.h; no code of the VIF */
int vu1_short_batch(const uint32_t *batch);            /* the same for one of these; returns its words */
int vu1_node(uint32_t *packet, int quadwords);          /* a whole packet of the map */
extern int vu1_waits, vu1_changed;
void vu1_late(void);
#define VU1_LISTS (684 << 10)
void vu1_lists(void *memory);
void vu1_forget(void);
extern uint32_t vu1_mem[1024][4];
extern int vu1_top;             /* of the running program, in quadwords */
extern float vu1_depth[2];      /* of the camera drawn last: depth = [0] + [1] / w */

/* -DGFX_TRACE=<frame>: writes the packets of one frame to gfx.txt */
#ifdef GFX_TRACE
#include <stdio.h>
extern FILE *gfx_trace;
#define TRACE(...) do { if (gfx_trace) fprintf(gfx_trace, __VA_ARGS__); } while (0)
#else
#define TRACE(...) do { } while (0)
#endif
