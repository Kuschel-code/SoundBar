#!/usr/bin/env python3
"""KlangWerk – Modell-Generator.

Liest model/parameters.toml, model/features.toml und model/apps.toml, prüft sie
gemeinsam (dazu jede apps/<id>/app.toml gegen den App-Katalog) und erzeugt:

  docs/parameter-referenz.md   alle Parameter mit Standard/Bereich/Grenze
  docs/funktionen.md           alle Funktionsschalter (eingebaut oder App)
  docs/apps-katalog.md         die geplanten offiziellen Apps
  <out>/params.json, features.json, apps.json   für UI und Werkzeuge

Aufruf:
  python3 model/generate.py                 prüfen, Doku schreiben, JSON nach build/generated
  python3 model/generate.py --check         prüfen und Doku nur vergleichen (CI), Exit 1 bei Abweichung
  python3 model/generate.py --out DIR       JSON-Zielordner
  python3 model/generate.py --no-docs       Doku nicht schreiben

Nur Standardbibliothek (Python ≥ 3.11).
"""

from __future__ import annotations

import argparse
import json
import re
import sys
import tomllib
from dataclasses import dataclass, field
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
MODEL = ROOT / "model"
DOCS = ROOT / "docs"
APPS = ROOT / "apps"

TYPES = {"float", "int", "bool", "enum", "string", "color", "path", "device"}
NUMERIC = {"float", "int"}
UNITS = {"", "dB", "dB/s", "Hz", "ms", "s", "h", "%", "st", "x", "samples", "ch", "kbps",
         "bit", "bpm", "LUFS", "fps", "oct", "ppm"}
SCALES = {"lin", "log", "fader", "sqrt"}
RESTARTS = {"none", "device", "engine", "driver"}
ARRAY_COUNTS = {"bus", "strip", "channels"}
PARAM_KEYS = {"type", "unit", "def", "def_more", "def_type", "range", "hard", "step", "fine", "scale",
              "smooth", "restart", "feat", "vm", "vm_index", "vm_each", "array", "presets", "allowed",
              "special", "values", "dir", "assume", "note", "name", "persist"}
GROUP_KEYS = {"_name", "_collection", "_array", "_feat", "_vm", "_note"}
ORIGINS = {"vm": "Voicemeeter", "core": "KlangWerk", "extra": "Zusatz"}
PROFILES = {"M": "Minimal", "P": "Voicemeeter-Potato-Umfang", "S": "Streamer"}
LEVELS = {"g": "global", "s": "Kanal", "b": "Bus", "z": "Szene"}
COMPONENTS = {"engine": "Audio-Modul", "service": "Dienst", "ui": "UI-Teil"}
FEATURE_KEYS = {"id", "name", "origin", "p", "lv", "restart", "deps", "desc"}
APP_KEYS = {"id", "name", "summary", "category", "components", "permissions", "features",
            "depends", "preinstalled", "phase"}

BROKEN = object()  # VM-Namenskette unterbrochen (Feld ohne Voicemeeter-Namen)

GENERATED_NOTE = ("> Automatisch erzeugt von `model/generate.py` – nicht von Hand bearbeiten. "
                  "Änderungen in `model/*.toml` vornehmen und den Generator ausführen.")


# ─── Meldungen ──────────────────────────────────────────────────────────────

class Report:
    def __init__(self) -> None:
        self.errors: list[str] = []
        self.warnings: list[str] = []

    def err(self, where: str, msg: str) -> None:
        self.errors.append(f"{where}: {msg}")

    def warn(self, where: str, msg: str) -> None:
        self.warnings.append(f"{where}: {msg}")


def is_num(v) -> bool:
    return isinstance(v, (int, float)) and not isinstance(v, bool)


# ─── Parameter einlesen ─────────────────────────────────────────────────────

@dataclass
class Param:
    path: str            # kanonisches Skelett, z. B. strip[].eq.ch[].cell[].freq
    key: str
    group: str           # Gruppenpfad ohne Indizes, z. B. strip.eq.ch.cell
    group_name: str
    top: str
    spec: dict
    feat: str | None
    dims: int
    aliases: list = field(default_factory=list)
    app: str | None = None


def is_param(v) -> bool:
    return isinstance(v, dict) and isinstance(v.get("type"), str)


def join_vm(prefix, part: str):
    if prefix is BROKEN:
        return BROKEN
    return part if prefix is None else f"{prefix}.{part}"


def load_params(doc: dict, rep: Report) -> list[Param]:
    out: list[Param] = []
    for top, node in doc.items():
        if top == "format":
            continue
        if not isinstance(node, dict):
            rep.err(top, "oberste Ebene muss eine Tabelle sein")
            continue
        _walk(node, key=top, segs=[], plain=[], gname=top, feat=None, vm=None, dims=0,
              top=top, depth=0, rep=rep, out=out)
    return out


