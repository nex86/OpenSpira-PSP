#!/usr/bin/env python3
"""Drawings for OpenSpira Bench that need no new program: "bench_draw.py <draw.txt> <draw.bin> [runs]". Beside the benchmark as config/draw.bin it measures only these.

A line of draw.txt: "name | key=value ..." (the keys below, what is missing has the value given there); "#" starts a comment, "set key=value ..." holds for the lines after it.
The result is the cycles of the CPU's clock for one primitive, from the difference of a long and a short list."""
import struct, sys

KEYS = dict(prim=6, target=3, swz=1, ram=1, linear=0, cull=0, format=-1, batch=0, flags=0, vertex=0x11E, count=400, columns=0, x=0, y=0, w=32, h=32, dx=0, dy=0, wrap=0, same=0, scale=1.0, before="", between="", with_=0, vertices=0, figure=0)
NAMES = dict(sprites=6, triangles=3, strips=4, copy=7, none=-1, t5650=0, t5551=1, t4444=2, t8888=3, t4=4, t8=5, blend=1, depth=6, depth_test=4, depth_fail=8, alpha_fail=16, clear=32, modulate=64, transform=256, masked=512)


def number(s):
    return sum(NAMES[p] if p in NAMES else float(p) if "." in p else int(p, 0) for p in s.split("+"))


def main(source, out, runs="3"):
    held, items = dict(KEYS), []
    for n, line in enumerate(open(source, encoding="utf-8"), 1):
        line = line.split("#")[0].strip()
        if not line:
            continue
        name, _, rest = line.partition("|")
        now = held if line.startswith("set ") else dict(held)
        for w in (line[4:] if now is held else rest).split():
            k, v = w.split("=")
            k = "with_" if k == "with" else k
            if k not in KEYS:
                sys.exit("%s:%d: %s" % (source, n, k))
            now[k] = v
        if now is held:
            continue
        d = {k: v if k in ("before", "between") else number(str(v)) for k, v in now.items()}
        d["dx"] = d["dx"] or d["w"]
        d["dy"] = d["dy"] or d["h"]
        d["columns"] = d["columns"] or max(1, int((480 - d["x"] - d["w"]) // d["dx"]) + 1)
        d["wrap"] = d["wrap"] or max(1, int((272 - d["y"] - d["h"]) // d["dy"]) + 1) * d["dy"]
        words = [([int(x, 16) for x in d[k].split(",") if x] + [0] * 8)[:8] for k in ("before", "between")]
        items.append(struct.pack("<32s6BbB4H8hf19I", name.strip().encode(), d["prim"], d["target"], d["swz"], d["ram"], d["linear"], d["cull"], d["format"], d["batch"], d["flags"], d["vertex"], d["count"], d["columns"],
                                 d["x"], d["y"], d["w"], d["h"], d["dx"], d["dy"], d["wrap"], d["same"], d["scale"], *words[0], *words[1], d["with_"], d["vertices"], d["figure"]))
    open(out, "wb").write(struct.pack("<4sIII", b"DRAW", len(items), int(runs), len(items[0])) + b"".join(items))
    print("%d drawings of %d bytes" % (len(items), len(items[0])))


if __name__ == "__main__":
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    main(*sys.argv[1:4])
