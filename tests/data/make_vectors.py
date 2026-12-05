#!/usr/bin/env python3
"""Erzeugt die Testdaten für die C++-Tests (reproduzierbar, mit einem festen TEST-Schlüssel).

  python3 tests/data/make_vectors.py          Dateien in tests/data/ neu schreiben
  python3 tests/data/make_vectors.py --check  nur vergleichen (CI), Exit 1 bei Abweichung

test.key ist ein absichtlich veröffentlichter Testschlüssel – niemals für echte Releases verwenden.
Braucht pynacl (pip install pynacl).
"""

from __future__ import annotations

import argparse
import hashlib
import json
import shutil
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent.parent
sys.path.insert(0, str(ROOT / "tools" / "release"))
import make_release  # noqa: E402
import minisign_py as ms  # noqa: E402

SEED = hashlib.sha256(b"klangwerk-testschluessel").digest()
KEY_ID = b"KLANGWK1"
STAMP = "2026-12-05T12:00:00Z"
REPO = "Kuschel-code/KlangWerk"
GENERATED = ["test.pub", "test.key", "hello.txt", "hello.txt.minisig", "hello-legacy.txt.minisig",
             "catalog.json", "catalog.json.minisig", "catalog-badseq.json.minisig",
             "release-manifest-2.0.0.json", "release-manifest-2.0.1.json", "release-manifest-2.0.1.json.minisig",
             "github-releases.json"]


def pkg(app_id: str, version: str, payload: bytes) -> dict:
    tag = f"app-{app_id}-v{version}"
    return {"url": f"https://github.com/{REPO}/releases/download/{tag}/{app_id}-{version}.kwapp",
            "size": len(payload), "sha256": hashlib.sha256(payload).hexdigest()}


def version(app_id: str, v: str, requires: str, depends=(), module_abi: int = 0, prerelease: bool = False) -> dict:
    payload = f"{app_id} {v}".encode()
    return {"version": v, "released": STAMP, "prerelease": prerelease,
            "requires": {"klangwerk": requires, "module_abi": module_abi, "control_protocol": 1,
                         "platform": "windows-x64"},
            "depends": list(depends), "permissions": [], "package": pkg(app_id, v, payload),
            "manifest_sha256": hashlib.sha256(b"manifest " + payload).hexdigest(), "changelog": f"Version {v}"}


def app(app_id: str, name: str, versions: list[dict], preinstalled: bool = False) -> dict:
    return {"id": app_id, "name": name, "summary": f"Test-App {name}", "category": "tools",
            "publisher": "KlangWerk", "preinstalled": preinstalled, "icon_url": None, "versions": versions}


def catalog() -> dict:
    return {
        "format": 1, "sequence": 7, "generated": STAMP, "source": REPO, "categories": {"tools": "Werkzeuge"},
        "apps": [
            app("kw.macro-buttons", "Macro-Buttons", [version("kw.macro-buttons", "1.2.0", ">=2.0.0 <3.0.0")], True),
            app("kw.soundboard", "Soundboard", [
                version("kw.soundboard", "1.1.0-beta.1", ">=2.0.0 <3.0.0", ["kw.macro-buttons"], 1, True),
                version("kw.soundboard", "1.0.0", ">=2.0.0 <3.0.0", ["kw.macro-buttons"], 1),
                version("kw.soundboard", "0.9.0", ">=1.0.0 <2.0.0", ["kw.macro-buttons"], 1),
            ]),
            app("kw.vst3-host", "VST3-Plugins", [version("kw.vst3-host", "1.0.0", ">=2.1.0 <3.0.0", [], 1)]),
            app("kw.kreis-a", "Kreis A", [version("kw.kreis-a", "1.0.0", ">=2.0.0", ["kw.kreis-b"])]),
            app("kw.kreis-b", "Kreis B", [version("kw.kreis-b", "1.0.0", ">=2.0.0", ["kw.kreis-a"])]),
        ],
    }