def _walk(node: dict, *, key, segs, plain, gname, feat, vm, dims, top, depth, rep, out) -> None:
    where = ".".join(plain + [key])
    for k in node:
        if k.startswith("_") and k not in GROUP_KEYS:
            rep.err(where, f"unbekannter Gruppenschlüssel {k}")
    seg = key
    if node.get("_collection"):
        if depth != 0:
            rep.err(where, "_collection ist nur auf oberster Ebene erlaubt")
        seg += "[]"
        dims += 1
    arr = node.get("_array")
    if arr is not None:
        if not isinstance(arr, dict) or "count" not in arr:
            rep.err(where, "_array braucht count")
        else:
            c = arr["count"]
            if not ((is_num(c) and int(c) == c and c >= 0) or c in ARRAY_COUNTS):
                rep.err(where, f"_array.count ungültig: {c!r}")
            mx = arr.get("max")
            if mx is not None and is_num(c) and mx < c:
                rep.err(where, "_array.max ist kleiner als count")
        seg += "[]"
        dims += 1
    if "_feat" in node:
        feat = node["_feat"]
    gname = node.get("_name", gname)
    if "_vm" in node:
        v = node["_vm"]
        vm = v[1:] if v.startswith("/") else join_vm(vm, v)
    if arr is not None:
        av = arr.get("vm") if isinstance(arr, dict) else None
        vm = join_vm(vm, av) if av else BROKEN
    segs = segs + [seg]
    plain = plain + [key]
    for k, v in node.items():
        if k.startswith("_"):
            continue
        if is_param(v):
            _param(k, v, segs=segs, plain=plain, gname=gname, feat=feat, vm=vm, dims=dims,
                   top=top, rep=rep, out=out)
        elif isinstance(v, dict):
            _walk(v, key=k, segs=segs, plain=plain, gname=gname, feat=feat, vm=vm, dims=dims,
                  top=top, depth=depth + 1, rep=rep, out=out)
        else:
            rep.err(".".join(plain + [k]), "ist weder Parameter (Inline-Tabelle mit type) noch Gruppe")


def _param(k, s, *, segs, plain, gname, feat, vm, dims, top, rep, out) -> None:
    where = ".".join(plain + [k])
    unknown = set(s) - PARAM_KEYS
    if unknown:
        rep.err(where, f"unbekannte Felder {sorted(unknown)}")
    seg = k
    if "array" in s:
        a = s["array"]
        if not ((is_num(a) and int(a) == a and a > 0) or a in ("bus", "strip")):
            rep.err(where, f"array ungültig: {a!r}")
        seg += "[]"
        dims += 1
    p = Param(path=".".join(segs + [seg]), key=k, group=".".join(plain), group_name=gname,
              top=top, spec=s, feat=s.get("feat", feat), dims=dims)

    def add(alias: str, fixed: int | None = None, enum_value: int | None = None) -> None:
        expect = dims - (1 if fixed is not None else 0)
        got = alias.count("[]")
        if got != expect:
            rep.err(where, f"Voicemeeter-Name {alias!r} hat {got} Indizes, erwartet {expect}")
            return
        p.aliases.append({"alias": alias, "fixed_index": fixed, "enum_value": enum_value})

    def prefix_ok(what: str) -> bool:
        if vm is None or vm is BROKEN:
            rep.err(where, f"{what} braucht einen Voicemeeter-Namen der Gruppe (_vm)")
            return False
        return True

    v = s.get("vm")
    if v is not None:
        if v == ".":
            if prefix_ok("vm = '.'"):
                add(vm)
        elif v.startswith("/"):
            add(v[1:])
        elif prefix_ok(f"vm = {v!r}"):
            add(join_vm(vm, v))
    if "vm_index" in s:
        if "array" not in s:
            rep.err(where, "vm_index ist nur bei array erlaubt")
        elif prefix_ok("vm_index"):
            for i, name in enumerate(s["vm_index"]):
                add(join_vm(vm, name), fixed=i)
    if "vm_each" in s:
        if s.get("type") != "enum":
            rep.err(where, "vm_each ist nur bei enum erlaubt")
        elif prefix_ok("vm_each"):
            keys = list(s.get("values", {}))
            for key, name in s["vm_each"].items():
                if key not in keys:
                    rep.err(where, f"vm_each: unbekannter Wert {key}")
                    continue
                add(join_vm(vm, name), enum_value=keys.index(key))
    out.append(p)


# ─── Parameter prüfen ───────────────────────────────────────────────────────

def parse_more(t: str, raw: str):
    if t == "bool":
        if raw in ("true", "false"):
            return raw == "true"
        raise ValueError(raw)
    if t == "float":
        return float(raw)
    if t == "int":
        return int(raw)
    return raw


def check_params(params: list[Param], feature_ids: set[str], rep: Report) -> None:
    by_path: dict[str, Param] = {}
    for p in params:
        if p.path in by_path:
            rep.err(p.path, "Pfad ist doppelt")
        by_path[p.path] = p
        check_values(p, feature_ids, rep)
    seen_alias: dict[str, str] = {}
    for p in params:
        keep = []
        for a in p.aliases:
            low = a["alias"].lower()
            if low == p.path:
                continue  # Voicemeeter-Name ist identisch mit dem kanonischen Pfad
            other = by_path.get(low)
            if other is not None and other is not p:
                rep.err(p.path, f"Voicemeeter-Name {a['alias']} kollidiert mit Parameter {other.path}")
            if low in seen_alias:
                rep.err(p.path, f"Voicemeeter-Name {a['alias']} ist doppelt (auch bei {seen_alias[low]})")
            seen_alias[low] = p.path
            keep.append(a)
        p.aliases = keep


