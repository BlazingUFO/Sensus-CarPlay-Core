#!/usr/bin/env python3
"""Build AAProdigy.

  python build.py package    build/pkg: the app folder as it sits on the unit
  python build.py car <XX>   the same, then build/car: a VBF for a USB stick. XX = version letters,
                             higher than those of any VBF installed with the car's own update before (Homebrew ignores them)

Needs Python 3.9 or later and `pip install ziglang`."""
import glob
import os
import shutil
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "ihu"))
import manifest  # noqa: E402
import toolchain  # noqa: E402

SDK, OUT, SRC, CORE, BR = (os.path.join(HERE, *p) for p in (("ihu", "openihu"), ("build",), ("src",), ("core",), ("third_party", "bearssl")))
CONF = manifest.read_conf(os.path.join(HERE, "app.conf"))
# BearSSL without anything of the operating system: the random numbers come from src/session.c, and there is no clock
BR_FLAGS = "-w -DBR_USE_WIN32_RAND=0 -DBR_USE_WIN32_TIME=0 -DBR_USE_UNIX_TIME=0 -DBR_USE_URANDOM=0 -DBR_USE_GETENTROPY=0 -DBR_LE_UNALIGNED=0 -DBR_BE_UNALIGNED=0".split()


def compile_all(jobs):
    """[(command, source, object, theirs)]: several at a time, if older than any source"""
    own = [f for d in ("src", "ihu", "core") for f in glob.glob(os.path.join(HERE, d, "**", "*.*"), recursive=True) if f.endswith((".h", ".py", ".spec", ".imports"))]
    build = max(os.path.getmtime(f) for f in glob.glob(os.path.join(HERE, "ihu", "*.py")) + [__file__])
    newest = max(max(map(os.path.getmtime, own)), build, os.path.getmtime(os.path.join(HERE, "app.conf")))
    todo = [j for j in jobs if not os.path.isfile(j[2]) or os.path.getmtime(j[2]) < max(build if j[3] else newest, os.path.getmtime(j[1]))]
    print("compiling %d of %d files" % (len(todo), len(jobs)))

    def one(j):
        r = subprocess.run(j[0] + ["-c", "-o", j[2], j[1]], capture_output=True, text=True)
        return r.returncode, os.path.basename(j[1]) + "\n" + r.stderr.strip() if r.stderr.strip() else ""
    with ThreadPoolExecutor(min(8, os.cpu_count() or 4)) as pool:
        results = list(pool.map(one, todo))
    for code, text in results:
        if text: print(text)
    if any(code for code, _ in results): sys.exit("FAILED")


def program():
    out = os.path.join(OUT, "ihu")
    for d in ("br", "h264"): os.makedirs(os.path.join(out, d), exist_ok=True)
    tc = toolchain.Ihu(SDK, out)
    tc.imports("coredll", [os.path.join(SDK, "spec", "coredll.spec"), os.path.join(HERE, "ihu", "coredll_auto.spec")])
    tc.cxx_imports("qt", os.path.join(SRC, "qt.imports"))
    tc.cflags.append("-ffile-prefix-map=%s=." % HERE)      # no path of this PC in the program
    inc = ["-I", os.path.join(HERE, "ihu", "libc"), "-I", CORE, "-I", os.path.join(BR, "inc")]
    tc.cflags.append("-Wframe-larger-than=3900")           # see touch_stack in src/session.c: such functions run on threads that have touched their stack
    names = ['-DAPP_VERSION="%s"' % CONF["VersionName"]]
    obj = lambda f, *d: os.path.join(out, *d, os.path.splitext(os.path.basename(f))[0] + ".o")
    jobs = [(tc.cc + tc.cflags + BR_FLAGS + inc + ["-I", os.path.join(BR, "src")], f, obj(f, "br"), True) for f in sorted(glob.glob(os.path.join(BR, "src", "**", "*.c"), recursive=True))]
    jobs += [(tc.cc + tc.cflags + ["-w"] + inc, f, obj(f, "h264"), True) for f in sorted(glob.glob(os.path.join(HERE, "third_party", "h264bsd", "src", "*.c")))]
    jobs += [(tc.cc + tc.cflags + inc + ["-Wall", "-Wextra"], f, obj(f), False) for f in sorted(glob.glob(os.path.join(CORE, "*.c")))]
    jobs += [(tc.cc + tc.cflags + inc + names + ["-Wall", "-Wextra"], f, obj(f), False) for f in sorted(glob.glob(os.path.join(SRC, "*.c")))]
    jobs += [(tc.cxx + tc.cflags + tc.cxxflags + inc + names + ["-Wall"], f, obj(f), False) for f in sorted(glob.glob(os.path.join(SRC, "*.cpp")))]
    compile_all(jobs)
    return tc.link(CONF["ViewProcess"], [j[2] for j in jobs], ["coredll", "qt"])


def package():
    exe = program()
    pkg = os.path.join(OUT, "pkg")
    shutil.rmtree(pkg, ignore_errors=True)
    shutil.copytree(os.path.join(HERE, "qml"), os.path.join(pkg, "qml"))
    for f in glob.glob(os.path.join(HERE, "assets", "*.png")) + [exe, os.path.join(HERE, "LICENSE"), os.path.join(HERE, "THIRD-PARTY.md")]:
        shutil.copy(f, pkg)
    for f in ("default-cert.pem", "default-key.pem"):    # the built-in head unit identity (aasdk's public pair), so the app works with nothing from the user
        shutil.copy(os.path.join(HERE, "assets", f), pkg)
    manifest.write_manifest(CONF, os.path.join(pkg, "ManifestFile.ini"))
    print("package folder %s (%d kB)" % (pkg, sum(os.path.getsize(os.path.join(r, f)) for r, _, fs in os.walk(pkg) for f in fs) // 1024))
    return pkg


def car(letters):
    pkg, out = package(), os.path.join(OUT, "car")
    lzss = os.path.join(OUT, "lzss.exe" if os.name == "nt" else "lzss")
    subprocess.check_call(toolchain.zig("cc") + ["-O2", "-w", "-o", lzss, os.path.join(HERE, "tools", "lzss.c")])
    shutil.rmtree(out, ignore_errors=True)
    subprocess.check_call([sys.executable, os.path.join(HERE, "tools", "deploy-vbf.py"), "pack", pkg, out, "--lzss", lzss,
                           "--sw-version", letters, "--app-version", CONF["VersionName"]])


if __name__ == "__main__":
    a = sys.argv[1:]
    if a == ["package"]: package()
    elif len(a) == 2 and a[0] == "car": car(a[1])
    else: sys.exit(__doc__)