def github_releases() -> list[dict]:
    def rel(tag: str, prerelease: bool = False, draft: bool = False, manifest: bool = True) -> dict:
        names = ["release-manifest.json", "release-manifest.json.minisig", "SHA256SUMS", "SHA256SUMS.minisig"]
        if not manifest:
            names = ["KlangWerk-Setup.exe"]
        base = f"https://github.com/{REPO}/releases/download/{tag}/"
        return {"tag_name": tag, "prerelease": prerelease, "draft": draft,
                "assets": [{"name": n, "browser_download_url": base + n} for n in names]}
    return [
        rel("v2.2.0", draft=True),
        rel("v2.1.0-nightly.20261205", prerelease=True),
        rel("v2.1.0-beta.1", prerelease=True),
        rel("catalog", prerelease=True),
        rel("app-kw.soundboard-v1.0.0"),
        rel("v2.0.1"),
        rel("v2.0.0"),
        rel("v1.9.0", manifest=False),
    ]


def write_release(out: Path, tmp: Path) -> None:
    def tree(name: str, files: dict[str, bytes]) -> Path:
        root = tmp / name
        for rel_path, data in files.items():
            p = root / rel_path
            p.parent.mkdir(parents=True, exist_ok=True)
            p.write_bytes(data)
        return root
    v200 = tree("v200", {"bin/kwtool.exe": b"MZ-2.0.0", "version.json": b"{}\n",
                         "sdk/include/klangwerk/kw_module.h": b"/* abi 1 */\n", "docs/alt.txt": b"alt\n"})
    v201 = tree("v201", {"bin/kwtool.exe": b"MZ-2.0.1", "version.json": b"{}\n",
                         "sdk/include/klangwerk/kw_module.h": b"/* abi 1 */\n", "docs/neu.txt": b"neu\n"})
    make_release.build_release("2.0.0", v200, tmp / "r200", driver_version="2.0.0.1", released=STAMP)
    make_release.build_release("2.0.1", v201, tmp / "r201", previous=tmp / "r200" / make_release.MANIFEST,
                               driver_version="2.0.0.1", released=STAMP)
    shutil.copyfile(tmp / "r200" / make_release.MANIFEST, out / "release-manifest-2.0.0.json")
    shutil.copyfile(tmp / "r201" / make_release.MANIFEST, out / "release-manifest-2.0.1.json")


def generate(out: Path) -> None:
    kp = ms.generate(seed=SEED, key_id=KEY_ID)
    (out / "test.pub").write_text(ms.public_key_text(kp), encoding="utf-8")
    (out / "test.key").write_text(ms.secret_key_text(kp, salt=bytes(32)), encoding="utf-8")
    hello = b"KlangWerk Testdaten\n"
    (out / "hello.txt").write_bytes(hello)
    (out / "hello.txt.minisig").write_text(ms.sign(kp, hello, "timestamp:1764936000\tfile:hello.txt\thashed"),
                                           encoding="utf-8")
    (out / "hello-legacy.txt.minisig").write_text(ms.sign(kp, hello, "legacy", prehashed=False), encoding="utf-8")
    cat = (json.dumps(catalog(), indent=2, ensure_ascii=False) + "\n").encode("utf-8")
    (out / "catalog.json").write_bytes(cat)
    (out / "catalog.json.minisig").write_text(ms.sign(kp, cat, "klangwerk-catalog sequence=7"), encoding="utf-8")
    (out / "catalog-badseq.json.minisig").write_text(ms.sign(kp, cat, "klangwerk-catalog sequence=8"),
                                                     encoding="utf-8")
    with tempfile.TemporaryDirectory() as tmp:
        write_release(out, Path(tmp))
    m201 = (out / "release-manifest-2.0.1.json").read_bytes()
    (out / "release-manifest-2.0.1.json.minisig").write_text(
        ms.sign(kp, m201, "klangwerk-release version=2.0.1 file=release-manifest.json"), encoding="utf-8")
    (out / "github-releases.json").write_text(json.dumps(github_releases(), indent=2) + "\n", encoding="utf-8")


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description="Testdaten für den C++-Kern erzeugen")
    ap.add_argument("--check", action="store_true")
    args = ap.parse_args(argv)
    if not args.check:
        generate(HERE)
        print(f"{len(GENERATED)} Dateien in {HERE} geschrieben")
        return 0
    with tempfile.TemporaryDirectory() as tmp:
        generate(Path(tmp))
        stale = [n for n in GENERATED
                 if not (HERE / n).exists() or (HERE / n).read_bytes() != (Path(tmp) / n).read_bytes()]
    if stale:
        print("Veraltet (python3 tests/data/make_vectors.py ausführen): " + ", ".join(stale), file=sys.stderr)
        return 1
    print("Testdaten aktuell.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
