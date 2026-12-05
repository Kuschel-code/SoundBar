#!/usr/bin/env python3
"""Fills the stage folder of the language pack from i18n/.

  python3 apps/sb.language-pack/prepare.py STAGE_DIR

Writes STAGE_DIR/lang/<code>.json for every language except English (built into SoundBar),
STAGE_DIR/lang/languages.json (code, names, direction, plural rule) and STAGE_DIR/README.md
with the list of included languages. Run model/generate.py --check first: it validates
every translation. Standard library only.
"""

from __future__ import annotations

import json
import sys
import tomllib
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent.parent
I18N = ROOT / "i18n"


def main(argv: list[str]) -> int:
    if len(argv) != 2:
        print(__doc__, file=sys.stderr)
        return 2
    stage = Path(argv[1])
    lang_dir = stage / "lang"
    lang_dir.mkdir(parents=True, exist_ok=True)
    langs = tomllib.loads((I18N / "languages.toml").read_text(encoding="utf-8"))["language"]
    index = []
    rows = []
    for lang in langs:
        code = lang["code"]
        if code == "en":
            continue
        data = (I18N / f"{code}.json").read_bytes()
        (lang_dir / f"{code}.json").write_bytes(data)
        index.append({k: lang.get(k) for k in ("code", "name", "native", "direction", "plural")})
        rows.append(f"- {lang['native']} ({lang['name']})")
    (lang_dir / "languages.json").write_text(
        json.dumps({"format": 1, "languages": index}, ensure_ascii=False, indent=1) + "\n", encoding="utf-8")
    readme = (HERE / "README.md").read_text(encoding="utf-8").replace("<!-- languages -->", "\n".join(rows))
    (stage / "README.md").write_text(readme, encoding="utf-8")
    print(f"{len(index)} languages written to {lang_dir}")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
