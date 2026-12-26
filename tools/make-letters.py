#!/usr/bin/env python3
"""Writes src/letters.h: the letters and the turn signs for the line on the driver display (src/strip.c), as shades of 0 to 15, two to a
byte. The unit's own fonts are out of reach there.  python tools/make-letters.py <Roboto-Medium.ttf>. Needs pillow."""
import os
import sys
from PIL import Image, ImageDraw, ImageFont
HERE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SIGN = 60
LINES = [("small", 25, 32, 24, list(range(0x20, 0x7F)) + list(range(0xA0, 0x180)) + [0x2013, 0x2019, 0x2026]),      # name, size, height, where the letters stand
         ("large", 36, 40, 32, list(range(0x20, 0x7F)) + [0x2026])]


def shades(im):
    v = [(p + 8) // 17 for p in im.tobytes()]
    if len(v) % 2: v.append(0)
    return [v[i] | v[i + 1] << 4 for i in range(0, len(v), 2)]


def main(path):
    signs = []
    for i in range(1, 17):
        signs += shades(Image.open(os.path.join(HERE, "qml", "icons", "sign%d.png" % i)).convert("RGBA").getchannel("A").resize((SIGN, SIGN), Image.LANCZOS))
    with open(os.path.join(HERE, "src", "letters.h"), "w", newline="\n") as f:
        def write(name, d):
            f.write("static const unsigned char %s[%d] = {\n" % (name, len(d)))
            for i in range(0, len(d), 64): f.write("".join("%d," % b for b in d[i:i + 64]) + "\n")
            f.write("};\n")
        f.write("/* letters.h - made by tools/make-letters.py from Roboto Medium and Material Symbols, both of Google, Apache 2.0 */\n")
        f.write("typedef struct { unsigned short code, step; unsigned at; } letter;\nenum { SIGN_SIDE = %d };\n" % SIGN)
        write("sign_shade", signs)
        for name, size, high, base, codes in LINES:
            font = ImageFont.truetype(path, size)
            data, table = [], []
            for c in codes:
                w = max(1, round(font.getlength(chr(c)))) + 2    # a point on each side for what sticks out
                im = Image.new("L", (w, high), 0)
                ImageDraw.Draw(im).text((1, base), chr(c), 255, font, "ls")
                table.append((c, w - 2, len(data)))
                data += shades(im)
            f.write("enum { %s_H = %d, %s_N = %d };\nstatic const letter %s[%s_N] = {\n" % (name.upper(), high, name.upper(), len(table), name, name.upper()))
            for i in range(0, len(table), 8): f.write("  " + " ".join("{ %d, %d, %d }," % t for t in table[i:i + 8]) + "\n")
            f.write("};\n")
            write(name + "_shade", data)
            print(name, len(table), "letters,", len(data), "bytes")


main(sys.argv[1])
