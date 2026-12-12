# SPDX-License-Identifier: GPL-3.0-or-later
"""Unit tests for tools/mod_shop_sigs.py on synthetic PE images (no game bytes).

Run from the repository root: python -I -m unittest discover -s tools -p "test_*.py"
"""
import io
import struct
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import mod_shop_sigs as ms  # noqa: E402
from test_soft_swap_sigs import TEXT, _load, _pe  # noqa: E402


class SourceParsing(unittest.TestCase):
    def test_reads_the_repository_constants(self):
        sigs = ms.read_sigs(ms.ADDRESSES_CPP.read_text(encoding="utf-8"))
        offsets = ms.read_offsets(ms.ADDRESSES_H.read_text(encoding="utf-8"))
        for f in ms.FUNCTIONS:
            self.assertIn(f.sig, sigs, f.name)
            ms.ss.pattern_regex(sigs[f.sig])
        for d in ms.DATA:
            self.assertIn(d.sig, sigs, d.name)
            self.assertIn(d.at, offsets, d.name)
            ms.ss.pattern_regex(sigs[d.sig])
        self.assertEqual((offsets["kModShopRipDispAt"], offsets["kModShopRipLen"]), (3, 7))

    def test_only_mod_shop_constants(self):
        cpp = 'const char* const kModShopX =\n    "48 8B "\n    "?? 05";\nconst char* const kSoftSwapY = "90";'
        self.assertEqual(ms.read_sigs(cpp), {"kModShopX": "48 8B ?? 05"})


class Check(unittest.TestCase):
    SIGS = {"kModShopF": "C3 C3 C3 5F", "kModShopD": "5D 48 8B 05 ?? ?? ?? ??"}
    OFFSETS = {"kModShopDAt": 1, "kModShopRipDispAt": 3, "kModShopRipLen": 7}
    FUNCS = (ms.Function("f", "kModShopF", 0x1000, "test"),)
    DATA = (ms.Data("d", "kModShopD", "kModShopDAt", 0x1021 + 7 + 0x500, "test"),)

    def _blob(self, twice=False):
        text = bytearray(b"\x90" * 0x40)
        text[0:4] = b"\xC3\xC3\xC3\x5F"
        text[0x20:0x28] = b"\x5D" + _load(0x500)
        if twice:
            text[0x30:0x34] = b"\xC3\xC3\xC3\x5F"
        return _pe([(".text", 0x1000, bytes(text), TEXT)])

    def _run(self, blob, funcs=None):
        out = io.StringIO()
        return ms.check(blob, self.SIGS, self.OFFSETS, funcs or self.FUNCS, self.DATA, out), out.getvalue()

    def test_unique_and_equal_passes(self):
        ok, text = self._run(self._blob())
        self.assertTrue(ok, text)
        self.assertIn("d: kModShopD once, load at 0x1021 -> data 0x1528", text)

    def test_twice_fails(self):
        ok, text = self._run(self._blob(twice=True))
        self.assertFalse(ok)
        self.assertIn("FAIL sig kModShopF: 2+ match(es)", text)

    def test_function_elsewhere_fails(self):
        ok, text = self._run(self._blob(), funcs=(ms.Function("f", "kModShopF", 0x1004, "test"),))
        self.assertFalse(ok)
        self.assertIn("DIFFERS", text)


if __name__ == "__main__":
    unittest.main()
