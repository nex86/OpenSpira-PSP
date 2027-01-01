/* Drawing of one character for ch_10AD70.c: what the original's Ch_DrawSetPacketParams and Ch_CreateVu1Packet (chr_10EA50.c) tell VU1 with packets
 * goes to the renderer at once (gfx_figure.h). */
#include "common.h"
#include "ffx/chr_cmd.h"
#include "ffx/atel_chr_cmd.h"
#include "ffx/atel_actor_table.h"
#include "ffx/chr_gs_packet.h"
#include "ffx/gs_psm.h"
#include "ffx/globals.h"
#include "chr_packet.h"
#include "gfx_figure.h"
#include "ffx/mdc_model.h"
#include "ffx/types_task.h"
#include "ffx/port_memory.h"

extern float g_ChrWorldToScreen[4][4];
extern u32 ge_frame;
#define SIGHT_SIZE 30.0f /* a person has 18 */
void Ch_PacketSetSpecSize(float);
void Ch_PacketSetSpecCoefficient(float);
void Ch_PacketSetSpecColor(s32, s32, s32, s32);
void Sg_LightSetChr(Chr *);
s32 Ch_IsShadowHidden(Chr *);
void Ch_TextureSetTex0(Chr *);
void Ch_DrawCalcShade(Chr *, float *, float *, float *);
void Sg_CreateVectorFromHV(float *, float, float);
extern s32 g_ChrTexDynCursor, g_ChrTexDynLimit, g_ChrTexDynBase, g_ChrClutVramCursor, g_ChrClutVramLimit, g_ChrClutVramBase;
void sceVu0DropShadowMatrix(float *out, float *p, float x, float y, float z, int flag);

/* 2: straight down, 3: away from the light; others: no shadow in the model's shape. shadow: world -> the GS's screen, on the ground */
static s32 shadow_mode(Chr *chr, float (*shadow)[4])
{
    static float direction[4] __attribute__((aligned(16)));
    s32 mode = Ch_IsShadowHidden(chr) != 0 ? 3 : g_ChrShadowMode != 0 ? g_ChrShadowMode - 1 : chr->shadowMode;

    if (mode == 2 || mode == 3) {
        if (mode == 2) {
            direction[0] = direction[2] = 0.0f, direction[1] = -1.0f;
        } else {
            Sg_CreateVectorFromHV(direction, (float)(chr->shadowDirH != 0 ? chr->shadowDirH : g_ChrShadowDirAngle), (float)g_ChrShadowDirElev);
        }
        direction[3] = 1.0f;
        sceVu0DropShadowMatrix((float *)shadow, direction, 0.0f, -3.0f, 0.0f, 0);
        sceVu0MulMatrix(shadow, g_ChrWorldToScreen, shadow);
    }
    return mode;
}

/* ---- a cut to a figure that is near */

void gfx_near(float w); /* src/gfx_ge.c */

/* The view of a new picture, before anything is drawn. The renderer sees only one or two pictures later how near something is: after a cut to a face these would
 * have the same depth for all of it. So after a cut the figures' places tell it. */
