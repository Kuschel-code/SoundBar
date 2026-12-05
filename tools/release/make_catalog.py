#!/usr/bin/env python3
"""Baut den App-Katalog (catalog.json) aus den veröffentlichten App-Releases.

  python3 tools/release/make_catalog.py --records records --source Kuschel-code/KlangWerk \
      --apps-model model/apps.toml --previous catalog-alt.json --out catalog.json

--records enthält je App-Release einen Unterordner (Name = Tag, z. B. app-kw.voice-tools-v1.0.0):
  release.json              `gh release view <tag> --json tagName,publishedAt,isPrerelease,body,assets`
  klangwerk-app.json        Manifest aus dem Release
  <id>-<version>.kwapp.sha256

Die Ausgabe wird danach in der CI mit minisign signiert (catalog.json.minisig).
Format: docs/apps.md, Abschnitt 5. Nur Standardbibliothek (Python ≥ 3.11).
"""

from __future__ import annotations

import argparse
import hashlib
import json
import re
import sys
import tomllib
from datetime import datetime, timezone
from pathlib import Path

TAG_RE = re.compile(r"^app-(?P<id>.+)-v(?P<version>\d+\.\d+\.\d+(?:[-+].*)?)$")
HEX64 = re.compile(r"^[0-9a-f]{64}$")


class CatalogError(Exception):
    pass


# ─── SemVer (Vorrang nach semver.org §11) ──────────────────────────────────

def semver_key(v: str):
    core, _, pre = v.split("+", 1)[0].partition("-")
    major, minor, patch = (int(x) for x in core.split("."))
    if not pre:
        return (major, minor, patch, 1, ())
    ids = []
    for part in pre.split("."):
        ids.append((0, int(part), "") if part.isdigit() else (1, 0, part))
    return (major, minor, patch, 0, tuple(ids))


# ─── Einlesen ──────────────────────────────────────────────────────────────

def read_record(folder: Path) -> dict:
    rel_path, man_path = folder / "release.json", folder / "klangwerk-app.json"
    for p in (rel_path, man_path):
        if not p.is_file():
            raise CatalogError(f"{folder.name}: {p.name} fehlt")
    release = json.loads(rel_path.read_text(encoding="utf-8"))
    raw_manifest = man_path.read_bytes()
    manifest = json.loads(raw_manifest)
    tag = release.get("tagName", folder.name)
    m = TAG_RE.match(tag)
    if not m:
        raise CatalogError(f"{tag}: kein App-Tag (app-<id>-v<version>)")
    if (m["id"], m["version"]) != (manifest.get("id"), manifest.get("version")):
        raise CatalogError(f"{tag}: Tag passt nicht zum Manifest ({manifest.get('id')} {manifest.get('version')})")
    pkg_name = f"{manifest['id']}-{manifest['version']}.kwapp"
    sha_path = folder / f"{pkg_name}.sha256"
    if not sha_path.is_file():
        raise CatalogError(f"{tag}: {sha_path.name} fehlt")
    digest, _, listed = sha_path.read_text(encoding="utf-8").strip().partition("  ")
    if not HEX64.match(digest) or listed != pkg_name:
        raise CatalogError(f"{tag}: Prüfsummen-Datei ungültig")
    assets = {a.get("name"): a for a in release.get("assets", [])}
    if pkg_name not in assets:
        raise CatalogError(f"{tag}: Paket {pkg_name} fehlt in den Release-Assets")
    return {
        "tag": tag, "manifest": manifest, "manifest_sha256": hashlib.sha256(raw_manifest).hexdigest(),
        "package": pkg_name, "size": int(assets[pkg_name]["size"]), "sha256": digest,
        "released": release.get("publishedAt"), "prerelease": bool(release.get("isPrerelease")),
        "changelog": (release.get("body") or "").strip(), "has_icon": "icon.svg" in assets,
    }


