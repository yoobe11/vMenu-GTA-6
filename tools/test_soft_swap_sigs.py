# SPDX-License-Identifier: GPL-3.0-or-later
"""Unit tests for tools/soft_swap_sigs.py on synthetic PE images (no game bytes).

Run from the repository root: python -I -m unittest discover -s tools -p "test_*.py"
"""
import io
import struct
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import soft_swap_sigs as ss  # noqa: E402


def _concrete(pattern, fill=0xCC):
    return bytes(fill if t in ("?", "??") else int(t, 16) for t in pattern.split())


def _pe(sections):
    """A minimal PE32+ file: sections = [(name, rva, bytes, characteristics)], raw data from file offset 0x400."""
    pe = 0x80
    opt_size = 0xF0
    head = bytearray(0x400)
    head[0:2] = b"MZ"
    struct.pack_into("<I", head, 0x3C, pe)
    head[pe:pe + 4] = b"PE\0\0"
    struct.pack_into("<H", head, pe + 6, len(sections))
    struct.pack_into("<H", head, pe + 20, opt_size)
    raw = 0x400
    body = b""
    for i, (name, rva, data, ch) in enumerate(sections):
        h = pe + 24 + opt_size + 40 * i
        head[h:h + 8] = name.encode().ljust(8, b"\0")
        struct.pack_into("<IIII", head, h + 8, len(data), rva, len(data), raw + len(body))
        struct.pack_into("<I", head, h + 36, ch)
        body += data
    return bytes(head) + body


TEXT = 0x60000020  # code, execute, read
DATA = 0xC0000040  # initialized data, read, write


def _load(disp):
    """mov rax, [rip + disp]"""
    return b"\x48\x8B\x05" + struct.pack("<i", disp)


class SourceParsing(unittest.TestCase):
    def test_reads_the_repository_constants(self):
        sigs = ss.read_sigs(ss.ADDRESSES_CPP.read_text(encoding="utf-8"))
        offsets = ss.read_offsets(ss.ADDRESSES_H.read_text(encoding="utf-8"))
        for f in ss.FIELDS:
            self.assertIn(f.sig, sigs, f.name)
            self.assertIn(f.at, offsets, f.name)
            ss.pattern_regex(sigs[f.sig])  # well formed
        self.assertEqual(offsets["kSoftSwapRipDispAt"], 3)
        self.assertEqual(offsets["kSoftSwapRipLen"], 7)

    def test_map_rvas_are_labelled_derived(self):
        # Worldsmith's source has no map constant: the map and its count are derived through its model_by_hash.
        for f in ss.FIELDS:
            if f.name in ("model_map", "model_map_count"):
                self.assertTrue(f.source.startswith("derived via Worldsmith's model_by_hash at 0xbf810"), f.source)

    def test_joins_adjacent_literals(self):
        cpp = 'const char* const kSoftSwapX =\n    "48 8B "\n    "?? 05";\nconst char* const kOther = "90";'
        self.assertEqual(ss.read_sigs(cpp), {"kSoftSwapX": "48 8B ?? 05"})

    def test_reads_offsets(self):
        h = "inline constexpr uintptr_t kSoftSwapA = 0x1f;\ninline constexpr int kSoftSwapB = 7;"
        self.assertEqual(ss.read_offsets(h), {"kSoftSwapA": 0x1F, "kSoftSwapB": 7})

    def test_bad_token_is_an_error(self):
        with self.assertRaises(ss.SourceError):
            ss.pattern_regex("48 XY")
        with self.assertRaises(ss.SourceError):
            ss.pattern_regex("")


