/* IOPSOUND's sequencer - see driver.h for its origin. "FUNC_x" are the names of the player's sources, "func_x" those of the
 * decompiled driver of the game. */
#include "driver.h"
#include "tables.h"

static const u8 END_OF_TRACK[2]; /* D_018764 */
static s8 s_random[256];         /* D_018C70 */

/* ------------------------------------------------------------------ helpers */
static u8 drv_rand(Driver *d) { return (u8)s_random[d->rnd_idx++]; } /* FUNC_9a40 */

/* FUNC_2d60 */
static s32 slide_step(s32 cur, s32 target, s32 *cnt) {
    if (target == (cur >> 12)) {
        *cnt = 0;
        return 0;
    }
    s32 v = ((target - (cur >> 12)) << 12) | 0x800;
    return v / *cnt;
}

/* LFO waveforms (table 0x18a50) ; a0 = phase >> 12 */
static s32 lfo_wave(int w, u32 a0) {
    s32 v;
    switch (w & 15) {
    case 8: a0 ^= 0x200; /* fallthrough */
    case 0:
        v = T_SINE[a0 & 0x1ff];
        return (a0 & 0x200) ? -v : v;
    case 9: a0 ^= 0x200; /* fallthrough */
    case 1: {
        s32 x = (s32)((a0 & 0xff) << 8);
        switch ((a0 >> 8) & 3) {
        case 0: return x;
        case 1: return 0x10000 - x;
        case 2: return -x;
        default: return x - 0x10000;
        }
    }
    case 2: return ((s32)(a0 << 22) >> 24) << 8;
    case 10: return ((s32)((~a0) << 22) >> 24) << 8;
    case 4: return (s32)s_random[(a0 >> 8) & 0xff] << 8;
    case 12: return (s32)s_random[((a0 >> 8) & 0xff) ^ 0x40] << 8;
    case 11: case 13: case 14: case 15: a0 ^= 0x200; /* fallthrough */
    default: /* 3,5,6,7 square */
        return (a0 & 0x200) ? -0x10000 : 0x10000;
    }
}

/* FUNC_13d4 */
static s32 pitch_calc(s32 np, s32 cents, s32 tuning, s32 scale) {
    s32 n = (np >> 12) + cents + tuning;
    s32 oct = 0;
    while (n < 0) {
        n += 0xc00;
        oct--;
    }
    s32 s = (n >> 8) & 0x7f;
    oct += s / 12;
    s %= 12;
    s32 f = n & 0xff;
    u32 sh = (u32)(10 - oct) & 31;
    u32 v = ((T_SEMI[s] >> sh) * T_FINE[f]) >> 16;
    s32 r = (s32)v;
    if (scale) {
        if (scale > 0) r += (r * (scale + 1)) >> 7;
        else r = (r * (scale & 0xff)) >> 8;
    }
    return r;
}

static u8 rd_b(DrvTrack *t) {
    if (t->ptr >= t->end) return 0;
    return *t->ptr++;
}
static u8 pk_b(DrvTrack *t, int o) { return (t->ptr + o < t->end) ? t->ptr[o] : 0; }
/* FUNC_6318 */
static s32 rd_var(DrvTrack *t) {
    u32 v = 0;
    while (t->ptr < t->end) {
        u8 c = *t->ptr++;
        v = (v << 7) | (c & 0x7f);
        if (!(c & 0x80)) break;
    }
    return (s32)v;
}
static s32 peek_var(const DrvTrack *t, const u8 **pp) {
    const u8 *p = t->ptr;
    u32 v = 0;
    while (p < t->end) {
        u8 c = *p++;
        v = (v << 7) | (c & 0x7f);
        if (!(c & 0x80)) break;
    }
    *pp = p;
    return (s32)v;
}

static int region_tuning(const WdRegion *r) { return r ? r->tuning : 0; }
static u32 region_adsr(const WdRegion *r) { return r ? ((u32)r->adsr1 | ((u32)r->adsr2 << 16)) : 0x5fc000ffu; }

#define FOR_TRACK_VOICES(d, tr, vv) \
    for (DrvVoice *vv = (d)->v; vv < (d)->v + DRV_VOICES; vv++) if (vv->owner == (tr))

static void voice_repitch(Driver *d, DrvTrack *tr, DrvVoice *v, s32 bend) {
    s32 base = v->np + ((v->f16 & 3) ? tr->se_pitch : d->pitch.val);
    v->pitch = pitch_calc(base, tr->detune + bend, region_tuning(v->region), tr->pscale);
}

/* FUNC_53d4 */
static void track_repitch(Driver *d, DrvTrack *tr, s32 bend) {
    FOR_TRACK_VOICES(d, tr, v) {
        voice_repitch(d, tr, v, bend);
        v->dirty |= 1;
    }
}

static void spu_adsr(Driver *d, DrvVoice *v) {
    spu_set_adsr(d->spu, v->core * 24 + v->idx, (u16)v->adsr, (u16)(v->adsr >> 16));
}

/* ------------------------------------------------------------------ key on / off */
/* FUNC_2df0, func_002D50: queue a key on. q = the queue of the interrupt or of the silent pass */
static void key_on(Driver *d, DrvKey *q, DrvTrack *tr) {
    int lo, hi;
    if (tr->kv[2] & 0x11) {
        lo = tr->fixed_voice;
        hi = lo + 1;
        if (lo >= DRV_VOICES || (q[lo].tr && q[lo].tr != tr)) goto out;
    } else if (tr->kv[2] & 0x20) {
        lo = 0x30;
        hi = 0x60;
    } else {
        lo = 0x60;
        hi = 0x90;
    }
    for (int i = lo; i < hi; i++) {
        if (!q[i].tr || hi - lo == 1) {
            q[i].tr = tr;
            memcpy(q[i].kv, tr->kv, 4);
            if (q == d->queue) d->queue_count++;
            break;
        }
    }
out:
    if (q == d->queue) d->voices++;
    tr->e8 |= 1;
}

/* FUNC_2f90, func_002E70 */
static void key_off(Driver *d, DrvKey *q, DrvTrack *tr) {
    if (tr->f0 & 0x80000) return; /* tie */
    s8 key = (s8)tr->kv[0];
    tr->pslide_cnt = 0;
    for (int i = 0; i < DRV_QUEUE; i++)
        if (q[i].tr == tr && (s8)q[i].kv[0] == key) q[i].tr = NULL;
    FOR_TRACK_VOICES(d, tr, v) {
        if ((s8)v->kv[0] == key) v->f4c |= 2;
    }
    tr->e8 &= ~1u;
}

/* func_002D20 */
static void queue_remove(Driver *d, const DrvTrack *tr) {
    for (int i = 0; i < DRV_QUEUE; i++)
        if (d->queue[i].tr == tr) d->queue[i].tr = NULL;
}

/* FUNC_1120, func_001140: voice allocation */
static DrvVoice *voice_alloc(Driver *d, DrvTrack *tr) {
    DrvVoice *a1, *best = NULL, *const end = d->v + DRV_VOICES;
    if (tr->kv[2] & 0x11) {
        if (tr->fixed_voice >= DRV_VOICES) return NULL;
        a1 = &d->v[tr->fixed_voice];
        if (!(tr->kv[2] & 1) && a1->owner && a1->owner != tr) return NULL;
    } else {
        int start = (tr->kv[2] & 0x20) ? 0 : d->song[0].first_voice;
        if (start < 0 || start >= DRV_VOICES) start = 0;
        s16 bestv = 0x7fff;
        for (a1 = &d->v[start]; a1 < end && a1->env > 0; a1++) {
            if (a1->env < bestv) {
                best = a1;
                bestv = a1->env;
            }
        }
        if (a1 == end) {
            d->song[0].err |= 2;
            a1 = best;
        }
    }
    if (a1) a1->env = 0x7fff;
    return a1;
}

