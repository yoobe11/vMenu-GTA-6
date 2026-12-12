# Mod shop shops (shop sets, mod sets, kits): memory map

Companion to `docs/mod-shop-map.md` and `docs/mod-shop-shops-plan.md`. Built on `feat/mod-shop-shops` (not installed; checks pending in `docs/in-game-checks.md`). Mapped 2026-12-12, read only, by scratch
scripts (not shipped). Sources:

- **The game's parser struct table** in `game_scarlett_master.exe` (1.0.2.1), read with SixNG's
  `exeschema` example (`E:\GTA Modding\tools\SixNG\crates\sixng-core\examples\exeschema.rs`). The parser builds
  these records in memory with these member offsets, so this is the main evidence for in-memory offsets.
- **Game code**: each record's constructor and destructor (capstone disassembly). They write the same offsets.
- **The in-game log** (`loader.log`, "mod shop dump:" lines from `Shop::DumpParts`): two appearance objects
  (Primo, Merit LX) and 237 part key records, compared field by field with the SixNG data dumps.
- SixNG data dumps (`E:\GTA Modding\work\out\modshop_inst`) for counts only. No game data is in this repo.
- Worldsmith source (`reference/worldsmith-src-2026-12-11`): it reads **no** shop set, mod set or kit. Its
  appearance scan (`core/src/spawn.rs`, `appearance`) also keeps only the first object per model, like ours.
  Nothing new was taken from it.

Every RVA below is evidence only: the port finds each one by signature and never carries an RVA.

## In one paragraph

The records the mod shop reads are the game's parser structs, loaded from the `packs` meta files. All four
derive from one base (8-byte vtable at +0). The vehicle record (our "appearance object") has the shops that
serve it at **+0xA0** and its specialist at **+0xB8**; a part record has the shops that sell it at **+0x40**.
Each shop set is a **6-byte bit set** (48 bits, shop n = bit n, shops 0..43). Arrays are `{u32 count, u32
capacity, pointer}`; every list here holds **u32 name hashes** (stride 4). The vehicle's mod-set list (+0x38)
holds mod-set **names**, so the mod-set records must be found by a scan: their vtable is **0x063E2F80**, found by
a new signature. The vehicle's +0x48 list is its **kits**; kit **0x9F1A2AA1**, on every vehicle, holds the 319
"global" respray parts, so these come through kits (vtable **0x063E2FD0**, a second new signature).

## Records

### Vehicle record = appearance object (parser struct 0x78814510, size 0xD0, vtable 0x063E3020)

| Offset | Type | Meaning | Evidence | Confidence |
|---|---|---|---|---|
| +0x00 | ptr | vtable 0x063E3020 | map; its `parser_GetStructure` (vtable slot 8, 0x032D2D90) returns struct 0x78814510 | confirmed |
| +0x08 | u32 | record name hash | schema; Primo 0x719830C2, Merit LX 0x59EF7961 in the log = data | confirmed |
| +0x0C | u32 | game name hash | schema; 0 in both logs = data | confirmed |
| +0x10 | bool | `06031d29` | schema; 1 in log = data | confirmed |
| +0x14 | u32 | item id | schema; Primo 0x318D0040 in log = data | confirmed |
| +0x18 | u64 | model key (`vehicleType`) | schema; map; log | confirmed |
| +0x20 | u32 | handling hash | schema; 0 in log = data | confirmed |
| +0x28 / +0x2C / +0x30 | u32 count, u32 cap, ptr -> u32[] | own parts list (`381baf1b`) | schema; Primo 87, Merit LX 74 = data | confirmed |
| +0x38 / +0x3C / +0x40 | u32 count, u32 cap, ptr -> u32[] | **mod-set names** (`modSets`) | schema; Primo 136, Merit LX 154 = data; stride below | confirmed |
| +0x48 / +0x4C / +0x50 | same | **kit names** (`aeb6536d`) | schema; 2 in both logs = data; all 1,478 entries in the data are kit names | confirmed |
| +0x58 / +0x5C / +0x60 | same | vehicle tags | schema; 1 in log = data | confirmed |
| +0x68 | struct 0x28 | `b6b97572`: +0x68 bool, +0x70 `Required` array, +0x80 `Blocked` array | schema; bool 0 (Primo) / 1 (Merit LX) in log = data | confirmed |
| +0x90 | array | `1a93d716` (u32 hashes, meaning unknown) | schema | confirmed offset |
| **+0xA0** | 6-byte bit set | **shops that serve it** (`15f6ea2a`, enum `ModShops`) | schema (bit set over enum 0x3AC987DE, values 0..43); constructor 0x05B52B70 writes 8 bytes at +0x9E (its last 6 = +0xA0..+0xA5) | offset confirmed; values not yet seen in memory |
| +0xA8 | array | `b6bdf2c1` | schema | confirmed offset |
| **+0xB8** | 6-byte bit set | **specialist shop** (`5f648f4f`) | schema; constructor writes 8 bytes at +0xB6 (+0xB8..+0xBD) | offset confirmed; values not yet seen in memory |
| +0xC0 | array of struct 0x689F5CA3 (64 bytes each) | `9e3c15c1` | schema | confirmed offset |

