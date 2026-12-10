"""Tests for make_app_package.py and make_catalog.py (end to end in temporary folders).

Run:  python3 -m unittest discover -s tools/release -p "test_*.py"
"""

from __future__ import annotations

import hashlib
import json
import re
import subprocess
import sys
import tempfile
import unittest
import zipfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
REPO_APPS = HERE.parent.parent / "apps"
sys.path.insert(0, str(HERE))
import make_app_package as pkg  # noqa: E402
import make_catalog as cat  # noqa: E402

APP_TOML = """\
id = "{id}"
name = "Example"
summary = "Test app for the package tools."
category = "tools"
publisher = "SoundBar"
permissions = ["control.read"]
features = ["cmf.ab_compare"]
depends = []

[requires]
soundbar = ">=2.0.0 <3.0.0"
module_abi = 1
control_protocol = 1
platform = "windows-x64"

[components.engine]
module = "engine/example.dll"

[components.ui]
entry = "ui/index.js"
settings_page = false
"""


def make_app(root: Path, app_id: str = "sb.example") -> tuple[Path, Path]:
    app = root / "apps" / app_id
    stage = root / "stage" / app_id
    (stage / "engine").mkdir(parents=True)
    (stage / "ui").mkdir(parents=True)
    app.mkdir(parents=True)
    (app / "app.toml").write_text(APP_TOML.format(id=app_id), encoding="utf-8")
    (app / "README.md").write_text("# Example\n", encoding="utf-8")
    (app / "icon.svg").write_text("<svg xmlns='http://www.w3.org/2000/svg'/>\n", encoding="utf-8")
    (stage / "engine" / "example.dll").write_bytes(b"MZ" + bytes(range(256)) * 8)
    (stage / "ui" / "index.js").write_text("export function mount() {}\n", encoding="utf-8")
    return app, stage


def publish(records: Path, out: Path, app_id: str, version: str, prerelease: bool = False,
            tag: str | None = None, folder: str | None = None, with_icon: bool = True) -> Path:
    """Creates a release record the way CI creates it with `gh release view/download`."""
    tag = tag or f"app-{app_id}-v{version}"
    rec = records / (folder or tag)
    rec.mkdir(parents=True)
    pkg_name = f"{app_id}-{version}.sbapp"
    (rec / "soundbar-app.json").write_bytes((out / "soundbar-app.json").read_bytes())
    (rec / f"{pkg_name}.sha256").write_text((out / f"{pkg_name}.sha256").read_text(encoding="utf-8"), encoding="utf-8")
    assets = [{"name": pkg_name, "size": (out / pkg_name).stat().st_size},
              {"name": "soundbar-app.json", "size": 1}]
    if with_icon:
        assets.append({"name": "icon.svg", "size": 1})
    (rec / "release.json").write_text(json.dumps({
        "tagName": tag, "publishedAt": f"2026-12-0{1 + len(list(records.iterdir()))}T10:00:00Z",
        "isPrerelease": prerelease, "body": f"Changes in {version}.", "assets": assets}), encoding="utf-8")
    return rec