/* FUNC_1c98, func_001C70 */
static const WdRegion *region_select(const WdRegion *r, const u8 *kv) {
    if (r->flags & 0x30000) {
        while (!(r->flags & 0x200) && r->hikey < (s8)kv[0]) r += (r->flags & 1) ? 2 : 1;
        const s8 hk = r->hikey;
        while (!(r->flags & 0x200) && r->hivel < (s8)kv[1] && r->hikey == hk) r += (r->flags & 1) ? 2 : 1;
    }
    return r;
}
/* FUNC_1d48: note start */
static void note_start(Driver *d, DrvTrack *tr, DrvVoice *v, const u8 *kv) {
    const WdRegion *rg = v->region;
    v->owner = tr;
    if (tr->porta && tr->last_pitch >= 0) {
        s32 lp = tr->last_pitch & ~0xfff;
        tr->last_pitch = lp;
        v->np = lp;
        tr->pslide_cnt = tr->porta;
        tr->pslide_step = slide_step(0, ((s32)(s8)kv[0] << 8) - (lp >> 12), &tr->pslide_cnt);
    } else {
        tr->last_pitch = (s32)(s8)kv[0] << 20;
        if (rg && (rg->flags & 0x20000)) {
            v->np = (s32)(s8)rg->hikey << 20;
        } else {
            v->np = (s32)(s8)kv[0] << 20;
            if (tr->scale) {
                s32 k = v->np >> 20;
                k = k - (k / 12) * 12;
                if (k >= 0 && k < 12) v->np += (s32)tr->scale[k] << 20;
            }
        }
    }
    v->pvol = &tr->vol;
    v->pexpr = &tr->expr;
    v->ppan = &tr->pan;
    memcpy(v->kv, kv, 4);
    v->adsr = region_adsr(tr->instr);
    v->f4c = tr->e8;
    if (rg && rg->reverb) {
        v->f4c &= ~0x3c00u;
        v->f4c |= (rg->reverb == 1) ? 0x3000 : 0x3c00;
    }
    d->g_upd |= 1;
    s32 base = v->np + ((v->f16 & 3) ? tr->se_pitch : d->pitch.val);
    v->pitch = pitch_calc(base, tr->detune + tr->bend, region_tuning(rg), tr->pscale);
    int skip_lfo = 0;
    if (tr->f0 & 0x100000) {
        if (tr->kv[2] & 0x11) skip_lfo = (tr->f0 & 0x280000) != 0;
        else skip_lfo = (tr->f0 & 0x80000) != 0;
    }
    if (!skip_lfo) {
        if (tr->plfo_wave) {
            v->plfo_delay = (s16)tr->plfo_delay;
            s32 r = tr->plfo_rate >> 12, x = 0x100;
            if (r) x = 0x100 / r;
            v->plfo_fade = tr->plfo_fadeparam ? x * (tr->plfo_fadeparam * 4) : 0;
            v->plfo_fade_cnt = 0;
            v->plfo_phase = 0;
        }
        if (tr->vlfo_wave) {
            v->vlfo_delay = (s16)tr->vlfo_delay;
            s32 r = tr->vlfo_rate >> 12, x = 0x100;
            if (r) x = 0x100 / r;
            v->vlfo_fade = tr->vlfo_fadeparam ? x * (tr->vlfo_fadeparam * 4) : 0;
            v->vlfo_fade_cnt = 0;
            v->vlfo_phase = 0;
        }
    }
    if (v->f4c & 0x4000) {
        u32 r8 = drv_rand(d) & 0xff;
        s32 t = v->pitch * tr->rnd_pitch;
        t = t * (s32)(r8 + 1);
        v->rnd_pitch = (r8 & 0x80) ? -(t >> 16) : (t >> 15);
    } else v->rnd_pitch = 0;
    v->rnd_vol = (v->f4c & 0x8000) ? (tr->rnd_vol * (s8)drv_rand(d)) >> 8 : 0;
    v->rnd_pan = (v->f4c & 0x10000) ? (tr->rnd_pan * (s8)drv_rand(d)) >> 8 : 0;
    int vi = v->core * 24 + v->idx;
    u32 ssa = (rg ? rg->smp_off : 0) + tr->bank_spu;
    spu_set_ssa(d->spu, vi, ssa);
    if (rg && (rg->flags & REGION_TAIL)) spu_set_lsa(d->spu, vi, iop_tail_start(vi, ssa, (tr->f0 & 0x180000) == 0x180000));
    else spu_set_lsa(d->spu, vi, (rg && (rg->flags & 0x10)) ? ssa + 0x2000 : ssa + (rg ? rg->loop_off : 0));
    u32 a = region_adsr(rg);
    const s8 *o = tr->adsr_ovr;
    if (!(o[0] & 0x80)) a = (a & 0xffff80ffu) | ((u32)(u8)o[0] << 8);
    if (!(o[1] & 0x80)) a = (a & 0xffffff0fu) | ((u32)(u8)o[1] << 4);
    if (!(o[2] & 0x80)) a = (a & 0xfffffff0u) | (u32)(u8)o[2];
    if (!(o[3] & 0x80)) a = (a & 0xe03fffffu) | ((u32)(u8)o[3] << 22);
    if (!(o[4] & 0x80)) a = (a & 0xffe0ffffu) | ((u32)(u8)o[4] << 16);
    if (!(o[5] & 0x80)) a = (a & 0xffff7fffu) | ((u32)((u8)o[5] & 4) << 13);
    if (!(o[6] & 0x80)) a = (a & 0x1fffffffu) | ((u32)((u8)o[6] & 6) << 29);
    if (!(o[7] & 0x80)) a = (a & 0xffdfffffu) | ((u32)((u8)o[7] & 4) << 19);
    if (v->f4c & 0x40000) {
        s32 ar = (a >> 8) & 0x7f;
        ar += (tr->rnd_ar * (s8)drv_rand(d)) >> 8;
        ar = clampi(ar, 0, 0x7f);
        a = (a & 0xffff80ffu) | ((u32)ar << 8);
    }
    v->adsr = a;
    spu_adsr(d, v);
    if ((tr->f0 & 0x180000) != 0x180000) {
        tr->f0 |= 0x100000;
        d->kon[v->core] |= v->mask;
    }
    v->dirty |= 3;
}

/* FUNC_2490, func_002468 */
static DrvVoice *voice_keyon(Driver *d, DrvTrack *tr, const u8 *kv) {
    DrvVoice *v = NULL;
    if (tr->f0 & 0x80000) {
        FOR_TRACK_VOICES(d, tr, x) {
            v = x;
            break;
        }
    }
    if (!v) v = voice_alloc(d, tr);
    if (!v) return NULL;
    v->region = region_select(tr->instr, kv);
    note_start(d, tr, v, kv);
    if ((v->region->flags & 1) && !(tr->kv[2] & 0x11)) {
        const WdRegion *second = v->region + 1;
        v->f4c |= 0x40;
        v = voice_alloc(d, tr);
        if (v) { /* the original sets flag 0x80 for it, too, but note_start writes over it: the region's own pan counts */
            v->region = second;
            note_start(d, tr, v, kv);
        }
    }
    d->g_upd |= 1;
    return v;
}

/* ------------------------------------------------------------------ end of a track or a song */
static DrvSong *song_of(Driver *d, const DrvTrack *tr) {
    for (int i = 0; i < 2; i++)
        if (d->song[i].tracks && tr >= d->song[i].tracks && tr < d->song[i].tracks + d->song[i].ntracks) return &d->song[i];
    return NULL;
}

/* FUNC_3314, func_0031D8 */
static void track_end(Driver *d, DrvSong *s, DrvKey *q, DrvTrack *tr) {
    tr->f0 = 0;
    key_off(d, q, tr);
    FOR_TRACK_VOICES(d, tr, v) v->f16 &= (u8)~0x11;
    tr->ptr = NULL;
    if (s == &d->song[2]) {
        if (tr->bank) iop_bank_use(1, tr->bank->id);
        return;
    }
    if (--s->active == 0 && !(s->flags & 1)) {
        for (DrvVoice *v = d->v; v < d->v + DRV_VOICES; v++) {
            if (v->owner && song_of(d, v->owner) == s) {
                v->f4c = (v->f4c & ~0xdu) | 2;
                v->owner = NULL;
            }
        }
        iop_bgm_use(0, s->id);
        iop_bank_use(4, s->bank);
        s->id = -1;
        s->err = 0;
    }
}

/* ------------------------------------------------------------------ commands */
/* func_0033BC. ticks = length of the running step */
static void cmd_loop_point(DrvSong *s, DrvTrack *tr, s32 ticks) {
    if (tr != s->tracks + 1) return;
    s->flags |= 1;
    const s32 delta = 1 - tr->wait;
    for (int i = 0; i < s->ntracks; i++) {
        const DrvTrack *t = &s->tracks[i];
        s->snap[i].ptr = t->ptr;
        s->snap[i].wait = t->wait + delta;
        s->snap[i].f0 = t->f0;
        memcpy(s->snap[i].kv, t->kv, 4);
        if (t == tr) s->snap[i].wait += peek_var(tr, &s->snap[i].ptr);
        else if (t > tr) s->snap[i].wait -= ticks;
    }
    s->snap_active = s->active;
    s->snap_meas[0] = s->measure;
    s->snap_meas[1] = s->mtick - delta;
    s->snap_meas[2] = s->tpm;
    s->snap_ts[0] = s->ts_num;
    s->snap_ts[1] = s->ts_den;
    s->snap_tempo[0] = s->tempo;
    s->snap_tempo[1] = s->tempo_step;
    s->snap_tempo[2] = s->tempo_cnt;
}

static void adsr_cmd(Driver *d, DrvTrack *tr, int which, u8 val) {
    tr->adsr_ovr[which] = (s8)val;
    FOR_TRACK_VOICES(d, tr, v) {
        u32 a = v->adsr;
        switch (which) {
        case 0: a = (a & 0xffff80ffu) | ((u32)val << 8); break;
        case 1: a = (a & 0xffffff0fu) | ((u32)val << 4); break;
        case 2: a = (a & 0xfffffff0u) | val; break;
        case 3: a = (a & 0xe03fffffu) | ((u32)val << 22); break;
        case 4: a = (a & 0xffe0ffffu) | ((u32)val << 16); break;
        case 5: a = (a & 0xffff7fffu) | ((u32)(val & 4) << 13); break;
        case 6: a = (a & 0x1fffffffu) | ((u32)(val & 6) << 29); break;
        case 7: a = (a & 0xffdfffffu) | ((u32)(val & 4) << 19); break;
        }
        v->adsr = a;
        spu_adsr(d, v);
    }
}

static s32 vol_value(u8 b) {
    s32 v = (s32)(s8)b << 19;
    if (v > 0) v += 0x7f000;
    return v;
}
static s32 vol_target(u8 b) {
    s32 v = (s32)(s8)b << 7;
    if (v > 0) v += 0x7f;
    return v;
}
static s32 cnt_var(DrvTrack *tr) {
    s32 c = rd_var(tr);
    return c ? c : 1;
}
static s32 cnt_b(u8 b) { return b ? b : 0x100; }

static void lfo_voice_init(DrvTrack *tr, DrvVoice *v, int which) {
    s32 r, x = 0x100;
    if (which == 0) {
        v->plfo_delay = (s16)tr->plfo_delay;
        r = tr->plfo_rate >> 12;
        if (r) x = 0x100 / r;
        v->plfo_fade = tr->plfo_fadeparam ? x * (tr->plfo_fadeparam * 4) : 0;
        v->plfo_fade_cnt = 0;
        v->plfo_phase = 0;
    } else {
        v->vlfo_delay = (s16)tr->vlfo_delay;
        r = tr->vlfo_rate >> 12;
        if (r) x = 0x100 / r;
        v->vlfo_fade = tr->vlfo_fadeparam ? x * (tr->vlfo_fadeparam * 4) : 0;
        v->vlfo_fade_cnt = 0;
        v->vlfo_phase = 0;
    }
}

