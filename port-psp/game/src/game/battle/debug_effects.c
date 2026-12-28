/* Debugging aid (src/debug.c): casts any battle effect, and all effects of a range one after the other. Damage is off meanwhile. */
#include "common.h"
#include "ffx/battle_excel.h"
#include "ffx/battle_tables.h"
#include "ffx/battle_core_ext.h"

void host_log(const char *format, ...);
int MsInsertInputCue(int id, int a, int b, int c, int d, int e);
int MsInsertCommandCue(int id, BattleCommand *p, int a, int b, int c, int d, int e);
s32 MsEffectFileNumber(s32 a, s32 b);
int MsGetCommandTarget(int id, int k, int mode, int arg);
s32 MsBattleCanProgress(void);
int host_open(const char *path, int write);
int host_pread(int fd, long long offset, void *buf, int size);
void host_close(int fd);
const char *host_dir(void);
const char *path_dir(int which); /* paths.h: 0 is the folder of the settings */
int sprintf(char *to, const char *format, ...);

u32 prof_work(char *text, int size); /* profile.h: the CPU's time for a step since the last call */
int debug_battle_end(void);
int MsCheckStartEffect(int id, int mask);
int SndIsReadStatus(void);
int SndGetStreamState(void);
int MsSystemMessageCheck(void);

static int idle(void)
{
    int i;

    if (MsGetChrTop() == 0 || btl.commandQueue.count != 0 || g_MsEventEffectState != 0) {
        return 0;
    }
    for (i = 0; i < 31; i++) {
        if (MsGetChr(i)->effectState != 0) {
            return 0;
        }
    }
    return 1;
}

/* the command that the game uses for its own insertions (summoning) with another effect, as in MsInsertChrCommand; or a command of its own */
static void cast(int caster, int targets, int effect, int command)
{
    BattleActionData *cmd = &MsGetRomPlyCommand(0x100, 0)->action;
    BattleCommand e;

    MsStructClear(&e, sizeof e);
    e.actionCount = 1;
    e.actions[0].commandIds[0] = command ? command : 0x3100;
    e.actions[0].targets = targets;
    if (!command) {
        cmd->magicEffect[0] = cmd->magicEffect[1] = effect;
        cmd->motionType = 2;
    }
    btl.debugNoDamageMonster = btl.debugNoDamageParty = 1;
    btl.debugFreeMp = btl.debugNoCost = btl.noStatusChange = 1; /* the hundredth command as good as the first */
    MsInsertInputCue(caster, 0, 0, 1, 0xFF, 1);
    MsInsertCommandCue(caster, &e, 0, 0, 1, 0, 0xFF);
}

void debug_limits(void) /* everybody's overdrive gauge is full */
{
    int i;

    for (i = 0; i < 18 && MsBattleGetStatus() != 0; i++) {
        MsGetChr(i)->params.overdrive = MsGetChr(i)->params.maxOverdrive;
    }
}

void debug_no_damage(int who)
{
    int i;

    btl.debugNoDamageMonster = who & 1;
    btl.debugNoDamageParty = who >> 1 & 1;
    for (i = 18; i < 31 && (who & 4) && MsBattleGetStatus() != 0; i++) {
        if (MsGetChr(i)->params.currentHp > 1) {
            MsGetChr(i)->params.currentHp = 1;
        }
    }
}

static BattleActionData *command_data(int id)
{
    int n = id & 0xFFF;

    return n < (id < 0x3000 ? 0x70 : id < 0x4000 ? 0x140 : 0x200) ? MsGetCommand(0, 0, -1, 0, &id) : 0;
}

