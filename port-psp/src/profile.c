/* The port's own profiler. It fills a list in memory while the game runs; only afterwards the list goes over WLAN (debug_net.c) or to the
 * memory stick, so that the way out does not change what is measured. On hardware profiler.prx adds the function that ran at each of about
 * 1000 moments a second and the CPU's own counters (cache misses, stalls); without it these lines are missing. */
#include "options.h"
#include "profile.h"
#include "gfx.h"
#include "host.h"
#include "../profiler/profiler.h"
#include "paths.h"
#include <malloc.h>
#include <pspdisplay.h>
#include <pspiofilemgr.h>
#include <pspkernel.h>
#include <psppower.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void call_trace_step(void);
int TkGetNowEventJumpId(void);
int32_t Sg_GetCurExecFrames(void);

#define FRAMES 1024
typedef struct {
    uint32_t frame, at, total, sample; /* at: ms; total: microseconds; sample: how many there were at its end */
    uint16_t part[PROF_PARTS];      /* in 4 microseconds, at most 262140 */
    uint16_t count[PROF_COUNTS];
    uint16_t draws, vertices, tags, uploads, uploadKB, textureKB, room; /* vertices: in 4 */
    uint8_t updates, blanks, shown; /* shown: 0 = a step without a picture (pace.h) */
} Frame;

int prof_on, prof_idling, prof_hold_ge, prof_textures, prof_bias;
static Frame *s_list;
static volatile int s_count, s_record;
static ProfSum s_sum; /* since the start */
static uint32_t s_part[PROF_PARTS], s_since, s_inner, s_frameStart, s_blank;
static struct GfxStats s_before;
uint32_t prof_count[PROF_COUNTS];
static uint32_t s_counted[PROF_COUNTS];
static ProfMark s_marks[8];
static int s_depth;
static SceUID s_game;

/* threads: how long each has run */
#define THREADS 32
static struct { SceUID id; uint32_t clocks; } s_thread[THREADS];
static int s_threads;
static uint32_t s_startTime, s_endTime;

static ProfilerLink s_link;
static ProfilerLink *const link = &s_link;

static const char *const names[PROF_PARTS] = {
    [PROF_REST] = "rest", [PROF_DEBUG] = "debug", [PROF_FIGURES] = "figures", [PROF_MENUS] = "menus", [PROF_MAP] = "map", [PROF_FIELD] = "field",
    [PROF_MOVIE] = "movie", [PROF_DMA] = "dma", [PROF_EFFECTS] = "effects", [PROF_EFFECTS_DRAW] = "effects_draw", [PROF_BATTLE] = "battle",
    [PROF_SCRIPTS] = "scripts", [PROF_MESSAGES] = "messages", [PROF_MOTION] = "motion", [PROF_BONES] = "bones", [PROF_CAMERA] = "camera",
    [PROF_UPLOAD] = "upload", [PROF_TEXTURE] = "texture", [PROF_GE_WAIT] = "ge_wait", [PROF_IDLE] = "idle", [PROF_WAIT] = "wait",
    [PROF_SKIN] = "skinning", [PROF_CLOTH] = "cloth", [PROF_PACK] = "pack", [PROF_LOADING] = "loading",
};
static const char *const count_names[PROF_COUNTS] = {
    [COUNT_SKINS] = "skins", [COUNT_NORMALS] = "normals", [COUNT_PACKS] = "packs", [COUNT_REPACKS] = "repacks", [COUNT_FULL_VERTICES] = "full_vertices",
    [COUNT_FULL_LIST] = "full_list", [COUNT_SUBMITTED] = "submitted", [COUNT_SWITCHED] = "switched", [COUNT_PAGES] = "page_passes",
    [COUNT_READBACKS] = "readbacks", [COUNT_EMPTY] = "empty_slots",
};

int prof_game_thread(void) { return sceKernelGetThreadId() == s_game; }

static int s_counting; /* profiler.prx takes samples */

/* which part each sample belongs to, 0xFF = the one that is still open; from: the first one of this part */
static uint8_t *s_tag;
static uint32_t s_tagged, s_sampleFrom;

static uint32_t tag_new(void)
{
    const uint32_t end = link->pos;

    for (; s_tag && s_tagged != end; s_tagged++)
        s_tag[s_tagged % PROFILER_SAMPLES] = 0xFF;
    return end;
}