/* executes one command at tr->ptr (handler table D_017500) */
static void track_cmd(Driver *d, DrvSong *s, DrvKey *q, DrvTrack *tr, s32 ticks) {
    int c = rd_b(tr);
    if (c & 0x80) {
        c = 0;
        iop_error(28);
    }
    u8 a, b;
    s32 cnt, x;
    switch (c) {
    case 0x01:
        if (s->flags & 0x200) {
            tr->ec |= 0x100;
            s->tracks[0].wait++;
        }
        break;
    case 0x02: if (s < &d->song[2]) cmd_loop_point(s, tr, ticks); break;
    case 0x03:
        s->flags |= 2;
        break;
    case 0x04:
        tr->loop_idx = (s16)((tr->loop_idx + 1) & 3);
        tr->loop_ptr[tr->loop_idx] = tr->ptr;
        tr->loop_save[tr->loop_idx] = tr->f12c;
        tr->loop_cnt[tr->loop_idx] = 0;
        break;
    case 0x05: {
        int n = rd_b(tr);
        if (!n) n = 0x100;
        int i = tr->loop_idx & 3;
        tr->loop_cnt[i]++;
        if ((s16)tr->loop_cnt[i] == n) tr->loop_idx = (s16)((tr->loop_idx - 1) & 3);
        else {
            tr->ptr = tr->loop_ptr[i];
            tr->f12c = tr->loop_save[i];
        }
        break;
    }
    case 0x06:
        tr->ptr = tr->loop_ptr[tr->loop_idx & 3];
        tr->f12c = tr->loop_save[tr->loop_idx & 3];
        break;
    case 0x08:
        s->tempo = (s32)rd_b(tr) << 12;
        s->tempo_step = s->tempo_cnt = 0;
        break;
    case 0x09:
        cnt = cnt_b(pk_b(tr, 0));
        s->tempo_step = slide_step(s->tempo, pk_b(tr, 1), &cnt);
        s->tempo_cnt = cnt;
        tr->ptr += 2;
        break;
    case 0x0a:
        s->rvb = (s32)(s8)rd_b(tr) << 12;
        s->rvb_step = s->rvb_cnt = 0;
        d->g_upd |= 4;
        break;
    case 0x0b:
        cnt = cnt_b(pk_b(tr, 0));
        s->rvb_step = slide_step(s->rvb, (s8)pk_b(tr, 1), &cnt);
        s->rvb_cnt = cnt;
        tr->ptr += 2;
        break;
    case 0x0c:
        s->ts_num = pk_b(tr, 0);
        b = pk_b(tr, 1);
        if (!b) b = 1;
        s->tpm = (0xc0 / b) * s->ts_num;
        s->ts_den = b;
        tr->ptr += 2;
        break;
    case 0x0d:
        a = rd_b(tr) & 0x1f;
        s->scale_sel = a;
        s->scale = T_SCALE_DATA + T_SCALE_OFF[a];
        if (d->scale_enable)
            for (int i = 0; i < s->ntracks; i++) s->tracks[i].scale = s->scale;
        break;
    case 0x10: key_on(d, q, tr); break;
    case 0x11: tr->kv[0] = rd_b(tr); tr->kv[1] = rd_b(tr); key_on(d, q, tr); break;
    case 0x12: tr->kv[0] = rd_b(tr); key_on(d, q, tr); break;
    case 0x13: tr->kv[1] = rd_b(tr); key_on(d, q, tr); break;
    case 0x18: key_off(d, q, tr); break;
    case 0x19: tr->kv[0] = pk_b(tr, 0); tr->ptr += 2; key_off(d, q, tr); break;
    case 0x1a: tr->kv[0] = rd_b(tr); key_off(d, q, tr); break;
    case 0x1b: tr->ptr++; key_off(d, q, tr); break;
    case 0x20: /* func_003AE4 */
        a = rd_b(tr);
        if (tr->bank) {
            if (a < tr->bank->instruments) {
                tr->instr = (const WdRegion *)((const u8 *)tr->bank + tr->bank->instr[a]);
                memset(tr->adsr_ovr, 0xff, 8);
                tr->bank_spu = tr->bank->spu_addr;
            } else {
                tr->instr = NULL;
                s->err |= 1;
            }
        } else tr->bank_spu = 0;
        tr->bank_id = 0x10;
        tr->prog = a;
        break;
    case 0x21: { /* func_003B68: a bank by its slot */
        a = rd_b(tr);
        b = rd_b(tr);
        const WdHead *bk = iop_bank_slot(a);
        if (bk && b < bk->instruments) {
            tr->instr = (const WdRegion *)((const u8 *)bk + bk->instr[b]);
            memset(tr->adsr_ovr, 0xff, 8);
            tr->bank_spu = bk->spu_addr;
        } else tr->bank_spu = 0;
        tr->bank_id = a;
        tr->prog = b;
        break;
    }
    case 0x22:
        tr->vol = vol_value(rd_b(tr));
        tr->vol_step = tr->vol_cnt = 0;
        d->g_dirty |= 2;
        break;
    case 0x23:
        cnt = cnt_var(tr);
        tr->vol_step = slide_step(tr->vol, vol_target(rd_b(tr)), &cnt);
        tr->vol_cnt = cnt;
        break;
    case 0x24:
        tr->expr = vol_value(rd_b(tr));
        tr->expr_step = tr->expr_cnt = 0;
        d->g_dirty |= 2;
        break;
    case 0x25:
        cnt = cnt_var(tr);
        tr->expr_step = slide_step(tr->expr, vol_target(rd_b(tr)), &cnt);
        tr->expr_cnt = cnt;
        break;
    case 0x26:
        tr->pan = ((s32)(s8)rd_b(tr) + 64) << 12; /* this driver counts from 0x40 on */
        tr->pan_step = tr->pan_cnt = 0;
        if (!tr->panlfo_wave) tr->panlfo_val = 0;
        d->g_dirty |= 2;
        break;
    case 0x27:
        cnt = cnt_var(tr);
        if (!tr->panlfo_wave) {
            tr->pan += tr->panlfo_val << 12;
            tr->panlfo_val = 0;
        }
        tr->pan_step = slide_step(tr->pan, (s8)rd_b(tr) + 64, &cnt);
        tr->pan_cnt = cnt;
        break;
    case 0x28: tr->porta = rd_var(tr); break;
    case 0x29: tr->porta = 0; tr->last_pitch = -1; break;
    case 0x2a: tr->f0 = (tr->f0 | 0x80000) & ~0x100000u; break;
    case 0x2b: tr->f0 &= ~0x80000u; break;
    case 0x2c: {
        cnt = cnt_var(tr);
        s32 tgt = (s32)(s8)rd_b(tr) << 8;
        tr->pslide_step = slide_step(0, tgt, &cnt);
        tr->pslide_cnt = cnt;
        tr->last_pitch &= ~0xfff;
        FOR_TRACK_VOICES(d, tr, v) v->np &= ~0xfff;
        break;
    }
    case 0x2e: tr->f0 |= 0x200000; break;
    case 0x2f: tr->f0 &= ~0x200000u; break;
    case 0x30:
        memset(tr->adsr_ovr, 0xff, 8);
        FOR_TRACK_VOICES(d, tr, v) {
            v->adsr = region_adsr(v->region);
            spu_adsr(d, v);
        }
        break;
    case 0x31: adsr_cmd(d, tr, 0, rd_b(tr)); break;
    case 0x32: adsr_cmd(d, tr, 1, rd_b(tr)); break;
    case 0x33: adsr_cmd(d, tr, 2, rd_b(tr)); break;
    case 0x34: adsr_cmd(d, tr, 3, rd_b(tr)); break;
    case 0x35: adsr_cmd(d, tr, 4, rd_b(tr)); break;
    case 0x36: adsr_cmd(d, tr, 5, rd_b(tr)); break;
    case 0x37: adsr_cmd(d, tr, 6, rd_b(tr)); break;
    case 0x38: adsr_cmd(d, tr, 7, rd_b(tr)); break;
    case 0x39:
        a = rd_b(tr);
        b = rd_b(tr);
        tr->adsr_ovr[1] = (s8)a;
        tr->adsr_ovr[2] = (s8)b;
        FOR_TRACK_VOICES(d, tr, v) {
            v->adsr = (((v->adsr & 0xffffff0fu) | ((u32)a << 4)) & 0xfffffff0u) | b;
            spu_adsr(d, v);
        }
        break;
    case 0x3c:
        a = rd_b(tr);
        if (a) {
            tr->e8 |= 4;
            FOR_TRACK_VOICES(d, tr, v) v->f4c |= 4;
        } else {
            tr->e8 &= ~4u;
            FOR_TRACK_VOICES(d, tr, v) v->f4c &= ~4u;
        }
        break;
    case 0x3d: s->first_voice = (s8)rd_b(tr); break;
    case 0x3e: a = rd_b(tr); if (a) tr->kv[2] |= 0x20; else tr->kv[2] &= 0xdf; break;
    case 0x3f: a = rd_b(tr); if (a) tr->kv[2] |= 0x10; else tr->kv[2] &= 0xef; break;
    /* pitch LFO */
    case 0x40:
        tr->plfo_depth = (s32)pk_b(tr, 0) << 12;
        tr->plfo_rate = 0x100000 / cnt_b(pk_b(tr, 1));
        tr->plfo_wave = (pk_b(tr, 2) & 15) + 1;
        tr->plfo_depth_cnt = tr->plfo_rate_cnt = 0;
        tr->ptr += 3;
        FOR_TRACK_VOICES(d, tr, v) lfo_voice_init(tr, v, 0);
        break;
    case 0x41: tr->plfo_wave = 0; break;
    case 0x42: tr->plfo_depth = (s32)rd_b(tr) << 12; tr->plfo_depth_cnt = 0; break;
    case 0x43:
        cnt = cnt_var(tr);
        tr->plfo_depth_step = slide_step(tr->plfo_depth, rd_b(tr), &cnt);
        tr->plfo_depth_cnt = (s16)cnt;
        break;
    case 0x44: tr->plfo_rate = 0x100000 / cnt_b(rd_b(tr)); tr->plfo_rate_cnt = 0; break;
    case 0x45:
        cnt = cnt_var(tr);
        x = 0x100 / cnt_b(rd_b(tr));
        tr->plfo_rate_step = slide_step(tr->plfo_rate, x, &cnt);
        tr->plfo_rate_cnt = (s16)cnt;
        break;
    case 0x46: tr->plfo_wave = (rd_b(tr) & 15) + 1; break;
    case 0x47: tr->plfo_delay = rd_b(tr); tr->plfo_fadeparam = rd_b(tr); break;
    /* volume LFO */
    case 0x48:
        tr->vlfo_depth = (s32)pk_b(tr, 0) << 12;
        tr->vlfo_rate = 0x100000 / cnt_b(pk_b(tr, 1));
        tr->vlfo_wave = (pk_b(tr, 2) & 15) + 1;
        tr->vlfo_depth_cnt = tr->vlfo_rate_cnt = 0;
        tr->ptr += 3;
        FOR_TRACK_VOICES(d, tr, v) lfo_voice_init(tr, v, 1);
        break;
    case 0x49: tr->vlfo_wave = 0; break;
    case 0x4a: tr->vlfo_depth = (s32)rd_b(tr) << 12; tr->vlfo_depth_cnt = 0; break;
    case 0x4b:
        cnt = cnt_var(tr);
        tr->vlfo_depth_step = slide_step(tr->vlfo_depth, rd_b(tr), &cnt);
        tr->vlfo_depth_cnt = (s16)cnt;
        break;
    case 0x4c: tr->vlfo_rate = 0x100000 / cnt_b(rd_b(tr)); tr->vlfo_rate_cnt = 0; break;
    case 0x4d:
        cnt = cnt_var(tr);
        x = 0x100 / cnt_b(rd_b(tr));
        tr->vlfo_rate_step = slide_step(tr->vlfo_rate, x, &cnt);
        tr->vlfo_rate_cnt = (s16)cnt;
        break;
    case 0x4e: tr->vlfo_wave = (rd_b(tr) & 15) + 1; break;
    case 0x4f: tr->vlfo_delay = rd_b(tr); tr->vlfo_fadeparam = rd_b(tr); break;
    /* pan LFO */
    case 0x50:
        tr->panlfo_depth = (s32)pk_b(tr, 0) << 12;
        tr->panlfo_rate = 0x100000 / cnt_b(pk_b(tr, 1));
        tr->panlfo_wave = (pk_b(tr, 2) & 15) + 1;
        tr->panlfo_val = 0;
        tr->panlfo_phase = 0;
        tr->panlfo_depth_cnt = tr->panlfo_rate_cnt = 0;
        tr->ptr += 3;
        break;
    case 0x51: tr->panlfo_wave = 0; break;
    case 0x52: tr->panlfo_depth = (s32)rd_b(tr) << 12; tr->panlfo_depth_cnt = 0; break;
    case 0x53:
        cnt = cnt_var(tr);
        tr->panlfo_depth_step = slide_step(tr->panlfo_depth, rd_b(tr), &cnt);
        tr->panlfo_depth_cnt = (s16)cnt;
        break;
    case 0x54: tr->panlfo_rate = 0x100000 / cnt_b(rd_b(tr)); tr->panlfo_rate_cnt = 0; break;
    case 0x55:
        cnt = cnt_var(tr);
        x = 0x100 / cnt_b(rd_b(tr));
        tr->panlfo_rate_step = slide_step(tr->panlfo_rate, x, &cnt);
        tr->panlfo_rate_cnt = (s16)cnt;
        break;
    case 0x56: tr->panlfo_wave = (rd_b(tr) & 15) + 1; break;
    case 0x58: tr->pscale = (s8)rd_b(tr); d->g_dirty |= 1; break;
    case 0x59: tr->pscale = (s8)(tr->pscale + rd_b(tr)); d->g_dirty |= 1; break;
    case 0x5a: tr->detune = (s16)((u16)rd_b(tr) << 8); break;
    case 0x5b: tr->detune = (s16)(tr->detune + ((s32)(s8)rd_b(tr) << 8)); break;
    case 0x5c:
        a = rd_b(tr);
        b = rd_b(tr);
        tr->bend_raw = (s16)(a + (b << 7) - 0x2000);
        tr->bend = (s16)((tr->bend_raw * tr->bend_range) >> 5);
        track_repitch(d, tr, tr->bend);
        break;
    case 0x5d:
        tr->bend_range = (s8)rd_b(tr);
        tr->bend = (s16)((tr->bend_raw * tr->bend_range) >> 5);
        track_repitch(d, tr, tr->bend);
        break;
    case 0x60: tr->e8 |= 0x3c00; d->g_mixd = 1; break;
    case 0x61: tr->e8 = (tr->e8 & ~0x3000u) | 0xc00; d->g_mixd = 1; break;
    case 0x62: {
        u32 f = tr->e8 & ~0x3c00u;
        a = rd_b(tr);
        b = rd_b(tr);
        f |= (a == 1) ? 0x1000 : (a == 2) ? 0x1400 : 0x400;
        f |= (b == 1) ? 0x2000 : (b == 2) ? 0x2800 : 0x800;
        tr->e8 = f;
        d->g_mixd = 1;
        break;
    }
    case 0x64: tr->e8 |= 0x200; d->g_mixd = 1; break;
    case 0x65: tr->e8 &= ~0x200u; d->g_mixd = 1; break;
    case 0x68: tr->e8 |= 0x100; d->g_mixd = 1; break;
    case 0x69: tr->e8 &= ~0x100u; d->g_mixd = 1; break;
    case 0x6c:
        a = rd_b(tr);
        if (a < 0x40) s->noise_clk = a;
        else if (a < 0x60) s->noise_clk = (u8)((s->noise_clk + (a & 0x1f) + 1) & 0x3f);
        else s->noise_clk = (u8)((s->noise_clk + (a & 0x1f) - 0x20) & 0x3f);
        d->g_upd |= 2;
        break;
    case 0x70: {
        s8 sb = (s8)rd_b(tr);
        tr->dofs = sb ? (s16)(tr->dofs + sb) : 0;
        tr->dofs2 = 0;
        tr->dofs = (s16)clampi(tr->dofs, -9999, 9999);
        break;
    }
    case 0x71:
        a = rd_b(tr);
        tr->dofs = 0;
        tr->dofs2 = a ? (s16)(tr->dofs2 + a) : 0;
        tr->dofs2 = (s16)clampi(tr->dofs2, -9999, 9999);
        break;
    case 0x78: {
        a = rd_b(tr);
        b = rd_b(tr);
        s32 n = b ? b + 1 : 0x100;
        switch (a) {
        case 1: tr->rnd_vol = n; tr->e8 |= 0x8000; break;
        case 2: tr->rnd_pan = n; tr->e8 |= 0x10000; break;
        case 3: tr->rnd_delta = n; tr->e8 |= 0x20000; break;
        case 4: tr->rnd_ar = n; tr->e8 |= 0x40000; break;
        default: tr->rnd_pitch = n; tr->e8 |= 0x4000; break;
        }
        break;
    }
    case 0x79:
        a = rd_b(tr);
        switch (a) {
        case 1: tr->e8 &= ~0x8000u; break;
        case 2: tr->e8 &= ~0x10000u; break;
        case 3: tr->e8 &= ~0x20000u; break;
        case 4: tr->e8 &= ~0x40000u; break;
        default: tr->e8 &= ~0x4000u; break;
        }
        break;
    case 0x7f: break;
    default: /* 0x00 and all unused handlers: end of track */
        track_end(d, s, q, tr);
        break;
    }
}

