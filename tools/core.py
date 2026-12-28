#!/usr/bin/env python3
"""Everything CI does with this repository, and you can do here. What there is to build and to test is in components.toml.

  python tools/core.py check [--base REF]       the rules of this repository; with REF, also what changed since it
  python tools/core.py build <app>              dist/<app>: its zip for Homebrew and its VBFs for a USB stick
  python tools/core.py conflicts                do the apps in dist get in each other's way on a unit?
  python tools/core.py suites                   the names of the tests
  python tools/core.py test <suite> [--shard 1/8] [--only ITEM]
  python tools/core.py bump <app> <version>     a new version: raises the numbers and takes the next version letters

For the workflows:
  python tools/core.py plan [--base REF] [--force app,app]       what to build and test, for GitHub
  python tools/core.py due                      the apps whose version is not released yet
  python tools/core.py release <folder> --run N   the files of the releases, from dist and from the releases before

Needs Python 3.11 or later; build and test need `pip install -r requirements.txt` as well."""
import argparse
import hashlib
import json
import os
import re
import shlex
import shutil
import subprocess
import sys
import time
import tomllib
from concurrent.futures import ThreadPoolExecutor

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
LETTERS = "letters.txt"
TESTING = "testing"                                          # the channel of unfinished versions: 1.2.0-testing
ALL = ("components.toml", "requirements.txt", "tools/", ".github/")      # a change here can change everything


def config():
    with open(os.path.join(ROOT, "components.toml"), "rb") as f: return tomllib.load(f)


def git(*a):
    return subprocess.run(["git", "-C", ROOT, *a], check=True, stdout=subprocess.PIPE, text=True, encoding="utf-8").stdout


def conf_of(text):
    """the settings of an app.conf, as ihu/manifest.py reads them"""
    pairs = (ln.split(";", 1)[0].split("=", 1) for ln in text.splitlines())
    return {p[0].strip(): p[1].strip() for p in pairs if len(p) == 2}


def app_conf(app):
    with open(os.path.join(ROOT, app["path"], "app.conf"), encoding="utf-8") as f: return conf_of(f.read())


def is_testing(version): return "-" in version


def number(letters): return (ord(letters[0]) - 65) * 26 + ord(letters[1]) - 65


def read_letters():
    """[(letters, app, version)]"""
    out = []
    with open(os.path.join(ROOT, LETTERS), encoding="utf-8") as f:
        for n, ln in enumerate(f, 1):
            if not ln.strip() or ln.startswith("#"): continue
            m = re.fullmatch(r"([A-Z]{2}) ([a-z0-9-]+) (\S+)", ln.strip())
            if not m: sys.exit("%s line %d is not `XX app version`" % (LETTERS, n))
            out.append(m.groups())
    return out


def letters_of(name, version):
    for x, app, v in read_letters():
        if (app, v) == (name, version): return x
    sys.exit("%s %s has no version letters in %s: use `python tools/core.py bump`" % (name, version, LETTERS))


# ---- the rules ----

def changed(base):
    """the files that this change touches, or None: not known, so everything counts as changed"""
    if not base or not base.strip("0"): return None
    try:
        return [f for f in git("diff", "--name-only", "--no-renames", "-z", base, "HEAD").split("\0") if f]
    except subprocess.CalledProcessError:
        return None


def before(base, path):
    try:
        return git("show", "%s:%s" % (base, path))
    except subprocess.CalledProcessError:
        return None


def version_errors(name, new, old):
    """old, new: app.conf before and now"""
    out = []
    if old["PackageID"].lower() != new["PackageID"].lower():
        out.append("%s: its PackageID changed. It is the app's identity: cars that have the app would get a second one" % name)
    if int(new["Version"]) < int(old["Version"]):
        out.append("%s: Version went down from %s to %s. Cars would never be offered it" % (name, old["Version"], new["Version"]))
    if (new["Version"] == old["Version"]) != (new["VersionName"] == old["VersionName"]):
        out.append("%s: Version and VersionName have to change together. Use `python tools/core.py bump %s <version>`" % (name, name))
    return out


