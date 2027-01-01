#include "spu2.h"
#include "gauss_tab.h"

static u16 s_reverb[10][32]; /* registers of each mode; all 0 = silent */

#define BLK_END (28u << 12)

void spu_init(Spu *s, const u8 *smp, u32 smp_size, s16 *reverb, s32 room) {
    memset(s, 0, sizeof *s);
    s->smp = smp;
    s->smp_size = smp_size;
    for (int c = 0; c < 2; c++) {
        s->rv[c].buf = reverb + c * room;
        s->rv[c].room = s->rv[c].size = room;
        s->noise_level[c] = 1;
    }
}

void spu_set_ssa(Spu *s, int v, u32 a) { s->v[v].ssa = a & ~15u; }
void spu_set_lsa(Spu *s, int v, u32 a) { s->v[v].lsa = a & ~15u; }
void spu_set_pitch(Spu *s, int v, u16 p) { s->v[v].pitch = p & 0x3fff; }
static s16 vol_reg(u16 r) {
    if (r & 0x8000) return 0x7fff; /* sweep mode, unused by the driver */
    return (s16)(u16)(r << 1);
}
void spu_set_vol(Spu *s, int v, u16 l, u16 r) {
    s->v[v].voll = vol_reg(l);
    s->v[v].volr = vol_reg(r);
}
void spu_set_adsr(Spu *s, int v, u16 a1, u16 a2) {
    s->v[v].adsr1 = a1;
    s->v[v].adsr2 = a2;
}

/* ---- ADPCM ---- */
static void decode_block(const Spu *s, SpuVoice *v) {
    static const s16 F[8][2] = {{0, 0}, {60, 0}, {115, -52}, {98, -55}, {122, -60}, {0, 0}, {0, 0}, {0, 0}};
    static const u8 ZERO[16] = {0};
    u32 o = (v->addr & (SPU_RAM_SIZE - 1)) - SPU_BANK_ADDR; /* below the bank: wraps to a huge value */
    u8 tail[16];
    const u8 *p = ZERO;                                     /* unused SPU RAM reads as silence */
    if (o < s->smp_size) {
        p = s->smp + o;
        if (s->smp_size - o < 16) { /* bank file ends inside the block */
            memset(tail, 0, sizeof tail);
            memcpy(tail, p, s->smp_size - o);
            p = tail;
        }
    }
    int sh = p[0] & 0xf;
    const s16 *f = F[(p[0] >> 4) & 7];
    const int f0 = f[0], f1 = f[1];
    if (sh > 12) sh = 9;
    v->blk_flags = p[1];
    if (v->blk_flags & 4) v->lsa = v->addr;
    s16 *d = v->buf + 4;
    int h1 = v->h1, h2 = v->h2;
    p += 2;
    for (int i = 0; i < 14; i++) {
        int b = *p++;
        int x = ((s16)(b << 12) >> sh) + ((h1 * f0 + h2 * f1 + 32) >> 6);
        x = clampi(x, -32768, 32767);
        *d++ = (s16)x;
        h2 = x; /* roles of h1/h2 swap for the second nibble */
        x = ((s16)((b >> 4) << 12) >> sh) + ((h2 * f0 + h1 * f1 + 32) >> 6);
        x = clampi(x, -32768, 32767);
        *d++ = (s16)x;
        h1 = x;
    }
    v->h1 = h1;
    v->h2 = h2;
}

/* end of the current block: returns 0 if the voice stopped */
static int next_block(const Spu *s, SpuVoice *v) {
    u8 fl = v->blk_flags;
    if (fl & 1) {
        v->addr = v->lsa;
        if (!(fl & 2)) {
            v->env_phase = ENV_OFF;
            v->env = 0;
            return 0;
        }
    } else v->addr += 16;
    memcpy(v->buf, v->buf + 28, 4 * sizeof(s16));
    decode_block(s, v);
    return 1;
}

void spu_kon(Spu *s, int core, u32 mask) {
    for (int i = 0; i < 24; i++) {
        if (!(mask & (1u << i))) continue;
        SpuVoice *v = &s->v[core * 24 + i];
        v->addr = v->ssa;
        v->pos = 0;
        v->h1 = v->h2 = 0;
        memset(v->buf, 0, 4 * sizeof(s16));
        v->env = 0;
        v->env_cnt = 0;
        v->env_phase = ENV_ATTACK;
        decode_block(s, v);
    }
}