/* FUNC_59a0, func_0057A0 and func_005BFC: per tick slides */
static void track_slides(Driver *d, DrvTrack *tr, s32 n) {
    tr->ticks += n;
#define SLIDE(val, step, cnt, flag)            \
    if (cnt) {                                 \
        s32 k = n < cnt ? n : cnt;             \
        cnt -= k;                              \
        d->g_dirty |= flag;                    \
        val += step * k;                       \
    }
    SLIDE(tr->vol, tr->vol_step, tr->vol_cnt, 2);
    SLIDE(tr->expr, tr->expr_step, tr->expr_cnt, 2);
    SLIDE(tr->pan, tr->pan_step, tr->pan_cnt, 2);
    if (tr->v4c_cnt) { /* effects only */
        s32 k = n < tr->v4c_cnt ? n : tr->v4c_cnt;
        tr->v4c_cnt -= k;
        if (!tr->v4c_cnt && (tr->ec & 0x100)) { /* faded out */
            tr->ptr = END_OF_TRACK;
            tr->end = END_OF_TRACK + sizeof END_OF_TRACK;
            tr->wait = 1;
        }
        d->g_dirty |= 2;
        tr->v4c += tr->v4c_step * k;
    }
    if (tr->se_pitch_cnt) {
        s32 k = n < tr->se_pitch_cnt ? n : tr->se_pitch_cnt;
        tr->se_pitch_cnt -= k;
        d->g_dirty |= 1;
        tr->se_pitch += tr->se_pitch_step * k;
        track_repitch(d, tr, tr->bend);
    }
    if (tr->pslide_cnt) {
        s32 k = n < tr->pslide_cnt ? n : tr->pslide_cnt;
        tr->pslide_cnt -= k;
        s32 dd = k * tr->pslide_step;
        d->g_dirty |= 1;
        tr->last_pitch += dd;
        FOR_TRACK_VOICES(d, tr, v) {
            v->np += dd;
            voice_repitch(d, tr, v, tr->bend);
        }
    }
#define SLIDE16(val, step, cnt)                \
    if (cnt) {                                 \
        s32 k = n < cnt ? n : cnt;             \
        cnt = (s16)(cnt - k);                  \
        val += step * k;                       \
    }
    if (tr->plfo_wave) {
        SLIDE16(tr->plfo_rate, tr->plfo_rate_step, tr->plfo_rate_cnt);
        SLIDE16(tr->plfo_depth, tr->plfo_depth_step, tr->plfo_depth_cnt);
    }
    if (tr->vlfo_wave) {
        SLIDE16(tr->vlfo_rate, tr->vlfo_rate_step, tr->vlfo_rate_cnt);
        SLIDE16(tr->vlfo_depth, tr->vlfo_depth_step, tr->vlfo_depth_cnt);
    }
    if (tr->panlfo_wave) {
        SLIDE16(tr->panlfo_rate, tr->panlfo_rate_step, tr->panlfo_rate_cnt);
        SLIDE16(tr->panlfo_depth, tr->panlfo_depth_step, tr->panlfo_depth_cnt);
    }
    FOR_TRACK_VOICES(d, tr, v) {
        if (v->plfo_delay) v->plfo_delay = (s16)(v->plfo_delay - (n < v->plfo_delay ? n : v->plfo_delay));
        if (v->vlfo_delay) v->vlfo_delay = (s16)(v->vlfo_delay - (n < v->vlfo_delay ? n : v->vlfo_delay));
    }
#undef SLIDE
#undef SLIDE16
}

/* The commands of one track for a step of n ticks (the inner part of func_00617C, func_006530 and func_006954). */
static void track_step(Driver *d, DrvSong *s, DrvKey *q, DrvTrack *tr, s32 n) {
    d->g_dirty = 0;
    d->g_mixd = 0;
    s32 w = tr->wait;
    tr->wait = w - n;
    track_slides(d, tr, w < n ? w : n);
    if (!(tr->f0 & 0x200000) && tr->wait == 1) key_off(d, q, tr);
    int guard = 20000; /* damaged data could loop without ever waiting */
    while (tr->ptr && tr->wait <= 0) {
        if (--guard == 0) {
            track_end(d, s, q, tr);
            break;
        }
        track_cmd(d, s, q, tr, n);
        if (!tr->ptr) break;
        s32 dl = rd_var(tr);
        if (dl) {
            dl += tr->dofs;
            if (dl <= 0) dl = 1;
            else if (tr->e8 & 0x20000) {
                dl += (((dl * tr->rnd_delta) >> 8) * (s8)drv_rand(d)) >> 7;
                if (dl <= 0) dl = 1;
            }
        }
        if (tr->wait < -1) track_slides(d, tr, (tr->wait + dl > 0) ? -tr->wait : dl);
        tr->wait += dl;
    }
    if (d->g_mixd | d->g_dirty) {
        FOR_TRACK_VOICES(d, tr, v) {
            v->dirty |= d->g_dirty;
            v->f4c = (v->f4c & 3) | (tr->e8 & ~3u);
        }
        d->g_upd |= 1;
    }
}