def letters_errors(entries, apps):
    """entries: letters.txt; apps: {name: version}"""
    out, last = [], None
    for x, name, version in entries:
        if last and number(x) <= number(last): out.append("%s: %s comes after %s, and has to be higher" % (LETTERS, x, last))
        last = x
    for pair in {(n, v) for _, n, v in entries if [(a, b) for _, a, b in entries].count((n, v)) > 1}:
        out.append("%s: %s %s is there twice" % ((LETTERS,) + pair))
    for name, version in apps.items():
        mine = [v for _, n, v in entries if n == name]
        if not mine or mine[-1] != version: out.append("%s: the last line of %s is not for its version %s. Use `python tools/core.py bump`" % (LETTERS, name, version))
    return out


def workflow_errors(path, text):
    out = []
    for m in re.finditer(r"uses:\s*([^\s#]+)", text):
        if not m.group(1).startswith("./") and not re.search(r"@[0-9a-f]{40}$", m.group(1)):
            out.append("%s: %s is not fixed to a commit (40 hex digits)" % (path, m.group(1)))
    return out


def file_errors(files, allowed):
    """files: [(mode, size, path)]"""
    out = []
    for mode, size, path in files:
        if mode == "160000": out.append("%s is a submodule: put the code in, as the others are" % path)
        if re.search(r"/\.github/", path): out.append("%s does nothing there: workflows are in the .github at the top" % path)
        if path in allowed: continue
        if re.search(r"\.(vbf|exe|dll|zip|7z|bin|sf|enc)$", path, re.I): out.append("%s: no programs, packages or firmware in here. CI builds what is released" % path)
        elif size > 1 << 20: out.append("%s has %d kB; 1 MB is the most (or name it in components.toml)" % (path, size >> 10))
    return out


def check(base):
    c, errors = config(), []
    apps = {n: app_conf(a) for n, a in c["app"].items()}
    folders = {"apps/" + d for d in os.listdir(os.path.join(ROOT, "apps")) if os.path.isfile(os.path.join(ROOT, "apps", d, "app.conf"))}
    errors += ["%s is not in components.toml" % d for d in sorted(folders - {a["path"] for a in c["app"].values()})]
    for key in ("PackageID", "PartNumber", "ApplicationName", "ViewProcess"):
        seen = {}
        for n, conf in apps.items():
            v = conf[key].lower()
            if v in seen: errors.append("%s and %s have the same %s, %s" % (seen[v], n, key, conf[key]))
            seen[v] = n
    for n, a in c["app"].items():
        v = apps[n]["VersionName"]
        if not re.fullmatch(r"\d+\.\d+\.\d+(-[a-z0-9]+)?", v): errors.append("%s: the version %s is not like 1.2.3 or 1.2.3-%s" % (n, v, TESTING))
        if a.get("installer") and is_testing(v) and not v.endswith("-" + TESTING):
            errors.append("%s: a version that is not final has to end in -%s: Homebrew takes the channel of its updates from there" % (n, TESTING))
        if not any(os.path.isfile(os.path.join(ROOT, a["path"], f)) for f in ("LICENSE", "LICENSE.md")): errors.append("%s has no LICENSE" % a["path"])
    known = set(c["app"])
    for n, s in c["suite"].items():
        errors += ["suite %s: %s is neither an app nor a folder" % (n, o) for o in s["of"] if o not in known and not os.path.isdir(os.path.join(ROOT, o))]
    errors += letters_errors(read_letters(), {n: conf["VersionName"] for n, conf in apps.items()})
    listed = [(ln.split()[0], ln.split("\t", 1)[1]) for ln in git("ls-files", "-s", "-z").split("\0") if ln]
    errors += file_errors([(m, os.path.getsize(os.path.join(ROOT, p)) if os.path.isfile(os.path.join(ROOT, p)) else 0, p) for m, p in listed], set(c["project"]["allowed"]))
    for _, p in listed:
        if p.startswith(".github/") and p.endswith(".yml") and os.path.isfile(os.path.join(ROOT, p)):
            with open(os.path.join(ROOT, p), encoding="utf-8") as f: errors += workflow_errors(p, f.read())
    files = changed(base) or []
    if files:
        for n, a in c["app"].items():
            old = before(base, a["path"] + "/app.conf")
            if old is None: continue
            old = conf_of(old)
            errors += version_errors(n, apps[n], old)
            if touched(a, files) and old["VersionName"] == apps[n]["VersionName"]:
                say("notice", "%s changed and its version did not, so nothing is released. When it should be: python tools/core.py bump %s <version>" % (n, n))
        old = before(base, LETTERS)
        if old is not None:
            kept = [ln for ln in old.splitlines() if ln.strip() and not ln.startswith("#")]
            now = [" ".join(e) for e in read_letters()]
            if now[:len(kept)] != kept: errors.append("%s: lines were changed or taken out. Only add at the end: cars may have those letters" % LETTERS)
    for e in errors: say("error", e)
    print("%d app(s), %d suite(s): %s" % (len(apps), len(c["suite"]), "%d problem(s)" % len(errors) if errors else "all good"))
    return bool(errors)