/* called every frame of a battle; files are numbers in the disc group of the effects, from 0x2000 on commands. Returns 0 after the last one */
int debug_effects(int first, int last, int caster, int target)
{
    static int s_file = -1, s_frames, s_running;
    static u32 s_seen[32]; /* of several commands with the same effect only the first */
    int effect;

    s_frames++;
    if (s_running) {
        if (s_frames < 20 || !idle()) {
            if (s_frames % 250 == 0) {
                BtlChr *c = MsGetChr(caster);

                host_log("effect test: file %d still runs: state %d, read %d, adjust %d, motion %d %d, queue %d\n", s_file, c->effectState,
                         c->readPending, c->adjustPos, c->motionPlaying, c->currentMotion, btl.commandQueue.count);
            }
            return 1;
        }
        host_log("effect test: file %d done after %d frames\n", s_file, s_frames);
        s_running = 0;
        s_file++;
        s_frames = 0;
    }
    if (s_file < first) {
        s_file = first;
    }
    if (s_frames < 25 || !idle()) {
        return 1;
    }
    for (; s_file <= last; s_file++) {
        if (s_file >= 0x2000) {
            BattleActionData *a = command_data(s_file);

            if (a != 0 && a->magicEffect[0] != 0 && !(s_seen[a->magicEffect[0] >> 5 & 31] >> (a->magicEffect[0] & 31) & 1)) {
                s_seen[a->magicEffect[0] >> 5 & 31] |= 1u << (a->magicEffect[0] & 31);
                host_log("effect test: file %d, effect %d, %d on %d\n", s_file, a->magicEffect[0], caster, target);
                cast(caster, 1 << target, 0, s_file);
                s_running = 1;
                s_frames = 0;
                return 1;
            }
            continue;
        }
        for (effect = 0; effect < 0x400; effect++) {
            if (MsEffectFileNumber(effect, -1) == s_file) {
                host_log("effect test: file %d, effect %d, %d on %d\n", s_file, effect, caster, target);
                cast(caster, 1 << target, effect, 0);
                s_running = 1;
                s_frames = 0;
                return 1;
            }
        }
    }
    host_log("effect test: end\n");
    return 0;
}

/* logs the effects of all commands, a few per frame. Returns 0 at the end */
int debug_commands(void)
{
    static const u16 kinds[] = { 0x2000, 0x3000, 0x4000, 0x6000 };
    static int s_next;
    int end = s_next + 8;

    for (; s_next < end; s_next++) {
        int id = kinds[s_next >> 9 & 3] + (s_next & 0x1FF);
        BattleActionData *a;

        if (s_next == 0x800) {
            return 0;
        }
        a = (s_next & 0x1FF) < (s_next < 0x200 ? 0x70 : s_next < 0x400 ? 0x140 : 0x200) ? MsGetCommand(0, 0, -1, 0, &id) : 0;
        if (a != 0) {
            host_log("command %x: motion %d, effects %d %d, files %d %d, owner %d\n", id, a->motionType, a->magicEffect[0], a->magicEffect[1],
                     MsEffectFileNumber(a->magicEffect[0], -1), MsEffectFileNumber(a->magicEffect[1], -1), a->commandOwner);
        }
    }
    return 1;
}

/* starts the n-th battle of the disc (its file in disc group 0xE), writes its field and scene to name (16 bytes); 0 = there is none */
int debug_battle(int n, char *name)
{
    int f, g, m, at = -1;

    for (f = 0; f < btl.fieldCount; f++) { /* the last field that begins before it */
        if (MsBtlListField(f)->memberBase <= n && (at < 0 || MsBtlListField(f)->memberBase >= MsBtlListField(at)->memberBase)) {
            at = f;
        }
    }
    for (g = 0, m = at < 0 ? 0 : n - MsBtlListField(at)->memberBase; at >= 0 && g < MsBtlListEncount(at)->groupCount; g++) {
        BattleEncounterGroup *p = MsBtlListGroup(at, g);

        if (m < p->memberCount) {
            sprintf(name, "%.8s:%d", (char *)MsBtlListField(at)->name, p->members[m].sceneId);
            MsBattleLabelExe(MsBtlListField(at)->id << 16 | p->members[m].sceneId, 0, 0);
            return 1;
        }
        m -= p->memberCount;
    }
    return 0;
}

/* The lines of config/casts.txt, one after the other: "<scene> <caster> <command>", numbers of 5 hex digits; scenes counted as by btour, casters
 * as in the battle or, from 0x1000 on, the enemy with this number of the scenes' tables. tools/psp_effects.py writes the file: each command by
 * the enemies that have it, in a scene where they stand. The game chooses the targets; nobody else acts. Called every frame, 0 after the last. */
