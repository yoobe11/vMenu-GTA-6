# SPDX-License-Identifier: GPL-3.0-or-later
# from worldsmith by worldsmithh (garage.rs, wallet.rs, spawn.rs)
"""Unit tests for tools/inventory_sigs.py on synthetic PE images (no game bytes).

Run from the repository root: python -I -m unittest discover -s tools -p "test_*.py"
"""
import io
import struct
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import inventory_sigs as inv  # noqa: E402
from test_soft_swap_sigs import TEXT, _load, _pe  # noqa: E402


class SourceParsing(unittest.TestCase):
    def test_reads_the_repository_constants(self):
        sigs = inv.read_sigs(inv.ADDRESSES_CPP.read_text(encoding="utf-8"))
        offsets = inv.read_offsets(inv.ADDRESSES_H.read_text(encoding="utf-8"))
        for f in inv.FUNCTIONS:
            self.assertIn(f.sig, sigs, f.name)
            inv.ss.pattern_regex(sigs[f.sig])
            if f.back:
                self.assertIn(f.back, offsets, f.name)
        for d in inv.DATA:
            self.assertIn(d.sig, sigs, d.name)
            for k in (d.at, d.disp_at, d.length):
                self.assertIn(k, offsets, d.name)
        self.assertEqual(len(inv.FUNCTIONS) + len(inv.DATA), 13)
        self.assertEqual(offsets["kInvSubmitTxnBack"], 8)
        self.assertEqual((offsets["kInvNoTxnAt"], offsets["kInvNoTxnDispAt"], offsets["kInvNoTxnLen"]), (9, 2, 6))
        self.assertEqual((offsets["kInvItemDbAt"], offsets["kInvRipDispAt"], offsets["kInvRipLen"]), (0, 3, 7))
        # The map's patterns, verbatim (docs/ws-phase1-plumbing-map.md section 3).
        self.assertEqual(sigs["kInvSubmitTxn"], "89 D6 49 8B 10 48 8D 1D ?? ?? ?? ?? 48 85 D2 74 1F")
        self.assertEqual(sigs["kInvAddItemsChecked"],
                         "4D 85 C9 0F 8F ?? ?? ?? ?? 8B 05 ?? ?? ?? ?? 89 02 C3 CC CC CC CC CC CC")
        self.assertEqual(sigs["kInvItemDb"],
                         "4C 8B 3D ?? ?? ?? ?? 44 89 E8 44 39 ED 74 2E FF C5 89 E8 44 39 E8 73 1C")

    def test_only_inventory_constants(self):
        cpp = 'const char* const kInvX =\n    "48 8B "\n    "?? 05";\nconst char* const kModShopY = "90";'
        self.assertEqual(inv.read_sigs(cpp), {"kInvX": "48 8B ?? 05"})


class Check(unittest.TestCase):
    # Synthetic: a plain function F, the submit body S (its entry 8 bytes before), a checked-add body A holding a
    # 6-byte `mov eax, [rip + d]` at +2 (the no-txn load), and a 7-byte load L (the item db).
    SIGS = {
        "kInvF": "C3 C3 C3 5F",
        "kInvS": "5E 5E 5E 5E",
        "kInvA": "5B 5B 8B 05 ?? ?? ?? ?? 5B",
        "kInvL": "48 8B 05 ?? ?? ?? ?? 5D",
    }
    OFFSETS = {"kInvSBack": 8, "kInvNoAt": 2, "kInvNoDispAt": 2, "kInvNoLen": 6, "kInvLAt": 0, "kInvRipDispAt": 3,
               "kInvRipLen": 7}
    FUNCS = (
        inv.Function("f", "kInvF", 0x1000),
        inv.Function("s", "kInvS", 0x1010 - 8, back="kInvSBack"),
        inv.Function("a", "kInvA", 0x1020),
    )
    DATA = (
        inv.Data("no", "kInvA", "kInvNoAt", "kInvNoDispAt", "kInvNoLen", 0x1022 + 6 + 0x300),
        inv.Data("db", "kInvL", "kInvLAt", "kInvRipDispAt", "kInvRipLen", 0x1030 + 7 + 0x500),
    )

    def _text(self, twice=None):
        text = bytearray(b"\x90" * 0x60)
        text[0x00:0x04] = b"\xC3\xC3\xC3\x5F"
        text[0x10:0x14] = b"\x5E\x5E\x5E\x5E"
        text[0x20:0x29] = b"\x5B\x5B\x8B\x05" + struct.pack("<i", 0x300) + b"\x5B"
        text[0x30:0x38] = _load(0x500) + b"\x5D"
        if twice == "f":
            text[0x50:0x54] = b"\xC3\xC3\xC3\x5F"
        if twice == "a":
            text[0x50:0x59] = b"\x5B\x5B\x8B\x05\0\0\0\0\x5B"
        return text

    def _run(self, text, funcs=None, data=None):
        out = io.StringIO()
        blob = _pe([(".text", 0x1000, bytes(text), TEXT)])
        ok = inv.check(blob, self.SIGS, self.OFFSETS, funcs or self.FUNCS, data or self.DATA, out)
        return ok, out.getvalue()

    def test_unique_and_equal_passes(self):
        ok, text = self._run(self._text())
        self.assertTrue(ok, text)
        self.assertIn("ok   f: kInvF once at 0x1000 -> 0x1000; map 0x1000 equal", text)
        self.assertIn("ok   db: kInvL once, load at 0x1030 -> data 0x1537; map 0x1537 equal", text)

    def test_twice_fails(self):
        ok, text = self._run(self._text(twice="f"))
        self.assertFalse(ok)
        self.assertIn("FAIL sig kInvF: 2+ match(es)", text)
        ok, text = self._run(self._text(twice="a"))
        self.assertFalse(ok)
        self.assertIn("FAIL sig kInvA: 2+ match(es)", text)
        self.assertNotIn("ok   no:", text)  # the no-txn load lives in that pattern
        self.assertIn("ok   db:", text)

    def test_submit_is_match_minus_8(self):
        ok, text = self._run(self._text())
        self.assertTrue(ok, text)
        self.assertIn("ok   s: kInvS once at 0x1010 -> 0x1008; map 0x1008 equal", text)
        # The map's RVA is the entry: the match itself is not accepted.
        ok, text = self._run(self._text(), funcs=self.FUNCS[:1] + (inv.Function("s", "kInvS", 0x1010, back="kInvSBack"),))
        self.assertFalse(ok)
        self.assertIn("FAIL s:", text)
        self.assertIn("DIFFERS", text)

    def test_no_txn_decodes_len6_disp2(self):
        ok, text = self._run(self._text())
        self.assertTrue(ok, text)
        # The load is at A + 2; its end is + 6, so the data is 0x1022 + 6 + 0x300.
        self.assertIn("ok   no: kInvA once, load at 0x1022 -> data 0x1328; map 0x1328 equal", text)
        # Decoded as a 7-byte load it would be off by one: not equal.
        bad = dict(self.OFFSETS, kInvNoLen=7, kInvNoDispAt=3)
        out = io.StringIO()
        ok = inv.check(_pe([(".text", 0x1000, bytes(self._text()), TEXT)]), self.SIGS, bad, self.FUNCS, self.DATA,
                       out)
        self.assertFalse(ok)
        self.assertIn("FAIL no:", out.getvalue())


if __name__ == "__main__":
    unittest.main()
