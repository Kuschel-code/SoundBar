#!/usr/bin/env python3
"""Creates the test data for the C++ tests (reproducible, with a fixed TEST key).

  python3 tests/data/make_vectors.py          rewrite the files in tests/data/
  python3 tests/data/make_vectors.py --check  only compare (CI), exit 1 on differences

test.key is a deliberately published test key – never use it for real releases.
Needs pynacl (pip install pynacl).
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

SEED = hashlib.sha256(b"soundbar-test-key").digest()
KEY_ID = b"SOUNDBR1"
STAMP = "2026-12-05T12:00:00Z"
REPO = "Kuschel-code/SoundBar"
GENERATED = ["test.pub", "test.key", "hello.txt", "hello.txt.minisig", "hello-legacy.txt.minisig",
             "catalog.json", "catalog.json.minisig", "catalog-badseq.json.minisig",
             "release-manifest-2.0.0.json", "release-manifest-2.0.1.json", "release-manifest-2.0.1.json.minisig",
             "github-releases.json"]


def pkg(app_id: str, version: str, payload: bytes) -> dict:
    tag = f"app-{app_id}-v{version}"
    return {"url": f"https://github.com/{REPO}/releases/download/{tag}/{app_id}-{version}.sbapp",
            "size": len(payload), "sha256": hashlib.sha256(payload).hexdigest()}


def version(app_id: str, v: str, requires: str, depends=(), module_abi: int = 0, prerelease: bool = False) -> dict:
    payload = f"{app_id} {v}".encode()
    return {"version": v, "released": STAMP, "prerelease": prerelease,
            "requires": {"soundbar": requires, "module_abi": module_abi, "control_protocol": 1,
                         "platform": "windows-x64"},
            "depends": list(depends), "permissions": [], "package": pkg(app_id, v, payload),
            "manifest_sha256": hashlib.sha256(b"manifest " + payload).hexdigest(), "changelog": f"Version {v}"}


def app(app_id: str, name: str, versions: list[dict], preinstalled: bool = False) -> dict:
    return {"id": app_id, "name": name, "summary": f"Test app {name}", "category": "tools",
            "publisher": "SoundBar", "preinstalled": preinstalled, "icon_url": None, "versions": versions}


def catalog() -> dict:
    return {
        "format": 1, "sequence": 7, "generated": STAMP, "source": REPO, "categories": {"tools": "Tools"},
        "apps": [
            app("sb.macro-buttons", "Macro Buttons", [version("sb.macro-buttons", "1.2.0", ">=2.0.0 <3.0.0")], True),
            app("sb.soundboard", "Soundboard", [
                version("sb.soundboard", "1.1.0-beta.1", ">=2.0.0 <3.0.0", ["sb.macro-buttons"], 1, True),
                version("sb.soundboard", "1.0.0", ">=2.0.0 <3.0.0", ["sb.macro-buttons"], 1),
                version("sb.soundboard", "0.9.0", ">=1.0.0 <2.0.0", ["sb.macro-buttons"], 1),
            ]),
            app("sb.vst3-host", "VST3 Plugins", [version("sb.vst3-host", "1.0.0", ">=2.1.0 <3.0.0", [], 1)]),
            app("sb.cycle-a", "Cycle A", [version("sb.cycle-a", "1.0.0", ">=2.0.0", ["sb.cycle-b"])]),
            app("sb.cycle-b", "Cycle B", [version("sb.cycle-b", "1.0.0", ">=2.0.0", ["sb.cycle-a"])]),
        ],
    }


def github_releases() -> list[dict]:
    def rel(tag: str, prerelease: bool = False, draft: bool = False, manifest: bool = True) -> dict:
        names = ["release-manifest.json", "release-manifest.json.minisig", "SHA256SUMS", "SHA256SUMS.minisig"]
        if not manifest:
            names = ["SoundBar-Setup.exe"]
        base = f"https://github.com/{REPO}/releases/download/{tag}/"
        return {"tag_name": tag, "prerelease": prerelease, "draft": draft,
                "assets": [{"name": n, "browser_download_url": base + n} for n in names]}
    return [
        rel("v2.2.0", draft=True),
        rel("v2.1.0-nightly.20261205", prerelease=True),
        rel("v2.1.0-beta.1", prerelease=True),
        rel("catalog", prerelease=True),
        rel("app-sb.soundboard-v1.0.0"),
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
    v200 = tree("v200", {"bin/sbtool.exe": b"MZ-2.0.0", "version.json": b"{}\n",
                         "sdk/include/soundbar/sb_module.h": b"/* abi 1 */\n", "docs/old.txt": b"old\n"})
    v201 = tree("v201", {"bin/sbtool.exe": b"MZ-2.0.1", "version.json": b"{}\n",
                         "sdk/include/soundbar/sb_module.h": b"/* abi 1 */\n", "docs/new.txt": b"new\n"})
    make_release.build_release("2.0.0", v200, tmp / "r200", driver_version="2.0.0.1", released=STAMP)
    make_release.build_release("2.0.1", v201, tmp / "r201", previous=tmp / "r200" / make_release.MANIFEST,
                               driver_version="2.0.0.1", released=STAMP)
    shutil.copyfile(tmp / "r200" / make_release.MANIFEST, out / "release-manifest-2.0.0.json")
    shutil.copyfile(tmp / "r201" / make_release.MANIFEST, out / "release-manifest-2.0.1.json")


def generate(out: Path) -> None:
    kp = ms.generate(seed=SEED, key_id=KEY_ID)
    (out / "test.pub").write_text(ms.public_key_text(kp), encoding="utf-8")
    (out / "test.key").write_text(ms.secret_key_text(kp, salt=bytes(32)), encoding="utf-8")
    hello = b"SoundBar test data\n"
    (out / "hello.txt").write_bytes(hello)
    (out / "hello.txt.minisig").write_text(ms.sign(kp, hello, "timestamp:1764936000\tfile:hello.txt\thashed"),
                                           encoding="utf-8")
    (out / "hello-legacy.txt.minisig").write_text(ms.sign(kp, hello, "legacy", prehashed=False), encoding="utf-8")
    cat = (json.dumps(catalog(), indent=2, ensure_ascii=False) + "\n").encode("utf-8")
    (out / "catalog.json").write_bytes(cat)
    (out / "catalog.json.minisig").write_text(ms.sign(kp, cat, "soundbar-catalog sequence=7"), encoding="utf-8")
    (out / "catalog-badseq.json.minisig").write_text(ms.sign(kp, cat, "soundbar-catalog sequence=8"),
                                                     encoding="utf-8")
    with tempfile.TemporaryDirectory() as tmp:
        write_release(out, Path(tmp))
    m201 = (out / "release-manifest-2.0.1.json").read_bytes()
    (out / "release-manifest-2.0.1.json.minisig").write_text(
        ms.sign(kp, m201, "soundbar-release version=2.0.1 file=release-manifest.json"), encoding="utf-8")
    (out / "github-releases.json").write_text(json.dumps(github_releases(), indent=2) + "\n", encoding="utf-8")


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description="Create the test data for the C++ core")
    ap.add_argument("--check", action="store_true")
    args = ap.parse_args(argv)
    if not args.check:
        generate(HERE)
        print(f"{len(GENERATED)} files written to {HERE}")
        return 0
    with tempfile.TemporaryDirectory() as tmp:
        generate(Path(tmp))
        stale = [n for n in GENERATED
                 if not (HERE / n).exists() or (HERE / n).read_bytes() != (Path(tmp) / n).read_bytes()]
    if stale:
        print("Out of date (run python3 tests/data/make_vectors.py): " + ", ".join(stale), file=sys.stderr)
        return 1
    print("Test data up to date.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
