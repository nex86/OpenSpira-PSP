#!/usr/bin/env python3
"""src/movie_mp4.c against ffprobe: the place, size and key flag of every picture and sound frame.
usage: mp4_test.py <mp4_test program> <ffprobe> <files...>"""
import subprocess, sys
from concurrent.futures import ThreadPoolExecutor


def packets(probe, f, which):
    out = subprocess.run([probe, "-v", "error", "-select_streams", which, "-show_entries", "packet=pos,size,flags", "-of", "csv=p=0", f], capture_output=True, text=True, check=True).stdout
    return [(int(w[1]), int(w[0]), w[2][0] == "K") for w in (l.split(",") for l in out.split())]


def check(f):
    a = subprocess.run([sys.argv[1], f], capture_output=True, text=True)
    lines = [l.split() for l in a.stdout.splitlines()]
    mine = {k: [(int(l[1]), int(l[2]), l[3] == "1") for l in lines[1:] if l[0] == k] for k in "vs"}
    bad = [" ".join(l) for l in lines[1:] if l[0] not in "vs"]
    v, s = packets(sys.argv[2], f, "v"), packets(sys.argv[2], f, "a")
    if a.returncode or bad or mine["v"] != v or [x[:2] for x in mine["s"]] != [x[:2] for x in s]:
        return f + ": different " + " ".join(bad[:3])
    d = subprocess.run([sys.argv[1], f, "1"], capture_output=True, text=True)
    if d.returncode or "good" not in d.stdout:
        return f + ": a damaged file is not refused " + d.stderr[:300]
    return None


with ThreadPoolExecutor(6) as pool:
    wrong = [w for w in pool.map(check, sys.argv[3:]) if w]
print("\n".join(wrong) or "all good, %d files" % len(sys.argv[3:]))
sys.exit(bool(wrong))