/* FUNC_637c, func_00617C: one step of n ticks of a song */
static int song_step(Driver *d, DrvSong *s, DrvKey *q, s32 n) {
    s->mtick += n;
    while (s->mtick >= s->tpm) {
        s->mtick -= s->tpm;
        s->measure++;
    }
    if (s->rvb_cnt) {
        s32 k = n < s->rvb_cnt ? n : s->rvb_cnt;
        s->rvb_cnt -= k;
        s->rvb += s->rvb_step * k;
        d->g_upd |= 4;
    }
    int left = s->active;
    for (int i = 0; left && i < s->ntracks; i++) {
        if (!s->tracks[i].ptr) continue;
        track_step(d, s, q, &s->tracks[i], n);
        left--;
    }
    return s->active;
}

static int song_end_check(DrvSong *s) {
    if (s->flags & 2) {
        s->flags &= ~2u;
        if (s->flags & 1) s->active = 0;
    }
    return s->active;
}

/* back to the loop's start; 0 = the song has none */
static int song_loop(DrvSong *s) {
    if (!(s->flags & 1)) return 0;
    s->active = s->snap_active;
    s->measure = s->snap_meas[0];
    s->mtick = s->snap_meas[1];
    s->tpm = s->snap_meas[2];
    s->ts_num = s->snap_ts[0];
    s->ts_den = s->snap_ts[1];
    s->tempo = s->snap_tempo[0];
    s->tempo_step = s->snap_tempo[1];
    s->tempo_cnt = s->snap_tempo[2];
    for (int i = 0; i < s->ntracks; i++) {
        DrvTrack *t = &s->tracks[i];
        t->ptr = s->snap[i].ptr;
        t->wait = s->snap[i].wait;
        t->f0 = s->snap[i].f0;
        memcpy(t->kv, s->snap[i].kv, 4);
    }
    return s->active > 0;
}

/* FUNC_864, func_000824 */
static void song_tick(Driver *d, DrvSong *s) {
    song_step(d, s, d->queue, 1 << d->multi);
    for (int guard = 0; !song_end_check(s) && guard < 4 && s->id >= 0 && song_loop(s); guard++)
        song_step(d, s, d->queue, 1 << d->multi);
}

/* func_006530 with its thread func_000BCC: runs through the measures before the replay point without a sound. The original does it
 * in a thread; here it is spread over the interrupts, a few measures in each. */
static void song_skip(Driver *d, DrvSong *s) {
    for (int k = 0; k < 8; k++) {
        const int first = s->step == 1;
        song_step(d, s, d->skip_queue, s->step);
        if (!(s->flags & 2)) {
            if (s->active) {
                s->step = (s16)s->tpm;
                s->skip--;
            }
        }
        if (!s->active || s->skip <= 0 || (first && s->tpm <= 0)) break;
    }
    if (s->active && s->skip > 0) return;
    if (!song_end_check(s) && s->id >= 0 && song_loop(s)) {
        s->step = 1;
        if (s->skip > 0) return;
        song_step(d, s, d->skip_queue, 1);
    }
    /* func_000914: the notes that sound at this point go to the queue of the next interrupt */
    s->skip = 0;
    for (int i = 0; i < DRV_QUEUE; i++) {
        const DrvKey *k = &d->skip_queue[i];
        if (!k->tr) continue;
        int o = i, hi = i + 1;
        if (i >= 0x30) {
            o = i < 0x60 ? 0x30 : 0x60;
            hi = o + 0x30;
        }
        while (o < hi && d->queue[o].tr) o++;
        if (o == hi) continue;
        d->queue[o] = *k;
        d->queue_count++;
    }
    d->g_upd |= 7;
    d->voices++;
}

/* ------------------------------------------------------------------ voice update (FUNC_2610, func_0025E8 etc.) */
static s32 pan_law(int p) { return T_PAN[(u8)p]; } /* D_018D70 */

/* func_0014B4 */
static void voice_volume(Driver *d, DrvVoice *v, s32 master, s32 level) {
    DrvTrack *tr = v->owner;
    s32 s = master ? master + 1 : 0;
    s = (s * (s32)(((u32)*v->pexpr >> 12) + 1)) >> 9;
    s32 vel = (s8)v->kv[1];
    if (vel) s = (s * (vel + 1)) >> 7;
    s32 e = tr->v4c >> 12;
    s = e ? (s * (e + 1)) >> 7 : 0;
    s = (s * (*v->pvol >> 12)) >> 14;
    s32 r = v->region ? (v->region->vol & 0x7f) : 0x7f;
    s = r ? (s * (r + 1)) >> 7 : 0;
    if (tr->vlfo_wave && v->vlfo_delay == 0) {
        s32 dp = tr->vlfo_depth >> 12;
        s32 o = (s * (dp ? dp + 1 : 0)) >> 8;
        o = (o * lfo_wave(tr->vlfo_wave - 1, v->vlfo_phase >> 12)) >> 16;
        if (v->vlfo_fade) {
            s32 c = v->vlfo_fade_cnt;
            o *= c;
            v->vlfo_fade_cnt = c + 1;
            o /= v->vlfo_fade;
            if (!(c + 1 < v->vlfo_fade)) v->vlfo_fade = 0;
        }
        v->vlfo_phase += (u32)tr->vlfo_rate;
        s += o;
        s = clampi(s, -0x4000, 0x3fff);
    }
    s32 p; /* 0..255, 128 = centre */
    if (d->mono) p = 128;
    else if (v->f4c & 0xc0) p = (v->f4c & 0x40) ? 64 : 191;
    else {
        const u8 rp = v->region ? v->region->pan : 0x40;
        if (rp & 0x80) p = (rp & 0x7f) + 64;
        else p = *v->ppan >> 12;
        if (v->rnd_pan) p += (p * v->rnd_pan) >> 7;
        p = clampi(p + tr->panlfo_val, 0, 255);
    }
    if (v->rnd_vol) {
        s += (s * v->rnd_vol) >> 7;
        s = clampi(s, -0x4000, 0x3fff);
    }
    s = (s * level) >> 8;
    s32 L = (s * pan_law(p)) >> 8, R = (s * pan_law(255 - p)) >> 8;
    L &= 0x7fff;
    R &= 0x7fff;
    L = (L >> 1) | (L & 0x4000);
    R = (R >> 1) | (R & 0x4000);
    spu_set_vol(d->spu, v->core * 24 + v->idx, (u16)L, (u16)R);
}

/* func_001810 */
static void voice_pitch(Driver *d, DrvVoice *v) {
    DrvTrack *tr = v->owner;
    s32 o = 0;
    if (tr->plfo_wave && v->plfo_delay == 0) {
        s32 dp = tr->plfo_depth >> 12;
        s32 c = dp < 0x80 ? (dp + 1) * 2 : ((dp & 0x7f) + 1) * 24;
        s32 base = v->np + ((v->f16 & 3) ? tr->se_pitch : d->pitch.val);
        s32 p2 = pitch_calc(base, c + tr->detune + tr->bend, region_tuning(v->region), tr->pscale);
        o = p2 - v->pitch;
        o = (o * lfo_wave(tr->plfo_wave - 1, v->plfo_phase >> 12)) >> 16;
        if (v->plfo_fade) {
            s32 cc = v->plfo_fade_cnt;
            o *= cc;
            v->plfo_fade_cnt = cc + 1;
            o /= v->plfo_fade;
            if (!(cc + 1 < v->plfo_fade)) v->plfo_fade = 0;
        }
        if (o < 0) o >>= 1;
        v->plfo_phase += (u32)tr->plfo_rate;
    }
    spu_set_pitch(d->spu, v->core * 24 + v->idx, (u16)((o + v->pitch + v->rnd_pitch) & 0x3fff));
}

static void update_mix(Driver *d) { /* FUNC_19f8, func_0019D0 */
    for (int c = 0; c < 2; c++) {
        u32 non = 0, pm = 0, vl = 0, vr = 0, vel = 0, ver = 0;
        for (int i = 0; i < 24; i++) {
            DrvVoice *v = &d->v[c * 24 + i];
            u32 f = v->f4c;
            if (f & 0x100) non |= v->mask;
            if ((f & 0x200) && !(f & 0x10)) pm |= v->mask;
            if (!(f & 0x28)) {
                if (f & 0x400) vl |= v->mask;
                if (f & 0x800) vr |= v->mask;
                if (f & 0x1000) vel |= v->mask;
                if (f & 0x2000) ver |= v->mask;
            }
        }
        spu_set_mix(d->spu, c, pm, non, vl, vr, vel, ver);
    }
}

static void keyoff_process(Driver *d) { /* FUNC_2c90, func_002BEC */
    u32 m[2] = {0, 0};
    for (DrvVoice *v = d->v; v < d->v + DRV_VOICES; v++) {
        if ((v->f4c & 6) == 2) {
            v->f4c &= ~2u;
            m[v->core] |= v->mask;
        }
    }
    for (int c = 0; c < 2; c++)
        if (m[c]) spu_koff(d->spu, c, m[c]);
}

/* func_0012D8 */
static void voice_env(Driver *d) {
    for (DrvVoice *v = d->v; v < d->v + DRV_VOICES; v++) {
        if (v->f16 & 0x13) {
            v->env = 0x7fff;
            continue;
        }
        if (v->env <= 0) continue;
        const int n = v->core * 24 + v->idx;
        v->env = (s16)spu_envx(d->spu, n);
        if (v->env <= 0) v->owner = NULL;
        else if (v->region && (v->region->flags & 0x10)) { /* a long sample: the loop address moves along */
            const u32 at = d->spu->v[n].addr, loop = d->spu->v[n].lsa;
            if (at >= loop && at < loop + 0x2000) spu_set_lsa(d->spu, n, loop + 0x2000);
        }
    }
}

static s32 song_volume(const DrvSong *s) { return (((s32)(s8)s->vol + 1) * (s->fade >> 12)) >> 7; }

