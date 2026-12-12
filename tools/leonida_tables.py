#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Developer aid: read Leonida v0.6's data table "LDT1" out of the git-ignored loader ELF.

Not shipped; stdlib only; contains no Leonida bytes. The map it follows is docs/leonida-tables.md.

  python -I tools/leonida_tables.py map <LeonidaLoader_v0.6.elf>
      one line per section: index, kind, LDT1 offset, record count, first and last record labels
  python -I tools/leonida_tables.py gen <LeonidaLoader_v0.6.elf> <out dir> [--vehicle-names <file> ...]
      write src/features/leonida_tables/{category,places,models,parts}.h (committed, so nobody needs the ELF to
      build); with --vehicle-names also vehicles.h (Leonida's vehicle table, model names checked by hash)
  python -I tools/leonida_tables.py check <LeonidaLoader_v0.6.elf> <out dir> [--vehicle-names <file> ...]
      exit 0 when the headers in <out dir> are what gen would write, else 1 and the differing paths

Format (docs/leonida-tables.md; read in Leonida's menu ELF at menu 0x46b0c-0x46b44 and 0x5bc3a):
- LDT1 is 0x200-byte blocks. Block 0 is the header: "LDT1", u32 size, u32 data sum (the menu only compares it
  with its own constant 0x824f60f1), u32 block size 0x200, u32 section count, then per section a u32 start
  block and a u32 block count.
- Every other block: u16 record count, then the records packed, then zero padding. A record never crosses a
  block. A record is a fixed part (LAYOUTS) followed by NUL-terminated UTF-8 strings.
- Keyed sections start each record with a u32 key (ascending); in the other sections a record's key is its index
  in the section. The menu finds a record by key: binary search over its own copy of each block's first key
  (menu 0xf0820), then a walk through the block.
"""
import argparse
import csv
import hashlib
import math
import struct
import sys
from dataclasses import dataclass
from decimal import Decimal
from pathlib import Path

# SHA-256 of reference/leonida-v0.6/LeonidaLoader_v0.6.elf (measured 2026-12-09). load_ldt1 refuses other files.
KNOWN_SHA256 = "C4024DA2A8E6E1958FB61C83DE31E1427DDCE7D9740F81F20DB515CD6A8DCCF0"
LDT1_OFFSET = 0xC7AC70
LDT1_SIZE = 0xAD200

# The menu image embedded in the same loader: menu vaddr + MENU_FILE_BASE = loader file offset (docs/leonida-tables.md).
# The model keys and the category tables live there, not in LDT1.
MENU_FILE_BASE = 0x4FF5D0
MENU_NAME_POOL = 0x1035C0  # category names: NUL-terminated UTF-8 at this vaddr + a u16 offset
MODEL_KEYS = 0xEA750  # menu vaddr: one 12-byte entry per model (u64 key, u32 not needed); entry i = LDT1 section 4 record i
MODEL_COUNT = 1664

# The vehicle table (docs/spawn-vehicle-map.md section 4), also in the menu image.
VEH_TABLE = 0xF1E30  # menu vaddr of kVeh: 327 x {u64 model; u32 label; u8 cls; u8 flags; u16 name}
VEH_POOL = 0xF32A0  # name pool: class names, then Leonida's 41 vehicle names (u16 offsets)
VEH_CLASSES = 0xFA130  # kVehClass: 24 x {u16 first; u16 count; u32 name; u32 label}
VEH_COUNT, VEH_CLASS_COUNT = 327, 24


@dataclass(frozen=True)
class MenuCategories:
    """A category table in the menu image: 12-byte entries {u32 (unused here), u16 first record, u16 count, u32 text
    hash}; the name of entry i is the string at MENU_NAME_POOL + the u16 at names + 2 * i."""
    table: int  # menu vaddr
    count: int
    names: int  # menu vaddr of the u16 name offsets


PLACE_CATEGORIES = MenuCategories(0x102510, 50, 0x103BA0)  # records of LDT1 section 2
SECRET_CATEGORIES = MenuCategories(0x102770, 26, 0x103C10)  # section 3
MODEL_CATEGORIES = MenuCategories(0xFB5E0, 17, 0x1040C0)  # section 4

BLOCK = 0x200
MAGIC = b"LDT1"
_HEADER = struct.Struct("<4sIIII")  # magic, size, data sum, block size, section count


@dataclass(frozen=True)
class Layout:
    kind: str
    fixed: tuple  # (field name, struct format) in record order; formats are little-endian, no padding
    strings: tuple  # names of the NUL-terminated strings that follow the fixed part
    keyed: bool  # the first fixed field is the record's key; otherwise the key is the record index


# Per-section layout, by section index. Fixed size, string count and keyed flag are the menu's own section table
# (menu 0xf1dc0, 10 bytes per section; keyed = section index outside 2..6, menu 0x5bd8b). Field names: see
# docs/leonida-tables.md, which cites the menu code that reads each field.
LAYOUTS = (
    Layout("outfit_items", (("key", "I"), ("text_hash", "I")), ("label",), True),
    Layout("ready_outfits", (("key", "I"), ("text_hash", "I")), ("label",), True),
    Layout("places", (("x", "f"), ("y", "f"), ("z", "f"), ("f32_0c", "f"), ("text_hash", "I"),
                      ("text_hash2", "I")), ("label", "suffix"), False),
    Layout("secrets", (("x", "f"), ("y", "f"), ("z", "f"), ("f32_0c", "f"), ("text_hash", "I"),
                       ("text_hash2", "I")), ("label", "suffix"), False),
    Layout("models", (("text_hash", "I"),), ("label",), False),
    Layout("blips", (), ("label",), False),
    Layout("textures", (("u32_0", "I"), ("u16_4", "H"), ("u16_6", "H")), ("label",), False),
    Layout("screen_effects", (("key", "I"),), ("label",), True),
    Layout("outfit_variants", (("key", "I"),), ("label",), True),
    Layout("vehicle_parts", (("key", "I"),), ("label",), True),
)


@dataclass(frozen=True)
class Section:
    index: int
    kind: str  # LAYOUTS[index].kind, or "unknown" past the known sections
    offset: int  # byte offset of the section's first block inside LDT1
    count: int  # number of records (sum of the blocks' u16 counts)
    record_size: int | None  # size of the fixed part before the strings; None when the layout is unknown


def _fixed_struct(layout):
    return struct.Struct("<" + "".join(fmt for _, fmt in layout.fixed))


def decode_label(raw: bytes) -> str:
    """LDT1 strings are UTF-8 (e.g. "Empe\\xc3\\xb1os"); the string ends at the first NUL if one is present.
    Invalid UTF-8 raises UnicodeDecodeError (a ValueError): a label is never guessed."""
    end = raw.find(b"\0")
    return (raw if end < 0 else raw[:end]).decode("utf-8")


def parse_header(blob: bytes) -> list[Section]:
    if len(blob) < BLOCK:
        raise ValueError(f"LDT1: {len(blob)} bytes, shorter than the header block")
    magic, size, _sum, block, n = _HEADER.unpack_from(blob, 0)
    if magic != MAGIC:
        raise ValueError(f"LDT1: bad magic {magic!r}")
    if size != len(blob):
        raise ValueError(f"LDT1: size field {size:#x} != {len(blob):#x} bytes")
    if block != BLOCK:
        raise ValueError(f"LDT1: block size {block:#x}, expected {BLOCK:#x}")
    if _HEADER.size + 8 * n > BLOCK:
        raise ValueError(f"LDT1: {n} sections do not fit the header block")
    nblocks = len(blob) // BLOCK
    out = []
    next_free = 1
    for i in range(n):
        start, count = struct.unpack_from("<II", blob, _HEADER.size + 8 * i)
        if start < next_free or start + count > nblocks:
            raise ValueError(f"LDT1: section {i} blocks {start:#x}+{count:#x} overlap or run past the end")
        next_free = start + count
        records = sum(struct.unpack_from("<H", blob, b * BLOCK)[0] for b in range(start, start + count))
        known = i < len(LAYOUTS)
        out.append(Section(i, LAYOUTS[i].kind if known else "unknown", start * BLOCK, records,
                           _fixed_struct(LAYOUTS[i]).size if known else None))
    return out


def read_records(blob: bytes, s: Section) -> list[dict]:
    """All records of section s in LDT1 order. Each dict holds "key" (the u32 key of a keyed section, else the
    record index) and the fields and strings named in LAYOUTS / docs/leonida-tables.md."""
    if s.record_size is None:
        raise ValueError(f"LDT1: section {s.index} has no known layout")
    layout = LAYOUTS[s.index]
    fixed = _fixed_struct(layout)
    out = []
    off = s.offset
    while len(out) < s.count:
        if off + BLOCK > len(blob):
            raise ValueError(f"LDT1: section {s.index} runs past the end after {len(out)} records")
        end = off + BLOCK
        (n,) = struct.unpack_from("<H", blob, off)
        p = off + 2
        for _ in range(n):
            if p + fixed.size > end:
                raise ValueError(f"LDT1: record at {p:#x} crosses its block")
            rec = dict(zip((name for name, _ in layout.fixed), fixed.unpack_from(blob, p)))
            p += fixed.size
            for name in layout.strings:
                z = blob.find(b"\0", p, end)
                if z < 0:
                    raise ValueError(f"LDT1: string at {p:#x} not terminated inside its block")
                rec[name] = decode_label(blob[p:z])
                p = z + 1
            if not layout.keyed:
                rec["key"] = len(out)
            out.append(rec)
        off = end
    if len(out) != s.count:
        raise ValueError(f"LDT1: section {s.index} holds {len(out)} records, header blocks say {s.count}")
    return out


def read_loader(path: str) -> bytes:
    """The loader ELF's bytes; refuses any file whose SHA-256 is not KNOWN_SHA256."""
    data = Path(path).read_bytes()
    found = hashlib.sha256(data).hexdigest().upper()
    if found != KNOWN_SHA256:
        raise ValueError(f"{path}: SHA-256 {found} is not the known LeonidaLoader v0.6 ELF ({KNOWN_SHA256})")
    return data


def ldt1_of(data: bytes, path: str = "loader") -> bytes:
    blob = data[LDT1_OFFSET:LDT1_OFFSET + LDT1_SIZE]
    if len(blob) != LDT1_SIZE:
        raise ValueError(f"{path}: too short for LDT1 at {LDT1_OFFSET:#x}")
    magic, size = struct.unpack_from("<4sI", blob, 0)
    if magic != MAGIC:
        raise ValueError(f"{path}: no LDT1 magic at {LDT1_OFFSET:#x} (found {magic!r})")
    if size != LDT1_SIZE:
        raise ValueError(f"{path}: LDT1 size field {size:#x}, expected {LDT1_SIZE:#x}")
    return blob


def load_ldt1(path: str) -> bytes:
    """The LDT1 bytes of the loader ELF at path; refuses any file whose SHA-256 is not KNOWN_SHA256."""
    return ldt1_of(read_loader(path), path)


def _menu_at(data: bytes, vaddr: int, size: int) -> int:
    off = MENU_FILE_BASE + vaddr
    if off + size > len(data):
        raise ValueError(f"menu {vaddr:#x}: {size} bytes run past the end of the loader")
    return off


def read_model_keys(data: bytes, count: int | None = None) -> list[int]:
    """The 64-bit model keys of the menu image's table (MODEL_KEYS), in model-index order."""
    n = MODEL_COUNT if count is None else count
    off = _menu_at(data, MODEL_KEYS, 12 * n)
    keys = [struct.unpack_from("<Q", data, off + 12 * i)[0] for i in range(n)]
    if 0 in keys or len(set(keys)) != n:
        raise ValueError(f"menu {MODEL_KEYS:#x}: model keys are not {n} unique nonzero values")
    return keys


def read_categories(data: bytes, cats: MenuCategories, total: int) -> list[dict]:
    """The categories of one menu table as {"title", "first", "count"} (title as LDT1 would hold it, "&amp;" kept).
    They must tile the page's records 0..total-1 exactly, in order."""
    off = _menu_at(data, cats.table, 12 * cats.count)
    noff = _menu_at(data, cats.names, 2 * cats.count)
    out = []
    pos = 0
    for i in range(cats.count):
        _, first, count, _ = struct.unpack_from("<IHHI", data, off + 12 * i)
        (name,) = struct.unpack_from("<H", data, noff + 2 * i)
        start = _menu_at(data, MENU_NAME_POOL + name, 1)
        end = data.find(b"\0", start)
        if end < 0:
            raise ValueError(f"menu {cats.names:#x}: category {i} name is not terminated")
        if first != pos:
            raise ValueError(f"menu {cats.table:#x}: category {i} starts at record {first}, expected {pos}")
        out.append({"title": decode_label(data[start:end]), "first": first, "count": count})
        pos += count
    if pos != total:
        raise ValueError(f"menu {cats.table:#x}: categories cover {pos} records, the section has {total}")
    return out


# ---- vehicles ---------------------------------------------------------------------------------------------------

M64 = (1 << 64) - 1


class SourceError(ValueError):
    """A vehicle name source does not cover every key."""


def _rotl(x, r):
    return ((x << r) | (x >> (64 - r))) & M64


def _fmix(k):
    k ^= k >> 33
    k = (k * 0xFF51AFD7ED558CCD) & M64
    k ^= k >> 33
    k = (k * 0xC4CEB9FE1A85EC53) & M64
    return k ^ (k >> 33)


# from vicehook (MIT, Ethan Aldrich): model keys are MurmurHash3 lo64
# from gta6master (MIT): the same model keys
def model_key(name: str) -> int:
    """Low 64 bits of MurmurHash3_x64_128 (seed 0) of name.lower() (h1 after the final mix)."""
    data = name.lower().encode()
    c1, c2 = 0x87C37B91114253D5, 0x4CF5AD432745937F
    h1 = h2 = 0
    n = len(data) // 16
    for i in range(n):
        k1 = int.from_bytes(data[i * 16:i * 16 + 8], "little")
        k2 = int.from_bytes(data[i * 16 + 8:i * 16 + 16], "little")
        h1 ^= (_rotl((k1 * c1) & M64, 31) * c2) & M64
        h1 = (_rotl(h1, 27) + h2) & M64
        h1 = (h1 * 5 + 0x52DCE729) & M64
        h2 ^= (_rotl((k2 * c2) & M64, 33) * c1) & M64
        h2 = (_rotl(h2, 31) + h1) & M64
        h2 = (h2 * 5 + 0x38495AB5) & M64
    tail = data[n * 16:]
    k1 = int.from_bytes(tail[:8], "little")
    k2 = int.from_bytes(tail[8:], "little")
    if k2:
        h2 ^= (_rotl((k2 * c2) & M64, 33) * c1) & M64
    if k1:
        h1 ^= (_rotl((k1 * c1) & M64, 31) * c2) & M64
    h1 ^= len(data)
    h2 ^= len(data)
    h1 = (h1 + h2) & M64
    h2 = (h2 + h1) & M64
    return (_fmix(h1) + _fmix(h2)) & M64


def _pool_string(data: bytes, offset: int, what: str) -> str:
    start = _menu_at(data, VEH_POOL + offset, 1)
    end = data.find(b"\0", start)
    if end < 0:
        raise ValueError(f"menu {VEH_POOL:#x}: {what} is not terminated")
    return decode_label(data[start:end])


def read_vehicle_classes(data: bytes) -> list[dict]:
    """kVehClass as {"title", "first", "count", "label"}; the classes must tile the records 0..VEH_COUNT-1 in order."""
    off = _menu_at(data, VEH_CLASSES, 12 * VEH_CLASS_COUNT)
    out = []
    pos = 0
    for i in range(VEH_CLASS_COUNT):
        first, count, name, label = struct.unpack_from("<HHII", data, off + 12 * i)
        if first != pos:
            raise ValueError(f"menu {VEH_CLASSES:#x}: vehicle class {i} starts at record {first}, expected {pos}")
        out.append({"title": _pool_string(data, name, f"class {i} name"), "first": first, "count": count,
                    "label": label})
        pos += count
    if pos != VEH_COUNT:
        raise ValueError(f"menu {VEH_CLASSES:#x}: vehicle classes cover {pos} records, the table has {VEH_COUNT}")
    return out


def read_vehicles(data: bytes) -> list[dict]:
    """kVeh as {"model" (u64 key), "label" (u32 game text hash), "cls", "flags", "name" ('' when none)}."""
    off = _menu_at(data, VEH_TABLE, 16 * VEH_COUNT)
    out = []
    for i in range(VEH_COUNT):
        model, label, cls, flags, name = struct.unpack_from("<QIBBH", data, off + 16 * i)
        if cls >= VEH_CLASS_COUNT:
            raise ValueError(f"menu {VEH_TABLE:#x}: vehicle {i} has class {cls}")
        out.append({"model": model, "label": label, "cls": cls, "flags": flags,
                    "name": _pool_string(data, name, f"vehicle {i} name") if name else ""})
    keys = {r["model"] for r in out}
    if 0 in keys or len(keys) != VEH_COUNT:
        raise ValueError(f"menu {VEH_TABLE:#x}: vehicle keys are not {VEH_COUNT} unique nonzero values")
    return out


# Name source kinds, by file suffix: SixNG export CSV, gta6master TSV, Kerosene lines.
_KIND_LABEL = {".csv": "game export", ".tsv": "gta6master"}


def _kind(path: str) -> str:
    return _KIND_LABEL.get(Path(path).suffix.lower(), "Kerosene")


def _candidate_names(path: str) -> list[str]:
    """Every model name a file offers. CSV: the 'vehicle' column; TSV: the 'model' column; otherwise Kerosene's
    'category|name[|key]' lines ('#' lines are comments)."""
    suffix = Path(path).suffix.lower()
    with open(path, encoding="utf-8", newline="") as f:
        if suffix in (".csv", ".tsv"):
            col = "vehicle" if suffix == ".csv" else "model"
            rows = csv.DictReader(f, delimiter="," if suffix == ".csv" else "\t")
            if col not in (rows.fieldnames or []):
                raise SourceError(f"{path}: no '{col}' column")
            return [r[col].strip() for r in rows if r.get(col)]
        out = []
        for line in f:
            line = line.strip()
            if line and not line.startswith("#"):
                parts = line.split("|")
                if len(parts) >= 2:
                    out.append(parts[1].strip())
        return out


def _names_with_kind(paths: list[str], keys: set[int]) -> dict[int, tuple[str, str, str]]:
    found: dict[int, tuple[str, str, str]] = {}
    for path in paths:
        stem, kind = Path(path).stem, _kind(path)
        for name in _candidate_names(path):
            k = model_key(name)
            if k in keys and k not in found:  # a name is kept only if it hashes to the key; the first file wins
                found[k] = (name.lower(), stem, kind)
    for k in sorted(keys):
        if k not in found:
            raise SourceError(f"no name for key 0x{k:016X}")
    return found


def load_vehicle_names(paths: list[str], keys: set[int]) -> dict[int, tuple[str, str]]:
    """key -> (model name, source file stem). Each file: a CSV with a 'vehicle' column (SixNG export), a TSV with a
    'model' column (gta6master), or Kerosene's 'category|name' lines. The first file that names a key wins. A name
    is kept only if model_key(name) == key. Raises SourceError if any key of `keys` has no name."""
    return {k: (n, stem) for k, (n, stem, _) in _names_with_kind(paths, keys).items()}


def _vehicles_header(sha: str, data: bytes, names: list[str]) -> list[str]:
    recs, classes = read_vehicles(data), read_vehicle_classes(data)
    by_key = _names_with_kind(names, {r["model"] for r in recs})
    counts: dict[str, int] = {}
    for _, _, kind in by_key.values():
        counts[kind] = counts.get(kind, 0) + 1
    sources = ", ".join(f"{kind} {n}" for kind, n in sorted(counts.items(), key=lambda kv: (-kv[1], kv[0])))
    rows = [f"    {{{cxx_string(by_key[r['model']][0])}, 0x{r['model']:016X}ull, 0x{r['label']:08X}u, {r['cls']}, "
            f"{r['flags']}, {cxx_string(r['name'])}}}," for r in recs]
    crows = [f"    {{{cxx_string(unescape(c['title']))}, {c['first']}, {c['count']}, 0x{c['label']:08X}u}},"
             for c in classes]
    return _banner(sha, "Leonida's vehicle table (Spawn Vehicle).", [
        "// Leonida data + model identifiers; no game text.",
        f"// kVehicles: menu {VEH_TABLE:#x}, {len(recs)} records {{u64 model; u32 label; u8 cls; u8 flags; u16 name}}, in",
        f"// Leonida's order; name pool at menu {VEH_POOL:#x}; kVehicleClasses: menu {VEH_CLASSES:#x}, "
        f"{len(classes)} records.",
        "// Model names: each is checked against Leonida's key (MurmurHash3 x64_128 lo64 of the lower-case name).",
        "// from vicehook (MIT, Ethan Aldrich): the key; from gta6master (MIT): the key. Sources: " + sources + ".",
        "// leonida_name is Leonida's own English name (41 vehicles have one). label is a game text hash that the port",
        "// does not resolve; flags are Leonida's, as read (docs/spawn-vehicle-map.md section 4).",
        "#pragma once", "#include <cstddef>", "#include <cstdint>", "", f"namespace {NAMESPACE} {{", "",
        "struct VehicleModel {",
        "  const char* model;         // internal model name (user's game files / MIT lists, hash-verified)",
        "  uint64_t key;              // Leonida's key (MurmurHash3 lo64 of model)",
        "  uint32_t label;            // game text hash (not resolved in the port)",
        "  uint8_t cls;               // index into kVehicleClasses",
        "  uint8_t flags;             // Leonida's flags, as read (map section 4)",
        "  const char* leonida_name;  // Leonida's English name, \"\" if none (41 have one)",
        "};",
        "struct VehicleClass { const char* title; uint16_t first; uint16_t count; uint32_t label; };", "",
        "inline constexpr VehicleModel kVehicles[] = {", *rows, "};",
        f"inline constexpr size_t kVehiclesCount = {len(recs)};", "",
        "inline constexpr VehicleClass kVehicleClasses[] = {", *crows, "};",
        f"inline constexpr size_t kVehicleClassesCount = {len(classes)};", "",
        f"}}  // namespace {NAMESPACE}", ""])


def _quote(s):
    return '"' + s.replace("\\", "\\\\").replace('"', '\\"') + '"'


def cmd_map(path):
    blob = load_ldt1(path)
    for s in parse_header(blob):
        line = f"{s.index}\t{s.kind}\t{s.offset:#08x}\t{s.count}"
        recs = read_records(blob, s) if s.record_size is not None else []
        if recs:
            line += f"\t{_quote(recs[0]['label'])}\t{_quote(recs[-1]['label'])}"
        print(line)


# ---- C++ headers -----------------------------------------------------------------------------------------------

CRLF, LF = b"\r\n", b"\n"
NAMESPACE = "leonida::features::leonida_tables"
HEADER_NAMES = ("category.h", "places.h", "models.h", "parts.h")
VEHICLES_HEADER = "vehicles.h"


def unescape(s: str) -> str:
    """LDT1 and the menu image store "&amp;" where the menu draws "&" (docs/leonida-tables.md)."""
    return s.replace("&amp;", "&")


def cxx_string(s: str) -> str:
    """A C++ string literal holding s as UTF-8. Printable ASCII stays; everything else is a 3-digit octal escape per
    byte (a hex escape would swallow a following hex digit), so the file is pure ASCII whatever the compiler's source
    character set is. "?" is escaped so no trigraph can form."""
    out = []
    for b in s.encode("utf-8"):
        c = chr(b)
        if c in '"\\?':
            out.append("\\" + c)
        elif 0x20 <= b < 0x7F:
            out.append(c)
        else:
            out.append("\\%03o" % b)
    return '"' + "".join(out) + '"'


def cxx_float(v: float) -> str:
    """The shortest decimal spelling that reads back as the same 32-bit float, with an f suffix."""
    if not math.isfinite(v):
        raise ValueError(f"cannot write the non-finite float {v!r} as a constant")
    bits = struct.pack("<f", v)
    for p in range(1, 10):
        t = f"{v:.{p}g}"
        if struct.pack("<f", float(t)) == bits:
            break
    if "e" in t:  # plain positional spelling, e.g. -1e+05 -> -100000.0
        t = format(Decimal(t), "f")
    if "." not in t:
        t += ".0"
    return t + "f"


def _banner(sha: str, what: str, body: list[str]) -> list[str]:
    return ["// SPDX-License-Identifier: GPL-3.0-or-later",
            "// generated by tools/leonida_tables.py; do not edit.",
            f"// Source: LeonidaLoader_v0.6.elf, SHA-256 {sha}.",
            "// Regenerate: python -I tools/leonida_tables.py gen reference/leonida-v0.6/LeonidaLoader_v0.6.elf "
            "src/features/leonida_tables",
            f"// {what}", *body]


def _categories_array(name: str, source: str, cats: list[dict]) -> list[str]:
    out = [f"// {source}", f"inline constexpr Category {name}[] = {{"]
    out += [f"    {{{cxx_string(unescape(c['title']))}, {c['first']}, {c['count']}}}," for c in cats]
    return out + ["};", f"inline constexpr size_t {name}Count = sizeof({name}) / sizeof({name}[0]);", ""]


def _place_array(name: str, source: str, recs: list[dict]) -> list[str]:
    out = [f"// {source}", f"inline constexpr Place {name}[] = {{"]
    for r in recs:
        out.append(f"    {{{cxx_string(unescape(r['label']))}, {cxx_float(r['x'])}, {cxx_float(r['y'])}, "
                   f"{cxx_float(r['z'])}}},")
    return out + ["};", f"inline constexpr size_t {name}Count = sizeof({name}) / sizeof({name}[0]);", ""]


def render(data: bytes, vehicle_names: list[str] | None = None) -> dict[str, bytes]:
    """The generated headers (file name -> bytes) for the verified loader bytes. vehicles.h only with vehicle_names."""
    sha = hashlib.sha256(data).hexdigest().upper()
    blob = ldt1_of(data)
    secs = {s.index: s for s in parse_header(blob)}
    places = read_records(blob, secs[2])
    secrets = read_records(blob, secs[3])
    models = read_records(blob, secs[4])
    keys = read_model_keys(data, len(models))
    if len(models) != MODEL_COUNT:
        raise ValueError(f"LDT1 section 4 holds {len(models)} models, the key table has {MODEL_COUNT}")
    pcats = read_categories(data, PLACE_CATEGORIES, len(places))
    scats = read_categories(data, SECRET_CATEGORIES, len(secrets))
    mcats = read_categories(data, MODEL_CATEGORIES, len(models))
    if [c["title"] for c in pcats[:2]] != ["Strip Clubs", "Nightclubs"]:
        raise ValueError("place categories 0 and 1 are not Strip Clubs and Nightclubs")

    ns_open = [f"namespace {NAMESPACE} {{", ""]
    ns_close = [f"}}  // namespace {NAMESPACE}", ""]
    files = {}

    files["category.h"] = _banner(sha, "The submenu grouping shared by the place, secret and model lists.", [
        "// A category is a run of records of its page's array: records [first, first + count). Titles have \"&amp;\" "
        "written \"&\".",
        "#pragma once", "#include <cstdint>", "", *ns_open,
        "struct Category {", "  const char* title;", "  uint32_t first;", "  uint32_t count;", "};", "", *ns_close])

    files["places.h"] = _banner(sha, "Leonida's Teleport Menu lists: Places (with Strip clubs and Nightclubs) and Secrets.", [
        "// Fields kept: label (LDT1 string 0, the full English label; \"&amp;\" written \"&\") and x, y, z, exactly as",
        "// stored. Dropped: f32_0c (role not proven), text_hash and text_hash2 (game text the port cannot resolve) and",
        "// the suffix string (string 0 already contains it). 16 places have z = -100000.0, at or below Leonida's ground-",
        "// probe threshold -99999.0 (menu 0x5cd74): the teleport probes the ground there instead of using z.",
        "// kPlacePages follows Leonida's Teleport Menu order and omits \"Map locations (clubs, stores ...)\": Leonida builds",
        "// that list from game memory at run time (menu page 0x45; LDT1 section 5 holds only icon names), which the port",
        "// does not read. \"Strip clubs\" and \"Nightclubs\" are Leonida's page 0xd with parameter 0 and 1: place categories 0",
        "// and 1, so their pages share kPlaces and carry one category each.",
        "#pragma once", "#include <cstddef>", "", '#include "category.h"', "", *ns_open,
        "struct Place {", "  const char* label;", "  float x, y, z;", "};", "",
        "// A Teleport Menu list. categories index into places: category.first + r is the r-th row of the category.",
        "struct PlacePage {", "  const char* title;", "  const Place* places;", "  size_t count;",
        "  const Category* categories;", "  size_t category_count;", "};", "",
        *_place_array("kPlaces", f"LDT1 section 2 (places), LDT1 offset {secs[2].offset:#08x}, {len(places)} records, "
                      "in LDT1 order. Backs Places, Strip clubs and Nightclubs.", places),
        *_categories_array("kPlaceCategories", f"Menu table {PLACE_CATEGORIES.table:#x} (names at menu "
                           f"{MENU_NAME_POOL:#x} + u16 from menu {PLACE_CATEGORIES.names:#x}): {len(pcats)} categories "
                           "tiling kPlaces.", pcats),
        *_place_array("kSecrets", f"LDT1 section 3 (secrets), LDT1 offset {secs[3].offset:#08x}, {len(secrets)} records, "
                      "in LDT1 order. Backs Secrets.", secrets),
        *_categories_array("kSecretCategories", f"Menu table {SECRET_CATEGORIES.table:#x} (names at menu "
                           f"{MENU_NAME_POOL:#x} + u16 from menu {SECRET_CATEGORIES.names:#x}): {len(scats)} categories "
                           "tiling kSecrets.", scats),
        "// Leonida's Teleport Menu rows, in order (without Map locations).",
        "inline constexpr PlacePage kPlacePages[] = {",
        '    {"Places", kPlaces, kPlacesCount, kPlaceCategories, kPlaceCategoriesCount},',
        '    {"Strip clubs", kPlaces, kPlacesCount, kPlaceCategories + 0, 1},',
        '    {"Nightclubs", kPlaces, kPlacesCount, kPlaceCategories + 1, 1},',
        '    {"Secrets", kSecrets, kSecretsCount, kSecretCategories, kSecretCategoriesCount},',
        "};", "inline constexpr size_t kPlacePagesCount = sizeof(kPlacePages) / sizeof(kPlacePages[0]);", "",
        *ns_close])

    mrows = [f"    {{{cxx_string(unescape(m['label']))}, 0x{k:016X}ull}}," for m, k in zip(models, keys)]
    files["models.h"] = _banner(sha, "Leonida's model list (Model Changer, Peds & animals, Bodyguard Pick model).", [
        "// One list, three pages: Leonida's Model Changer (menu page 0x12), Peds & animals (page 0x4b) and Bodyguard Menu",
        "// > Pick model (page 0x12 again) all read the same record index and key table: the label is LDT1 section 4",
        "// string 0 (game text for the 279 records with a text hash is not available; the label is Leonida's fallback),",
        "// and the 64-bit model key is the u64 at menu 0xea750 + 12 * index (menu image, not LDT1). Categories are the",
        "// menu table 0xfb5e0 (Model Changer page 0x11 rows 1..17 and Peds & animals page 0x4a rows 0..16, same order).",
        "#pragma once", "#include <cstddef>", "#include <cstdint>", "", '#include "category.h"', "", *ns_open,
        "struct PedModel {", "  const char* label;", "  uint64_t model;", "};", "",
        f"// LDT1 section 4 (models), LDT1 offset {secs[4].offset:#08x}, {len(models)} records in LDT1 order (index = "
        f"model index); keys from menu {MODEL_KEYS:#x}.",
        "inline constexpr PedModel kModels[] = {", *mrows, "};",
        "inline constexpr size_t kModelsCount = sizeof(kModels) / sizeof(kModels[0]);", "",
        *_categories_array("kModelCategories", f"Menu table {MODEL_CATEGORIES.table:#x} (names at menu "
                           f"{MENU_NAME_POOL:#x} + u16 from menu {MODEL_CATEGORIES.names:#x}): {len(mcats)} categories "
                           "tiling kModels.", mcats),
        *ns_close])
    parts = read_records(blob, secs[9])
    keys9 = [r["key"] for r in parts]
    if keys9 != sorted(set(keys9)):
        raise ValueError("LDT1 section 9 keys are not unique and ascending")
    prows = [f"    {{0x{r['key']:08X}u, {cxx_string(unescape(r['label']))}}}," for r in parts]
    files["parts.h"] = _banner(sha, "Leonida's vehicle part names (Vehicle Menu > Customize, Paint, Wheel design).", [
        "// LDT1 section 9 (vehicle_parts): key u32 = the game's item hash, joaat of the item name (0x0025DEA7 =",
        "// joaat(\"buccaneer_exhaust_mu_18\") = \"Buccaneer Exhaust Mu 18\"; docs/mod-shop-map.md), label = string 0. Leonida",
        "// shows it for the run-time list of the car's parts (menu page 0x29, menu 0xa3dea). Sorted by item (ascending).",
        "#pragma once", "#include <cstddef>", "#include <cstdint>", "", *ns_open,
        "struct VehiclePart {", "  uint32_t item;", "  const char* label;", "};", "",
        f"// LDT1 section 9 (vehicle_parts), LDT1 offset {secs[9].offset:#08x}, {len(parts)} records in LDT1 (key) order.",
        "inline constexpr VehiclePart kVehicleParts[] = {", *prows, "};",
        "inline constexpr size_t kVehiclePartsCount = sizeof(kVehicleParts) / sizeof(kVehicleParts[0]);", "",
        *ns_close])
    names = HEADER_NAMES
    if vehicle_names:
        files[VEHICLES_HEADER] = _vehicles_header(sha, data, vehicle_names)
        names += (VEHICLES_HEADER,)
    return {name: ("\n".join(files[name]) + "\n").encode("ascii") for name in names}


def gen(elf: str, out_dir: str, vehicle_names: list[str] | None = None) -> list[str]:
    """Write the headers into out_dir (created if needed); returns the paths written."""
    files = render(read_loader(elf), vehicle_names)
    out = Path(out_dir)
    out.mkdir(parents=True, exist_ok=True)
    paths = []
    for name, raw in files.items():
        (out / name).write_bytes(raw)
        paths.append(str(out / name))
    return paths


def check(elf: str, out_dir: str, vehicle_names: list[str] | None = None) -> int:
    """0 when the headers in out_dir are byte-identical to what gen writes; else 1 and the differing paths."""
    bad = []
    for name, raw in render(read_loader(elf), vehicle_names).items():
        p = Path(out_dir) / name
        # git may check the headers out with CRLF (core.autocrlf); that is not a difference
        if not p.is_file() or p.read_bytes().replace(CRLF, LF) != raw:
            bad.append(str(p))
    for p in bad:
        print(f"differs: {p}")
    return 1 if bad else 0


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    sub = ap.add_subparsers(dest="cmd", required=True)
    m = sub.add_parser("map", help="one line per LDT1 section")
    m.add_argument("elf")
    for name, text in (("gen", "write the C++ headers"), ("check", "exit 1 if the headers differ from gen's output")):
        g = sub.add_parser(name, help=text)
        g.add_argument("elf")
        g.add_argument("out_dir")
        g.add_argument("--vehicle-names", action="append", default=[], metavar="FILE",
                       help="a model-name source (repeatable, the first that names a key wins); "
                            "without it vehicles.h is not written")
    args = ap.parse_args(argv)
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8")
    try:
        if args.cmd == "map":
            cmd_map(args.elf)
        elif args.cmd == "gen":
            for p in gen(args.elf, args.out_dir, args.vehicle_names):
                print(p)
        else:
            return check(args.elf, args.out_dir, args.vehicle_names)
    except (OSError, ValueError) as e:
        print(f"leonida_tables: {e}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
