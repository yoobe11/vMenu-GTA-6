#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# from worldsmith by worldsmithh (gamethread.rs, vmhook.rs)
"""Developer aid: check the game-thread signatures (src/core/addresses.{h,cpp}) on the Xbox executable.

Not shipped; stdlib only; reads the executable read-only. The map it serves is docs/ws-phase1-plumbing-map.md,
section 1 (option C). Same method as tools/soft_swap_sigs.py, whose PE and pattern helpers it uses.

  python -I tools/game_thread_sigs.py check "E:\\Game\\Grand Theft Auto VI\\game\\game_scarlett_master.exe"
      sig::kGameThreadBody must match exactly once; the function is that match - sig::kGameThreadBodyBack. Each
      sig::kGameThreadCaller1..3 must match exactly once; its site (match + sig::kGameThreadCaller<n>At) must be an
      `E8 rel32` whose target is the function, its rel32 must fit one aligned 8- or 16-byte block (the size the map
      names), and that block must not overlap the 8 bytes Worldsmith patches at the function's entry. Every match,
      function and site must equal the map's RVA. Exit 0 only if all of it holds.

The expected RVAs are the map's (the function is Worldsmith's GAMETHREAD_SITE; worldsmith by worldsmithh,
GPL-3.0-or-later; core/src/gamethread.rs), offline evidence only: src/ holds none of them.
"""
import argparse
import re
import struct
import sys
from dataclasses import dataclass
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import soft_swap_sigs as ss  # noqa: E402

REPO = Path(__file__).resolve().parent.parent
ADDRESSES_CPP = REPO / "src" / "core" / "addresses.cpp"
ADDRESSES_H = REPO / "src" / "core" / "addresses.h"

WS_BYTES = 8  # Worldsmith's entry patch at the function (vmhook.rs patch: E9 rel32 + 3x 90)


@dataclass(frozen=True)
class Body:
    """The function's body signature: it starts `back` bytes into the function."""
    sig: str
    back: str
    start: int  # the map's match RVA
    fn: int     # the map's function RVA


@dataclass(frozen=True)
class Caller:
    """One direct caller: its signature, the offset of its `E8 rel32` in it, and the map's RVAs."""
    n: int
    sig: str
    at: str
    start: int  # the map's match RVA
    site: int   # the map's call-site RVA
    block: int  # the aligned block (8 or 16 bytes) its rel32 fits


BODY = Body("kGameThreadBody", "kGameThreadBodyBack", 0x51F20F8, 0x51F20F0)
CALLERS = (
    Caller(1, "kGameThreadCaller1", "kGameThreadCaller1At", 0x33685A, 0x336879, 8),
    Caller(2, "kGameThreadCaller2", "kGameThreadCaller2At", 0x9D9CC0, 0x9D9D15, 16),
    Caller(3, "kGameThreadCaller3", "kGameThreadCaller3At", 0x22A2370, 0x22A2374, 16),
)


def read_sigs(cpp_text: str) -> dict:
    """sig::kGameThread* string constants of addresses.cpp (adjacent literals joined)."""
    out = {}
    for m in re.finditer(r'const char\* const (kGameThread\w+)\s*=\s*((?:"[^"]*"\s*)+);', cpp_text):
        out[m.group(1)] = " ".join("".join(re.findall(r'"([^"]*)"', m.group(2))).split())
    return out


def read_offsets(h_text: str) -> dict:
    """sig::kGameThread* integer constants of addresses.h."""
    out = {}
    for m in re.finditer(r"inline constexpr \w+ (kGameThread\w+) = (0x[0-9a-fA-F]+|\d+);", h_text):
        out[m.group(1)] = int(m.group(2), 0)
    return out


def rel32_block(site: int):
    """(at, size) of the smallest aligned block holding the rel32 of the E8 at `site` (as code_patch.h Rel32Block)."""
    first, end = site + 1, site + 5
    for size in (8, 16):
        at = first & ~(size - 1)
        if end <= at + size:
            return at, size
    return None


