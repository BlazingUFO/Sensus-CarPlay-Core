"""The rules and the release logic of tools/core.py, without a network and without building anything.  python -m unittest discover -s tools/tests"""
import contextlib
import hashlib
import io
import json
import os
import sys
import tempfile
import unittest
from unittest import mock

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE))
import core  # noqa: E402
import items  # noqa: E402
import packages  # noqa: E402

CONF = "PackageID = 0x000000%s\nPartNumber = 1\nApplicationName = %s\nViewProcess = %s.exe\nVersion = %d ; a note\nVersionName = %s\n"
CONFIG = {
    "project": {"parts": ["31667039"], "allowed": []},
    "app": {"store": {"path": "apps/store", "from": [], "installer": True, "summary": "s", "author": "a", "ihu": "all"},
            "one": {"path": "apps/one", "from": ["libs/x"], "summary": "s", "author": "a", "ihu": "3.0,3.2"}},
    "suite": {"store": {"of": ["store"], "os": "u"}, "one": {"of": ["one"], "os": "u", "shards": 2}, "x": {"of": ["libs/x"], "os": "u"}},
}


def quiet(f, *a, **k):
    with contextlib.redirect_stdout(io.StringIO()): return f(*a, **k)


class Rules(unittest.TestCase):
    old = {"PackageID": "0xDB", "Version": "5", "VersionName": "1.0.0"}

    def errors(self, **new): return " ".join(core.version_errors("app", dict(self.old, **new), self.old))

    def test_versions(self):
        self.assertEqual(self.errors(), "")
        self.assertEqual(self.errors(Version="6", VersionName="1.0.1"), "")
        self.assertIn("went down", self.errors(Version="4", VersionName="0.9.0"))
        self.assertIn("change together", self.errors(Version="6"))
        self.assertIn("change together", self.errors(VersionName="1.0.1"))
        self.assertIn("PackageID", self.errors(PackageID="0xDC"))

    def test_letters(self):
        good = [("HA", "a", "1"), ("HB", "b", "1"), ("HD", "a", "2")]
        self.assertEqual(core.letters_errors(good, {"a": "2", "b": "1"}), [])
        self.assertIn("has to be higher", core.letters_errors([*good, ("HD", "b", "2")], {"a": "2", "b": "2"})[0])
        self.assertIn("not for its version", core.letters_errors(good, {"a": "3", "b": "1"})[0])
        self.assertIn("there twice", core.letters_errors([*good, ("HE", "a", "2")], {"a": "2", "b": "1"})[0])

    def test_files(self):
        bad = lambda path, mode="100644", size=10: core.file_errors([(mode, size, path)], {"ok.bin"})
        self.assertEqual(bad("a.c") + bad("ok.bin") + bad(".github/workflows/ci.yml"), [])
        for path in ("x/firmware.vbf", "x/A.EXE", "p.zip"): self.assertTrue(bad(path), path)
        self.assertTrue(bad("a", mode="160000") and bad("a.c", size=2 << 20) and bad("apps/x/.github/workflows/a.yml"))

    def test_workflows(self):
        self.assertEqual(core.workflow_errors("w", "uses: ./.github/workflows/ci.yml\n uses: actions/checkout@%s # v7" % ("a" * 40)), [])
        self.assertTrue(core.workflow_errors("w", "- uses: actions/checkout@v7"))

    def test_this_repository(self):
        self.assertFalse(quiet(core.check, None))


class Plan(unittest.TestCase):
    def suites(self, files, force=()): return [(s["name"], s["shard"]) for s in core.plan(CONFIG, files, force)[1]]

    def test_only_what_changed(self):
        self.assertEqual(self.suites(["apps/store/core/a.c"]), [("store", "1/1")])
        self.assertEqual(self.suites(["apps/one/qml/main.qml"]), [("one", "1/2"), ("one", "2/2")])
        self.assertEqual(self.suites(["libs/x/a.c"]), [("one", "1/2"), ("one", "2/2"), ("x", "1/1")])      # what is built from it too

    def test_prose_runs_nothing(self): self.assertEqual(self.suites(["README.md", "apps/one/README.md", "apps/one/docs/a.png", "letters.txt"]), [])

    def test_everything(self):
        for files in (None, ["components.toml"], [".github/workflows/ci.yml"], ["tools/core.py"], ["requirements.txt"]): self.assertEqual(len(self.suites(files)), 4, files)

    def test_a_release_is_tested_whatever_changed(self):
        self.assertEqual(self.suites([], ["one"]), [("one", "1/2"), ("one", "2/2"), ("x", "1/1")])