def check_values(p: Param, feature_ids: set[str], rep: Report) -> None:
    s, w = p.spec, p.path
    t = s["type"]
    if t not in TYPES:
        rep.err(w, f"unbekannter Typ {t!r}")
        return
    if not s.get("name"):
        rep.err(w, "Feld name fehlt")
    if s.get("unit", "") not in UNITS:
        rep.err(w, f"unbekannte Einheit {s.get('unit')!r}")
    if s.get("restart", "none") not in RESTARTS:
        rep.err(w, f"unbekannter Neustart-Wert {s.get('restart')!r}")
    if p.feat is not None and p.feat not in feature_ids:
        rep.err(w, f"unbekannter Funktionsschalter {p.feat!r}")
    if t == "device" and s.get("dir") not in ("in", "out"):
        rep.err(w, "device braucht dir = in | out")
    if "dir" in s and t != "device":
        rep.err(w, "dir ist nur bei device erlaubt")
    if "values" in s and t != "enum":
        rep.err(w, "values ist nur bei enum erlaubt")
    for f in ("range", "hard", "step", "fine", "scale", "presets", "allowed", "special"):
        if f in s and t not in NUMERIC:
            rep.err(w, f"{f} ist nur bei float/int erlaubt")
    if "smooth" in s and not (is_num(s["smooth"]) and s["smooth"] >= 0):
        rep.err(w, "smooth muss eine Zahl ≥ 0 sein")
    if "def" not in s:
        rep.err(w, "Standardwert def fehlt")
        return
    raw = s["def"]
    defs = list(raw) if isinstance(raw, list) else [raw]
    if isinstance(raw, list) and not raw:
        rep.err(w, "Standardliste ist leer")
    if "def_more" in s:
        try:
            defs.append(parse_more(t, s["def_more"]))
        except (ValueError, TypeError):
            rep.err(w, f"def_more passt nicht zum Typ {t}: {s['def_more']!r}")
    if "def_type" in s:
        if not isinstance(s["def_type"], dict):
            rep.err(w, "def_type muss eine Tabelle sein")
        else:
            defs += list(s["def_type"].values())
    if t in NUMERIC:
        _check_numeric(p, defs, rep)
    elif t == "bool":
        for d in defs:
            if not isinstance(d, bool):
                rep.err(w, f"Standard {d!r} ist kein bool")
    elif t == "enum":
        vals = s.get("values")
        if not isinstance(vals, dict) or not vals:
            rep.err(w, "enum braucht values")
            return
        for d in defs:
            if not isinstance(d, str) or d not in vals:
                rep.err(w, f"Standard {d!r} ist kein Wert aus values")
    else:
        for d in defs:
            if not isinstance(d, str):
                rep.err(w, f"Standard {d!r} ist kein Text")
            elif t == "color" and d and not re.fullmatch(r"#[0-9A-Fa-f]{6}", d):
                rep.err(w, f"Farbe {d!r} nicht im Format #RRGGBB")


def _valid_pair(v) -> bool:
    return isinstance(v, list) and len(v) == 2 and all(is_num(x) for x in v) and v[0] <= v[1]


def _check_numeric(p: Param, defs: list, rep: Report) -> None:
    s, w, t = p.spec, p.path, p.spec["type"]
    rng = s.get("range")
    if not _valid_pair(rng):
        rep.err(w, f"range fehlt oder ist ungültig: {rng!r}")
        return
    hard = s.get("hard", rng)
    if not _valid_pair(hard):
        rep.err(w, f"hard ist ungültig: {hard!r}")
        return
    if hard[0] > rng[0] or hard[1] < rng[1]:
        rep.err(w, f"range {rng} liegt nicht innerhalb hard {hard}")
    step = s.get("step")
    if not (is_num(step) and step > 0):
        rep.err(w, "step fehlt oder ist ≤ 0")
        step = None
    fine = s.get("fine", step / 10 if step else None)
    if fine is not None and (not is_num(fine) or fine <= 0 or (step and fine > step)):
        rep.err(w, f"fine {fine!r} ungültig (muss > 0 und ≤ step sein)")
    scale = s.get("scale", "lin")
    if scale not in SCALES:
        rep.err(w, f"unbekannte Skala {scale!r}")
    if scale == "log" and hard[0] <= 0:
        rep.err(w, "Skala log braucht eine positive Untergrenze (hard)")
    if t == "int":
        for x in (*rng, *hard, *([step] if step else [])):
            if not float(x).is_integer():
                rep.err(w, f"int-Parameter mit nicht ganzzahligem Wert {x}")
    specials: dict[float, str] = {}
    for k, label in s.get("special", {}).items():
        try:
            specials[float(k)] = label
        except ValueError:
            rep.err(w, f"Sonderwert {k!r} ist keine Zahl")
    allowed = s.get("allowed")
    if allowed is not None:
        if not (isinstance(allowed, list) and allowed and all(is_num(a) for a in allowed)):
            rep.err(w, "allowed muss eine nicht leere Zahlenliste sein")
            allowed = None
        else:
            for a in allowed:
                if not hard[0] <= a <= hard[1]:
                    rep.err(w, f"erlaubter Wert {a} liegt außerhalb hard {hard}")
    for d in defs:
        if not is_num(d):
            rep.err(w, f"Standard {d!r} ist keine Zahl")
            continue
        if t == "int" and not float(d).is_integer():
            rep.err(w, f"Standard {d} ist nicht ganzzahlig")
        if float(d) in specials:
            continue
        if allowed is not None:
            if d not in allowed:
                rep.err(w, f"Standard {d} ist nicht in allowed")
        elif not rng[0] <= d <= rng[1]:
            rep.err(w, f"Standard {d} liegt außerhalb range {rng}")
    for pr in s.get("presets", []):
        if not is_num(pr) or not hard[0] <= pr <= hard[1]:
            rep.err(w, f"Vorschlag {pr!r} liegt außerhalb hard {hard}")
        elif allowed is not None and pr not in allowed:
            rep.err(w, f"Vorschlag {pr} ist nicht in allowed")


