#!/usr/bin/env python3
"""Uses the commands of the battles in PPSSPP, one after the other: items, techniques, magic, summons, Overdrives, the enemies' attacks.

usage: psp_effects.py <PPSSPP folder> <output file> <first> <last> [battle] [the decomp's docs/BATTLE_EFFECTS.md, for the names]
         Numbers of commands in hex, 2000..206F items, 3000..313F the party and the aeons, 4000..41FF and 6000..61FF the enemies; battle like
         bsil05:0. Of several commands with the same battle effect only the first is used. Items and the party's commands are used by the first
         member of the party on the first enemy, the enemies' the other way round. A command can hang here although it runs in the game: an
         aeon's when a person uses it, or one that belongs to a certain enemy or place. The party's with PARTY="3 4 5" (as in src/debug.c) in
         the environment: the first of these uses the command.
       psp_effects.py <PPSSPP folder> <output file> owners <disc image> [the decomp's docs/BATTLE_EFFECTS.md] [<part>/<parts>]
         Each command by each enemy that has it, in a scene of the game where this enemy stands, on the targets that the game chooses. Lines
         "<scene> <enemy> <command>" (decimal, decimal, hex) of the file in LIST="..." instead of all, if it is set; "c3" for the
         enemy = the party's member 3, who must be in PARTY="3 4 6".
       psp_effects.py list <disc image>       prints these lines

Each command gets a line: "ok" and its frames, NOT USED when the game refused it (its effect was not loaded), NOT THERE when the enemy is dead or
gone, HANGS or CRASH; after these two the emulator starts again behind that command."""
import collections, os, re, struct, subprocess, sys, time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
sys.dont_write_bytecode = True
import emulator
from ppsspp import Debugger, Names, debugger_port
from psp_tour import NOISE, stop_emulator, trace

LONG = 14  # a command that still runs after this many times 250 frames never ends


class Disc:
    """the files of the game, read from the disc image"""
    def __init__(s, path):
        s.f = open(path, "rb")
        s.table = [x for x, in struct.iter_unpack("<I", s.read(280, 131072))]  # the game's own table of its files
        s.first = [x for x, in struct.iter_unpack("<h", s.read(344, 130))]

    def read(s, sector, size):
        s.f.seek(sector * 2048)
        return s.f.read(size)

    def count(s, group):
        return next(x for x in s.first[group + 1:] if x >= 0) - s.first[group]  # -1 = an empty group

    def file(s, group, i):
        a, b = s.table[s.first[group] + i], s.table[s.first[group] + i + 1]
        d = s.read(a & 0x3FFFFF, ((b & 0x3FFFFF) - (a & 0x3FFFFF)) * 2048)
        return unpack(d) if d and a & 0x400000 else d


def unpack(d):
    if d[0] == 0:
        return d[5:5 + struct.unpack_from("<I", d, 1)[0]]
    b, o, p = {1: 3, 2: 4}[d[0]], bytearray(), 5
    while True:
        c = d[p]
        p += 1
        if c & 0x80:
            q = ((c & ((1 << b) - 1)) << 8 | d[p]) + 1
            p += 1
            for _ in range(((c & 0x7F) >> b) + 3):
                o.append(o[-q] if len(o) >= q else 0)
        elif c >= 0x7E:
            n = d[p] + 4 if c == 0x7E else d[p] | d[p + 1] << 8
            p += 1 if c == 0x7E else 2
            o += d[p:p + 1] * n
            p += 1
        elif c:
            o += d[p:p + c]
            p += c
        else:
            return bytes(o)


def owners(path):
    """[(scene, enemy, command)]: every command that an enemy's script names, in few scenes; and the names of the scenes, counted as src/debug.c does"""
    disc = Disc(path)
    own = collections.defaultdict(set)
    for i in range(361):
        d = disc.file(0x10, i)
        if len(d) >= 64:
            start, end = struct.unpack_from("<2I", d, 4)
            q = d[start:end or len(d)]
            for k in range(len(q) - 2):  # the script pushes a number
                c = q[k + 1] | q[k + 2] << 8
                if q[k] == 0xAE and c >> 12 in (4, 6) and c & 0xFFF < 0x200:
                    own[i].add(c)
    table, scenes, names = disc.file(0xD, 0), {}, {}
    fields, encounters = struct.unpack_from("<2I", table, 4)
    for p in range(fields, encounters - 13, 14):
        _, at, n = struct.unpack_from("<3H", table, p)  # number, place of its groups of scenes, its first file
        at += encounters
        groups, at = table[at + 1], at + 2
        for _ in range(groups):
            for i in range(table[at]):
                names[n] = "%s:%d" % (table[p + 6:p + 14].split(b"\0")[0].decode("latin1"), table[at + 5 + i * 2])
                n += 1
            at += 5 + table[at] * 2
    for n in names:
        d = disc.file(0xE, n) if n < disc.count(0xE) else b""
        at = struct.unpack_from("<I", d, 12)[0] if len(d) > 32 else 0
        if at and at + 28 < len(d):
            scenes[n] = {x - 0x1000 for x in struct.unpack_from("<8H", d, at + 12) if 0x1000 <= x < 0x1000 + 361}
    have = {n: {(m, c) for m in v for c in own[m]} for n, v in scenes.items() if not names[n].startswith("test")}  # zzzz = the Monster Arena
    left, chosen = set().union(*have.values()), {}
    while left:
        n = max(sorted(have), key=lambda n: len(have[n] & left))
        chosen[n] = have[n] & left
        left -= chosen[n]
    return [(n, m, c) for n in sorted(chosen) for m, c in sorted(chosen[n])], names


