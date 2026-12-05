#!/usr/bin/env python3
"""Erzeugt den Release-Signaturschlüssel von KlangWerk (minisign-Format, ohne Passwort für die CI).

  python3 tools/release/new_signing_key.py --repo Kuschel-code/KlangWerk

- schreibt keys/klangwerk-release.pub – öffentlich; kommt ins Repository und wird in den Updater eingebaut
- schreibt den geheimen Schlüssel nach ~/.config/klangwerk/minisign-release.key (nur für dich lesbar)
- hinterlegt ihn als GitHub-Secret MINISIGN_SECRET_KEY über `gh secret set` (es wird nichts davon ausgegeben)

Bricht ab, wenn schon ein Schlüssel existiert: Ein neuer Schlüssel macht Updates für alle installierten
Versionen unmöglich, die nur den alten öffentlichen Schlüssel kennen. Dann bewusst mit --force.
Braucht pynacl (pip install pynacl) und für das Secret die GitHub-CLI `gh`.
"""

from __future__ import annotations

import argparse
import os
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent.parent
sys.path.insert(0, str(HERE))
import minisign_py as ms  # noqa: E402

DEFAULT_PUB = ROOT / "keys" / "klangwerk-release.pub"
DEFAULT_SECRET = Path.home() / ".config" / "klangwerk" / "minisign-release.key"
SECRET_NAME = "MINISIGN_SECRET_KEY"


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description="Release-Signaturschlüssel erzeugen und als GitHub-Secret hinterlegen")
    ap.add_argument("--repo", help="GitHub-Repository owner/name für das Secret")
    ap.add_argument("--pub", type=Path, default=DEFAULT_PUB)
    ap.add_argument("--secret", type=Path, default=DEFAULT_SECRET)
    ap.add_argument("--no-secret", action="store_true", help="kein GitHub-Secret setzen")
    ap.add_argument("--force", action="store_true", help="vorhandenen Schlüssel ersetzen")
    args = ap.parse_args(argv)
    if not args.no_secret and not args.repo:
        ap.error("--repo fehlt (oder --no-secret)")
    for p in (args.pub, args.secret):
        if p.exists() and not args.force:
            print(f"FEHLER: {p} existiert schon – nichts geändert (bewusst ersetzen mit --force).", file=sys.stderr)
            return 1
    try:
        kp = ms.generate()
    except ms.MinisignError as e:
        print(f"FEHLER: {e}", file=sys.stderr)
        return 1
    secret_text = ms.secret_key_text(kp)
    args.secret.parent.mkdir(parents=True, exist_ok=True, mode=0o700)
    fd = os.open(args.secret, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600)
    with os.fdopen(fd, "w", encoding="utf-8") as f:
        f.write(secret_text)
    args.pub.parent.mkdir(parents=True, exist_ok=True)
    args.pub.write_text(ms.public_key_text(kp), encoding="utf-8")
    print(f"Schlüssel-ID      {ms.key_id_hex(kp.key_id)}")
    print(f"öffentlich        {args.pub}")
    print(f"geheim            {args.secret}  (nur für dich lesbar; offline sichern)")
    if not args.no_secret:
        res = subprocess.run(["gh", "secret", "set", SECRET_NAME, "--repo", args.repo],
                             input=secret_text, text=True, capture_output=True)
        if res.returncode != 0:
            print(f"FEHLER: Secret konnte nicht gesetzt werden: {res.stderr.strip()}", file=sys.stderr)
            return 1
        print(f"GitHub-Secret     {SECRET_NAME} in {args.repo} gesetzt")
    return 0


if __name__ == "__main__":
    sys.exit(main())
