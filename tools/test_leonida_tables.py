# SPDX-License-Identifier: GPL-3.0-or-later
"""Unit tests for tools/leonida_tables.py on synthetic LDT1 data (no Leonida bytes).

Run from the repository root: python -I -m unittest discover -s tools -p "test_*.py"
"""
import contextlib
import hashlib
import io
import os
import struct
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import leonida_tables as lt  # noqa: E402

BLOCK = 0x200


def _block(records):
    """One 0x200-byte block: u16 record count, the packed records, zero padding."""
    body = struct.pack("<H", len(records)) + b"".join(records)
    assert len(body) <= BLOCK
    return body + bytes(BLOCK - len(body))


def _keyed(key, text_hash, label):
    """A record of the layout LDT1 sections 0 and 1 use: u32 key, u32 text hash, NUL-terminated label."""
    return struct.pack("<II", key, text_hash) + label.encode("utf-8") + b"\0"


SEC0_LABELS = ["Jacket Bomber 004", "", "Empeños"]
SEC1_LABELS = ["SWAT 7", "Day Release 007", "Slam Dunk 00"]


def synthetic_blob(magic=b"LDT1"):
    """Header block + two sections of one block each, three records per section."""
    blocks = [
        _block([_keyed(0x10 + i, 0, s) for i, s in enumerate(SEC0_LABELS)]),
        _block([_keyed(0x100 + i, 0xAB, s) for i, s in enumerate(SEC1_LABELS)]),
    ]
    size = BLOCK * (1 + len(blocks))
    header = magic + struct.pack("<IIII", size, 0x12345678, BLOCK, 2) + struct.pack("<IIII", 1, 1, 2, 1)
    header += bytes(BLOCK - len(header))
    return header + b"".join(blocks)


class ParseHeader(unittest.TestCase):
    def test_parse_header_counts(self):
        secs = lt.parse_header(synthetic_blob())
        self.assertEqual(len(secs), 2)
        self.assertEqual([(s.index, s.offset, s.count) for s in secs], [(0, 0x200, 3), (1, 0x400, 3)])
        self.assertEqual([s.kind for s in secs], ["outfit_items", "ready_outfits"])
        self.assertEqual([s.record_size for s in secs], [8, 8])

    def test_bad_magic_refused(self):
        with self.assertRaises(ValueError):
            lt.parse_header(synthetic_blob(magic=b"LDT2"))


class Labels(unittest.TestCase):
    def test_decode_label_non_ascii(self):
        self.assertEqual(lt.decode_label("Empeños".encode("utf-8")), "Empeños")

    def test_read_records_order(self):
        blob = synthetic_blob()
        s0, s1 = lt.parse_header(blob)
        r0 = lt.read_records(blob, s0)
        self.assertEqual([r["label"] for r in r0], SEC0_LABELS)
        self.assertEqual([r["key"] for r in r0], [0x10, 0x11, 0x12])
        self.assertEqual([r["label"] for r in lt.read_records(blob, s1)], SEC1_LABELS)
        self.assertEqual({r["text_hash"] for r in lt.read_records(blob, s1)}, {0xAB})


class LoadLdt1(unittest.TestCase):
    def _temp(self, data):
        fd, path = tempfile.mkstemp(suffix=".elf")
        with os.fdopen(fd, "wb") as f:
            f.write(data)
        self.addCleanup(os.remove, path)
        return path

    def test_wrong_sha_refused(self):
        data = b"not the Leonida loader"
        path = self._temp(data)
        found = hashlib.sha256(data).hexdigest().upper()
        with self.assertRaises(ValueError) as cm:
            lt.load_ldt1(path)
        self.assertIn(found, str(cm.exception))

    def test_bad_magic_in_file_refused(self):
        blob = bytearray(lt.LDT1_SIZE)
        blob[0:4] = b"LDTX"
        data = bytes(lt.LDT1_OFFSET) + bytes(blob)
        path = self._temp(data)
        saved = lt.KNOWN_SHA256
        lt.KNOWN_SHA256 = hashlib.sha256(data).hexdigest().upper()
        self.addCleanup(setattr, lt, "KNOWN_SHA256", saved)
        with self.assertRaises(ValueError):
            lt.load_ldt1(path)