static void tag(uint32_t from, int part)
{
    const uint32_t end = tag_new();

    if (end - from > PROFILER_SAMPLES)
        from = end - PROFILER_SAMPLES;
    for (; s_tag && from != end; from++) {
        if (s_tag[from % PROFILER_SAMPLES] == 0xFF)
            s_tag[from % PROFILER_SAMPLES] = part;
    }
}

ProfMark prof_begin_(void)
{
    ProfMark m = { host_time_us() | 1, s_inner, 0 };

    if (s_counting)
        m.sample = tag_new();
    return m;
}

uint32_t prof_end_(int part, ProfMark m)
{
    uint32_t all = (host_time_us() | 1) - m.start; /* m.start is odd: 0 means that nothing is measured */

    part = part == PROF_WAIT && prof_idling ? PROF_IDLE : part;
    s_part[part] += all - (s_inner - m.inner);
    s_inner = m.inner + all;
    if (s_counting)
        tag(m.sample, part);
    return all;
}

void prof_in(void)
{
    if (prof_on) {
        s_marks[s_depth++ & 7] = prof_begin_();
    }
}

void prof_out(int part)
{
    if (prof_on && s_depth > 0) {
        prof_end_(part, s_marks[--s_depth & 7]);
    }
}

void prof_flush(int part)
{
    uint32_t now;

    if (!prof_on) {
        return;
    }
    now = host_time_us();
    part = (unsigned)part < PROF_PARTS ? part : PROF_REST;
    s_part[part] += now - s_since - s_inner;
    if (s_counting) {
        tag(s_sampleFrom, part);
        s_sampleFrom = s_tagged;
    }
    s_since = now;
    s_inner = 0;
}

static uint16_t small(uint32_t v) { return v > 0xFFFF ? 0xFFFF : v; }

void prof_frame(void)
{
    uint32_t now, blank;
    int i;

#ifdef CALL_TRACE
    call_trace_step();
#endif
    s_game = sceKernelGetThreadId();
    if (!prof_on) {
        return;
    }
    prof_flush(PROF_REST);
    s_depth = 0;
    now = s_since;
    blank = sceDisplayGetVcount();
    if (s_record && s_list && s_frameStart) {
        Frame *f = &s_list[s_count % FRAMES];
#define SINCE(field) (gfx_stats.field - s_before.field)

        f->frame = gfx_stats.frames, f->at = now / 1000;
        f->total = now - s_frameStart;
        f->sample = s_counting ? link->pos : 0;
        for (i = 0; i < PROF_COUNTS; i++) {
            f->count[i] = small(prof_count[i] - s_counted[i]);
        }
        for (i = 0; i < PROF_PARTS; i++) {
            f->part[i] = small(s_part[i] / 4);
        }
        f->draws = small(SINCE(prims)), f->vertices = small(SINCE(vertices) / 4), f->tags = small(SINCE(tags)), f->uploads = small(SINCE(uploads));
        f->uploadKB = small(SINCE(uploadBytes) >> 10), f->textureKB = small(SINCE(textureBytes) >> 10);
        f->room = TkGetNowEventJumpId();
        f->updates = Sg_GetCurExecFrames();
        f->blanks = blank - s_blank;
        f->shown = gfx_drawn;
        s_count++;
#undef SINCE
    }
    for (i = 0; i < PROF_PARTS; i++) {
        s_sum.part[i] += s_part[i];
    }
    s_sum.frames++;
    memset(s_part, 0, sizeof s_part);
    s_before = gfx_stats;
    memcpy(s_counted, prof_count, sizeof s_counted);
    s_frameStart = now;
    s_blank = blank;
}

uint32_t prof_work(ProfSum *last, char *text, int size)
{
    ProfSum now = s_sum;
    uint32_t n = now.frames - last->frames, all = 0, sum[PROF_PARTS];
    int i, k, at = 0;

    text[0] = 0;
    n = n ? n : 1;
    for (i = 0; i < PROF_PARTS; i++) {
        sum[i] = i == PROF_GE_WAIT || i == PROF_IDLE || i == PROF_WAIT || i == PROF_LOADING ? 0 : now.part[i] - last->part[i];
        all += sum[i];
    }
    *last = now;
    for (k = 0; k < 6 && at < size - 32; k++) {
        int most = 0;

        for (i = 1; i < PROF_PARTS; i++) {
            most = sum[i] > sum[most] ? i : most;
        }
        if (!sum[most])
            break;
        at += snprintf(text + at, size - at, " %s %u", names[most], (unsigned)(sum[most] / n));
        sum[most] = 0;
    }
    return all / n;
}

/* ---------------------------------------------------------------- recording */