def say(level, text):
    import packages
    packages.github(level, text)


# ---- what to do ----

def prose(path): return "/docs/" in "/" + path or path.endswith("README.md")


def touched(app, files):
    return any(f.startswith(d + "/") and not prose(f) for f in files for d in [app["path"], *app["from"]])


def plan(c, files, force=()):
    """(apps, [suites]) to run for a change of these files; None: everything. force: apps to test whatever changed"""
    everything = files is None or any(f.startswith(ALL) for f in files)
    hit = {n for n, a in c["app"].items() if everything or n in force or touched(a, files)}
    suites = []
    for name, s in c["suite"].items():
        want = everything or any(o in hit if o in c["app"] else any(f.startswith(o + "/") and not prose(f) for f in files) or any(o in c["app"][n]["from"] for n in hit if n in force)
                                 for o in s["of"])
        if want: suites += [{"name": name, "os": s["os"], "shard": "%d/%d" % (i + 1, s.get("shards", 1))} for i in range(s.get("shards", 1))]
    return sorted(c["app"]), suites


def output(**values):
    lines = "".join("%s=%s\n" % (k, v if isinstance(v, str) else json.dumps(v)) for k, v in values.items())
    print(lines, end="")
    if os.environ.get("GITHUB_OUTPUT"):
        with open(os.environ["GITHUB_OUTPUT"], "a", encoding="utf-8") as f: f.write(lines)


# ---- building ----

def words(command, **values):
    values.setdefault("py", sys.executable)
    return [w.format(**values) for w in shlex.split(command)]


def run(command, env=None, **values):
    w = words(command, **values)
    print("+ " + " ".join(w[1:] if w[0] == sys.executable else w), flush=True)
    subprocess.run(w, cwd=ROOT, env=dict(os.environ, **(env or {})), check=True)


def addresses(app, pkg):
    """Homebrew looks for its updates in the releases of the repository that built it, and starts with that owner's apps. Built
    anywhere else it looks for no updates: a build of your own must not turn into somebody else's"""
    repo = os.environ.get("GITHUB_REPOSITORY", "")
    if repo and not re.fullmatch(r"[A-Za-z0-9._-]+/[A-Za-z0-9._-]+", repo): sys.exit("GITHUB_REPOSITORY is not owner/name")
    latest = "https://github.com/%s/releases/latest/download/" % repo
    community = os.environ.get("COMMUNITY_REPO") or repo.split("/")[0] + "/sensus-community"
    with open(os.path.join(pkg, "update-repo.txt"), "w", encoding="utf-8", newline="\n") as f:
        f.write("# Where this Homebrew looks for updates of itself. No address: it does not look.\n" + (latest + "spappstore.json\n" if repo else ""))
    with open(os.path.join(pkg, "default-repos.txt"), "w", encoding="utf-8", newline="\n") as f:
        f.write("# The repositories Homebrew starts with. After \"#off \": in the list, but switched off.\n")
        if repo: f.write("%s@feed\n#off %s@%s\n#off %s@feed\n" % (repo, repo, TESTING, community))


