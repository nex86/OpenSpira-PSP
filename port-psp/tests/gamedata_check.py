#!/usr/bin/env python3
"""Compares the folder that ffxprep.exe made of a disc (INDEX.TXT, DATA_xx.BIN, MOVIE_xx.BIN) with the disc image, by a reading of its own of both.

usage: gamedata_check.py <disc.iso> <folder with INDEX.TXT> [1024]
Each file number of the game's table must have the same bytes in one single file; the third value is the largest size in MB."""
import binascii, bisect, os, struct, sys

iso, folder = sys.argv[1:3]
limit = float(sys.argv[3]) * 1048576 if len(sys.argv) > 3 else 1024 * 1048576
text = open(os.path.join(folder, "INDEX.TXT"), "rb").read()
body = text[:text.rindex(b"end ")]
assert int(text[len(body) + 4:], 16) == binascii.crc32(body), "check sum of INDEX.TXT"
runs, files, bad = [], {}, []
for w in (l.split() for l in body.decode().splitlines()[1:]):
    if w[0] == "file":
        name, at = w[1], 0
        files[name] = open(os.path.join(folder, name), "rb")
        assert os.path.getsize(os.path.join(folder, name)) == int(w[2]), name
    elif w[0] == "at":
        runs.append((int(w[1]), int(w[2]), name, at))
        at += int(w[2])
runs.sort()
assert all(a[0] + a[1] <= b[0] for a, b in zip(runs, runs[1:])), "runs overlap"
f = open(iso, "rb")
f.seek(279 * 2048)
ident = struct.unpack("<8I", f.read(32))
f.seek(ident[4] * 2048)
table = list(struct.unpack("<%dI" % (ident[5] // 4), f.read(ident[5])))
while table[-1] == 0:
    table.pop()
start = [e & 0x3FFFFF for e in table]
same = out = split = 0
use = {}
for i in range(len(start) - 1):
    n = start[i + 1] - start[i]
    if not n:
        continue
    k = bisect.bisect(runs, (start[i], 1 << 40)) - 1
    first, count, name, at = runs[k] if k >= 0 else (0, 0, "", 0)
    if not first <= start[i] < first + count:
        out += 1
        use.setdefault("left out", []).append((i, n))
        continue
    if start[i] + n > first + count:
        bad.append("file %d does not lie in one piece" % i)
        continue
    use.setdefault(name, []).append((i, n))
    left, pos = n * 2048, 0
    f.seek(start[i] * 2048)
    files[name].seek((at + start[i] - first) * 2048)
    while left:
        a = f.read(min(left, 1 << 22))
        b = files[name].read(len(a))
        if a != b.ljust(len(a), b"\0"): # a file may end within its last sector
            bad.append("file %d differs" % i)
            break
        left -= len(a)
    same += 1
for name, l in use.items():
    size = sum(n for _, n in l) * 2048
    print("%-15s %5d files %8.1f MB  numbers %d..%d" % (name, len(l), size / 1048576, l[0][0], l[-1][0]))
    if name != "left out" and size > limit and len(l) > 1:
        bad.append(name + " is too large")
print("%d files of the game are the same, %d left out, %d wrong" % (same, out, len(bad)))
print("\n".join(bad[:20]))
sys.exit(bool(bad))
