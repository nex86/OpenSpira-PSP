#!/usr/bin/env python3
"""Takes a frame dump of the port apart (logs/frame_DD-MM-HH-MM-SS.dump, src/ge_dump.c): what the GE got for one picture, and what it made of it.

usage: ge_dump.py <file.dump> [folder] [--no-ram]        without a folder: one with the file's name, next to it

  info.txt       program, place, settings, places of the pictures, memory, threads; what the GE had else than the port believed; faults that the dump itself found
  log.txt        the last lines of the program's log
  screen.png     what the display showed; scene.png: the same before the game's windows and the port's lines came over it (not in menus)
  pictures/      each of the GE's pictures and the depths before the picture, before each of its lists and after the last one: only those that changed. Depths: near is bright
  draws.txt      a line for each drawing: list, place in it, form, vertices, their box on the screen or in space, texture, blending, tests, target
  commands.txt   all commands with their names, and the GS registers that they were made from
  textures/      every texture that a drawing used, with its colors, and textures.txt
  frame.ppdmp    the same picture for PPSSPP: open it there like a game, then step through the drawings with its GE debugger
  raw/           the memories: vram_before, vram_after, gs_memory, ee_memory (begins at the PS2's 0x300000), scratchpad, vu1, the port's tables

The dump has parts of the game in it, and so has all of this: keep it to yourself."""
import os, re, struct, sys

import numpy as np
from PIL import Image

END = 0xFFFF
NAMES = {0x00: "NOP", 0x01: "VADDR", 0x02: "IADDR", 0x04: "PRIM", 0x05: "BEZIER", 0x06: "SPLINE", 0x07: "BBOX", 0x08: "JUMP", 0x09: "BJUMP", 0x0A: "CALL", 0x0B: "RET", 0x0C: "END",
         0x0E: "SIGNAL", 0x0F: "FINISH", 0x10: "BASE", 0x12: "VTYPE", 0x13: "OFFSET", 0x14: "ORIGIN", 0x15: "REGION1", 0x16: "REGION2", 0x17: "LIGHTING", 0x18: "LIGHT0", 0x19: "LIGHT1", 0x1A: "LIGHT2",
         0x1B: "LIGHT3", 0x1C: "DEPTHCLAMP", 0x1D: "CULL", 0x1E: "TEXTURE", 0x1F: "FOG", 0x20: "DITHER", 0x21: "BLEND", 0x22: "ALPHATEST", 0x23: "DEPTHTEST", 0x24: "STENCILTEST", 0x25: "ANTIALIAS",
         0x26: "PATCHCULL", 0x27: "COLORTEST", 0x28: "LOGICOP", 0x2A: "BONENUMBER", 0x2B: "BONEDATA", 0x36: "PATCHDIVISION", 0x37: "PATCHPRIM", 0x38: "PATCHFRONT", 0x3A: "WORLDNUMBER",
         0x3B: "WORLDDATA", 0x3C: "VIEWNUMBER", 0x3D: "VIEWDATA", 0x3E: "PROJNUMBER", 0x3F: "PROJDATA", 0x40: "TEXMTXNUMBER", 0x41: "TEXMTXDATA", 0x42: "VIEWPORT_XS", 0x43: "VIEWPORT_YS",
         0x44: "VIEWPORT_ZS", 0x45: "VIEWPORT_X", 0x46: "VIEWPORT_Y", 0x47: "VIEWPORT_Z", 0x48: "TEX_SU", 0x49: "TEX_SV", 0x4A: "TEX_OU", 0x4B: "TEX_OV", 0x4C: "OFFSETX", 0x4D: "OFFSETY",
         0x50: "SHADE", 0x51: "NORMALREVERSE", 0x53: "MATERIALUPDATE", 0x54: "EMISSIVE", 0x55: "AMBIENT", 0x56: "DIFFUSE", 0x57: "SPECULAR", 0x58: "MATERIALALPHA", 0x5B: "SHININESS",
         0x5C: "SCENEAMBIENT", 0x5D: "SCENEALPHA", 0x5E: "LIGHTMODE", 0x9B: "FRONTFACE", 0x9C: "FRAMEBUF", 0x9D: "FRAMEBUFWIDTH", 0x9E: "DEPTHBUF", 0x9F: "DEPTHBUFWIDTH", 0xB0: "CLUTADDR",
         0xB1: "CLUTADDRHIGH", 0xB2: "COPYSRC", 0xB3: "COPYSRCWIDTH", 0xB4: "COPYDST", 0xB5: "COPYDSTWIDTH", 0xC0: "TEXMAPMODE", 0xC1: "TEXSHADE", 0xC2: "TEXMODE", 0xC3: "TEXFORMAT",
         0xC4: "LOADCLUT", 0xC5: "CLUTFORMAT", 0xC6: "TEXFILTER", 0xC7: "TEXWRAP", 0xC8: "TEXLEVEL", 0xC9: "TEXFUNC", 0xCA: "TEXENVCOLOR", 0xCB: "TEXFLUSH", 0xCC: "TEXSYNC", 0xCD: "FOGEND",
         0xCE: "FOGSLOPE", 0xCF: "FOGCOLOR", 0xD0: "TEXLODSLOPE", 0xD2: "FRAMEFORMAT", 0xD3: "CLEARMODE", 0xD4: "SCISSOR1", 0xD5: "SCISSOR2", 0xD6: "MINZ", 0xD7: "MAXZ", 0xD8: "COLORTESTFUNC",
         0xD9: "COLORREF", 0xDA: "COLORTESTMASK", 0xDB: "ALPHAFUNC", 0xDC: "STENCILFUNC", 0xDD: "STENCILOP", 0xDE: "DEPTHFUNC", 0xDF: "BLENDFUNC", 0xE0: "BLENDFIXA", 0xE1: "BLENDFIXB",
         0xE2: "DITHER0", 0xE3: "DITHER1", 0xE4: "DITHER2", 0xE5: "DITHER3", 0xE6: "LOGICFUNC", 0xE7: "DEPTHMASK", 0xE8: "COLORMASK", 0xE9: "ALPHAMASK", 0xEA: "COPY", 0xEB: "COPYSRCPOS",
         0xEC: "COPYDSTPOS", 0xEE: "COPYSIZE", 0xF0: "COLORMATCH"}
