/* Helpers of the decomp's include/ffx/yi_vu0.h on the VFPU (see ../vu0_math.h): colours of palettes, one after the other. */

/* new: the two matrices of three rows, the limits, and factors and offsets */
VU0M_FAST void yi_vf_load(int second)
{
    const Vu0Vec *vf = vu0_regs.vf;

    VF_LQ("C600", &vf[4]);
    VF_LQ("C610", &vf[5]);
    VF_LQ("C620", &vf[6]);
    VF_LQ("C500", &vf[8]);
    VF_LQ("C510", &vf[9]);
    VF_LQ("C520", &vf[10]);
    VF_LQ("C420", &vf[12]);
    if (second) {
        VF_LQ("C400", &vf[13]);
        VF_LQ("C410", &vf[14]);
    }
}

/* new: C720 limited, to integers */
#define YI_VF_LIMIT "vmax.t C720, C720, C720[0,0,0]\n\tvmin.t C720, C720, C420[y,y,y]\n\tvf2iz.t C700, C720, 0"

static inline void yi_vu0m_mul_add(void *px, int n)
{
    Vu0Vec *p = px;

    yi_vf_load(1);
    do {
        VF_LQ("C700", p);
        VF("vi2f.t C700, C700, 0\n\tvtfm3.t C710, E600, C700\n\tvmul.t C710, C710, C400\n\tvadd.t C710, C710, C410\n\tvtfm3.t C720, E500, C710\n\t" YI_VF_LIMIT);
        VF_SQ("C700", p);
        p++;
    } while (--n != 0);
}

static inline void yi_vu0m_lut(void *px)
{
    yi_vf_load(0);
    VF_LQ("C700", px);
    VF("vi2f.t C700, C700, 0\n\tvtfm3.t C710, E600, C700\n\tvf2iz.s S700, S710, 0");
    VF_LS("S710", &VU0_DATA_MEM[VF_OUTI("S700") & 0xFF]);
    VF("vtfm3.t C720, E500, C710\n\t" YI_VF_LIMIT);
    VF_SQ("C700", px);
}

static inline void yi_vu0m_contrast_x4(void *px)
{
    Vu0Vec *p = px;
    int i;

    VF_LQ("C420", &vu0_regs.vf[12]);
    for (i = 0; i < 4; i++) {
        VF_LQ("C700", &p[i]);
        VF("vi2f.t C720, C700, 0\n\tvsub.t C720, C720, C420[z,z,z]\n\tvscl.t C720, C720, S420\n\tvadd.t C720, C720, C420[z,z,z]\n\t" YI_VF_LIMIT);
        VF_SQ("C700", &p[i]);
    }
}

static inline void yi_transform_triangle(void *p)
{
    Vu0Vec *v = p;

    VF_LM("6", &vu0_regs.vf[1]);
    VF_LQ("C500", v);
    VF_LQ("C510", v + 1);
    VF_LQ("C520", v + 2);
    VF("vone.s S503\n\tvone.s S513\n\tvone.s S523\n\tvtfm4.q C700, E600, C500\n\tvtfm4.q C710, E600, C510\n\tvtfm4.q C720, E600, C520");
    VF_SQ("C700", v);
    VF_SQ("C710", v + 1);
    VF_SQ("C720", v + 2);
}

/* new: C700 = the color v, S710 = its greatest part, S711 = the least, S712 = their difference; returns which is the greatest: bits 0, 1, 2 */
VU0M_FAST u32 yi_vf_range(const void *v)
{
    VF_LQ("C700", v);
    VF("vi2f.t C700, C700, 12\n\tvmax.s S710, S700, S701\n\tvmin.s S711, S700, S701\n\tvmax.s S710, S710, S702\n\tvmin.s S711, S711, S702\n\t"
       "vsub.s S712, S710, S711\n\tvcmp.t EQ, C700, C710[x,x,x]");
    return VF_CC();
}

static inline void yi_vu0m_rgb_to_hsv(const void *v, float *value, float *sat, float *hue)
{
    const u32 greatest = yi_vf_range(v);

    VF_INV("S713", "S712");
    VF("vsub.t C720, C700[y,z,x], C700[z,x,y]\n\tvscl.t C720, C720, S713");
    VF_LQ("C730", &vu0_regs.vf[1]);
    VF("vadd.s S721, S721, S732\n\tvadd.s S722, S722, S733\n\tvscl.t C720, C720, S730");
    *hue = greatest & 1 ? VF_OUT("S720") : greatest & 2 ? VF_OUT("S721") : VF_OUT("S722");
    *value = VF_OUT("S710");
    *sat = vu0m_div(VF_OUT("S712"), *value);
}

static inline void yi_vu0m_rgb_to_hsl(const void *v, float *light, float *sat, float *hue)
{
    const u32 greatest = yi_vf_range(v);
    float delta = VF_OUT("S712"), sum;

    VF_INV("S713", "S712");
    VF_LQ("C730", &vu0_regs.vf[1]);
    VF("vscl.t C720, C700, S730\n\tvadd.t C720, C720, C710[x,x,x]\n\tvscl.t C720, C720, S713\n\tvadd.s S710, S710, S711\n\tvmul.s S711, S710, S731");
    VF_CLAMP3("C720", "C700");
    VF_LS("S730", &vu0_regs.i);
    VF("vsub.s S722, S722, S721\n\tvscl.t C720, C720, S730");
    *hue = greatest & 1 ? VF_OUT("S722") : greatest & 2 ? VF_OUT("S720") : VF_OUT("S721");
    *light = VF_OUT("S711");
    sum = VF_OUT("S710");
    *sat = vu0m_div(delta, sum);
}
