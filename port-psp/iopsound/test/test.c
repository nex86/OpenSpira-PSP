/* PC test of the sound module: plays music and effects from the disc's own files through the same commands that the game sends,
 * writes a WAV and compares music sample by sample with the player that driver.c and spu2.c come from, whose tables were taken from the discs' modules.
 *
 *   test <disc image> music <id> <seconds> [out.wav [player.wav]]   compared with the player, 0 different samples expected
 *   test <image> effect <id> <seconds> [out.wav]                   one of the common effects
 *   test <image> songs <seconds>                                   all pieces against the player
 *   test <image> streams <seconds>                                 a voice from the disc, the same as battle voice and as shout, movie sound
 * SMALL=<KB> in the environment: the module's small form (PSP-1000) with that much memory for the samples.
 * Build: test/build.sh */
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <unistd.h>
#include "../irx.h"
#include "../system.h"

/* player.c */
int player_open(const u8 *bgm, size_t bgmSize, const u8 *wd, size_t wdSize);
int player_render(s16 *out);
void player_close(void);
const Spu *player_spu(void);

static FILE *s_disc;
static Spu s_spu;
static int s_errors, s_small;

static int disc_read(s64 pos, void *buffer, int size) {
    return fseeko(s_disc, pos, SEEK_SET) || fread(buffer, 1, (size_t)size, s_disc) != (size_t)size;
}

static void say(const char *format, ...) {
    va_list a;
    if (os_remote()) abort();
    va_start(a, format);
    vprintf(format, a);
    va_end(a);
}
static void standby(u32 count) { (void)count; }

void os_wake_loader(void) {}
void os_wait_loader(void) {}
void os_own(int on) { (void)on; }
void os_sleep(int us) { (void)us; iops_tick(); }
static int s_remote; /* REMOTE=1: the interrupts run as they do on the PSP's other CPU, which may not call the system */
int os_remote(void) { return s_remote; }
void os_refresh(void) {}
static void tick(void) {
    s_remote = getenv("REMOTE") != NULL;
    iops_tick();
    s_remote = 0;
    iops_after();
}
void iop_spu_sync(const void *p, u32 size) { (void)p; (void)size; }

/* ------------------------------------------------------------------ the sound files: four in front of the effects, module 24 */
#define DRV_RATE 240
typedef struct { u32 sector, size; } File;
static File s_wave, s_waveSec, s_music, s_musicSec, s_seBlock, s_shouts;
static u32 s_voiceSector; /* a line of the battle voices */
static int files_find(void) {
    static u32 table[0x40000];
    static s16 module[1024];
    u32 h[8];
    for (u32 sec = 0x100; sec < 0x800; sec++) {
        if (disc_read((s64)sec * 2048, h, sizeof h) || h[0] != 1 || h[2] != sec || h[3] == 0 || h[3] > 2048) continue;
        if (h[4] != sec + (h[3] + 2047) / 2048 || h[5] < 8 || h[5] > sizeof table || h[7] > sizeof module) continue;
        disc_read((s64)h[4] * 2048, table, (int)h[5]);
        disc_read((s64)h[6] * 2048, module, (int)h[7]);
        for (int i = module[24]; i < module[24] + 64; i++) {
            char magic[8];
            disc_read((s64)(table[i] & 0x3fffff) * 2048, magic, 8);
            if (memcmp(magic, "SeBlock ", 8)) continue;
            File *const f[5] = {&s_wave, &s_waveSec, &s_music, &s_musicSec, &s_seBlock};
            for (int k = 0; k < 5; k++) {
                const u32 a = table[i - 4 + k], b = table[i - 3 + k];
                *f[k] = (File){a & 0x3fffff, (((b & 0x3fffff) - (a & 0x3fffff)) * 256 - (a >> 24)) * 8};
            }
            s_voiceSector = table[module[27] + 1] & 0x3fffff;
            s_shouts = (File){table[module[24] + 5] & 0x3fffff, 0};
            s_shouts.size = (((table[module[24] + 6] & 0x3fffff) - s_shouts.sector) * 256 - (table[module[24] + 5] >> 24)) * 8;
            return 1;
        }
    }
    return 0;
}

