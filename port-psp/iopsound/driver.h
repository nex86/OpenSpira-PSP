/* The sequencer of IOPSOUND.IRX: two songs, 24 sound effect tracks and two streams on the 48 voices of the SPU2.
 *
 * Origin: core/driver.h and core/driver.c of the user's PSP music player (the rebuilt driver, music only). This copy keeps
 * its arithmetic and sequence commands; the player's own additions (fixed note lengths, tempo control, limiter) are gone, and
 * what the game needs beyond one song is added after the driver of the game's own disc (decompilation: iop/iopsound). The
 * comments name the functions of that driver. The SPU2 (spu2.c, but for the reverb's modes) and the Media Engine helper are those
 * of the player's folder. tables.h is made by tools/sound_tables.py.
 *
 * No system calls, no allocation, no floating point. Everything here runs in the render thread, as in the driver's 240 Hz
 * interrupt; the few functions that other threads may call say so. */
#pragma once
#include "types.h"
#include "spu2.h"

#define DRV_VOICES 48
#define DRV_SONG_TRACKS 48
#define DRV_SE_TRACKS 24
#define DRV_QUEUE 0x90

/* --- the files as they are on the disc (little endian, aligned) */
typedef struct {
    u32 flags;            /* 1 stereo pair with the next one, 0x10 long sample, 0x200 last, 0x10000 key/velocity split, 0x20000 fixed key */
    u32 smp_off, loop_off;
    u16 adsr1, adsr2;
    s16 fine, tuning;     /* tuning: 1/256 semitone */
    s8 hikey, hivel;
    u8 vol, pan, reverb;
    u8 pad[7];
} WdRegion;
#define REGION_TAIL 0x80000000u /* of flags, set by the loader: only the sample's beginning is in memory */

typedef struct {
    u16 magic;            /* "WD" */
    s16 id;
    u32 size;             /* of the samples */
    u32 instruments, regions;
    u32 spu_addr;         /* 0 in the file; set when the bank is loaded */
    u32 pad[3];
    u32 instr[];          /* offset of the first region, from the start of the file */
} WdHead;

typedef struct {
    u32 magic;            /* "BGM " */
    s16 id, bank;
    u8 tracks;
    s8 reverb_mode;
    s16 reverb_depth;
    u32 volume;           /* & 0x7f */
    u32 size;
    u32 flags;            /* 0x10000: track n plays on voice n - 1 */
    u32 pad[2];
} BgmHead;                /* then per track: length (4 bytes), events */

#define SILENT_STOP 0x5030u /* a block of silence that ends the voice */

/* --- */
typedef struct DrvTrack DrvTrack;

typedef struct {
    DrvTrack *owner;
    const WdRegion *region;
    s32 *pvol, *pexpr, *ppan; /* +8 +c +10 */
    u8 kv[4];                 /* +14: key, velocity, b26, b27 */
    u8 f16;                   /* +16: 1 | 0x10 = held by an effect track, 2 = by a stream */
    u32 plfo_phase;           /* +18 */
    s32 plfo_fade, plfo_fade_cnt; /* +1c +20 */
    s16 plfo_delay;           /* +24 */
    u32 vlfo_phase;           /* +28 */
    s32 vlfo_fade, vlfo_fade_cnt; /* +2c +30 */
    s16 vlfo_delay;           /* +34 */
    s32 rnd_pitch, rnd_vol, rnd_pan; /* +38 +3c +40 */
    u32 f4c;                  /* +4c flags */
    s32 pitch;                /* +50 pitch register value */
    s32 np;                   /* +54 note pitch (key << 20) */
    int core, idx;            /* +58 */
    u32 mask;                 /* +5c */
    u32 adsr;                 /* +60 */
    u32 dirty;                /* +68 */
    s16 env;                  /* +70 */
} DrvVoice;

