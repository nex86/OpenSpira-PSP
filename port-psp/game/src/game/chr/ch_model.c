/* 0x100108-0x1008d8, the five functions of the start-up unit that the decomp has only as assembly ("asm/text" in its
 * config/names_applied.tsv): written here from the code of SCES_504.90. Bones, the relocation of a model file, and the vertex
 * buffers of a model instance (positions, normals, cloth work), which can be purged and built again. */
#include "common.h"
#include "ffx/types.h"
#include "ffx/globals.h"
#include "ffx/funcs.h"
#include "ffx/chr_cmd.h"
#include "ffx/disc_ptr.h"

#define CHR_FLAG_PURGED (1ULL << 37)     /* the buffers are not there */
#define CHR_FLAG_BUILDING (1ULL << 43)

s16 Ch_EffectTexAttr, Ch_EffectPrevTexAttr;

/* record of a cloth or physics part, 36 bytes; only the fields used here */
typedef struct ChrClothPart {
    u8 pad00[8];
    u32 data08, data0C;
    u8 pad10[3];
    s8 extra;
    u32 data14;
    u8 pad18[4];
    s16 count;
    u8 pad1E[2];
    u32 data20;
} ChrClothPart;

typedef struct ChrDataWords { /* ChrSlotData and ChrHdr by words */
    u32 w[16];
} ChrDataWords;

void sceVu0UnitMatrix(void *m);
void sceVu0Normalize(void *a, void *b);
void Ch_MemMoveSetTrigger(void);
void gfx_new_models(const void *from, const void *to);

void SG_InitBoneIdentity(void *bone)
{
    ChrSlot *b = bone; /* the port's order of the fields, see game/patches.py */
    int i;

    b->parent = 0;
    sceVu0UnitMatrix(b->baseMatrix);
    for (i = 0; i < 3; i++) {
        b->rotation[i] = b->translation[i] = 0.0f;
        b->scale[i] = 1.0f;
    }
}

/* record i of the model table; versions 0x831..0x1313 have shorter records */
ChrSlotData *Ch_ModelGetData(int i, int models, int version)
{
    int size = version < 0x1314 && version >= 0x831 ? 0x18 : 0x28;

    return (ChrSlotData *)(uptr)(models + i * size);
}

/* Relocates the addresses of a model file from the place it was made for to its place in memory. */
void Ch_ModelDataMapping(ChrHdr *hdr)
{
    u32 *h = (u32 *)hdr;
    u16 *hh = (u16 *)hdr;
    u32 d = (u32)(uptr)hdr - h[0];
    int i, j;

    gfx_new_models(Ch_ModelGetData(0, h[4] + d, hdr->version), Ch_ModelGetData(hdr->modelCount, h[4] + d, hdr->version));
    if (d == 0) {
        return;
    }
    h[0] = (u32)(uptr)hdr;
    h[4] += d;
    h[7] += d;
    if (h[5] != 0) {
        h[5] += d;
    }
    if (h[9] != 0) {
        h[9] += d;
    }
    h[6] += d;
    if (h[12] != 0) {
        h[12] += d;
    }
    for (i = 0; i < hdr->modelCount; i++) {
        ChrSlotData *slot = Ch_ModelGetData(i, h[4], hdr->version);
        u32 *s = (u32 *)slot;

        s[2] += d;
        s[3] += d;
        s[4] += d;
        for (j = 0; j < slot->partCount; j++) {
            ((ChrModelPart *)(uptr)s[4])[j].data += d;
        }
        s[7] += d; /* the short records do not have this field; the original does not check for them */
        for (j = 0; j < slot->h18; j++) {
            ChrClothPart *p = (ChrClothPart *)(uptr)s[7] + j;

            p->data0C += d;
            p->data08 += d;
            if (p->data14 != 0) {
                p->data14 += d;
            }
            if (p->data20 != 0) {
                p->data20 += d;
            }
        }
    }
    for (i = 0; i < hh[6]; i++) {
        ((u32 *)(uptr)h[6])[i] += d;
    }
    for (i = 0; i < hh[4]; i++) {
        ((u32 *)(uptr)h[5])[i * 3 + 2] += d;
    }
    for (i = 0; i < hh[16]; i++) {
        u32 *e = (u32 *)(uptr)h[9] + i * 3;

        if (e[2] != 0) {
            e[2] += d;
        }
    }
}