# ─── Funktionsschalter ──────────────────────────────────────────────────────

def load_features(doc: dict, rep: Report) -> tuple[list[dict], dict]:
    feats: list[dict] = []
    groups = doc.get("group", {})
    for gk, g in groups.items():
        for item in g.get("items", []):
            f = dict(item)
            f["group"] = gk
            f["group_name"] = g.get("name", gk)
            feats.append(f)
    return feats, groups


def check_features(feats: list[dict], doc: dict, rep: Report) -> dict[str, dict]:
    by_id: dict[str, dict] = {}
    for f in feats:
        fid = f.get("id", "?")
        unknown = set(f) - FEATURE_KEYS - {"group", "group_name"}
        if unknown:
            rep.err(fid, f"unbekannte Felder {sorted(unknown)}")
        if not re.fullmatch(r"[a-z0-9]+\.[a-z0-9_]+", fid):
            rep.err(fid, "ID muss die Form gruppe.name haben")
        if fid in by_id:
            rep.err(fid, "ID ist doppelt")
        by_id[fid] = f
        for req in ("name", "desc", "origin"):
            if not f.get(req):
                rep.err(fid, f"Feld {req} fehlt")
        if f.get("origin") not in ORIGINS:
            rep.err(fid, f"unbekannte Herkunft {f.get('origin')!r}")
        prof = f.get("p", "")
        if set(prof) - set(PROFILES) or len(set(prof)) != len(prof):
            rep.err(fid, f"Profile {prof!r} ungültig (erlaubt: {''.join(PROFILES)})")
        lv = f.get("lv", "")
        if set(lv) - set(LEVELS) or "g" not in lv:
            rep.err(fid, f"Ebenen {lv!r} ungültig (erlaubt: {''.join(LEVELS)}, g ist Pflicht)")
        if f.get("restart", "none") not in RESTARTS:
            rep.err(fid, f"unbekannter Neustart-Wert {f.get('restart')!r}")
    for f in feats:
        for d in f.get("deps", []):
            if d not in by_id:
                rep.err(f["id"], f"Abhängigkeit {d!r} existiert nicht")
            elif d == f["id"]:
                rep.err(f["id"], "hängt von sich selbst ab")
            else:
                for letter in f.get("p", ""):
                    if letter not in by_id[d].get("p", ""):
                        rep.err(f["id"], f"ist in Profil {letter}, Abhängigkeit {d} aber nicht")
    _check_cycles({f["id"]: [d for d in f.get("deps", []) if d in by_id] for f in feats},
                  "Funktionen", rep)
    allowed_extras = doc.get("default_on_extras", [])
    for x in allowed_extras:
        if x not in by_id:
            rep.err("default_on_extras", f"unbekannte Funktion {x}")
    for f in feats:
        if f.get("origin") == "extra" and "P" in f.get("p", "") and f["id"] not in allowed_extras:
            rep.warn(f["id"], "Zusatzfunktion ist im Standardprofil an, steht aber nicht in default_on_extras")
    return by_id


def _check_cycles(graph: dict[str, list[str]], what: str, rep: Report) -> None:
    state: dict[str, int] = {}

    def visit(n: str, stack: list[str]) -> None:
        state[n] = 1
        for m in graph.get(n, []):
            if state.get(m) == 1:
                rep.err(n, f"Abhängigkeitskreis bei {what}: {' → '.join(stack + [n, m])}")
            elif state.get(m) is None:
                visit(m, stack + [n])
        state[n] = 2

    for node in graph:
        if state.get(node) is None:
            visit(node, [])


# ─── Apps ───────────────────────────────────────────────────────────────────

