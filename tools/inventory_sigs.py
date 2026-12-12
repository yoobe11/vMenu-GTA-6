#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# from worldsmith by worldsmithh (garage.rs, wallet.rs, spawn.rs)
"""Developer aid: check the inventory transaction signatures (src/core/addresses.{h,cpp}) on the Xbox executable.

Not shipped; stdlib only; reads the executable read-only. The map it serves is docs/ws-phase1-plumbing-map.md,
section 3 ("Signatures"). Same method as tools/soft_swap_sigs.py, whose PE and pattern helpers it uses.

  python -I tools/inventory_sigs.py check "E:\\Game\\Grand Theft Auto VI\\game\\game_scarlett_master.exe"
      Every sig::kInv* pattern must match exactly once in the executable sections. A function's entry is its match
      (INV_SUBMIT_TXN: the match - sig::kInvSubmitTxnBack, since its pattern starts past the entry Worldsmith hooks)
      and must equal the map's RVA. INV_NO_TXN is the 6-byte load at kInvAddItemsChecked's match + kInvNoTxnAt
      (displacement at +kInvNoTxnDispAt); ITEM_DB the 7-byte load at kInvItemDb's match + kInvItemDbAt. Each decoded
      data RVA must equal the map's. Exit 0 only if all of it holds.

The expected RVAs are the map's (worldsmith by worldsmithh, GPL-3.0-or-later; core/src/garage.rs, wallet.rs,
spawn.rs, public.tsv), offline evidence only: src/ holds none of them.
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


@dataclass(frozen=True)
class Function:
    """A game function: its entry is the match, or the match - offsets[back] when its pattern starts inside it."""
    name: str
    sig: str
    rva: int
    back: str = ""


@dataclass(frozen=True)
class Data:
    """A global read by a RIP-relative load at the match + offsets[at] (displacement at +disp_at, length len)."""
    name: str
    sig: str
    at: str
    disp_at: str
    length: str
    rva: int


FUNCTIONS = (
    Function("inventory_get", "kInvInventoryGet", 0x50AB0D0),
    Function("inv_begin_txn", "kInvBeginTxn", 0x2EC2410),
    Function("inv_op_init", "kInvOpInit", 0x2EBA520),
    Function("inv_txn_add", "kInvTxnAdd", 0x15A4F20),
    Function("inv_op_drop", "kInvOpDrop", 0xBFE920),
    Function("inv_submit_txn", "kInvSubmitTxn", 0xDAABA0, back="kInvSubmitTxnBack"),
    Function("inv_txn_remove", "kInvTxnRemove", 0x1D82990),
    Function("inv_add_items_checked", "kInvAddItemsChecked", 0x11FC930),
    Function("item_def", "kInvItemDef", 0xB1ED80),
    Function("money_cash_now", "kInvMoneyCashNow", 0xB7C9E0),
    Function("money_bank_now", "kInvMoneyBankNow", 0xB7C910),
)
DATA = (
    Data("inv_no_txn", "kInvAddItemsChecked", "kInvNoTxnAt", "kInvNoTxnDispAt", "kInvNoTxnLen", 0xAB3CD80),
    Data("item_db", "kInvItemDb", "kInvItemDbAt", "kInvRipDispAt", "kInvRipLen", 0xABB75A0),
)


def read_sigs(cpp_text: str) -> dict:
    """sig::kInv* string constants of addresses.cpp (adjacent literals joined)."""
    out = {}
    for m in re.finditer(r'const char\* const (kInv\w+)\s*=\s*((?:"[^"]*"\s*)+);', cpp_text):
        out[m.group(1)] = " ".join("".join(re.findall(r'"([^"]*)"', m.group(2))).split())
    return out


def read_offsets(h_text: str) -> dict:
    """sig::kInv* integer constants of addresses.h."""
    out = {}
    for m in re.finditer(r"inline constexpr \w+ (kInv\w+) = (0x[0-9a-fA-F]+|\d+);", h_text):
        out[m.group(1)] = int(m.group(2), 0)
    return out


def check(exe_blob: bytes, sigs: dict, offsets: dict, functions=FUNCTIONS, data=DATA, out=sys.stdout) -> bool:
    """One line per function and per data field; True when every pattern is unique and every RVA is the map's."""
    sections = ss.load_sections(exe_blob)
    ok = True
    hits = {}

    def unique(name):
        if name in hits:
            return hits[name]
        if name not in sigs:
            print(f"FAIL {name}: not in addresses.cpp", file=out)
            hits[name] = None
            return None
        found = ss.find_all(sections, sigs[name])
        if len(found) != 1:
            where = ", ".join(f"{h:#x}" for h in found) or "none"
            print(f"FAIL sig {name}: {len(found) if len(found) < 2 else '2+'} match(es) at {where}", file=out)
            hits[name] = None
            return None
        hits[name] = found[0]
        return found[0]

    for f in functions:
        hit = unique(f.sig)
        back = offsets.get(f.back, None) if f.back else 0
        if back is None:
            print(f"FAIL {f.name}: {f.back} not in addresses.h", file=out)
            ok = False
            continue
        if hit is None:
            ok = False
            continue
        entry = hit - back
        same = hit >= back and entry == f.rva
        print(f"{'ok  ' if same else 'FAIL'} {f.name}: {f.sig} once at {hit:#x} -> {entry:#x}; map {f.rva:#x} "
              f"{'equal' if same else 'DIFFERS'}", file=out)
        ok = ok and same
    for d in data:
        hit = unique(d.sig)
        geometry = [offsets.get(k) for k in (d.at, d.disp_at, d.length)]
        if any(g is None for g in geometry):
            missing = ", ".join(k for k, g in zip((d.at, d.disp_at, d.length), geometry) if g is None)
            print(f"FAIL {d.name}: {missing} not in addresses.h", file=out)
            ok = False
            continue
        if hit is None:
            ok = False
            continue
        at, disp_at, length = geometry
        target = ss.rip_target(sections, hit + at, disp_at, length)
        same = target == d.rva
        shown = "none" if target is None else f"{target:#x}"
        print(f"{'ok  ' if same else 'FAIL'} {d.name}: {d.sig} once, load at {hit + at:#x} -> data {shown}; "
              f"map {d.rva:#x} {'equal' if same else 'DIFFERS'}", file=out)
        ok = ok and same
    return ok


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    c = sub.add_parser("check", help="check every inventory signature on the Xbox executable")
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
    print("all inventory targets unique and equal to the map's RVAs" if ok else "inventory check FAILED")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