static u8 *slurp(s64 pos, u32 size) {
    u8 *p = malloc(size + 16);
    if (disc_read(pos, p, (int)size)) say("read error\n"), s_errors++;
    return p;
}

/* a file of the disc's directory; NAME=1 in the environment, as in "LIBSD.IRX=1": as if it were missing */
static u8 *file_find(const char *name, u32 *size) {
    static u8 volume[2048], dir[65536];
    char full[40];
    const int n = snprintf(full, sizeof full, "%s;1", name);
    disc_read(16 * 2048, volume, sizeof volume);
    const u32 all = rd32(volume + 166);
    if (getenv(name) || all > sizeof dir || disc_read((s64)rd32(volume + 158) * 2048, dir, (int)all)) return NULL;
    for (u32 at = 0; at < all; at = dir[at] ? at + dir[at] : (at / 2048 + 1) * 2048) {
        const u8 *r = dir + at;
        if (r[0] && r[32] == n && !memcmp(r + 33, full, (size_t)n)) return slurp((s64)rd32(r + 2) * 2048, *size = rd32(r + 10));
    }
    return NULL;
}

/* as src/snd.c */
static void tables_find(IopsTables *t) {
    static const struct { const char *name; int (*find)(const u8 *, int, IopsTables *); } modules[] = {{"IOPSOUND.IRX", irx_random}, {"LIBSD.IRX", irx_reverb}};
    memset(t, 0, sizeof *t);
    for (int i = 0; i < 2; i++) {
        u32 size = 0;
        u8 *file = file_find(modules[i].name, &size);
        if (!file || !modules[i].find(file, (int)size, t)) say("%s is missing or not known\n", modules[i].name);
        free(file);
    }
}

/* ------------------------------------------------------------------ the game's side */
static u32 s_status[16], s_at[5], s_reply[16];
static void rpc(int fn, u32 a, u32 b) {
    const u32 send[16] = {a, b};
    iops_rpc(fn, send, 64, s_reply, 64);
}
static void cmd(u32 c, s32 a, s32 b, s32 d, s32 e, s32 f) {
    const s32 send[8] = {(s32)c, a, b, d, e, f};
    iops_rpc(0, send, 32, s_reply, 64);
}
static void send_file(File f, u32 to) {
    u8 *p = malloc(f.size);
    disc_read((s64)f.sector * 2048, p, (int)f.size);
    iops_transfer(p, to, (int)f.size);
    free(p);
}
static void wait_count(u32 count) { /* the loader's work takes no time here */
    for (int i = 0; i < 10000 && iops_count() < count; i++) {
        tick();
        iops_loader();
    }
    if (iops_count() < count) say("a load command did not finish\n"), s_errors++;
}
static void start(void) {
    static IopsTables tables;
    static const IopsHost host = {disc_read, say, standby, "", NULL, &tables};
    tables_find(&tables);
    /* as s_full and s_small of src/snd.c */
    IopsSizes size = {0x1F5220, 0x2CF00, 0x10000, 0x31000, 0x84000, 0x10000, 0};
    if (s_small) size = (IopsSizes){(u32)s_small * 1024, 0x1F000, 0xD800, 0, 0x6000, 0xAE00, 0};
    iops_init(&host, &s_spu, &size, calloc(1, iops_memory(&size)));
    if (getenv("LEVELS")) { /* "<music> <effects> <voices>", 0..256: the player's volumes */
        int level[3] = { 256, 256, 256 };
        sscanf(getenv("LEVELS"), "%d %d %d", &level[0], &level[1], &level[2]);
        iops_levels(level);
    }
    rpc(1, 0, (u32)(uintptr_t)s_status);
    memcpy(s_at, s_reply, sizeof s_at); /* sequences, bank table, music table, battle, shouts */
    send_file(s_waveSec, s_at[1]);
    rpc(4, s_wave.sector, 0);
    send_file(s_musicSec, s_at[2]);
    rpc(5, s_music.sector, 0);
    cmd(0x04, 1, 0, 0, 0, 0); /* 50 Hz, as the PAL game does: effects run at 5/6 of the speed */
    const int fixed[3] = {0, 1, 2005}; /* the game's banks for the common effects */
    for (int i = 0; i < 3; i++) {
        cmd(0x0f, i, fixed[i], 0, 0, 0);
        wait_count(iops_count() + 1);
    }
    send_file(s_seBlock, s_at[0]);
    cmd(0x26, 0, 0, 0, 0, 0);
    wait_count(iops_count() + 1);
}