static void voice_update(Driver *d) {
    voice_env(d);
    d->kon[0] = d->kon[1] = 0;
    if (d->queue_count) {
        for (int i = 0; i < DRV_QUEUE; i++) {
            DrvTrack *tr = d->queue[i].tr;
            if (!tr || !tr->instr) continue;
            if (!voice_keyon(d, tr, d->queue[i].kv)) break;
        }
    }
    for (int i = 0; i < 3; i++) {
        DrvSong *s = &d->song[i];
        if (i < 2 && (!s->active || (s->flags & 0x10))) continue;
        for (DrvTrack *tr = s->tracks; tr < s->tracks + s->ntracks; tr++) {
            if (!tr->ptr || !tr->panlfo_wave) continue;
            s32 w = lfo_wave(tr->panlfo_wave - 1, tr->panlfo_phase >> 12);
            tr->panlfo_val = (((tr->panlfo_depth >> 12) + 1) * w) >> 16;
            tr->panlfo_phase += (u32)tr->panlfo_rate;
        }
    }
    int n = 0;
    for (DrvVoice *v = d->v; v < d->v + DRV_VOICES; v++) {
        DrvTrack *tr = v->owner;
        if (!tr) continue;
        n++;
        if ((tr->e8 & 8) || !v->region || !v->pvol) continue;
        if ((v->dirty & 2) || tr->vlfo_wave || tr->panlfo_wave) {
            const DrvSong *s = song_of(d, tr);
            s32 master = 511;
            if (s) {
                master = song_volume(s);
                if (d->cross.cnt) {
                    const s32 x = d->cross.val >> 12;
                    master = (master * (s == d->song ? x : 512 - x)) >> 9;
                }
            }
            voice_volume(d, v, master, d->level[s ? 0 : 1]);
        }
        if ((v->dirty & 1) || tr->plfo_wave) voice_pitch(d, v);
        v->dirty = 0;
    }
    d->voices = n;
    if (d->g_upd) {
        if (d->g_upd & 1) update_mix(d);
        if (d->g_upd & 2) {
            spu_set_noise(d->spu, 0, d->song[0].noise_clk);
            spu_set_noise(d->spu, 1, d->song[2].noise_clk);
        }
        if ((d->g_upd & 4) && !d->no_reverb) {
            const s16 ev = (s16)(u16)(d->song[0].rvb >> 4);
            spu_set_evol(d->spu, 0, ev, ev);
            spu_set_evol(d->spu, 1, ev, ev);
        }
        d->g_upd = 0;
    }
    for (int c = 0; c < 2; c++)
        if (d->kon[c]) spu_kon(d->spu, c, d->kon[c]);
}

/* ------------------------------------------------------------------ streams */
#define ST_RING(core) (0x5100u + (u32)(core) * 0x1af00u)

/* func_00CCCC, func_00E0A4 */
void drv_stream_volume(Driver *d, int n) {
    const DrvStream *s = &d->st[n];
    if (!s->on) return;
    const s32 vol = ((((s32)s->hvol * (s->vol.val >> 12)) >> 7) * d->level[2]) >> 8;
    const int v = n * 24 + s->voice;
    if (d->mono) {
        const u16 m = (u16)((vol * pan_law(128)) >> 8);
        spu_set_vol(d->spu, v, m, m);
        spu_set_vol(d->spu, v + 1, m, m);
    } else if (s->flags & 1) {
        spu_set_vol(d->spu, v, (u16)vol, 0);
        spu_set_vol(d->spu, v + 1, 0, (u16)vol);
    } else {
        const int p = (s->pan.val >> 12) & 0xff;
        const u16 l = (u16)((vol * pan_law(p)) >> 8), r = (u16)((vol * pan_law(255 - p)) >> 8);
        spu_set_vol(d->spu, v, l, r);
        spu_set_vol(d->spu, v + 1, l, r);
    }
}

/* the next block(s) into one half of the ring inside the SPU's memory */
static void stream_fill(Driver *d, int n, int half) {
    DrvStream *s = &d->st[n];
    const u32 size = (s->flags & 1) ? 0x1000 : 0x800, to = ST_RING(n) + (u32)half * 0x1000;
    memcpy(d->ram + to, s->pos, size);
    iop_spu_sync(d->ram + to, size);
}

/* func_00CFB4 */
static void stream_step(DrvStream *s) {
    s->block += (s->flags & 1) ? 2 : 1;
    if (s->block > 15) s->block = 0;
}

/* func_00C938 */
void drv_stream_stop(Driver *d, int n) {
    DrvStream *s = &d->st[n];
    if (!s->on) return;
    spu_koff(d->spu, n, (u32)s->on);
    for (int i = 0; i < 2; i++) {
        spu_set_lsa(d->spu, n * 24 + s->voice + i, SILENT_STOP);
        d->v[n * 24 + s->voice + i].f16 = 0;
        if (n == 1) d->se[s->voice + i].kv[2] &= (u8)~2;
    }
    s->on = 0;
}

static DrvTrack *se_alloc(Driver *d, int need, int prio, int group);

/* func_00D014, func_00D5EC, func_00D6B4, func_00D3A0 */
int drv_stream_start(Driver *d, int n, const u8 *data, int linear, int pan, int volume) {
    DrvStream *s = &d->st[n];
    drv_stream_stop(d, n);
    if (n == 1) {
        const DrvTrack *tr = se_alloc(d, 2, 255, 0);
        if (!tr) return 0;
        s->voice = (int)(tr - d->se);
        d->se[s->voice].kv[2] |= 2;
        d->se[s->voice + 1].kv[2] |= 2;
    } else s->voice = 22;
    s->flags = rd32(data + 4);
    if (d->stream_reverb) s->flags |= 0x100;
    s->left = rd32(data + 12);
    s->pitch = rd16(data + 16);
    s->hvol = rd32(data + 20) & 0x7f;
    s->hvol = s->hvol ? s->hvol + 1 : 0x80;
    s->vol = (DrvRamp){(volume ? ((volume + 1) << 7) - 1 : 0) << 12, 0, 0};
    s->pan = (DrvRamp){(pan + 64) << 12, 0, 0};
    s->linear = linear;
    s->buf = s->pos = data;
    s->block = 0;
    s->half = 0;
    s->on = 3 << s->voice;
    s->state = s->left < 2;
    stream_fill(d, n, 0);
    const u32 size = (s->flags & 1) ? 0x1000 : 0x800;
    s->half = 1;
    s->pos += size;
    stream_step(s);
    spu_koff(d->spu, n, (u32)s->on);
    for (int i = 0; i < 2; i++) {
        const int v = n * 24 + s->voice + i;
        const u32 at = ST_RING(n) + 0x20 + ((s->flags & 1) ? (u32)i * 0x800 : 0);
        d->v[v].owner = NULL;
        d->v[v].f16 = 2;
        d->v[v].f4c = (s->flags & 0x100) ? 0x3c00 : 0xc00;
        spu_set_pitch(d->spu, v, (u16)s->pitch);
        spu_set_ssa(d->spu, v, at);
        spu_set_lsa(d->spu, v, s->state ? SILENT_STOP : at);
        spu_set_adsr(d->spu, v, 0x00ff, 0x1fc8);
    }
    drv_stream_volume(d, n);
    update_mix(d);
    spu_kon(d->spu, n, (u32)s->on);
    return 1;
}

/* func_00DAC4, func_00D818: has a voice come to the address where it goes on? Then the other half gets the next block */
static void stream_service(Driver *d, int n) {
    DrvStream *s = &d->st[n];
    const int v = n * 24 + s->voice;
    const u32 at = d->spu->v[v].addr, loop = d->spu->v[v].lsa;
    const u32 room = loop == SILENT_STOP ? 0x20 : 0x7e0;
    if (at < loop || at >= loop + room) return;
    if (s->state == 2) {
        drv_stream_stop(d, n);
        return;
    }
    u32 l = SILENT_STOP, r = SILENT_STOP;
    const u8 *head = s->pos;
    if (s->state == 0 && s->linear && (head[0] != 'V' || head[1] != 'S')) s->state = 1; /* the game's memory has something else now */
    if (s->state == 1) s->state = 2;
    else {
        stream_fill(d, n, s->half);
        l = ST_RING(n) + (u32)s->half * 0x1000 + 0x20;
        r = (s->flags & 1) ? l + 0x800 : l;
        s->half ^= 1;
        s->pos += (s->flags & 1) ? 0x1000 : 0x800;
        if (!s->linear) {
            stream_step(s);
            if (s->block == 0) s->pos = s->buf;
        }
        const u32 left = rd32(head + 12);
        if (left < 2 || left >= s->left) s->state = 1; /* the last block */
        s->left = left;
        if (s->state == 0 && !s->linear && (s->block & 7) == 0) iop_stream_half(s->block ? 0 : 1);
    }
    spu_set_lsa(d->spu, v, l);
    spu_set_lsa(d->spu, v + 1, r);
}

/* ------------------------------------------------------------------ 60 times a second: ramps (func_0003E0) */
static void repaint(Driver *d, const DrvSong *s) {
    for (DrvVoice *v = d->v; v < d->v + DRV_VOICES; v++)
        if (v->owner && song_of(d, v->owner) == s) v->dirty |= 2;
}

static int ramp(DrvRamp *r) {
    if (!r->cnt) return 0;
    r->cnt--;
    r->val += r->step;
    return 1;
}

static void repitch_songs(Driver *d) {
    for (DrvVoice *v = d->v; v < d->v + DRV_VOICES; v++) {
        if ((v->f16 & 3) || !v->owner) continue;
        voice_repitch(d, v->owner, v, v->owner->bend);
        v->dirty |= 1;
    }
}

static void fades(Driver *d) {
    if (d->cross.cnt) {
        if (--d->cross.cnt == 0) {
            if (d->song[1].id >= 0) drv_song_stop(d, d->song[1].id);
        } else {
            d->cross.val += d->cross.step;
            repaint(d, &d->song[0]);
            repaint(d, &d->song[1]);
        }
    }
    ramp(&d->tempo_mod);
    if (ramp(&d->pitch)) repitch_songs(d);
    for (int i = 0; i < 2; i++) {
        DrvSong *s = &d->song[i];
        if (!s->active || !s->fade_cnt) continue;
        s->fade_cnt--;
        s->fade += s->fade_step;
        repaint(d, s);
        if ((s->flags & 0x10000) && !s->fade_cnt && s->id >= 0) {
            const int id = s->id, keep = (s->flags & 0x20000) != 0;
            drv_song_stop(d, id);
            if (!keep) iop_bgm_clear(id);
        }
    }
    for (int i = 0; i < 2; i++)
        if (d->st[i].on && (ramp(&d->st[i].vol) | ramp(&d->st[i].pan))) drv_stream_volume(d, i);
}