void spu_koff(Spu *s, int core, u32 mask) {
    for (int i = 0; i < 24; i++)
        if (mask & (1u << i)) {
            SpuVoice *v = &s->v[core * 24 + i];
            if (v->env_phase != ENV_OFF) {
                v->env_phase = ENV_RELEASE;
                v->env_cnt = 0;
            }
        }
}

void spu_set_mix(Spu *s, int c, u32 pmon, u32 non, u32 vl, u32 vr, u32 vel, u32 ver) {
    s->pmon[c] = pmon;
    s->non[c] = non;
    s->vmixl[c] = vl;
    s->vmixr[c] = vr;
    s->vmixel[c] = vel;
    s->vmixer[c] = ver;
}

void spu_set_noise(Spu *s, int c, int clk) { s->noise_clock[c] = clk & 0x3f; }

/* ---- ADSR ----
 * The envelope only changes every `cycles` samples, so a voice is rendered in runs of constant level. */
static int env_cycles(const SpuVoice *v, int *pstep) { /* 0 = frozen */
    int rate, ex, dec;
    switch (v->env_phase) {
    case ENV_ATTACK: rate = (v->adsr1 >> 8) & 0x7f; ex = v->adsr1 >> 15; dec = 0; break;
    case ENV_DECAY: rate = ((v->adsr1 >> 4) & 0xf) << 2; ex = 1; dec = 1; break;
    case ENV_SUSTAIN: rate = (v->adsr2 >> 6) & 0x7f; ex = v->adsr2 >> 15; dec = (v->adsr2 >> 14) & 1; break;
    default: rate = (v->adsr2 & 0x1f) << 2; ex = (v->adsr2 >> 5) & 1; dec = 1; break;
    }
    if (rate == 0x7f && (v->env_phase == ENV_ATTACK || v->env_phase == ENV_SUSTAIN)) return 0;
    int shift = rate >> 2;
    int step = dec ? (-8 + (rate & 3)) : (7 - (rate & 3));
    int cycles = 1 << (shift > 11 ? shift - 11 : 0);
    if (shift < 11) step <<= (11 - shift);
    if (ex && !dec && v->env > 0x6000) cycles *= 4;
    if (ex && dec) step = (step * v->env) >> 15;
    *pstep = step;
    return cycles;
}

static void env_apply(SpuVoice *v, int step) {
    int e = v->env + step;
    v->env_cnt = 0;
    switch (v->env_phase) {
    case ENV_ATTACK:
        if (e >= 0x7fff) {
            e = 0x7fff;
            v->env_phase = ENV_DECAY;
        }
        break;
    case ENV_DECAY:
        if (e < 0) e = 0;
        if (e <= ((v->adsr1 & 0xf) + 1) << 11) v->env_phase = ENV_SUSTAIN;
        break;
    case ENV_SUSTAIN: e = clampi(e, 0, 0x7fff); break;
    default:
        if (e <= 0) {
            e = 0;
            v->env_phase = ENV_OFF;
        }
        break;
    }
    v->env = e;
}

/* ---- voices ---- */
static inline int gauss(const s16 *b, u32 pos) {
    const s16 *g = GAUSS4[(pos >> 4) & 0xff];
    b += pos >> 12;
    return (g[0] * b[0] + g[1] * b[1] + g[2] * b[2] + g[3] * b[3]) >> 15;
}

enum { TO_DRY = 1, TO_WET = 2 };