class Release(unittest.TestCase):
    """two apps in a made-up repository, released again and again"""
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        for p in (mock.patch.object(core, "ROOT", self.tmp.name), mock.patch.object(core, "config", lambda: CONFIG)):
            p.start(); self.addCleanup(p.stop)
        self.web = {}                                      # what has been published: address -> bytes
        self.out = {ch: dict.fromkeys(core.INDEXES) for ch in ("stable", "testing")}
        self.set("store", "C1", "Store", 1, "1.0.0"); self.set("one", "50", "One", 1, "1.0.0")

    def set(self, name, app_id, title, code, version):
        folder, dist = os.path.join(self.tmp.name, "apps", name), os.path.join(self.tmp.name, "dist", name)
        os.makedirs(folder, exist_ok=True); os.makedirs(dist, exist_ok=True)
        with open(os.path.join(folder, "app.conf"), "w") as f: f.write(CONF % (app_id, title, title, code, version))
        manifest = 'PackageID = 0x000000%s\nApplicationName = "%s"\nApplicationVersion = %d\nViewProcessName = "%s.exe"\nIconPath = "app_pane.png"\nIconPathOTA = "icon.png"\n' % (app_id, title, code, title)
        pkg = os.path.join(self.tmp.name, "pkg"); os.makedirs(pkg, exist_ok=True)
        for f in os.listdir(pkg): os.remove(os.path.join(pkg, f))
        for f, data in (("ManifestFile.ini", manifest.encode("utf-16")), (title + ".exe", b"MZ" + version.encode()), ("app_pane.png", b"\x89PNG\r\n\x1a\n"), ("icon.png", b"\x89PNG\r\n\x1a\n")):
            with open(os.path.join(pkg, f), "wb") as h: h.write(data)
        for f in os.listdir(dist): os.remove(os.path.join(dist, f))
        with open(os.path.join(dist, "0x000000%s-%s.zip" % (app_id, version)), "wb") as f: f.write(packages.zip_package(pkg)[0])
        with open(os.path.join(dist, "%s_v%s.vbf" % (title, version)), "w") as f: f.write(version)

    def go(self, n):
        """what the workflow does: look, make the files, put them online"""
        names = core.due(CONFIG, self.out)
        if not names: return [], {}
        folder = os.path.join(self.tmp.name, "release")

        def fetch(url, limit=0): return self.web.get(url.replace("latest/download", "download/" + self.latest))
        with mock.patch.object(packages, "fetch", fetch), mock.patch.object(packages, "check_index", lambda d: None), contextlib.redirect_stdout(io.StringIO()):
            tags = core.release(folder, n, "o/r", names, self.out, core.taken_over("o/r"))
        for kind, tag in tags.items():
            for f in os.listdir(os.path.join(folder, kind)):
                with open(os.path.join(folder, kind, f), "rb") as h: self.web["https://github.com/o/r/releases/download/%s/%s" % (tag, f)] = h.read()
        if "stable" in tags: self.latest = tags["stable"]
        for ch, d in (("stable", "stable"), ("testing", "channel")):
            for f in core.INDEXES:
                p = os.path.join(folder, d, f)
                if os.path.isfile(p):
                    with open(p, "rb") as h: self.out[ch][f] = h.read()
        return names, tags
    latest = "none"

    def listed(self, ch, f="apps.json"): return {a["name"]: (a["version"], [v["version"] for v in a.get("versions", [])]) for a in json.loads(self.out[ch][f])["apps"]}

    def whole(self):
        """every address in every index leads to exactly the package it means"""
        for ch in self.out:
            for raw in filter(None, self.out[ch].values()):
                for a in json.loads(raw)["apps"]:
                    for v in [a, *a.get("versions", [])]: self.assertEqual(hashlib.sha256(self.web[v["url"]]).hexdigest(), v["sha256"], v["url"])

    def test_the_life_of_two_apps(self):
        self.assertEqual(self.go(1), (["store", "one"], {"stable": "core-1"}))
        self.assertEqual(self.listed("stable", "spappstore.json"), {"Store": ("1.0.0", [])})      # Homebrew's updates are its own index
        self.assertEqual(self.listed("stable"), {"One": ("1.0.0", [])}); self.assertEqual(self.listed("testing"), {"One": ("1.0.0", [])}); self.whole()
        self.assertEqual(self.go(2), ([], {}))                                                    # nothing new, no release

        self.set("one", "50", "One", 2, "1.1.0-testing")
        self.assertEqual(self.go(3), (["one"], {"testing": "core-3-testing"}))
        self.assertEqual(self.listed("stable")["One"][0], "1.0.0"); self.assertEqual(self.listed("testing")["One"], ("1.1.0-testing", ["1.0.0"])); self.whole()
        self.assertEqual(self.go(4), ([], {}))

        self.set("one", "50", "One", 3, "1.1.0")
        self.assertEqual(self.go(5), (["one"], {"stable": "core-5"}))
        self.assertEqual(self.listed("stable")["One"], ("1.1.0", ["1.0.0"])); self.assertEqual(self.listed("testing")["One"][0], "1.1.0"); self.whole()
        files = {u.rsplit("/", 1)[1] for u in self.web if "/core-5/" in u}
        self.assertLessEqual({"Store_v1.0.0.vbf", "0x000000C1-1.0.0.zip", "One_v1.1.0.vbf", "spappstore.json", "apps.json", "SHA256SUMS.txt"}, files)       # the latest page is complete
        self.assertNotIn("One_v1.0.0.vbf", files)

    def test_final_and_testing_at_once(self):
        self.go(1); self.set("store", "C1", "Store", 2, "1.1.0"); self.set("one", "50", "One", 2, "2.0.0-testing")
        self.assertEqual(self.go(2)[1], {"stable": "core-2", "testing": "core-2-testing"})
        self.assertEqual((self.listed("stable")["One"][0], self.listed("testing")["One"][0]), ("1.0.0", "2.0.0-testing")); self.whole()