/* ------------------------------------------------------------------ the interrupt (func_000CD0) */
static s32 song_tempo(const Driver *d, const DrvSong *s) {
    s32 t = s->tempo >> 12;
    if (s == d->song) {
        const s32 m = (d->tempo_mod.val >> 12) & 0xffff;
        if (m) t = d->tempo_mod.val < 0 ? (t * m) >> 16 : ((t * (m + 1)) >> 15) + t;
    }
    return t;
}

void drv_interrupt(Driver *d) {
    if (d->voices) {
        keyoff_process(d);
        voice_update(d);
    }
    if (d->queue_count) {
        memset(d->queue, 0, sizeof d->queue);
        d->queue_count = 0;
    }
    DrvSong *e = &d->song[2];
    for (DrvTrack *tr = d->se; tr < d->se + DRV_SE_TRACKS; tr++) { /* func_006954 */
        if (!tr->ptr || (tr->e8 & 8)) continue;
        tr->tick_acc = (s16)(tr->tick_acc - d->se_step);
        while (tr->tick_acc <= 0) {
            tr->tick_acc = (s16)(tr->tick_acc + 300);
            if (tr->ptr) track_step(d, e, d->queue, tr, e->step);
        }
    }
    e->step = 1;
    for (int i = 0; i < 2; i++) {
        DrvSong *s = &d->song[i];
        if (!s->active || (s->flags & 0x10)) continue;
        if (s->skip > 0) {
            song_skip(d, s);
            continue;
        }
        s->counter = (s16)(s->counter - song_tempo(d, s));
        while (s->counter <= 0 && s->active) {
            s->counter = (s16)(s->counter + 300);
            song_tick(d, s);
        }
    }
    if ((++d->count & 3) == 0) fades(d);
}

/* after the commands of the main program, which come between the two in the original, too */
void drv_streams(Driver *d) {
    for (int i = 0; i < 2; i++)
        if (d->st[i].on) stream_service(d, i);
}

/* ------------------------------------------------------------------ music */
/* func_006D2C */
static void voice_wake(Driver *d, DrvVoice *v) {
    if (v->f4c & 8) spu_adsr(d, v);
}

/* func_008AC4 */
void drv_song_stop(Driver *d, int id) {
    for (int i = 0; i < 2; i++) {
        DrvSong *s = &d->song[i];
        if (id != -1 && s->id != id) continue;
        const int old = s->id;
        s->err = 0;
        s->id = -1;
        if (!s->active) continue;
        for (DrvVoice *v = d->v; v < d->v + DRV_VOICES; v++) {
            if (!v->owner || song_of(d, v->owner) != s) continue;
            voice_wake(d, v);
            spu_set_adsr(d->spu, v->core * 24 + v->idx, (u16)v->adsr, (u16)(((v->adsr >> 16) & ~0x1fu) | 8)); /* fades quickly */
            v->f4c = (v->f4c & ~0xdu) | 2;
            v->f16 &= (u8)~0x10;
            v->owner = NULL;
        }
        for (DrvTrack *tr = s->tracks; tr < s->tracks + s->ntracks; tr++) {
            if (tr->ptr) queue_remove(d, tr);
            tr->ptr = NULL;
        }
        s->active = 0;
        s->skip = 0;
        if (!(s->flags & 0x20000)) iop_bank_use(4, s->bank);
        iop_bgm_use(0, old);
    }
    if (d->song[0].id < 0 && d->song[1].id >= 0) drv_song_swap(d);
    d->voices++; /* the key offs above need one more update */
}

void drv_song_swap(Driver *d) {
    u32 *a = (u32 *)&d->song[0], *b = (u32 *)&d->song[1];
    for (unsigned i = 0; i < sizeof(DrvSong) / 4; i++) {
        const u32 x = a[i];
        a[i] = b[i];
        b[i] = x;
    }
}

/* func_008D48, func_008824, func_008214 */
int drv_song_start(Driver *d, const BgmHead *bgm, const WdHead *bank, int measure) {
    DrvSong *s = &d->song[0];
    if (bgm->tracks == 0 || bgm->tracks > DRV_SONG_TRACKS) return 0;
    iop_bgm_use(1, bgm->id);
    if (s->id != -1) drv_song_stop(d, s->id);
    s->id = bgm->id;
    s->flags &= 0x10;
    const int mode = bgm->reverb_mode < 0 ? 0 : bgm->reverb_mode;
    if (mode != d->reverb_mode) {
        drv_reverb_mode(d, 0, mode);
        drv_reverb_mode(d, 1, mode);
    }
    if (d->replay[bgm->id & 0xff]) {
        measure = d->replay[bgm->id & 0xff];
        d->replay[bgm->id & 0xff] = 0;
    }
    const u32 fixed = bgm->flags & 0x10000;
    const u8 *p = (const u8 *)(bgm + 1), *end = (const u8 *)bgm + bgm->size;
    s->bank = bgm->bank;
    s->ntracks = bgm->tracks;
    if (bgm->reverb_depth) s->rvb = (s32)bgm->reverb_depth << 4;
    s->rvb_step = s->rvb_cnt = 0;
    d->g_upd |= 4;
    memset(s->tracks, 0, sizeof(DrvTrack) * (size_t)s->ntracks);
    for (int i = 0; i < s->ntracks; i++) {
        DrvTrack *t = &s->tracks[i];
        u32 len = end - p >= 4 ? rd32(p) : 0;
        p += 4;
        if (len > (u32)(end - p)) len = end > p ? (u32)(end - p) : 0;
        t->fixed_voice = (u8)(i - 1);
        t->kv[2] = fixed ? 0x10 : 0;
        t->e8 = i ? 0xc00 : 0xc10;
        t->bank = bank;
        t->start = t->ptr = p;
        t->end = p += len;
        t->wait = rd_var(t) + 1;
        t->scale = d->scale_enable ? T_SCALE_DATA + 11 : NULL;
        t->v4c = 0x7f000;
        t->pan = 0x80000;
        t->vol = t->expr = 0x3fff000;
        t->bend_range = 2;
        t->f0 = fixed ? 0 : 0x200000;
        t->last_pitch = -1;
        memset(t->adsr_ovr, 0xff, 8);
        if (i) {
            const u32 bit = 1u << ((i - 1) % 24);
            if (d->mute[i > 24] & bit) t->e8 |= 0x20;
            if (s->flags & 0x10) t->e8 |= 8;
        }
    }
    s->step = 1;
    s->first_voice = 0;
    s->scale_sel = 0;
    s->scale = T_SCALE_DATA + 11;
    s->active = (s16)s->ntracks;
    s->vol = bgm->volume & 0x7f;
    s->tempo = 0x1000;
    s->tempo_step = s->tempo_cnt = 0;
    s->tpm = 10000;
    s->counter = 1;
    s->mtick = -1;
    s->measure = 1;
    s->err = 0;
    if (fixed) s->flags |= 0x40000;
    s->skip = measure > 0 ? measure : 0;
    if (s->skip) memset(d->skip_queue, 0, sizeof d->skip_queue);
    iop_bank_use(2, s->bank);
    return 1;
}

static s32 song_level(int volume) { return (volume ? ((volume + 1) << 2) - 1 : 0) << 12; }

/* func_008E60 */
void drv_song_volume(Driver *d, int id, int volume) {
    for (int i = 0; i < 2; i++) {
        DrvSong *s = &d->song[i];
        if (id != -1 && id != s->id && s->id >= 0) continue;
        s->fade = song_level(volume);
        s->fade_cnt = 0;
        repaint(d, s);
    }
}

/* frames of 1/60 s at the speed of the interrupts, also when the picture runs at 50 Hz */
static int frames60(const Driver *d, int frames) { return d->se_step == 120 ? frames : frames * 60 / 50; }

/* func_008F64, func_009040 */
static void song_ramp(Driver *d, int id, int frames, s32 to, int stop) {
    frames = frames60(d, frames);
    if (frames < 1) frames = 1;
    for (int i = 0; i < 2; i++) {
        DrvSong *s = &d->song[i];
        if (id != -1 && id != s->id && s->id >= 0) continue;
        s->fade_step = ((to | 0x800) - s->fade) / frames;
        s->fade_cnt = frames;
        if (stop && s->active) s->flags |= 0x10000;
    }
}
void drv_song_ramp(Driver *d, int id, int frames, int volume) { song_ramp(d, id, frames, song_level(volume), 0); }
void drv_song_fade_out(Driver *d, int id, int frames) { song_ramp(d, id, frames, 0, 1); }

/* func_0091E4 */
void drv_pitch(Driver *d, s32 value) {
    d->pitch = (DrvRamp){value, 0, 0};
    repitch_songs(d);
}

/* func_0117D4 */
void drv_mute_tracks(Driver *d, u32 low, u32 high) {
    const DrvSong *s = &d->song[0];
    d->mute[0] = low;
    d->mute[1] = high;
    if (!s->active) return;
    for (int i = 1; i < s->ntracks; i++) {
        DrvTrack *tr = &s->tracks[i];
        if (!tr->ptr) continue;
        const u32 on = i < 32 ? (low >> (i - 1)) & 1 : (high >> ((i - 32) & 31)) & 1;
        tr->e8 = on ? tr->e8 | 0x20 : tr->e8 & ~0x20u;
        FOR_TRACK_VOICES(d, tr, v) v->f4c = on ? v->f4c | 0x20 : v->f4c & ~0x20u;
    }
    d->g_upd |= 1;
}

static void voice_pause(Driver *d, DrvVoice *v, int on) {
    const int n = v->core * 24 + v->idx;
    if (on) {
        v->f4c |= 8;
        spu_set_adsr(d->spu, n, 0x7fff, 0x5fff);
        spu_set_pitch(d->spu, n, 0);
    } else {
        v->f4c &= ~8u;
        spu_adsr(d, v);
        v->dirty |= 1;
    }
}

/* func_010AF4, func_00E394. what: 1 music, 2 effects, 4 streams */
void drv_pause(Driver *d, u32 what, int on) {
    for (int i = 0; i < 3; i++) {
        DrvSong *s = &d->song[i];
        if (!(what & (i < 2 ? 1 : 2))) continue;
        if (i == 2 || s->active) {
            for (int k = i < 2; k < s->ntracks; k++) {
                DrvTrack *tr = &s->tracks[k];
                if (!tr->ptr) continue;
                tr->e8 = on ? tr->e8 | 8 : tr->e8 & ~8u;
                FOR_TRACK_VOICES(d, tr, v) voice_pause(d, v, on);
            }
        }
        if (i < 2) s->flags = on ? s->flags | 0x10 : s->flags & ~0x10u;
    }
    for (int n = 0; n < 2; n++) {
        const DrvStream *s = &d->st[n];
        if (!(what & 4) || !s->on) continue;
        for (int i = 0; i < 2; i++) {
            const int v = n * 24 + s->voice + i;
            d->v[v].f4c = on ? d->v[v].f4c | 8 : d->v[v].f4c & ~8u;
            spu_set_adsr(d->spu, v, on ? 0x7fff : 0x00ff, on ? 0x5fff : 0x1fc8);
            spu_set_pitch(d->spu, v, on ? 0 : (u16)s->pitch);
        }
    }
    d->g_upd |= 1;
    d->voices++;
}

