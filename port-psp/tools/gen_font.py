#!/usr/bin/env python3
"""Draws the launcher's font: src/launcher_font.h, the characters ' ' to '~' of DejaVu Sans as a 4-bit texture for the GE.

usage: gen_font.py <DejaVuSans.ttf> <pixels> > src/launcher_font.h        (needs Pillow; only for another font or size)
       gen_font.py <DejaVuSansMono.ttf> debug > game/include/port_letters.h        the letters of the game's debugging texts, in place of the original's
The font may be used and changed freely, its terms are in assets/FONT_LICENSE.txt."""
import sys
from PIL import Image, ImageDraw, ImageFont

if sys.argv[2] == "debug":
    print("/* made by tools/gen_font.py from DejaVu Sans Mono (terms: assets/FONT_LICENSE.txt): a bit for each point, for the game's debugging texts.\n"
          " * The original's letters are the disc's and are not in the port. */")
    for h, size, base, last, rows in (16, 13, 12, 0x7E, 0x66), (8, 8, 7, 0x5F, 0x40):
        font = ImageFont.truetype(sys.argv[1], size)
        print("#if PORT_LETTERS == %d" % h)
        print("const unsigned char g_YiAsciiFont8x%d[0x%x] __attribute__((aligned(8))) = {" % (h, rows * h))
        for c in map(chr, range(32, last + 1)):
            image = Image.new("1", (8, h))
            ImageDraw.Draw(image).text(((8 - round(font.getlength(c))) // 2, base), c, 1, font, anchor="ls")
            print("    " + " ".join("0x%02X," % b for b in image.tobytes()))
        print("};\n#endif")
    sys.exit()

WIDTH, CELL = 256, 16  # texture width; height of a row

font = ImageFont.truetype(sys.argv[1], int(sys.argv[2]))
top = font.getmetrics()[0] - 13  # the base line in a row's 14th line
glyphs, x, row = [], 0, 0
image = Image.new("L", (WIDTH, 8 * CELL))
draw = ImageDraw.Draw(image)
for c in map(chr, range(32, 127)):
    advance = round(font.getlength(c))
    left, _, right, _ = font.getbbox(c)
    if x + max(right, advance) + 1 > WIDTH:
        x, row = 0, row + 1
    draw.text((x - min(left, 0), row * CELL - top), c, 255, font)
    glyphs.append((x, row, max(right, advance), advance))
    x += max(right, advance) + 1
height = 1
while height < (row + 1) * CELL:
    height *= 2
pixels = [(p * 15 + 127) // 255 for p in image.crop((0, 0, WIDTH, height)).getdata()]
data = [pixels[i] | pixels[i + 1] << 4 for i in range(0, len(pixels), 2)]
data = data[:(row + 1) * CELL * WIDTH // 2]  # the texture's unused rest is not read
print("/* made by tools/gen_font.py from DejaVu Sans, %s pixels (terms: assets/FONT_LICENSE.txt) */" % sys.argv[2])
print("enum { FONT_WIDTH = %d, FONT_HEIGHT = %d, FONT_CELL = %d };" % (WIDTH, height, CELL))
print("static const struct { uint8_t x, row, width, advance; } s_glyph[] = { /* ' ' .. '~' */")
for i in range(0, len(glyphs), 10):
    print("    " + " ".join("{ %d, %d, %d, %d }," % g for g in glyphs[i:i + 10]))
print("};\nstatic const uint8_t s_font[] __attribute__((aligned(64))) = {")
for i in range(0, len(data), 48):
    print("    " + ",".join("%d" % d for d in data[i:i + 48]) + ",")
print("};")