for i in range(8):
    NAMES[0x2C + i] = "MORPH%d" % i
    NAMES[0xA0 + i] = "TEXADDR%d" % i
    NAMES[0xA8 + i] = "TEXWIDTH%d" % i
    NAMES[0xB8 + i] = "TEXSIZE%d" % i
for i in range(0x5F, 0x9B):
    NAMES[i] = "LIGHT_%02X" % i
FLOATS = set(range(0x42, 0x4C)) | {0x2B, 0x3B, 0x3D, 0x3F, 0x41, 0x5B, 0xCD, 0xCE, 0xD0} | set(range(0x2C, 0x34)) | set(range(0x63, 0x8F))
PRIMS = ["points", "lines", "line strip", "triangles", "strip", "fan", "sprites", "?"]
FORMATS = ["5650", "5551", "4444", "8888", "T4", "T8", "T16", "T32", "DXT1", "DXT3", "DXT5"] + ["?"] * 5
BITS = [16, 16, 16, 32, 4, 8, 16, 32, 4, 8, 8] + [16] * 5
TESTS = ["never", "always", "=", "!=", "<", "<=", ">", ">="]
FACTORS = ["color", "1-color", "src.a", "1-src.a", "dst.a", "1-dst.a", "2src.a", "1-2src.a", "2dst.a", "1-2dst.a", "fix"] + ["?"] * 5
OPS = ["add", "sub", "revsub", "min", "max", "abs", "?", "?"]
FUNCS = ["modulate", "decal", "blend", "replace", "add", "?", "?", "?"]
GS = {0x00: "PRIM", 0x01: "RGBAQ", 0x06: "TEX0_1", 0x07: "TEX0_2", 0x08: "CLAMP_1", 0x09: "CLAMP_2", 0x0A: "FOG", 0x14: "TEX1_1", 0x15: "TEX1_2", 0x16: "TEX2_1", 0x17: "TEX2_2", 0x18: "XYOFFSET_1",
      0x19: "XYOFFSET_2", 0x1A: "PRMODECONT", 0x1B: "PRMODE", 0x1C: "TEXCLUT", 0x34: "MIPTBP1_1", 0x35: "MIPTBP1_2", 0x3B: "TEXA", 0x3D: "FOGCOL", 0x40: "SCISSOR_1", 0x41: "SCISSOR_2",
      0x42: "ALPHA_1", 0x43: "ALPHA_2", 0x44: "DIMX", 0x45: "DTHE", 0x46: "COLCLAMP", 0x47: "TEST_1", 0x48: "TEST_2", 0x49: "PABE", 0x4A: "FBA_1", 0x4B: "FBA_2", 0x4C: "FRAME_1", 0x4D: "FRAME_2",
      0x4E: "ZBUF_1", 0x4F: "ZBUF_2"}
GSM = {0: "CT32", 1: "CT24", 2: "CT16", 0xA: "CT16S", 0x13: "T8", 0x14: "T4", 0x1B: "T8H", 0x24: "T4HL", 0x2C: "T4HH", 0x30: "Z32", 0x31: "Z24", 0x32: "Z16", 0x3A: "Z16S"}


def bits(v, at, n):
    return v >> at & (1 << n) - 1


def real(v):
    return struct.unpack("<f", struct.pack("<I", (v & 0xFFFFFF) << 8))[0]