/* ------------------------------------------------------------------ effects */
/* the common end of func_006D80, func_006F54, func_0072F4 and func_00747C */
static void se_end(Driver *d, DrvTrack *tr) {
    DrvVoice *v = &d->v[tr->fixed_voice];
    queue_remove(d, tr);
    tr->f0 = 0;
    tr->ptr = NULL;
    voice_wake(d, v);
    v->f16 &= (u8)~0x11;
    v->f4c = (v->f4c | 2) & ~9u;
    d->voices++;
    if (tr->bank) iop_bank_use(1, tr->bank->id);
}

/* func_006F54: ends the oldest effect of this or a lower priority */
static int se_evict(Driver *d, int prio) {
    s32 age = 0, serial = 0;
    int n = 0;
    for (DrvTrack *tr = d->se; tr < d->se + DRV_SE_TRACKS; tr++) {
        if (tr->ptr && !tr->group && prio >= tr->prio && age < tr->ticks) {
            age = tr->ticks;
            serial = tr->se_serial;
        }
    }
    for (DrvTrack *tr = d->se; tr < d->se + DRV_SE_TRACKS; tr++) {
        if (tr->ptr && !tr->group && prio >= tr->prio && tr->se_serial == serial) {
            se_end(d, tr);
            n++;
        }
    }
    return n;
}

/* func_0071C8: the first of "need" free tracks in a row, looked for from the last one down */
static DrvTrack *se_alloc(Driver *d, int need, int prio, int group) {
    if (group) /* func_006D80 */
        for (DrvTrack *tr = d->se; tr < d->se + DRV_SE_TRACKS; tr++)
            if (tr->ptr && prio >= tr->prio && (tr->group & group)) se_end(d, tr);
    if (need < 1 || need > DRV_SE_TRACKS) return NULL;
    for (int i = 0;;) {
        int left = need;
        for (int k = DRV_SE_TRACKS - 1; k >= 0; k--) {
            if (d->se[k].ptr || (d->se[k].kv[2] & 2)) left = need;
            else if (--left == 0) return &d->se[k];
        }
        while (!se_evict(d, i))
            if (i++ >= prio) return NULL;
    }
}

/* func_0075FC. data: number of tracks, bank (2 bytes), priority, group, length of each track (bit 15: goes with the one before) */
void drv_se_start(Driver *d, const u8 *data, const u8 *end, s32 serial, s32 id, int pan, int volume) {
    int count = data[0];
    const int prio = data[3];
    int group = data[4];
    const u8 *len = data + 5, *p = len + count * 2;
    const WdHead *bank = iop_bank(data[1] | (data[2] << 8));
    if (bank) iop_bank_use(2, bank->id);
    else iop_error(0);
    d->song[2].err = 0;
    while (count > 0) {
        int n = 1;
        if (d->link_all) n = count;
        else
            while (n < count && (len[n * 2 + 1] & 0x80)) n++;
        DrvTrack *tr = se_alloc(d, n, prio, group);
        group = 0;
        if (!tr) { /* func_00747C: all or nothing */
            for (DrvTrack *t = d->se; t < d->se + DRV_SE_TRACKS; t++)
                if (t->ptr && t->se_serial == serial) se_end(d, t);
            return;
        }
        for (int i = 0; i < n; i++, tr++, len += 2, count--) {
            const u8 voice = tr->fixed_voice;
            const u32 size = rd16(len) & 0x7fff;
            memset(tr, 0, sizeof *tr);
            tr->fixed_voice = voice;
            tr->kv[2] = 0x11;
            tr->e8 = i ? 0xc00 : 0xc10;
            tr->bank = bank;
            tr->start = tr->ptr = p;
            p += size;
            tr->end = p <= end ? p : end;
            tr->wait = rd_var(tr) + 1;
            tr->se_id = id;
            tr->se_serial = serial;
            tr->last_pitch = -1;
            tr->tick_acc = 1;
            memset(tr->adsr_ovr, 0xff, 8);
            if (tr->ptr >= tr->end || !*tr->ptr) continue; /* nothing in it: ends with the first tick */
            tr->prio = (u8)prio;
            tr->group = data[4];
            tr->v4c = volume << 12;
            tr->vol = tr->expr = 0x3fff000;
            tr->pan = (pan + 64) << 12;
            tr->bend_range = 2;
            DrvVoice *v = &d->v[voice];
            v->owner = tr;
            v->f16 = 0x11;
            v->f4c = 2;
            v->vlfo_fade = v->plfo_fade = 0;
            v->dirty = 0;
            v->adsr = (v->adsr & 0xffe0ffffu) | 0x40000;
            spu_adsr(d, v);
        }
    }
}

/* func_0072F4 */
void drv_se_stop(Driver *d, s32 id) {
    for (DrvTrack *tr = d->se; tr < d->se + DRV_SE_TRACKS; tr++)
        if (tr->ptr && (id == -1 || tr->se_id == id)) se_end(d, tr);
}

/* func_007B8C, 7C30, 7D38, 7E44, 7EEC, 7FF8, 810C */
void drv_se_set(Driver *d, int what, s32 id, int frames, s32 value) {
    int n = frames * 96;
    if (d->se_step != 120) n = n * 60 / 50;
    n /= 60;
    if (frames && n < 1) n = 1;
    value = (what == SE_PAN ? value + 64 : what == SE_FADE_OUT ? 0 : value) << 12;
    for (DrvTrack *tr = d->se; tr < d->se + DRV_SE_TRACKS; tr++) {
        if (!tr->ptr || (id != -1 && tr->se_id != id)) continue;
        DrvVoice *v = &d->v[tr->fixed_voice];
        s32 *p = what == SE_PAN ? &tr->pan : what == SE_PITCH ? &tr->se_pitch : &tr->v4c; /* value, step, count */
        if (frames) {
            p[1] = ((value | 0x800) - p[0]) / n;
            p[2] = n;
            if (what == SE_FADE_OUT) tr->ec |= 0x100;
            continue;
        }
        p[0] = value;
        p[2] = 0;
        if (what == SE_PITCH) {
            voice_repitch(d, tr, v, tr->bend);
            v->dirty |= 1;
        } else v->dirty |= 2;
    }
}

u32 drv_se_mask(const Driver *d) {
    u32 m = 0;
    for (int i = 0; i < DRV_SE_TRACKS; i++)
        if (d->se[i].ptr) m |= 1u << i;
    return m;
}

/* ------------------------------------------------------------------ setup */
/* clears the reverb's memory, too */
void drv_reverb_mode(Driver *d, int core, int mode) {
    if (core == 0) d->reverb_mode = mode;
    spu_set_reverb_mode(d->spu, core, mode);
    spu_set_evol(d->spu, core, 0, 0);
    iop_spu_sync(d->spu->rv[core].buf, (u32)d->spu->rv[core].room * sizeof(s16));
}

void drv_play_mode(Driver *d, int mode) {
    d->mono = mode == 2;
    for (DrvVoice *v = d->v; v < d->v + DRV_VOICES; v++) v->dirty |= 2;
    for (int i = 0; i < 2; i++) drv_stream_volume(d, i);
    d->voices++;
}

void drv_levels(Driver *d, const volatile int *level) {
    for (int i = 0; i < 3; i++) d->level[i] = level[i];
    for (DrvVoice *v = d->v; v < d->v + DRV_VOICES; v++) v->dirty |= 2;
    for (int i = 0; i < 2; i++) drv_stream_volume(d, i);
}

/* func_014E90, func_0150C0 */
void drv_bank_moved(Driver *d, u32 from, u32 to, u32 size) {
    for (int i = 0; i < 3; i++)
        for (int k = 0; k < d->song[i].ntracks; k++)
            if (d->song[i].tracks[k].bank_spu == from) d->song[i].tracks[k].bank_spu = to;
    for (int n = 0; n < DRV_VOICES; n++) {
        SpuVoice *v = &d->spu->v[n];
        if (v->addr >= from && v->addr < from + size) v->addr += to - from;
        if (v->lsa >= from && v->lsa < from + size) v->lsa += to - from;
        if (v->ssa >= from && v->ssa < from + size) v->ssa += to - from;
    }
}

void drv_silence(Driver *d) {
    for (int c = 0; c < 2; c++) spu_koff(d->spu, c, 0xffffff);
    for (int i = 0; i < DRV_VOICES; i++) {
        d->v[i].owner = NULL;
        spu_set_adsr(d->spu, i, 0x00ff, 0x5fc4);
        spu_set_vol(d->spu, i, 0, 0);
    }
}

void drv_init(Driver *d, Spu *spu, u8 *ram, const s8 *random) {
    memcpy(s_random, random, sizeof s_random);
    memset(d, 0, sizeof *d);
    d->spu = spu;
    d->ram = ram;
    for (int i = 0; i < 3; i++) d->level[i] = 256;
    for (int i = 0; i < DRV_VOICES; i++) {
        d->v[i].core = i / 24;
        d->v[i].idx = i % 24;
        d->v[i].mask = 1u << (i % 24);
        d->v[i].f4c = 2;
    }
    for (int i = 0; i < 3; i++) {
        d->song[i].id = -1;
        d->song[i].tracks = i < 2 ? d->song_tracks[i] : d->se;
        d->song[i].fade = 0x1ff000;
        d->song[i].counter = 1;
        d->song[i].step = 1;
    }
    d->song[2].ntracks = DRV_SE_TRACKS;
    for (int i = 0; i < DRV_SE_TRACKS; i++) {
        d->se[i].fixed_voice = (u8)(24 + i);
        d->se[i].kv[2] = 0x11;
        d->se[i].se_id = -1;
    }
    d->se_step = 120;
    for (int c = 0; c < 2; c++) { /* as func_010100 sets it up */
        drv_reverb_mode(d, c, 4);
        spu_set_evol(spu, c, 0x7fff, 0x7fff);
    }
    d->voices = 1;
}