class OverlapAndBlocks(unittest.TestCase):
    def test_unkeyed_section_over_two_blocks(self):
        """Section 4 (models) is unkeyed: a record's key is its index in the section, counted across blocks."""
        recs = [struct.pack("<I", 0) + s.encode() + b"\0" for s in ("a", "b", "c", "d", "e")]
        blocks = [_block(recs[:2]), _block(recs[2:])]
        blob = _blob_with_sections({4: blocks})
        (s4,) = [s for s in lt.parse_header(blob) if s.index == 4]
        self.assertEqual(s4.count, 5)
        out = lt.read_records(blob, s4)
        self.assertEqual([r["label"] for r in out], list("abcde"))
        self.assertEqual([r["key"] for r in out], [0, 1, 2, 3, 4])

    def test_overlapping_sections_refused(self):
        blob = bytearray(synthetic_blob())
        # section 1 now starts at block 1, the block section 0 already owns
        struct.pack_into("<II", blob, 0x14 + 8, 1, 1)
        with self.assertRaises(ValueError):
            lt.parse_header(bytes(blob))


def _blob_with_sections(by_index):
    """A synthetic LDT1 whose header names sections 0..max(by_index); sections not in by_index own no blocks."""
    n = max(by_index) + 1
    nxt = 1
    pairs, body = [], []
    for i in range(n):
        blocks = by_index.get(i, [])
        pairs.append((nxt, len(blocks)))
        nxt += len(blocks)
        body += blocks
    header = b"LDT1" + struct.pack("<IIII", BLOCK * nxt, 0x12345678, BLOCK, n)
    header += b"".join(struct.pack("<II", a, b) for a, b in pairs)
    return header + bytes(BLOCK - len(header)) + b"".join(body)


# ---- gen / check on a synthetic loader ELF --------------------------------------------------------------------

_PLACES = [  # (label, suffix, x, y, z)
    ("Bar - Vice Beach #1", "#1", 1.5, -2.25, 8.0),
    ("Bar - Vice Beach #2", "#2", 100.125, 3588.948, -100000.0),
    ('Clip &amp; "Fade" \\ Empe\u00f1os', "", -6360.0371, 0.1, 0.0),
    ("Last", "", 1.0e9, 3.14159, 12.5),
]
_SECRETS = [("Angel (bronze)", "(bronze)", -9278.448, 3916.4729, 3.925), ("Hat (green)", "(green)", 1.0, 2.0, 3.0)]
_MODELS = [("Lucia Caminos", 0x6B13B6B43F959856), ("Mandy", 0x95460BFDB3907738), ("Navy Combat (M)", 0x3FDCA8BFD9F800AE)]
_PARTS = [(0x0025DEA7, "Buccaneer Exhaust Mu 18"), (0x01000000, "Rim Race 33"), (0xF0000000, "Tyre Drift 2")]
_LDT1_AT = 0x10000
_MENU_BASE = 0x1000  # synthetic: menu vaddr 0x100 is at file offset 0x1000 + 0x100
_POOL, _PLACE_CATS, _SECRET_CATS, _MODEL_CATS, _KEYS = 0x300, 0x400, 0x480, 0x500, 0x600
_NAME_OFFSETS = {_PLACE_CATS: 0x700, _SECRET_CATS: 0x720, _MODEL_CATS: 0x740}


def _f32(v):
    return struct.unpack("<f", struct.pack("<f", v))[0]


def _place_rec(r):
    label, suffix, x, y, z = r
    return struct.pack("<ffffII", x, y, z, 1.0e9, 0x11, 0x22) + label.encode() + b"\0" + suffix.encode() + b"\0"


def synthetic_elf():
    """(bytes, ldt1 size): a file with LDT1 at _LDT1_AT and the menu tables, laid out as the module constants say."""
    places = [_place_rec(r) for r in _PLACES]
    secrets = [_place_rec(r) for r in _SECRETS]
    models = [struct.pack("<I", 0x2562D88F) + s.encode() + b"\0" for s, _ in _MODELS]
    parts = [struct.pack("<I", k) + s.encode() + b"\0" for k, s in _PARTS]
    ldt1 = _blob_with_sections({2: [_block(places)], 3: [_block(secrets)], 4: [_block(models)], 9: [_block(parts)]})
    data = bytearray(_LDT1_AT + len(ldt1))
    data[_LDT1_AT:] = ldt1

    def put(vaddr, raw):
        data[_MENU_BASE + vaddr:_MENU_BASE + vaddr + len(raw)] = raw

    pool = bytearray()
    names = {}

    def name(s):
        if s not in names:
            names[s] = len(pool)
            pool.extend(s.encode() + b"\0")
        return names[s]

    cats = {  # table -> [(name, start, count, u32_0, hash)]
        _PLACE_CATS: [("Strip Clubs", 0, 1, 73, 5), ("Nightclubs", 1, 3, 221, 6)],
        _SECRET_CATS: [("Cards: Club de F\u00fatbol", 0, 2, 1, 2)],
        _MODEL_CATS: [("Main Characters", 0, 1, 27, 0), ("Police &amp; Services", 1, 2, 9, 0)],
    }
    for table, rows in cats.items():
        for i, (nm, st, ct, u0, h) in enumerate(rows):
            put(table + 12 * i, struct.pack("<IHHI", u0, st, ct, h))
            put(_NAME_OFFSETS[table] + 2 * i, struct.pack("<H", name(nm)))
    put(_POOL, bytes(pool))
    for i, (_, key) in enumerate(_MODELS):
        put(_KEYS + 12 * i, struct.pack("<QI", key, 0xDEAD))
    return bytes(data), len(ldt1)