def check_apps(doc: dict, feats_by_id: dict[str, dict], rep: Report) -> list[dict]:
    cats = doc.get("categories", {})
    perms = doc.get("permissions", {})
    apps = [dict(a) for a in doc.get("app", [])]
    by_id: dict[str, dict] = {}
    owner: dict[str, str] = {}
    for a in apps:
        aid = a.get("id", "?")
        unknown = set(a) - APP_KEYS
        if unknown:
            rep.err(aid, f"unbekannte Felder {sorted(unknown)}")
        if not re.fullmatch(r"kw\.[a-z0-9]+(-[a-z0-9]+)*", aid):
            rep.err(aid, "ID muss die Form kw.name-mit-bindestrich haben")
        if aid in by_id:
            rep.err(aid, "ID ist doppelt")
        by_id[aid] = a
        for req in ("name", "summary"):
            if not a.get(req):
                rep.err(aid, f"Feld {req} fehlt")
        if a.get("category") not in cats:
            rep.err(aid, f"unbekannte Kategorie {a.get('category')!r}")
        comps = a.get("components", [])
        if not comps or set(comps) - set(COMPONENTS):
            rep.err(aid, f"components ungültig: {comps!r}")
        for perm in a.get("permissions", []):
            if perm not in perms:
                rep.err(aid, f"unbekannte Berechtigung {perm!r}")
        if ("engine" in comps) != ("audio.process" in a.get("permissions", [])):
            rep.err(aid, "audio.process gehört genau zu Apps mit Audio-Modul (engine)")
        if not a.get("features"):
            rep.err(aid, "liefert keine Funktion")
        for fid in a.get("features", []):
            if fid not in feats_by_id:
                rep.err(aid, f"unbekannte Funktion {fid!r}")
            elif fid in owner:
                rep.err(aid, f"Funktion {fid} gehört schon zu {owner[fid]}")
            else:
                owner[fid] = aid
        phase = a.get("phase")
        if not (isinstance(phase, int) and 1 <= phase <= 7):
            rep.err(aid, "phase muss 1 … 7 sein")
    for a in apps:
        for d in a.get("depends", []):
            if d not in by_id:
                rep.err(a["id"], f"Abhängigkeit {d!r} existiert nicht")
    _check_cycles({a["id"]: [d for d in a.get("depends", []) if d in by_id] for a in apps}, "Apps", rep)

    def closure(aid: str, seen: set[str] | None = None) -> set[str]:
        seen = set() if seen is None else seen
        for d in by_id.get(aid, {}).get("depends", []):
            if d not in seen and d in by_id:
                seen.add(d)
                closure(d, seen)
        return seen

    for f in feats_by_id.values():
        mine = owner.get(f["id"])
        for d in f.get("deps", []):
            theirs = owner.get(d)
            if theirs is None or theirs == mine:
                continue
            if mine is None:
                rep.err(f["id"], f"eingebaute Funktion braucht {d} aus App {theirs}")
            elif theirs not in closure(mine):
                rep.err(mine, f"Funktion {f['id']} braucht {d} aus App {theirs}, depends fehlt")
    for a in apps:
        prof = set()
        for fid in a.get("features", []):
            prof |= set(feats_by_id.get(fid, {}).get("p", ""))
        a["profiles"] = "".join(x for x in PROFILES if x in prof)
        if ("P" in prof) != bool(a.get("preinstalled", False)):
            rep.err(a["id"], "Apps im Voicemeeter-Potato-Umfang müssen vorinstalliert sein (und nur diese)")
        if "M" in prof:
            rep.err(a["id"], "das Profil Minimal enthält keine Apps")
    for fid, aid in owner.items():
        feats_by_id[fid]["app"] = aid
    return apps


def check_app_folders(apps_dir: Path | None, apps_by_id: dict[str, dict], rep: Report) -> None:
    """apps/<id>/app.toml (Quelle des App-Pakets) muss zum Eintrag in model/apps.toml passen."""
    if apps_dir is None or not apps_dir.is_dir():
        return
    for folder in sorted(p for p in apps_dir.iterdir() if p.is_dir()):
        where = f"apps/{folder.name}"
        src_path = folder / "app.toml"
        if not src_path.is_file():
            rep.err(where, "app.toml fehlt")
            continue
        try:
            src = tomllib.loads(src_path.read_text(encoding="utf-8"))
        except tomllib.TOMLDecodeError as e:
            rep.err(where, f"app.toml ist kein gültiges TOML: {e}")
            continue
        model = apps_by_id.get(folder.name)
        if model is None:
            rep.err(where, "App fehlt in model/apps.toml")
            continue
        if src.get("id") != folder.name:
            rep.err(where, f"id {src.get('id')!r} passt nicht zum Ordnernamen")
        for key in ("name", "summary", "category"):
            if src.get(key) != model.get(key):
                rep.err(where, f"{key} weicht von model/apps.toml ab")
        for key in ("permissions", "features", "depends"):
            if sorted(src.get(key, [])) != sorted(model.get(key, [])):
                rep.err(where, f"{key} weicht von model/apps.toml ab")
        comps = sorted(src.get("components", {}))
        if comps != sorted(model.get("components", [])):
            rep.err(where, f"Komponenten {comps} weichen von model/apps.toml ab")


# ─── Ausgabe: Hilfsfunktionen ───────────────────────────────────────────────

def fnum(v) -> str:
    if isinstance(v, bool):
        return "an" if v else "aus"
    if isinstance(v, float) and v.is_integer():
        v = int(v)
    s = str(v)
    return s.replace("-", "−") if s.startswith("-") else s


def cell(text: str) -> str:
    return str(text).replace("|", "\\|").replace("\n", " ")


def show_def(s: dict) -> str:
    t, raw = s["type"], s["def"]
    vals = raw if isinstance(raw, list) else [raw]

    def one(v) -> str:
        if t == "enum":
            return f"`{v}`"
        if t in ("string", "path", "color", "device"):
            return f"„{v}“" if v != "" else "leer"
        return fnum(v)

    if isinstance(raw, list):
        shown = " · ".join(one(v) for v in vals[:8]) + (" · …" if len(vals) > 8 else "")
        text = f"{shown} (je Index)"
    else:
        text = one(raw)
        if t == "string" and "{n}" in str(raw):
            text += " (n = Nummer)"
    if "def_more" in s:
        text += f"; danach {one(parse_more(t, s['def_more']) if t != 'enum' else s['def_more'])}"
    if "def_type" in s:
        text += "; " + ", ".join(f"{k}: {one(v)}" for k, v in s["def_type"].items())
    return text


