#!/usr/bin/env python3
"""minisign-compatible keys, signatures and verification in Python (pynacl).

Purpose: test vectors for the C++ core and creating the release key.
CI signs with the real minisign; the CI job "minisign format"
checks in both directions that the formats match.

Format (https://jedisct1.github.io/minisign/):
  public key               "Ed" | key ID (8) | Ed25519 key (32)
  signature                "ED" | key ID (8) | Ed25519(BLAKE2b-512(file)) (64)
                           ("Ed" = legacy form, signs the file directly)
  global signature         Ed25519(signature (64) | trusted comment)
  secret key               "Ed" | KDF | "B2" | salt (32) | opslimit | memlimit |
                           key ID | Ed25519 secret key (64) | BLAKE2b-256 checksum
                           KDF "\\0\\0" = unencrypted (minisign -G -W); only that is written here.

  python3 tools/release/minisign_py.py verify FILE KEY.pub [FILE.minisig]
  python3 tools/release/minisign_py.py sign FILE SECRET.key [--trusted "comment"]
"""

from __future__ import annotations

import argparse
import base64
import hashlib
import os
import struct
import sys
import time
from dataclasses import dataclass
from pathlib import Path

SIG_ALG = b"Ed"
SIG_ALG_HASHED = b"ED"
KDF_NONE = b"\0\0"
CHK_ALG = b"B2"
OPSLIMIT = 33554432       # same values as minisign; irrelevant for unencrypted keys
MEMLIMIT = 1073741824
SECRET_LEN = 2 + 2 + 2 + 32 + 8 + 8 + 8 + 64 + 32


class MinisignError(Exception):
    pass


@dataclass(frozen=True)
class KeyPair:
    key_id: bytes   # 8 bytes
    public: bytes   # 32 bytes
    secret: bytes   # 64 bytes: seed (32) | public key (32)


def _signing():
    try:
        import nacl.signing
        import nacl.exceptions
    except ImportError as e:  # pragma: no cover - depends on the environment
        raise MinisignError("pynacl is missing (pip install pynacl)") from e
    return nacl.signing, nacl.exceptions


def generate(seed: bytes | None = None, key_id: bytes | None = None) -> KeyPair:
    """New key pair; seed/key_id only for reproducible test keys."""
    signing, _ = _signing()
    sk = signing.SigningKey(seed) if seed is not None else signing.SigningKey.generate()
    public = bytes(sk.verify_key)
    kid = key_id if key_id is not None else os.urandom(8)
    if len(kid) != 8:
        raise MinisignError("key ID must be 8 bytes long")
    return KeyPair(kid, public, bytes(sk) + public)


def key_id_hex(key_id: bytes) -> str:
    return "%016X" % struct.unpack("<Q", key_id)[0]


def _b64(data: bytes) -> str:
    return base64.b64encode(data).decode("ascii")


def _payload(text: str) -> bytes:
    lines = [ln.strip() for ln in text.splitlines() if ln.strip()]
    data = [ln for ln in lines if not ln.lower().startswith("untrusted comment:")]
    if not data:
        raise MinisignError("no key line found")
    try:
        return base64.b64decode(data[0], validate=True)
    except ValueError as e:
        raise MinisignError(f"invalid Base64: {e}") from e


def public_key_text(kp: KeyPair) -> str:
    return (f"untrusted comment: minisign public key {key_id_hex(kp.key_id)}\n"
            f"{_b64(SIG_ALG + kp.key_id + kp.public)}\n")


def secret_key_text(kp: KeyPair, salt: bytes | None = None) -> str:
    """Unencrypted secret key like `minisign -G -W`."""
    salt = salt if salt is not None else os.urandom(32)
    chk = hashlib.blake2b(SIG_ALG + kp.key_id + kp.secret, digest_size=32).digest()
    raw = (SIG_ALG + KDF_NONE + CHK_ALG + salt + struct.pack("<QQ", OPSLIMIT, MEMLIMIT)
           + kp.key_id + kp.secret + chk)
    assert len(raw) == SECRET_LEN
    return f"untrusted comment: minisign encrypted secret key\n{_b64(raw)}\n"


def load_public_key(text: str) -> tuple[bytes, bytes]:
    raw = _payload(text)
    if len(raw) != 42 or raw[:2] != SIG_ALG:
        raise MinisignError("not a minisign key (wrong length or algorithm)")
    return raw[2:10], raw[10:42]