/* common case: no pitch modulation, no noise, output not needed as a modulator */
static inline __attribute__((always_inline)) void voice_fast(Spu *s, SpuVoice *v, const int to) {
    s32 *dry = s->dry, *wet = s->wet;
    const u32 step = v->pitch;
    const int vl = v->voll, vr = v->volr;
    u32 pos = v->pos;
    int left = SPU_BLOCK;
    while (left) {
        int estep = 0, cyc = env_cycles(v, &estep);
        int m = left;
        if (cyc) {
            int run = cyc - v->env_cnt;
            if (run < 1) run = 1;
            if (run < m) m = run;
        }
        const int env = v->env;
        left -= m;
        if (cyc) v->env_cnt += m;
        while (m) {
            if (env && (vl | vr)) {
                do {
                    int x = (gauss(v->buf, pos) * env) >> 15;
                    int l = (x * vl) >> 15, r = (x * vr) >> 15;
                    if (to & TO_DRY) { dry[0] += l; dry[1] += r; dry += 2; }
                    if (to & TO_WET) { wet[0] += l; wet[1] += r; wet += 2; }
                    pos += step;
                    m--;
                } while (m && pos < BLK_END);
            } else {
                do { /* silent: only move on */
                    if (to & TO_DRY) dry += 2;
                    if (to & TO_WET) wet += 2;
                    pos += step;
                    m--;
                } while (m && pos < BLK_END);
            }
            if (pos >= BLK_END) {
                pos -= BLK_END;
                if (!next_block(s, v)) {
                    v->pos = pos;
                    return;
                }
            }
        }
        if (cyc && v->env_cnt >= cyc) {
            env_apply(v, estep);
            if (v->env_phase == ENV_OFF) break;
        }
    }
    v->pos = pos;
}
static void voice_dry(Spu *s, SpuVoice *v) { voice_fast(s, v, TO_DRY); }
static void voice_wet(Spu *s, SpuVoice *v) { voice_fast(s, v, TO_WET); }
static void voice_both(Spu *s, SpuVoice *v) { voice_fast(s, v, TO_DRY | TO_WET); }

/* everything else: pitch modulation, noise, odd mixer masks. mod = output of the voice before (or NULL),
 * out receives this voice's output for the next one */
static void voice_slow(Spu *s, SpuVoice *v, const s16 *mod, const s16 *noise, s16 *out, int dl, int dr, int wl, int wr) {
    u32 pos = v->pos;
    memset(out, 0, SPU_BLOCK * sizeof(s16));
    for (int i = 0; i < SPU_BLOCK && v->env_phase != ENV_OFF; i++) {
        int step = v->pitch;
        if (mod) step = ((step * (mod[i] + 0x8000)) >> 15) & 0xffff;
        if (step > 0x3fff) step = 0x3fff;
        int x = noise ? noise[i] : gauss(v->buf, pos);
        x = (x * v->env) >> 15;
        out[i] = (s16)x;
        int l = (x * v->voll) >> 15, r = (x * v->volr) >> 15;
        if (dl) s->dry[i * 2] += l;
        if (dr) s->dry[i * 2 + 1] += r;
        if (wl) s->wet[i * 2] += l;
        if (wr) s->wet[i * 2 + 1] += r;
        pos += (u32)step;
        if (pos >= BLK_END) {
            pos -= BLK_END;
            if (!next_block(s, v)) break;
        }
        int estep = 0, cyc = env_cycles(v, &estep);
        if (cyc && ++v->env_cnt >= cyc) env_apply(v, estep);
    }
    v->pos = pos;
}

/* ---- noise ---- */
static void noise_block(Spu *s, int c) {
    int clk = s->noise_clock[c];
    int stepv = 4 + (clk & 3), add = 0x20000 >> (clk >> 2);
    int lv = s->noise_level[c], cnt = s->noise_cnt[c];
    for (int i = 0; i < SPU_BLOCK; i++) {
        cnt -= stepv;
        if (cnt < 0) {
            int par = ((lv >> 15) ^ (lv >> 12) ^ (lv >> 11) ^ (lv >> 10) ^ 1) & 1;
            lv = ((lv << 1) | par) & 0xffff;
            cnt += add;
            if (cnt < 0) cnt += add;
        }
        s->noise[i] = (s16)lv;
    }
    s->noise_level[c] = lv;
    s->noise_cnt[c] = cnt;
}

/* ---- reverb (PSX/SPU2 algorithm, half rate) ---- */
void spu_reverb_modes(const u16 mode[10][32]) { memcpy(s_reverb, mode, sizeof s_reverb); }