struct DrvTrack {
    const u8 *ptr, *start, *end;
    const u8 *loop_ptr[4];
    u16 loop_cnt[4], loop_save[4];
    s16 loop_idx;
    const WdHead *bank;    /* +18 */
    const WdRegion *instr; /* +1c: first region of the instrument or NULL */
    const s8 *scale;       /* +20 */
    u8 kv[4];              /* +24: key vel b26 b27 */
    s32 vol, vol_step, vol_cnt;    /* +28.. */
    s32 expr, expr_step, expr_cnt; /* +34.. */
    s32 pan, pan_step, pan_cnt;    /* +40.. */
    s32 v4c, v4c_step, v4c_cnt;    /* +4c.. volume of the whole effect */
    s32 se_pitch, se_pitch_step, se_pitch_cnt; /* +58.. */
    int plfo_wave;         /* +64 (0 = off, else wave + 1) */
    s32 plfo_rate, plfo_rate_step, plfo_depth, plfo_depth_step;
    s16 plfo_rate_cnt, plfo_depth_cnt;
    u16 plfo_delay; s16 plfo_fadeparam;
    int vlfo_wave;
    s32 vlfo_rate, vlfo_rate_step, vlfo_depth, vlfo_depth_step;
    s16 vlfo_rate_cnt, vlfo_depth_cnt;
    u16 vlfo_delay; s16 vlfo_fadeparam;
    int panlfo_wave;
    s32 panlfo_rate, panlfo_rate_step, panlfo_depth, panlfo_depth_step;
    u32 panlfo_phase; s32 panlfo_val;
    s16 panlfo_rate_cnt, panlfo_depth_cnt;
    s8 adsr_ovr[8];        /* +c4 */
    s32 rnd_pitch, rnd_vol, rnd_pan, rnd_delta, rnd_ar; /* +cc.. */
    s32 se_id;             /* +e0: number of the effect; separate ones have bit 31 */
    s32 se_serial;         /* +e4: the parts of one effect have the same */
    u32 e8, ec, f0;
    s32 wait;              /* +f4 */
    s32 ticks;             /* +f8: age */
    s32 pslide_cnt, pslide_step; /* +fc +100 */
    s32 porta;             /* +104 */
    u32 bank_spu;          /* +108 */
    s32 last_pitch;        /* +10c */
    s16 dofs, dofs2;       /* +120 +122 */
    s16 bend, bend_raw, detune; /* +126 +128 +12a */
    u16 f12c;
    s16 tick_acc;          /* +12e */
    s8 pscale;             /* +130 */
    s8 bend_range;         /* +133 */
    u8 bank_id, prog, fixed_voice; /* +135 +136 +137 */
    u8 prio, group;        /* +138 +139 */
};

typedef struct {
    s32 id;                /* +374: number of the music, -1 = none */
    s16 bank;              /* +37c */
    DrvTrack *tracks;
    int ntracks;           /* +38d */
    s16 active;            /* +38a */
    u32 flags;             /* +370: 1 loop, 2 end reached, 0x10 paused, 0x10000 stop after the fade, 0x20000 keep the data, 0x40000 no replay point */
    s32 tempo, tempo_step, tempo_cnt; /* +358.. */
    s32 rvb, rvb_step, rvb_cnt;       /* +364.. */
    s32 measure, mtick, tpm;          /* +c +10 +14 */
    s16 ts_num, ts_den;               /* +18 +1a */
    s32 fade, fade_step, fade_cnt;    /* +1c.. volume from outside */
    s16 counter;           /* +388 */
    s32 step;              /* +378 */
    u8 vol;                /* +38e */
    s8 first_voice;        /* +38c */
    u8 noise_clk;          /* +38f */
    u32 err;               /* +384 */
    u32 scale_sel;         /* +380 */
    const s8 *scale;       /* +8 */
    s32 skip;              /* measures that a silent pass still has to run through */
    struct { const u8 *ptr; s32 wait; u32 f0; u8 kv[4]; } snap[DRV_SONG_TRACKS]; /* the loop's start */
    s16 snap_active;
    s32 snap_meas[3]; s16 snap_ts[2];
    s32 snap_tempo[3];
} DrvSong;

typedef struct { s32 val, step, cnt; } DrvRamp;
typedef struct { DrvTrack *tr; u8 kv[4]; } DrvKey;

/* a sample stream ("VS": voices, shouts, battle effects) */
typedef struct {
    int on;                /* +1c: the voices that play it, as a mask of the core; 0 = off */
    int linear;            /* +10: 0 = the disc fills the ring, else the data lies in memory as a whole */
    const u8 *buf, *pos;   /* +3c +4 */
    int voice;             /* first of two */
    u32 flags;             /* +18: 1 stereo, 0x100 reverb */
    u32 hvol, pitch;       /* +14 +68 */
    u32 left;              /* +2c: blocks to come, from the block headers */
    u32 block;             /* +44: block of the ring, 0..15 */
    int half, state;       /* half of the SPU ring that is filled next; state: 0 plays, 1 last block given, 2 silence given */
    DrvRamp vol, pan;      /* +50 +5c */
} DrvStream;

