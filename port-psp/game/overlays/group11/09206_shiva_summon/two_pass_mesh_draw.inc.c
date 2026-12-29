/* Shiva and the figures beside her in ice (battle effects 162 and 586), instead of the decomp's file with this name. There each triangle becomes two in a
 * packet: with the figure's textures in its light, and with the ice's texture, whose place comes from the normals. The mesh is the figure itself, and
 * the GE can do all of this with the vertices that the renderer has of it: port_ice in src/game/chr/port_figure.c. The original leaves out triangles
 * that touch the picture's edge.
 * The including file defines DRAW_TWO_PASS_MESH, TEXTURE_TABLE, GET_PROJECTION_MATRICES and LIGHT_MATRIX. */
#include "shared/draw/packet/gs_packet.h"
#include "vu0.h"
#include "shared/draw/vu0_overlay.h"
#include "ffx/oef2.h"
#include "ffx/mdc_model.h"

typedef float Vec[4] __attribute__((aligned(16)));
typedef Vec Matrix[4];

extern struct Oef2Hdr TEXTURE_TABLE;
extern void GET_PROJECTION_MATRICES(Matrix, Matrix);
extern void LIGHT_MATRIX(Matrix);
void port_ice(const MdcHdr *mesh, float (*screen)[4], float (*light)[4], float (*colors)[4], float (*turn)[4], u64 texture, s32 alpha, s32 iceAlpha, s32 front);

#include "shared/draw/mesh/textured_mesh_matrix.h"

/* winding: 1 = the front of the triangles, 0 = their back */
void DRAW_TWO_PASS_MESH(int unused, MdcHdr *mesh, Matrix model, Matrix normalMatrix, Matrix light, Matrix texture, int litAlpha, int secondAlpha, int winding)
{
    Matrix screen, camera, place, lighting, turned;

    GET_PROJECTION_MATRICES(screen, camera);
    LIGHT_MATRIX(lighting);
    multiply_matrix(place, camera, model);
    multiply_matrix(camera, screen, place);
    multiply_matrix(turned, lighting, normalMatrix);
    port_ice(mesh, camera, turned, light, texture, *(u64 *)op_oef2_a_get(&TEXTURE_TABLE, OEF2_TABLE_TEXTURES, 14), litAlpha, secondAlpha, winding == 1);
}
