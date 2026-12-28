/* Helpers of the decomp's src/game/op/op_light_vu0.h on the VFPU (see include/vu0_math.h beside this folder): lights on the effects' models. */

static inline void opMdLight4Matrix(void *output, const void *input, const void *axes, float sign)
{
    const Vu0Vec *axis = (const Vu0Vec *)axes;

    VF_LM("5", input);
    VF_LQ("C600", axis);
    VF_LQ("C610", axis + 1);
    VF_LQ("C620", axis + 2);
    if (sign < 0.0f) {
        VF("vneg.t C500, C500\n\tvneg.t C510, C510\n\tvneg.t C520, C520\n\tvneg.t C530, C530");
    }
    VF_RLEN3("S700", "C500");
    VF_RLEN3("S701", "C510");
    VF_RLEN3("S702", "C520");
    VF_RLEN3("S703", "C530");
    VF_RLEN3("S710", "C600");
    VF_RLEN3("S711", "C610");
    VF_RLEN3("S712", "C620");
    VF("vmul.q C700, C700, R503\n\tvscl.t C500, C500, S700\n\tvscl.t C510, C510, S701\n\tvscl.t C520, C520, S702\n\tvscl.t C530, C530, S703\n\t"
       "vscl.t C600, C600, S710\n\tvscl.t C610, C610, S711\n\tvscl.t C620, C620, S712\n\tvzero.t R603\n\t"
       "vtfm4.q C400, M500, C600\n\tvtfm4.q C410, M500, C610\n\tvtfm4.q C420, M500, C620\n\tvzero.q C430");
    VF_SM("4", output);
}

/* M600 and M500 = directions and colours of the request, M400 and M300 of the scene */
static inline void OP_MD_LIGHT_NORMALS_FFX(const OmdH *omd, const OpMdDrawReq *req, const ModelRenderScratch *scratch, const u8 *w)
{
    const Vu0Vec *in = (const Vu0Vec *)req->geometry.normals;
    Vu0Vec *out = (Vu0Vec *)scratch->normals;
    int n = (u16)omd->nc;

    VF_LM("6", w + 0x40);
    VF_LM("5", req->lightColors);
    VF_LM("4", w + 0xC0);
    VF_LM("3", w + 0x80);
    VF_IN("S200", req->baseLevel / 128.0f);
    VF("vcst.q C210, VFPU_HUGE");
    for (; n > 0; n--, in++, out++) {
        VF_LQ("C700", in);
        VF("vone.s S703\n\tvneg.t C700, C700\n\tvtfm4.q C710, E600, C700\n\tvtfm4.q C720, E400, C700\n\t"
           "vmax.q C710, C710, C710[0,0,0,0]\n\tvmax.q C720, C720, C720[0,0,0,0]\n\tvmin.q C710, C710, C210\n\tvmin.q C720, C720, C210\n\t"
           "vtfm4.q C700, E500, C710\n\tvtfm4.q C730, E300, C720\n\t"
           "vmax.q C700, C700, C700[0,0,0,0]\n\tvmax.q C730, C730, C730[0,0,0,0]\n\tvscl.q C700, C700, S200\n\tvscl.q C730, C730, S200\n\tvadd.q C700, C700, C730");
        VF_CLAMP4("C700", "C710");
        VF_SQ("C700", out);
    }
}

/* new */
#include "vfpu_light.h"

/* M000 = directions of the scene; its colours and the projection take turns in M600 */
static inline void OP_MD_POINT_LIGHT_FFX_FOG(const OmdH *omd, const OpMdDrawReq *req, const ModelRenderScratch *scratch, const u8 *w,
                                             const u8 *vna)
{
    const float *curve = (const float *)&g_OpFogParam + 4;
    const Vu0Vec *points = (const Vu0Vec *)req->geometry.points, *normals = (const Vu0Vec *)req->geometry.normals;
    struct { Vu0Vec pos; float unused[3]; s32 fog; } *vertex = (void *)scratch->vertices;
    Vu0Vec *out = (Vu0Vec *)scratch->normals;
    const u16 *list = (const u16 *)vna;
    Vu0Vec colors[4];
    float baseLevel = req->baseLevel / 128.0f;
    int i, n;

    VF_LM("6", w + 0x80);
    VF_SM("6", colors);
    VF_LM("0", w + 0xC0);
    vfpu_light_load(req->localMatrix, req->lightPositions, req->lightColors);
    VF_IN("S230", req->lightLevel / 128.0f);
    VF_IN("S231", baseLevel);
    for (i = 0; i < (u16)omd->vc; i++, vertex++) {
        float depth;

        VF_LQ("C700", &points[i]);
        vfpu_light_at();
        VF_LM("6", req->matrix);
        VF("vtfm4.q C710, E600, C700");
        depth = VF_OUT("S713");
        VF_INV("S713", "S713");
        VF("vscl.t C710, C710, S713");
        VF_CLAMP3("C710", "C720");
        VF_SQ("C710", &vertex->pos);
        vertex->fog = vu0m_ftoi((255.0f - (255.0f - opMdFog(curve, depth)) * baseLevel) * 16.0f);
        VF_LM("6", colors);
        for (n = *list++; n > 0; n--) {
            int index = *list++;

            VF_LQ("C700", &normals[index]);
            vfpu_light_on();
            VF("vone.s S703\n\tvneg.t C700, C700\n\tvtfm4.q C710, E000, C700\n\tvmax.q C710, C710, C710[0,0,0,0]\n\tvmin.q C710, C710, C730\n\tvtfm4.q C730, E600, C710\n\t"
               "vmax.q C730, C730, C730[0,0,0,0]\n\tvscl.q C720, C720, S230\n\tvscl.q C730, C730, S231\n\tvadd.q C720, C720, C730");
            VF_CLAMP4("C720", "C710");
            VF_SQ("C720", &out[index]);
        }
    }
}

