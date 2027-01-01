#!/usr/bin/env python3
"""The battle effects' programs (disc group 0x11, the overlays at 0x01B00000), compiled and linked for the PSP.

usage: overlays.py link <decomp checkout> <object folder> <main program's object list> <gen/overlay_addrs.txt>
                   <overlays.bin> <overlay_imports.S> [<release> <its overlay_addrs.txt>]
       overlays.py variants <decomp checkout> <release>      the units that this release has in another form: <unit>@<form> ...
       overlays.py flags <decomp checkout> <release>         and the compiler's switches for each form: <form> <switch> ...
       overlays.py release <decomp checkout> <object folder> <gen/overlay_addrs.txt> <gen/ee_relocs.c> <the release's ee_relocs.c> <release>
                   <folder with the files of SCES_504.90> <the same of the release> > gen/<release>/overlay_addrs.txt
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
import release

BASE, FIRST, CONTAINERS = 0x1B00000, 9044, 714
EE_LO, DATA_LO = 0x300000, 0x300500
EE_GAP = 0x797000  # ee_mem has nothing from here to BASE, see src/ee_mem.h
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
    def __init__(s, path, key=None):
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
        s.functions, s.sizes = {}, {}
        for l in open(os.path.join(path, "config/funcs.txt")):
            n, a, size = l.split()[:3]
            s.functions[int(a, 16)] = n
            s.sizes[int(a, 16)] = int(size, 16)
        s.release = release.Release(path, key) if key else None
        if key:
            s.resident_at = {int(a, 0): int(b, 0) for a, b in s.release.effects["resident"].items()}
            here, before = os.getcwd(), sys.path[:]  # without this folder: the decomp has an "overlays", too
            sys.path[:] = [os.path.abspath(path)] + [x for x in before if not os.path.exists(os.path.join(x, "overlays.py"))]
            os.chdir(path)
            from tools import overlay_targets
            s.targets = overlay_targets
            os.chdir(here)
            sys.path[:] = before

    def form(s, u, effect):
        """how the release has a unit in an effect: "" = as the PAL disc"""
        return s.targets.variant(s.release.key, effect, u)

    def unit_size(s, start, end):
        """from the unit's start to the end of its last function; the release's list has this size, without the space up to the next unit"""
        last = max(a for a in s.functions if start <= a < end)
        return last - start + s.sizes[last]

    def switches(s, u, form):
        i = next(i for i, x in enumerate(s.targets.RELEASE_UNITS) if x is u or x["src"] == u["src"])
        return [f for f in s.targets.compile_options(i, form)[1] if f.startswith("-DFFX_")]

    def everywhere(s):
        """the units of each effect: container, name, unit, first address, its layout, its names' addresses, None, None"""
        for u in s.units:
            for l in s.layouts(u):
                yield l["cid"], unit_name(u), u, l["text_start"], l, l["syms"], None, None

    def placed(s):
        """The same for the release, whose effects are the PAL ones with other places: the name has the unit's form, then come the functions that the
        effect takes from the unit (None = all), and what gives an address of the PAL file the one here"""
        lists = s.pal = collections.defaultdict(list)
        for x in s.everywhere():
            lists[x[0] - FIRST].append(x)
        for l in lists.values():
            l.sort(key=lambda x: x[3])
        for effect, item in s.release.effects["effects"].items():
            for number, part in [(int(effect), item)] + [(int(n), x) for n, x in item.get("imports", {}).items()]:
                to = lambda a: BASE + part["moves"].get(str(a - BASE), a - BASE) if a is not None and BASE <= a < 0x2000000 else a
                chosen = [(i, None) for a, b in part["units"] for i in range(a, b + 1)] + [(int(i), n) for i, n in part.get("functions", {}).items()]
                for i, names in chosen:
                    u, l = lists[number][i][2], lists[number][i][4]
                    form = s.form(u, number)
                    name = unit_name(u) + ("@" + form if form else "")
                    syms = dict(l["syms"])
                    if form == "extract":  # as in the decomp's tools/overlay_targets.py
                        syms["g_extract_sound_cue_alt"] = syms["g_extract_sound_cue"] + 4
                    syms = {n: to(a) for n, a in syms.items()}
                    syms.update((n, BASE + a) for n, a in part["moves"].items() if not n.isdigit())  # a name that the PAL effect does not have
                    yield FIRST + int(effect), name, u, to(l["text_start"]), l, syms, names, to


