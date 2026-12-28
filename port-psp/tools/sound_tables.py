#!/usr/bin/env python3
"""Writes the lookup tables of the sound driver (iopsound/driver.c) as a C header.  usage: sound_tables.py <file.h>

Nothing in here comes from a disc: these tables have formulas. Their values are the same bytes as in IOPSOUND.IRX of the game's discs; the check sums make sure of it on
every computer. What has no formula, the random numbers and the reverb's modes, comes from the player's disc (iopsound/irx.h)."""
import math, struct, sys, zlib


def pan(p):
    """The left speaker's volume, of 256, for a sound at p; the right one's is pan(255 - p). 64 = left, 128 = middle, 191 = right"""
    if p < 64:
        return (64 * 64 - (64 - p) ** 2) // 16
    if p < 128:
        return (256 * 64 - (p - 64) * 75) // 64
    return 182 if p == 128 else max(191 - p, 0) * 182 // 64


def scale(at):
    """Semitones to add to a note. The driver looks up 12 of these from SCALE_OFF[key] on: the first two octaves lower E, A and B of C major (it becomes C minor), the
    other two raise C, F and G of A minor (it becomes A major)"""
    return -(at % 12 in (3, 8, 10)) if at < 24 else int(at % 12 in (1, 6, 8))


def scale_off(key):
    """key: its sharps, 0 to 7, or flats, 15 to 9, and 16 more for a minor key; each sharp is a fifth. 8 does not exist"""
    sharps = (key + 8) % 16 - 8
    if sharps == -8:
        return 11 if key < 16 else 34
    return (11 + 5 * sharps) % 12 if key < 16 else 23 + (2 + 5 * sharps) % 12


TABLES = (  # name, type, its letter for struct, values, CRC-32 of the module's table
    ("T_SINE", "int32_t", "i", [round(65536 * math.sin(math.pi * i / 512)) for i in range(512)], 0x8F3616E0),
    ("T_SEMI", "uint32_t", "I", [int(131072 * 2 ** (i / 12)) for i in range(12)], 0xB2BA37C5),
    ("T_FINE", "uint32_t", "I", [int(65536 * 2 ** (i / 3072)) for i in range(256)], 0xAE46F3CD),
    ("T_SCALE_OFF", "int32_t", "i", [scale_off(i) for i in range(32)], 0xD37A1424),
    ("T_SCALE_DATA", "int8_t", "b", [scale(i) for i in range(48)], 0xE02B08AE),
    ("T_PAN", "int16_t", "h", [pan(i) for i in range(256)], 0xC44D72C8),
)
text = "/* Made by tools/sound_tables.py */\n#pragma once\n#include <stdint.h>\n"
for name, kind, letter, values, check in TABLES:
    crc = zlib.crc32(struct.pack("<%d%s" % (len(values), letter), *values))
    if crc != check:
        sys.exit("sound_tables.py: %s has other values than on the disc: %08x" % (name, crc))
    text += "\nstatic const %s %s[%d] = {\n" % (kind, name, len(values))
    text += "".join("  %s,\n" % ", ".join(map(str, values[i:i + 16])) for i in range(0, len(values), 16)) + "};\n"
with open(sys.argv[1], "w", newline="\n") as f:
    f.write(text)
