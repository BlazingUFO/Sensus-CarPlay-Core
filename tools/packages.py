"""What the core and the community repository share: app packages, and the indexes that Homebrew reads. Needs only Python.

The rules are not written here: a package is read by Homebrew's own repo-tool.py, and conflicts are found by check-conflicts.py."""
import importlib.util
import json
import os
import shutil
import subprocess
import sys
import urllib.error
import urllib.request

CORE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
REPO_TOOL = os.path.join(CORE, "apps", "homebrew", "tools", "repo-tool.py")
INDEX = "spappstore.json"


def load(name, path):
    spec = importlib.util.spec_from_file_location(name, path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


repo_tool = load("repo_tool", REPO_TOOL)
checker = load("check_conflicts", os.path.join(CORE, "tools", "check-conflicts.py"))


def github(level, text):
    """a line of the log, which GitHub also shows at the top of the run. Names come from packages: nothing in them may look like a command"""
    text = "".join(c if c.isprintable() else "?" for c in text)
    print("::%s::%s" % (level, text.replace("%", "%25")) if os.environ.get("GITHUB_ACTIONS") == "true" else "%-8s %s" % (level.upper(), text), flush=True)


def zip_package(folder):
    """the package folder as a zip -> (bytes, manifest). The same folder always gives the same zip"""
    data = repo_tool.zip_folder(folder)
    manifest = repo_tool.check_package(data)
    return data, manifest


def file_name(app_id, version):
    return "0x%08X-%s.zip" % (app_id, version)


def fetch(url, limit=repo_tool.PKG_MAX):
    """the bytes at that address, or None if there is nothing (404). Any other trouble is an error: a store that cannot be
    read must not look like an empty one"""
    for tries in range(4):
        try:
            with urllib.request.urlopen(urllib.request.Request(url, headers={"User-Agent": "sensus-ci"}), timeout=60) as r:
                data = r.read(limit + 1)
            if len(data) > limit: sys.exit("%s is larger than %d bytes" % (url, limit))
            return data
        except urllib.error.HTTPError as e:
            if e.code == 404: return None
            why = e
        except OSError as e:
            why = e
    sys.exit("%s cannot be read: %s" % (url, why))


def init(folder, title):
    """an index without apps"""
    subprocess.check_call([sys.executable, REPO_TOOL, "init", folder, "--name", title], stdout=subprocess.DEVNULL)


def add(folder, package, url, version, summary, author, ihu, title):
    """puts a package into the index in that folder, which is made if there is none. The version it replaces stays on the list of older ones"""
    if not os.path.isfile(os.path.join(folder, INDEX)): init(folder, title)
    subprocess.check_call([sys.executable, REPO_TOOL, "add", folder, package, "--url", url, "--version", version, "--summary", summary, "--author", author, "--ihu", ihu], stdout=subprocess.DEVNULL)
    shutil.rmtree(os.path.join(folder, "upload"), ignore_errors=True)


def check_index(folder):
    subprocess.check_call([sys.executable, REPO_TOOL, "check", folder, "--offline"])


def app_of(where, name, package):
    """a package as the checker sees it"""
    with open(package, "rb") as f: data = f.read()
    manifest = repo_tool.check_package(data)
    entry = {"id": manifest["PackageID"], "name": manifest["ApplicationName"], "version": manifest["ApplicationVersion"], "author": name}
    a = checker.App(where, entry)
    checker.look_into(a, checker.unpack(data, None))
    return a


def apps_of_index(where, raw, base, skip=()):
    """the newest version of every app that a published index lists, with its package looked into"""
    index = json.loads(raw.decode("utf-8-sig"))

    def read(path):
        if path == INDEX:
            return json.dumps(dict(index, apps=[dict(a, url="package-%d" % n) for n, a in enumerate(apps)])).encode()
        entry = apps[int(path.split("-")[1])]
        url = entry["url"] if "://" in entry["url"] else base.rsplit("/", 1)[0] + "/" + entry["url"]
        data = fetch(url)
        if data is None: raise checker.Bad("is not there")
        if repo_tool.hashlib.sha256(data).hexdigest() != entry["sha256"]: raise checker.Bad("is not the package that the index means")
        return data
    apps = [a for a in index.get("apps", []) if checker.number(a.get("id")) not in skip]
    return checker.read_apps(where, read, repo_tool, github)


def conflicts(here, there):
    """prints what gets in each other's way; the number of errors. Trouble between two of `there` is not this change's"""
    count = {"error": 0}

    def say(level, text):
        count[level] = count.get(level, 0) + 1
        github(level, text)
    checker.compare(here, there, say)
    print("%d app(s) looked at, against %d others: %d problem(s), %d warning(s)" % (len(here), len(there), count["error"], count.get("warning", 0)))
    return count["error"]