def load_secret_key(text: str) -> KeyPair:
    raw = _payload(text)
    if len(raw) != SECRET_LEN:
        raise MinisignError("secret key has the wrong length")
    if raw[0:2] != SIG_ALG or raw[4:6] != CHK_ALG:
        raise MinisignError("unknown key format")
    if raw[2:4] != KDF_NONE:
        raise MinisignError("encrypted keys are not supported here")
    key_id, secret, chk = raw[54:62], raw[62:126], raw[126:158]
    if hashlib.blake2b(SIG_ALG + key_id + secret, digest_size=32).digest() != chk:
        raise MinisignError("secret key checksum does not match")
    return KeyPair(key_id, secret[32:], secret)


def sign(kp: KeyPair, data: bytes, trusted_comment: str,
         untrusted_comment: str = "signature from minisign secret key", prehashed: bool = True) -> str:
    if any(c in trusted_comment for c in "\r\n"):
        raise MinisignError("comment must not contain a line break")
    signing, _ = _signing()
    sk = signing.SigningKey(kp.secret[:32])
    message = hashlib.blake2b(data, digest_size=64).digest() if prehashed else data
    signature = sk.sign(message).signature
    global_sig = sk.sign(signature + trusted_comment.encode("utf-8")).signature
    alg = SIG_ALG_HASHED if prehashed else SIG_ALG
    return (f"untrusted comment: {untrusted_comment}\n{_b64(alg + kp.key_id + signature)}\n"
            f"trusted comment: {trusted_comment}\n{_b64(global_sig)}\n")


def verify(public_text: str, data: bytes, signature_text: str) -> str:
    """Verifies like `minisign -V`; returns the trusted comment."""
    signing, exceptions = _signing()
    key_id, public = load_public_key(public_text)
    lines = [ln.rstrip("\r") for ln in signature_text.splitlines() if ln.strip()]
    if len(lines) < 4 or not lines[0].startswith("untrusted comment:") or not lines[2].startswith("trusted comment: "):
        raise MinisignError("signature file is incomplete")
    try:
        sig_raw = base64.b64decode(lines[1], validate=True)
        global_sig = base64.b64decode(lines[3], validate=True)
    except ValueError as e:
        raise MinisignError(f"invalid Base64: {e}") from e
    if len(sig_raw) != 74 or len(global_sig) != 64 or sig_raw[:2] not in (SIG_ALG, SIG_ALG_HASHED):
        raise MinisignError("signature has an unknown format")
    if sig_raw[2:10] != key_id:
        raise MinisignError("signature comes from a different key")
    trusted = lines[2][len("trusted comment: "):]
    message = hashlib.blake2b(data, digest_size=64).digest() if sig_raw[:2] == SIG_ALG_HASHED else data
    vk = signing.VerifyKey(public)
    try:
        vk.verify(message, sig_raw[10:74])
    except exceptions.BadSignatureError as e:
        raise MinisignError("invalid signature") from e
    try:
        vk.verify(sig_raw[10:74] + trusted.encode("utf-8"), global_sig)
    except exceptions.BadSignatureError as e:
        raise MinisignError("trusted comment was modified") from e
    return trusted


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description="minisign in Python (verify, sign)")
    sub = ap.add_subparsers(dest="cmd", required=True)
    v = sub.add_parser("verify")
    v.add_argument("file", type=Path)
    v.add_argument("pubkey", type=Path)
    v.add_argument("sig", type=Path, nargs="?")
    s = sub.add_parser("sign")
    s.add_argument("file", type=Path)
    s.add_argument("seckey", type=Path)
    s.add_argument("--trusted", default=None)
    args = ap.parse_args(argv)
    try:
        if args.cmd == "verify":
            sig = args.sig or args.file.with_name(args.file.name + ".minisig")
            trusted = verify(args.pubkey.read_text(encoding="utf-8"), args.file.read_bytes(),
                             sig.read_text(encoding="utf-8"))
            print(f"Signature valid. Comment: {trusted}")
        else:
            kp = load_secret_key(args.seckey.read_text(encoding="utf-8"))
            trusted = args.trusted or f"timestamp:{int(time.time())}\tfile:{args.file.name}\thashed"
            out = args.file.with_name(args.file.name + ".minisig")
            out.write_text(sign(kp, args.file.read_bytes(), trusted), encoding="utf-8")
            print(f"signed: {out}")
    except (MinisignError, OSError) as e:
        print(f"ERROR: {e}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