def pack(app, pkg, out, letters, version, part, *more):
    """a VBF of the package folder -> its path. The packer names it; one for another part than the usual gets that in its name"""
    tmp = os.path.join(out, "vbf")
    command = [sys.executable, os.path.join(ROOT, app["packer"]), "pack", pkg, tmp, "--sw-version", letters, "--app-version", version, "--part", part, *more]
    if app.get("lzss"):
        lzss = os.path.join(ROOT, app["path"], "build", "lzss" + (".exe" if os.name == "nt" else ""))
        if not os.path.isfile(lzss): subprocess.check_call([sys.executable, "-m", "ziglang", "cc", "-O2", "-w", "-o", lzss, os.path.join(ROOT, app["lzss"])])
        command += ["--lzss", lzss]
    subprocess.check_call(command)
    (made,) = os.listdir(tmp)
    name = made if part == config()["project"]["parts"][0] else "%s_part%s.vbf" % (made[:-4], part)
    os.replace(os.path.join(tmp, made), os.path.join(out, name))
    os.rmdir(tmp)
    return name


def build(name):
    import packages
    c = config()
    if name not in c["app"]: sys.exit("no such app: %s. There are %s" % (name, ", ".join(c["app"])))
    app, conf, out = c["app"][name], app_conf(c["app"][name]), os.path.join(ROOT, "dist", name)
    version, letters, pkg = conf["VersionName"], letters_of(name, conf["VersionName"]), os.path.join(ROOT, app["pkg"])
    shutil.rmtree(out, ignore_errors=True)
    os.makedirs(out)
    for command in app["build"]: run(command, letters=letters)
    if app.get("installer"): addresses(app, pkg)
    data, manifest = packages.zip_package(pkg)
    app_id = int(conf["PackageID"], 0)
    if int(manifest["PackageID"], 0) != app_id or manifest["ApplicationVersion"] != conf["Version"]: sys.exit("%s: the package is not the one app.conf describes" % name)
    with open(os.path.join(out, packages.file_name(app_id, version)), "wb") as f: f.write(data)
    with ThreadPoolExecutor(2) as pool:                      # each in a folder of its own
        list(pool.map(lambda job: pack_in(app, pkg, out, letters, version, *job), [(p, k) for p in c["project"]["parts"] for k in ([], ["--update"])[:1 + bool(app.get("installer"))]]))
    if app.get("installer"):                                 # for a unit that keeps restarting: always the same file, with the same letters
        run("{py} %s/build.py rescue BT" % app["path"])
        shutil.copy(os.path.join(ROOT, app["path"], "build", "rescue", "Homebrew_rescue.vbf"), out)
    print("\n%s %s (number %s, letters %s), in dist/%s:" % (name, version, conf["Version"], letters, name))
    for f in sorted(os.listdir(out)): print("  %-42s %6d kB" % (f, os.path.getsize(os.path.join(out, f)) >> 10))


def pack_in(app, pkg, out, letters, version, part, more):
    own = os.path.join(out, "part%s%s" % (part, "".join(more)))
    os.makedirs(own)
    name = pack(app, pkg, own, letters, version, part, *more)
    os.replace(os.path.join(own, name), os.path.join(out, name))
    os.rmdir(own)


def conflicts():
    import packages
    c, here = config(), []
    for name, a in c["app"].items():
        folder = os.path.join(ROOT, "dist", name)
        zips = [f for f in os.listdir(folder) if f.endswith(".zip")] if os.path.isdir(folder) else []
        if len(zips) != 1: sys.exit("build %s first: python tools/core.py build %s" % (name, name))
        if not a.get("installer"): here.append(packages.app_of("", name, os.path.join(folder, zips[0])))      # the checker knows Homebrew's own values
    return bool(packages.conflicts(here, []))


# ---- testing ----