def show_range(s: dict) -> str:
    t = s["type"]
    if t in NUMERIC:
        a, b = s["range"]
        text = f"{fnum(a)} … {fnum(b)}" if a != b else f"fest {fnum(a)}"
        if "allowed" in s:
            text = "nur: " + ", ".join(fnum(x) for x in s["allowed"])
        if "special" in s:
            text += "; " + ", ".join(f"{fnum(float(k))} = {v}" for k, v in s["special"].items())
        return text
    if t == "enum":
        return " · ".join(f"`{k}`" for k in s["values"])
    if t == "bool":
        return "an/aus"
    return {"device": f"Gerät ({s.get('dir')})", "color": "#RRGGBB", "path": "Datei/Ordner"}.get(t, "Text")


def show_hard(s: dict) -> str:
    if s["type"] not in NUMERIC or "hard" not in s or s["hard"] == s["range"]:
        return "="
    a, b = s["hard"]
    return f"{fnum(a)} … {fnum(b)}"


def show_step(s: dict) -> str:
    if s["type"] not in NUMERIC:
        return ""
    text = fnum(s["step"])
    if "fine" in s:
        text += f" / {fnum(s['fine'])}"
    scale = s.get("scale", "lin")
    if scale != "lin":
        text += f" ({scale})"
    return text


# ─── Ausgabe: Dokumente ─────────────────────────────────────────────────────

TOP_ORDER_HINT = ["app", "ui", "engine", "layout", "strip", "bus", "vaio", "cable", "hifi", "fx",
                  "recorder", "replay", "vban", "midi", "macro", "volkeys", "remote", "scene",
                  "update", "analysis", "diag", "undo", "devices", "group"]


def doc_params(params: list[Param], feats: dict[str, dict], apps: dict[str, dict]) -> str:
    n_alias = sum(len(p.aliases) for p in params)
    n_assume = sum(1 for p in params if p.spec.get("assume"))
    lines = [
        "# Parameter-Referenz", "", GENERATED_NOTE, "",
        f"**{len(params)} Parameter** · {n_alias} Voicemeeter-Namen · {n_assume} Annahmen (A)", "",
        "- **Standard** = Voicemeeter-Wert. Ein Wert pro Index gilt bei Feldern (z. B. EQ-Zellen).",
        "- **Bereich** = Standardbereich (Voicemeeter). **Grenze** = äußerster Bereich im Expertenmodus "
        "(„=“: wie Bereich).",
        "- **Schritt** = Mausrad / Shift + Mausrad; in Klammern der Regelweg (log, sqrt, fader).",
        "- **Neustart**: device = nur das Gerät, engine = Engine, driver = Treiber.",
        "- **Schalter**: Funktionsschalter, an dem der Parameter hängt; bei Apps zusätzlich die App.",
        "- **A** hinter dem Namen: Standardwert ist eine Annahme, siehe [abweichungen.md](abweichungen.md).",
        "- `[]` im Pfad = Index (Kanal, Bus, Zelle …). Voicemeeter-Namen gelten zusätzlich, "
        "Groß-/Kleinschreibung egal, Index in `[]` oder `()`.",
        "",
    ]
    tops: dict[str, list[Param]] = {}
    for p in params:
        tops.setdefault(p.top, []).append(p)
    order = [t for t in TOP_ORDER_HINT if t in tops] + [t for t in tops if t not in TOP_ORDER_HINT]
    lines += ["## Bereiche", ""]
    for t in order:
        lines.append(f"- {tops[t][0].group_name if tops[t][0].group == t else t} (`{t}`): "
                     f"{len(tops[t])} Parameter")
    lines.append("")
    for t in order:
        groups: dict[str, list[Param]] = {}
        for p in tops[t]:
            groups.setdefault(p.group, []).append(p)
        first = groups.get(t, [None])[0]
        lines += [f"## {first.group_name if first else t} (`{t}`)", ""]
        for g, ps in groups.items():
            if g != t:
                lines += [f"### {ps[0].group_name} (`{g}`)", ""]
            lines += ["| Pfad | Name | Standard | Bereich | Grenze | Schritt | Einheit | Neustart | Schalter | Voicemeeter |",
                      "|---|---|---|---|---|---|---|---|---|---|"]
            for p in ps:
                s = p.spec
                name = s.get("name", "") + (" **A**" if s.get("assume") else "")
                if s.get("note"):
                    name += f"<br><sub>{s['note']}</sub>"
                sw = ""
                if p.feat:
                    sw = f"`{p.feat}`"
                    if p.app:
                        sw += f"<br>App {apps[p.app]['name']}"
                vm = "<br>".join(f"`{a['alias']}`" for a in p.aliases)
                restart = s.get("restart", "none")
                lines.append("| " + " | ".join(cell(x) for x in [
                    f"`{p.path}`", name, show_def(s), show_range(s), show_hard(s), show_step(s),
                    s.get("unit", ""), "" if restart == "none" else restart, sw, vm]) + " |")
            lines.append("")
    return "\n".join(lines).rstrip() + "\n"


