#!/usr/bin/env python3
"""The battle effects' programs (disc group 0x11, the overlays at 0x01B00000), compiled and linked for the PSP.

usage: overlays.py link <decomp checkout> <object folder> <main program's object list> <gen/overlay_addrs.txt>
                   <overlays.bin> <overlay_imports.S>
       overlays.py addresses <decomp checkout> <object folder> <functions.json> <folder with the files of SCES_504.90> > gen/overlay_addrs.txt
       overlays.py check <decomp checkout> <object folder> <main program's object list> <gen/overlay_addrs.txt> <output folder>
                   <functions.json> <folder with the files of SCES_504.90> <the same of SCES_504.92> <report>

link writes data/overlays.bin, the machine code of all containers: only compiled code and addresses, no game data. The loader (src/overlay.c)
reads one container's part into a buffer, sets its addresses and turns the pointers in the PS2 file's data into host pointers. A container's
part (little-endian words):
  code size, relocations (words), functions, first code address on the PS2 - 0x01B00000 (the data with pointers ends there), then
  code         the .text and constants of all its units
  relocations  word index | type << 16 | symbol << 18; type 0 = word, 1 = jump, 2 = high half (the low half follows as a word), 3 = low half;
               symbol 0 = the code, 1 = ee_mem, others = overlay_imports[symbol - 2]
  functions    PS2 address - 0x01B00000, place in the code; ascending
The file starts with "OVL2", a number that the program knows, too (overlay_build), the count of containers and place and size of each.
overlay_imports.S holds the functions and variables of the main program that the units use, and the functions that the PS2 files' data points to.

addresses and check need the extracted files (named %05d.bin with the number in the group, or as the decomp's audit names them) and the decomp's
build/overlay-map/functions.json (tools/overlay_map.py). gen/overlay_addrs.txt holds addresses only: where each unit's functions start on the
PS2, and which functions of the main program the files' data points to.
"""
import bisect, collections, json, os, re, runpy, struct, sys, zlib

BASE, FIRST, CONTAINERS = 0x1B00000, 9044, 714
EE_LO, DATA_LO = 0x300000, 0x300500
R32, R26, RHI, RLO = 2, 4, 5, 6
TYPE = {R32: 0, R26: 1, RHI: 2, RLO: 3}
# function starts that overlay_map.py joins or splits, seen in the machine code
STARTS = {
    "09088/ovl_09088_next_scene9": (0, 16, 32, 48, 64, 80), "09098/ovl_09098_3f18": (0, 16, 32, 48, 64), "09114/ovl_09114_01b10110": (0,),
    "09224/ovl_09224_01b056e8": (0,), "09386/ovl_09386_3fb0": (0,), "09393/ovl_09393_1140": (0,), "09419/ovl_09419_14a8": (0,),
    "09478/ovl_09478_01b10040": (0,), "09490/ovl_09490_3028": (0, 88), "09490/ovl_09490_12d8": (0,), "09493/ovl_09493_1018": (0,),
    "09555/ovl_09555_1d08": (0, 104, 144, 664, 712, 720, 880, 1008, 1216, 1424, 1472, 1616, 1664, 1880, 2144, 2896, 3232, 3544, 3600,
                             3608, 3720),
    "09558/ovl_09558_ffd0": (0,), "09559/ovl_09559_01b03aa8": (0, 16), "09567/ovl_09567a": (0, 8, 400, 592, 672),
    "09575/ovl_09575_0b28": (0, 16), "09607/ovl_09607_01b02a90": (0, 592), "09614/ovl_09614_01b10060": (0,),
    "09633/ovl_09633_1498": (0, 416, 712, 816, 1256, 1368, 1472, 1512, 2032, 2176, 2384), "09635/ovl_09635_18e8": (0, 112),
    "09646/ovl_09646_1298": (0, 40, 144, 560, 872, 976, 1488, 1600, 1704, 2408, 2504, 2896, 3280, 3664, 4064, 4568),
    "09653/ovl_09653_01b0d438": (0, 248, 304), "09653/ovl_09653_01b0ff20": (0,), "09654/ovl_09654_01b00fa8": (0,),
    "09656/ovl_09656_2e48": (0, 96), "09688/ovl_09688_5938": (0, 24, 248, 408, 552, 1160, 1800),
}


def moved(a):
    """the same code address in SCES_504.92"""
    return a + 64 if a >= 0x2F7FC0 else a + 8 if a >= 0x1CEB28 else a