enum { /* work area offsets used by rv_tick */
    O_LSAME, O_LSAME1, O_RSAME, O_RSAME1, O_LDIFF, O_LDIFF1, O_RDIFF, O_RDIFF1,
    O_DLSAME, O_DRSAME, O_DLDIFF, O_DRDIFF,
    O_LC1, O_LC2, O_LC3, O_LC4, O_RC1, O_RC2, O_RC3, O_RC4,
    O_LAPF1, O_LAPF1D, O_RAPF1, O_RAPF1D, O_LAPF2, O_LAPF2D, O_RAPF2, O_RAPF2D
};
enum { V_IIR = 2, V_C1, V_C2, V_C3, V_C4, V_WALL, V_APF1, V_APF2, V_LIN = 30, V_RIN };

void spu_set_reverb_mode(Spu *s, int c, int mode) {
    SpuReverb *r = &s->rv[c];
    if (mode < 0 || mode > 9) mode = 0;
    const u16 *g = s_reverb[mode];
    int last = 0; /* the ring needs no more than its farthest place: a sample is written there first and read at the nearer ones later */
    for (int i = 10; i < 30; i++) last = g[i] > last ? g[i] : last;
    r->size = last * 4 + 4;
    if (r->size > r->room) {
        r->size = r->room;
        mode = 0;
    }
    r->mode = mode;
    memset(r->buf, 0, (size_t)r->room * sizeof(s16));
    r->pos = 0;
    r->active = 0;
    for (int i = 0; i < 32; i++) r->vol[i] = (s16)g[i];
#define A(i) ((int)g[i] * 4)
    const int o[] = {
        [O_LSAME] = A(10), [O_LSAME1] = A(10) - 1, [O_RSAME] = A(11), [O_RSAME1] = A(11) - 1,
        [O_LDIFF] = A(18), [O_LDIFF1] = A(18) - 1, [O_RDIFF] = A(19), [O_RDIFF1] = A(19) - 1,
        [O_DLSAME] = A(16), [O_DRSAME] = A(17), [O_DLDIFF] = A(24), [O_DRDIFF] = A(25),
        [O_LC1] = A(12), [O_LC2] = A(14), [O_LC3] = A(20), [O_LC4] = A(22),
        [O_RC1] = A(13), [O_RC2] = A(15), [O_RC3] = A(21), [O_RC4] = A(23),
        [O_LAPF1] = A(26), [O_LAPF1D] = A(26) - A(0), [O_RAPF1] = A(27), [O_RAPF1D] = A(27) - A(0),
        [O_LAPF2] = A(28), [O_LAPF2D] = A(28) - A(1), [O_RAPF2] = A(29), [O_RAPF2D] = A(29) - A(1)};
#undef A
    for (int i = 0; i < (int)(sizeof o / sizeof o[0]); i++) {
        int x = o[i] % r->size;
        r->ofs[i] = x < 0 ? x + r->size : x;
    }
}

void spu_set_evol(Spu *s, int c, s16 l, s16 r) {
    s->rv[c].evol_l = l;
    s->rv[c].evol_r = r;
}

static inline s16 *rv_at(const SpuReverb *r, int o) {
    int i = r->pos + r->ofs[o];
    return r->buf + (i >= r->size ? i - r->size : i);
}
static inline int mul15(int a, int b) { return (a * b) >> 15; }             /* |a| <= 0x8000 */
static inline int mul15w(int a, int b) { return (int)(((s64)a * b) >> 15); } /* a wider than 16 bit */

static inline void rv_iir(SpuReverb *r, int in, int dst, int dst1, int src) {
    const int t = *rv_at(r, dst1);
    *rv_at(r, dst) = sat16(mul15w(in + mul15(*rv_at(r, src), r->vol[V_WALL]) - t, r->vol[V_IIR]) + t);
}
static inline int rv_apf(SpuReverb *r, int in, int dst, int del, int g) {
    const int t = *rv_at(r, del);
    const int x = sat16(in - mul15(t, g));
    *rv_at(r, dst) = (s16)x;
    return mul15(x, g) + t;
}

