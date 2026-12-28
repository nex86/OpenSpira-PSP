#!/usr/bin/env python3
"""OpenSpira Bench (bench/bench.c, "make bench"): runs it on the PSP or in an emulator and compares results.

usage: bench.py ppsspp <PPSSPP folder> <out.txt> [seconds] [loops.bin or draw.bin]     the folder OSBENCH lies in memstick/PSP/GAME/ (portable installation)
       bench.py psp <benchmark.pbp> <benchk.prx> <out.txt> [loops.bin or draw.bin]  over a running debug connection (psp_debug.py); OpenSpira must know "run". It starts again afterwards
       bench.py compare <psp.txt[,psp2.txt...]> <other.txt> [more.txt ...] [--all] [--only=<prefix>]
           medians of all runs, the difference in percent; without --all only what is more than 5 % (and 0.1) away. At the end: medians for each group.
           Names in HELD_BACK did not serve for the model's figures: they show how well it foretells others."""
import os, shutil, statistics, subprocess, sys, time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import emulator

HERE = os.path.dirname(os.path.abspath(__file__))
HELD_BACK = ("cpu.v_skin", "cpu.m_sw_lw", "cpu.f_mul_add", "cpu.v_dot_use", "cpu.j_load_branch", "mem.ram.mixed.4352", "mem.ram.mixed.5120", "mem.ram.mixed.24576", "mem.ram.change_line", "mem.vram.change_line",
             "copy.", "code.mixed.24576", "ge.usual", "ge.strip", "ge.hidden", "ge.alpha_fail", "ge.v.strip", "ge.scale.8.4", "with.usual", "with.scale", "sys.flush_dirty.1024", "dma.ram_vram.16384", "stick.jumps.32768")


def read(path):
    r, head = {}, []
    for line in open(path, encoding="latin-1"):
        if line.startswith("#"):
            head.append(line.rstrip())
        elif " | " in line:
            a, _, check = line.partition(" | ")
            w = a.split()
            r[w[0]] = (w[1], [float(x) for x in w[2:]], check.strip())
    return r, head


def middle(files, name):
    v = [x for f in files if name in f for x in f[name][1]]
    return statistics.median(v) if v else None


def compare(args):
    everything, only = "--all" in args, [a[7:] for a in args if a.startswith("--only=")]
    args = [a for a in args if not a.startswith("--")]
    first = [read(p)[0] for p in args[0].split(",")]
    others = [(p, read(p)[0]) for p in args[1:]]
    groups = {}
    print("%-46s %-14s %10s %s" % ("", "unit", "PSP", " ".join("%19s" % os.path.basename(p)[:19] for p, _ in others)))
    for name, (unit, values, check) in first[0].items():
        if only and not name.startswith(tuple(only)):
            continue
        a = middle(first, name)
        spread = [x for f in first if name in f for x in f[name][1]]
        cells, show = [], everything
        for p, o in others:
            b = middle([o], name)
            if b is None:
                cells.append("%19s" % "-")
                continue
            d = (b - a) / a * 100 if a else 0
            same = check == o[name][2]
            held = name.startswith(HELD_BACK)
            if abs(b - a) > 0.02 or a > 0.05:
                groups.setdefault((p, name.split(".")[0], held), []).append((abs(d), name))
            show |= abs(d) > 5 and abs(b - a) > 0.1 or not same
            cells.append("%9.2f %+6.1f%%%s" % (b, d, "  " if same else " #"))
        if show:
            print("%-46s %-14s %10.2f %s   %s" % (name + (" *" if name.startswith(HELD_BACK) else ""), unit, a, " ".join(cells), "" if max(spread) - min(spread) <= 0.03 * abs(a) + 0.05 else "PSP %.2f..%.2f" % (min(spread), max(spread))))
    print("\n# = another checksum, * = held back, not used for the model")
    for (p, g, held), v in sorted(groups.items()):
        e = sorted(x for x, _ in v)
        print("%-28s %-6s %-10s %3d values: median error %5.1f%%, 95 %% of them under %5.1f%%, worst %6.1f%% (%s)" %
              (os.path.basename(p), g, "held back" if held else "", len(e), statistics.median(e), e[min(len(e) - 1, int(len(e) * 0.95))], e[-1], max(v)[1]))


def finished(path):
    try:
        return open(path, encoding="latin-1").read().rstrip().endswith("\nend")
    except OSError:
        return False


def kind(tests):
    return "draw.bin" if open(tests, "rb").read(4) == b"DRAW" else "loops.bin"


def ppsspp(folder, out, seconds=170, loops=None):
    game = os.path.join(folder, "memstick", "PSP", "GAME", "OSBENCH")
    note = os.path.join(game, "logs", "benchmark.log")
    if os.path.exists(note):
        os.remove(note)
    os.makedirs(os.path.dirname(note), exist_ok=True)
    if loops:
        os.makedirs(os.path.join(game, "config"), exist_ok=True)
        shutil.copy(loops, os.path.join(game, "config", kind(loops)))
    emulator.settings(folder, False)
    p = emulator.start(folder, os.path.join(game, "EBOOT.PBP"))
    end = time.time() + float(seconds)
    try:
        while time.time() < end and p.poll() is None and not finished(note):
            time.sleep(0.5)
    finally:
        p.terminate()
    if not finished(note):
        sys.exit("no results after %s s" % seconds)
    open(out, "wb").write(open(note, "rb").read())
    print("%s: %d results" % (out, len(read(out)[0])))


def psp(program, kernel, out, loops=None):
    tool = [sys.executable, "-u", os.path.join(HERE, "psp_debug.py")]
    subprocess.run(tool + ["put %s tools/benchmark.pbp" % program, "put %s tools/benchk.prx" % kernel] + (["put %s config/%s" % (loops, kind(loops))] if loops else []) + ["run tools/benchmark.pbp"], check=True, timeout=60)
    end = time.time() + 230
    time.sleep(12 if loops else 40)
    while time.time() < end:
        time.sleep(3)
        if subprocess.run(tool + ["room"], capture_output=True, timeout=30).returncode == 0:
            break
    subprocess.run(tool + ["get logs/benchmark.log %s" % out], check=True, timeout=60)
    if not finished(out):
        sys.exit("the benchmark did not end")
    print("%s: %d results" % (out, len(read(out)[0])))


if __name__ == "__main__":
    if len(sys.argv) < 4:
        sys.exit(__doc__)
    {"ppsspp": lambda a: ppsspp(*a), "psp": lambda a: psp(*a), "compare": compare}[sys.argv[1]](sys.argv[2:])
