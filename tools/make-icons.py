#!/usr/bin/env python3
"""Draws the app's icon in all its sizes from tools/icon.png, and with the folder of openauto-prodigy the signs in qml/icons/ and assets/turn*.png
from its Material Symbols font (which is too large to put on the unit).  python tools/make-icons.py [folder of openauto-prodigy]. Needs pillow."""
import math
import os
import sys
from PIL import Image, ImageDraw, ImageFont, ImageOps
HERE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SIZES = {"app_pane": (84, 56), "icon": (84, 56), "mini": (80, 54), "tile_icon": (176, 120)}      # canvas, drawing: 68 %, as Homebrew's
INK, ON = (227, 227, 227), (234, 232, 255)                                                      # of the signs on the pages, and of those in a coloured field
SIGNS = ["straight:eb95", "left:eba6", "right:ebab", "slight-left:eba4", "slight-right:eb9a", "sharp-left:eba7", "sharp-right:ebaa", "u-left:eba1", "u-right:eba2",
         "fork-left:eba0", "fork-right:ebac", "merge:eb98", "round-left:eb99", "round-right:eba3", "ferry:e532", "there:f06e"]      # the order of aa_sign, from 1
PLAIN = ["home:e88a", "android:e859", "settings:e8b8", "log:ef42", "previous:e045", "play:e037", "pause:e034", "next:e044", "full:e5d0"]


def fit(pic, canvas, size):
    """the picture without its empty edges, its longer side `size`, in the middle: the unit scales the whole canvas"""
    pic = pic.crop(pic.getchannel("A").getbbox())
    k = size / max(pic.size)
    pic = pic.resize((round(pic.width * k), round(pic.height * k)), Image.LANCZOS)
    im = Image.new("RGBA", (canvas, canvas), (0, 0, 0, 0))
    im.alpha_composite(pic, ((canvas - pic.width) // 2, (canvas - pic.height) // 2))
    return im


def app_icon():
    pic = Image.open(os.path.join(HERE, "tools", "icon.png")).convert("RGBA")
    for name, (canvas, size) in SIZES.items():
        fit(pic, canvas, size).save(os.path.join(HERE, "assets", name + ".png"))
    fit(pic, *SIZES["tile_icon"]).save(os.path.join(HERE, "qml", "icons", "app.png"))      # for the strip above the small view


def main(prodigy):
    font = ImageFont.truetype(os.path.join(prodigy, "resources", "fonts", "MaterialSymbolsOutlined.ttf"), 384)
    font.set_variation_by_axes([1, 0, 48, 500])
    out = os.path.join(HERE, "qml", "icons")
    os.makedirs(out, exist_ok=True)

    big = {}

    def sign(code, colour, size, name):
        mask = Image.new("L", (384, 384), 0)
        ImageDraw.Draw(mask).text((192, 384), chr(int(code, 16)), 255, font, "ms")
        im = Image.new("RGBA", (384, 384), colour + (0,))
        im.putalpha(mask)
        big[name] = im
        im.resize((size, size), Image.LANCZOS).save(os.path.join(out, name + ".png"))
    for i, s in enumerate(SIGNS): sign(s.split(":")[1], ON, 96, "sign%d" % (i + 1))
    for name, m in (("sign6", False), ("sign7", True)):      # the font's sharp turns look like a change of lanes: a corner with its arrow pointing back
        mask = Image.new("L", (384, 384), 0)
        d = ImageDraw.Draw(mask)
        d.line([(252, 336), (252, 92), (120, 224)], 255, 32, "curve")
        d.line([(104, 128), (104, 240), (216, 240)], 255, 32, "miter")
        d.rectangle([88, 224, 119, 255], 255)
        im = Image.new("RGBA", (384, 384), ON + (0,))
        im.putalpha(ImageOps.mirror(mask) if m else mask)
        big[name] = im
        im.resize((96, 96), Image.LANCZOS).save(os.path.join(out, name + ".png"))
    for i in range(len(SIGNS)):                              # for the driver display, in the place of a cover: a full square, as nothing says how it treats what is transparent
        im = Image.new("RGB", (200, 200), (80, 80, 248))
        pic = big["sign%d" % (i + 1)].resize((150, 150), Image.LANCZOS)
        im.paste(pic, (25, 25), pic)
        im.save(os.path.join(HERE, "assets", "turn%d.png" % (i + 1)), optimize=True)
    for s in PLAIN:
        name, code = s.split(":")
        if name != "android": sign(code, INK, 56, name)
        else: sign(code, ON, 96, name + "-on")


def roundabouts():
    """signs 13 and 14, the way out not known: the ring alone, and 17 to 32, out after 45, 90 ... 360 degrees, eight counter-clockwise and eight clockwise: the
    ring thin, and thick on it the way that is driven, in from below. No font has them."""
    def arrow(d, tip, way, size):
        dx, dy = math.cos(way), math.sin(way)
        d.polygon([(tip[0] + dx * size * .62, tip[1] + dy * size * .62)] + [(tip[0] - dx * size * .5 + s * dy * size * .8, tip[1] - dy * size * .5 - s * dx * size * .8) for s in (1, -1)], 255)

    def sign(turn):                                          # counter-clockwise, 768 points; turn: degrees, 0: not known
        at, r, w = (384, 384), 136, 66
        m = Image.new("L", (768, 768), 0)
        d = ImageDraw.Draw(m)
        on = lambda deg, far: (at[0] + far * math.sin(math.radians(deg)), at[1] + far * math.cos(math.radians(deg)))      # deg from below, to the right
        d.ellipse([at[0] - r - 20, at[1] - r - 20, at[0] + r + 20, at[1] + r + 20], 110)
        d.ellipse([at[0] - r + 20, at[1] - r + 20, at[0] + r - 20, at[1] + r - 20], 0)
        aside = 72 if turn == 360 else 0                     # back again: the way in and the way out beside each other
        first, last = (32, 328) if turn == 360 else (0, turn or 360)
        ways = [on(first + (last - first) * i / 90, r) for i in range(91)]
        low = (at[0] + aside, 684)
        line = [low] + ([(low[0], ways[0][1])] if aside else []) + ways
        if turn and not aside: line.append(on(turn, 205))
        if aside: line += [(at[0] - aside, ways[-1][1]), (at[0] - aside, 610)]
        d.line(line, 255, w, "curve")
        for x, y in [line[0]] + ways: d.ellipse([x - w / 2, y - w / 2, x + w / 2, y + w / 2], 255)
        if aside: arrow(d, (at[0] - aside, 640), math.pi / 2, 100)
        elif turn: arrow(d, on(turn, 228), math.pi / 2 - math.radians(turn), 122)
        return m.crop((60, 78, 708, 726))
    out = {14: sign(0), 13: ImageOps.mirror(sign(0))}
    for i in range(8): out[17 + i] = sign(45 * (i + 1)); out[25 + i] = ImageOps.mirror(out[17 + i])
    for i, m in out.items():
        big = Image.new("RGBA", m.size, ON + (0,))
        big.putalpha(m)
        big.resize((96, 96), Image.LANCZOS).save(os.path.join(HERE, "qml", "icons", "sign%d.png" % i), optimize=True)
        im = Image.new("RGB", (200, 200), (80, 80, 248))
        pic = big.resize((170, 170), Image.LANCZOS)
        im.paste(pic, (15, 15), pic)
        im.save(os.path.join(HERE, "assets", "turn%d.png" % i), optimize=True)


app_icon()
if len(sys.argv) > 1: main(sys.argv[1])
roundabouts()