class Obj:
    """an object file: its loaded sections as one block, the relocations against it, its symbols"""
    def __init__(s, path, only_names=False):
        d = open(path, "rb").read()
        off, = struct.unpack_from("<I", d, 0x20)
        n, sx = struct.unpack_from("<HH", d, 0x30)
        sh = [struct.unpack_from("<10I", d, off + i * 40) for i in range(n)]
        text = lambda t, o: d[t[4] + o:d.index(b"\0", t[4] + o)].decode()
        s.syms, s.relocs, s.funcs = [], [], []
        place, code = {}, bytearray()
        for i, h in enumerate(sh):
            if h[1] in (1, 8) and h[2] & 2 and h[5]:  # .text, .rodata..., .bss
                code += bytes(-len(code) % max(h[8], 4))
                place[i] = len(code)
                code += d[h[4]:h[4] + h[5]] if h[1] == 1 else bytes(h[5])
        s.code, s.names = bytes(code), {}
        for h in sh:
            if h[1] == 2:
                for o in range(h[4], h[4] + h[5], 16):
                    name, value, size, info, _, x = struct.unpack_from("<IIIBBH", d, o)
                    name = text(sh[h[6]], name)
                    at = place[x] + value if x in place else None
                    s.syms.append((name, at, x))
                    if x and x < 0xFF00 and info >> 4:
                        s.names[name] = (info & 15, size)
                    if info & 15 == 2 and x:
                        s.funcs.append((at, name, size, info >> 4))
                    if x == 0xFFF2:
                        sys.exit("%s: common symbol %s" % (path, name))
        s.funcs.sort()
        word = lambda a: struct.unpack_from("<I", s.code, a)[0]
        for h in sh:
            if h[1] == 9 and h[7] in place and not only_names:
                rel = [struct.unpack_from("<II", d, h[4] + o) for o in range(0, h[5], 8)]
                for i, (at, info) in enumerate(rel):
                    sym, t, at = info >> 8, info & 255, at + place[h[7]]
                    w = word(at)
                    if t == R32:
                        add = w
                    elif t == R26:
                        add = (w & 0x3FFFFFF) << 2
                    else:
                        lo = at if t == RLO else next(a + place[h[7]] for a, x in rel[i:] if x == sym << 8 | RLO)
                        lo = (word(lo) & 0xFFFF ^ 0x8000) - 0x8000
                        add = lo if t == RLO else (w << 16) + lo & 0xFFFFFFFF
                    s.relocs.append((at, t, sym, add))


class Decomp:
    def __init__(s, path):
        v = runpy.run_path(os.path.join(path, "overlays/verify_overlays.py"), run_name="overlays")
        s.units, s.layouts = v["OVERLAY_UNITS"], v["unit_layouts"]
        table = v["load_funcs_txt"]()
        s.resident = lambda name: v["resident_symbol"](name, table)
        s.names = collections.defaultdict(list)
        for l in open(os.path.join(path, "config/names_applied.tsv")):
            if l[0] != "#":
                a, old, new = l.split("\t")[:3]
                s.names[int(a, 16)] += [new, old]
        for n, a in list(table.items()) + list(v["RESIDENT_SYMS"].items()):
            s.names[a].append(n)
        s.functions = {}
        for l in open(os.path.join(path, "config/funcs.txt")):
            n, a = l.split()[:2]
            s.functions[int(a, 16)] = n


def unit_name(u):
    return u["src"][len("overlays/group11/"):-2]


def read_addresses(path):
    units, data = {}, []
    for l in open(path):
        w = l.split()
        if w[0] == "unit":
            units[w[1]] = [int(x) for x in w[2:]]
        elif w[0] == "data":
            data += [int(x, 16) for x in w[1:]]
    return units, data


def source_functions(o, count):
    """a unit's functions in the order of the source, without the compiler's own copies; only the global ones if that fits the count"""
    fs = [f for f in o.funcs if "." not in f[1]]
    return fs if len(fs) == count else [f for f in fs if f[3] == 1]