def test(name, shard="1/1", only=None):
    c = config()
    if name not in c["suite"]: sys.exit("no such suite: %s. There are %s" % (name, ", ".join(c["suite"])))
    s = c["suite"][name]
    if "windows" in s["os"] and os.name != "nt": say("warning", "%s is made for Windows: it may fail here" % name)
    m = re.fullmatch(r"(\d+)/(\d+)", shard)
    if not m or not 1 <= int(m.group(1)) <= int(m.group(2)): sys.exit("--shard is like 2/8")
    i, n = int(m.group(1)), int(m.group(2))
    for folder in ("dist/pictures",): os.makedirs(os.path.join(ROOT, folder), exist_ok=True)
    env = {k: os.path.join(ROOT, v) if os.path.exists(os.path.join(ROOT, v)) else v for k, v in s.get("env", {}).items()}
    try:
        for command in s.get("steps", []): run(command, env=env)
    except subprocess.CalledProcessError as e:
        say("error", "%s: `%s` failed" % (name, " ".join(os.path.relpath(w, ROOT) if os.path.isabs(w) and w != sys.executable else w for w in e.cmd[1:])))
        return 1
    if "each" not in s: return 0
    items = subprocess.run(words(s["each"]), cwd=ROOT, check=True, stdout=subprocess.PIPE, text=True).stdout.split("\n")
    items = [x.split() for x in items if x.strip()]
    if only: items = [x for x in items if only in (" ".join(x), x[-1])]
    items = items[i - 1::n]
    if not items: sys.exit("%s: there is nothing to run" % name)

    def one(item):
        t = time.time()
        w = [x.format(*item, py=sys.executable) for x in shlex.split(s["run"])]
        p = subprocess.run(w, cwd=ROOT, env=dict(os.environ, **env, **{k: v.format(*item) for k, v in s.get("run_env", {}).items()}), stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        text = p.stdout.decode("utf-8", "replace").rstrip()
        print("%-6s %-22s %4.0f s, %d checks" % ("ok" if not p.returncode else "FAILED", " ".join(item), time.time() - t, len(re.findall(r"(?m)^ok\b", text))), flush=True)
        return item, p.returncode, text
    with ThreadPoolExecutor(s.get("jobs", 2)) as pool: done = list(pool.map(one, items))
    bad = [(item, text) for item, code, text in done if code]
    for item, text in bad:
        print("\n---- %s ----\n%s" % (" ".join(item), text))
        why = [ln.strip() for ln in text.splitlines() if re.match(r"\s*(FAIL|\w*Error\b|stopped)", ln)] or text.splitlines()[-3:]
        say("error", "%s: %s failed: %s" % (name, " ".join(item), " | ".join(why)[:900]))      # also seen without logging in, unlike the log
    print("\n%d of %d passed" % (len(done) - len(bad), len(done)))
    return bool(bad)


# ---- versions and releases ----

def bump(name, version):
    c = config()
    if name not in c["app"]: sys.exit("no such app: %s. There are %s" % (name, ", ".join(c["app"])))
    if not re.fullmatch(r"\d+\.\d+\.\d+(-[a-z0-9]+)?", version): sys.exit("a version is like 1.2.3, or 1.2.3-%s for one that is not final" % TESTING)
    path = os.path.join(ROOT, c["app"][name]["path"], "app.conf")
    with open(path, encoding="utf-8", newline="") as f: text = f.read()
    conf, entries = conf_of(text), read_letters()
    if any((n, v) == (name, version) for _, n, v in entries): sys.exit("%s %s is in %s already" % (name, version, LETTERS))
    top = max(number(x) for x, _, _ in entries) + 1
    if top >= 26 * 26: sys.exit("the version letters are used up (ZZ)")
    letters, code = chr(65 + top // 26) + chr(65 + top % 26), int(conf["Version"]) + 1
    for key, old, new in (("Version", conf["Version"], str(code)), ("VersionName", conf["VersionName"], version)):
        text, n = re.subn(r"(?m)^(%s\s*=\s*)%s(?=\s|;|$)" % (key, re.escape(old)), lambda m: m.group(1) + new, text)
        if n != 1: sys.exit("%s: %s cannot be changed" % (path, key))
    with open(path, "w", encoding="utf-8", newline="") as f: f.write(text)
    with open(os.path.join(ROOT, LETTERS), "a", encoding="utf-8", newline="\n") as f: f.write("%s %s %s\n" % (letters, name, version))
    print("%s %s: number %d, letters %s. Commit app.conf and %s; once merged, it is released to %s." % (
        name, version, code, letters, LETTERS, "the cars on the testing channel" if is_testing(version) else "every car"))


INDEXES = ("spappstore.json", "apps.json")                   # Homebrew's own, which it reads for its updates; and that of the other apps


def published(repo):
    """the indexes that are out: {channel: {file: bytes or None}}"""
    import packages
    at = {"stable": "latest/download", TESTING: "download/beta-" + TESTING}
    return {ch: {f: packages.fetch("https://github.com/%s/releases/%s/%s" % (repo, a, f)) for f in INDEXES} for ch, a in at.items()}


def due(c, out):
    """the apps whose Version is above the one that is out, on the channel it belongs to"""
    have = {ch: {} for ch in out}
    for ch, files in out.items():
        for raw in files.values():
            for a in json.loads(raw)["apps"] if raw else []: have[ch][int(a["id"], 0)] = int(a["versionCode"])
    names = []
    for n, a in c["app"].items():
        conf = app_conf(a)
        if int(conf["Version"]) > have[TESTING if is_testing(conf["VersionName"]) else "stable"].get(int(conf["PackageID"], 0), 0): names.append(n)
    return names


def sha256(path):
    with open(path, "rb") as f: return hashlib.sha256(f.read()).hexdigest()


def vbf_tag(name): return re.sub(r"[^A-Za-z0-9]", "", name)[:8] + "_"      # as the packers name their files


def release(folder, run_number, repo, names, out, fetch):
    """makes folder/stable, folder/testing (the files of a numbered release each, if there is something for it) and folder/channel (the
    indexes of the testing channel). A final version goes to both channels, another one only to testing. The files of a stable release
    are always complete: those of apps that did not change are taken over from the one before"""
    import packages
    c = config()
    shutil.rmtree(folder, ignore_errors=True)
    tags = {"stable": "core-%s" % run_number, TESTING: "core-%s-%s" % (run_number, TESTING)}
    index = {}
    for ch in out:
        for f in INDEXES:
            index[ch, f] = os.path.join(folder, "index", ch, f[:-5])
            os.makedirs(index[ch, f])
            if out[ch][f]:
                with open(os.path.join(index[ch, f], packages.INDEX), "wb") as h: h.write(out[ch][f])
    used = {}
    for n in names:
        a, conf = c["app"][n], app_conf(c["app"][n])
        kind = TESTING if is_testing(conf["VersionName"]) else "stable"
        used.setdefault(kind, []).append(n)
        os.makedirs(os.path.join(folder, kind), exist_ok=True)
        for f in os.listdir(os.path.join(ROOT, "dist", n)): shutil.copy(os.path.join(ROOT, "dist", n, f), os.path.join(folder, kind, f))
        fname = packages.file_name(int(conf["PackageID"], 0), conf["VersionName"])
        for ch in ("stable", TESTING) if kind == "stable" else (TESTING,):
            packages.add(index[ch, INDEXES[0] if a.get("installer") else INDEXES[1]], os.path.join(folder, kind, fname),
                         "https://github.com/%s/releases/download/%s/%s" % (repo, tags[kind], fname), conf["VersionName"], a["summary"], a["author"], a["ihu"],
                         "Homebrew updates" if a.get("installer") else "Sensus core" + (" (testing)" if ch == TESTING else ""))
    for (ch, f), d in index.items():
        path = os.path.join(d, packages.INDEX)
        if not os.path.isfile(path): packages.init(d, "Homebrew updates" if f == INDEXES[0] else "Sensus core" + (" (testing)" if ch == TESTING else ""))
        packages.check_index(d)
        to = os.path.join(folder, "channel" if ch == TESTING else "stable")
        if ch == "stable" and "stable" not in used: continue
        os.makedirs(to, exist_ok=True)
        shutil.copy(path, os.path.join(to, f))
    shutil.rmtree(os.path.join(folder, "index"))
    if "stable" in used:
        for name, data in fetch({n: a for n, a in c["app"].items() if n not in used["stable"]}):
            with open(os.path.join(folder, "stable", name), "wb") as f: f.write(data)
    for kind in used:
        d = os.path.join(folder, kind)
        sums = "".join("%s  %s\n" % (sha256(os.path.join(d, f)), f) for f in sorted(os.listdir(d)))
        with open(os.path.join(d, "SHA256SUMS.txt"), "w", newline="\n") as f: f.write(sums)
        with open(os.path.join(folder, kind + ".md"), "w", encoding="utf-8", newline="\n") as f: f.write(notes(c, kind, used[kind]))
    return {kind: tags[kind] for kind in used}


def notes(c, kind, names):
    text = ["**Not final: it may not work.** Only cars on the testing channel are offered it.\n"] if kind == TESTING else []
    text.append("New here: " + ", ".join("**%s %s**" % (app_conf(c["app"][n])["ApplicationName"], app_conf(c["app"][n])["VersionName"]) for n in names) + "\n")
    text.append("* **A car with Homebrew** is offered this by itself.\n* **A car without it:** put `Homebrew_v….vbf` on a USB stick (FAT32), nothing else beside it, and plug it in. "
                "If the car does not offer it, take the file with `_part…` in its name.\n* **A unit that keeps restarting:** `Homebrew_rescue.vbf`, see apps/homebrew/docs/car-install.md.\n")
    text.append("Installing unofficial software can permanently damage your car's head unit. No warranty. Not affiliated with Volvo.\n")
    text.append("The tests ran on a computer, with stand-ins for the unit. They do not show how a real car behaves. "
                "Check a download with `sha256sum -c SHA256SUMS.txt --ignore-missing`, and where it was built with `gh attestation verify <file> --repo <this repository>`.\n")
    return "\n".join(text)


def taken_over(repo):
    """the files of the latest release that belong to these apps"""
    import packages

    def fetch(apps):
        sums = packages.fetch("https://github.com/%s/releases/latest/download/SHA256SUMS.txt" % repo)
        for ln in sums.decode().splitlines() if sums else []:
            want, name = ln.split("  ", 1)
            if os.path.basename(name) != name or not any(name.startswith((vbf_tag(app_conf(a)["ApplicationName"]), "0x%08X-" % int(app_conf(a)["PackageID"], 0))) for a in apps.values()): continue
            data = packages.fetch("https://github.com/%s/releases/latest/download/%s" % (repo, name))
            if data is None or hashlib.sha256(data).hexdigest() != want: sys.exit("%s of the latest release is not what its checksum says" % name)
            yield name, data
    return fetch


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = p.add_subparsers(dest="cmd", required=True)
    q = sub.add_parser("check"); q.add_argument("--base")
    q = sub.add_parser("plan"); q.add_argument("--base"); q.add_argument("--force", default="")
    q = sub.add_parser("build"); q.add_argument("app")
    sub.add_parser("conflicts"); sub.add_parser("suites"); sub.add_parser("due")
    q = sub.add_parser("test"); q.add_argument("suite"); q.add_argument("--shard", default="1/1"); q.add_argument("--only")
    q = sub.add_parser("bump"); q.add_argument("app"); q.add_argument("version")
    q = sub.add_parser("release"); q.add_argument("folder"); q.add_argument("--run", required=True); q.add_argument("--apps", required=True)
    o = p.parse_args()
    for f in (sys.stdout, sys.stderr): f.reconfigure(encoding="utf-8", errors="replace")      # the tests print names in every writing, and a Windows runner's console has not all of them
    repo = os.environ.get("GITHUB_REPOSITORY", "")
    if o.cmd == "check": return check(o.base)
    if o.cmd == "plan":
        c = config()
        apps, suites = plan(c, changed(o.base), [n for n in o.force.split(",") if n])
        return output(apps=apps, suites=suites, any="true" if suites else "false")
    if o.cmd == "build": return build(o.app)
    if o.cmd == "conflicts": return conflicts()
    if o.cmd == "suites": return print(*config()["suite"], sep="\n")
    if o.cmd == "test": return test(o.suite, o.shard, o.only)
    if o.cmd == "bump": return bump(o.app, o.version)
    if not repo: sys.exit("GITHUB_REPOSITORY has to be set: owner/name")
    if o.cmd == "due": return output(apps=",".join(due(config(), published(repo))))
    if o.cmd == "release":
        tags = release(os.path.join(ROOT, o.folder), o.run, repo, o.apps.split(","), published(repo), taken_over(repo))
        return output(stable=tags.get("stable", ""), testing=tags.get(TESTING, ""))


if __name__ == "__main__":
    sys.exit(main())
