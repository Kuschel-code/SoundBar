#!/usr/bin/env python3
"""Creates the SoundBar release signing key (minisign format, no password, for CI).

  python3 tools/release/new_signing_key.py --repo Kuschel-code/SoundBar

- writes keys/soundbar-release.pub – public; goes into the repository and is built into the updater
- writes the secret key to ~/.config/soundbar/minisign-release.key (readable only by you)
- stores it as the GitHub secret MINISIGN_SECRET_KEY via `gh secret set` (nothing of it is printed)

Stops if a key already exists: a new key makes updates impossible for every installed
version that only knows the old public key. Replace deliberately with --force.
Needs pynacl (pip install pynacl) and, for the secret, the GitHub CLI `gh`.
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

DEFAULT_PUB = ROOT / "keys" / "soundbar-release.pub"
DEFAULT_SECRET = Path.home() / ".config" / "soundbar" / "minisign-release.key"
SECRET_NAME = "MINISIGN_SECRET_KEY"


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description="Create the release signing key and store it as a GitHub secret")
    ap.add_argument("--repo", help="GitHub repository owner/name for the secret")
    ap.add_argument("--pub", type=Path, default=DEFAULT_PUB)
    ap.add_argument("--secret", type=Path, default=DEFAULT_SECRET)
    ap.add_argument("--no-secret", action="store_true", help="do not set a GitHub secret")
    ap.add_argument("--force", action="store_true", help="replace an existing key")
    args = ap.parse_args(argv)
    if not args.no_secret and not args.repo:
        ap.error("--repo is missing (or pass --no-secret)")
    for p in (args.pub, args.secret):
        if p.exists() and not args.force:
            print(f"ERROR: {p} already exists – nothing changed (replace deliberately with --force).", file=sys.stderr)
            return 1
    try:
        kp = ms.generate()
    except ms.MinisignError as e:
        print(f"ERROR: {e}", file=sys.stderr)
        return 1
    secret_text = ms.secret_key_text(kp)
    args.secret.parent.mkdir(parents=True, exist_ok=True, mode=0o700)
    fd = os.open(args.secret, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600)
    with os.fdopen(fd, "w", encoding="utf-8") as f:
        f.write(secret_text)
    args.pub.parent.mkdir(parents=True, exist_ok=True)
    args.pub.write_text(ms.public_key_text(kp), encoding="utf-8")
    print(f"key ID            {ms.key_id_hex(kp.key_id)}")
    print(f"public            {args.pub}")
    print(f"secret            {args.secret}  (readable only by you; back it up offline)")
    if not args.no_secret:
        res = subprocess.run(["gh", "secret", "set", SECRET_NAME, "--repo", args.repo],
                             input=secret_text, text=True, capture_output=True)
        if res.returncode != 0:
            print(f"ERROR: could not set the secret: {res.stderr.strip()}", file=sys.stderr)
            return 1
        print(f"GitHub secret     {SECRET_NAME} set in {args.repo}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