class Commands:
    """a range of commands in one battle"""
    def __init__(s, first, last, battle):
        s.at, s.last, s.battle = first, last, battle
        s.caster, s.target = (20, 0) if first >= 0x4000 else (0, 20)
        s.party = os.environ.get("PARTY", "")
        if s.party:
            one = int(s.party.split()[0])
            s.caster, s.target = (s.caster, one) if first >= 0x4000 else (one, s.target)

    def lines(s, config):
        field, scene = s.battle.split(":")
        return "jump 16 0\nbattle %s %s 60\nfull\n%seffects %d %d %d %d\n" % (field, scene, "party %s\n" % s.party if s.party else "", s.at, s.last, s.caster, s.target)

    def message(s, t):
        """(number, effect) for a command that begins, (number, None) for a message about it"""
        x = re.match(r"effect test: file (\d+)(?:, effect (\d+))?", t)
        return x and (int(x[1]), x[2] and int(x[2]))

    def label(s, n):
        return "%X" % n


class Casts:
    """a list of (scene, enemy, command)"""
    def __init__(s, casts, names):
        s.casts, s.names, s.at, s.last, s.start = casts, names, 0, len(casts) - 1, 0

    def lines(s, config):
        s.start = s.at
        open(os.path.join(config, "casts.txt"), "w", newline="\n").write("".join("%05x %05x %05x\n" % (n, 0x1000 + m if m >= 0 else -1 - m, c) for n, m, c in s.casts[s.at:]))
        return "jump 16 0\nfull\nparty %s\nauto 24\ncasts\n" % os.environ.get("PARTY", "0 4 6")  # these three can swim; X for the menus after a battle

    def message(s, t):
        x = re.match(r"cast (\d+):(?:.*, effect (\d+))?", t)
        return x and (int(x[1]) + s.start, x[2] and int(x[2]))

    def label(s, n):
        if n >= len(s.casts):
            return "end"
        scene, m, c = s.casts[n]
        return "%d %s %X %s" % (scene, m if m >= 0 else "c%d" % (-1 - m), c, s.names.get(scene, ""))


