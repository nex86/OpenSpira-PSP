/* The models of the game's characters as they lie in its files, for gfx_vu1.c and gfx_skin.c */
#pragma once
#include <stdint.h>

/* The game's structures, as in include/ffx/types_chr.h of the decomp. A model has tables of positions and normals, which the game skins anew for
 * each picture, and parts: their corners are numbers in both tables with texture coordinates. */
typedef struct { uint16_t position, normal; int16_t u, v; } SourceVertex; /* with bit 15 a number is the way back in the PS2's packet */
typedef struct { uint8_t flags, material, texture, b3; uint16_t count, h6; const uint8_t *data; } SourcePart; /* flags & 1: strips */
typedef struct { uint16_t bone, h2, positions, parts; const int16_t (*position)[3], (*normal)[3]; const SourcePart *part; uint16_t h14, normals; } SourceModel;
/* the start of ChrEnt. turned: 0 = the normals are those of the model, others: the game has skinned them, too, which it does seldom; a new number each time */
typedef struct { const SourceModel *model; const float (*normals)[4], (*positions)[4]; uint32_t wC, w10; float alpha; int8_t hidden; int turned; } Figure;

/* The corners of a part: blocks of strips with the offset of the vertices at 1, the number of strips at 2, that of the vertices at 3 and from 4 on
 * each strip's length; the block's quadwords at 0. Or single triangles: only their vertices. */
typedef struct { const uint8_t *next; int left, strips; const SourceVertex *vertex; int count, lengths; const uint8_t *length; } Block;

static inline Block blocks(const SourcePart *part)
{
    return (Block){ .next = part->data, .left = part->flags & 1 ? part->count : part->count != 0, .strips = part->flags & 1, .count = part->count, .lengths = 1 };
}

static inline int next_block(Block *b)
{
    if (b->left-- <= 0) {
        return 0;
    }
    b->vertex = (const SourceVertex *)b->next;
    if (b->strips) {
        b->vertex = (const SourceVertex *)(b->next + b->next[1]);
        b->lengths = b->next[2], b->count = b->next[3], b->length = b->next + 4;
        b->next += b->next[0] * 16;
    }
    return 1;
}

static inline unsigned number(const SourceVertex *v, int normal) /* in the table */
{
    for (;;) {
        unsigned q = normal ? v->normal : v->position;

        if (!(q & 0x8000)) {
            return q;
        }
        v -= ((q & 0x7FFF) + normal) / 3; /* 3 quadwords for each vertex: texture coordinates, normal, position */
    }
}

/* What the port makes of parts that only differ in being strips or not */
typedef struct { uint8_t flags, material, texture, reach; uint16_t lo, hi; const uint32_t *list; } FigureRun; /* it has the vertices lo to hi - 1 */

/* reach: how large a texture must be that has all places of the run, as TW | TH << 4; 15 = also places before its begin. Such a run needs no texture that
 * repeats; else the GE's filter would bring the other side of the texture into a face that ends at its border. */
static inline int reach_of(int place)
{
    int k = 0;

    while (k < 15 && (place < 0 || place > 16 << k)) {
        k++;
    }
    return k;
}

static inline void run_reaches(FigureRun *r, int u, int v)
{
    const int a = reach_of(u), b = reach_of(v);

    r->reach = ((r->reach & 15) > a ? r->reach & 15 : a) | (r->reach >> 4 > b ? r->reach >> 4 : b) << 4;
}