class Homebrew(unittest.TestCase):
    def files(self, repo):
        with tempfile.TemporaryDirectory() as d, mock.patch.dict(os.environ, {"GITHUB_REPOSITORY": repo, "COMMUNITY_REPO": ""}):
            core.addresses({}, d)
            return [[ln.strip() for ln in open(os.path.join(d, f)) if ln.strip() and not ln.startswith("# ")] for f in ("update-repo.txt", "default-repos.txt")]

    def test_addresses(self):
        latest = "https://github.com/o/r/releases/latest/download/"
        self.assertEqual(self.files("o/r"), [[latest + "spappstore.json"], ["o/r@feed", "#off o/r@testing", "#off o/sensus-community@feed"]])
        self.assertEqual(self.files(""), [[], []])          # somebody's own build looks for no updates
        self.assertEqual(packages.repo_tool.expand_address("o/r@feed"), "https://raw.githubusercontent.com/o/r/feed/spappstore.json")
        self.assertEqual(packages.repo_tool.expand_address("o/sensus-community@feed"), "https://raw.githubusercontent.com/o/sensus-community/feed/spappstore.json")


class Items(unittest.TestCase):
    def test_lists(self):
        with tempfile.TemporaryDirectory() as d:
            p = os.path.join(d, "a.py")
            with open(p, "w") as f: f.write('A = ["x", "y"]\nA += [s + "_z" for s in ("x",)] + ["w"]\nB = [*range(1, 3), 9]\nraise SystemExit\n')
            self.assertEqual((items.names(p, "A"), items.names(p, "B")), (["x", "y", "x_z", "w"], [1, 2, 9]))
            self.assertRaises(SystemExit, items.names, p, "C")


if __name__ == "__main__":
    unittest.main()