class PackageTests(unittest.TestCase):
    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory()
        self.root = Path(self._tmp.name)
        self.app, self.stage = make_app(self.root)

    def tearDown(self):
        self._tmp.cleanup()

    def test_package_contains_manifest_and_verified_files(self):
        out = self.root / "dist"
        res = pkg.make_package(self.app, self.stage, "1.0.0", out)
        self.assertEqual(res["package"], "sb.example-1.0.0.sbapp")
        with zipfile.ZipFile(out / res["package"]) as z:
            names = z.namelist()
            self.assertEqual(names[0], "soundbar-app.json")
            inner = z.read("soundbar-app.json")
            self.assertEqual(inner, (out / "soundbar-app.json").read_bytes())
            manifest = json.loads(inner)
            for f in manifest["files"]:
                data = z.read(f["path"])
                self.assertEqual(len(data), f["size"])
                self.assertEqual(hashlib.sha256(data).hexdigest(), f["sha256"])
        self.assertEqual(manifest["components"]["engine"], {"module": "engine/example.dll"})
        self.assertIsNone(manifest["components"]["service"])
        self.assertEqual(manifest["icon"], "icon.svg")
        self.assertIn("README.md", [f["path"] for f in manifest["files"]])
        digest_line = (out / "sb.example-1.0.0.sbapp.sha256").read_text(encoding="utf-8")
        self.assertEqual(digest_line, f"{res['sha256']}  sb.example-1.0.0.sbapp\n")

    def test_package_is_reproducible(self):
        a = pkg.make_package(self.app, self.stage, "1.0.0", self.root / "a")
        b = pkg.make_package(self.app, self.stage, "1.0.0", self.root / "b")
        self.assertEqual(a["sha256"], b["sha256"])

    def test_rejects_invalid_version(self):
        with self.assertRaises(pkg.PackageError):
            pkg.make_package(self.app, self.stage, "1.0", self.root / "x")

    def test_rejects_missing_component_file(self):
        (self.stage / "engine" / "example.dll").unlink()
        with self.assertRaisesRegex(pkg.PackageError, "missing from the package"):
            pkg.make_package(self.app, self.stage, "1.0.0", self.root / "x")

    def test_rejects_reserved_manifest_name_in_stage(self):
        (self.stage / "soundbar-app.json").write_text("{}", encoding="utf-8")
        with self.assertRaisesRegex(pkg.PackageError, "is reserved"):
            pkg.make_package(self.app, self.stage, "1.0.0", self.root / "x")

    def test_folder_name_must_match_id(self):
        other = self.root / "apps" / "sb.other"
        self.app.rename(other)
        with self.assertRaisesRegex(pkg.PackageError, "folder name"):
            pkg.make_package(other, self.stage, "1.0.0", self.root / "x")

    def test_repo_app_folders_are_packable(self):
        """Build the shipped app recipes, using the same stage contents as the release workflow."""
        folders = sorted(p for p in REPO_APPS.iterdir() if p.is_dir()) if REPO_APPS.is_dir() else []
        self.assertTrue(folders, "no app folder under apps/")
        for app_dir in folders:
            with self.subTest(app=app_dir.name):
                src = pkg.load_source(app_dir)
                stage = self.root / "repo-stage" / app_dir.name
                if (app_dir / "feature-pack").is_file():
                    ref = stage / src["components"]["ui"]["entry"]
                    ref.parent.mkdir(parents=True, exist_ok=True)
                    ref.write_text("export default {};\n", encoding="utf-8")
                if (setup := app_dir / "prepare.py").is_file():
                    subprocess.run([sys.executable, str(setup), str(stage)], check=True, capture_output=True)
                changelog = (app_dir / "CHANGELOG.md").read_text(encoding="utf-8")
                version = re.search(r"^## (\S+)", changelog, re.M).group(1)
                out = self.root / "repo-dist" / app_dir.name
                res = pkg.make_package(app_dir, stage, version, out)
                manifest = json.loads((out / "soundbar-app.json").read_text(encoding="utf-8"))
                self.assertEqual(manifest["id"], app_dir.name)
                self.assertEqual(manifest["provides"]["features"], src["features"])
                self.assertIn("README.md", [f["path"] for f in manifest["files"]])
                self.assertGreater(res["size"], 0)
                with zipfile.ZipFile(out / res["package"]) as package:
                    for entry in manifest["files"]:
                        digest = hashlib.sha256(package.read(entry["path"])).hexdigest()
                        self.assertEqual(digest, entry["sha256"])
                    if "lang" in src["components"]:
                        index = json.loads(package.read("lang/languages.json"))
                        self.assertEqual(len(index["languages"]), 30)
                        for item in index["languages"]:
                            locale = json.loads(package.read(f"lang/{item['code']}.json"))
                            self.assertEqual(locale["language"], item["code"])
                            self.assertIn("ui.signal.input", locale["strings"])
                            self.assertIn("param.strip[].eq.ch[].cell[].type", locale["strings"])
                            for shipped in folders:
                                key = "app." + shipped.name
                                self.assertIn(key, locale["strings"])
                                self.assertIn(key + ".summary", locale["strings"])


