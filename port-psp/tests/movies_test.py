#!/usr/bin/env python3
"""Decodes every picture of the disc's 52 movies with src/movie_ipu.c as it is, on this computer (make test-movies ISO=...). It fails if a movie or a part
of one is not there, or if the codes of a picture are not those of an IPU stream.

usage: movies_test.py <src/movie_ipu.c as a library> <disc.iso, or its parts in their order>"""
import ctypes, os, struct, sys

SECTOR = 2048
library = ctypes.CDLL(os.path.abspath(sys.argv[1]))
parts = [(open(p, "rb"), os.path.getsize(p)) for p in sys.argv[2:]]


def read(at, n):
    out = b""
    for f, size in parts:
        if n and at < size:
            f.seek(at)
            out += f.read(min(n, size - at))
            n -= min(n, size - at)
            at = size
        at -= size
    return out


ident = struct.unpack("<8I", read(279 * SECTOR, 32))  # the places and sizes of the game's tables: files, groups
table = struct.unpack("<%dI" % (ident[5] // 4), read(ident[4] * SECTOR, ident[5]))
groups = struct.unpack("<%dh" % (ident[7] // 2), read(ident[6] * SECTOR, ident[7]))
# the group and the number of each movie's first file, the matrices and the sizes of its pictures (g_MovieIdCdTable); the pictures are the next file
FIRST = [(21, 2 * i) for i in range(5)] + [(49, n) for n in (73, 75, 77)] + [(21, 16), (49, 79)] + [(21, n) for n in range(20, 38, 2)] \
    + [(49, 87), (49, 83)] + [(21, n) for n in range(42, 50, 2)] + [(49, n) for n in range(0, 28, 2)] + [(49, 89)] \
    + [(49, n) for n in range(30, 38, 2)] + [(49, 85), (49, 40), (49, 81)] + [(49, n) for n in range(44, 54, 2)]


def file(group, number):
    a, b = table[groups[group] + number:][:2]
    return read((a & 0x3FFFFF) * SECTOR, ((b & 0x3FFFFF) - (a & 0x3FFFFF)) * SECTOR - (a >> 24) * 8)


memory = [ctypes.create_string_buffer(640 * 512 * 3 // 2 + 64) for _ in range(3)]
planes = [(ctypes.addressof(m) + 63) & ~63 for m in memory]
library.ipu_init()
pictures = wrong = 0
for i, (group, number) in enumerate(FIRST):
    sizes, data = file(group, number), file(group, number + 1)
    stream = ctypes.create_string_buffer(data, len(data) + 16)
    library.ipu_matrices(sizes[:64], sizes[64:128])
    at, count, bad, intra, lengths = 0, 0, [], 0, struct.unpack("<%dI" % (len(sizes) // 4 - 32), sizes[128:len(sizes) & -4])
    for n in lengths[:(lengths + (0,)).index(0)]:
        first = at + 16 <= len(data) and data[at + 8] == 0  # the ones between two intra pictures are made of the last intra picture
        intra ^= first
        if at + n > len(data) or library.ipu_picture(ctypes.c_void_p(ctypes.addressof(stream) + at), ctypes.c_void_p(planes[intra]),
                                                     ctypes.c_void_p(planes[intra if first else 2])):
            bad.append(count)
        count += 1
        at += n
        if at > len(data):
            break
    if not count or at != len(data):
        bad.append("%d of %d bytes" % (at, len(data)))
    pictures += count
    wrong += len(bad)
    if bad:
        print("movie %d: %d pictures, wrong: %s" % (2 * i, count, ", ".join(map(str, bad[:20]))))
print("%d movies, %d pictures, %d wrong" % (len(FIRST), pictures, wrong))
sys.exit(bool(wrong))