class Linker:
    def __init__(s, decomp, objects, main_list, addresses):
        s.dc = Decomp(decomp)
        s.starts, s.data = read_addresses(addresses)
        s.main, s.places = {}, set()
        for path in open(main_list).read().split():
            places = path.endswith("ee_syms.o")
            for n, (kind, size) in Obj(path, True).names.items():
                s.main[n] = (kind, size)
                if places:
                    s.places.add(n)
        s.objs = {}
        s.containers = collections.defaultdict(list)
        for u in s.dc.units:
            name = unit_name(u)
            if name not in s.objs:
                s.objs[name] = Obj(os.path.join(objects, "overlays/group11", name + ".o"))
            for l in s.dc.layouts(u):
                s.containers[l["cid"]].append((l["text_start"], l["text_end"], name, l["syms"]))
        s.funcs = {}
        for name, o in s.objs.items():
            fs = source_functions(o, len(s.starts[name]))
            if len(fs) != len(s.starts[name]):
                sys.exit("%s: %d functions on the PS2, %d here" % (name, len(s.starts[name]), len(fs)))
            s.funcs[name] = list(zip(s.starts[name], fs))
        # variables that the game's own C files define: they are not in ee_mem
        s.own = sorted((a, s.main[n][1], n) for a, ns in s.dc.names.items() if a >= DATA_LO
                       for n in ns if n in s.main and n not in s.places)
        s.imports, s.index, s.cache = [], {}, {}

    def symbol(s, name):
        """index of a main program's symbol"""
        if name not in s.index:
            s.index[name] = len(s.imports) + 2
            s.imports.append(name)
        return s.index[name]

    def outside(s, name, a):
        """(symbol, addend) for a name of the main program or an address in the PS2's memory; a = PS2 address or None"""
        key = name, a
        if key not in s.cache:
            if a is not None and BASE <= a < 0x2000000:
                r = 1, a - EE_LO
            else:
                r = None
                for n in [name] + (s.dc.names[a] if a is not None else []):
                    if n in s.main and n not in s.places:
                        r = s.symbol(n), 0
                        break
                if name == "ee_mem":
                    r = 1, 0
                if r is None and a is not None and DATA_LO <= a < BASE:
                    i = bisect.bisect_right(s.own, (a, 1 << 32)) - 1
                    if i >= 0 and a < s.own[i][0] + s.own[i][1]:
                        r = s.symbol(s.own[i][2]), a - s.own[i][0]
                    else:
                        r = 1, a - EE_LO
                if r is None:
                    r = s.symbol(name), 0  # the C library's; the linker says it if there is none
            s.cache[key] = r
        return s.cache[key]

    def container(s, cid):
        """machine code, relocation words, functions {PS2 address: place}, first and last code address"""
        chosen, at, end = [], {}, 0
        for start, stop, name, syms in sorted(s.containers[cid], key=lambda x: (x[0], -x[1])):
            new = [(start + off, f[0]) for off, f in s.funcs[name] if start + off not in at and start + off >= end]
            if new:
                chosen.append((name, syms, new))
                at.update((a, None) for a, _ in new)
            end = max(end, stop)
        lo, hi = min(x[0] for x in s.containers[cid]), end
        code, base = bytearray(), []
        for name, _, new in chosen:
            base.append(len(code))
            at.update((a, len(code) + f) for a, f in new)
            code += s.objs[name].code
            code += bytes(-len(code) % 16)
        rel, problems, refs = [], [], []
        for (name, syms, _), b in zip(chosen, base):
            o = s.objs[name]
            target = []
            for n, place, x in o.syms:
                if x:
                    target.append((0, b + place) if place is not None else None)
                    continue
                if n.startswith("VFPU_"):  # a constant of the vector unit: the assembler lists its name, too, but nothing refers to it
                    target.append(None)
                    continue
                a = syms.get(n)
                if a is None and n:
                    a = s.dc.resident(n) if n not in s.main or n in s.dc.names.get(s.dc.resident(n), ()) else None
                if a is not None and lo <= a < hi:
                    if a not in at:
                        problems.append("%s: %s = %08x is no function start" % (name, n, a))
                        target.append(None)
                    else:
                        target.append((0, at[a]))
                else:
                    target.append(s.outside(n, a) if n else None)
            for place, t, sym, add in o.relocs:
                if target[sym] is None:
                    problems.append("%s: relocation at %x" % (name, place))
                    continue
                k, value = target[sym]
                value = value + add & 0xFFFFFFFF
                p = b + place
                w, = struct.unpack_from("<I", code, p)
                rel.append(p // 4 | TYPE[t] << 16 | k << 18)
                if t == R32:
                    w = value
                elif t == R26:
                    w = w & 0xFC000000 | value >> 2 & 0x3FFFFFF
                elif t == RHI:
                    w = w & 0xFFFF0000 | value >> 16
                    rel.append(value & 0xFFFF)
                else:
                    w = w & 0xFFFF0000 | value & 0xFFFF
                struct.pack_into("<I", code, p, w)
        return code, rel, at, lo, hi, problems, chosen, base


def link(argv):
    k = Linker(*argv[:4])
    parts, problems = {}, []
    biggest = relocs = 0
    for cid in sorted(k.containers):
        code, rel, at, lo, hi, bad, _, _ = k.container(cid)
        problems += ["%d: %s" % (cid, b) for b in bad]
        if len(code) > 0x40000:
            problems.append("%d: %d bytes of code" % (cid, len(code)))
        if len(rel) * 4 + len(at) * 8 > hi - lo:  # the loader reads them over the PS2's machine code
            problems.append("%d: %d relocation words, %d functions, only %d bytes" % (cid, len(rel), len(at), hi - lo))
        fs = [x for a in sorted(at) for x in (a - BASE, at[a])]
        parts[cid - FIRST] = struct.pack("<4I", len(code), len(rel), len(at), lo - BASE) + code + struct.pack("<%dI" % (len(rel) + len(fs)), *rel, *fs)
        biggest, relocs = max(biggest, len(code)), max(relocs, len(rel) * 4 + len(at) * 8)
    if len(k.imports) > 0x3FFE:
        problems.append("%d imports" % len(k.imports))
    data = []
    for a in k.data:  # functions that the files' data points to
        n = next((n for n in k.dc.names[a] if n in k.main), None)
        data.append((a, n))
        if n is None:
            problems.append("the data's function %08x %s is not in the build" % (a, k.dc.functions.get(a)))
    if problems:
        sys.exit("\n".join(problems))
    pos = 12 + CONTAINERS * 8
    index, body = b"", b""
    chunks = []
    for i in range(CONTAINERS):
        p = parts.get(i, b"")
        index += struct.pack("<2I", pos if p else 0, len(p))
        chunks.append(p)
        pos += len(p)
    build = zlib.crc32(index + b"".join(chunks) + " ".join(k.imports).encode()) | 1
    os.makedirs(os.path.dirname(argv[4]), exist_ok=True)
    with open(argv[4], "wb") as f:
        f.write(b"OVL2" + struct.pack("<2I", build, CONTAINERS) + index + b"".join(chunks))
    with open(argv[5], "w", newline="\n") as f:
        f.write("/* generated by tools/overlays.py: what the battle effects' programs use of the main program */\n\t.section .rodata\n\t.balign 4\n"
                "\t.globl overlay_build\noverlay_build:\t.word 0x%x\n\t.globl overlay_code_max\noverlay_code_max:\t.word %d\n"
                "\t.globl overlay_imports\noverlay_imports:\n" % (build, biggest))
        f.write("".join("\t.word %s\n" % n for n in k.imports))
        f.write("\t.globl overlay_func_count\noverlay_func_count:\t.word %d\n\t.globl overlay_funcs\noverlay_funcs:\n" % len(data))
        f.write("".join("\t.word 0x%x, %s\n" % d for d in data))
        f.write("\t.bss\n\t.balign 64\n\t.globl overlay_code\noverlay_code:\t.space %d\n" % biggest)
    print("%d containers, %.1f MB, code of one up to %d bytes, relocations up to %d; %d imports, %d functions in data"
          % (len(parts), pos / 1e6, biggest, relocs, len(k.imports), len(data)))


def image(folder, cid):
    for name in ("%05d.bin" % (cid - FIRST), "overlay-group11-file%05d.bin" % cid):
        path = os.path.join(folder, name)
        if os.path.exists(path):
            return open(path, "rb").read()
    sys.exit("no file for %d in %s" % (cid, folder))


def addresses(argv):
    decomp, objects, functions, files = argv
    d = Decomp(decomp)
    starts = collections.defaultdict(list)
    for f in json.load(open(functions))["functions"]:
        starts[f["container"]].append(BASE + f["offset"])
    lows, out, bad = {}, {}, []
    for u in d.units:
        name = unit_name(u)
        o = Obj(os.path.join(objects, "overlays/group11", name + ".o"))
        found = None
        for l in d.layouts(u):
            lows[l["cid"]] = min(lows.get(l["cid"], 1 << 32), l["text_start"])
            s = sorted(starts[l["cid"]])
            s = [a - l["text_start"] for a in s[bisect.bisect_left(s, l["text_start"]):bisect.bisect_left(s, l["text_end"])]]
            for s in ([0] + list(STARTS.get(name, s))[1:], [0] + s):  # the map sometimes misses the place of the first one
                if found is None and len(source_functions(o, len(s))) == len(s):
                    found = s
        if found is None or out.get(name, found) != found:
            bad.append(name)
        out[name] = found
    if bad:
        sys.exit("no function starts for " + " ".join(bad))
    refs = set()
    for cid, lo in lows.items():
        data = image(files, cid)
        refs.update(w for w, in struct.iter_unpack("<I", data[:lo - BASE]) if 0x1CEB28 <= w < DATA_LO and w in d.functions)
    print("# generated by tools/overlays.py addresses: the units' function starts and the main program's functions in the files' data (SCES_504.90)")
    for name in sorted(out):
        print("unit", name, *out[name])
    refs = sorted(refs)
    for i in range(0, len(refs), 12):
        print("data", *("%x" % a for a in refs[i:i + 12]))


if __name__ == "__main__":
    {"link": link, "addresses": addresses}[sys.argv[1]](sys.argv[2:])
