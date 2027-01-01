/* Built with FIGURE_CHECK=1, and "figures 1" and "heap" in config/debug.cfg: are the figures in the small memory (port_memory.c) the same as in the
 * original's? Each motion runs in both forms (port_motion.c), and the vertices that are made when the CPU asks for them are compared with those that
 * Ch_ModelCreatePacket had made at the start. The report "heap" has the numbers. */
#include "common.h"
#ifdef FIGURE_CHECK
#include "ffx/chr_cmd.h"
#include "ffx/atel_chr_cmd.h"
#include "ffx/atel_actor_table.h"
#include "ffx/globals.h"
#include "ffx/port_memory.h"

enum { FIGURES = 256, PARTS = 24 };
static struct { Vec4 *v[2]; s32 count[2]; } s_first[FIGURES][PARTS];
static s32 s_vectors, s_vectorsDiffer, s_frames, s_bones, s_bonesDiffer, s_used, s_shown;
extern s32 port_motion_short;

/* model -1: all have just been made; otherwise this one was made anew */
void port_check_vectors(Chr *chr, s32 model)
{
    const s32 f = chr - g_ChrPool;
    s32 i, k;

    for (i = 0; port_small_figures && f < FIGURES && i < chr->hdr->modelCount && i < PARTS; i++) {
        ChrEnt *ent = &chr->ents[i];

        for (k = 0; k < 2; k++) {
            Vec4 **now = k ? &ent->normals : &ent->positions;
            const s32 count = k ? ent->data->normalCount : ent->data->vertexCount;

            if (k == 0 && ent->data->groupCount != 0) { /* it has these always */
                continue;
            }
            if (model < 0) {
                user_free(s_first[f][i].v[k], 6);
                s_first[f][i].v[k] = port_malloc(count * sizeof(Vec4));
                s_first[f][i].count[k] = s_first[f][i].v[k] != 0 ? count : 0;
                if (s_first[f][i].v[k] != 0) {
                    memcpy(s_first[f][i].v[k], *now, count * sizeof(Vec4));
                }
                user_free(*now, 6);
                *now = 0;
            } else if (i == model && s_first[f][i].count[k] != 0) {
                s_vectors += count;
                if (s_first[f][i].count[k] != count || memcmp(s_first[f][i].v[k], *now, count * sizeof(Vec4)) != 0) {
                    s_vectorsDiffer++;
                }
                user_free(s_first[f][i].v[k], 6);
                s_first[f][i].v[k] = 0, s_first[f][i].count[k] = 0;
            }
        }
    }
}

/* the bones after a motion in the small form and in the original's */
void port_check_bones(const Chr *chr, const ChrSlot *other)
{
    const u32 *behind = (const u32 *)&chr->slots[chr->hdr->boneCount], *end = (const u32 *)((u8 *)chr->slots + chr->hdr->boneCount * sizeof(ChrRootSlot));
    s32 i;

    s_frames++;
    for (i = 0; i < chr->hdr->boneCount; i++) {
        s_bones++;
        if (memcmp(&chr->slots[i], &other[i], sizeof(ChrSlot)) != 0) {
            s_bonesDiffer++;
            if (s_shown++ < 20) {
                host_log("check: figure %04x, bone %d differs\n", chr->id, i);
            }
        }
    }
    for (; behind < end; behind++) {
        if (*behind != 0) {
            s_used++;
            return;
        }
    }
}

void port_check_report(void)
{
    host_log("check: %d motions, %d bones, %d differ, %d times something behind the bones; %d vertices made, %d models differ; %d motions without enough room\n",
             s_frames, s_bones, s_bonesDiffer, s_used, s_vectors, s_vectorsDiffer, port_motion_short);
    s_frames = s_bones = s_used = s_vectors = 0;
}
#endif