class GenBase(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        data, size = synthetic_elf()
        self.elf = os.path.join(self.tmp.name, "loader.elf")
        Path(self.elf).write_bytes(data)
        patches = {
            "KNOWN_SHA256": hashlib.sha256(data).hexdigest().upper(), "LDT1_OFFSET": _LDT1_AT, "LDT1_SIZE": size,
            "MENU_FILE_BASE": _MENU_BASE, "MENU_NAME_POOL": _POOL, "MODEL_KEYS": _KEYS, "MODEL_COUNT": len(_MODELS),
            "PLACE_CATEGORIES": lt.MenuCategories(_PLACE_CATS, 2, _NAME_OFFSETS[_PLACE_CATS]),
            "SECRET_CATEGORIES": lt.MenuCategories(_SECRET_CATS, 1, _NAME_OFFSETS[_SECRET_CATS]),
            "MODEL_CATEGORIES": lt.MenuCategories(_MODEL_CATS, 2, _NAME_OFFSETS[_MODEL_CATS]),
        }
        for k, v in patches.items():
            self.addCleanup(setattr, lt, k, getattr(lt, k))
            setattr(lt, k, v)

    def _gen(self, name):
        out = os.path.join(self.tmp.name, name)
        paths = lt.gen(self.elf, out)
        return out, paths


class GenCheck(GenBase):
    def test_gen_deterministic(self):
        a, pa = self._gen("a")
        b, pb = self._gen("b")
        self.assertEqual([os.path.basename(p) for p in pa], ["category.h", "places.h", "models.h", "parts.h"])
        self.assertEqual([os.path.basename(p) for p in pb], ["category.h", "places.h", "models.h", "parts.h"])
        for x, y in zip(pa, pb):
            self.assertEqual(Path(x).read_bytes(), Path(y).read_bytes())
        text = Path(pa[1]).read_text(encoding="utf-8")
        self.assertIn("SPDX-License-Identifier: GPL-3.0-or-later", text)
        self.assertIn("generated by tools/leonida_tables.py; do not edit", text)
        self.assertIn(lt.KNOWN_SHA256, text)
        self.assertIn("LDT1 section 2", text)
        self.assertIn("Menu table 0x400", text)  # the category table's address

    def test_gen_escapes_labels(self):
        _, paths = self._gen("a")
        text = Path(paths[1]).read_text(encoding="utf-8")
        self.assertTrue(text.isascii())  # non-ASCII bytes are octal escapes, immune to the compiler's source charset
        self.assertIn('"Clip & \\"Fade\\" \\\\ Empe\\303\\261os"', text)  # "&amp;" is unescaped; ", \ and the n-tilde bytes are escaped

    def test_duplicate_base_labels_kept(self):
        _, paths = self._gen("a")
        text = Path(paths[1]).read_text(encoding="utf-8")
        i1 = text.index('"Bar - Vice Beach #1"')
        i2 = text.index('"Bar - Vice Beach #2"')
        self.assertLess(i1, i2)

    def test_records_and_categories(self):
        _, paths = self._gen("a")
        text = Path(paths[1]).read_text(encoding="utf-8")
        self.assertIn('{"Bar - Vice Beach #2", 100.125f, 3588.948f, -100000.0f},', text)
        self.assertIn('{"Strip Clubs", 0, 1},', text)
        self.assertIn('{"Cards: Club de F\\303\\272tbol", 0, 2},', text)  # the secrets category title
        self.assertIn("{\"Last\", 1000000000.0f, 3.14159f", text)  # plain positional spelling of the shortest round-tripping decimal
        models = Path(paths[2]).read_text(encoding="utf-8")
        self.assertIn('{"Mandy", 0x95460BFDB3907738ull},', models)
        self.assertIn('{"Police & Services", 1, 2},', models)  # "&amp;" unescaped

    def test_parts_header(self):
        _, paths = self._gen("a")
        parts = Path(paths[3]).read_text(encoding="utf-8")
        self.assertIn('{0x0025DEA7u, "Buccaneer Exhaust Mu 18"},', parts)
        self.assertLess(parts.index("0x0025DEA7u"), parts.index("0xF0000000u"))  # key order
        self.assertIn("LDT1 section 9", parts)

    def test_gen_refuses_wrong_category_tiling(self):
        lt.PLACE_CATEGORIES = lt.MenuCategories(_PLACE_CATS, 1, _NAME_OFFSETS[_PLACE_CATS])  # covers 1 of 4 records
        with self.assertRaises(ValueError):
            self._gen("a")

    def test_check_accepts_crlf_checkout(self):
        out, paths = self._gen("a")
        for p in paths:
            Path(p).write_bytes(Path(p).read_bytes().replace(b"\n", b"\r\n"))
        self.assertEqual(lt.check(self.elf, out), 0)

    def test_check_detects_change(self):
        out, paths = self._gen("a")
        with contextlib.redirect_stdout(io.StringIO()) as buf:
            self.assertEqual(lt.check(self.elf, out), 0)
        raw = bytearray(Path(paths[2]).read_bytes())
        raw[raw.index(b"Mandy")] ^= 0x01
        Path(paths[2]).write_bytes(bytes(raw))
        with contextlib.redirect_stdout(io.StringIO()) as buf:
            self.assertEqual(lt.check(self.elf, out), 1)
        self.assertIn("models.h", buf.getvalue())


# ---- vehicle table ---------------------------------------------------------------------------------------------

REAL_ELF = Path(__file__).resolve().parent.parent / "reference" / "leonida-v0.6" / "LeonidaLoader_v0.6.elf"
_VEH, _VPOOL, _VCLS = 0x800, 0x900, 0xA00
_VEH_ROWS = [  # model name, label, class, flags, pool name ('' for none)
    ("emerus", 0x4EE74355, 0, 0, ""),
    ("journey", 0x11111111, 0, 4, "Camper"),
    ("tram", 0x22222222, 1, 2, ""),
]


def _veh_menu(rows=_VEH_ROWS, classes=((0, 2), (2, 1)), titles=("Super", "Trains")):
    """(bytes, menu base): a blob with kVeh, the name pool and kVehClass at _VEH, _VPOOL and _VCLS."""
    data = bytearray(0x2000)
    pool = bytearray(b"\0")
    where = {}

    def add(s):
        where.setdefault(s, len(pool))
        if where[s] == len(pool):
            pool.extend(s.encode() + b"\0")
        return where[s]

    cls_names = [add(t) for t in titles]
    for i, (name, label, cls, flags, nm) in enumerate(rows):
        struct.pack_into("<QIBBH", data, _MENU_BASE + _VEH + 16 * i, lt.model_key(name), label, cls, flags,
                         add(nm) if nm else 0)
    for i, ((first, count), n) in enumerate(zip(classes, cls_names)):
        struct.pack_into("<HHII", data, _MENU_BASE + _VCLS + 12 * i, first, count, n, 0x100 + i)
    data[_MENU_BASE + _VPOOL:_MENU_BASE + _VPOOL + len(pool)] = pool
    return bytes(data)


class VehicleKeys(unittest.TestCase):
    def test_model_key_vectors(self):
        self.assertEqual(lt.model_key("player_story000_00"), 0x6B13B6B43F959856)
        self.assertEqual(lt.model_key("prop_am_gurney_01a"), 0x69A90EE1885248A2)
        self.assertEqual(lt.model_key("emerus"), 0x9132B1FA6B156C7C)
        self.assertEqual(lt.model_key("journey"), 0x21D5061307A28EDC)
        self.assertEqual(lt.model_key("a"), 0x85555565F6597889)
        self.assertEqual(lt.model_key("abcdefghijklmnopq"), 0x7564747F88BDA657)  # 17 bytes: one block plus a tail
        self.assertEqual(lt.model_key("EMERUS"), lt.model_key("emerus"))


class VehicleTables(unittest.TestCase):
    def setUp(self):
        for k, v in {"MENU_FILE_BASE": _MENU_BASE, "VEH_TABLE": _VEH, "VEH_POOL": _VPOOL, "VEH_CLASSES": _VCLS,
                     "VEH_COUNT": 3, "VEH_CLASS_COUNT": 2}.items():
            self.addCleanup(setattr, lt, k, getattr(lt, k))
            setattr(lt, k, v)

    def test_read_vehicles_from_synthetic_menu(self):
        recs = lt.read_vehicles(_veh_menu())
        self.assertEqual([(r["model"], r["label"], r["cls"], r["flags"], r["name"]) for r in recs],
                         [(lt.model_key("emerus"), 0x4EE74355, 0, 0, ""), (lt.model_key("journey"), 0x11111111, 0, 4, "Camper"),
                          (lt.model_key("tram"), 0x22222222, 1, 2, "")])

    def test_read_vehicle_classes(self):
        self.assertEqual(lt.read_vehicle_classes(_veh_menu()),
                         [{"title": "Super", "first": 0, "count": 2, "label": 0x100},
                          {"title": "Trains", "first": 2, "count": 1, "label": 0x101}])

    def test_vehicle_classes_must_tile(self):
        with self.assertRaises(ValueError):  # second class starts at 1, not 2
            lt.read_vehicle_classes(_veh_menu(classes=((0, 2), (1, 1))))
        with self.assertRaises(ValueError):  # counts add to 2, not 3
            lt.read_vehicle_classes(_veh_menu(classes=((0, 1), (1, 1))))

    def test_vehicle_class_of_record_must_be_in_range(self):
        rows = [("emerus", 1, 5, 0, "")] + list(_VEH_ROWS[1:])
        with self.assertRaises(ValueError):
            lt.read_vehicles(_veh_menu(rows=rows))


class VehicleNames(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)

    def _file(self, name, text):
        p = os.path.join(self.tmp.name, name)
        Path(p).write_text(text, encoding="utf-8", newline="")
        return p

    def test_vehicle_names_must_hash_to_key(self):
        p = self._file("vehicles.csv", "vehicle,x\r\nbuffalo,1\r\n")
        with self.assertRaises(lt.SourceError) as cm:
            lt.load_vehicle_names([p], {lt.model_key("emerus")})
        self.assertEqual(str(cm.exception), "no name for key 0x9132B1FA6B156C7C")

    def test_every_key_needs_a_name(self):
        p = self._file("vehicles.csv", "vehicle,x\r\nemerus,1\r\n")
        keys = {lt.model_key("emerus"), lt.model_key("journey")}
        with self.assertRaises(lt.SourceError) as cm:
            lt.load_vehicle_names([p], keys)
        self.assertEqual(str(cm.exception), "no name for key 0x21D5061307A28EDC")

    def test_first_source_wins_and_is_recorded(self):
        a = self._file("first.csv", "vehicle,x\nEmerus,1\nunnamed_21d5061307a28edc,2\n")
        b = self._file("second.tsv", "model\tmm3_lo64\njourney\t0x1\nemerus\t0x2\n")
        keys = {lt.model_key("emerus"), lt.model_key("journey")}
        got = lt.load_vehicle_names([a, b], keys)
        self.assertEqual(got, {lt.model_key("emerus"): ("emerus", "first"), lt.model_key("journey"): ("journey", "second")})

    def test_kerosene_lines(self):
        p = self._file("vehicles.txt", "# comment\nsuper|emerus\nboats|journey|0x0123456789ABCDEF\n\n")
        got = lt.load_vehicle_names([p], {lt.model_key("emerus"), lt.model_key("journey")})
        self.assertEqual({v[0] for v in got.values()}, {"emerus", "journey"})


class VehicleHeader(GenBase):
    def setUp(self):
        super().setUp()
        for k, v in {"VEH_TABLE": _VEH, "VEH_POOL": _VPOOL, "VEH_CLASSES": _VCLS, "VEH_COUNT": 3,
                     "VEH_CLASS_COUNT": 2}.items():
            self.addCleanup(setattr, lt, k, getattr(lt, k))
            setattr(lt, k, v)
        data = bytearray(Path(self.elf).read_bytes())
        menu = _veh_menu()
        data[_MENU_BASE + _VEH:_MENU_BASE + _VCLS + 0x40] = menu[_MENU_BASE + _VEH:_MENU_BASE + _VCLS + 0x40]
        Path(self.elf).write_bytes(bytes(data))
        self.addCleanup(setattr, lt, "KNOWN_SHA256", lt.KNOWN_SHA256)
        lt.KNOWN_SHA256 = hashlib.sha256(data).hexdigest().upper()
        self.csv = os.path.join(self.tmp.name, "vehicles.csv")
        Path(self.csv).write_text("vehicle,x\nemerus,1\ntram,1\nunnamed_21d5061307a28edc,1\n", encoding="utf-8")
        self.tsv = os.path.join(self.tmp.name, "vehicles.tsv")
        Path(self.tsv).write_text("model\tmm3_lo64\njourney\t0x21D5061307A28EDC\n", encoding="utf-8")

    def test_gen_vehicles_header_deterministic(self):
        pa = lt.gen(self.elf, os.path.join(self.tmp.name, "a"), [self.csv, self.tsv])
        pb = lt.gen(self.elf, os.path.join(self.tmp.name, "b"), [self.csv, self.tsv])
        self.assertEqual([os.path.basename(p) for p in pa][-1], "vehicles.h")
        a, b = (Path(p[-1]).read_bytes() for p in (pa, pb))
        self.assertEqual(a, b)
        text = a.decode("ascii")
        self.assertIn('{"emerus", 0x9132B1FA6B156C7Cull, 0x4EE74355u, 0, 0, ""},', text)
        self.assertIn('{"journey", 0x21D5061307A28EDCull, 0x11111111u, 0, 4, "Camper"},', text)
        self.assertIn('{"Trains", 2, 1, 0x00000101u},', text)
        self.assertIn("Leonida data + model identifiers; no game text", text)
        self.assertIn("game export 2, gta6master 1", text)
        self.assertIn(lt.KNOWN_SHA256, text)

    def test_credit_comments_use_the_plan_form(self):
        # Plan Global Constraints: `from vicehook (MIT, Ethan Aldrich): ...` and `from gta6master (MIT): ...`.
        paths = lt.gen(self.elf, os.path.join(self.tmp.name, "cr"), [self.csv, self.tsv])
        header = Path(paths[-1]).read_text(encoding="ascii")
        source = Path(lt.__file__).read_text(encoding="utf-8")
        for name, text in (("vehicles.h", header), ("leonida_tables.py", source)):
            self.assertIn("from vicehook (MIT, Ethan Aldrich): ", text, name)
            self.assertIn("from gta6master (MIT): ", text, name)
            self.assertNotRegex(text, r"from vicehook \((?!MIT, Ethan Aldrich\): )", name)

    def test_vehicles_not_written_without_names(self):
        paths = lt.gen(self.elf, os.path.join(self.tmp.name, "n"))
        self.assertNotIn("vehicles.h", [os.path.basename(p) for p in paths])

    def test_check_covers_vehicles(self):
        out = os.path.join(self.tmp.name, "c")
        lt.gen(self.elf, out, [self.csv, self.tsv])
        self.assertEqual(lt.check(self.elf, out, [self.csv, self.tsv]), 0)
        (Path(out) / "vehicles.h").write_bytes(b"x")
        with contextlib.redirect_stdout(io.StringIO()) as buf:
            self.assertEqual(lt.check(self.elf, out, [self.csv, self.tsv]), 1)
        self.assertIn("vehicles.h", buf.getvalue())


@unittest.skipUnless(REAL_ELF.is_file(), "reference/leonida-v0.6/LeonidaLoader_v0.6.elf not present")
class RealVehicles(unittest.TestCase):
    def test_real_loader_vehicles(self):
        data = lt.read_loader(str(REAL_ELF))
        recs, classes = lt.read_vehicles(data), lt.read_vehicle_classes(data)
        self.assertEqual((len(recs), len(classes)), (327, 24))
        self.assertEqual(classes[0]["title"], "Super")
        self.assertEqual(classes[-1]["title"], "Trains")
        self.assertEqual([c["count"] for c in classes],
                         [7, 13, 9, 15, 14, 34, 4, 19, 24, 6, 14, 19, 8, 32, 12, 11, 4, 3, 11, 7, 10, 14, 28, 9])
        r = recs[0]
        self.assertEqual((r["model"], r["label"], r["cls"], r["flags"], r["name"]), (0x9132B1FA6B156C7C, 0x4EE74355, 0, 0, ""))
        self.assertEqual(recs[88]["name"], "Transgressor")
        self.assertEqual((recs[290]["cls"], recs[290]["flags"], recs[290]["name"]), (22, 1, "Advert Trailer"))
        self.assertEqual(sum(1 for r in recs if r["name"]), 41)


if __name__ == "__main__":
    unittest.main()