static void render(s16 *out) { /* one interrupt */
    s32 mix[SPU_BLOCK * 2];
    iops_loader();
    tick();
    spu_render(&s_spu, mix);
    iops_mix(mix, SPU_BLOCK);
    for (int i = 0; i < SPU_BLOCK * 2; i++) out[i] = (s16)(mix[i] < -32768 ? -32768 : mix[i] > 32767 ? 32767 : mix[i]);
}

static FILE *wav_open(const char *name) {
    FILE *f = fopen(name, "wb");
    if (f) fseek(f, 44, SEEK_SET);
    return f;
}
static void wav_close(FILE *f) {
    const u32 n = (u32)ftell(f) - 44;
    const u32 head[11] = {0x46464952, n + 36, 0x45564157, 0x20746d66, 16, 0x20001, 48000, 192000, 0x100004, 0x61746164, n};
    fseek(f, 0, SEEK_SET);
    fwrite(head, 4, 11, f);
    fclose(f);
}

/* ------------------------------------------------------------------ */
static void registers(void) { /* where the two differ */
    const Spu *const p[2] = {&s_spu, player_spu()};
    for (int i = 0; i < SPU_VOICES; i++) {
        const SpuVoice *a = &p[0]->v[i], *b = &p[1]->v[i];
        if (a->env_phase == ENV_OFF && b->env_phase == ENV_OFF) continue;
        if (a->pitch == b->pitch && a->voll == b->voll && a->volr == b->volr && a->env == b->env && a->env_phase == b->env_phase) continue;
        for (int k = 0; k < 2; k++, a = b)
            say("  %s voice %2d: phase %d env %5d volume %5d %5d pitch %4x adsr %04x %04x sample %6x\n", k ? "player" : "module", i, a->env_phase,
                a->env, a->voll, a->volr, a->pitch, a->adsr1, a->adsr2, a->ssa);
    }
    for (int k = 0; k < 2; k++)
        say("  %s mix %06x %06x reverb %06x %06x noise %06x modulation %06x mode %d depth %d\n", k ? "player" : "module", p[k]->vmixl[0],
            p[k]->vmixr[0], p[k]->vmixel[0], p[k]->vmixer[0], p[k]->non[0], p[k]->pmon[0], p[k]->rv[0].mode, p[k]->rv[0].evol_l);
}