void port_view(const float *m)
{
    static float eye[3], ahead[3];
    static const s8 places[6] = { 1, 4, 5, 6, 7, 8 }; /* as g_ChrScreenBoundOptpos */
    float turned = 0.0f, moved = 0.0f, near = 1e6f;
    const Chr *end = g_ChrPool + g_ChrPoolCount;
    Chr *p;
    s32 i;

    for (i = 0; i < 3; i++) {
        const float at = -(m[i * 4] * m[12] + m[i * 4 + 1] * m[13] + m[i * 4 + 2] * m[14]);

        turned += ahead[i] * m[i * 4 + 2], moved += (at - eye[i]) * (at - eye[i]);
        eye[i] = at, ahead[i] = m[i * 4 + 2];
    }
    if (turned > 0.95f && moved < 4.0f * 4.0f) {
        return;
    }
    for (p = g_ChrPool; p != end; p++) {
        if (!p->active || p->hideFlags & 7) {
            continue;
        }
        for (i = 0; i < 6; i++) {
            float at[4] __attribute__((aligned(16))), x, y, z;

            Ch_OptposGet(p, places[i], at);
            z = at[0] * m[2] + at[1] * m[6] + at[2] * m[10] + m[14];
            x = at[0] * m[0] + at[1] * m[4] + at[2] * m[8] + m[12], y = at[0] * m[1] + at[1] * m[5] + at[2] * m[9] + m[13];
            if (z > 0.0f && z < near && __builtin_fabsf(x) < z + 4.0f && __builtin_fabsf(y) < z + 4.0f) {
                near = z;
            }
        }
    }
    gfx_near(near - 1.5f); /* the places are inside of it */
}

/* ---- how much of it a figure needs that is far away */

enum { FORM = 3, STIFF = 4, RESTS = 8, MODELS = 16 }; /* ChrEnt.form: gfx_figure_form; of the first one: nobody moves its cloth; its bones may stay for a step */

/* The character is so far away that nothing of it is to be seen (Object distance). Otherwise its forms are chosen, and how much of its color is left. */
s32 port_sight(Chr *chr)
{
    const float (*const m)[4] = (const float (*)[4])g_ChrWorldToScreen, (*const root)[4] = (const float (*)[4])chr->rootBone.matrix10;
    const float back = m[0][3] * m[0][3] + m[1][3] * m[1][3] + m[2][3] * m[2][3];
    float along[2] = { 0.0f, 0.0f }, view[2] = { 0.0f, 0.0f }, sizes[MODELS], w = m[3][3], unit, size = 0.0f, away, end, left, dot;
    s32 i, k, stiff = 1, tiny = 1;
    const s32 models = chr->ents != 0 ? chr->hdr->modelCount : 0;

    if (models == 0) {
        return 0;
    }
    for (k = 0; k < 2; k++) { /* the pixels of a length of 1 at the distance 1, across and down: what is left of the rows without their part along the view */
        for (i = 0; i < 3; i++) {
            along[k] += m[i][k] * m[i][3];
        }
        along[k] /= back;
        for (i = 0; i < 3; i++) {
            const float d = m[i][k] - along[k] * m[i][3];

            view[k] += d * d;
        }
        view[k] = __builtin_sqrtf(view[k]);
    }
    for (i = 0; i < 3; i++) {
        w += root[3][i] * m[i][3];
    }
    unit = __builtin_sqrtf(root[1][0] * root[1][0] + root[1][1] * root[1][1] + root[1][2] * root[1][2]);
    for (i = 0; i < models; i++) {
        const float raw = gfx_figure_size(&chr->ents[i]), its = raw * unit;

        sizes[i % MODELS] = raw;
        size = its > size ? its : size;
    }
    if (!(size > 0.0f)) { /* it was not anywhere yet */
        for (i = 0; i < models; i++) {
            chr->ents[i].form = 0, chr->ents[i].sight = 255;
        }
        return 0;
    }
    w -= size * 0.5f;
    w = w < 0.1f ? 0.1f : w;
    dot = unit * view[1] / w * (272.0f / 416.0f);
    for (i = 0; i < models; i++) {
        ChrEnt *ent = &chr->ents[i];
        const float pixels = (i < MODELS ? sizes[i] : gfx_figure_size(ent)) * dot;

        ent->form = gfx_figure_form(ent, pixels, ent->form & FORM);
        stiff &= !(pixels >= gfx_stiff_figures()), tiny &= !(pixels >= gfx_stiff_figures() * 0.4f);
    }
    if (stiff && (s32)(chr->ents[0].lent - ge_frame) <= 0) {
        chr->ents[0].form |= STIFF | (tiny ? RESTS : 0);
    }
    away = w * 51.2f / view[0], end = gfx_sight_figures(); /* meters, for a view as wide as the usual one; large ones are seen from farther away */
    end = size > SIGHT_SIZE ? end * (size / SIGHT_SIZE) : end;
    left = (end - away) / (end * 0.15f);
    left = left > 1.0f ? 1.0f : left;
    if (left <= 0.0f) {
        return 1;
    }
    for (i = 0; i < models; i++) { /* parts that are only a dot */
        const float small = gfx_small_figures(), its = small > 0.0f ? ((i < MODELS ? sizes[i] : gfx_figure_size(&chr->ents[i])) * dot / small - 1.0f) * 3.0f : 1.0f;

        chr->ents[i].sight = (s32)(255.0f * left * (its >= 1.0f ? 1.0f : its <= 0.0f ? 0.0f : its));
    }
    return 0;
}