def variants(argv):
    d = Decomp(*argv)
    return d, sorted({(name, u["src"]) for _, name, u, *_ in d.placed() if "@" in name})


def unit_name(u):
    return u["src"][len("overlays/"):-2]


def read_addresses(path):
    units, data = {}, []
    for l in open(path):
        w = l.split()
        if w[0] == "unit":
            units[w[1]] = [int(x) for x in w[2:]]
        elif w[0] == "data":
            data += [tuple(int(y, 16) for y in (x.split("=") * 2)[:2]) for x in w[1:]]  # there, in SCES_504.90
    return units, data


def source_functions(o, count):
    """a unit's functions in the order of the source, without the compiler's own copies; only the global ones if that fits the count"""
    fs = [f for f in o.funcs if "." not in f[1]]
    return fs if len(fs) == count else [f for f in fs if f[3] == 1]


class Linker:
    def __init__(s, decomp, objects, main_list, addresses, key=None, more=None):
        s.dc = Decomp(decomp, key)
        s.starts, s.data = read_addresses(addresses)
        if key:
            forms, s.data = read_addresses(more)
            s.starts.update(forms)
        s.main, s.places = {}, set()
        for path in open(main_list).read().split():
            places = path.endswith("ee_syms.o")
            for n, (kind, size) in Obj(path, True).names.items():
                s.main[n] = (kind, size)
                if places:
                    s.places.add(n)
        s.objs = {}
        s.containers = collections.defaultdict(list)
        for cid, name, _, start, l, syms, names, to in s.dc.placed() if key else s.dc.everywhere():
            if name not in s.objs:
                s.objs[name] = Obj(os.path.join(objects, "overlays", name + ".o"))
            if names:  # some of its functions only: each has a place of its own
                fs = {f[1]: off for off, f in zip(s.starts[name], source_functions(s.objs[name], len(s.starts[name])))}
                for n in names:
                    s.containers[cid].append((to(l["text_start"] + fs[n]) - fs[n], 0, name, syms, fs[n]))
            else:
                s.containers[cid].append((start, start + (l["text_end"] - l["text_start"] if "@" not in name else 0), name, syms, None))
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
        s.ee_lo = s.dc.release.ee_lo if key else EE_LO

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
                r = 1, a - s.ee_lo - (BASE - EE_GAP)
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
                    elif s.dc.release:
                        there = s.dc.resident_at.get(a, s.dc.release.at(a))
                        if there is None:
                            sys.exit("%s: not known where %s at %x is" % (s.dc.release.key, name, a))
                        r = 1, there - s.ee_lo
                    else:
                        r = 1, a - s.ee_lo
                if r is None:
                    r = s.symbol(name), 0  # the C library's; the linker says it if there is none
            s.cache[key] = r
        return s.cache[key]

    def container(s, cid):
        """machine code, relocation words, functions {PS2 address: place}, first and last code address"""
        chosen, at, end = [], {}, 0
        for start, stop, name, syms, only in sorted(s.containers[cid], key=lambda x: (x[0] + (x[4] or 0), -x[1])):
            new = [(start + off, f[0]) for off, f in s.funcs[name] if start + off not in at and start + off >= end and only in (None, off)]
            if new:
                chosen.append((name, syms, new, only))
                at.update((a, None) for a, _ in new)
            end = max(end, stop)
        lo, hi = min(at), max(end, max(at) + 4)
        code, base = bytearray(), []
        for name, _, new, _ in chosen:
            base.append(len(code))
            at.update((a, len(code) + f) for a, f in new)
            code += s.objs[name].code
            code += bytes(-len(code) % 16)
        rel, problems, refs = [], [], []
        for (name, syms, new, only), b in zip(chosen, base):
            o = s.objs[name]
            starts = sorted({f[0] for f in o.funcs}) + [len(o.code)]
            used = [(f, starts[bisect.bisect_right(starts, f)]) for _, f in new]
            relocs = [r for r in o.relocs if only is None or any(a <= r[0] < z for a, z in used)]  # the unit's other functions may name what is not in this effect
            needed = {r[2] for r in relocs}
            target = []
            for i, (n, place, x) in enumerate(o.syms):
                if i not in needed:
                    target.append(None)
                    continue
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
            for place, t, sym, add in relocs:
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
    k = Linker(*argv[:4], *argv[6:8])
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
    for there, a in k.data:  # functions that the files' data points to
        n = next((n for n in k.dc.names[a] if n in k.main), None)
        data.append((there, n))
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
        o = Obj(os.path.join(objects, "overlays", name + ".o"))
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