class Memory:
    def __init__(self):
        self.pages = {}

    def put(self, at, data):
        self.pages[at] = data

    def get(self, at, size):
        out = bytearray()
        while size > 0:
            page, off = at & ~4095, at & 4095
            n = min(size, 4096 - off)
            data = self.pages.get(page)
            out += data[off:off + n] if data else bytes(n)
            at, size = at + n, size - n
        return bytes(out)


def read(path):
    data = open(path, "rb").read()
    if data[:16] != b"OPENSPIRA DUMP1\n":
        raise SystemExit("%s is not a frame dump" % path)
    parts, at = [], 16
    while at + 32 <= len(data):
        name, where, size, extra, number = struct.unpack_from("<16s4I", data, at)
        if at + 32 + size > len(data):
            break
        parts.append((name.rstrip(b"\0").decode("ascii", "replace"), where, extra, number, data[at + 32:at + 32 + size]))
        at += 32 + (size + 15 & ~15)
    return parts, bool(parts) and parts[-1][0] == "end"


# ---------------------------------------------------------------- the GE

class Layout:
    """of a vertex"""
    def __init__(self, t):
        unit = [0, 1, 2, 4]
        self.t, at, most = t, 0, 1
        self.weights = bits(t, 14, 3) + 1 if bits(t, 9, 2) else 0
        self.place = {}
        for what, u, n in (("w", unit[bits(t, 9, 2)], self.weights), ("uv", unit[t & 3], 2), ("color", [0, 0, 0, 0, 2, 2, 2, 4][bits(t, 2, 3)], 1), ("n", unit[bits(t, 5, 2)], 3), ("p", unit[bits(t, 7, 2)], 3)):
            if u:
                at = (at + u - 1 & -u)
                self.place[what] = (at, u)
                at += u * n
                most = max(most, u)
        self.one = at + most - 1 & -most
        self.size = self.one * (bits(t, 18, 3) + 1)
        self.wide = bits(t, 11, 2)

    def __str__(self):
        k = ["", "8", "16", "f"]
        t = self.t
        text = ["%s%s" % (n, k[v]) for n, v in (("uv", t & 3), ("n", bits(t, 5, 2)), ("p", bits(t, 7, 2))) if v]
        if bits(t, 2, 3):
            text.insert(1 if t & 3 else 0, "c" + ["", "", "", "", "565", "5551", "4444", "8888"][bits(t, 2, 3)])
        if self.weights:
            text.insert(0, "w%s*%d" % (k[bits(t, 9, 2)], self.weights))
        return "+".join(text) + (" 2D" if t >> 23 & 1 else "") + (" idx%d" % (8 * self.wide) if self.wide else "")

    def places(self, data, n):
        """x, y, z of the first n vertices"""
        at, u = self.place.get("p", (0, 0))
        if not u or n * self.size > len(data) or not n:
            return None
        raw = np.frombuffer(data, np.uint8, n * self.size).reshape(n, self.size)[:, at:at + 3 * u].copy()
        v = raw.view({1: np.int8, 2: np.int16, 4: np.float32}[u]).reshape(n, 3).astype(np.float64)
        return v if self.t >> 23 & 1 else v / {1: 128, 2: 32768, 4: 1}[u]


class Ge:
    """goes through the lists; what: draw(state, prim, count, first vertex's address, index's address, least, most), command(at, word, depth)"""
    def __init__(self, mem, start):
        self.mem, self.r = mem, list(start)
        self.vertex = self.index = 0
        self.clut, self.clut_at = b"", 0

    def list(self, at, words, sink, depth=0):
        r, i, mem = self.r, 0, self.mem
        while i < len(words):
            w = words[i]
            c, v = w >> 24, w & 0xFFFFFF
            here = at + i * 4
            i += 1
            sink.command(self, here, w, depth)
            r[c] = v
            high = (r[0x10] & 0x0F0000) << 8
            if c == 1:
                self.vertex = high | v
            elif c == 2:
                self.index = high | v
            elif c == 8:
                i = ((high | v) - at) // 4
                if i < 0:
                    return
            elif c == 0x0A:
                if depth < 3:
                    self.list(high | v, np.frombuffer(mem.get(high | v, self.length(high | v) * 4), "<u4").tolist(), sink, depth + 1)
            elif c == 0x0B:
                if depth:
                    return
            elif c == 0xC4:
                self.clut_at = r[0xB0] & 0xFFFFF0 | (r[0xB1] & 0x0F0000) << 8
                n = (v & 63) * 32
                self.clut = mem.get(self.clut_at, n)
                sink.clut(self, self.clut_at, self.clut)
            elif c == 0xEA:
                sink.copy(self, v)
            elif c == 4:
                n, layout = v & 0xFFFF, Layout(r[0x12])
                least, most, index = 0, n, self.index
                if layout.wide and n:
                    x = np.frombuffer(mem.get(index, n * layout.wide), "<u2" if layout.wide == 2 else np.uint8)
                    least, most = int(x.min()), int(x.max()) + 1
                    self.index += n * layout.wide
                sink.draw(self, here, v >> 16 & 7, n, layout, self.vertex, index, least, most)
                if not layout.wide:
                    self.vertex += n * layout.size

    def length(self, at):
        n = 0
        while n < 0x10000:
            w = struct.unpack("<I", self.mem.get(at + n * 4, 4))[0]
            if w >> 24 == 0x0B:
                return n + 1
            to = at & 0x0F000000 | w & 0xFFFFFF
            n = (to - at) // 4 if w >> 24 == 8 and to > at + n * 4 else n + 1
        return n

    def level(self, i):
        """address, pixels in a row, w, h, format, swizzled"""
        r = self.r
        return (r[0xA0 + i] & 0xFFFFF0 | (r[0xA8 + i] & 0x0F0000) << 8, r[0xA8 + i] & 0x7FF, 1 << (r[0xB8 + i] & 15), 1 << (r[0xB8 + i] >> 8 & 15), r[0xC3] & 15, r[0xC2] & 1)