/* the function below loads them */
#define OP_MD_POINT_LIGHT_LOAD(req) ((void)(req))

static inline void opMdPointLight(const OmdH *omd, const OpMdDrawReq *req, const ModelRenderScratch *scratch, int packed)
{
    const u8 *points = (const u8 *)req->geometry.points, *normals = (const u8 *)req->geometry.normals;
    Vu0Vec *vertex = (Vu0Vec *)scratch->vertices, *out = (Vu0Vec *)scratch->normals;
    int n = (u16)omd->vc;

    VF_LM("6", req->matrix);
    vfpu_light_load(req->localMatrix, req->lightPositions, req->lightColors);
    VF_IN("S230", req->lightLevel / 128.0f);
    VF_IN("S231", req->baseLevel / 128.0f);
    for (; n > 0; n--, vertex++, out++) {
        if (packed) {
            const s16 *v = (const s16 *)points;

            VF_IN("S700", (s32)v[0]);
            VF_IN("S701", (s32)v[1]);
            VF_IN("S702", (s32)v[2]);
            VF("vi2f.t C700, C700, 0\n\tvone.s S703");
        } else {
            VF_LQ("C700", points);
        }
        vfpu_light_at();
        VF("vtfm4.q C710, E600, C700");
        VF_INV("S713", "S713");
        VF("vscl.t C710, C710, S713");
        VF_CLAMP3("C710", "C720");
        VF_SQ("C710", vertex);
        if (packed) {
            const s16 *v = (const s16 *)normals;

            VF_IN("S700", (s32)v[0]);
            VF_IN("S701", (s32)v[1]);
            VF_IN("S702", (s32)v[2]);
            VF("vi2f.t C700, C700, 12");
        } else {
            VF_LQ("C700", normals);
        }
        points += packed ? 6 : 16;
        normals += packed ? 6 : 16;
        vfpu_light_on();
        VF("vscl.q C720, C720, S230\n\tvadd.q C720, C720, C230[y,y,y,y]");
        VF_SQ("C720", out);
    }
}

static inline void OP_MD_REFLECT_UV(const OmdH *omd, const OpMdDrawReq *req, void *uv, s32 w, s32 h)
{
    const Vu0Vec *point = (const Vu0Vec *)req->geometry.points, *normals = (const Vu0Vec *)req->geometry.normals;
    const u16 *list = omd->vna != 0 ? (const u16 *)((const u8 *)omd + omd->vna + 0x10) : 0;
    Vu0Vec *out = (Vu0Vec *)uv;
    s32 unitU = 0x1000 / w, unitV = 0x1000 / h;
    int i, n, next = 0;

    VF_LM("6", out);
    VF_LM("5", out + 4);
    VF("vidt.q C630\n\tvidt.q C530");
    for (i = (u16)omd->vc; i > 0; i--, point++) {
        s32 u, v;

        VF_LQ("C700", point);
        VF("vtfm4.q C710, E500, C700\n\tvf2iz.p C710, C710, 0");
        u = VF_OUTI("S710") % w * unitU;
        v = VF_OUTI("S711") % h * unitV;
        for (n = list != 0 ? *list++ : 1; n > 0; n--) {
            int index = list != 0 ? *list++ : next++;
            Vu0Vec *p = &out[index];

            VF_LQ("C700", &normals[index]);
            VF("vone.s S703\n\tvtfm4.q C710, E600, C700\n\tvadd.p C710, C710, C710[3,3]\n\tvmul.p C710, C710, C710[1/2,1/2]\n\tvf2iz.q C710, C710, 12");
            VF_SQ("C710", p);
            p->i[0] += u;
            p->i[1] += v;
            p->i[2] += u >> 31; /* the original adds 64-bit values; only u and v are read later */
            p->i[3] += v >> 31;
        }
    }
}
