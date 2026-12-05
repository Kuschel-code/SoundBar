#!/usr/bin/env python3
"""Builds the SoundBar release files from the folder with the installed files.

  python3 tools/release/make_release.py --version 1.0.0-alpha.1 --app-dir dist/app --out dist/release \\
      [--previous previous/release-manifest.json] [--driver-version 1.0.0.1] [--released 2026-12-05T12:00:00Z]

Writes to --out:
  SoundBar-<v>-win-x64.zip                 full package (reproducible: sorted, fixed timestamps)
  SoundBar-<old>-to-<v>-win-x64.zip        delta with changed and new files (only with --previous)
  release-manifest.json                    version, channel, every file with size and SHA-256, packages
  SHA256SUMS                               checksums of all release files ("<hex>  <name>")

CI then signs release-manifest.json and SHA256SUMS with minisign (*.minisig).
The updater (core/include/sb/update.hpp) reads exactly this format.
Standard library only (Python ≥ 3.11).
"""

from __future__ import annotations

import argparse
import json
import shutil
import sys
import zipfile
from datetime import datetime, timezone
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from make_app_package import SEMVER_RE, _zip_entry, sha256_file  # noqa: E402
from make_catalog import semver_key  # noqa: E402

PRODUCT = "SoundBar"
PLATFORM = "windows-x64"
ZIP_PLATFORM = "win-x64"
MANIFEST = "release-manifest.json"
SUMS = "SHA256SUMS"
MIN_UPDATER = "1.0.0-alpha.1"   # oldest updater that understands this format


class ReleaseError(Exception):
    pass


def channel_of(version: str) -> str:
    m = SEMVER_RE.match(version)
    if not m:
        raise ReleaseError(f"version {version!r} is not a SemVer version")
    pre = m.group(4)
    if not pre:
        return "stable"
    return "nightly" if pre.split(".")[0] == "nightly" else "beta"


def collect(app_dir: Path) -> list[tuple[str, Path]]:
    if not app_dir.is_dir():
        raise ReleaseError(f"{app_dir} is not a folder")
    files = []
    for p in sorted(app_dir.rglob("*")):
        if p.is_symlink():
            raise ReleaseError(f"symbolic links are not allowed: {p}")
        if p.is_file():
            files.append((p.relative_to(app_dir).as_posix(), p))
    if not files:
        raise ReleaseError(f"{app_dir} is empty")
    return files


def write_zip(path: Path, files: list[tuple[str, Path]]) -> dict:
    with zipfile.ZipFile(path, "w") as z:
        for arc, src in files:
            z.writestr(_zip_entry(arc), src.read_bytes())
    return {"name": path.name, "size": path.stat().st_size, "sha256": sha256_file(path)}


def load_previous(path: Path, version: str) -> dict:
    prev = json.loads(path.read_text(encoding="utf-8"))
    if prev.get("product") != PRODUCT or prev.get("format") != 1:
        raise ReleaseError(f"{path} is not a SoundBar release manifest")
    pv = prev.get("version", "")
    if not SEMVER_RE.match(pv):
        raise ReleaseError(f"{path}: invalid version {pv!r}")
    if semver_key(pv) >= semver_key(version):
        raise ReleaseError(f"previous version {pv} is not older than {version}")
    return prev


def build_release(version: str, app_dir: Path, out: Path, previous: Path | None = None,
                  driver_version: str | None = None, released: str | None = None,
                  extra: list[Path] | None = None) -> dict:
    if not SEMVER_RE.match(version):
        raise ReleaseError(f"version {version!r} is not a SemVer version")
    files = collect(app_dir)
    out.mkdir(parents=True, exist_ok=True)
    entries = [{"path": arc, "size": p.stat().st_size, "sha256": sha256_file(p)} for arc, p in files]
    full = write_zip(out / f"{PRODUCT}-{version}-{ZIP_PLATFORM}.zip", files)
    deltas = []
    if previous is not None:
        prev = load_previous(previous, version)
        old = {f["path"]: f["sha256"] for f in prev.get("files", [])}
        sha = {e["path"]: e["sha256"] for e in entries}
        changed = [(arc, p) for arc, p in files if old.get(arc) != sha[arc]]
        removed = sorted(set(old) - set(sha))
        if changed or removed:
            ref = write_zip(out / f"{PRODUCT}-{prev['version']}-to-{version}-{ZIP_PLATFORM}.zip", changed)
            ref.update({"from": prev["version"], "files": [arc for arc, _ in changed], "removed": removed})
            deltas.append(ref)
    manifest = {
        "format": 1,
        "product": PRODUCT,
        "version": version,
        "channel": channel_of(version),
        "released": released or datetime.now(timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
        "platform": PLATFORM,
        "min_updater": MIN_UPDATER,
        "driver": {"version": driver_version} if driver_version else None,
        "files": entries,
        "packages": {"full": full, "delta": deltas},
    }
    (out / MANIFEST).write_text(json.dumps(manifest, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    extra_names = []
    for e in extra or []:
        if not e.is_file():
            raise ReleaseError(f"{e} is missing")
        if e.resolve().parent != out.resolve():
            shutil.copyfile(e, out / e.name)
        extra_names.append(e.name)
    names = sorted([full["name"], MANIFEST] + [d["name"] for d in deltas] + extra_names)
    (out / SUMS).write_text("".join(f"{sha256_file(out / n)}  {n}\n" for n in names), encoding="utf-8")
    return {"version": version, "channel": manifest["channel"], "files": len(entries),
            "full": full["name"], "deltas": [d["name"] for d in deltas]}


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description="Build the SoundBar release files")
    ap.add_argument("--version", required=True)
    ap.add_argument("--app-dir", type=Path, required=True, help="folder with the installed files")
    ap.add_argument("--out", type=Path, required=True)
    ap.add_argument("--previous", type=Path, help="release-manifest.json of the previous version (for the delta)")
    ap.add_argument("--driver-version", help="driver version in this release")
    ap.add_argument("--released", help="timestamp (ISO 8601, UTC); default: now")
    ap.add_argument("--extra", type=Path, action="append", default=[], help="additional release file (installer), listed in SHA256SUMS")
    args = ap.parse_args(argv)
    try:
        result = build_release(args.version, args.app_dir, args.out, args.previous,
                               args.driver_version, args.released, args.extra)
    except (ReleaseError, OSError, json.JSONDecodeError) as e:
        print(f"ERROR: {e}", file=sys.stderr)
        return 1
    print(json.dumps(result, ensure_ascii=False))
    return 0


if __name__ == "__main__":
    sys.exit(main())