/* Its bones stay as they are in this step: half of those that are far away in each one, together with what they carry. */
s32 port_rests(Chr *chr)
{
    const Chr *first = chr;

    if (chr->ents == 0 || !(chr->ents[0].form & RESTS) || MsBattleCheck() != 0) {
        return 0;
    }
    while (first->bindTarget != 0) {
        first = first->bindTarget;
    }
    return ((first - g_ChrPool) ^ ge_frame) & 1;
}

void port_awake(Chr *chr)
{
    if (chr->ents != 0) {
        chr->ents[0].form &= ~RESTS;
    }
}

/* the cloth moves on; for a character that is far away it does not, and starts anew afterwards */
int Sg_ClothStep(Chr *chr);
void port_cloth(Chr *chr)
{
    if (chr->ents[0].form & STIFF) {
        chr->u828.flags2 |= 1ULL << 34;
        return;
    }
    Sg_ClothStep(chr);
}

/* the picture shows nothing of the character */
s32 chr_hidden(Chr *chr)
{
    static float model[4][4] __attribute__((aligned(16))), screen[4][4] __attribute__((aligned(16))), shadow[4][4] __attribute__((aligned(16)));
    s32 mode = shadow_mode(chr, shadow), i, seen = 0;

    for (i = 0; i < chr->hdr->modelCount; i++) {
        ChrEnt *ent = &chr->ents[i];

        if (ent->hidden == 0 && ent->alpha != 0.0f && ent->sight != 0) {
            sceVu0MulMatrix(model, chr->rootBone.matrix10, chr->slots[ent->data->boneIndex].baseMatrix);
            sceVu0MulMatrix(screen, g_ChrWorldToScreen, model);
            seen++;
            if (gfx_figure_hidden(ent, screen) == 0) {
                return 0;
            }
            if (mode == 2 || mode == 3) {
                sceVu0MulMatrix(screen, shadow, model);
                if (gfx_figure_hidden(ent, screen) == 0) {
                    return 0;
                }
            }
        }
    }
    return seen != 0; /* others may show a part later in this picture */
}

/* ---- who moves the vertices */

void Apply_Envelope(Chr *);
enum { LENT = 300 }; /* pictures */
static s16 s_lent[32]; /* in the pool: effects have the addresses of their vertices */
static s32 s_lentNext;

/* Is there a second picture of its parts with a reflection? For that one the CPU needs the vertices. */
static s32 reflects(Chr *chr)
{
    return (g_ChrDrawFourceSpec != 0 || g_ChrDrawDisableSpec == 0) && (g_ChrDrawParaEdit != 0 || chr->tweens[CHR_TWEEN_EFFECT].cur != 0.0f);
}

/* Bit 21: one of its models has cloth. If the script switched it off (bit 22), its points stay where they are, also those of the last step */
static s32 moves_cloth(Chr *chr, const ChrEnt *ent)
{
    return FLAGS_BIT(chr, 21) && ent->data->groupCount != 0 && !(chr->ents[0].form & STIFF);
}