/* returns the number of different samples, -1 = no such piece */
static long music(int id, int seconds, const char *wav, const char *reference) {
    static s32 bank_sector[0x1400];
    static File song[256];
    disc_read((s64)s_waveSec.sector * 2048, bank_sector, sizeof bank_sector);
    disc_read((s64)s_musicSec.sector * 2048, song, sizeof song);
    if (!song[id].size || song[id].size > 0xffff) return -1;
    u8 *bgm = slurp((s64)(s_music.sector + song[id].sector) * 2048, song[id].size);
    const int bank = ((const BgmHead *)bgm)->bank;
    if (bank < 0 || bank_sector[bank] < 0) return -1;
    const s64 at = (s64)(s_wave.sector + bank_sector[bank]) * 2048;
    u32 h[8];
    disc_read(at, h, sizeof h);
    const u32 size = h[1] + 32 + ((h[2] + 3) & ~3u) * 4 + h[3] * 32;
    u8 *wd = slurp(at, size);
    if (player_open(bgm, song[id].size, wd, size)) {
        say("music %d: the player cannot load it\n", id);
        return -1;
    }
    start();
    const u32 n = iops_count();
    cmd(0x15, id, 0, 0, 0, 0);
    wait_count(n + 1);
    cmd(0x1c, -1, 31, 0, 0, 0); /* the player's level: 1/4 of the one a song starts with in the game */
    cmd(0x16, id, 0, 0, 0, 0);
    iops_tick(); /* the command is carried out at the end of an interrupt; the next one starts the sequence */
    FILE *f = wav ? wav_open(wav) : NULL, *g = reference ? wav_open(reference) : NULL;
    long differ = 0, first = -1;
    int most = 0, peak = 0, voices = 0, shown = 0;
    int64_t sum = 0;
    for (int i = 0; i < seconds * DRV_RATE; i++) {
        s16 a[SPU_BLOCK * 2], b[SPU_BLOCK * 2];
        render(a);
        const int alive = player_render(b);
        for (int k = 0; k < SPU_BLOCK * 2; k++) {
            const int d = abs(a[k] - b[k]);
            if (abs(b[k]) > peak) peak = abs(b[k]);
            sum += b[k] * b[k];
            if (!d) continue;
            if (first < 0) first = (long)i * SPU_BLOCK + k / 2;
            if (d > most) most = d;
            differ++;
        }
        if (iop_drv.voices > voices) voices = iop_drv.voices;
        if (f) fwrite(a, 4, SPU_BLOCK, f);
        if (differ && !shown++) registers();
        if (g) fwrite(b, 4, SPU_BLOCK, g);
        if (!alive) break;
    }
    say("music %3d bank %4d: %ld samples differ (most %d, first at %.3f s), peak %d, %d voices\n", id, bank, differ, most, first / 48000.0,
        peak, voices);
    if (sum == 0) say("music %d: silent in both\n", id);
    if (f) wav_close(f);
    if (g) wav_close(g);
    player_close();
    free(bgm);
    free(wd);
    return differ;
}

static void effect(int id, int seconds, const char *wav) {
    start();
    u32 n = iops_count();
    cmd(0x28, id, 1, 0, 0, 0);
    wait_count(n + 1);
    cmd(0x29, 0, 1, id, 0, 127);
    FILE *f = wav ? wav_open(wav) : NULL;
    int peak = 0, last = 0;
    for (int i = 0; i < seconds * DRV_RATE; i++) {
        s16 a[SPU_BLOCK * 2];
        render(a);
        for (int k = 0; k < SPU_BLOCK * 2; k++) {
            if (abs(a[k]) > peak) peak = abs(a[k]);
            if (a[k]) last = i;
        }
        if (f) fwrite(a, 4, SPU_BLOCK, f);
    }
    say("effect %d: peak %d, %.2f s\n", id, peak, last / (double)DRV_RATE);
    if (!peak) s_errors++;
    if (f) wav_close(f);
}

static s16 *take(int seconds) {
    s16 *p = malloc((size_t)seconds * SPU_RATE * 4);
    for (int i = 0; i < seconds * DRV_RATE; i++) render(p + i * SPU_BLOCK * 2);
    return p;
}

static void compare(const char *what, const s16 *a, const s16 *b, int seconds) {
    int differ = 0, sound = 0;
    for (int i = 0; i < seconds * SPU_RATE * 2; i++) differ += a[i] != b[i], sound += a[i] != 0;
    say("%s: %d samples differ, %d are not silent\n", what, differ, sound);
    s_errors += differ || !sound;
}

