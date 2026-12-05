"""Tests für model/generate.py – prüfen, dass die Prüfregeln Fehler wirklich finden.

Aufruf:  python3 -m unittest discover -s model -p "test_*.py"
"""

from __future__ import annotations

import shutil
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import generate  # noqa: E402

MODEL = Path(__file__).resolve().parent
APPS = MODEL.parent / "apps"
FILES = ("parameters.toml", "features.toml", "apps.toml")


def build_with(*, app_folders: dict[str, str] | None = None, **replacements: tuple[str, str]):
    """Baut das Modell aus einer Kopie, in der je Datei ein Text ersetzt wurde.

    Schlüssel: "parameters", "features" oder "apps"; Wert: (alt, neu).
    app_folders: {app-id: Inhalt der app.toml} – sonst wird apps/ nicht geprüft.
    """
    with tempfile.TemporaryDirectory() as tmp:
        tmpdir = Path(tmp)
        for name in FILES:
            shutil.copy(MODEL / name, tmpdir / name)
        for stem, (old, new) in replacements.items():
            path = tmpdir / f"{stem}.toml"
            text = path.read_text(encoding="utf-8")
            if old not in text:
                raise AssertionError(f"Testvorlage nicht gefunden in {stem}.toml: {old!r}")
            path.write_text(text.replace(old, new, 1), encoding="utf-8")
        apps_dir = None
        if app_folders:
            apps_dir = tmpdir / "apps"
            for app_id, text in app_folders.items():
                (apps_dir / app_id).mkdir(parents=True)
                (apps_dir / app_id / "app.toml").write_text(text, encoding="utf-8")
        rep, _ = generate.build(tmpdir, apps_dir=apps_dir)
        return rep


class ModelIsValid(unittest.TestCase):
    def test_current_model_has_no_errors_or_warnings(self):
        rep, r = generate.build()
        self.assertEqual(rep.errors, [])
        self.assertEqual(rep.warnings, [])
        self.assertGreater(len(r["params"]), 400)
        self.assertEqual(len(r["apps"]), 21)

    def test_docs_are_up_to_date(self):
        rep, r = generate.build()
        for name, text in generate.render_docs(r).items():
            self.assertEqual((generate.DOCS / name).read_text(encoding="utf-8"), text,
                             f"{name} ist veraltet – model/generate.py ausführen")

    def test_aliases_resolve_to_expected_targets(self):
        _, r = generate.build()
        found = {a["alias"].lower(): (p.path, a["fixed_index"], a["enum_value"])
                 for p in r["params"] for a in p.aliases}
        self.assertEqual(found["strip[].a1"], ("strip[].route[]", 0, None))
        self.assertEqual(found["strip[].b3"], ("strip[].route[]", 7, None))
        self.assertEqual(found["bus[].mode.amix"], ("bus[].mode", None, 1))
        self.assertEqual(found["strip[].eq.channel[].cell[].f"], ("strip[].eq.ch[].cell[].freq", None, None))
        self.assertEqual(found["option.delay[]"], ("bus[].delay", None, None))
        self.assertEqual(found["strip[].comp"], ("strip[].comp.amount", None, None))

    def test_every_app_feature_parameter_knows_its_app(self):
        _, r = generate.build()
        deesser = [p for p in r["params"] if p.path.startswith("strip[].deesser.")]
        self.assertTrue(deesser)
        self.assertTrue(all(p.app == "kw.voice-tools" for p in deesser))
        gain = next(p for p in r["params"] if p.path == "strip[].gain")
        self.assertIsNone(gain.app)

    def test_soundboard_parameters_belong_to_the_app(self):
        _, r = generate.build()
        board = {p.path: p for p in r["params"] if p.path.startswith("soundboard.")}
        self.assertIn("soundboard.page[].pad[].file", board)
        self.assertTrue(all(p.app == "kw.soundboard" for p in board.values()))
        self.assertEqual(board["soundboard.page[].pad[].hotkey"].feat, "rec.soundboard_keys")


