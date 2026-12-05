"""Tests for make_release.py (full package, delta, manifest, checksums).

Run:  python3 -m unittest discover -s tools/release -p "test_*.py"
"""

from __future__ import annotations

import hashlib
import json
import sys
import tempfile
import unittest
import zipfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import make_release as rel  # noqa: E402

STAMP = "2026-12-05T12:00:00Z"


def write(root: Path, files: dict[str, bytes]) -> Path:
    for name, data in files.items():
        p = root / name
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_bytes(data)
    return root


class ReleaseTests(unittest.TestCase):
    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory()
        self.root = Path(self._tmp.name)
        self.v1 = write(self.root / "v1", {"bin/sbtool.exe": b"MZ1", "version.json": b"{}", "sdk/a.h": b"old"})
        self.v2 = write(self.root / "v2", {"bin/sbtool.exe": b"MZ2", "version.json": b"{}", "sdk/b.h": b"new"})

    def tearDown(self):
        self._tmp.cleanup()

    def build(self, app: Path, version: str, out: str, previous: Path | None = None) -> dict:
        rel.build_release(version, app, self.root / out, previous, driver_version="2.0.0.1", released=STAMP)
        return json.loads((self.root / out / rel.MANIFEST).read_text(encoding="utf-8"))

    def test_full_release(self):
        m = self.build(self.v1, "2.0.0-alpha.1", "out1")
        self.assertEqual(m["product"], "SoundBar")
        self.assertEqual(m["channel"], "beta")
        self.assertEqual(m["driver"], {"version": "2.0.0.1"})
        self.assertEqual([f["path"] for f in m["files"]], ["bin/sbtool.exe", "sdk/a.h", "version.json"])
        self.assertEqual(m["files"][0]["sha256"], hashlib.sha256(b"MZ1").hexdigest())
        full = self.root / "out1" / m["packages"]["full"]["name"]
        self.assertEqual(full.name, "SoundBar-2.0.0-alpha.1-win-x64.zip")
        with zipfile.ZipFile(full) as z:
            self.assertEqual(z.read("bin/sbtool.exe"), b"MZ1")
        self.assertEqual(m["packages"]["delta"], [])
        sums = (self.root / "out1" / rel.SUMS).read_text(encoding="utf-8").splitlines()
        self.assertEqual([ln.split("  ")[1] for ln in sums], sorted([full.name, rel.MANIFEST]))
        for ln in sums:
            digest, name = ln.split("  ")
            self.assertEqual(hashlib.sha256((self.root / "out1" / name).read_bytes()).hexdigest(), digest)

    def test_reproducible(self):
        self.build(self.v1, "2.0.0", "a")
        self.build(self.v1, "2.0.0", "b")
        for name in ("SoundBar-2.0.0-win-x64.zip", rel.MANIFEST, rel.SUMS):
            self.assertEqual((self.root / "a" / name).read_bytes(), (self.root / "b" / name).read_bytes(), name)

    def test_delta_contains_changed_and_new_files(self):
        self.build(self.v1, "2.0.0", "old")
        m = self.build(self.v2, "2.0.1", "new", previous=self.root / "old" / rel.MANIFEST)
        self.assertEqual(m["channel"], "stable")
        (delta,) = m["packages"]["delta"]
        self.assertEqual(delta["from"], "2.0.0")
        self.assertEqual(delta["files"], ["bin/sbtool.exe", "sdk/b.h"])
        self.assertEqual(delta["removed"], ["sdk/a.h"])
        with zipfile.ZipFile(self.root / "new" / delta["name"]) as z:
            self.assertEqual(sorted(z.namelist()), ["bin/sbtool.exe", "sdk/b.h"])

    def test_no_delta_without_changes(self):
        self.build(self.v1, "2.0.0", "old")
        m = self.build(self.v1, "2.0.1", "same", previous=self.root / "old" / rel.MANIFEST)
        self.assertEqual(m["packages"]["delta"], [])

    def test_previous_must_be_older(self):
        self.build(self.v1, "2.1.0", "old")
        with self.assertRaisesRegex(rel.ReleaseError, "not older"):
            self.build(self.v2, "2.0.1", "new", previous=self.root / "old" / rel.MANIFEST)

    def test_channels_and_invalid_version(self):
        self.assertEqual(rel.channel_of("2.0.0"), "stable")
        self.assertEqual(rel.channel_of("2.1.0-rc.1"), "beta")
        self.assertEqual(rel.channel_of("2.1.0-nightly.20261205"), "nightly")
        with self.assertRaises(rel.ReleaseError):
            rel.build_release("2.0", self.v1, self.root / "x")


if __name__ == "__main__":
    unittest.main()


class ExtraFiles(unittest.TestCase):
    def test_installer_is_listed_in_sums(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            app = write(root / "app", {"bin/soundbar.exe": b"MZ"})
            setup = root / "SoundBar-Setup-1.0.0.exe"
            setup.write_bytes(b"MZsetup")
            rel.build_release("1.0.0", app, root / "out", released="2026-12-05T12:00:00Z", extra=[setup])
            sums = (root / "out" / "SHA256SUMS").read_text(encoding="utf-8")
            self.assertIn("SoundBar-Setup-1.0.0.exe", sums)
            self.assertTrue((root / "out" / "SoundBar-Setup-1.0.0.exe").is_file())
            with self.assertRaises(rel.ReleaseError):
                rel.build_release("1.0.1", app, root / "out2", extra=[root / "missing.exe"])

