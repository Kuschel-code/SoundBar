#!/usr/bin/env python3
"""Builds a SoundBar app package (.sbapp) from apps/<id>/app.toml and the built files.

  python3 tools/release/make_app_package.py --app apps/sb.voice-tools \
      --stage build/app-stage/sb.voice-tools --version 1.0.0 --out dist

Writes to --out:
  <id>-<version>.sbapp          ZIP, reproducible (sorted entries, fixed timestamps)
  <id>-<version>.sbapp.sha256   checksum of the package ("<hex>  <file>")
  soundbar-app.json             manifest, identical to the one inside the package

Format: docs/apps.md, sections 3 and 4. Standard library only (Python ≥ 3.11).
"""

from __future__ import annotations

import argparse
import hashlib
import json
import re
import sys
import tomllib
import zipfile
from pathlib import Path

MANIFEST = "soundbar-app.json"
ID_RE = re.compile(r"^[a-z0-9]+(\.[a-z0-9]+(-[a-z0-9]+)*)+$")
SEMVER_RE = re.compile(
    r"^(0|[1-9]\d*)\.(0|[1-9]\d*)\.(0|[1-9]\d*)"
    r"(?:-((?:0|[1-9]\d*|\d*[A-Za-z-][0-9A-Za-z-]*)(?:\.(?:0|[1-9]\d*|\d*[A-Za-z-][0-9A-Za-z-]*))*))?"
    r"(?:\+([0-9A-Za-z-]+(?:\.[0-9A-Za-z-]+)*))?$")
ROOT_FILES = ("README.md", "CHANGELOG.md", "icon.svg", "params.json", "features.json")
COMPONENT_FILE = {"engine": "module", "service": "exe", "ui": "entry", "lang": "dir"}
REQUIRED = ("id", "name", "summary", "category", "publisher", "permissions", "features", "requires", "components")
FIXED_TIME = (1980, 1, 1, 0, 0, 0)


class PackageError(Exception):
    pass


def sha256_bytes(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def load_source(app_dir: Path) -> dict:
    src_path = app_dir / "app.toml"
    if not src_path.is_file():
        raise PackageError(f"{src_path} is missing")
    src = tomllib.loads(src_path.read_text(encoding="utf-8"))
    missing = [k for k in REQUIRED if k not in src]
    if missing:
        raise PackageError(f"app.toml: missing fields: {', '.join(missing)}")
    if not ID_RE.match(src["id"]):
        raise PackageError(f"app.toml: invalid ID {src['id']!r}")
    if app_dir.name != src["id"]:
        raise PackageError(f"folder name {app_dir.name!r} does not match the ID {src['id']!r}")
    if not src["components"]:
        raise PackageError("app.toml: at least one component is required")
    for comp in src["components"]:
        if comp not in COMPONENT_FILE:
            raise PackageError(f"app.toml: unknown component {comp!r}")
    return src


def collect_files(app_dir: Path, stage: Path) -> list[tuple[str, Path]]:
    files: dict[str, Path] = {}
    if stage.exists():
        for p in sorted(stage.rglob("*")):
            if p.is_file():
                files[p.relative_to(stage).as_posix()] = p
    for name in ROOT_FILES:
        if name not in files and (app_dir / name).is_file():
            files[name] = app_dir / name
    if MANIFEST in files:
        raise PackageError(f"{MANIFEST} is reserved and must not be in the stage folder")
    for arc in files:
        if arc.startswith("/") or ".." in arc.split("/") or "\\" in arc:
            raise PackageError(f"invalid path {arc!r}")
    return sorted(files.items())


def build_manifest(src: dict, version: str, files: list[tuple[str, Path]]) -> dict:
    names = {arc for arc, _ in files}
    components: dict[str, dict | None] = {k: None for k in COMPONENT_FILE}
    for comp, spec in src["components"].items():
        ref = spec.get(COMPONENT_FILE[comp])
        if not ref:
            raise PackageError(f"component {comp}: field {COMPONENT_FILE[comp]} is missing")
        if comp == "lang":
            if not any(n.startswith(ref.rstrip("/") + "/") and n.endswith(".json") for n in names):
                raise PackageError(f"component {comp}: folder {ref} has no .json files in the package")
        elif ref not in names:
            raise PackageError(f"component {comp}: file {ref} is missing from the package")
        components[comp] = dict(spec)
    provides: dict[str, object] = {"features": list(src["features"])}
    if "params.json" in names:
        provides["params"] = "params.json"
    if "features.json" in names:
        provides["feature_defs"] = "features.json"
    manifest = {
        "format": 1,
        "id": src["id"],
        "name": src["name"],
        "version": version,
        "summary": src["summary"],
        "publisher": src["publisher"],
        "category": src["category"],
        "icon": "icon.svg" if "icon.svg" in names else None,
        "license": src.get("license"),
        "homepage": src.get("homepage"),
        "requires": dict(src["requires"]),
        "depends": list(src.get("depends", [])),
        "provides": provides,
        "components": components,
        "permissions": list(src["permissions"]),
        "files": [{"path": arc, "size": p.stat().st_size, "sha256": sha256_file(p)} for arc, p in files],
    }
    return manifest


def manifest_bytes(manifest: dict) -> bytes:
    return (json.dumps(manifest, ensure_ascii=False, indent=2) + "\n").encode("utf-8")


def _zip_entry(name: str) -> zipfile.ZipInfo:
    info = zipfile.ZipInfo(name, date_time=FIXED_TIME)
    info.compress_type = zipfile.ZIP_DEFLATED
    info.external_attr = 0o644 << 16
    info.create_system = 0
    return info


def make_package(app_dir: Path, stage: Path, version: str, out: Path) -> dict:
    if not SEMVER_RE.match(version):
        raise PackageError(f"version {version!r} is not a SemVer version")
    src = load_source(app_dir)
    files = collect_files(app_dir, stage)
    manifest = build_manifest(src, version, files)
    mbytes = manifest_bytes(manifest)
    out.mkdir(parents=True, exist_ok=True)
    pkg_name = f"{src['id']}-{version}.sbapp"
    pkg = out / pkg_name
    with zipfile.ZipFile(pkg, "w") as z:
        z.writestr(_zip_entry(MANIFEST), mbytes)
        for arc, path in files:
            z.writestr(_zip_entry(arc), path.read_bytes())
    digest = sha256_file(pkg)
    (out / f"{pkg_name}.sha256").write_text(f"{digest}  {pkg_name}\n", encoding="utf-8")
    (out / MANIFEST).write_bytes(mbytes)
    return {"package": pkg_name, "size": pkg.stat().st_size, "sha256": digest,
            "manifest_sha256": sha256_bytes(mbytes), "files": len(files)}


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description="Build a SoundBar app package")
    ap.add_argument("--app", type=Path, required=True, help="app folder with app.toml")
    ap.add_argument("--stage", type=Path, required=True, help="folder with the built files")
    ap.add_argument("--version", required=True)
    ap.add_argument("--out", type=Path, required=True)
    args = ap.parse_args(argv)
    try:
        result = make_package(args.app, args.stage, args.version, args.out)
    except PackageError as e:
        print(f"ERROR: {e}", file=sys.stderr)
        return 1
    print(json.dumps(result, ensure_ascii=False))
    return 0


if __name__ == "__main__":
    sys.exit(main())