class RulesFindErrors(unittest.TestCase):
    def assertError(self, rep, fragment: str):
        self.assertTrue(any(fragment in e for e in rep.errors),
                        f"erwartet Fehler mit {fragment!r}, bekommen: {rep.errors}")

    def test_default_outside_range(self):
        rep = build_with(parameters=('def = 0, range = [-60, 12], hard = [-144, 48], step = 0.1, fine = 0.01, scale = "fader", smooth = 10, vm = "Gain", name = "Fader" }',
                                     'def = 99, range = [-60, 12], hard = [-144, 48], step = 0.1, fine = 0.01, scale = "fader", smooth = 10, vm = "Gain", name = "Fader" }'))
        self.assertError(rep, "außerhalb range")

    def test_range_outside_hard_limit(self):
        rep = build_with(parameters=('range = [-60, 12], hard = [-144, 48], step = 0.1, fine = 0.01, scale = "fader", smooth = 10, vm = "Gain"',
                                     'range = [-60, 12], hard = [-30, 48], step = 0.1, fine = 0.01, scale = "fader", smooth = 10, vm = "Gain"'))
        self.assertError(rep, "nicht innerhalb hard")

    def test_unknown_feature_reference(self):
        rep = build_with(parameters=('_feat = "strip.comp"', '_feat = "strip.gibtsnicht"'))
        self.assertError(rep, "unbekannter Funktionsschalter")

    def test_alias_index_count_mismatch(self):
        rep = build_with(parameters=('vm = "GainLayer[]"', 'vm = "GainLayer"'))
        self.assertError(rep, "Indizes")

    def test_feature_dependency_cycle(self):
        # eng.sr_follow braucht schon eng.resample; der Rückverweis schließt den Kreis.
        rep = build_with(features=('{ id = "eng.resample",       name = "Resampling pro Gerät",             origin = "vm",    p = "MPS", lv = "g",  restart = "engine",',
                                   '{ id = "eng.resample",       name = "Resampling pro Gerät",             origin = "vm",    p = "MPS", lv = "g",  restart = "engine", deps = ["eng.sr_follow"],'))
        self.assertError(rep, "Abhängigkeitskreis")

    def test_profile_must_contain_dependencies(self):
        rep = build_with(features=('{ id = "ctl.gamepad",        name = "Gamepad-Auslöser",                 origin = "vm",    p = "P",',
                                   '{ id = "ctl.gamepad",        name = "Gamepad-Auslöser",                 origin = "vm",    p = "MP",'))
        self.assertError(rep, "Abhängigkeit ctl.macro aber nicht")

    def test_feature_cannot_belong_to_two_apps(self):
        rep = build_with(apps=('features    = ["strip.ducking"]', 'features    = ["strip.ducking", "strip.deesser"]'))
        self.assertError(rep, "gehört schon zu")

    def test_potato_apps_must_be_preinstalled(self):
        rep = build_with(apps=('features     = ["drv.device_checker"]\npreinstalled = true',
                               'features     = ["drv.device_checker"]\npreinstalled = false'))
        self.assertError(rep, "vorinstalliert")

    def test_engine_component_requires_audio_permission(self):
        rep = build_with(apps=('components  = ["engine", "ui"]\npermissions = ["audio.process"]\nfeatures    = ["strip.ducking"]',
                               'components  = ["engine", "ui"]\npermissions = []\nfeatures    = ["strip.ducking"]'))
        self.assertError(rep, "audio.process")

    def test_feature_from_other_app_needs_depends(self):
        # Soundboard-Tastenkürzel brauchen ctl.hotkeys aus der Macro-Buttons-App.
        rep = build_with(apps=('depends     = ["kw.macro-buttons"]\nphase       = 6', 'phase       = 6'))
        self.assertError(rep, "braucht ctl.hotkeys aus App kw.macro-buttons, depends fehlt")

    def test_app_folder_must_match_catalog(self):
        text = (APPS / "kw.soundboard" / "app.toml").read_text(encoding="utf-8")
        self.assertIn('category    = "media"', text)
        rep = build_with(app_folders={"kw.soundboard": text.replace('category    = "media"', 'category    = "tools"')})
        self.assertError(rep, "category weicht von model/apps.toml ab")
        self.assertEqual(build_with(app_folders={"kw.soundboard": text}).errors, [])

    def test_app_folder_needs_catalog_entry(self):
        rep = build_with(app_folders={"kw.unbekannt": 'id = "kw.unbekannt"\n'})
        self.assertError(rep, "App fehlt in model/apps.toml")


if __name__ == "__main__":
    unittest.main()