static uint32_t clocks(SceUID id)
{
    SceKernelThreadRunStatus status = { .size = sizeof status };

    return sceKernelReferThreadRunStatus(id, &status) < 0 ? 0 : status.runClocks.low;
}

static int thread_list(SceUID *id)
{
    int n = 0;

    return sceKernelGetThreadmanIdList(SCE_KERNEL_TMID_Thread, id, THREADS, &n) < 0 ? 0 : n > THREADS ? THREADS : n;
}

static void threads(void)
{
    SceUID id[THREADS];
    int i;

    s_threads = thread_list(id);
    for (i = 0; i < s_threads; i++) {
        s_thread[i].id = id[i];
        s_thread[i].clocks = clocks(id[i]);
    }
}

/* the kernel's part: only real hardware has what it measures */
static void helper(void)
{
    static int tried;
    char path[280];
    uint32_t emulator = 0;
    int id, status = 0;

    link->pos = 0;
    link->stop = 0;
    s_tagged = s_sampleFrom = link->pos;
    s_counting = tried > 1;
    if (tried) {
        return;
    }
    tried = 1;
    if (sceIoDevctl("kemulator:", 3, NULL, 0, &emulator, sizeof emulator) >= 0) {
        host_log("profiler: an emulator, no function samples and no CPU counters\n");
        return;
    }
    link->sample = memalign(64, PROFILER_SAMPLES * 8);
    if (!link->sample) {
        return;
    }
    s_tag = malloc(PROFILER_SAMPLES);
    sceKernelDcacheWritebackInvalidateRange(link->sample, PROFILER_SAMPLES * 8);
    snprintf(path, sizeof path, "%s" PATH_MODULE("profiler"), host_dir());
    id = sceKernelLoadModule(path, 0, NULL);
    if (id >= 0) {
        ProfilerLink *argument = link;

        id = sceKernelStartModule(id, sizeof argument, &argument, &status, NULL);
    }
    host_log("profiler: " PATH_MODULE("profiler") " %08x\n", (unsigned)id);
    s_counting = id >= 0;
    tried += s_counting;
}

void prof_record(int on)
{
    if (!on) {
        s_record = 0;
        s_counting = 0;
        s_endTime = host_time_us();
        link->stop = 1;
        return;
    }
    if (!s_list) {
        s_list = malloc(FRAMES * sizeof *s_list);
        if (!s_list) {
            host_log("profiler: no memory for the list\n");
            return;
        }
    }
    s_record = 0;
    s_count = 0;
    prof_on = 1;
    helper();
    threads();
    s_startTime = host_time_us();
    s_record = 1;
}


