#!/usr/bin/env python3
"""CarPlay Full - builds the car app. From Lysview.

  python build.py                    build/pkg: the app folder as it sits on the unit
  python build.py usb <XX> [part]    the same, then build/usb: the VBF for a USB stick. XX: two capital letters, higher than
                                     any that were installed before. part: the 8-digit part number it rides on

Needs `pip install ziglang pillow`."""
import glob
import os
import re
import shutil
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "ihu"))
import manifest  # noqa: E402
import toolchain  # noqa: E402

SDK = os.path.join(HERE, "ihu", "openihu")
OUT = os.path.join(HERE, "build")
PKG = os.path.join(OUT, "pkg")
CONF = manifest.read_conf(os.path.join(HERE, "app.conf"))


def compile_all(cc, flags, sources, objdir):
    """compiles all of them, several at a time; returns the objects"""
    def one(src):
        obj = os.path.join(objdir, os.path.splitext(os.path.basename(src))[0] + ".o")
        r = subprocess.run(cc + flags + ["-c", "-o", obj, src], capture_output=True, text=True)
        return obj, r.returncode, r.stderr.strip()
    with ThreadPoolExecutor(os.cpu_count() or 4) as pool:
        done = list(pool.map(one, sources))
    for _, _, said in done:
        if said: print(said)
    if any(bad for _, bad, _ in done):
        sys.exit("FAILED")
    return [obj for obj, _, _ in done]


def program():
    tc = toolchain.Ihu(SDK, OUT)
    view, objdir = os.path.join(HERE, "view"), os.path.join(OUT, "view")
    tc.imports("coredll", [os.path.join(SDK, "spec", "coredll.spec"), os.path.join(view, "coredll_more.spec")])
    flags = tc.cflags + ["-Wall", "-Wextra", "-Wframe-larger-than=3900", "-I" + os.path.join(HERE, "ihu", "libc"), "-ffile-prefix-map=%s=." % HERE, '-DAPP_VERSION="%s"' % CONF["VersionName"]]
    tc.cxx_imports("qt", os.path.join(view, "qt.imports"))
    shutil.rmtree(objdir, ignore_errors=True)
    os.makedirs(objdir)
    c = compile_all(tc.cc, flags, sorted(glob.glob(view + "/*.c")), objdir)
    cxx = compile_all(tc.cxx, flags + tc.cxxflags, sorted(glob.glob(view + "/*.cpp")), objdir)
    return tc.link(CONF["ViewProcess"], c + cxx, ["coredll", "qt"])


def phone():
    """the iPhone on the page, 64 x 64, drawn eight times as large"""
    k = 8
    pic = Image.new("RGBA", (64 * k, 64 * k))
    d = ImageDraw.Draw(pic)
    for x0, y0, x1, y1, r, c in ((17, 5, 47, 59, 7, "#ffffff"), (21, 12, 43, 48, 2, (0, 0, 0, 0)), (29.5, 51, 34.5, 56, 2.5, (0, 0, 0, 0))):
        d.rounded_rectangle([x0 * k, y0 * k, x1 * k, y1 * k], r * k, fill=c)
    return pic.resize((64, 64), Image.LANCZOS)


def enlarge():
    """the sign on the button for full view: arrows into two corners"""
    k = 8
    pic = Image.new("RGBA", (64 * k, 64 * k))
    d = ImageDraw.Draw(pic)
    for turn in (lambda v: v * k, lambda v: (64 - v) * k):
        d.polygon([(turn(x), turn(y)) for x, y in ((56, 8), (32, 8), (56, 32))], fill="#ffffff")
        d.line([(turn(x), turn(y)) for x, y in ((48, 16), (35, 29))], fill="#ffffff", width=7 * k)
    return pic.resize((64, 64), Image.LANCZOS)


def icon(side, share):
    """the app: an upright screen, filled to its corners. share: how much of the canvas it takes"""
    k, n = 8, 128
    pic = Image.new("RGBA", (n * k, n * k))
    d = ImageDraw.Draw(pic)
    big = lambda *p: [(x * k, y * k) for x, y in p]
    d.rounded_rectangle([0, 0, n * k - 1, n * k - 1], 30 * k, fill="#6a58ea")
    d.rounded_rectangle([34 * k, 18 * k, 94 * k, 110 * k], 10 * k, fill="#ffffff")
    for mx, my in ((0, 0), (1, 0), (0, 1), (1, 1)):                                  # an arrow into each corner
        at = lambda x, y: (128 - x if mx else x, 128 - y if my else y)
        d.polygon(big(at(42, 26), at(60, 26), at(42, 44)), fill="#6a58ea")
        d.line(big(at(48, 32), at(58, 50)), fill="#6a58ea", width=6 * k)
    inner = round(side * share)
    canvas = Image.new("RGBA", (side, side))
    canvas.paste(pic.resize((inner, inner), Image.LANCZOS), ((side - inner) // 2,) * 2)
    return canvas


def package():
    exe = program()
    shutil.rmtree(PKG, ignore_errors=True)
    shutil.copytree(os.path.join(HERE, "qml"), os.path.join(PKG, "qml"))
    for name, side, share in (("app_pane", 84, 0.68), ("icon", 84, 0.68), ("mini", 80, 0.8), ("tile_icon", 176, 0.8)):
        icon(side, share).save(os.path.join(PKG, name + ".png"))
    phone().save(os.path.join(PKG, "qml", "phone.png"))
    enlarge().save(os.path.join(PKG, "qml", "enlarge.png"))
    shutil.copy(exe, PKG)
    os.makedirs(os.path.join(PKG, "licenses"))
    shutil.copy(os.path.join(HERE, "LICENSE"), os.path.join(PKG, "licenses", "GPL-2.0.txt"))
    shutil.copy(os.path.join(HERE, "ihu", "openihu", "LICENSE"), os.path.join(PKG, "licenses", "openihu.txt"))
    shutil.copy(os.path.join(HERE, "NOTICE.txt"), os.path.join(PKG, "licenses"))
    manifest.write_manifest(CONF, os.path.join(PKG, "ManifestFile.ini"))
    print("package folder %s (%d kB)" % (PKG, sum(os.path.getsize(f) for f in glob.glob(PKG + "/**/*.*", recursive=True)) // 1024))


def usb(letters, part=()):
    """build/usb: the one file for a USB stick, with the app and its icons"""
    out = os.path.join(OUT, "usb")
    shutil.rmtree(out, ignore_errors=True)
    subprocess.check_call([sys.executable, os.path.join(HERE, "ihu", "vbf.py"), "pack", PKG, out, "--sw-version", letters, "--app-version", CONF["VersionName"], *(["--part", *part] if part else [])])


if __name__ == "__main__":
    if sys.argv[1:] and not re.fullmatch(r"usb [A-Z]{2}( \d{8})?", " ".join(sys.argv[1:])):
        sys.exit(__doc__)
    package()
    if sys.argv[1:]: usb(sys.argv[2], sys.argv[3:])