def doc_features(feats: list[dict], groups: dict, apps: dict[str, dict]) -> str:
    n_app = sum(1 for f in feats if f.get("app"))
    lines = [
        "# Funktionsschalter", "", GENERATED_NOTE, "",
        f"**{len(feats)} Funktionen** · {len(feats) - n_app} eingebaut · {n_app} in {len(apps)} Apps "
        "([apps-katalog.md](apps-katalog.md))", "",
        "- **Lieferung**: eingebaut (nur Schalter) oder als App über den App-Manager.",
        "- **Standard** = Zustand beim ersten Start (Profil „Voicemeeter-Potato-Umfang“).",
        "- **Profile**: M = Minimal, P = Voicemeeter-Potato-Umfang, S = Streamer; „Alles an“ enthält alles.",
        "- **Ebenen**: g = global, s = Kanal, b = Bus, z = Szene.",
        "- **Neustart**: device = nur das Gerät, engine = Engine, driver = Treiber; leer = sofort.",
        "- Jede Funktion ist zusätzlich als Parameter `feature.<id>` steuerbar.",
        "",
    ]
    for gk, g in groups.items():
        items = [f for f in feats if f["group"] == gk]
        lines += [f"## {g.get('name', gk)}", "",
                  "| ID | Name | Lieferung | Herkunft | Standard | Profile | Ebenen | Neustart | Braucht | Erklärung |",
                  "|---|---|---|---|---|---|---|---|---|---|"]
        for f in items:
            app = f.get("app")
            delivery = f"App {apps[app]['name']}" if app else "eingebaut"
            on = "P" in f.get("p", "")
            if app and on:
                default = "an (vorinstalliert)"
            elif app:
                default = "nicht installiert"
            else:
                default = "an" if on else "aus"
            restart = f.get("restart", "none")
            lines.append("| " + " | ".join(cell(x) for x in [
                f"`{f['id']}`", f["name"], delivery, ORIGINS[f["origin"]], default,
                f.get("p", "") or "–", f.get("lv", ""), "" if restart == "none" else restart,
                ", ".join(f"`{d}`" for d in f.get("deps", [])), f["desc"]]) + " |")
        lines.append("")
    return "\n".join(lines).rstrip() + "\n"


def doc_apps(doc: dict, apps: list[dict], feats_by_id: dict[str, dict], params: list[Param]) -> str:
    cat = doc.get("catalog", {})
    cats = doc.get("categories", {})
    perms = doc.get("permissions", {})
    pre = [a for a in apps if a.get("preinstalled")]
    repo = f"{cat.get('owner', '?')}/{cat.get('repo', '?')}"
    lines = [
        "# App-Katalog", "", GENERATED_NOTE, "",
        f"**{len(apps)} Apps**, davon {len(pre)} vorinstalliert. Quelle: GitHub `{repo}` – "
        f"App-Releases `{cat.get('app_tag', '')}`, Paket `{cat.get('package', '')}`, "
        f"Katalog im Release `{cat.get('release_tag', '')}`. Spezifikation: [apps.md](apps.md).", "",
        "## Übersicht", "",
        "| App | Kategorie | Teile | Funktionen | Parameter | Profile | Vorinstalliert | Phase |",
        "|---|---|---|---|---|---|---|---|",
    ]
    by_app: dict[str, list[Param]] = {}
    for p in params:
        if p.app:
            by_app.setdefault(p.app, []).append(p)
    for a in sorted(apps, key=lambda x: (x.get("phase", 9), x["id"])):
        lines.append("| " + " | ".join(cell(x) for x in [
            f"**{a['name']}**<br>`{a['id']}`", cats.get(a["category"], a["category"]),
            ", ".join(COMPONENTS[c] for c in a["components"]),
            str(len(a["features"])), str(len(by_app.get(a["id"], []))),
            a.get("profiles") or "–", "ja" if a.get("preinstalled") else "", str(a.get("phase", ""))]) + " |")
    lines += ["", "## Apps im Einzelnen", ""]
    for a in apps:
        scopes = sorted({p.path.rsplit(".", 1)[0] for p in by_app.get(a["id"], [])})
        lines += [
            f"### {a['name']} (`{a['id']}`)", "", a["summary"], "",
            f"- **Kategorie:** {cats.get(a['category'], a['category'])} · **Phase:** {a['phase']}"
            + (" · **vorinstalliert**" if a.get("preinstalled") else ""),
            f"- **Teile:** {', '.join(COMPONENTS[c] for c in a['components'])}",
            "- **Funktionen:** " + ", ".join(
                f"{feats_by_id[f]['name']} (`{f}`)" for f in a["features"] if f in feats_by_id),
            "- **Berechtigungen:** " + ("; ".join(perms[x]["name"] for x in a.get("permissions", []) if x in perms) or "–"),
            "- **Parameterbereiche:** " + (", ".join(f"`{s}`" for s in scopes) or "–"),
            "- **Braucht:** " + (", ".join(f"`{d}`" for d in a.get("depends", [])) or "–"),
            "",
        ]
    builtin_extras = [f for f in feats_by_id.values() if f.get("origin") == "extra" and not f.get("app")]
    if builtin_extras:
        lines += ["## Zusatzfunktionen, die eingebaut bleiben", "",
                  "Diese Funktionen stammen aus dem Zusatz-Abschnitt, hängen aber so eng an Engine oder "
                  "Bedienung, dass sie keine App sind:", ""]
        lines += [f"- {f['name']} (`{f['id']}`)" for f in builtin_extras]
        lines.append("")
    lines += ["## Berechtigungen", "", "| Schlüssel | Bedeutung | Technisch durchgesetzt |", "|---|---|---|"]
    for k, v in perms.items():
        lines.append(f"| `{k}` | {cell(v['name'])} | {'ja' if v.get('enforced') else 'angezeigt'} |")
    return "\n".join(lines).rstrip() + "\n"


