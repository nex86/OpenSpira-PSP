/* SPU2 synthesis for the PSP player: same arithmetic as ../../src/spu2.c (bit exact, checked by
 * test/), but rendered voice by voice in blocks with integer maths only.
 * Nothing in here allocates memory or calls the OS after spu_init, so it can run on the Media Engine. */
#pragma once
#include "types.h"

#define SPU_VOICES 48
#define SPU_RATE 48000
#define SPU_BLOCK 200          /* frames per spu_render call (one 240 Hz driver interrupt) */
#define SPU_RAM_SIZE 0x400000u /* address space of the desktop version */
#define SPU_BANK_ADDR 0x5000u  /* the bank's sample data starts here */
#define SPU_RVB_SAMPLES 0x8000 /* the most for a ring: 4 for each place in the work area, 8191 is the last one of all modes */

enum { ENV_OFF = 0, ENV_ATTACK, ENV_DECAY, ENV_SUSTAIN, ENV_RELEASE };

typedef struct {
    u32 pos;          /* 20.12 sample position inside the block */
    u32 ssa, lsa, addr;
    int h1, h2;       /* ADPCM history */
    s32 env, env_phase, env_cnt;
    s16 voll, volr;
    u16 pitch, adsr1, adsr2;
    u8 blk_flags;
    s16 buf[4 + 28];  /* 4 samples of the previous block + the current block */
} SpuVoice;

typedef struct {
    s16 *buf;
    s32 size, pos;
    s32 ofs[32];      /* work area offsets, reduced to 0..size-1 */
    s16 vol[32];      /* coefficient registers */
    int mode, active; /* active: something was sent to the reverb since the last reset */
    s16 evol_l, evol_r;
    int out_l, out_r, prev_l, prev_r;
    s32 room;         /* samples in buf; a mode that needs more stays silent */
} SpuReverb;

typedef struct {
    const u8 *smp;    /* sample data of the one loaded bank, mapped at SPU_BANK_ADDR */
    u32 smp_size;
    SpuVoice v[SPU_VOICES];
    u32 pmon[2], non[2], vmixl[2], vmixr[2], vmixel[2], vmixer[2];
    int noise_clock[2], noise_level[2], noise_cnt[2];
    SpuReverb rv[2];
    /* scratch for one block */
    s32 dry[SPU_BLOCK * 2], wet[SPU_BLOCK * 2];
    s16 noise[SPU_BLOCK], mod[2][SPU_BLOCK];
} Spu;

void spu_init(Spu *s, const u8 *smp, u32 smp_size, s16 *reverb, s32 room); /* reverb: two rings of room samples */

void spu_set_ssa(Spu *s, int v, u32 a);
void spu_set_lsa(Spu *s, int v, u32 a);
void spu_set_pitch(Spu *s, int v, u16 p);
void spu_set_vol(Spu *s, int v, u16 l, u16 r); /* register format (15 bit) */
void spu_set_adsr(Spu *s, int v, u16 a1, u16 a2);
void spu_kon(Spu *s, int core, u32 mask);
void spu_koff(Spu *s, int core, u32 mask);
static inline int spu_envx(const Spu *s, int v) { return s->v[v].env_phase == ENV_OFF ? 0 : s->v[v].env; }
void spu_set_mix(Spu *s, int core, u32 pmon, u32 non, u32 vl, u32 vr, u32 vel, u32 ver);
void spu_set_noise(Spu *s, int core, int clk);
void spu_reverb_modes(const u16 mode[10][32]); /* before the first spu_set_reverb_mode: registers 0..31 of the modes, places (10..29) below 8192 */
void spu_set_reverb_mode(Spu *s, int core, int mode);
void spu_set_evol(Spu *s, int core, s16 l, s16 r);

/* renders SPU_BLOCK stereo frames (interleaved, not yet limited to 16 bit) into out */
void spu_render(Spu *s, s32 *out);
