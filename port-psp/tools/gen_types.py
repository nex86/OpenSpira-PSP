#!/usr/bin/env python3
"""Pointer fields of the game's global variables, from the debug information of the compiled decomp.

usage: gen_types.py <objdump> <folder with .o files made with -g> <output .tsv>
Output: name, size, then the byte offsets of its pointer fields ("p") and "?" where the type is an untyped byte block.
Used by gen_ee_data.py: the words of the disc's initialized data that are pointers.
"""
import re, subprocess, sys, glob, os
from multiprocessing import Pool

HEAD = re.compile(r'^ <(\d+)><([0-9a-f]+)>: Abbrev Number: (\d+)(?: \((\w+)\))?')
ATTR = re.compile(r'^\s+<[0-9a-f]+>\s+(DW_AT_\w+)\s*:\s*(?:\(indirect string, offset: (?:0x)?[0-9a-f]+\): )?(.*?)\s*$')


def parse(args):
    objdump, path = args
    out = subprocess.run([objdump, "--dwarf=info", path], capture_output=True, text=True, errors="replace").stdout
    dies, stack, cur = {}, [], None
    for line in out.split("\n"):
        m = HEAD.match(line)
        if m:
            depth = int(m[1])
            if m[4] is None:
                cur = None
                continue
            cur = {"tag": m[4], "kids": []}
            dies[int(m[2], 16)] = cur
            del stack[depth:]
            if stack:
                stack[-1]["kids"].append(cur)
            stack.append(cur)
            continue
        m = ATTR.match(line)
        if m and cur is not None:
            cur[m[1]] = m[2]

    def ref(d):
        t = d.get("DW_AT_type")
        return dies.get(int(t.strip("<>").replace("0x", ""), 16)) if t else None

    def num(d, k, default=0):
        v = d.get(k)
        if v is None:
            return default
        m = re.match(r'-?\d+|0x[0-9a-f]+', v)
        return int(m[0], 0) if m else default

    def size(d):
        if d is None:
            return 0
        if "DW_AT_byte_size" in d:
            return num(d, "DW_AT_byte_size")
        if d["tag"] == "DW_TAG_array_type":
            n = 1
            for k in d["kids"]:
                if k["tag"] == "DW_TAG_subrange_type":
                    n *= num(k, "DW_AT_upper_bound", -1) + 1 if "DW_AT_upper_bound" in k else num(k, "DW_AT_count", 0)
            return n * size(ref(d))
        if d["tag"] in ("DW_TAG_typedef", "DW_TAG_const_type", "DW_TAG_volatile_type"):
            return size(ref(d))
        return 4 if d["tag"] == "DW_TAG_pointer_type" else 0

    memo = {}

    def pointers(d, depth=0):
        """offsets of pointers in one object; words that a union uses both ways count as pointers"""
        if d is None or depth > 12:
            return ()
        if id(d) in memo:
            return memo[id(d)]
        t, r = d["tag"], ()
        if t == "DW_TAG_pointer_type":
            r = (0,)
        elif t in ("DW_TAG_typedef", "DW_TAG_const_type", "DW_TAG_volatile_type"):
            if t == "DW_TAG_typedef" and d.get("DW_AT_name") in ("sptr", "uptr"):
                r = (0,)
            else:
                r = pointers(ref(d), depth)
        elif t in ("DW_TAG_structure_type", "DW_TAG_union_type"):
            s = set()
            for k in d["kids"]:
                if k["tag"] == "DW_TAG_member" and "DW_AT_data_bit_offset" not in k and "DW_AT_bit_size" not in k:
                    o = num(k, "DW_AT_data_member_location")
                    s.update(o + p for p in pointers(ref(k), depth + 1))
            r = tuple(sorted(s))
        elif t == "DW_TAG_array_type":
            e = ref(d)
            n, es = size(d), size(e)
            ps = pointers(e, depth + 1)
            if ps and es:
                r = tuple(o + p for o in range(0, max(n, es), es) for p in ps) if n else tuple(-1 - p for p in ps) + (-1000000 - es,)
        memo[id(d)] = r
        return r

    res = {}
    for d in dies.values():
        if d["tag"] == "DW_TAG_variable" and d.get("DW_AT_external") and d.get("DW_AT_name"):
            t = ref(d)
            res[d["DW_AT_name"]] = (size(t), pointers(t))
    return res


def main():
    objdump, folder, target = sys.argv[1:4]
    files = sorted(glob.glob(os.path.join(folder, "*.o")))
    all_vars = {}
    with Pool() as pool:
        for res in pool.imap_unordered(parse, [(objdump, f) for f in files], 4):
            for n, (s, p) in res.items():
                o = all_vars.get(n)
                all_vars[n] = (s, p) if not o else (max(s, o[0]), tuple(sorted(set(p) | set(o[1]))))
    with open(target, "w", newline="\n") as f:
        for n in sorted(all_vars):
            s, p = all_vars[n]
            f.write("%s\t%d\t%s\n" % (n, s, " ".join(map(str, p))))
    print("%d variables, %d with pointers" % (len(all_vars), sum(1 for s, p in all_vars.values() if p)))


main()
