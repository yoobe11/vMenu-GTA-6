#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Developer aid: check the mod shop signatures (src/core/addresses.{h,cpp}) on the Xbox executable.

Not shipped; stdlib only; reads the executable read-only. The map it serves is docs/mod-shop-map.md. Same method as
tools/soft_swap_sigs.py, whose PE and pattern helpers it uses.

  python -I tools/mod_shop_sigs.py check "E:\\Game\\Grand Theft Auto VI\\game\\game_scarlett_master.exe"
      For each sig::kModShop* pattern: it must match exactly once in the executable sections. A game function's
      match must be Worldsmith's RVA for it; a data field's RIP-relative load (match + sig::kModShop*At) must decode
      to Worldsmith's data RVA. Exit 0 only if every pattern is unique and every RVA is equal.

The expected RVAs are Worldsmith's constants (worldsmith by worldsmithh, GPL-3.0-or-later; core/src/spawn.rs and
scriptthread.rs), offline evidence only: src/ holds none of them.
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
    """A game function the port calls: its signature starts at the entry."""
    name: str
    sig: str
    rva: int
    source: str


@dataclass(frozen=True)
class Data:
    """A global or type the port reads: found through a RIP-relative load in game code."""
    name: str
    sig: str
    at: str
    rva: int
    source: str


FUNCTIONS = (
    Function("item_component", "kModShopItemComponent", 0x4E68150, "spawn.rs install_items comp_of"),
    Function("item_install", "kModShopItemInstall", 0x3D1E560, "spawn.rs install_items install"),
    Function("item_remove_slot", "kModShopItemRemoveSlot", 0x4691A0, "spawn.rs remove_def remove"),
    Function("look_rebuild", "kModShopLookRebuild", 0x82C970, "spawn.rs rebuild_look"),
    Function("entity_handle", "kModShopEntityHandle", 0x2A6520, "scriptthread.rs handle_of"),
)
DATA = (
    Data("item_registry", "kModShopItemRegistry", "kModShopItemRegistryAt", 0xAB83EB8, "spawn.rs item_defs"),
    Data("item_pool", "kModShopItemPool", "kModShopItemPoolAt", 0xAB83EC0, "spawn.rs item_defs"),
    Data("paint_registry", "kModShopPaintRegistry", "kModShopPaintRegistryAt", 0xA922F70, "spawn.rs paint_colours"),
    Data("entity_pools", "kModShopEntityPools", "kModShopEntityPoolsAt", 0xABBE7C0,
         "Worldsmith's offsets.entity_pools (spawn.rs is_live_vehicle)"),
    Data("vt_appearance", "kModShopVtAppearance", "kModShopVtAppearanceAt", 0x63E3020, "spawn.rs appearance vt_obj"),
    Data("vt_catalog1", "kModShopVtCatalog1", "kModShopVtCatalog1At", 0x63E2240, "spawn.rs appearance vt_e1"),
    Data("vt_catalog2", "kModShopVtCatalog2", "kModShopVtCatalog2At", 0x63E21F0, "spawn.rs appearance vt_e2"),
    Data("vt_decal", "kModShopVtDecal", "kModShopVtDecalAt", 0x63E1150, "spawn.rs liveries"),
    Data("vt_modset", "kModShopVtModSet", "kModShopVtModSetAt", 0x63E2F80, "docs/mod-shop-shops-map.md"),
    Data("vt_kit", "kModShopVtKit", "kModShopVtKitAt", 0x63E2FD0, "docs/mod-shop-shops-map.md"),
)


def read_sigs(cpp_text: str) -> dict:
    """sig::kModShop* string constants of addresses.cpp (adjacent literals joined)."""
    out = {}
    for m in re.finditer(r'const char\* const (kModShop\w+)\s*=\s*((?:"[^"]*"\s*)+);', cpp_text):
        out[m.group(1)] = " ".join("".join(re.findall(r'"([^"]*)"', m.group(2))).split())
    return out


def read_offsets(h_text: str) -> dict:
    """sig::kModShop* integer constants of addresses.h."""
    out = {}
    for m in re.finditer(r"inline constexpr \w+ (kModShop\w+) = (0x[0-9a-fA-F]+|\d+);", h_text):
        out[m.group(1)] = int(m.group(2), 0)
    return out


def check(exe_blob: bytes, sigs: dict, offsets: dict, functions=FUNCTIONS, data=DATA, out=sys.stdout) -> bool:
    """One line per function and per data field; True when every pattern is unique and every RVA is equal."""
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

    for f in functions:
        hit = unique(f.sig)
        if hit is None:
            ok = False
            continue
        same = hit == f.rva
        print(f"{'ok  ' if same else 'FAIL'} {f.name}: {f.sig} once at {hit:#x}; Worldsmith {f.rva:#x} ({f.source}) "
              f"{'equal' if same else 'DIFFERS'}", file=out)
        ok = ok and same
    disp_at, insn_len = offsets.get("kModShopRipDispAt"), offsets.get("kModShopRipLen")
    if disp_at is None or insn_len is None:
        print("FAIL kModShopRipDispAt / kModShopRipLen: not in addresses.h", file=out)
        return False
    for d in data:
        hit, at = unique(d.sig), offsets.get(d.at)
        if hit is None or at is None:
            if at is None:
                print(f"FAIL {d.name}: {d.at} not in addresses.h", file=out)
            ok = False
            continue
        target = ss.rip_target(sections, hit + at, disp_at, insn_len)
        same = target == d.rva
        shown = "none" if target is None else f"{target:#x}"
        print(f"{'ok  ' if same else 'FAIL'} {d.name}: {d.sig} once, load at {hit + at:#x} -> data {shown}; "
              f"Worldsmith {d.rva:#x} ({d.source}) {'equal' if same else 'DIFFERS'}", file=out)
        ok = ok and same
    return ok


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    c = sub.add_parser("check", help="check every mod shop signature on the Xbox executable")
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
    print("all mod shop targets unique and equal to Worldsmith's RVAs" if ok else "mod shop check FAILED")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