typedef struct Driver {
    Spu *spu;              /* the registers: uncached while the Media Engine renders */
    u8 *ram;               /* the SPU2's memory, address 0 */
    DrvVoice v[DRV_VOICES];
    DrvSong song[3];       /* playing, the one before (cross fade, fast start), sound effects */
    DrvTrack song_tracks[2][DRV_SONG_TRACKS];
    DrvTrack se[DRV_SE_TRACKS];
    DrvStream st[2];       /* shout (core 0, voices 22 and 23), voice (core 1, two effect tracks) */
    DrvKey queue[DRV_QUEUE];     /* fixed voices, preferred, others */
    DrvKey skip_queue[DRV_QUEUE]; /* the same for the silent pass */
    int queue_count;       /* D_01874C */
    int voices;            /* D_018724 */
    u32 g_dirty;           /* D_0193A0 */
    u32 g_mixd;            /* D_01933C */
    u32 g_upd;             /* D_01931C */
    DrvRamp cross, tempo_mod, pitch; /* D_122460, D_122450, D_122440 */
    u32 mute[2];           /* D_018740 */
    int se_step;           /* D_019328: 120 or, with 50 pictures a second, 100 */
    int multi;             /* D_018750 */
    int scale_enable;      /* D_01871C */
    int mono;              /* D_018714 & 4 */
    int level[3];          /* the port's volumes, 0..256: music, effects, voices */
    int link_all;          /* D_018708 & 0x10000 */
    int no_reverb;         /* D_018708 & 0x100 */
    int stream_reverb;     /* D_01932C */
    int reverb_mode;
    u8 rnd_idx;
    u32 kon[2];
    u32 count;             /* interrupts */
    u16 replay[256];       /* D_0193A4: measure from which a music goes on when it is started again */
} Driver;

void drv_init(Driver *d, Spu *spu, u8 *ram, const s8 *random); /* 256 numbers, copied */
void drv_interrupt(Driver *d);          /* 1/240 s: voices, then the sequences */
void drv_streams(Driver *d);            /* then, after the commands: the streams. The registers are ready for spu_render */
void drv_silence(Driver *d);            /* everything off (command 0) */

/* music. frames = 1/60 s */
int drv_song_start(Driver *d, const BgmHead *bgm, const WdHead *bank, int measure);
void drv_song_stop(Driver *d, int id);  /* -1 = all */
void drv_song_swap(Driver *d);
void drv_song_volume(Driver *d, int id, int volume);
void drv_song_ramp(Driver *d, int id, int frames, int volume);
void drv_song_fade_out(Driver *d, int id, int frames);
void drv_pitch(Driver *d, s32 value);
void drv_mute_tracks(Driver *d, u32 low, u32 high);
void drv_pause(Driver *d, u32 what, int on);

/* effects. id -1 = all */
void drv_se_start(Driver *d, const u8 *data, const u8 *end, s32 serial, s32 id, int pan, int volume);
void drv_se_stop(Driver *d, s32 id);
enum { SE_VOLUME, SE_PAN, SE_PITCH, SE_FADE_OUT };
void drv_se_set(Driver *d, int what, s32 id, int frames, s32 value); /* frames 0 = at once */
u32 drv_se_mask(const Driver *d);

/* streams */
int drv_stream_start(Driver *d, int n, const u8 *data, int linear, int pan, int volume); /* 0 = no voices free */
void drv_stream_stop(Driver *d, int n);
void drv_stream_volume(Driver *d, int n);

void drv_reverb_mode(Driver *d, int core, int mode);
void drv_play_mode(Driver *d, int mode); /* 2 = mono */
void drv_levels(Driver *d, const volatile int *level);
void drv_bank_moved(Driver *d, u32 from, u32 to, u32 size); /* the samples have been moved inside the SPU's memory */

/* the bank and sequence tables (iops.c) */
const WdHead *iop_bank(int id);
const WdHead *iop_bank_slot(int slot);
void iop_bank_use(int what, int id);  /* func_00B5EC: 1 effect ended, 2 in use, 4 music ended */
void iop_bgm_use(int on, int id);     /* func_00C1C8 */
void iop_bgm_clear(int id);           /* func_00C7A4 */
u32 iop_tail_start(int voice, u32 ssa, int tied); /* the loop address for a REGION_TAIL */
void iop_stream_half(int half);       /* the ring's half 0 or 1 is free for the next data */
void iop_error(int bit);              /* func_00F0D4 */
void iop_spu_sync(const void *p, u32 size); /* the data cache's part of the SPU state goes to memory */
