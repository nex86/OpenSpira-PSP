#!/usr/bin/env python3
"""What the decomp knows about the releases whose code and data lie elsewhere than on the PAL discs.

usage: release.py defines <decomp checkout> <release>      the compiler's switches

The decomp names everything after SCES_504.90 and has for each other release where those things are there (config/targets, config/ee_data,
config/overlay_targets). This file reads that; gen_ee_data.py and overlays.py use it.
"""
import importlib.util, json, os, sys

BASE = 0x01B00000  # a battle effect's program


def defines(decomp, key):
    layout = json.load(open(os.path.join(decomp, "config/targets", key + ".json")))
    return ["FFX_TARGET_" + key.upper().replace("-", "_")] + layout.get("defines", [])


class Release:
    def __init__(s, decomp, key):
        spec = importlib.util.spec_from_file_location("ee_elf", os.path.join(decomp, "tools/ee_elf.py"))
        elf = importlib.util.module_from_spec(spec)
        sys.modules["ee_elf"] = elf
        spec.loader.exec_module(elf)
        read = lambda folder: json.load(open(os.path.join(decomp, "config", folder, key + ".json")))
        s.key, s.target, data, s.effects = key, read("targets"), read("ee_data"), read("overlay_targets")
        s.symbols = {n: int(a, 0) for n, a in s.target["symbols"].items()}
        s.units = {n: (int(u["start"], 0), int(u["size"], 0)) for n, u in s.target["units"].items()}
        place = lambda n: int(n, 16) if n.startswith("0x") else s.symbols[n]
        spans, pal = elf.LAYOUTS[key].sections(), elf.LAYOUTS["pal"].sections()
        s.data_lo, s.data_hi = spans[".data"][0], sum(spans[".lit4"])
        s.ee_lo = min(0x300000, s.data_lo & ~0xFFF)  # where ee_mem begins
        s.map, s.new = [], []  # (first, end, place in the release) of the PAL program's data; (first, end) of what only the release has
        for section, parts in data["regions"].items():
            starts = [place(n) for n, _ in parts] + [sum(spans[section])]
            for (_, old), at, end in zip(parts, starts, starts[1:]):
                if old is None:
                    s.new.append((at, end))
                else:
                    s.map.append((int(old, 0), int(old, 0) + end - at, at))
        s.map.append((pal[".vutext"][0], sum(pal[".vutext"]), spans[".vutext"][0]))
        s.map += [(int(a, 0), int(b, 0), place(n)) for a, b, n in data["bss"]]

    def at(s, a):
        """the place in the release of an address in the PAL program's data; None = it is not there"""
        hits = {to + a - lo for lo, hi, to in s.map if lo <= a < hi}
        return hits.pop() if len(hits) == 1 else None


if __name__ == "__main__":
    if sys.argv[1] == "defines":
        print(" ".join("-D" + d for d in defines(*sys.argv[2:4])))
