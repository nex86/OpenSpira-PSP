#!/usr/bin/env python3
"""The game's global data: addresses and pointers. No game data goes into the output, only addresses.

usage: gen_ee_data.py <decomp checkout> <types.tsv> <undefined symbols> <defined symbols> <SCES_504.90> <SCES_504.92> <output folder>
                      [<release> <its program>]

With a release (usa, jp-intl) for its program instead of the PAL ones: the decomp says where the PAL program's data lies there (tools/release.py).

The decomp's C code declares the globals of the PS2 executable without defining them. The port keeps the PS2's data, heap and work areas
in one block, ee_mem (EE 0x00300000..0x02000000; the start is another one in some releases), fills the initialized part from the executable on the user's disc and gives
every global its place in the block:
  ee_syms.S     name = ee_mem + offset, for every global that the code uses
  ee_dead.c     functions of the developers' version that the retail disc does not have
  ee_relocs.c   the words of the initialized data that hold addresses: data pointers (add the block's address) and function
                pointers (EE address of the function -> the function compiled for this host)
  ee_layout.h   where the block and the initialized data begin and end
A word counts as a function pointer if it is the start of a function and the two PAL discs prove it (the code behind 0x1CEB28 is
shifted there) or its variable has a pointer there. A word counts as a data pointer if its value lies in the data and the type of its variable has a pointer there;
in data without a declared type, if the value is a known symbol or the neighbours are pointers too. The rest is listed in ee_check.txt.
"""
import re, struct, sys, os, bisect
import release

DATA_LO, DATA_HI, BSS_HI = 0x300500, 0x57CB0C, 0x7963E8
MEM_LO, MEM_HI = 0x300000, 0x2000000
GAP, TOP = 0x797000, 0x1B00000  # ee_mem leaves out what is between them: behind the variables, the PS2's MFIFO and heap (src/ee_mem.c)
# resources in the executable (models, effects, textures): offsets that the game relocates itself
BINARY = {"g_OpEncounterOef2Buf", "g_AbmapNodeHaloModel", "g_OpEtTexOef2", "g_AbmapPppPartTable"}


def segments(path):
    d = open(path, "rb").read()
    ph, n = struct.unpack_from("<I", d, 0x1c)[0], struct.unpack_from("<H", d, 0x2c)[0]
    for i in range(n):
        t, off, va, _, fs, _, _, _ = struct.unpack_from("<8I", d, ph + i * 32)
        if t == 1 and fs:
            return va, d[off:off + fs]


def moved(rel, elf, functions, data, addr, pal):
    """The places of the pointers in another release's program, and the functions' addresses there. What the program has at these places must
    fit: each function has one address, in the order of the PAL program, and each pointer to data leads to the same thing as there."""
    va, img = segments(elf)
    word = lambda a: struct.unpack_from("<I", img, a - va)[0]
    fn_rel, data_rel, value, bad = [], [], {}, []
    for a, n in functions:
        b = rel.at(a)
        if b is None or not word(b):  # commands of the scripts that this release does not have
            print("%s has no %s" % (rel.key, n))
        elif value.setdefault(n, word(b)) != word(b) or not 0x100000 <= word(b) < rel.data_lo:
            bad.append("%s at %x and %x" % (n, value[n], word(b)))
        else:
            fn_rel.append((b, n))
    order = sorted((addr[n], v, n) for n, v in value.items())
    bad += ["%s and %s lie the other way round" % (x[2], y[2]) for x, y in zip(order, order[1:]) if x[1] > y[1] or x[0] != y[0] and x[1] == y[1]]
    for a in data:
        b, to = rel.at(a), pal(a)
        if b is None or word(b) != (rel.at(to) if to < BSS_HI else to):
            bad.append("the pointer at %x" % a)
        data_rel.append(b)
    if bad:
        sys.exit("%s: %s" % (rel.key, "; ".join(bad)))
    return sorted(fn_rel), sorted(data_rel), value