def read_bytes(sections: list, rva: int, n: int):
    for s in sections:
        if s.rva <= rva and rva + n <= s.rva + len(s.data):
            return s.data[rva - s.rva:rva - s.rva + n]
    return None


def check(exe_blob: bytes, sigs: dict, offsets: dict, body=BODY, callers=CALLERS, out=sys.stdout) -> bool:
    """One line for the function and one per caller; True when everything is unique, sound and equal to the map."""
    sections = ss.load_sections(exe_blob)
    ok = True

    def unique(name):
        if name not in sigs:
            print(f"FAIL {name}: not in addresses.cpp", file=out)
            return None
        hits = ss.find_all(sections, sigs[name])
        if len(hits) != 1:
            where = ", ".join(f"{h:#x}" for h in hits) or "none"
            print(f"FAIL sig {name}: {len(hits) if len(hits) < 2 else '2+'} match(es) at {where}", file=out)
            return None
        return hits[0]

    back = offsets.get(body.back)
    hit = unique(body.sig)
    fn = None
    if back is None:
        print(f"FAIL game_thread_fn: {body.back} not in addresses.h", file=out)
        ok = False
    elif hit is not None:
        fn = hit - back
        same = hit == body.start and fn == body.fn
        print(f"{'ok  ' if same else 'FAIL'} game_thread_fn: {body.sig} once at {hit:#x} -> fn {fn:#x}; map "
              f"{body.start:#x} -> {body.fn:#x} {'equal' if same else 'DIFFERS'}", file=out)
        ok = ok and same
    else:
        ok = False

    for c in callers:
        name = f"game_thread_site{c.n}"
        hit, at = unique(c.sig), offsets.get(c.at)
        if hit is None or at is None:
            if at is None:
                print(f"FAIL {name}: {c.at} not in addresses.h", file=out)
            ok = False
            continue
        site = hit + at
        problems = []
        if hit != c.start or site != c.site:
            problems.append(f"map {c.start:#x}, site {c.site:#x}: DIFFERS")
        code = read_bytes(sections, site, 5)
        target = None
        if code is None:
            problems.append("its bytes cannot be read")
        elif code[0] != 0xE8:
            problems.append(f"byte {code[0]:02X} is not E8")
        else:
            target = site + 5 + struct.unpack_from("<i", code, 1)[0]
            if fn is None or target != fn:
                problems.append(f"-> {target:#x} (not fn {fn:#x})" if fn is not None else "no fn to compare with")
        block = rel32_block(site)
        if block is None:
            problems.append("its rel32 fits no aligned 8- or 16-byte block")
        else:
            if block[1] != c.block:
                problems.append(f"{block[1]}-byte block, the map says {c.block}")
            if fn is not None and block[0] < fn + WS_BYTES and fn < block[0] + block[1]:
                problems.append(f"block overlaps Worldsmith's bytes {fn:#x}-{fn + WS_BYTES - 1:#x}")
        shown = "E8 -> " + (f"{target:#x} (fn)" if target is not None and target == fn else "?")
        where = f"{block[1]}-byte block {block[0]:#x}" if block else "no block"
        line = f"{name}: {c.sig} once at {hit:#x}, site {site:#x}: {shown}; {where}"
        if problems:
            print(f"FAIL {line}; " + "; ".join(problems), file=out)
            ok = False
        else:
            print(f"ok   {line}", file=out)
    return ok


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    c = sub.add_parser("check", help="check every game-thread signature on the Xbox executable")
    c.add_argument("exe", type=Path)
    args = ap.parse_args(argv)
    try:
        sigs = read_sigs(ADDRESSES_CPP.read_text(encoding="utf-8"))
        offsets = read_offsets(ADDRESSES_H.read_text(encoding="utf-8"))
        with open(args.exe, "rb") as f:  # read-only
            blob = f.read()
        ok = check(blob, sigs, offsets)
    except (OSError, ss.SourceError, struct.error) as e:
        print(f"error: {e}", file=sys.stderr)
        return 2
    print("all game-thread targets unique and equal to the map's RVAs" if ok else "game thread check FAILED")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
