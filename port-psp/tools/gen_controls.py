"""assets/controls.png for ffxprep: the drawing of the PSP and the signs of its keys, in the size in which the help's pages show them.
gen_controls.py <drawing of a PSP> <DejaVuSans-Bold.ttf> <controls.png>   (needs Pillow)"""
import sys
from PIL import Image, ImageDraw, ImageFont

drawing, font, to = sys.argv[1:]
im = Image.open(drawing).convert("RGBA")
im = im.crop(im.getchannel("A").point(lambda a: 255 if a > 40 else 0).getbbox())
W, H = 244, round(244 * im.height / im.width)
out = Image.new("RGBA", (W, 128))
out.paste(im.convert("RGBa").resize((W, H), Image.LANCZOS).convert("RGBA"), (0, 0))


def sign(text, x, w):  # a key, 11 high
    big = Image.new("RGBA", (w * 8, 88))
    d = ImageDraw.Draw(big)
    d.rounded_rectangle((0, 0, w * 8 - 1, 87), 36, (12, 12, 12, 255))
    d.rounded_rectangle((8, 8, w * 8 - 9, 79), 28, (104, 104, 104, 255))
    d.text((w * 4, 45), text, (238, 238, 238, 255), ImageFont.truetype(font, 60), "mm")
    out.paste(big.convert("RGBa").resize((w, 11), Image.LANCZOS).convert("RGBA"), (x, 112))


sign("SELECT", 0, 33)
sign("L", 36, 13)
sign("R", 52, 13)
out.save(to, optimize=True)
print(out.size, H)
