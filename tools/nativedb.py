#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Developer aid: list the trusted entries of the ScriptHook VI NativeDB (CC BY 4.0, GTA VI Xbox 1.0.2.1).

Not shipped. Usage (stdlib only):
  python -I tools/nativedb.py find <regex>        trusted entries whose name matches
  python -I tools/nativedb.py show <hash|name>    one entry, all fields (any confidence level, flagged)
  python -I tools/nativedb.py trusted --tsv       all trusted entries
Option --db PATH (default reference/scripthook-vi-nativedb/db_1794606036_natives.json).

Trust rule (docs/leonida-features.md Part F; tests/nativedb_check.h applies the same rule): vi.confidence is
verified-high, verified-medium, verified-descriptive or corroborated, and the hash is not 0x09D5557CAEFDE2C9.
Hashes already named by Worldsmith in src/features/hashes.h are marked WS: Worldsmith's name wins there.
"""
import argparse
import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
DEFAULT_DB = ROOT / "reference" / "scripthook-vi-nativedb" / "db_1794606036_natives.json"
HASHES_H = ROOT / "src" / "features" / "hashes.h"
TRUSTED = {"verified-high", "verified-medium", "verified-descriptive", "corroborated"}
EXCLUDED = {0x09D5557CAEFDE2C9}


def load(db_path):
    with open(db_path, encoding="utf-8") as f:
        raw = json.load(f)
    out = []
    for ns, entries in raw.items():
        for key, e in entries.items():
            out.append((ns, int(key, 16), e))
    return out


def worldsmith_hashes():
    if not HASHES_H.exists():
        return set()
    text = HASHES_H.read_text(encoding="utf-8")
    # Only the Worldsmith-named part: everything before the NativeDB section.
    cut = text.find("// NativeDB (ScriptHook VI")
    if cut >= 0:
        text = text[:cut]
    return {int(h, 16) for h in re.findall(r"0x([0-9A-Fa-f]{16})\b", text)}


def trusted(h, e):
    return e.get("vi", {}).get("confidence") in TRUSTED and h not in EXCLUDED


def row(ns, h, e, ws):
    vi = e.get("vi", {})
    return "\t".join([
        f"0x{h:016X}", ns, e.get("name", ""), str(vi.get("argc", "?")), vi.get("confidence", ""),
        "WS" if h in ws else "",
    ])


def main(argv):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--db", default=str(DEFAULT_DB))
    sub = ap.add_subparsers(dest="cmd", required=True)
    f = sub.add_parser("find")
    f.add_argument("regex")
    s = sub.add_parser("show")
    s.add_argument("what")
    t = sub.add_parser("trusted")
    t.add_argument("--tsv", action="store_true")
    a = ap.parse_args(argv)
    if not Path(a.db).exists():
        print(f"NativeDB not found: {a.db}", file=sys.stderr)
        return 2
    entries = load(a.db)
    ws = worldsmith_hashes()
    if a.cmd == "find":
        rx = re.compile(a.regex, re.I)
        for ns, h, e in sorted(entries, key=lambda x: x[2].get("name", "")):
            if trusted(h, e) and rx.search(e.get("name", "")):
                print(row(ns, h, e, ws))
    elif a.cmd == "trusted":
        print("hash\tnamespace\tname\targc\tconfidence\tworldsmith")
        for ns, h, e in sorted(entries, key=lambda x: (x[0], x[2].get("name", ""))):
            if trusted(h, e):
                print(row(ns, h, e, ws))
    else:
        w = a.what
        hit = [x for x in entries if (re.fullmatch(r"0[xX][0-9A-Fa-f]+", w) and x[1] == int(w, 16))
               or x[2].get("name", "").lower() == w.lower()]
        if not hit:
            print("no such entry", file=sys.stderr)
            return 1
        for ns, h, e in hit:
            flags = []
            if not trusted(h, e):
                flags.append("UNTRUSTED: never use")
            if h in ws:
                flags.append("worldsmith-named: keep Worldsmith's name and call shape")
            print(f"{ns} 0x{h:016X} {' / '.join(flags)}")
            print(json.dumps(e, indent=2))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