**Element stride of the lists = 4 (u32 hashes).** Schema: element type "string" sub 7 (a 4-byte hash; the
members laid out next to such fields are 4 bytes apart). Memory: the arrays sit back to back in the resource.
Primo: +0x30 = 0x2110B281EC, +0x40 = 0x2110B28348 (0x15C = 87 x 4), +0x50 = 0x2110B28568 (0x220 = 136 x 4),
+0x60 = 0x2110B28570 (2 x 4). Merit LX gives the same (74 x 4, 154 x 4, 2 x 4). Mod-set and kit entries are
**names, not pointers**.

**Array layout** `{u32 count, u32 capacity, T* data}`: the log (count twice, then the pointer), SixNG's PSO reader
("u32 count, u32 capacity, u64 pointer"), and the mod-set destructor (0x057EB290: frees `[rax+0x38]`, then zeroes
`+0x30` count, `+0x34` capacity, `+0x38` pointer).

### Part record = the key record at def+0x10 (parser struct 0x0CAEF606, size 0x48, vtable 0x063E2240)

| Offset | Type | Meaning | Evidence | Confidence |
|---|---|---|---|---|
| +0x00 | ptr | vtable 0x063E2240 (= the map's "catalog entry type 1") | log: all 573 logged keys carry it; `parser_GetStructure` 0x032DBCE0 returns struct 0x0CAEF606 | confirmed |
| +0x08 | u32 | part name hash (= def+0x20) | schema; log | confirmed |
| +0x0C | u32 | slot hash | schema; log | confirmed |
| +0x10 | u32 | item id | schema; log | confirmed |
| +0x14 | u32 | brand | schema | confirmed offset |
| +0x18 | u32 | `7a5c560d` | schema | confirmed offset |
| +0x20 | array (u32) | `7e5d1612` | schema; log counts = data | confirmed |
| +0x30 | array (u32) | features | schema; log counts = data | confirmed |
| **+0x40** | 6-byte bit set | **shops that sell it** (`5f648f4f`) | schema; constructor 0x05A4DB40 writes 8 bytes at +0x3E (+0x40..+0x45) | offset confirmed; values not yet seen in memory |

The 237 distinct key records in the log all match the `packs` copy of their part (name, slot, item), none the
older copy in `data.rpf`. So **read the shop set through def+0x10** (the record the live definition points to),
not through scanned entries: `data.rpf` holds an older copy of many parts with other items and shop sets.

Side note: the map's "catalog entry type 2" (vtable 0x063E21F0) is parser struct 0x77F2B89E (size 0x30). Its
+0x0C is `attachBone`, not a slot, and it has no shop set. Only 1 of its 2,027 names (data.rpf) is also a part
name, so the current `slot_of` use is harmless in practice.

### Mod set (parser struct 0x63368D27, size 0x48, vtable 0x063E2F80) — new

| Offset | Type | Meaning | Evidence | Confidence |
|---|---|---|---|---|
| +0x00 | ptr | vtable **0x063E2F80** | its `parser_GetStructure` 0x032D3590 returns struct slot 0x06AF4E48 (hash 0x63368D27, size 0x48); only this vtable points to it; the constructor and destructor load it | confirmed |
| +0x08 | u32 | mod-set name hash (what vehicle +0x40 lists) | schema; 67,773 of 67,843 vehicle entries in the data are mod-set names | confirmed offset; in-memory values unconfirmed |
| +0x0C, +0x0D, +0x0E | bool | `4aa26283`, `179b3865`, `8d86de89` | schema | confirmed offset |
| +0x10 / +0x14 / +0x18 | u32 count, cap, ptr -> u32[] | slots | schema; destructor | confirmed |
| **+0x20 / +0x24 / +0x28** | u32 count, cap, ptr -> u32[] | **its parts** (`bf340aab`): part name hashes, looked up in the item definitions like the own list | schema; destructor (frees +0x28, zeroes +0x20/+0x24/+0x28) | confirmed offset |
| +0x30 / +0x34 / +0x38 | same | `075e71bf` | schema; destructor | confirmed |
| **+0x40** | 6-byte bit set | the set's own shop set (`5f648f4f`); meaning not proven (2,000 of 3,837 are 0) | schema; constructor 0x05A0A590 clears +0x26..+0x45 | offset confirmed; meaning unconfirmed |

### Kit (parser struct 0x02EBC22C, size 0x38, vtable 0x063E2FD0) — new, for the respray parts

| Offset | Type | Meaning | Evidence | Confidence |
|---|---|---|---|---|
| +0x00 | ptr | vtable **0x063E2FD0** | `parser_GetStructure` 0x032D31E0 returns struct slot 0x06AF4FC0 (hash 0x02EBC22C, size 0x38); only this vtable points to it | confirmed |
| +0x08 | u32 | kit name hash (what vehicle +0x50 lists) | schema | confirmed offset |
| +0x10 | array (u32) | slots | schema | confirmed offset |
| **+0x20 / +0x24 / +0x28** | u32 count, cap, ptr -> u32[] | **its mod-set names** | schema | confirmed offset |
| +0x30 | 6-byte bit set | kit shop set | schema; constructor 0x05A17750 writes 8 bytes at +0x2E | confirmed offset |

## Shop set format

`ModShops` enum (0x3AC987DE), values -1 and 0..43; bit set sub type 2 = 8-bit words. 44 bits in 6 bytes; bit n =
byte n/8, bit n%8, so a little-endian read gives **shop n = bit n**. SixNG prints the same bytes reversed as hex,
which is how the plan's shop numbers were made, so the numbers carry over unchanged. The constructors never write
bytes +6 and +7 (padding): **read 6 bytes, or a u64 masked with 0x00000FFFFFFFFFFF**.

Empty = no bit: in every copy of the 14 vehicles with no serving shop, the 6 bytes are all zero, and the
constructors zero them. So empty is **0 after masking** (confirmed for the format; not yet seen in memory).

## New signatures (vtable through a `lea` in the record's constructor)

Same method as `kModShopVtCatalog2`: rel32 / RIP displacements wildcarded; counted over the executable sections
with `tools/soft_swap_sigs.py` (`load_sections`, `find_all`, `rip_target`). The load is at match + At, `lea r64,
[rip+d]`, disp at 3, length 7 (`kModShopRipDispAt` / `kModShopRipLen`).

| Name | Pattern | Matches | Match RVA | At | Gives |
|---|---|---|---|---|---|
| vt_modset (mod-set placement constructor) | `48 89 C8 48 8D 0D ?? ?? ?? ?? C5 F8 57 C0 48 89 08 31 C9 89 48 08 89 48 0B C5 FC 11 40 10 C5 FC 11 40 26 C5 F8 77 C3` | 1 | 0x05A0A590 | 0x03 (`lea rcx`) | **0x063E2F80** |
| vt_kit (kit placement constructor) | `48 89 C8 48 8D 15 ?? ?? ?? ?? C5 F8 57 C0 48 89 10 C7 40 08 00 00 00 00 C5 FC 11 40 10 48 C7 40 2E 00 00 00 00 C5 F8 77 C3` | 1 | 0x05A17750 | 0x03 (`lea rdx`) | **0x063E2FD0** |

Margins: the mod-set pattern is unique from its first 25 bytes; the kit pattern needs all 41 (29 bytes match 8
times). The only other references to the two vtables are the destructors 0x057EB290 / 0x057EA4B0; a destructor
pattern for the mod set matched 3 times, so it was not used.

**How the vtables were found.** Vtable slot 8 of every record is `parser_GetStructure` (`mov rax, [rip+slot];
ret`); the slot's static header holds the struct hash and size (the layout `exeschema.rs` documents). Checked on
the two known vtables first: 0x063E3020 -> 0x78814510 and 0x063E2240 -> 0x0CAEF606. Then each target struct's
slot -> its only `parser_GetStructure` -> the only vtable pointing to it.

## How the build can reach each list

- **Own parts**: vehicle +0x28/+0x30, as today.
- **Mod-set parts**: in the same `ScanAround` pass, also match `vt_modset` and keep name (+0x08) -> record. For
  each name in vehicle +0x38/+0x40, read the record's +0x20/+0x28 list.
- **Respray and other kit parts**: also match `vt_kit`. For each name in vehicle +0x48/+0x50, read kit +0x20/+0x28
  (mod-set names), then each mod set as above. In the data, kit 0x9F1A2AA1 is on every vehicle record and reaches
  all 319 "global" respray parts (slot 0x45080836). Kits also reach 863 of the 1,059 shop parts no vehicle or mod
  set reaches (including 282 of the 291 orphan liveries). These are **not** the paint colour registry: they are
  ordinary part records in item definitions. Whether they relate to the registry was not checked.
- **Vehicle +0x28 holds no mod-set names**: 0 of its 53,216 entries in the data are mod-set or kit names (part
  and mod-set names never collide). Telling them apart is still cheap: a hash in the item definitions is a part;
  one in the mod-set index is a mod set.
- **Duplicates**: `packs` copies of the same mod set, kit or part are identical (0 differ). `data.rpf` has an
  older layout (mod set 64 bytes and kit 48 bytes, with no shop set). If several mod-set or kit records with one
  name are in memory, OR their shop sets and join their lists.

## Blocker / risk found: one model, several vehicle records

37 models have **two different vehicle records** with the same model key (+0x18), for example a police variant
(tag 0x79FBB0C5 = `joaat("police")`). Examples: Aleutian (54 own parts, all car shops / 6 parts, no shop),
Buffalo, Bison 900, Bison 1800. Today's scan (and Worldsmith's) keeps the **first** object found per model, so a
civilian car can get the police record's shop sets (empty for the Aleutian). Which record a given car uses is
**unconfirmed**. Without evidence, a safe rule: keep every object per model; for a car, prefer the one whose
own list (+0x30) holds the most of the car's fitted items; log the candidates.

