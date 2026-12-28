#!/usr/bin/env python3
"""Test of "psp_debug.py report" with recordings that are made up here, in the form of src/profile.c.   usage: psp_debug_test.py"""
import contextlib, io, os, re, sys, tempfile

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "tools"))
sys.dont_write_bytecode = True
import psp_debug

BASE, FRAME = 0x08806a00, 0x1000  # where the program is loaded; debug_frame in it
SYMBOLS = {"first": 0x200, "debug_frame": FRAME, "draw_map": 0x2000, "gif": 0x2400, "last": 0x8000}
PARTS = "rest map skin bones idle wait ge_wait loading".split()
bad = 0


def check(what, ok, text=""):
    global bad
    print(("ok    " if ok else "WRONG ") + what)
    if not ok:
        bad += 1
        print("      " + ascii(text)[:1500])


def recording(shown, parts, samples=True, rows=12, whole=True):
    """each step: 40 ms, 20 of them map, 4 idle; 40 samples, 20 in draw_map (tag map), 10 in gif (tag rest), 5 in the system, 5 in another module"""
    out = ["# OpenSpira 0.1.0 profile", "# firmware 06060110, CPU 333 MHz, bus 166 MHz, game 90, 30 pictures a second, GE alone 0", "# %d frames, 480 ms" % rows,
           "frame,ms,total," + ",".join(parts) + ",draws,vertices,tags,uploads,upload_kb,texture_kb,room,updates" + (",blanks,shown,sample,submitted,switched,skins" if whole else "")]
    time = {"map": 20000, "idle": 4000, "skin": 3000, "bones": 3000}
    for i in range(rows):
        out.append(",".join(map(str, [100 + i, 40 * i, 40000] + [time.get(p, 0) for p in parts] + [500, 9000, 70, 3, 10, 20, 349, 1] +
                                ([2, shown(i), 40 * (i + 1), shown(i), shown(i), 4] if whole else []))))
    if samples:
        one = [BASE + SYMBOLS["draw_map"] + 4 * k for k in range(20)] + [BASE + SYMBOLS["gif"] + 16] * 10 + [0x88023ad4] * 5 + [BASE + 0x500000] * 5
        all_, n = one * rows, 40 * rows
        out += ["# counter %s: %d" % (c, 1000) for c in ("cpu", "memory", "cached_load", "cached_store", "i_miss", "d_miss")]
        out.append("# samples %d of %d, debug_frame is at %08x" % (n, n, BASE + FRAME))
        out += [" ".join("%08x" % a for a in all_[i:i + 16]) for i in range(0, n, 16)]
        if whole:
            out += ["#m " + " ".join(["00030002"] * len(all_[i:i + 16])) for i in range(0, n, 16)]
            tags = bytes(parts.index("map" if a < BASE + SYMBOLS["gif"] else "rest") for a in all_)
            out += ["#p " + tags[i:i + 64].hex() for i in range(0, n, 64)] + ["#n " + " ".join(parts)]
    return "\n".join(out) + "\n"


def report(text, symbols=True):
    with tempfile.TemporaryDirectory() as d:
        with open(os.path.join(d, "p.csv"), "w") as f:
            f.write(text)
        with open(os.path.join(d, "symbols.txt"), "w") as f:
            f.write("".join("%08x T %s\n" % (a, n) for n, a in SYMBOLS.items()))
        out = io.StringIO()
        try:
            with contextlib.redirect_stdout(out):
                psp_debug.report(os.path.join(d, "p.csv"), os.path.join(d, "symbols.txt" if symbols else "none.txt"))
        except Exception as e:  # a report that breaks off
            out.write("\n%s: %s" % (type(e).__name__, e))
        return out.getvalue()


def line(text, start):
    return next((l for l in text.split("\n") if l.strip().startswith(start)), "")


def functions(name, text):
    check(name + ": the samples have the functions' names", "  50.0 %  draw_map" in text and "  25.0 %  gif" in text, text)
    check(name + ": the system, other modules", "  12.5 %  (system)" in text and "  12.5 %  (another module)" in text, text)


now = [p for p in PARTS if p != "skin"]
t = report(recording(lambda i: int(i % 3 != 0), now))
functions("steps with and without a picture", t)
check("both kinds of steps are listed", "steps with a picture: 8, work 36.0 ms" in t and "steps without a picture: 4, work 36.0 ms" in t, t)
check("the pictures are counted, not the steps", "room 349: 8 pictures in 0.5 s = 16.7 a second, 25.0 updates a second" in t, t)
check("the table of the parts", line(t, "map").split()[:2] == ["map", "20.00"] and line(t, "work").split()[:2] == ["work", "36.00"], t)
check("the functions of a part, its cache misses", re.search(r"^  map 20\.0 ms, misses 40 60: draw_map 20\.00$", t, re.M), t)

for shown in (1, 0):
    t = report(recording(lambda i: shown, now))
    functions("all steps %s a picture" % ("with" if shown else "without"), t)
    check("no list of the two kinds", "steps with a picture" not in t and "steps without" not in t, t)

t = report(recording(lambda i: 1, ["bones" if p == "skin" else p for p in PARTS if p != "bones"]).replace("bones", "skin"))
check("an old recording: its column skin is the work on the bones", line(t, "bones").split()[:2] == ["bones", "3.00"] and not line(t, "skin "), t)
functions("an old recording", t)
t = report(recording(lambda i: 1, now, whole=False))
functions("a recording without samples of each step", t)
t = report(recording(lambda i: i & 1, now, samples=False))
check("a recording from the emulator, without samples", "room 349: 6 pictures" in t and "Error" not in t and "samples" not in t, t)
t = report(recording(lambda i: i & 1, now), symbols=False)
check("no symbols.txt: still a report", "the functions have no names" in t and "Error" not in t, t)
check("fewer than ten steps in a room are left out", "room 349" not in report(recording(lambda i: i & 1, now, rows=9)))
sys.exit(bad != 0)
