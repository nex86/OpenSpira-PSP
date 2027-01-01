/* The way of the map's objects (game/src/game/yi/port_map.c) to the renderer (src/gfx.c, src/gfx_vu1.c): each packet at once, instead of a DMA chain
 * for all of them that the renderer took apart again. */
#pragma once

void gfx_map_begin(void);
void gfx_map_matrix(const void *packet);                                /* a VIF packet of five quadwords: an object's place */
void gfx_map_tint(const float add[4], const float scale[4]);          /* for all colors of an object, if constants[1] is set */
void gfx_map_object(void *packet, unsigned int quadwords, const unsigned int constants[4]); /* the last one: float, how far the wind has moved it */
void gfx_map_end(void);

/* While a room loads: the packets in a shorter form (src/gfx_map_short.h) */
int gfx_map_pack_begin(void);                                           /* 0 = they stay as they are */
int gfx_map_pack(void *to, void *packet, int quadwords);                /* to: not behind the packet; returns its quadwords there */
void gfx_map_pack_end(void);
int gfx_map_little(void);                                               /* 1 = the memory is so little that time may be lost for it */

/* Distant parts of the map with fewer details (src/gfx_lod.h). The packets of the map's objects, a YiPacketNode each, side by side in cells: */
typedef struct {
    float x, y, z, r;               /* the ball around it */
    void *packet;
    unsigned int drawn;             /* w40 */
    unsigned short quadwords;
    unsigned char object, pass, near, unused[3]; /* near: h30 */
} __attribute__((aligned(32))) GfxMapPacket;
typedef struct {
    unsigned short first, count;    /* packets */
    unsigned short stack, stacks;   /* of the other forms */
    unsigned int drawn;
    unsigned char object, pass, lod, unused; /* lod: 0 = it has packets only, 1 = ground, 2 = with vegetation */
} GfxMapCell;                       /* in the order of passes and objects */
typedef struct {
    const GfxMapPacket *packets;
    const GfxMapCell *cells;
    const void *boxes;              /* 32 bytes for each cell, the first three floats: its middle */
    unsigned char *how, *still;     /* after gfx_lod_see. how: 0 = not in the picture, 1 = its packets, 2, 3 = gfx_lod_draw; still: 0 to 3, how much less the wind is */
    int cellCount;
} GfxMapLod;
extern GfxMapLod gfx_map_lod;

int gfx_lod_wanted(void);
int gfx_lod_is(const void *map, unsigned int key);  /* 1 = gfx_map_lod is that of this map, 0 = the map has none, -1 = it has to be made: */
GfxMapPacket *gfx_lod_packets(int count);           /* memory for all its packets, 0 = there is none */
int gfx_lod_make(const void *map, unsigned int key, const GfxMapPacket *packets, int count);
void gfx_lod_see(const void *matrix, const unsigned int constants[4], int first, int end); /* cells of an object that is where the map is */
void gfx_lod_draw(int cell);
void gfx_lod_drop(void);                            /* its memory is needed */