/* For Apply_Envelope: the GE moves the vertices of those models that nobody else reads (src/gfx_skin.c). Returns 1 if these are all. */
s32 port_skin(Chr *chr)
{
    const s32 lent = (s32)(chr->ents[0].lent - ge_frame) > 0, shines = reflects(chr);
    s32 i, all = 1;

    for (i = 0; i < chr->hdr->modelCount; i++) {
        ChrEnt *ent = &chr->ents[i];

        ent->moves = !lent && !(shines && gfx_figure_shines(ent)) && gfx_skin(ent, chr->hdr, i, chr->slots, moves_cloth(chr, ent), ent->form & FORM);
        if (!ent->moves && !port_vectors(chr, i, 0)) {
            ent->moves = 1; /* without the CPU, or not at all */
        }
        all &= ent->moves;
        if (!ent->moves && chr->ents[0].form & STIFF) { /* then all of it has to be right */
            chr->ents[0].form &= ~STIFF;
            i = -1, all = 1;
        }
    }
    return all;
}

/* The game gives the vertices' address to an effect: from now on the CPU moves them. */
void port_lend(Chr *chr)
{
    const s32 late = (s32)(chr->ents[0].lent - ge_frame) <= 0;
    s32 i;

    chr->ents[0].lent = ge_frame + LENT;
    for (i = 0; i < chr->hdr->modelCount && !FLAGS_BIT(chr, 37); i++) { /* bit 37: Ch_ModelPurgePacket */
        port_vectors(chr, i, 1);
    }
    if (!late) {
        return;
    }
    for (i = 0; i < s_lentNext && i < 32 && s_lent[i] != chr - g_ChrPool; i++) {
    }
    if (i == s_lentNext || i == 32) {
        s_lent[s_lentNext++ % 32] = chr - g_ChrPool;
    }
    if (chr->ents[0].positions != 0) {
        Apply_Envelope(chr);
    }
}

/* An effect uses a packet that was made of a figure: it still needs the vertices. */
void port_lent(const u8 *packet)
{
    const Vec4 *positions;
    s32 i, k;

    if (s_lentNext == 0 || packet == 0 || g_ChrPool == 0) {
        return;
    }
    positions = (const Vec4 *)(packet + ((const OmdH *)packet)->va);
    for (i = 0; i < s_lentNext && i < 32; i++) {
        Chr *chr = &g_ChrPool[s_lent[i]];

        for (k = 0; s_lent[i] < g_ChrPoolCount && chr->active && chr->ents != 0 && k < chr->hdr->modelCount; k++) {
            if (chr->ents[k].positions == positions) { /* as it is now: Ch_MemMove moves them, and the packet gets the new address */
                port_lend(chr);
                return;
            }
        }
    }
}

/* For game/overlays/draw_two_pass_mesh.inc.c. mesh: the figure's visible models; screen: world -> the GS's screen; light: world -> the three lights */
void port_ice(const MdcHdr *mesh, float (*screen)[4], float (*light)[4], float (*colors)[4], float (*turn)[4], u64 texture, s32 alpha, s32 iceAlpha, s32 front)
{
    static GfxFigure g;
    static GfxIce ice;
    Chr *chr = mesh->chr;
    s32 i;

    if (gfx_skip || !chr->active || chr->ents == 0) {
        return;
    }
    Ch_TextureSetTex0(chr);
    sceVu0CopyMatrix(ice.turn, turn);
    ice.texture = texture, ice.alpha = (float)iceAlpha, ice.front = front;
    g.how = FIGURE_TEXTURED, g.textures = g_ChrCurTextureLinks;
    g.colors = (const float (*)[4])colors, g.alpha = (float)alpha;
    for (i = 0; i < mesh->count; i++) {
        const MdcModelEntry *entry = &mesh->entries[i];
        ChrEnt *ent = &chr->ents[entry->model_idx];

        sceVu0MulMatrix(g.screen, screen, entry->mat);
        if (gfx_figure_hidden(ent, g.screen)) {
            continue;
        }
        sceVu0MulMatrix(g.light, light, entry->mat);
        g.figure = ent;
        g.moves = ent->moves, g.file = chr->hdr, g.bones = chr->slots, g.model = entry->model_idx, g.cloth = moves_cloth(chr, ent), g.form = ent->form & FORM;
        gfx_figure_ice(&g, &ice);
    }
}

