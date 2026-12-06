"""Tests for model/generate.py – they check that the validation rules really catch errors.

Run:  python3 -m unittest discover -s model -p "test_*.py"
"""

from __future__ import annotations

import json
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import generate  # noqa: E402

MODEL = Path(__file__).resolve().parent
ROOT = MODEL.parent
APPS = ROOT / "apps"
I18N = ROOT / "i18n"
FILES = ("parameters.toml", "features.toml", "apps.toml")


def build_with(*, app_folders: dict[str, str] | None = None, i18n_edit=None,
               **replacements: tuple[str, str]):
    """Builds the model from a copy in which one text per file was replaced.

    Keys: "parameters", "features" or "apps"; value: (old, new).
    app_folders: {app id: content of app.toml} – otherwise apps/ is not checked.
    i18n_edit: function(i18n_dir) that changes a copy of i18n/ – otherwise translations are skipped.
    """
    with tempfile.TemporaryDirectory() as tmp:
        tmpdir = Path(tmp)
        for name in FILES:
            shutil.copyfile(MODEL / name, tmpdir / name)
        for stem, (old, new) in replacements.items():
            path = tmpdir / f"{stem}.toml"
            text = path.read_text(encoding="utf-8")
            if old not in text:
                raise AssertionError(f"test template not found in {stem}.toml: {old!r}")
            path.write_text(text.replace(old, new, 1), encoding="utf-8")
        apps_dir = None
        if app_folders:
            apps_dir = tmpdir / "apps"
            for app_id, text in app_folders.items():
                (apps_dir / app_id).mkdir(parents=True)
                (apps_dir / app_id / "app.toml").write_text(text, encoding="utf-8")
        i18n_dir = None
        if i18n_edit is not None:
            i18n_dir = tmpdir / "i18n"
            i18n_dir.mkdir()
            for f in I18N.iterdir():
                shutil.copyfile(f, i18n_dir / f.name)
            i18n_edit(i18n_dir)
        rep, _ = generate.build(tmpdir, apps_dir=apps_dir, i18n_dir=i18n_dir)
        return rep


def edit_strings(code: str, change) -> callable:
    """Returns an i18n_edit function that changes the strings of one translation file."""
    def run(i18n_dir: Path) -> None:
        path = i18n_dir / f"{code}.json"
        doc = json.loads(path.read_text(encoding="utf-8"))
        change(doc["strings"])
        path.write_text(json.dumps(doc, ensure_ascii=False), encoding="utf-8")
    return run


class ModelIsValid(unittest.TestCase):
    def test_current_model_has_no_errors_or_warnings(self):
        rep, r = generate.build()
        self.assertEqual(rep.errors, [])
        self.assertEqual(rep.warnings, [])
        self.assertGreater(len(r["params"]), 400)
        self.assertEqual(len(r["apps"]), 22)
        self.assertGreaterEqual(len(r["languages"]), 31)

    def test_docs_are_up_to_date(self):
        _, r = generate.build()
        for path, text in generate.render_docs(r).items():
            self.assertEqual(path.read_text(encoding="utf-8"), text,
                             f"{path.name} is out of date – run model/generate.py")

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
        self.assertTrue(all(p.app == "sb.voice-tools" for p in deesser))
        gain = next(p for p in r["params"] if p.path == "strip[].gain")
        self.assertIsNone(gain.app)

    def test_soundboard_parameters_belong_to_the_app(self):
        _, r = generate.build()
        board = {p.path: p for p in r["params"] if p.path.startswith("soundboard.")}
        self.assertIn("soundboard.page[].pad[].file", board)
        self.assertTrue(all(p.app == "sb.soundboard" for p in board.values()))
        self.assertEqual(board["soundboard.page[].pad[].hotkey"].feat, "rec.soundboard_keys")

    def test_base_catalog_covers_model_and_interface(self):
        _, r = generate.build()
        base = r["base"]
        self.assertEqual(base["param.strip[].gain"], "Fader")
        self.assertEqual(base["app.sb.language-pack"], "Language Pack")
        self.assertEqual(base["ui.apps.updates_count"], {"one": "{n} update", "other": "{n} updates"})

    def test_german_is_complete(self):
        _, r = generate.build()
        strings = json.loads((I18N / "de.json").read_text(encoding="utf-8"))["strings"]
        self.assertEqual(set(r["base"]) - set(strings), set())


class LanguagePack(unittest.TestCase):
    def test_prepare_fills_stage(self):
        with tempfile.TemporaryDirectory() as tmp:
            out = subprocess.run([sys.executable, str(APPS / "sb.language-pack" / "prepare.py"), tmp],
                                 capture_output=True, text=True)
            self.assertEqual(out.returncode, 0, out.stderr)
            stage = Path(tmp)
            index = json.loads((stage / "lang" / "languages.json").read_text(encoding="utf-8"))
            codes = [lang["code"] for lang in index["languages"]]
            self.assertNotIn("en", codes)
            self.assertIn("zh-Hans", codes)
            self.assertIn("ar", codes)
            for code in codes:
                self.assertTrue((stage / "lang" / f"{code}.json").is_file(), code)
            readme = (stage / "README.md").read_text(encoding="utf-8")
            self.assertIn("Deutsch (German)", readme)
            self.assertNotIn("<!-- languages -->", readme)


class ErrorAssertions(unittest.TestCase):
    def assertError(self, rep, fragment: str):
        self.assertTrue(any(fragment in e for e in rep.errors),
                        f"expected an error containing {fragment!r}, got: {rep.errors}")