class Scanning(unittest.TestCase):
    def test_only_executable_sections_count(self):
        pat = "11 22 ?? 44"
        blob = _pe([(".text", 0x1000, b"\x90" * 8 + _concrete(pat) + b"\x90" * 8, TEXT),
                    (".data", 0x2000, _concrete(pat), DATA)])
        self.assertEqual(ss.find_all(ss.load_sections(blob), pat), [0x1008])

    def test_overlapping_matches_count_twice(self):
        blob = _pe([(".text", 0x1000, b"\xAA\xAA\xAA", TEXT)])
        self.assertEqual(ss.find_all(ss.load_sections(blob), "AA AA"), [0x1000, 0x1001])

    def test_rip_target(self):
        blob = _pe([(".text", 0x1000, b"\x90" * 0x10 + _load(0x100) + _load(-0x2000), TEXT)])
        secs = ss.load_sections(blob)
        self.assertEqual(ss.rip_target(secs, 0x1010, 3, 7), 0x1017 + 0x100)
        self.assertIsNone(ss.rip_target(secs, 0x1017, 3, 7))  # below the image start
        self.assertIsNone(ss.rip_target(secs, 0x101C, 3, 7))  # displacement past the section end
        self.assertIsNone(ss.rip_target(secs, 0x1010, 3, 6))  # bad geometry


class Check(unittest.TestCase):
    # Two synthetic signatures; field A sits at +2 of SIG_A, B at +0 of SIG_B.
    SIGS = {"kSoftSwapA": "C3 C3 48 8B 05 ?? ?? ?? ?? 5A", "kSoftSwapB": "48 8B 05 ?? ?? ?? ?? 5B"}
    OFFSETS = {"kSoftSwapAAt": 2, "kSoftSwapBAt": 0, "kSoftSwapRipDispAt": 3, "kSoftSwapRipLen": 7}
    FIELDS = (ss.Field("a", "kSoftSwapA", "kSoftSwapAAt", 0x1002 + 7 + 0x3000, "test"),
              ss.Field("b", "kSoftSwapB", "kSoftSwapBAt", 0x1020 + 7 + 0x4000, "test"))

    def _blob(self, extra_b=False):
        text = bytearray(b"\x90" * 0x40)
        text[0:10] = b"\xC3\xC3" + _load(0x3000) + b"\x5A"
        text[0x20:0x28] = _load(0x4000) + b"\x5B"
        if extra_b:
            text[0x30:0x38] = _load(0x4000) + b"\x5B"
        return _pe([(".text", 0x1000, bytes(text), TEXT)])

    def _run(self, blob, sigs=None, fields=None, start=None):
        out = io.StringIO()
        ok = ss.check(blob, sigs or self.SIGS, self.OFFSETS, fields or self.FIELDS, start or {}, out)
        return ok, out.getvalue()

    def test_all_unique_and_equal_passes(self):
        ok, text = self._run(self._blob(), start={"kSoftSwapA": 0x1000})
        self.assertTrue(ok, text)
        self.assertNotIn("FAIL", text)
        self.assertIn("a: load at 0x1002 -> data 0x4009", text)

    def test_twice_fails(self):
        ok, text = self._run(self._blob(extra_b=True))
        self.assertFalse(ok)
        self.assertIn("FAIL sig kSoftSwapB: 2+ match(es)", text)
        self.assertIn("FAIL b: no unique match", text)

    def test_different_rva_fails(self):
        fields = (self.FIELDS[0], ss.Field("b", "kSoftSwapB", "kSoftSwapBAt", 0x1234, "test"))
        ok, text = self._run(self._blob(), fields=fields)
        self.assertFalse(ok)
        self.assertIn("DIFFERS", text)

    def test_signature_away_from_worldsmiths_function_fails(self):
        ok, text = self._run(self._blob(), start={"kSoftSwapA": 0x1004})
        self.assertFalse(ok)
        self.assertIn("Worldsmith function 0x1004 DIFFERS", text)

    def test_missing_signature_fails(self):
        ok, text = self._run(self._blob(), sigs={"kSoftSwapA": self.SIGS["kSoftSwapA"]})
        self.assertFalse(ok)
        self.assertIn("FAIL kSoftSwapB: not in addresses.cpp", text)


if __name__ == "__main__":
    unittest.main()