/* the ways of samples that are not in a bank */
static s16 s_late[SPU_BLOCK * 2];
static void streams(int seconds) {
    u32 h[8];
    disc_read((s64)s_voiceSector * 2048, h, sizeof h); /* "VS", flags, -, blocks left, pitch, volume */
    const int size = (int)h[3] * 2048;
    u8 *line = slurp((s64)s_voiceSector * 2048, (u32)size);
    start();
    const u32 n = iops_count(), packet[32] = {0x34, s_voiceSector};
    iops_rpc(0, packet, sizeof packet, s_reply, 64);
    wait_count(n + 1);
    cmd(0x35, 64, 127, 0, 0, 0);
    s16 *const voice = take(seconds);

    iops_transfer(line, s_at[3], size);
    cmd(0x36, 0, 64, 127, 0, 0);
    compare("voice from the disc, battle voice", voice, take(seconds), seconds);

    if (!s_small) {
        u8 *shouts = calloc(1, 4096 + (size_t)size); /* offsets, then the lines */
        ((s32 *)shouts)[5] = 4096;
        memcpy(shouts + 4096, line, (size_t)size);
        iops_transfer(shouts, s_at[4], 4096 + size);
        cmd(0x37, 5, 64, 127, 0, 0);
        compare("voice from the disc, shout", voice, take(seconds), seconds);
    }

    u8 *all = slurp((s64)s_shouts.sector * 2048, s_shouts.size); /* the disc's own shouts, against the same lines as battle voices */
    if (s_small) iops_shouts(s_shouts.sector, s_shouts.size);
    else iops_transfer(all, s_at[4], (int)s_shouts.size);
    for (int i = 0; i < ((const s32 *)all)[0] / 4; i++) {
        char what[40];
        const u8 *one = all + ((const s32 *)all)[i];
        iops_transfer(one, s_at[3], (int)rd32(one + 12) * 2048);
        cmd(0x36, 0, 64, 127, 0, 0);
        const s16 *want = take(seconds);
        cmd(0x37, i, 64, 127, 0, 0);
        if (s_small) render(s_late); /* the line is read after this interrupt, and begins with the next */
        snprintf(what, sizeof what, "shout %d", i);
        compare(what, want, take(seconds), seconds);
        free((void *)want);
    }
    if (s_small) return; /* movies play past the module, and the small form has no memory for their sound */

    enum { AREA = 0xc800 }; /* a movie's ring: 256 samples left, 256 right and so on */
    static s16 pcm[AREA / 2];
    for (int i = 0; i < AREA / 2; i++) pcm[i] = (s16)(i * 7919);
    s16 *want = malloc((size_t)seconds * SPU_RATE * 4);
    for (int i = 0; i < seconds * SPU_RATE * 2; i++) {
        const int at = i / 2 % (AREA / 4);
        want[i] = (s16)((pcm[at / 256 * 512 + at % 256 + (i & 1) * 256] * 32767) >> 15);
    }
    iops_transfer(pcm, s_at[3], AREA);
    cmd(0x38, 1, 0, 0, 0, 0);
    compare("movie sound", want, take(seconds), seconds);
}

int main(int argc, char **argv) {
    if (argc < 4) return 2;
    s_small = getenv("SMALL") ? atoi(getenv("SMALL")) : 0;
    s_disc = fopen(argv[1], "rb");
    if (!s_disc) return 2;
    if (!files_find()) {
        say("no sound files found\n");
        return 2;
    }
    if (!strcmp(argv[2], "music")) {
        if (music(atoi(argv[3]), atoi(argv[4]), argc > 5 ? argv[5] : NULL, argc > 6 ? argv[6] : NULL)) s_errors++;
    } else if (!strcmp(argv[2], "effect")) effect(atoi(argv[3]), atoi(argv[4]), argc > 5 ? argv[5] : NULL);
    else if (!strcmp(argv[2], "streams")) streams(atoi(argv[3]));
    else if (!strcmp(argv[2], "songs")) {
        int n = 0, bad = 0;
        for (int id = 0; id < 256; id++) {
            int state = 0;
            fflush(stdout);
            const pid_t child = fork(); /* the module starts only once */
            if (child == 0) {
                fseeko(s_disc, 0, SEEK_SET);
                const long d = music(id, atoi(argv[3]), NULL, NULL);
                fflush(stdout);
                _exit(d < 0 ? 2 : d > 0 || s_errors);
            }
            waitpid(child, &state, 0);
            n += WEXITSTATUS(state) != 2;
            bad += WEXITSTATUS(state) == 1;
        }
        say("%d pieces, %d with differences\n", n, bad);
        s_errors += bad;
    }
    return s_errors != 0;
}