int debug_casts(void)
{
    static int s_line, s_scene = -1, s_wait, s_state, s_from, s_command;
    int fd, i, n[3];
    char text[260];

    if (s_state != 0 && btl.commandQueue.count == 0) {
        btl.pad11[0] = 1; /* the turns stand still: no enemy acts by itself */
    }
    btl.debugNoDamageMonster = btl.debugNoDamageParty = 1;
    s_wait++;
    if (s_state == 2) { /* a command runs */
        if (s_wait >= 20 && idle()) {
            i = prof_work(text, sizeof text);
            host_log("cast %d: done after %d frames, %d us a step:%s\n", s_line - 1, s_wait, i, text);
            s_state = 1;
            s_wait = 0;
        } else if (s_wait % 250 == 0) {
            BtlChr *c = MsGetChr(s_from);

            host_log("cast %d: still runs: state %d/%d, read %d, adjust %d, motion %d %d, queue %d, phase %x, targets %d, waits %d %d %d %d %d, camera %d %d\n",
                     s_line - 1, c->actionState, c->effectState, c->readPending, c->adjustPos, c->motionPlaying, c->currentMotion, btl.commandQueue.count,
                     btl.battlePhase, MsCheckStartEffect(s_from, c->targets), btl.effectWait, SndIsReadStatus(), SndGetStreamState(), MsSystemMessageCheck(),
                     btl.holdEffectStart, btl.cameraState, btl.systemRequestIsVoice);
            for (i = 0; i < 31; i++) {
                c = MsGetChr(i);
                if (c->adjustPos != 0 || c->dying != 0) {
                    host_log("cast: %d holds it up: adjust %d, dying %d, HP %d, motion %d %d, active %d\n", i, c->adjustPos, c->dying, c->params.currentHp, c->motionPlaying,
                             c->currentMotion, c->participation.bytes.active);
                }
            }
        }
        return 1;
    }
    if (s_state == 3) { /* the old battle ends */
        if (debug_battle_end()) {
            s_wait = 0;
        } else if (s_wait >= 45) {
            s_state = 1;
            s_wait = 0;
            if (!debug_battle(s_scene, text)) {
                host_log("cast: no scene %d\n", s_scene);
                return 0;
            }
            host_log("cast: battle %s\n", text);
        }
        return 1;
    }
    if (s_state == 1 && (MsBattleGetStatus() == 0 || btl.battlePhase != 1 || !MsBattleCanProgress() || !idle())) {
        if (s_wait % 250 == 0) {
            host_log("cast: waits: battle %d, phase %x, queue %d\n", MsBattleGetStatus(), btl.battlePhase, btl.commandQueue.count);
        }
        return 1;
    }
    if (s_state == 1 && s_wait < 25) {
        return 1;
    }
    sprintf(text, "%s%scasts.txt", host_dir(), path_dir(0));
    fd = host_open(text, 0);
    i = fd < 0 ? 0 : host_pread(fd, s_line * 18, text, 18); /* "%05x %05x %05x\n" */
    if (fd >= 0) {
        host_close(fd);
    }
    if (i != 18) {
        host_log("cast: end\n");
        return 0;
    }
    for (i = 0; i < 18; i++) {
        int c = text[i], v = c >= 'a' ? c - 'a' + 10 : c - '0';

        if (i % 6 == 0) {
            n[i / 6] = 0;
        }
        if (i % 6 < 5) {
            n[i / 6] = n[i / 6] * 16 + v;
        }
    }
    if (n[0] != s_scene) {
        s_scene = n[0];
        s_state = 3;
        s_wait = 0;
        return 1;
    }
    s_line++;
    s_command = n[2];
    s_wait = 0;
    s_from = n[1];
    for (i = 0; n[1] >= 0x1000 && i < 31; i++) {
        BtlChr *c = MsGetChr(i);

        if (c->inUse && c->participation.bytes.active && c->condition.bytes.death == 0 && c->chrNum == n[1]) {
            s_from = i;
            break;
        }
    }
    if (i == 31) {
        host_log("cast %d: scene %d has no enemy %d now\n", s_line - 1, s_scene, n[1] & 0xFFF);
        return 1;
    }
    i = MsGetCommandTarget(s_from, s_command, -1, 1);
    host_log("cast %d: scene %d, command %x, effect %d, %d on %x\n", s_line - 1, s_scene, s_command, command_data(s_command) ? command_data(s_command)->magicEffect[0] : 0,
             s_from, i);
    cast(s_from, i, 0, s_command);
    prof_work(text, sizeof text);
    s_state = 2;
    return 1;
}

int debug_battle_loads(void)
{
    return MsBattleGetStatus() != 0 && btl.battlePhase >= 4 && btl.battlePhase < 0x17;
}

/* for the tour through the battles: nobody of the party is hurt, and the present battle ends as with the developers' key, after the command that runs */
int debug_battle_end(void)
{
    static int waits;

    g_BtlDebugNoDamageParty = 1;
    if (MsBattleGetStatus() == 0) {
        btl.pad11[0] = waits = 0;
        return 0;
    }
    if (debug_battle_loads() || ((!idle() || btl.battlePhase >= 0x17) && ++waits < 2500)) {
        btl.pad11[0] = 1; /* no more turns */
        return 1;
    }
    btl.battlePhase = 1;
    btl.battleResult = 5;
    return 1;
}