class CatalogTests(unittest.TestCase):
    CATEGORIES = {"tools": "Tools", "voice": "Voice"}

    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory()
        self.root = Path(self._tmp.name)
        self.records = self.root / "records"
        self.records.mkdir()
        self.app, self.stage = make_app(self.root)

    def tearDown(self):
        self._tmp.cleanup()

    def release(self, version: str, prerelease: bool = False, **sb) -> Path:
        out = self.root / f"dist-{version}"
        pkg.make_package(self.app, self.stage, version, out)
        return publish(self.records, out, "sb.example", version, prerelease, **sb)

    def build(self, previous: int = 41, keep: int = 5) -> dict:
        return cat.build_catalog(cat.read_records(self.records), source="Kuschel-code/SoundBar",
                                 categories=self.CATEGORIES, preinstalled={"sb.example"},
                                 previous_sequence=previous, keep=keep, generated="2026-12-05T14:02:11Z")

    def test_catalog_orders_versions_and_takes_metadata_from_newest_stable(self):
        self.release("1.0.0")
        self.release("1.1.0-beta.1", prerelease=True)
        self.release("1.0.1")
        c = self.build()
        self.assertEqual(c["sequence"], 42)
        app = c["apps"][0]
        self.assertEqual([v["version"] for v in app["versions"]], ["1.1.0-beta.1", "1.0.1", "1.0.0"])
        self.assertTrue(app["preinstalled"])
        self.assertEqual(app["icon_url"],
                         "https://github.com/Kuschel-code/SoundBar/releases/download/app-sb.example-v1.0.1/icon.svg")
        v = app["versions"][1]
        self.assertEqual(v["package"]["url"], "https://github.com/Kuschel-code/SoundBar/releases/download/"
                                              "app-sb.example-v1.0.1/sb.example-1.0.1.sbapp")
        manifest = (self.records / "app-sb.example-v1.0.1" / "soundbar-app.json").read_bytes()
        self.assertEqual(v["manifest_sha256"], hashlib.sha256(manifest).hexdigest())
        self.assertEqual(v["changelog"], "Changes in 1.0.1.")

    def test_keep_limits_versions(self):
        for ver in ("1.0.0", "1.0.1", "1.0.2"):
            self.release(ver)
        self.assertEqual([v["version"] for v in self.build(keep=2)["apps"][0]["versions"]], ["1.0.2", "1.0.1"])

    def test_tag_must_match_manifest(self):
        self.release("1.0.0", tag="app-sb.example-v9.9.9")
        with self.assertRaisesRegex(cat.CatalogError, "does not match"):
            self.build()

    def test_duplicate_version_is_rejected(self):
        self.release("1.0.0")
        self.release("1.0.0", folder="copy")
        with self.assertRaisesRegex(cat.CatalogError, "published twice"):
            self.build()

    def test_missing_checksum_file_is_rejected(self):
        rec = self.release("1.0.0")
        (rec / "sb.example-1.0.0.sbapp.sha256").unlink()
        with self.assertRaisesRegex(cat.CatalogError, "sha256 is missing"):
            self.build()

    def test_semver_precedence(self):
        chain = ["1.0.0-alpha", "1.0.0-alpha.1", "1.0.0-alpha.beta", "1.0.0-beta", "1.0.0-beta.2",
                 "1.0.0-beta.11", "1.0.0-rc.1", "1.0.0", "1.0.1", "1.10.0", "2.0.0-alpha.1", "2.0.0"]
        self.assertEqual(sorted(reversed(chain), key=cat.semver_key), chain)


if __name__ == "__main__":
    unittest.main()
