#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Developer aid: check the soft swap signatures (src/core/addresses.{h,cpp}) on the Xbox executable.

Not shipped; stdlib only; reads the executable read-only and contains no game bytes beyond what the signatures in
addresses.cpp already hold. The map it serves is docs/soft-swap-map.md ("On Xbox 1.0.2.1").

  python -I tools/soft_swap_sigs.py check "E:\\Game\\Grand Theft Auto VI\\game\\game_scarlett_master.exe"
      For each sig::kSoftSwap* pattern: it must match exactly once in the executable sections. For each Addresses
      field it decodes the RIP-relative load (field = match + sig::kSoftSwap*At) and prints the data RVA next to
      the expected one. Each expected RVA is labelled with its source: a Worldsmith constant (spawn.rs:322-326,
      build.rs:30; docs/worldsmith-architecture.md:150, :426), or derived through Worldsmith's model_by_hash at
      0xbf810, which has no map constant of its own. Exit 0 only if every pattern is unique and every RVA is equal.

The patterns and offsets are read from the C++ sources, so the tool checks what the port ships.
"""
import argparse
import re
import struct
import sys
from dataclasses import dataclass
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
ADDRESSES_CPP = REPO / "src" / "core" / "addresses.cpp"
ADDRESSES_H = REPO / "src" / "core" / "addresses.h"

IMAGE_SCN_MEM_EXECUTE = 0x20000000


@dataclass(frozen=True)
class Field:
    """An Addresses field: the signature that finds it, its *At constant, and the expected RVA with its source."""
    name: str
    sig: str  # sig:: constant name
    at: str  # sig:: offset constant name
    expected_rva: int
    source: str  # where the expected RVA comes from


# Expected RVAs: offline evidence only, never in src/.
FIELDS = (
    Field("model_map", "kSoftSwapModelByHash", "kSoftSwapMapAt", 0x76D5CD0,
          "derived via Worldsmith's model_by_hash at 0xbf810 (spawn.rs:333): its lea"),
    Field("model_map_count", "kSoftSwapModelByHash", "kSoftSwapMapCountAt", 0x76D5CD4,
          "derived via Worldsmith's model_by_hash at 0xbf810: the map + 4"),
    Field("model_info_table", "kSoftSwapModelInfo", "kSoftSwapInfoTableAt", 0x76D5C98,
          "Worldsmith constant, spawn.rs:325 model_info"),
    Field("model_info_bits", "kSoftSwapModelInfo", "kSoftSwapInfoBitsAt", 0x76D5CC0,
          "Worldsmith constant, spawn.rs:323 model_info"),
    Field("model_info_stride", "kSoftSwapModelInfo", "kSoftSwapInfoStrideAt", 0x76D5CA0,
          "derived: Worldsmith's table + 8 (Worldsmith assumes stride 8)"),
    Field("local_player", "kSoftSwapLocalPlayer", "kSoftSwapLocalPlayerAt", 0xAB56E38,
          "Worldsmith constant, build.rs:30 local_player"),
)
# Where each signature starts: Worldsmith's model_by_hash (spawn.rs:333) and the helper it tail-calls.
SIG_START = {"kSoftSwapModelByHash": 0xBF810, "kSoftSwapModelInfo": 0x4E929D0}


class SourceError(Exception):
    pass


def read_sigs(cpp_text: str) -> dict:
    """sig::kSoftSwap* string constants of addresses.cpp (adjacent literals joined)."""
    out = {}
    for m in re.finditer(r'const char\* const (kSoftSwap\w+)\s*=\s*((?:"[^"]*"\s*)+);', cpp_text):
        out[m.group(1)] = " ".join("".join(re.findall(r'"([^"]*)"', m.group(2))).split())
    return out


def read_offsets(h_text: str) -> dict:
    """sig::kSoftSwap* integer constants of addresses.h."""
    out = {}
    for m in re.finditer(r"inline constexpr \w+ (kSoftSwap\w+) = (0x[0-9a-fA-F]+|\d+);", h_text):
        out[m.group(1)] = int(m.group(2), 0)
    return out


def pattern_regex(pattern: str) -> "re.Pattern[bytes]":
    """IDA pattern ("48 8B ?? 05"; "?" or "??" = any byte) as an overlapping-match bytes regex."""
    parts = []
    for tok in pattern.split():
        if tok in ("?", "??"):
            parts.append(b".")
        elif re.fullmatch(r"[0-9a-fA-F]{2}", tok):
            parts.append(re.escape(bytes([int(tok, 16)])))
        else:
            raise SourceError(f"bad pattern token {tok!r}")
    if not parts:
        raise SourceError("empty pattern")
    return re.compile(b"(?=" + b"".join(parts) + b")", re.S)


@dataclass(frozen=True)
class Section:
    name: str
    rva: int
    data: bytes
    characteristics: int


def load_sections(blob: bytes) -> list:
    """The PE's sections (raw bytes, at most VirtualSize of them), by RVA."""
    if blob[:2] != b"MZ":
        raise SourceError("not an MZ file")
    pe = struct.unpack_from("<I", blob, 0x3C)[0]
    if blob[pe:pe + 4] != b"PE\0\0":
        raise SourceError("no PE header")
    count, = struct.unpack_from("<H", blob, pe + 6)
    opt_size, = struct.unpack_from("<H", blob, pe + 20)
    out = []
    for i in range(count):
        h = pe + 24 + opt_size + 40 * i
        name = blob[h:h + 8].rstrip(b"\0").decode("ascii", "replace")
        vsize, rva, rsize, raw = struct.unpack_from("<IIII", blob, h + 8)
        ch, = struct.unpack_from("<I", blob, h + 36)
        out.append(Section(name, rva, blob[raw:raw + min(rsize, vsize)], ch))
    return out


