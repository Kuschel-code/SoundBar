"""Tests for minisign_py.py (format and verification). The CI job "minisign format" checks against the real minisign.

Run:  python3 -m unittest discover -s tools/release -p "test_*.py"
"""

from __future__ import annotations

import base64
import importlib.util
import sys
import unittest
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import minisign_py as ms  # noqa: E402

HAVE_NACL = importlib.util.find_spec("nacl") is not None


@unittest.skipUnless(HAVE_NACL, "pynacl is missing")
class MinisignTests(unittest.TestCase):
    def setUp(self):
        self.kp = ms.generate(seed=bytes(range(32)), key_id=bytes.fromhex("0123456789abcdef"))
        self.pub = ms.public_key_text(self.kp)

    def test_public_key_layout(self):
        first, second = self.pub.splitlines()
        self.assertEqual(first, "untrusted comment: minisign public key EFCDAB8967452301")
        raw = base64.b64decode(second)
        self.assertEqual(len(raw), 42)
        self.assertEqual(raw[:2], b"Ed")
        self.assertEqual(ms.load_public_key(self.pub), (self.kp.key_id, self.kp.public))

    def test_prehashed_roundtrip(self):
        sig = ms.sign(self.kp, b"SoundBar", "soundbar-catalog sequence=7")
        self.assertEqual(base64.b64decode(sig.splitlines()[1])[:2], b"ED")
        self.assertEqual(ms.verify(self.pub, b"SoundBar", sig), "soundbar-catalog sequence=7")

    def test_legacy_roundtrip(self):
        sig = ms.sign(self.kp, b"SoundBar", "legacy", prehashed=False)
        self.assertEqual(base64.b64decode(sig.splitlines()[1])[:2], b"Ed")
        self.assertEqual(ms.verify(self.pub, b"SoundBar", sig), "legacy")

    def test_tampered_data_fails(self):
        sig = ms.sign(self.kp, b"SoundBar", "x")
        with self.assertRaisesRegex(ms.MinisignError, "invalid signature"):
            ms.verify(self.pub, b"Soundbar", sig)

    def test_tampered_trusted_comment_fails(self):
        sig = ms.sign(self.kp, b"SoundBar", "sequence=7").replace("sequence=7", "sequence=8")
        with self.assertRaisesRegex(ms.MinisignError, "trusted comment"):
            ms.verify(self.pub, b"SoundBar", sig)

    def test_other_key_fails(self):
        other = ms.generate(seed=bytes(32), key_id=bytes(8))
        sig = ms.sign(other, b"SoundBar", "x")
        with self.assertRaisesRegex(ms.MinisignError, "different key"):
            ms.verify(self.pub, b"SoundBar", sig)

    def test_secret_key_roundtrip_and_checksum(self):
        text = ms.secret_key_text(self.kp, salt=bytes(32))
        self.assertEqual(len(base64.b64decode(text.splitlines()[1])), ms.SECRET_LEN)
        self.assertEqual(ms.load_secret_key(text), self.kp)
        raw = bytearray(base64.b64decode(text.splitlines()[1]))
        raw[70] ^= 1
        broken = "untrusted comment: x\n" + base64.b64encode(bytes(raw)).decode() + "\n"
        with self.assertRaisesRegex(ms.MinisignError, "checksum"):
            ms.load_secret_key(broken)

    def test_signatures_are_deterministic(self):
        self.assertEqual(ms.sign(self.kp, b"a", "c"), ms.sign(self.kp, b"a", "c"))


if __name__ == "__main__":
    unittest.main()