/* Frees the vertex buffers, with a > 0 the cloth work too. Returns their size. */
int Ch_ModelPurgePacket(Chr *chr, int a)
{
    int total = 0;
    int i;

    if (chr->flags.raw & CHR_FLAG_PURGED) {
        return 0;
    }
    chr->flags.raw |= CHR_FLAG_PURGED;
    for (i = 0; i < chr->hdr->modelCount; i++) {
        ChrEnt *e = &chr->ents[i];

        total += Sg_MemGetSize((u8 *)e->positions);
        total += Sg_MemGetSize((u8 *)e->normals);
        user_free(e->positions, 6);
        e->positions = 0;
        user_free(e->normals, 6);
        e->normals = 0;
        if (a > 0) {
            total += Sg_MemGetSize(e->work0C);
            user_free(e->work0C, 6);
            e->work0C = 0;
        }
    }
    Ch_MemMoveSetTrigger();
    return total;
}

static Vec4 *ch_vertex_buffer(Chr *chr, const s16 *src, int count, int line, const char *format, int i, int normalize)
{
    Vec4 *buf = user_malloc(count * 16, 6, g_ChrEmptyString, line);
    float *f = (float *)buf;
    char name[32];
    int j;

    for (j = 0; j < count; j++, src += 3, f += 4) {
        f[0] = (float)src[0];
        f[1] = (float)src[1];
        f[2] = (float)src[2];
        f[3] = 1.0f;
        if (normalize) {
            sceVu0Normalize(f, f);
        }
    }
    sprintf(name, format, chr->name);
    Sg_MemSetStr(buf, name, i);
    Sg_MemSetType(buf, 1);
    return buf;
}

/* Builds the buffers that are missing: positions and unit normals as floats, and the work of the cloth parts. */
void Ch_ModelCreatePacket(Chr *chr)
{
    int cloth = 0;
    int i, j;

    chr->flags.raw |= CHR_FLAG_BUILDING;
    for (i = 0; i < chr->hdr->modelCount; i++) {
        ChrEnt *e = &chr->ents[i];
        ChrSlotData *data = e->data;
        u32 *s = (u32 *)data;

        if (e->positions == 0) {
            e->positions = ch_vertex_buffer(chr, (s16 *)(uptr)s[2], data->vertexCount, 0xA5, (char *)EE_ADDR(0x00568F08), i, 0);
        }
        if (e->normals == 0) {
            e->turned = 0;
            e->normals = ch_vertex_buffer(chr, (s16 *)(uptr)s[3], data->normalCount, 0xB3, (char *)EE_ADDR(0x00568F10), i, 1);
        }
        if (e->work0C == 0 && data->h18 != 0) {
            char name[32];
            int n = 0;

            for (j = 0; j < data->h18; j++) {
                ChrClothPart *p = (ChrClothPart *)(uptr)s[7] + j;

                n += p->count + p->extra;
            }
            *(s32 *)e->pad10 = n;
            cloth = 1;
            e->work0C = user_malloc(n * 48, 6, g_ChrEmptyString, 0xC8);
            sprintf(name, (char *)EE_ADDR(0x00568F18), chr->name);
            Sg_MemSetStr(e->work0C, name, i);
            Sg_MemSetType(e->work0C, 1);
        }
    }
    if ((chr->flags.raw & CHR_FLAG_PURGED) && cloth) {
        Ch_ClothReset(chr);
    }
    chr->flags.raw &= ~(CHR_FLAG_BUILDING | CHR_FLAG_PURGED);
}