def release_addresses(argv):
    decomp, objects, pal_addresses, relocs, own_relocs, key, files, own_files = argv
    d = Decomp(decomp, key)
    starts, data = read_addresses(pal_addresses)
    parts = collections.defaultdict(list)
    for x in d.placed():
        parts[x[0]].append(x)
    from tools.overlay_map import function_ranges  # the decomp's
    out, bad = {}, []
    for cid, l in sorted(parts.items()):
        forms = [x for x in l if "@" in x[1]]
        if not forms:
            continue
        image = open(os.path.join(own_files, "%05d.bin" % (cid - FIRST)), "rb").read()
        end, = struct.unpack_from("<I", image, 28)
        end = end - BASE if 0x100 < end - BASE <= len(image) else len(image) & ~3
        found = sorted(a for a, b in function_ranges(struct.unpack_from("<%dI" % (end // 4), image), end)[2] if a < b)
        for _, name, _, start, pal, *_ in forms:  # up to the next unit; some lie inside this one
            stop = min([x[3] for x in l if x[3] > start and x[4]["text_start"] >= pal["text_end"]] + [BASE + end])
            s = [a - (start - BASE) for a in found if start - BASE <= a < stop - BASE]
            o = Obj(os.path.join(objects, "overlays", name + ".o"))
            if len(source_functions(o, len(s))) != len(s) or out.get(name, s) != s:
                bad.append("%s in %d: %s, the source has %d functions" % (name, cid - FIRST, s, len(source_functions(o, -1))))
            out[name] = s
    if bad:
        sys.exit("\n".join(bad))

    # the main program's functions in the files' data
    value = lambda path: {n: int(v, 16) for v, n in re.findall(r"\{ 0x\w+, 0x(\w+), \(void \*\)(\w+) \}", open(path).read())}
    here, there = value(relocs), value(own_relocs)
    known = {a: there[n] for n, a in here.items() if n in there}
    known.update(d.resident_at)
    for l in open(os.path.join(decomp, "config/units.txt")):
        w = l.split()
        if l[0] != "#" and len(w) > 2 and w[0] in d.release.units:
            start, size = d.release.units[w[0]]
            if size == int(w[2], 16) - int(w[1], 16) or size == d.unit_size(int(w[1], 16), int(w[2], 16)):
                for a, _ in data:
                    if int(w[1], 16) <= a < int(w[2], 16):
                        known.setdefault(a, start + a - int(w[1], 16))
    lost = [a for a, _ in data if a not in known]
    if lost:
        sys.exit("not known where the release has " + ", ".join("%x %s" % (a, d.functions.get(a)) for a in lost))
    pairs = {a: known[a] for a, _ in data}
    back = {b: a for a, b in pairs.items()}
    used = set()
    for cid, l in sorted(parts.items()):  # each file must point to the same functions as the PAL one
        one, two = (open(os.path.join(f, "%05d.bin" % (cid - FIRST)), "rb").read() for f in (files, own_files))
        pal_lo = min(l["text_start"] for _, _, _, _, l, *_ in d.pal[cid - FIRST])
        x = [w for w, in struct.iter_unpack("<I", one[:pal_lo - BASE]) if w in pairs]
        y = [back[w] for w, in struct.iter_unpack("<I", two[:min(x[3] for x in l) - BASE]) if w in back]
        if x != y:
            print("effect %d: %d pointers to functions, %d in the PAL file" % (cid - FIRST, len(y), len(x)), file=sys.stderr)
        used.update(y)
    print("# generated by tools/overlays.py release: what %s has in another form, and the main program's functions in its files' data (there=SCES_504.90)" % key)
    for name in sorted(out):
        print("unit", name, *out[name])
    refs = sorted((pairs[a], a) for a in used)
    for i in range(0, len(refs), 8):
        print("data", *("%x=%x" % a for a in refs[i:i + 8]))


def show_variants(argv):
    print(" ".join(n for n, _ in variants(argv)[1]))


def show_flags(argv):
    d, found = variants(argv)
    forms = {n.split("@")[1]: s for n, s in found}
    for form, src in sorted(forms.items()):
        print(form, *d.switches({"src": src}, form))


if __name__ == "__main__":
    {"link": link, "addresses": addresses, "release": release_addresses, "variants": show_variants, "flags": show_flags}[sys.argv[1]](sys.argv[2:])
