/* The crystals around Shiva (battle effects 162 and 586), instead of the decomp's file with this name. There each triangle becomes three in a packet of
 * its own: the picture behind it, broken by the caller's texture coordinates; the crystal's texture; a reflection by the normals. The renderer draws the
 * first pass of all crystals, then the second and the third: gfx_crystals in src/gfx_vu1.c.
 * The including file defines DRAW_THREE_PASS_MESH, GET_VIEW, EFFECT, TEXTURES and MESH_EFFECT_TYPE. */
#include "vu0.h"
#include "three_pass_mesh_state.h"
#include "shared/draw/packet/gs_packet.h"
#include "ffx/oef2.h"
#include "gfx_figure.h"

typedef float Vec[4] __attribute__((aligned(16)));
typedef Vec Matrix[4];

extern void *GET_VIEW(int);
extern MESH_EFFECT_TYPE *EFFECT;
extern struct Oef2Hdr TEXTURES;

/* The callers draw their models in turn, with the same matrix and alphas: all of them with the first one */
void DRAW_THREE_PASS_MESH(void *mesh, Matrix matrix, Vec *externalUV, int alpha, int blend, int reflectionAlpha)
{
    static GfxCrystals c;
    Matrix view;
    MESH_EFFECT_TYPE *fx = EFFECT;
    int i;

    if (externalUV != fx->mesh.uv[0]) {
        return;
    }
    for (i = 0; i < GFX_CRYSTALS; i++) {
        c.mesh[i] = i ? op_oef2_a_get(&TEXTURES, OEF2_TABLE_MODELS, i) : mesh;
        c.place[i] = (const float (*)[4])fx->mesh.uv[i];
    }
    sceVu0UnitMatrix(c.turn);
    sceVu0RotMatrix(c.turn, c.turn, fx->mesh.rotation.vectors.reflection);
    sceVu0CopyMatrix(view, GET_VIEW(0));
    view[3][0] = view[3][1] = view[3][2] = 0;
    sceVu0MulMatrix(c.turn, c.turn, view);
    sceVu0CopyMatrix(c.screen, matrix);
    c.picture = SCE_GS_SET_TEX0(0x1A00, 8, SCE_GS_PSMCT16S, 9, 9, 1, 0, 0, 0, 0, 0, 0); /* the copy, as warp_grid.inc.c makes it */
    c.shine = *(u64 *)op_oef2_a_get(&TEXTURES, OEF2_TABLE_TEXTURES, 14);
    c.alpha = alpha, c.shineAlpha = reflectionAlpha;
    gfx_crystals(&c);
}
