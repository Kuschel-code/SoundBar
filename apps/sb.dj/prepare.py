#!/usr/bin/env python3
"""Stage the DJ Decks UI for the add-on package."""

from pathlib import Path
import shutil
import sys


def main() -> None:
    if len(sys.argv) != 2:
        raise SystemExit("usage: prepare.py STAGE_DIR")
    source = Path(__file__).resolve().parent / "ui" / "index.mjs"
    target = Path(sys.argv[1]) / "ui" / source.name
    target.parent.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(source, target)


if __name__ == "__main__":
    main()
