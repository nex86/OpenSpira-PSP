#!/bin/sh
# Is everything of the game in the port? Linux: tools/check_complete.sh <decomp checkout> <build folder>
# Compares the decomp's list of all functions of SCES_504.90 with what the program and its objects define. Missing functions of the SDK are
# expected (src/ takes their place); of the game only the start code, two fonts (data), KeThBP_MkGifPk's inner functions and the six motion functions
# that game/src/game/chr/port_motion.c does in one pass may be missing.
NM=${PSPDEV:-$HOME/pspdev-v20261203/pspdev}/bin/psp-nm
T=$(mktemp -d) || exit 1
$NM "$2/OpenSpira.elf" | awk '$2 ~ /[tTwW]/ {print $3}' | sort -u > "$T/have"
find "$2/obj" -name '*.o' ! -path '*/overlays/*' -exec $NM {} + 2>/dev/null | awk '$2 ~ /[tTwW]/ {print $3}' | sort -u > "$T/obj"
python3 - "$1/config" "$T" <<'P'
import re, sys
config, t = sys.argv[1:]
have, obj = (set(open(t + "/" + n).read().split()) for n in ("have", "obj"))
names, regions, total, missing, unused = {}, [], {}, {}, {}
for m in re.finditer(r"^(\w+) = 0x([0-9a-fA-F]+);", open(config + "/symbol_addrs.txt").read(), re.M):
    names.setdefault(int(m[2], 16), []).append(m[1])
for l in open(config + "/modules.tsv"):
    x = l.split("\t")
    if x[0].startswith("0x"):
        regions.append((int(x[0], 16), int(x[1], 16), x[2]))
for l in open(config + "/funcs.txt"):
    n, a = l.split()[0], int(l.split()[1], 16)
    all, r = names.get(a, []) + [n], next((r[2] for r in regions if r[0] <= a < r[1]), "?")
    total[r] = total.get(r, 0) + 1
    if not have & set(all):
        (unused if obj & set(all) else missing).setdefault(r, []).append(all[0])
for r in sorted(total):
    m = missing.get(r, [])
    print("%-18s %5d functions, %3d compiled but unused, %3d missing%s" % (r, total[r], len(unused.get(r, [])), len(m), "" if r.startswith("sdk") or not m else ": " + " ".join(m)))
P
rm -r "$T"