## What the build can rely on

- Offsets: vehicle +0xA0 / +0xB8, part +0x40, mod set +0x08 / +0x20 / +0x28 / +0x40, kit +0x08 / +0x20 / +0x28 /
  +0x30, vehicle +0x38/+0x40 (mod sets) and +0x48/+0x50 (kits). Shop sets are 6 bytes, shop n = bit n.
- List elements are u32 name hashes, stride 4; arrays are `{u32 count, u32 cap, ptr}`.
- `vt_modset` 0x063E2F80 and `vt_kit` 0x063E2FD0 from the two signatures above (each unique on 1.0.2.1).
- Part shop set read through def+0x10 (the live record).

## How Customize uses the shop sets

A shop page lists, per slot in the game's order, the parts whose shop set has that shop or the car's standard layer
(`StandardShopFor(served)`: 11 "Any car shop (standard parts)", else 16 for bikes; Ruling R16b, 2026-12-13). The game's
shops sell the standard layer too: the user saw Transmission 2 and 3 (shop set {11, 42}) in a specialist shop whose
own set has only Transmission 1. The row's count counts that set; Max upgrades takes the shop's own last part per slot
(R13). Options are not sorted: game order is the record's own list, then its mod sets' lists. Mod set 0x9D92380C lists
0xFB581211, 0x31CA7EF5, 0x20D4DD0A, which may be highest first, so "last" is not known to be "top" for performance parts.

## What must be checked in game

1. Dump 0xD0 bytes of the appearance object (today 0x80) and 0x48 of the key record: +0xA0 / +0xB8 / +0x40
   should give the plan's numbers (Primo: serves 0x020000000EFD, specialist bit 0; primo_bonnet_01: bit 11).
2. The scan finds the mod sets and kits: log their counts (the `packs` data has 1,339 mod-set names and 29 kits)
   and how many of the car's +0x40 names resolve (Primo: 136).
3. One mod set: +0x20 count and the first hashes match its parts.
4. The several-records-per-model case: on an Aleutian or Buffalo, log every object for the model and which one
   matches the car's fitted parts.
5. One of the 14 "no serving shop" vehicles (e.g. Coquette): +0xA0 reads 0 after masking.