def read_records(records_dir: Path) -> list[dict]:
    if not records_dir.is_dir():
        raise CatalogError(f"{records_dir} ist kein Ordner")
    return [read_record(d) for d in sorted(records_dir.iterdir()) if d.is_dir()]


# ─── Katalog bauen ─────────────────────────────────────────────────────────

def download_url(source: str, tag: str, asset: str) -> str:
    return f"https://github.com/{source}/releases/download/{tag}/{asset}"


def build_catalog(records: list[dict], *, source: str, categories: dict, preinstalled: set[str],
                  previous_sequence: int, keep: int, generated: str | None = None) -> dict:
    by_app: dict[str, list[dict]] = {}
    for r in records:
        by_app.setdefault(r["manifest"]["id"], []).append(r)
    apps = []
    for app_id in sorted(by_app):
        recs = sorted(by_app[app_id], key=lambda r: semver_key(r["manifest"]["version"]), reverse=True)
        seen: set[str] = set()
        for r in recs:
            v = r["manifest"]["version"]
            if v in seen:
                raise CatalogError(f"{app_id} {v} ist doppelt veröffentlicht")
            seen.add(v)
        newest_stable = next((r for r in recs if not r["prerelease"]), recs[0])
        meta = newest_stable["manifest"]
        if meta["category"] not in categories:
            raise CatalogError(f"{app_id}: unbekannte Kategorie {meta['category']!r}")
        entry = {
            "id": app_id, "name": meta["name"], "summary": meta["summary"], "category": meta["category"],
            "publisher": meta["publisher"], "preinstalled": app_id in preinstalled,
            "icon_url": download_url(source, newest_stable["tag"], "icon.svg") if newest_stable["has_icon"] else None,
            "versions": [],
        }
        for r in recs[:keep]:
            m = r["manifest"]
            entry["versions"].append({
                "version": m["version"], "released": r["released"], "prerelease": r["prerelease"],
                "requires": m["requires"], "depends": m.get("depends", []), "permissions": m["permissions"],
                "package": {"url": download_url(source, r["tag"], r["package"]), "size": r["size"], "sha256": r["sha256"]},
                "manifest_sha256": r["manifest_sha256"], "changelog": r["changelog"],
            })
        apps.append(entry)
    return {
        "format": 1,
        "sequence": previous_sequence + 1,
        "generated": generated or datetime.now(timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
        "source": source,
        "categories": categories,
        "apps": apps,
    }


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description="KlangWerk-App-Katalog bauen")
    ap.add_argument("--records", type=Path, required=True)
    ap.add_argument("--source", required=True, help="owner/repo")
    ap.add_argument("--apps-model", type=Path, default=Path(__file__).resolve().parents[2] / "model" / "apps.toml")
    ap.add_argument("--previous", type=Path, help="bisheriger catalog.json (für die Sequenznummer)")
    ap.add_argument("--keep", type=int, default=None, help="Versionen je App (Standard aus apps.toml)")
    ap.add_argument("--out", type=Path, required=True)
    args = ap.parse_args(argv)
    try:
        model = tomllib.loads(args.apps_model.read_text(encoding="utf-8"))
        keep = args.keep or int(model.get("catalog", {}).get("keep_versions", 5))
        previous = 0
        if args.previous and args.previous.is_file():
            previous = int(json.loads(args.previous.read_text(encoding="utf-8")).get("sequence", 0))
        catalog = build_catalog(
            read_records(args.records), source=args.source, categories=model.get("categories", {}),
            preinstalled={a["id"] for a in model.get("app", []) if a.get("preinstalled")},
            previous_sequence=previous, keep=keep)
    except (CatalogError, KeyError, ValueError) as e:
        print(f"FEHLER: {e}", file=sys.stderr)
        return 1
    args.out.write_text(json.dumps(catalog, ensure_ascii=False, indent=1) + "\n", encoding="utf-8")
    print(f"Katalog {catalog['sequence']}: {len(catalog['apps'])} Apps, "
          f"{sum(len(a['versions']) for a in catalog['apps'])} Versionen → {args.out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
