#!/usr/bin/env python3
"""Puts the parts of the program that are in memory only while they are used (src/parts.h) behind the battle effects' code.
usage: parts.py <OpenSpira.elf> <overlays.bin> <part.elf>...     the parts are linked with tools/parts.ld and -q against the program, in the order of parts.h
The file's end (Tail in src/parts.c): for each part its place, bytes of code, bytes of relocations, bytes of memory; the two link addresses, the time of the
program's link, "PARTS 1". A relocation: place | type << 24 | (1 = an address in the program, 0 = in the part) << 28; behind one for %hi the whole address."""
import struct, sys

R32, R26, RHI, RLO, NONE = 2, 4, 5, 6, 0
KIND = {R32: 0, R26: 1, RHI: 2, RLO: 3}
LINK, TAIL, MAGIC = 0x0C000000, 40, b"PARTS 1\0"


class Elf:
    def __init__(s, path):
        s.path, s.d = path, open(path, "rb").read()
        at, (size, n, names) = struct.unpack_from("<I", s.d, 32)[0], struct.unpack_from("<3H", s.d, 46)
        s.sections = [struct.unpack_from("<10I", s.d, at + i * size) for i in range(n)]
        s.name = [s.text(s.sections[names][4] + h[0]) for h in s.sections]
        h = next(h for h in s.sections if h[1] == 2)
        s.symbols = [struct.unpack_from("<IIIBBH", s.d, h[4] + i) for i in range(0, h[5], 16)]
        s.strings = s.sections[h[6]][4]

    def text(s, p):
        return s.d[p:s.d.index(b"\0", p)].decode()

    def symbol(s, name):
        return next(x[1] for x in s.symbols if x[5] and s.text(s.strings + x[0]) == name)

    def bytes_at(s, address, n):
        h = next(h for h in s.sections if h[1] == 1 and h[2] & 2 and h[3] <= address < h[3] + h[5])
        return s.d[h[4] + address - h[3]:][:n]


def part(e):
    code = next(h for h, n in zip(e.sections, e.name) if n == ".text")
    bss = next((h for h, n in zip(e.sections, e.name) if n == ".bss"), None)
    extra = [n for h, n in zip(e.sections, e.name) if h[2] & 2 and h[5] and n not in (".text", ".bss")]
    if code[3] != LINK or extra:
        sys.exit("%s: not laid out as in parts.ld: %s" % (e.path, extra))
    image, out = e.d[code[4]:code[4] + code[5]], []
    word = lambda a: struct.unpack_from("<I", image, a)[0]
    low = lambda a: (word(a) & 0xFFFF ^ 0x8000) - 0x8000
    if any(w & 0xFC000000 == 0xD4000000 for w in struct.unpack("<%dI" % (len(image) // 4), image[:len(image) & ~3])):
        sys.exit("%s: lvl.q or lvr.q, which src/ulv.c does not reach there" % e.path)
    for h in e.sections:
        if h[1] != 9 or e.sections[h[7]] != code:
            continue
        rel = [struct.unpack_from("<II", e.d, h[4] + i) for i in range(0, h[5], 8)]
        for i, (at, info) in enumerate(rel):
            sym, t, at = info >> 8, info & 255, at - LINK
            if t == NONE:
                continue
            if t not in KIND:
                sys.exit("%s: relocation %d at %x" % (e.path, t, at))
            place = e.symbols[sym][5]
            main = place == 0xFFF1  # --just-symbols: the program's are absolute
            if not main and not 0 < place < 0xFF00:
                sys.exit("%s: a symbol in section %x" % (e.path, place))
            out.append(at | KIND[t] << 24 | main << 28)
            if t == RHI:
                lo = next(a for a, x in rel[i:] if x == sym << 8 | RLO) - LINK
                out.append((word(at) << 16) + low(lo) & 0xFFFFFFFF)
    return image, struct.pack("<%dI" % len(out), *out), (bss[3] + bss[5] if bss else LINK + code[5]) - LINK


main, path = Elf(sys.argv[1]), sys.argv[2]
d = open(path, "rb").read()
n = len(sys.argv) - 3
if d[-8:] == MAGIC:  # those of the build before
    d = d[:struct.unpack_from("<I", d, len(d) - TAIL - n * 16)[0]]
d += bytes(-len(d) % 16)
heads = b""
for p in sys.argv[3:]:
    image, relocs, memory = part(Elf(p))
    heads += struct.pack("<4I", len(d), len(image), len(relocs), memory)
    print("part %s: %d bytes in memory" % (p.split("/")[-1], memory))
    d += image + relocs
built = main.bytes_at(main.symbol("build_time"), 24).split(b"\0")[0]
open(path, "wb").write(d + heads + struct.pack("<2I24s8s", LINK, main.symbol("overlay_build"), built, MAGIC))