/* What lies in the GS's memory from the characters that were drawn before: several enemies often have the same palettes and images. */
typedef struct { u32 data; s32 at, end; } Uploaded;
static Uploaded s_uploaded[2][8];
static s32 s_uploadedNext;

void Ch_TextureUploadBegin(void)
{
    memset(s_uploaded, 0, sizeof s_uploaded);
}

/* images or palettes, to the next free places in the GS's memory from cursor on. share: the game does not draw into them */
static void upload(ChrTextureUpload *t, s32 count, Uploaded *there, s32 share, s32 *cursor, s32 base, s32 limit)
{
    for (; count > 0; count--, t++) {
        s32 i;

        if (t->fixedBase != -1) {
            continue;
        }
        for (i = 0; i < 8 && !(share && t->data != 0 && there[i].data == t->data); i++) {
        }
        if (i < 8) {
            t->tbp = there[i].at;
            continue;
        }
        if (*cursor + t->blocks > limit) {
            *cursor = base;
        }
        t->tbp = *cursor;
        *cursor += t->blocks;
        for (i = 0; i < 8; i++) {
            if (there[i].at < *cursor && there[i].end > t->tbp) {
                there[i].data = 0;
            }
        }
        if (t->data != 0) { /* behind a GIF tag */
            const u32 *data = DISC_PTR(u32, t->data);

            Sg_GsloadSetBase(t);
            gfx_upload(*(u64 *)&t->pk.bitbltbuf, *(u64 *)&t->pk.trxpos, *(u64 *)&t->pk.trxreg, data, data[-4] & 0x7FFF);
            if (share) {
                there[s_uploadedNext++ & 7] = (Uploaded){ t->data, t->tbp, *cursor };
            }
        }
    }
}

QwPkt *Ch_TextureUploadDynamic(Chr *chr, QwPkt *pkt)
{
    if (!g_ChrEnableTexture) {
        g_ChrCurTextureLinks = 0;
        return pkt;
    }
    g_ChrCurTextureLinks = chr->textureLinks;
    if (g_ChrCurTextureLinks != 0) {
        const s32 animated = chr->textureAnim != 0 && ((s32)((u64)chr->flags.raw >> 40) & 1) && g_ChrTextureAnimOn != 0;

        pkt = SendSpadToMFIFO(pkt); /* what comes before them */
        upload(chr->clutUploads, chr->clutCount, s_uploaded[0], 1, &g_ChrClutVramCursor, g_ChrClutVramBase, g_ChrClutVramLimit);
        upload(chr->imageUploads, chr->imageCount, s_uploaded[1], !animated, &g_ChrTexDynCursor, g_ChrTexDynBase, g_ChrTexDynLimit);
        if (animated) {
            pkt = chr_texanim_draw(chr->textureAnimSlot, pkt, 0);
        }
    }
    return pkt;
}

/* a piece of an image: eyes, mouth. Behind two quadwords for tags. 8 bits for each pixel */
u32 *setLoadImageTagsTexAnim(u32 *tag, u32 *data, u32 x, u32 y, int w, int h, int tbw, u32 tbp)
{
    gfx_upload((u64)SCE_GS_PSMT8 << 56 | (u64)((tbw + 0x3F) / 64) << 48 | (u64)tbp << 32, (u64)y << 48 | (u64)x << 32, (u64)h << 32 | (u32)w, data + 8, w * h / 16);
    return tag;
}