# ─── Ausgabe: JSON ──────────────────────────────────────────────────────────

def json_params(params: list[Param]) -> list[dict]:
    out = []
    for p in params:
        s = dict(p.spec)
        entry = {"path": p.path, "group": p.group, "group_name": p.group_name, "dims": p.dims,
                 "feature": p.feat, "app": p.app, "aliases": p.aliases}
        if "values" in s:
            s["values"] = [{"key": k, "label": v} for k, v in s["values"].items()]
        entry.update(s)
        out.append(entry)
    return out


# ─── Ablauf ─────────────────────────────────────────────────────────────────

def build(model_dir: Path = MODEL, apps_dir: Path | None = APPS) -> tuple[Report, dict]:
    """Prüft das Modell. apps_dir=None überspringt den Abgleich mit apps/<id>/app.toml."""
    rep = Report()
    pdoc = tomllib.loads((model_dir / "parameters.toml").read_text(encoding="utf-8"))
    fdoc = tomllib.loads((model_dir / "features.toml").read_text(encoding="utf-8"))
    adoc = tomllib.loads((model_dir / "apps.toml").read_text(encoding="utf-8"))
    feats, groups = load_features(fdoc, rep)
    feats_by_id = check_features(feats, fdoc, rep)
    apps = check_apps(adoc, feats_by_id, rep)
    apps_by_id = {a["id"]: a for a in apps}
    check_app_folders(apps_dir, apps_by_id, rep)
    params = load_params(pdoc, rep)
    check_params(params, set(feats_by_id), rep)
    for p in params:
        if p.feat in feats_by_id:
            p.app = feats_by_id[p.feat].get("app")
    result = {
        "params": params, "feats": feats, "groups": groups, "feats_by_id": feats_by_id,
        "apps": apps, "apps_by_id": apps_by_id, "adoc": adoc,
    }
    return rep, result


def render_docs(r: dict) -> dict[str, str]:
    return {
        "parameter-referenz.md": doc_params(r["params"], r["feats_by_id"], r["apps_by_id"]),
        "funktionen.md": doc_features(r["feats"], r["groups"], r["apps_by_id"]),
        "apps-katalog.md": doc_apps(r["adoc"], r["apps"], r["feats_by_id"], r["params"]),
    }


def render_json(r: dict) -> dict[str, object]:
    feats = [{k: v for k, v in f.items()} for f in r["feats"]]
    return {
        "params.json": {"format": 1, "params": json_params(r["params"])},
        "features.json": {"format": 1, "groups": {k: v.get("name", k) for k, v in r["groups"].items()},
                          "features": feats},
        "apps.json": {"format": 1, "catalog": r["adoc"].get("catalog", {}),
                      "categories": r["adoc"].get("categories", {}),
                      "permissions": r["adoc"].get("permissions", {}), "apps": r["apps"]},
    }


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description="KlangWerk-Modell prüfen und Doku/JSON erzeugen")
    ap.add_argument("--check", action="store_true", help="Doku nur vergleichen, nichts schreiben")
    ap.add_argument("--out", type=Path, default=ROOT / "build" / "generated", help="Zielordner für JSON")
    ap.add_argument("--no-docs", action="store_true", help="Doku nicht schreiben")
    ap.add_argument("--quiet", action="store_true")
    args = ap.parse_args(argv)

    rep, r = build()
    for w in rep.warnings:
        print(f"Warnung  {w}", file=sys.stderr)
    for e in rep.errors:
        print(f"FEHLER   {e}", file=sys.stderr)
    if rep.errors:
        print(f"{len(rep.errors)} Fehler – nichts erzeugt.", file=sys.stderr)
        return 1

    docs = render_docs(r)
    if args.check:
        stale = [name for name, text in docs.items()
                 if not (DOCS / name).exists() or (DOCS / name).read_text(encoding="utf-8") != text]
        if stale:
            print("Veraltet (bitte model/generate.py ausführen): " + ", ".join(stale), file=sys.stderr)
            return 1
        if not args.quiet:
            print("Modell gültig, Doku aktuell.")
        return 0

    if not args.no_docs:
        for name, text in docs.items():
            (DOCS / name).write_text(text, encoding="utf-8")
    args.out.mkdir(parents=True, exist_ok=True)
    for name, data in render_json(r).items():
        (args.out / name).write_text(json.dumps(data, ensure_ascii=False, indent=1) + "\n", encoding="utf-8")
    if not args.quiet:
        n_app = sum(1 for f in r["feats"] if f.get("app"))
        print(f"{len(r['params'])} Parameter, {len(r['feats'])} Funktionen "
              f"({n_app} in {len(r['apps'])} Apps), {len(rep.warnings)} Warnungen")
    return 0


if __name__ == "__main__":
    sys.exit(main())
