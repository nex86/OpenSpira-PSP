#!/usr/bin/env python3
"""Stops the build when a system library's functions do not lie together in the program (libraries linked in the wrong order): the system
would connect them with functions of other libraries. usage: check_imports.py <elf after psp-fixup-imports>"""
import struct, sys

d = open(sys.argv[1], "rb").read()
at, (size, count, names) = struct.unpack_from("<I", d, 32)[0], struct.unpack_from("<3H", d, 46)
sections = [struct.unpack_from("<10I", d, at + i * size) for i in range(count)]


def text(p):
    return d[p:d.index(b"\0", p)].decode()


def offset(address):
    return next(s[4] + address - s[3] for s in sections if s[1] == 1 and s[2] & 2 and s[3] <= address < s[3] + s[5])


by_name = {text(sections[names][4] + s[0]): s for s in sections}
table, functions = by_name[".lib.stub"], by_name[".sceStub.text"]
used = []
for p in range(table[4], table[4] + table[5], 20):
    name, _, _, _, _, n, _, stubs = struct.unpack_from("<IHHBBHII", d, p)
    used.append((stubs, stubs + n * 8, text(offset(name))))
used.sort()
end, last = functions[3], ""
for a, b, name in used + [(functions[3] + functions[5], 0, "")]:
    if a != end:
        sys.exit("imports: the functions of %s are not in one piece, check the order of the libraries in the makefile" % last)
    end, last = b, name