class RulesFindErrors(ErrorAssertions):

    def test_default_outside_range(self):
        rep = build_with(parameters=('def = 0, range = [-60, 12], hard = [-144, 48], step = 0.1, fine = 0.01, scale = "fader", smooth = 10, vm = "Gain", name = "Fader" }',
                                     'def = 99, range = [-60, 12], hard = [-144, 48], step = 0.1, fine = 0.01, scale = "fader", smooth = 10, vm = "Gain", name = "Fader" }'))
        self.assertError(rep, "is outside range")

    def test_range_outside_hard_limit(self):
        rep = build_with(parameters=('range = [-60, 12], hard = [-144, 48], step = 0.1, fine = 0.01, scale = "fader", smooth = 10, vm = "Gain"',
                                     'range = [-60, 12], hard = [-30, 48], step = 0.1, fine = 0.01, scale = "fader", smooth = 10, vm = "Gain"'))
        self.assertError(rep, "is not inside hard")

    def test_unknown_feature_reference(self):
        rep = build_with(parameters=('_feat = "strip.comp"', '_feat = "strip.doesnotexist"'))
        self.assertError(rep, "unknown feature switch")

    def test_alias_index_count_mismatch(self):
        rep = build_with(parameters=('vm = "GainLayer[]"', 'vm = "GainLayer"'))
        self.assertError(rep, "indices")

    def test_feature_dependency_cycle(self):
        # eng.sr_follow already needs eng.resample; the back reference closes the cycle.
        rep = build_with(features=('{ id = "eng.resample",       name = "Resampling per device",             origin = "vm",    p = "MPS", lv = "g",  restart = "engine",',
                                   '{ id = "eng.resample",       name = "Resampling per device",             origin = "vm",    p = "MPS", lv = "g",  restart = "engine", deps = ["eng.sr_follow"],'))
        self.assertError(rep, "dependency cycle")

    def test_profile_must_contain_dependencies(self):
        rep = build_with(features=('{ id = "ctl.gamepad",        name = "Gamepad triggers",                 origin = "vm",    p = "P",',
                                   '{ id = "ctl.gamepad",        name = "Gamepad triggers",                 origin = "vm",    p = "MP",'))
        self.assertError(rep, "but its dependency ctl.macro is not")

    def test_feature_cannot_belong_to_two_apps(self):
        rep = build_with(apps=('features    = ["strip.ducking"]', 'features    = ["strip.ducking", "strip.deesser"]'))
        self.assertError(rep, "already belongs to")

    def test_potato_apps_must_be_preinstalled(self):
        rep = build_with(apps=('features     = ["drv.device_checker"]\npreinstalled = true',
                               'features     = ["drv.device_checker"]\npreinstalled = false'))
        self.assertError(rep, "must be preinstalled")

    def test_engine_component_requires_audio_permission(self):
        rep = build_with(apps=('components  = ["engine", "ui"]\npermissions = ["audio.process", "files.user"]\nfeatures    = ["rec.soundboard"',
                               'components  = ["engine", "ui"]\npermissions = ["files.user"]\nfeatures    = ["rec.soundboard"'))
        self.assertError(rep, "audio.process")

    def test_feature_from_other_app_needs_depends(self):
        # Soundboard hotkeys need ctl.hotkeys from the macro buttons app.
        rep = build_with(apps=('depends     = ["sb.macro-buttons"]\n', ''))
        self.assertError(rep, "needs ctl.hotkeys from app sb.macro-buttons, depends is missing")

    def test_app_folder_must_match_catalog(self):
        text = (APPS / "sb.soundboard" / "app.toml").read_text(encoding="utf-8")
        self.assertIn('category    = "media"', text)
        rep = build_with(app_folders={"sb.soundboard": text.replace('category    = "media"', 'category    = "tools"')})
        self.assertError(rep, "category differs from model/apps.toml")
        self.assertEqual(build_with(app_folders={"sb.soundboard": text}).errors, [])

    def test_app_folder_needs_catalog_entry(self):
        rep = build_with(app_folders={"sb.unknown": 'id = "sb.unknown"\n'})
        self.assertError(rep, "app is missing from model/apps.toml")

    def test_app_id_needs_sb_prefix(self):
        rep = build_with(apps=('id          = "sb.ducking"', 'id          = "kw.ducking"'))
        self.assertError(rep, "ID must have the form sb.")


class TranslationRulesFindErrors(ErrorAssertions):
    def test_copied_translations_are_valid(self):
        self.assertEqual(build_with(i18n_edit=lambda d: None).errors, [])

    def test_placeholder_mismatch(self):
        def change(s):
            key = next(k for k, v in s.items() if isinstance(v, str) and "{" in v)
            s[key] = "no placeholder here"
        rep = build_with(i18n_edit=edit_strings("fr", change))
        self.assertError(rep, "placeholders")

    def test_missing_plural_form(self):
        rep = build_with(i18n_edit=edit_strings("ru", lambda s: s["ui.apps.updates_count"].pop("few")))
        self.assertError(rep, "plural string needs exactly the forms")

    def test_unknown_key(self):
        rep = build_with(i18n_edit=edit_strings("fr", lambda s: s.update({"ui.does.not.exist": "x"})))
        self.assertError(rep, "key does not exist in the English base strings")

    def test_missing_translation_file(self):
        rep = build_with(i18n_edit=lambda d: (d / "ja.json").unlink())
        self.assertError(rep, "translation file is missing")

    def test_empty_translation(self):
        rep = build_with(i18n_edit=edit_strings("de", lambda s: s.update({"app.sb.replay": ""})))
        self.assertError(rep, "translation must be non-empty text")


if __name__ == "__main__":
    unittest.main()