def main():
    decomp, types_tsv, undef, defined, elf90, elf92, out = sys.argv[1:8]
    rel = release.Release(decomp, sys.argv[8]) if len(sys.argv) > 8 else None
    data_lo, data_hi = (rel.data_lo, rel.data_hi) if rel else (DATA_LO, DATA_HI)
    mem_lo = rel.ee_lo if rel else MEM_LO
    addr, kind, alias = {}, {}, {}
    for l in open(os.path.join(decomp, "config/symbol_addrs.txt")):
        m = re.match(r"(\S+)\s*=\s*0x([0-9a-fA-F]+);", l)
        if m:
            addr[m[1]] = int(m[2], 16)
    for l in open(os.path.join(decomp, "config/names_applied.tsv")):
        if l[0] != "#":
            a, old, new, k, _ = l.rstrip("\n").split("\t")
            addr[old] = addr[new] = int(a, 16)
            kind[new] = k
    for l in open(os.path.join(decomp, "config/undefined_syms_auto.txt")):
        m = re.match(r"(\S+)\s*=\s*0x([0-9a-fA-F]+);", l)
        if m:
            addr.setdefault(m[1], int(m[2], 16))

    def address(s):
        if s in addr:
            return addr[s]
        m = re.match(r"(?:D|jtbl)_([0-9A-F]{8})$", s) or re.match(r"func_([0-9A-F]{6,8})$", s)
        return int(m[1], 16) if m else None

    have = set(open(defined).read().split())
    want = sorted(set(open(undef).read().split()) - have)
    syms, dead, sdk = [], [], []
    nowhere = []
    for s in want:
        a = address(s)
        data = a is not None and DATA_LO <= a < MEM_HI and not s.startswith("func_") and kind.get(s) != "func"
        if rel and (a is None or data) and data_lo <= rel.symbols.get(s, 0) < MEM_HI:
            syms.append((rel.symbols[s], s))
        elif a is None:
            sdk.append(s)
        elif data:
            b = rel.at(a) if rel and a < BSS_HI else a
            if b is None:
                nowhere.append(s)
            else:
                syms.append((b, s))
        elif a >= MEM_HI or a < 0x100000:
            dead.append(s)  # debug code that the retail disc does not have
        else:
            sdk.append(s)
    if nowhere:
        sys.exit("not known where this release has " + ", ".join(nowhere))
    os.makedirs(out, exist_ok=True)
    with open(os.path.join(out, "ee_layout.h"), "w", newline="\n") as f:
        f.write("/* generated by tools/gen_ee_data.py: the PS2 program's memory that ee_mem stands for, and its initialized data */\n"
                "#define EE_LO 0x%08xu\n#define EE_GAP 0x%08xu\n#define EE_TOP 0x%08xu\n#define EE_HI 0x%08xu\n#define DATA_LO 0x%08xu\n#define DATA_HI 0x%08xu\n" % (mem_lo, GAP, TOP, MEM_HI, data_lo, data_hi))
    with open(os.path.join(out, "ee_syms.S"), "w", newline="\n") as f:
        f.write("/* generated by tools/gen_ee_data.py: the places of the PS2 executable's globals in ee_mem */\n"
                "\t.section .bss.ee_mem,\"aw\",%%nobits\n\t.balign 64\n\t.globl ee_mem\nee_mem:\n\t.space 0x%x\n" % (GAP - mem_lo + MEM_HI - TOP))
        for a, s in syms:
            if GAP <= a < TOP:
                sys.exit("%s lies in the gap: %x" % (s, a))
            a -= TOP - GAP if a >= TOP else 0
            f.write("\t.globl %s\n\t.set %s, ee_mem + 0x%x\n" % (s, s, a - mem_lo))
    with open(os.path.join(out, "sdk_wanted.txt"), "w", newline="\n") as f:
        f.write("\n".join(sdk) + "\n")
    with open(os.path.join(out, "ee_dead.c"), "w", newline="\n") as f:
        f.write("/* generated by tools/gen_ee_data.py: debug functions of the developers' version, called behind ffx_debugmode only */\n"
                "void host_dead(const char *name);\n")
        for n in dead:
            f.write("int %s[64];\n" % n if n.startswith("g_") else "void %s(void) { host_dead(\"%s\"); }\n" % (n, n))

    # --- pointers in the initialized data
    va, img = segments(elf90)
    va2, img2 = segments(elf92)
    word = lambda i, base, a: struct.unpack_from("<I", i, a - base)[0]
    funcs = {a: s for s, a in addr.items() if 0x100000 <= a < DATA_LO and s in have}
    allfuncs = {}
    for l in open(os.path.join(decomp, "config/funcs.txt")):
        n, a, sz = l.split()[:3]
        allfuncs[int(a, 16)] = n
    for s, a in addr.items():  # functions that funcs.txt does not list
        if 0x100000 <= a < DATA_LO and s in have:
            allfuncs.setdefault(a, s)
    shift = lambda a: 64 if a >= 0x2F7FC0 else 8 if a >= 0x1CEB28 else 0
    typed = {}
    for l in open(types_tsv):
        n, s, p = l.rstrip("\n").split("\t")
        a = address(n)
        if a is not None and DATA_LO <= a < DATA_HI:
            typed[a] = (int(s), [int(x) for x in p.split()], n)
    # the start addresses of all known data symbols
    known = sorted({a for s, a in addr.items() if DATA_LO <= a < BSS_HI})
    kset = set(known)

    def owner(x):
        """(name, says pointer / no pointer / None = unknown) for the variable that covers x"""
        i = bisect.bisect_right(known, x) - 1
        a = known[i] if i >= 0 else None
        while a is not None and a not in typed and i > 0 and x - a < 4:
            break
        # the nearest typed variable at or before x that covers it
        j = i
        while j >= 0 and i - j < 64:
            t = typed.get(known[j])
            if t:
                size, ps, n = t
                o = x - known[j]
                if size and o < size:
                    return n, o in ps
                if not size:
                    limit = known[j + 1] if j + 1 < len(known) else DATA_HI
                    es = [-1000000 - p for p in ps if p <= -1000000]
                    if x < limit:
                        if es:
                            return n, (o % es[0]) in [-1 - p for p in ps if -1000000 < p < 0]
                        return n, None if not ps else False  # an array of unknown length: it may end before x
                if j == i and size:
                    return n, None
            j -= 1
        return None, None

    def string_start(v):
        """v is the 8-byte aligned start of a zero-terminated text in the initialized data"""
        if v % 8 or not DATA_LO < v < DATA_HI or img[v - va - 1]:
            return False
        s = img[v - va:v - va + 256].split(b"\0")[0]
        return len(s) > 1 and all(c >= 0x20 or c in b"\t\r\n\x1b" for c in s)

    fn_rel, data_rel, unresolved, check = [], [], {}, []
    for a in range(DATA_LO, DATA_HI, 4):
        v = word(img, va, a)
        if 0x100000 <= v < DATA_LO:
            if v not in allfuncs:
                if owner(a)[1] is True:
                    check.append("F %08x -> %08x left: a pointer, but no function known there" % (a, v))
                continue
            v2 = word(img2, va2, a)
            sure = v2 == v + shift(v) and shift(v) != 0
            if v2 != v + shift(v):
                check.append("F %08x -> %08x: the other disc has %08x" % (a, v, v2))
                continue
            n, p = owner(a)
            if not sure and p is False:
                check.append("f %08x -> %s: %s has no pointer there" % (a, allfuncs[v], n))
                continue
            if not sure and p is None:  # two small numbers side by side, the width and height of a menu's shape
                check.append("f %08x -> %08x left, type of %s unknown" % (a, v, n))
                continue
            if v in funcs:
                fn_rel.append((a, funcs[v]))
            else:
                unresolved.setdefault(allfuncs[v], []).append(a)
        elif DATA_LO <= v < BSS_HI or 0x1B00000 <= v < 0x2000000:
            n, p = owner(a)
            if p is True and v % 2 == 0:  # odd: two small numbers behind an array of unknown length
                data_rel.append(a)
            elif n in BINARY:
                continue
            elif p is None and (v in kset or string_start(v)) and v % 4 == 0:
                data_rel.append(a)
                check.append("d %08x -> %08x taken (%s), type of %s unknown" % (a, v, "symbol" if v in kset else "text", n))
            elif a == 0x578E04:
                data_rel.append(a)  # the DMA tag for the figures' VU1 program
            elif a >= 0x578E00:
                pass  # VU1 microcode and floating point constants
            else:
                check.append("d %08x -> %08x left, %s says %s" % (a, v, n, p))
    there = set(data_rel)
    for l in open(os.path.join(decomp, "config/ee_data/pal_pointers.tsv")):  # what the decomp's own list has beyond that
        w = l.split("#")[0].split()
        if w and w[1] == "data":
            data_rel += [a for a in range(int(w[0], 0), int(w[0], 0) + int(w[2]) * int(w[3]), int(w[3])) if a not in there]
    data_rel.sort()
    value = {n: addr[n] for _, n in fn_rel}
    if rel:
        fn_rel, data_rel, value = moved(rel, sys.argv[9], fn_rel, data_rel, addr, lambda a: word(img, va, a))
    with open(os.path.join(out, "ee_relocs.c"), "w", newline="\n") as f:
        f.write("/* generated by tools/gen_ee_data.py: the pointers in the PS2 executable's initialized data (addresses only) */\n"
                "#include \"ee_mem.h\"\n\n")
        names = sorted({n for _, n in fn_rel})
        for n in names:
            f.write("void %s();\n" % n)
        f.write("\nconst struct EeFuncRef ee_func_refs[] = {\n")
        for a, n in fn_rel:
            f.write("    { 0x%x, 0x%x, (void *)%s },\n" % (a, value[n], n))
        f.write("};\nconst int ee_func_ref_count = %d;\n\nconst unsigned int ee_data_refs[] = {\n" % len(fn_rel))
        for i in range(0, len(data_rel), 10):
            f.write("    " + " ".join("0x%x," % a for a in data_rel[i:i + 10]) + "\n")
        f.write("};\nconst int ee_data_ref_count = %d;\n" % len(data_rel))
    with open(os.path.join(out, "ee_check.txt"), "w", newline="\n") as f:
        f.write("\n".join(check) + "\n")
        for n, l in sorted(unresolved.items()):
            f.write("function not in the build: %s (%d places, %08x)\n" % (n, len(l), l[0]))
    print("globals %d, sdk %d, dead %d; function pointers %d, data pointers %d, unresolved functions %d, to check %d"
          % (len(syms), len(sdk), len(dead), len(fn_rel), len(data_rel), len(unresolved), len(check)))


main()