def main():
    if sys.argv[1] == "list":
        for x in owners(sys.argv[2])[0]:
            print("%d %d %X" % x)
        return
    folder, out, documents = sys.argv[1], sys.argv[2], [a for a in sys.argv[4:] if a.endswith(".md")]
    names = {}
    for l in open(documents[0], encoding="utf-8") if documents else ():
        x = re.match(r"\| 0(\d{4}) \| \S+ \| (.*?) \|", l)
        if x:
            names[int(x[1]) - 9044] = x[2].replace("`", "")
    if sys.argv[3] == "owners":
        casts, scenes = owners(sys.argv[4])
        if os.environ.get("LIST"):
            casts = [(int(w[0]), int(w[1]) if w[1][0] != "c" else -1 - int(w[1][1:]), int(w[2], 16)) for w in map(str.split, open(os.environ["LIST"])) if w]
        for a in sys.argv[5:]:
            if re.match(r"\d+/\d+$", a):
                part, parts = map(int, a.split("/"))
                groups = sorted({c[0] for c in casts})[part - 1::parts]
                casts = [c for c in casts if c[0] in groups]
        work = Casts(casts, scenes)
    else:
        work = Commands(int(sys.argv[3], 16), int(sys.argv[4], 16), sys.argv[5] if len(sys.argv) > 5 and re.match(r"\w+:\d+$", sys.argv[5]) else "bsil05:0")
    home = os.path.join(folder, "memstick", "PSP", "GAME", "OPENSPIRA")
    name = Names(os.path.join(home, "symbols.txt"))
    emulator.settings(folder, False)
    report = open(out, "a", encoding="utf-8")
    failed = 0
    while work.at <= work.last:
        config = os.path.join(home, "config")
        open(os.path.join(config, "debug.cfg"), "w").write(work.lines(config) + "fast\n")
        p = emulator.start(folder, os.path.join(home, "EBOOT.PBP"))
        now, effect, loaded, slow, heard, done, read, result = None, None, False, 0, time.time(), False, 0, None
        notes, bad = [], collections.Counter()

        def line(what):
            x = ["%d bad accesses in %s" % (sum(bad.values()), " ".join(k for k, _ in bad.most_common(8)))] if bad else []
            x = " ; ".join(x + list(dict.fromkeys(notes)))[:900]
            report.write("%s %s | %s%s\n" % (work.label(work.at if now is None else now), what, "between two" if now is None else "%s %s" % (effect, names.get(effect, "")), " | " + x if x else ""))
            report.flush()

        def messages():
            nonlocal read, now, effect, loaded, slow, heard, done, failed, notes
            while read < len(d.log):
                m = d.log[read]
                read += 1
                t = m.get("message", "").rstrip()
                if "memory at the start" in t:
                    name.find_base(d)
                x = re.search(r"Bad memory access.* at block\d+_([0-9a-f]{8})_", t)
                if x or "Bad memory access" in t:
                    bad[name(int(x[1], 16)).split("+")[0] if x else "?"] += 1
                    continue
                t = name.text(t).replace("stdout: ", "")
                x = work.message(t)
                if x and x[1] is not None:
                    (now, effect), loaded, slow, heard = x, False, 0, time.time()
                    notes, text = [], bad.clear()
                elif x and " done " in t:
                    x = re.search(r"done after (\d+) frames(?:, (\d+) us a step:(.*))?", t)
                    notes = [n for n in notes if " still runs: " not in " " + n and " holds it up: " not in " " + n]
                    # 0: an attack without an effect. The time: at 333 MHz, as in psp_tour.py
                    line(("ok " if loaded or effect == 0 else "NOT USED ") + x[1] + (" frames, %d us%s" % (int(x[2]), "".join(
                        " %s %.1f" % (n, int(us) / 1000) for n, us in zip(x[3].split()[::2], x[3].split()[1::2]))) if x[2] else ""))
                    work.at, now, heard, failed = now + 1, None, time.time(), 0
                elif x and " has no enemy " in t:
                    now, heard = x[0], time.time()
                    line("NOT THERE")
                    work.at, now = now + 1, None
                elif t in ("effect test: end", "cast: end"):
                    work.at, done = work.last + 1, True
                elif x or t.startswith("cast: waits"):
                    notes.append(t.split(": ", 1)[1][:160])
                    slow += 1
                    heard = time.time() if x else heard
                elif now is not None and t.startswith("battle effect "):
                    loaded |= t.startswith("battle effect %d:" % effect)
                    if not loaded:
                        notes.append("read " + t.split(":")[0])  # by the scene, or another form of the same command
                elif t.startswith("tour: ") or t.startswith("debug: battle"):
                    heard = time.time()
                elif t and not NOISE.search(t) and m.get("channel") not in ("System", "Boot") and not t.startswith(("battle effect", "*****", "frame ", "Native code")):
                    notes.append(t[:160])
        try:
            d = Debugger(debugger_port(folder))
            while not done:
                d.pump(0.05)
                messages()
                s = d.send("cpu.status") if not done else {}
                if s.get("stepping") or slow >= LONG or time.time() - heard > (30 if now is not None else 60):
                    n, end = -1, time.time() + 5
                    while n != len(d.log) and time.time() < end:  # what it said before
                        n = len(d.log)
                        d.pump(0.5)
                    was = work.at, now
                    messages()
                    if done or (work.at, now) != was and not s.get("stepping"):
                        continue
                    result = "CRASH" if s.get("stepping") else "HANGS" if slow < LONG else "NEVER ENDS"
                    if not s.get("stepping"):
                        d.send("cpu.stepping", "cpu.stepping")
                    notes.insert(0, trace(d, name)[:500])
                    done = True
        except (OSError, TimeoutError, StopIteration) as e:
            result = "NO ANSWER %s" % e
        finally:
            p.terminate()
            p.wait()
            stop_emulator(folder)
        if result:
            line(result)
            failed = failed + 1 if now is None else 0
            work.at = now + 1 if now is not None else work.at + (failed > 1)


if __name__ == "__main__":
    main()