void Ch_DrawSetPacketParams(Chr *chr, void *unused)
{
    static GfxFigure g;
    static float shadow[4][4] __attribute__((aligned(16))), world[4][4] __attribute__((aligned(16)));
    const float effect = chr->tweens[CHR_TWEEN_EFFECT].cur, alpha = chr->tweens[CHR_TWEEN_ALPHA].cur;
    s32 mode = shadow_mode(chr, shadow), i;

    if (gfx_skip) {
        return;
    }
    Ch_TextureSetTex0(chr);
    g.how = g_ChrCurTextureLinks != 0 && Ch_EnableGetTexture() ? FIGURE_TEXTURED : 0;
    if (FLAGS_BIT(chr, 19) == 0) { /* Ch_DrawSetCull */
        g.how |= FIGURE_BOTH_SIDES;
    }
    if (!(yiGetRenderStatus() >> 3 & 1)) {
        g.how |= FIGURE_FOG;
    }
    if (mode == 2 || mode == 3) {
        g.how |= FIGURE_SHADOW | (g_ChrShadowSemi != 0 ? FIGURE_SHADOW_HALF : 0);
        g.shadowColor = (u8)g_ChrShadowColor | (u8)g_ChrShadowColorG << 8 | (u8)g_ChrShadowColorB << 16;
        if (g.how & FIGURE_TEXTURED && chr->param->shadowTexture != 0 && g.shadowColor == 0) {
            g.how |= FIGURE_SHADOW_TEXTURED;
        }
    }
    if (reflects(chr)) {
        g.how |= FIGURE_REFLECTS;
        if (g_ChrDrawParaEdit == 0) {
            Ch_PacketSetSpecSize(chr->param->specSize);
            Ch_PacketSetSpecCoefficient(chr->param->specCoefficient);
            Ch_PacketSetSpecColor((s32)((float)chr->param->specR * effect), (s32)((float)chr->param->specG * effect), (s32)((float)chr->param->specB * effect),
                                  chr->param->specA);
        }
    }
    Sg_LightSetChr(chr);
    g.colors = (const float (*)[4])g_SgLightColorMatrix;
    Ch_DrawCalcShade(chr, &g.shade[0], &g.shade[1], &g.shade[2]);
    g.materials = DISC_PTR(u32, chr->hdr->materials);
    g.textures = g_ChrCurTextureLinks;
    for (i = 0; i < chr->hdr->modelCount; i++) {
        ChrEnt *ent = &chr->ents[i];
        const void *bone;

        if (ent->hidden != 0 || ent->alpha == 0.0f || ent->sight == 0) {
            continue;
        }
        bone = chr->slots[ent->data->boneIndex].baseMatrix;
        sceVu0MulMatrix(g_ChrPacketLocalWorldMatrix, chr->rootBone.matrix10, bone);
        sceVu0MulMatrix(g.screen, g_ChrWorldToScreen, g_ChrPacketLocalWorldMatrix);
        if (g.how & FIGURE_SHADOW) {
            sceVu0MulMatrix(g.shadow, shadow, g_ChrPacketLocalWorldMatrix);
        }
        /* figures that lie beside the picture with their shadow */
        if (gfx_figure_hidden(ent, g.screen) && (!(g.how & FIGURE_SHADOW) || gfx_figure_hidden(ent, g.shadow))) {
            continue;
        }
        sceVu0MulMatrix(world, chr->rootBone.matrix50, bone);
        sceVu0MulMatrix(g.light, g_SgLightDirMatrix, world);
        g.alpha = (float)(s32)(ent->alpha * alpha * 128.0f * (float)ent->sight * (1.0f / 255.0f));
        g.figure = ent;
        g.moves = ent->moves, g.file = chr->hdr, g.bones = chr->slots, g.model = i, g.cloth = moves_cloth(chr, ent), g.form = ent->form & FORM;
        gfx_figure(&g);
    }
}
