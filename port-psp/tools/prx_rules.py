#!/usr/bin/env python3
"""Holds a module to the rules of the PSP's own loader (firmware 6.61, facts from uofw's loadcore), which the emulator does not check: a module
that breaks one ends with error 80020148 or 80020001 on a PSP. Also moves the place in the file that .bss names, see below.
usage: prx_rules.py <module after psp-prxgen>"""
import struct, sys

LIMIT = 0x02000000  # no section and no segment may reach 32 MB, counted from the start of the file
path = sys.argv[1]
d = bytearray(open(path, "rb").read())


def wrong(text):
    sys.exit("%s: the PSP would not load this: %s" % (path, text))


kind, machine, _, _, phoff, shoff, _, _, phsize, phnum, shsize, shnum, names = struct.unpack_from("<HHIIIIIHHHHHH", d, 16)
if d[:6] != b"\x7fELF\x01\x01" or kind != 0xFFA0 or machine != 8 or not phnum or not shnum or names >= shnum:
    wrong("no PRX")
segments = [struct.unpack_from("<8I", d, phoff + i * phsize) for i in range(phnum)]
load = [s for s in segments if s[0] == 1]
if not 0 < len(load) < 4 or segments[0][0] != 1:
    wrong("%d segments" % len(load))
for _, offset, vaddr, paddr, filesz, memsz, _, align in load:
    if offset + filesz > min(LIMIT, len(d)) or filesz > memsz:
        wrong("a segment of %d bytes" % filesz)
if load[0][2] == load[0][3]:
    wrong("no module information")

# .bss has no bytes in the file, but the loader adds its size to the place that it names all the same. The PS2's memory makes it 31 MB:
# behind the 3 MB of the program that is too much, at 0 it is not.
moved = 0
for i in range(shnum):
    p = shoff + i * shsize
    name, what, flags, _, offset, size = struct.unpack_from("<6I", d, p)
    if what == 8 and offset + size >= LIMIT:
        struct.pack_into("<I", d, p + 16, 0)
        moved, offset = 1, 0
    if offset + size >= LIMIT:
        wrong("section %d has %d bytes, %d too many" % (i, size, offset + size - LIMIT + 1))
    if what == 0x700000A0:
        for at in range(offset, offset + size, 8):
            place, info = struct.unpack_from("<II", d, at)
            base, target = info >> 8 & 255, info >> 16 & 255
            if info & 255 not in (0, 1, 2, 4, 5, 6) or base >= len(load) or target >= len(load) or place >= load[base][4]:
                wrong("relocation %08X at %08X" % (info, place))
if moved:
    open(path, "wb").write(d)
most = max((offset + size for what, offset, size in ((s[1], 0 if s[1] == 8 and s[4] + s[5] >= LIMIT else s[4], s[5]) for s in (struct.unpack_from("<6I", d, shoff + i * shsize) for i in range(shnum))) if what), default=0)
print("%s: %d KB left to the size that the PSP's loader takes" % (path.replace("\\", "/").split("/")[-1], (LIMIT - most) >> 10))
