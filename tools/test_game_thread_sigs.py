# SPDX-License-Identifier: GPL-3.0-or-later
# from worldsmith by worldsmithh (gamethread.rs)
"""Unit tests for tools/game_thread_sigs.py on synthetic PE images (no game bytes).

Run from the repository root: python -I -m unittest discover -s tools -p "test_*.py"
"""
import io
import struct
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import game_thread_sigs as gt  # noqa: E402
from test_soft_swap_sigs import TEXT, _load, _pe  # noqa: E402


class SourceParsing(unittest.TestCase):
    def test_reads_the_repository_constants(self):
        sigs = gt.read_sigs(gt.ADDRESSES_CPP.read_text(encoding="utf-8"))
        offsets = gt.read_offsets(gt.ADDRESSES_H.read_text(encoding="utf-8"))
        self.assertIn(gt.BODY.sig, sigs)
        gt.ss.pattern_regex(sigs[gt.BODY.sig])
        self.assertEqual(offsets[gt.BODY.back], 8)
        for c in gt.CALLERS:
            self.assertIn(c.sig, sigs, c.n)
            gt.ss.pattern_regex(sigs[c.sig])
        self.assertEqual([offsets[c.at] for c in gt.CALLERS], [0x1F, 0x55, 0x04])
        # The map's patterns, verbatim (docs/ws-phase1-plumbing-map.md section 1).
        self.assertEqual(sigs["kGameThreadBody"],
                         "53 48 83 EC 28 C6 05 ?? ?? ?? ?? 01 E8 ?? ?? ?? ?? E8 ?? ?? ?? ?? E8 ?? ?? ?? ??")
        self.assertTrue(sigs["kGameThreadCaller3"].startswith("48 83 EC 28 E8 ?? ?? ?? ?? B0 01"))

    def test_only_game_thread_constants(self):
        cpp = 'const char* const kGameThreadX =\n    "48 8B "\n    "?? 05";\nconst char* const kModShopY = "90";'
        self.assertEqual(gt.read_sigs(cpp), {"kGameThreadX": "48 8B ?? 05"})


FN = 0x1010  # the synthetic game-thread function; its body signature sits at FN + 8


def _call(at, target):
    """E8 rel32 at `at` (an RVA in .text, which starts at 0x1000) to `target`."""
    return b"\xE8" + struct.pack("<i", target - (at + 5))


class Check(unittest.TestCase):
    # Synthetic signatures: the body (with a RIP-relative load) and three callers, each ending in its call.
    SIGS = {
        "kGameThreadBody": "53 48 8B 05 ?? ?? ?? ?? C3",
        "kGameThreadCaller1": "5D 5D E8 ?? ?? ?? ??",
        "kGameThreadCaller2": "5E 5E 5E E8 ?? ?? ?? ??",
        "kGameThreadCaller3": "5F E8 ?? ?? ?? ??",
    }
    OFFSETS = {"kGameThreadBodyBack": 8, "kGameThreadCaller1At": 2, "kGameThreadCaller2At": 3,
               "kGameThreadCaller3At": 1}
    BODY = gt.Body("kGameThreadBody", "kGameThreadBodyBack", FN + 8, FN)
    CALLERS = (
        gt.Caller(1, "kGameThreadCaller1", "kGameThreadCaller1At", 0x1026, 0x1028, 8),   # rel32 0x1029-2c: qword
        gt.Caller(2, "kGameThreadCaller2", "kGameThreadCaller2At", 0x1032, 0x1035, 16),  # rel32 0x1036-39: 16 bytes
        gt.Caller(3, "kGameThreadCaller3", "kGameThreadCaller3At", 0x1043, 0x1044, 16),  # rel32 0x1045-48: 16 bytes
    )

    def _text(self, call2_target=FN, caller1_twice=False):
        text = bytearray(b"\x90" * 0x80)

        def put(rva, data):
            text[rva - 0x1000:rva - 0x1000 + len(data)] = data

        put(FN + 8, b"\x53" + _load(0x400) + b"\xC3")
        put(0x1026, b"\x5D\x5D" + _call(0x1028, FN))
        put(0x1032, b"\x5E\x5E\x5E" + _call(0x1035, call2_target))
        put(0x1043, b"\x5F" + _call(0x1044, FN))
        if caller1_twice:
            put(0x1060, b"\x5D\x5D" + _call(0x1062, FN))
        return text

    def _run(self, text, callers=None):
        out = io.StringIO()
        blob = _pe([(".text", 0x1000, bytes(text), TEXT)])
        ok = gt.check(blob, self.SIGS, self.OFFSETS, self.BODY, callers or self.CALLERS, out)
        return ok, out.getvalue()

    def test_all_ok(self):
        ok, text = self._run(self._text())
        self.assertTrue(ok, text)
        self.assertIn("ok   game_thread_fn: kGameThreadBody once at 0x1018 -> fn 0x1010", text)
        self.assertIn("ok   game_thread_site1: kGameThreadCaller1 once at 0x1026, site 0x1028: E8 -> 0x1010 (fn); "
                      "8-byte block 0x1028", text)
        self.assertIn("16-byte block 0x1030", text)
        self.assertIn("16-byte block 0x1040", text)

    def test_call_to_other_target_fails(self):
        ok, text = self._run(self._text(call2_target=0x1070))
        self.assertFalse(ok)
        self.assertIn("FAIL game_thread_site2", text)
        self.assertIn("-> 0x1070 (not fn 0x1010)", text)
        self.assertIn("ok   game_thread_site1", text)

    def test_caller_twice_fails(self):
        ok, text = self._run(self._text(caller1_twice=True))
        self.assertFalse(ok)
        self.assertIn("FAIL sig kGameThreadCaller1: 2+ match(es)", text)

    def test_block_overlapping_ws_bytes_fails(self):
        # A caller whose call sits inside the function's first 8 bytes: its rel32's qword is [FN, FN + 8).
        text = self._text()
        text[FN - 0x1000:FN - 0x1000 + 6] = b"\x66" + _call(FN + 1, FN)
        sigs = dict(self.SIGS, kGameThreadCaller3="66 E8 ?? ?? ?? ??")
        callers = self.CALLERS[:2] + (gt.Caller(3, "kGameThreadCaller3", "kGameThreadCaller3At", FN, FN + 1, 8),)
        out = io.StringIO()
        ok = gt.check(_pe([(".text", 0x1000, bytes(text), TEXT)]), sigs, self.OFFSETS, self.BODY, callers, out)
        self.assertFalse(ok)
        self.assertIn("overlaps Worldsmith's bytes 0x1010-0x1017", out.getvalue())

    def test_site_elsewhere_fails(self):
        callers = self.CALLERS[:2] + (gt.Caller(3, "kGameThreadCaller3", "kGameThreadCaller3At", 0x1043, 0x1045, 16),)
        ok, text = self._run(self._text(), callers)
        self.assertFalse(ok)
        self.assertIn("DIFFERS", text)


if __name__ == "__main__":
    unittest.main()