def colors(data, form):
    """pixels of 16 or 32 bits -> RGBA"""
    if form == 3:
        return np.frombuffer(data[:len(data) & ~3], np.uint8).reshape(-1, 4)
    v = np.frombuffer(data[:len(data) & ~1], "<u2").astype(np.uint32)
    if form == 0:
        c = (v & 31, v >> 5 & 63, v >> 11, None)
        out = [c[0] * 255 // 31, c[1] * 255 // 63, c[2] * 255 // 31, np.full(len(v), 255)]
    elif form == 1:
        out = [(v & 31) * 255 // 31, (v >> 5 & 31) * 255 // 31, (v >> 10 & 31) * 255 // 31, (v >> 15) * 255]
    else:
        out = [(v >> s & 15) * 17 for s in (0, 4, 8, 12)]
    return np.stack(out, 1).astype(np.uint8)


def texture(ge, i=0):
    """a level as RGBA, only as many rows as its memory can have; 0 = not known"""
    at, stride, w, h, form, swizzled = ge.level(i)
    line = stride * BITS[form] // 8
    if form > 7 or not line or w > 512 or h > 512:
        return None
    data = ge.mem.get(at, line * h)
    if swizzled and line >= 16 and h >= 8:
        data = np.frombuffer(data, np.uint8).reshape(h // 8, line // 16, 8, 16).transpose(0, 2, 1, 3).tobytes()
    if form < 4:
        out = colors(data, form)
    else:
        v = np.frombuffer(data, {4: np.uint8, 5: np.uint8, 6: "<u2", 7: "<u4"}[form])
        if form == 4:
            v = np.stack([v & 15, v >> 4], 1).reshape(-1)
        c = ge.r[0xC5]
        table = colors(ge.clut, c & 3)
        if not len(table):
            return None
        v = (v.astype(np.uint32) >> (c >> 2 & 31) & (c >> 8 & 255) | (c >> 16 & 31) << 4) % 512
        out = table[np.minimum(v, len(table) - 1)]
    out = out.reshape(h, stride, 4)
    return out[:, :w] if w <= stride else out


# ---------------------------------------------------------------- what is written

class Text:
    """commands.txt, draws.txt and the textures"""
    def __init__(self, folder, states):
        self.folder, self.states, self.n, self.number = folder, states, 0, 0
        self.commands, self.draws, self.textures = [], [], {}
        self.last_gs = None
        os.makedirs(os.path.join(folder, "textures"), exist_ok=True)

    def begin(self, number, at, size):
        self.number = number
        self.commands.append("\n==== list %d at %08x, %d commands\n" % (number, at, size))
        self.draws.append("---- list %d\n" % number)

    def command(self, ge, at, w, depth):
        state = self.states.get((self.number, at)) if not depth else None
        if state:
            self.gs(*state)
        c, v = w >> 24, w & 0xFFFFFF
        text = "%g" % real(v) if c in FLOATS else ""
        if c in (1, 2, 8, 0x0A):
            text = "%08x" % ((ge.r[0x10] & 0x0F0000) << 8 | v)
        self.commands.append("%08x %s%06x  %s%-14s %s\n" % (at, "%02x " % c, v, "  " * depth, NAMES.get(c, "%02X" % c), text))

    def gs(self, extra, data):
        reg, ctx, prim, kind = struct.unpack("<80Q", data), extra >> 12 & 1, extra & 0xFFF, extra >> 16
        t = reg[6 + ctx]
        self.commands.append("%s; GS%s: context %d, PRIM %03x, TEX0 %04x/%d %s %dx%d colors %04x %s csa %d func %d, FRAME %04x %s mask %08x, ZBUF %s\n" % (
            " " * 17, ["", " (known state)", " (map)"][kind], ctx + 1, prim, bits(t, 0, 14), bits(t, 14, 6), GSM.get(bits(t, 20, 6), "?"), 1 << bits(t, 26, 4), 1 << bits(t, 30, 4), bits(t, 37, 14),
            GSM.get(bits(t, 51, 4), "?"), bits(t, 56, 5), bits(t, 35, 2), bits(reg[0x4C + ctx], 0, 9) * 32, GSM.get(bits(reg[0x4C + ctx], 24, 6), "?"), reg[0x4C + ctx] >> 32,
            "not written" if reg[0x4E + ctx] >> 32 & 1 else "written"))
        before = self.last_gs or (None,) * 80
        new = ["%s %x" % (GS[i], reg[i]) for i in GS if reg[i] != before[i]]
        if new:
            self.commands.append("%s;     changed: %s\n" % (" " * 17, ", ".join(new)))
        self.last_gs = reg

    def clut(self, ge, at, data):
        pass

    def copy(self, ge, v):
        r = ge.r
        self.draws.append("        copy %06x -> %06x, %d x %d\n" % (r[0xB2] | (r[0xB3] & 0x0F0000) << 8, r[0xB4] | (r[0xB5] & 0x0F0000) << 8, (r[0xEE] & 1023) + 1, (r[0xEE] >> 10 & 1023) + 1))

    def texture(self, ge):
        at, stride, w, h, form, swizzled = ge.level(0)
        r = ge.r
        if 0x04000000 <= at < 0x04200000:
            return "VRAM %06x %dx%d/%d %s" % (at & 0x1FFFFF, w, h, stride, FORMATS[form])
        key = (self.number, at, stride, w, h, form, swizzled, r[0xC5] if form >= 4 else 0, ge.clut if form >= 4 else b"")
        if key not in self.textures:
            name = "t%04d_%08x_%dx%d_%s.png" % (len(self.textures), at, w, h, FORMATS[form])
            image = texture(ge)
            if image is not None:
                Image.fromarray(image, "RGBA").save(os.path.join(self.folder, "textures", name), compress_level=1)
            self.textures[key] = (name, "%s  row %d, %s, %d levels, colors at %08x, format %06x, first used by drawing %d\n" % (
                name if image is not None else name + " (not made)", stride, "swizzled" if swizzled else "in rows", (r[0xC2] >> 16 & 7) + 1, ge.clut_at if form >= 4 else 0, r[0xC5], self.n))
        return self.textures[key][0][:-4]

    def draw(self, ge, at, prim, n, layout, vertex, index, least, most):
        r, text = ge.r, []
        p = layout.places(ge.mem.get(vertex + least * layout.size, (most - least) * layout.size), most - least) if n else None
        if p is not None:
            text.append("box %g,%g,%g..%g,%g,%g" % (*[round(float(x), 2) for x in p.min(0)], *[round(float(x), 2) for x in p.max(0)]))
            if not np.isfinite(p).all():
                text.append("!! NOT A NUMBER")
        if r[0xD3] & 1:
            text.append("CLEAR" + "".join(t for t, b in ((" color", 0x100), (" stencil", 0x200), (" depth", 0x400)) if r[0xD3] & b))
        elif r[0x1E] & 1:
            text.append("%s %s%s filter %x wrap %x scale %g,%g off %g,%g" % (self.texture(ge), FUNCS[r[0xC9] & 7], "+a" if r[0xC9] & 0x100 else "", r[0xC6], r[0xC7], real(r[0x48]), real(r[0x49]), real(r[0x4A]), real(r[0x4B])))
        else:
            text.append("no texture")
        if not r[0xD3] & 1:
            if r[0x21] & 1:
                f = r[0xDF]
                text.append("blend %s(%s, %s)" % (OPS[f >> 8 & 7], *[("%06x" % r[0xE0 + k] if (f >> 4 * k & 15) == 10 else FACTORS[f >> 4 * k & 15]) for k in (0, 1)]))
            if r[0x22] & 1:
                text.append("alpha %s %02x&%02x" % (TESTS[r[0xDB] & 7], r[0xDB] >> 8 & 255, r[0xDB] >> 16))
            if r[0x23] & 1:
                text.append("depth %s%s" % (TESTS[r[0xDE] & 7], "" if r[0xE7] & 1 else " write"))
            if r[0x24] & 1:
                text.append("stencil %06x op %06x" % (r[0xDC], r[0xDD]))
            text += [t for t, on in (("fog %06x end %g slope %g" % (r[0xCF], real(r[0xCD]), real(r[0xCE])), r[0x1F]), ("light", r[0x17]), ("cull %d" % r[0x9B], r[0x1D])) if on & 1 and not (t[0] != "c" and layout.t >> 23)]
        if r[0xE8] | r[0xE9]:
            text.append("mask %02x%06x" % (r[0xE9] & 255, r[0xE8]))
        text.append("-> %06x %s, scissor %d,%d..%d,%d" % (r[0x9C], FORMATS[r[0xD2] & 3], r[0xD4] & 1023, r[0xD4] >> 10, r[0xD5] & 1023, r[0xD5] >> 10))
        line = "%5d %08x %-9s %5d  %s | %s\n" % (self.n, at, PRIMS[prim], n, layout, " | ".join(text))
        self.draws.append(line)
        self.commands.append("%s; ---- drawing %s" % (" " * 17, line.lstrip()))
        self.n += 1

    def write(self):
        for name, lines in (("commands.txt", self.commands), ("draws.txt", self.draws), ("textures/textures.txt", [t[1] for t in self.textures.values()])):
            open(os.path.join(self.folder, name), "w", encoding="utf-8", newline="\n").writelines(lines)


class Ppsspp:
    """frame.ppdmp, see GPU/Debugger/Record.cpp and Playback.cpp of PPSSPP"""
    INIT, REGISTERS, VERTICES, INDICES, CLUT, SOURCE, DEST, DATA, DISPLAY, TEXTURE, PICTURE = 0, 1, 2, 3, 4, 5, 7, 8, 9, 0x10, 0x18
    LEAVE = {1, 2, 8, 0x0A, 0x0B, 0x0C, 0x0E, 0x0F, 0x10, 0x13, 0x14}

    def __init__(self, context, vram):
        self.commands, self.data, self.known, self.words, self.textures = [], bytearray(), {}, [], None
        self.add(self.INIT, context[:2048].ljust(2048, b"\0"))
        self.add(self.DEST, struct.pack("<I", 0x04000000))
        self.add(self.DATA, vram[:0x200000])

    def add(self, kind, data, known=True):
        at = self.known.get(data) if known else None
        if at is None:
            self.data += bytes(-len(self.data) & 15)
            at = len(self.data)
            self.data += data
            self.known[data] = at
        self.commands.append((kind, len(data), at))

    def flush(self):
        if self.words:
            self.add(self.REGISTERS, struct.pack("<%dI" % len(self.words), *self.words))
            self.words = []

    def command(self, ge, at, w, depth):
        if w >> 24 not in self.LEAVE and w >> 24 not in (4, 0xC4, 0xEA):
            self.words.append(w)

    def clut(self, ge, at, data):
        self.flush()
        self.add(self.CLUT, data)
        self.words.append(0xC4000000 | ge.r[0xC4])

    def copy(self, ge, v):
        r = ge.r
        at = r[0xB2] & 0xFFFFF0 | (r[0xB3] & 0x0F0000) << 8
        self.flush()
        if at >= 0x08000000:
            self.add(self.SOURCE, ge.mem.get(at, (r[0xB3] & 0x7FF) * (4 if v & 1 else 2) * ((r[0xEB] >> 10 & 1023) + (r[0xEE] >> 10 & 1023) + 1)))
        self.words.append(0xEA000000 | v)

    def draw(self, ge, at, prim, n, layout, vertex, index, least, most):
        self.flush()
        if ge.r[0x1E] & 1 and not ge.r[0xD3] & 1:
            now = [ge.level(i) for i in range((ge.r[0xC2] >> 16 & 7) + 1)]
            for i, (a, stride, w, h, form, swizzled) in enumerate(now):
                if 0x04000000 <= a < 0x04200000:
                    self.add(self.PICTURE + i, struct.pack("<4I", a, stride, 3, 0))
                else:
                    self.add(self.TEXTURE + i, ge.mem.get(a, stride * BITS[form] // 8 * min(h, 512)))
        if n:
            self.add(self.VERTICES, ge.mem.get(vertex, most * layout.size))
            if layout.wide:
                self.add(self.INDICES, ge.mem.get(index, n * layout.wide))
        self.words.append(0x04000000 | prim << 16 | n)

    def write(self, path, shown):
        self.flush()
        self.add(self.DISPLAY, struct.pack("<3I", shown, 512, 3))
        try:
            from compression import zstd
        except ImportError:
            return "frame.ppdmp needs Python 3.14 (its module compression.zstd)"
        table = b"".join(struct.pack("<BII", *c) for c in self.commands)
        with open(path, "wb") as f:
            f.write(struct.pack("<8sI9s3xII", b"PPSSPPGE", 6, b"OPSP00001", len(self.commands), len(self.data)))
            for d in (table, bytes(self.data)):
                d = zstd.compress(d)
                f.write(struct.pack("<I", len(d)) + d)
        return None


def lines_of_depth(vram, mirror):
    """The GE keeps the depths in another order: address bits from 5 on rotate when the picture has 32 bits, and some are turned over (measured by PPSSPP's makers on a
    PSP, GPU/Common/DepthSwizzle.h). Which form it is depends on the picture and on a setting: line by line is the one with the fewest edges."""
    at = np.arange(0x110000, 0x110000 + 512 * 272 * 2, 32)
    data = np.frombuffer(vram, "<u2").reshape(-1, 16)
    ways = [np.frombuffer(mirror, "<u2").reshape(272, 512)] if mirror else []
    for turn in (0x400, 0x800, 0x200, 0x1000):
        for wide in (True, False):
            n = turn.bit_length() - 1 - 5 if wide else 0
            field = ((1 << n) - 1) << 5
            f = at & field
            place = (at & ~field | (f << 1 | f >> n - 1) & field if n > 1 else at) ^ (turn << 3 | 0x40)
            ways.append(data[place // 32].reshape(272, 512))
    edges = lambda d: sum(int((np.abs(np.diff(d[:, :480].astype(int), axis=k)) > 64).sum()) for k in (0, 1))
    return min(ways, key=edges).tobytes()


class Pictures:
    PLACES = (("a_000000", 0, 3), ("b_088000", 0x88000, 3), ("effects_154000", 0x154000, 1), ("kept_198000", 0x198000, 0), ("third_1dc000", 0x1DC000, 3))

    def __init__(self, folder, third):
        self.folder, self.last = os.path.join(folder, "pictures"), {}
        self.places = [p for p in self.PLACES if third or p[1] != 0x1DC000]
        os.makedirs(self.folder, exist_ok=True)

    def one(self, vram, at, form):
        line = 512 * (4 if form == 3 else 2)
        return colors(vram[at:at + line * 272], form).reshape(272, 512, 4)[:, :, :3]

    def write(self, when, vram, depth):
        for name, at, form in self.places:
            data = vram[at:at + 512 * 272 * (4 if form == 3 else 2)]
            if self.last.get(name) != data:
                self.last[name] = data
                Image.fromarray(np.ascontiguousarray(self.one(vram, at, form)), "RGB").save(os.path.join(self.folder, "%s_%s.png" % (when, name)))
        if depth and self.last.get("depth") != depth:
            self.last["depth"] = depth
            d = np.frombuffer(depth, "<u2").reshape(272, 512)
            Image.fromarray((np.log2(d.astype(np.float32) + 1) * 15.9).astype(np.uint8), "L").save(os.path.join(self.folder, "%s_depth.png" % when))
            Image.fromarray(d.astype(np.uint16)).save(os.path.join(self.folder, "%s_depth_16bit.png" % when))


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    if not args:
        raise SystemExit(__doc__)
    path = args[0]
    folder = args[1] if len(args) > 1 else os.path.splitext(path)[0]
    parts, whole = read(path)
    os.makedirs(os.path.join(folder, "raw"), exist_ok=True)
    one = {(p[0], p[3]): p for p in parts}
    info = ["".join(p[4].decode("latin-1") for p in parts if p[0] == "text")]
    if not whole:
        info.append("\n!! The file is not complete: the last parts are missing.\n")
    shown = 0x04000000
    third = "third 000000" not in info[0]
    for line in info[0].splitlines():
        if line.startswith("shown: "):
            shown = int(line.split()[1].rstrip(","), 16)

    def words(name, number):
        p = one.get((name, number))
        return np.frombuffer(p[4], "<u4").tolist() if p else [0] * 256

    for number, when in ((0, "before the picture"), (END, "after it")):
        now, have = words("ge_now", number), words("ge_cmd", number)
        skip = {0x00, 0x01, 0x02, 0x04, 0x08, 0x0A, 0x0B, 0x0C, 0x0E, 0x0F, 0x10, 0x3A, 0x3B, 0x3C, 0x3D, 0x3E, 0x3F, 0x40, 0x41, 0x2A, 0x2B, 0xC4, 0xCB, 0xCC, 0xEA}
        wrong = ["  %-14s the port believes %06x, the GE has %06x\n" % (NAMES[i], now[i], have[i]) for i in NAMES if i not in skip and now[i] != 0xFFFFFFFF and now[i] & 0xFFFFFF != have[i]]
        info.append("\nThe GE's registers %s: %s\n%s" % (when, "as the port believes" if not wrong else "%d are not as the port believes" % len(wrong), "".join(wrong)))

    mem, states = Memory(), {(p[3], p[1]): (p[2], p[4]) for p in parts if p[0] == "state"}
    by_list = {}
    for p in parts:
        if p[0] == "mem":
            by_list.setdefault(p[3], []).append(p)
    for p in by_list.get(0, []):
        mem.put(p[1], p[4])
    more = any(p[1] >= 0x04200000 for p in by_list.get(0, []) if p[1] < 0x08000000)
    vram = lambda: mem.get(0x04000000, 0x400000 if more else 0x200000)
    depth = lambda number: lines_of_depth(vram(), one[("depth", number)][4] if ("depth", number) in one else None)
    raw = lambda name, data: open(os.path.join(folder, "raw", name), "wb").write(data)
    pictures = Pictures(folder, third)
    before = vram()
    raw("vram_before.bin", before)
    pictures.write("00_before", before, depth(0))
    text = Text(folder, states)
    start = words("ge_cmd", 0)
    context = one.get(("ge_context", 0))
    ppsspp = Ppsspp(context[4] if context else b"", before)
    ge = [Ge(mem, start), Ge(mem, start)]
    lists = [p for p in parts if p[0] == "list"]
    scene = max([p[2] for p in parts if p[0] == "scene"] or [0])
    for p in lists:
        for m in by_list.get(p[3], []):
            mem.put(m[1], m[4])
        if p[3] > 1:
            pictures.write("%02d_before_list_%d" % (p[3] - 1, p[3]), vram(), depth(p[3]))
        if p[3] == scene:
            Image.fromarray(np.ascontiguousarray(pictures.one(vram(), (shown & 0x3FFFFF), 3)[:, :480]), "RGB").save(os.path.join(folder, "scene.png"))
        commands = np.frombuffer(p[4], "<u4").tolist()
        text.begin(p[3], p[1], len(commands))
        ge[0].list(p[1], commands, text)
        ge[1].list(p[1], commands, ppsspp)
    text.write()
    note = ppsspp.write(os.path.join(folder, "frame.ppdmp"), shown)
    for m in by_list.get(END, []):
        mem.put(m[1], m[4])
    after = vram()
    raw("vram_after.bin", after)
    pictures.write("%02d_after" % (len(lists) + 1), after, depth(END))
    Image.fromarray(np.ascontiguousarray(pictures.one(after, shown & 0x3FFFFF, 3)[:, :480]), "RGB").save(os.path.join(folder, "screen.png"))
    for line in info[0].splitlines():
        if line.startswith("game: ") and "--no-ram" not in sys.argv:
            at, lo, gap, top, high, heap, heap_end = (int(x.strip(","), 16) for x in re.search(
                r"ee_mem (\w+) = PS2 (\w+) to (\w+) and (\w+) to (\w+), heap (\w+) to (\w+)", line).groups())
            ee = bytearray(high - 0x300000)  # as the PS2 has it
            ee[:gap - 0x300000] = mem.get(at + 0x300000 - lo, gap - 0x300000)
            ee[0xA00000 - 0x300000:0xA00000 - 0x300000 + heap_end - heap] = mem.get(heap, heap_end - heap)
            ee[top - 0x300000:] = mem.get(at + gap - lo, high - top)
            raw("ee_memory.bin", bytes(ee))
    tables = {"gs_memory", "gs_number", "gs_page", "gs_in", "textures", "palettes", "palette_key", "palette_used", "vu1", "scratchpad", "gs", "ge_context", "ge_matrices"}
    for p in parts:
        if p[0] == "gs_thin":  # a PSP-1000's form, see block_mem() in src/gfx_mem.c: 312 pages with the highest byte of each word, then the whole ones
            places = next(np.frombuffer(q[4], "<i2") for q in parts if q[0] == "gs_whole" and q[3] == p[3])
            data, pages = np.frombuffer(p[4], np.uint8), np.zeros((512, 8192), np.uint8)
            thin = [i for i in range(512) if i < 0xD0 or 0x108 <= i < 0x170]
            pages[thin, 3::4] = data[:len(thin) * 2048].reshape(-1, 2048)
            lent = b"".join(q[4] for q in parts if q[0] == "gs_lent" and q[3] == p[3])  # the first of those, with the swap file
            full = np.concatenate([np.frombuffer(lent, np.uint8), data[len(thin) * 2048:]]).reshape(-1, 8192)
            pages[[i for i in range(512) if i not in thin]] = full[:512 - len(thin)]
            for k, i in enumerate(places):
                if i >= 0:
                    pages[i] = full[512 - len(thin) + k]
            raw("gs_memory" + ("_before" if p[3] == 0 else "") + ".bin", pages.tobytes())
        if p[0] in tables:
            raw(p[0] + ("_before" if p[3] == 0 else "") + ".bin", p[4])
    open(os.path.join(folder, "log.txt"), "wb").write(b"".join(p[4] for p in parts if p[0] == "log"))
    if note:
        info.append("\n%s\n" % note)
    open(os.path.join(folder, "info.txt"), "w", encoding="utf-8", newline="\n").write("".join(info))
    print("%s: %d lists, %d drawings, %d textures%s" % (folder, len(lists), text.n, len(text.textures), "" if whole else ", NOT COMPLETE"))


if __name__ == "__main__":
    main()