static void rv_tick(SpuReverb *r, int lin, int rin) {
    const s16 *V = r->vol;
    const int L = mul15(lin, V[V_LIN]), R = mul15(rin, V[V_RIN]);
    rv_iir(r, L, O_LSAME, O_LSAME1, O_DLSAME);
    rv_iir(r, R, O_RSAME, O_RSAME1, O_DRSAME);
    rv_iir(r, L, O_LDIFF, O_LDIFF1, O_DRDIFF);
    rv_iir(r, R, O_RDIFF, O_RDIFF1, O_DLDIFF);
    int lo = mul15(*rv_at(r, O_LC1), V[V_C1]) + mul15(*rv_at(r, O_LC2), V[V_C2]) +
             mul15(*rv_at(r, O_LC3), V[V_C3]) + mul15(*rv_at(r, O_LC4), V[V_C4]);
    int ro = mul15(*rv_at(r, O_RC1), V[V_C1]) + mul15(*rv_at(r, O_RC2), V[V_C2]) +
             mul15(*rv_at(r, O_RC3), V[V_C3]) + mul15(*rv_at(r, O_RC4), V[V_C4]);
    lo = rv_apf(r, sat16(lo), O_LAPF1, O_LAPF1D, V[V_APF1]);
    ro = rv_apf(r, sat16(ro), O_RAPF1, O_RAPF1D, V[V_APF1]);
    lo = rv_apf(r, lo, O_LAPF2, O_LAPF2D, V[V_APF2]);
    ro = rv_apf(r, ro, O_RAPF2, O_RAPF2D, V[V_APF2]);
    r->prev_l = r->out_l;
    r->prev_r = r->out_r;
    r->out_l = sat16(lo);
    r->out_r = sat16(ro);
    if (++r->pos >= r->size) r->pos = 0;
}

static void reverb_block(SpuReverb *r, const s32 *w, s32 *out) {
    const int el = r->evol_l, er = r->evol_r;
    for (int i = 0; i < SPU_BLOCK / 2; i++) {
        out[0] += (((r->prev_l + r->out_l) / 2) * el) >> 15;
        out[1] += (((r->prev_r + r->out_r) / 2) * er) >> 15;
        rv_tick(r, sat16((w[0] + w[2]) / 2), sat16((w[1] + w[3]) / 2));
        out[2] += (r->out_l * el) >> 15;
        out[3] += (r->out_r * er) >> 15;
        w += 4;
        out += 4;
    }
}

void spu_render(Spu *s, s32 *out) {
    memset(out, 0, sizeof(s32) * SPU_BLOCK * 2);
    for (int c = 0; c < 2; c++) {
        noise_block(s, c);
        memset(s->dry, 0, sizeof s->dry);
        memset(s->wet, 0, sizeof s->wet);
        const u32 pm = s->pmon[c] & ~1u, non = s->non[c];
        const s16 *prev = NULL; /* output of the voice before, NULL = silent */
        int any = 0;
        for (int i = 0; i < 24; i++) {
            SpuVoice *v = &s->v[c * 24 + i];
            const u32 bit = 1u << i;
            if (v->env_phase == ENV_OFF) {
                prev = NULL;
                continue;
            }
            any = 1;
            const int dl = (s->vmixl[c] & bit) != 0, dr = (s->vmixr[c] & bit) != 0;
            const int wl = (s->vmixel[c] & bit) != 0, wr = (s->vmixer[c] & bit) != 0;
            if (!(non & bit) && !((pm & bit) && prev) && !(pm & (bit << 1)) && dl == dr && wl == wr && (dl | wl)) {
                if (!wl) voice_dry(s, v);
                else if (!dl) voice_wet(s, v);
                else voice_both(s, v);
                prev = NULL; /* not captured: only the next voice's PMON bit would need it */
            } else {
                s16 *o = s->mod[i & 1];
                voice_slow(s, v, (pm & bit) ? prev : NULL, (non & bit) ? s->noise : NULL, o, dl, dr, wl, wr);
                prev = o;
            }
        }
        if (any)
            for (int i = 0; i < SPU_BLOCK * 2; i++) out[i] += sat16(s->dry[i]);
        SpuReverb *r = &s->rv[c];
        if (r->mode) {
            if (!r->active && any)
                for (int i = 0; i < SPU_BLOCK * 2; i++)
                    if (s->wet[i]) { r->active = 1; break; }
            if (r->active) reverb_block(r, s->wet, out);
        }
    }
}