def find_all(sections: list, pattern: str, limit: int = 2) -> list:
    """Match RVAs in the executable sections, up to `limit`."""
    rx = pattern_regex(pattern)
    out = []
    for s in sections:
        if not s.characteristics & IMAGE_SCN_MEM_EXECUTE:
            continue
        for m in rx.finditer(s.data):
            out.append(s.rva + m.start())
            if len(out) >= limit:
                return out
    return out


def rip_target(sections: list, insn_rva: int, disp_at: int, insn_len: int):
    """insn_rva + insn_len + the s32 at insn_rva + disp_at (as src/core/addresses.cpp RipTarget), or None."""
    if disp_at < 0 or disp_at + 4 > insn_len:
        return None
    at = insn_rva + disp_at
    for s in sections:
        if s.rva <= at and at + 4 <= s.rva + len(s.data):
            disp, = struct.unpack_from("<i", s.data, at - s.rva)
            target = insn_rva + insn_len + disp
            return target if target >= 0 else None
    return None


def check(exe_blob: bytes, sigs: dict, offsets: dict, fields=FIELDS, sig_start=None, out=sys.stdout) -> bool:
    """Print one line per signature and per field; True when all are unique and equal Worldsmith's RVAs."""
    sig_start = SIG_START if sig_start is None else sig_start
    sections = load_sections(exe_blob)
    ok = True
    matches = {}
    for name in sorted({f.sig for f in fields}):
        if name not in sigs:
            print(f"FAIL {name}: not in addresses.cpp", file=out)
            ok = False
            continue
        hits = find_all(sections, sigs[name])
        matches[name] = hits[0] if len(hits) == 1 else None
        where = ", ".join(f"{h:#x}" for h in hits) or "none"
        good = len(hits) == 1
        line = f"sig {name}: {len(hits) if len(hits) < 2 else '2+'} match(es) at {where}"
        if good and name in sig_start:
            same = hits[0] == sig_start[name]
            good = same
            line += f"; Worldsmith function {sig_start[name]:#x} {'equal' if same else 'DIFFERS'}"
        print(f"{'ok  ' if good else 'FAIL'} {line}", file=out)
        ok = ok and good
    disp_at = offsets.get("kSoftSwapRipDispAt")
    insn_len = offsets.get("kSoftSwapRipLen")
    if disp_at is None or insn_len is None:
        print("FAIL kSoftSwapRipDispAt / kSoftSwapRipLen: not in addresses.h", file=out)
        return False
    for f in fields:
        match = matches.get(f.sig)
        at = offsets.get(f.at)
        if match is None or at is None:
            print(f"FAIL {f.name}: {'no unique match' if match is None else f.at + ' not in addresses.h'}", file=out)
            ok = False
            continue
        target = rip_target(sections, match + at, disp_at, insn_len)
        same = target == f.expected_rva
        shown = "none" if target is None else f"{target:#x}"
        print(f"{'ok  ' if same else 'FAIL'} {f.name}: load at {match + at:#x} -> data {shown}; "
              f"expected {f.expected_rva:#x} ({f.source}) {'equal' if same else 'DIFFERS'}", file=out)
        ok = ok and same
    return ok


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    c = sub.add_parser("check", help="check every soft swap signature on the Xbox executable")
    c.add_argument("exe", type=Path)
    args = ap.parse_args(argv)
    try:
        sigs = read_sigs(ADDRESSES_CPP.read_text(encoding="utf-8"))
        offsets = read_offsets(ADDRESSES_H.read_text(encoding="utf-8"))
        with open(args.exe, "rb") as f:  # read-only
            blob = f.read()
        ok = check(blob, sigs, offsets)
    except (OSError, SourceError, struct.error) as e:
        print(f"error: {e}", file=sys.stderr)
        return 2
    print("all soft swap targets unique and equal to the expected RVAs" if ok else "soft swap check FAILED")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