int prof_text(int (*put)(const char *text))
{
    static char t[1024]; /* the game's thread or the debugging thread, never both: the recording has ended */
    static const char *const counters[] = { "system", "cpu", "internal", "memory", "coprocessor", "vfpu", "sleep", "bus", "uncached_load", "uncached_store",
                                            "cached_load", "cached_store", "i_miss", "d_miss", "d_writeback", "cop0", "fpu", "vfpu_instructions", "local_bus" };
    SceUID id[THREADS];
    int first, i, k, n, r = 0;
    char *p;

    prof_record(0);
    if (!s_list) {
        return put("# nothing was recorded\n");
    }
    snprintf(t, sizeof t, "# OpenSpira %s profile\n# firmware %08x, CPU %d MHz, bus %d MHz, game %x, %d pictures a second, GE alone %d\n# %d frames, %u ms\n", VERSION,
             sceKernelDevkitVersion(), clock_now(), scePowerGetBusClockFrequencyInt(), ee_region, host_vsync_hz() / 2, prof_hold_ge, s_count,
             (unsigned)(s_endTime - s_startTime) / 1000);
    r = put(t);
    for (i = 0, n = thread_list(id); i < n && !r; i++) {
        SceKernelThreadInfo info = { .size = sizeof info };
        uint32_t ran = clocks(id[i]);

        for (k = 0; k < s_threads; k++) { /* others began during the recording */
            ran -= s_thread[k].id == id[i] ? s_thread[k].clocks : 0;
        }
        if (sceKernelReferThreadStatus(id[i], &info) >= 0) {
            snprintf(t, sizeof t, "# thread %s: %u us, priority %d, %d bytes of stack never used\n", info.name, (unsigned)ran, info.currentPriority,
                     sceKernelGetThreadStackFreeSize(id[i]));
            r = put(t);
        }
    }
    for (p = t + sprintf(t, "frame,ms,total"), i = 0; i < PROF_PARTS; i++) {
        p += names[i] ? sprintf(p, ",%s", names[i]) : 0;
    }
    p += sprintf(p, ",draws,vertices,tags,uploads,upload_kb,texture_kb,room,updates,blanks,shown,sample");
    for (i = 0; i < PROF_COUNTS; i++) {
        p += sprintf(p, ",%s", count_names[i]);
    }
    strcpy(p, "\n");
    r = r ? r : put(t);
    first = s_count > FRAMES ? s_count - FRAMES : 0;
    for (k = first; k < s_count && !r; k++) {
        const Frame *f = &s_list[k % FRAMES];

        for (p = t + sprintf(t, "%u,%u,%u", (unsigned)f->frame, (unsigned)f->at, (unsigned)f->total), i = 0; i < PROF_PARTS; i++) {
            p += names[i] ? sprintf(p, ",%u", f->part[i] * 4u) : 0;
        }
        p += sprintf(p, ",%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u", f->draws, f->vertices * 4u, f->tags, f->uploads, f->uploadKB, f->textureKB, f->room, f->updates, f->blanks, f->shown,
                     (unsigned)f->sample);
        for (i = 0; i < PROF_COUNTS; i++) {
            p += sprintf(p, ",%u", f->count[i]);
        }
        strcpy(p, "\n");
        r = put(t);
    }
    if (!link->pos || r) {
        return r;
    }
    sceKernelDelayThread(5000); /* the last sample */
    sceKernelDcacheWritebackInvalidateRange(link->sample, PROFILER_SAMPLES * 8);
    for (i = 1; i < 20 && !r; i++) {
        snprintf(t, sizeof t, "# counter %s: %u\n", counters[i - 1], (unsigned)(link->last[i] - link->first[i]));
        r = put(t);
    }
    n = link->pos < PROFILER_SAMPLES ? link->pos : PROFILER_SAMPLES;
    snprintf(t, sizeof t, "# samples %d of %u, debug_frame is at %08x\n", n, (unsigned)link->pos, (unsigned)debug_frame);
    r = r ? r : put(t);
    for (i = 0; i < n && !r; i += 16) {
        for (p = t, k = i; k < i + 16 && k < n; k++) {
            p += sprintf(p, "%08x ", (unsigned)link->sample[k * 2]);
        }
        p[-1] = '\n';
        r = put(t);
    }
    for (i = 0; i < n && !r; i += 16) { /* the cache misses before each sample, data and instructions */
        for (p = t + sprintf(t, "#m"), k = i; k < i + 16 && k < n; k++) {
            p += sprintf(p, " %08x", (unsigned)link->sample[k * 2 + 1]);
        }
        strcpy(p, "\n");
        r = put(t);
    }
    for (i = 0; i < n && !r && s_tag; i += 64) { /* the parts, as numbers of the names in the next line */
        for (p = t + sprintf(t, "#p "), k = i; k < i + 64 && k < n; k++) {
            p += sprintf(p, "%02x", s_tag[k]);
        }
        strcpy(p, "\n");
        r = put(t);
    }
    for (p = t + sprintf(t, "#n"), i = 0; i < PROF_PARTS; i++) {
        p += sprintf(p, " %s", names[i] ? names[i] : "-");
    }
    strcpy(p, "\n");
    return r ? r : put(t);
}

static int s_file;
static int s_filled;
static char *s_buffer;

static int to_file(const char *text)
{
    int n = strlen(text);

    if (s_filled + n > 8192) {
        sceIoWrite(s_file, s_buffer, s_filled);
        s_filled = 0;
    }
    memcpy(s_buffer + s_filled, text, n);
    s_filled += n;
    return 0;
}

void prof_save(void)
{
    char path[280];
    SceIoStat stat;
    int i;

    if (!s_record) {
        return;
    }
    prof_record(0);
    for (i = 1; i < 100; i++) {
        snprintf(path, sizeof path, "%s" LOG_PROFILE, host_dir(), i);
        if (sceIoGetstat(path, &stat) < 0) {
            break;
        }
    }
    s_buffer = malloc(8192);
    s_file = s_buffer ? sceIoOpen(path, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777) : -1;
    if (s_file >= 0) {
        s_filled = 0;
        prof_text(to_file);
        sceIoWrite(s_file, s_buffer, s_filled);
        sceIoClose(s_file);
        host_log("profiler: %d frames in " LOG_PROFILE "\n", s_count, i);
    }
    free(s_buffer);
    prof_record(1);
}
