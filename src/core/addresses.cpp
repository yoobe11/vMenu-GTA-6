// SPDX-License-Identifier: GPL-3.0-or-later
#include "addresses.h"

#include <cstring>

#include "resolver.h"

namespace leonida {
namespace sig {
// Xbox signatures from docs/leonida-features.md Part A; each matches once on build 1.0.2.1.
// Every thread-local read `mov r64, gs:[0x58]` (65 48 8B ?? 25 58 00 00 00) is nine wildcards: darner rewrites
// those reads in the game's memory, so their live bytes differ from the image file (loader.log 2026-12-08: the
// three signatures that held one missed in game). tests/resolver_test.cpp checks the rewrite case.
const char* const kScriptTick =
    "56 57 53 48 83 EC 30 83 79 10 00 48 89 CE 78 37 48 8D 3D ?? ?? ?? ?? 48 89 F9 E8 ?? ?? ?? ?? "
    "48 8D 5C 24 20 48 89 D9 E8 ?? ?? ?? ?? C5 F8 10 03 48 8B 46 08 48 89 F9 C5 F8 11 00 48 83 C4 "
    "30 5B 5F 5E E9 ?? ?? ?? ?? 48 8B 06 48 B9 77 8A 9D F6 1F F1 71 64 48 89 08 EB B7";
const char* const kPadButton =
    "B8 01 00 00 00 C4 E2 69 F7 C0 45 85 C0 74 10 C5 FA 10 05 ?? ?? ?? ?? 09 81 A8 04 00 00 EB 0C "
    "F7 D0 C5 F8 57 C0 21 81 A8 04 00 00 48 63 C2 C5 FA 11 44 81 48 C3";
const char* const kPadTrigger =
    "56 57 48 83 EC 28 C5 F8 28 C2 C5 FA 10 54 24 60 C5 F8 28 CB 89 D6 48 89 CF E8 ?? ?? ?? ?? 89 "
    "F0 C5 FA 11 44 87 48 48 83 C4 28 5F 5E C3";
const char* const kPadStick =
    "56 48 83 EC 60 C5 78 29 44 24 50 C5 F8 29 7C 24 40 C5 F8 29 74 24 30 C5 F8 28 F9 C5 FA 10 81 "
    "D0 01 00 00 C5 FA 10 89 78 04 00 00 C5 F8 28 F2 48 89 CE E8";
const char* const kNativeLockEnter =
    "41 57 41 56 56 57 55 53 48 83 EC 28 8B 69 1C 48 8B 19 ?? ?? ?? ?? ?? ?? ?? ?? ?? 48 89 CE 48 "
    "8B 00 8B B8 54 14 00 00 83 FF FF 0F 84";
const char* const kNativeLockLeave =
    "48 8B 01 FF 49 10 75 2A 49 B8 00 00 00 00 FF FF FF FF 44 8D 48 FF 48 89 C2 4D 09 C1 F0 4C 0F "
    "B1 09 48 39 C2 75 EC";
// Task 8s. Function entries of Worldsmith's PIN (image + 0x0381_A110) and UNPIN (image + 0x0205_D410),
// scriptspawn.rs:9-10 (worldsmith by worldsmithh, GPL-3.0-or-later). The rip-relative TLS-index loads,
// calls, the forward jump's rel32 and the gs:[0x58] reads (see above) are wildcards; what stays (the entry, the
// read of the script context at +0x1478 of the thread block) keeps them unique. Each matches once on build 1.0.2.1.
const char* const kTaskPin =
    "41 57 41 56 41 54 56 57 53 48 83 EC 38 48 89 D7 8B 05 ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? 48 89 CE 48 8B "
    "04 C2 80 B8 08 00 00 00 00 75 05 E8 ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? 48 8B 00 48 8B 98 78 14 00 00 48 "
    "85 DB 0F 94 C0 48 85 FF 0F 94 C1 08 C1 0F 85";
const char* const kTaskUnpin =
    "41 57 41 56 41 54 56 57 53 48 83 EC 28 83 39 00 48 89 CE 0F 84 ?? ?? ?? ?? 48 8D 4C 24 20 BA 02 00 00 00 E8 "
    "?? ?? ?? ?? 8B 05 ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? ?? 8B 3E 48 8B 04 C1 80 B8 08 00 00 00 00 0F 84";
// Soft swap (docs/soft-swap-map.md, "On Xbox 1.0.2.1"). Each runs from a function's entry far enough to pin the
// layout the swap relies on; only the RIP displacements are wildcards. Each matches once on build 1.0.2.1
// (tools/soft_swap_sigs.py check).
// The model map lookup Worldsmith calls as model_by_hash (spawn.rs:332-337, worldsmith by worldsmithh,
// GPL-3.0-or-later), from its entry to the read of the second list's pointer: bucket = map + 0x58 * (key % count);
// +0x0c entry count, +0x10 u64 keys, +0x20 u32 values; with its third argument 0 it reports no model when the
// value's index is in the bucket's second list (+0x2c u32 count, +0x30 u32 values).
const char* const kSoftSwapModelByHash =
    "56 57 55 53 48 85 C9 74 4B 44 8B 15 ?? ?? ?? ?? 4D 85 D2 74 3F 49 89 D1 48 89 C8 31 D2 49 F7 F2 4C 8D 15 ?? ?? "
    "?? ?? 48 6B D2 58 42 8B 44 12 0C 48 85 C0 74 1F 4A 8D 54 12 08 48 C1 E0 03 4C 8B 52 08 4D 89 D3 49 39 0B 74 11 "
    "49 83 C3 08 48 83 C0 F8 75 F1 31 C0 5B 5D 5F 5E C3 48 8B 42 18 4D 29 D3 B9 03 20 00 00 C4 C2 F0 F7 CB 8B 0C 88 "
    "45 84 C0 75 5E 8B 42 24 48 85 C0 74 56 41 89 CA 48 8B 52 28";
// Map value -> model info: index = value & 0x3fffff; nothing unless the index's bit is set in the bitset; else
// *(table + index * stride). Worldsmith's model_info (spawn.rs:322-326) reads the same table and bitset.
const char* const kSoftSwapModelInfo =
    "81 E1 FF FF 3F 00 81 F9 FF FF 3F 00 74 3B 48 8B 05 ?? ?? ?? ?? 89 CA 41 89 C9 C1 EA 03 41 83 E1 07 44 0F B6 04 "
    "10 48 8B 05 ?? ?? ?? ?? 48 85 C0 0F 94 C2 45 0F A3 C8 73 17 84 D2 75 17 0F AF 0D ?? ?? ?? ?? 48 8B 04 08 C3 B9 "
    "FF FF FF FF EB BE B2 01 EB E5 31 C0 C3";
// The game's own protagonist test: [[player ped] + 0x20] + 0x60 (model info, then its u64 key) against Jason's key
// 0xfbf1dae41545b75d and Lucia's key 0x6b13b6b43f959856. The global is Worldsmith's local_player (build.rs:30).
const char* const kSoftSwapLocalPlayer =
    "0F B6 05 ?? ?? ?? ?? 0F B6 C9 48 BA 5D B7 45 15 E4 DA F1 FB 45 31 C0 C1 E1 0A C1 E0 04 09 C1 48 8B 05 ?? ?? ?? "
    "?? 48 8B 40 20 48 8B 40 60 48 39 D0 48 BA 56 98 95 3F B4 B6 13 6B 41 0F 94 C0 48 39 D0 B8 02 00 00 00 41 0F 45 "
    "C0 8D 84 08 00 04 00 00 C3";
// Mask checks (docs/character-mask-map.md section 1, "Where things are"; worldsmith by worldsmithh, GPL-3.0-or-later,
// outfit.rs APPEARANCE and KIT_DEF). The caller: it reads a ped's handle ([ped + 0x9c]), calls the appearance lookup
// and tests a field of the record. Each matches once on build 1.0.2.1 (tools/soft_swap_sigs.py check).
const char* const kMaskAppearanceCaller =
    "56 48 83 EC 20 48 85 C9 74 2A 8B 89 9C 00 00 00 89 D6 E8 ?? ?? ?? ?? 48 85 C0 74 18 83 B8 54 01 00 00 00";
// The appearance lookup: handle -> record. The handle's type bits must be 3 ((h & 0x3e0000) == 0x60000); the slot is
// the u16 at map[(h & 0x1ffff) * stride + 7] (0xffff = none); the record is slot * [pool + 0x78] + [pool + 0x70].
const char* const kMaskAppearanceBody =
    "89 C8 25 00 00 3E 00 3D 00 00 06 00 75 34 81 E1 FF FF 01 00 0F AF 0D ?? ?? ?? ?? 48 8B 05 ?? ?? ?? ?? 83 C1 07 "
    "0F B7 04 48 48 3D FF FF 00 00 74 11 48 8B 0D ?? ?? ?? ?? 48 0F AF 41 78 48 03 41 70 C3 31 C0 C3";
// The kit definition lookup wrapper (kit type in cl): rcx = tables + type * 0x30, then a jump into a hash lookup. Two
// other wrappers of other tables look the same and so do their lookups, so neither the wrapper nor the lookup is found
// by its own bytes: the variant lookup calls the right wrapper (one match), the target must match kMaskKitDef, and its
// jump (E9, at +0x11) must land on kMaskKitLookupBody.
const char* const kMaskKitCaller =
    "56 53 48 83 EC 28 44 89 C6 89 CB E8 ?? ?? ?? ?? 48 85 C0 74 ?? 48 63 50 0C 48 85 D2 7E ?? 48 8B 48 10 39 31 74 ??";
const char* const kMaskKitDef = "0F B6 C1 48 8D 0C 40 C1 E1 04 48 03 0D ?? ?? ?? ?? E9 ?? ?? ?? ??";
// The shared lookup the right wrapper jumps to: table ready byte (+0x28) must be 1, group count (+0x18), groups (+0x20),
// control byte = key & 0x7f, group = (key >> 7) & (count - 1), 0xd0 bytes a group.
const char* const kMaskKitLookupBody =
    "56 57 53 80 79 28 01 0F 85 B1 00 00 00 8B 41 18 48 85 C0 74 70 41 89 D1 4C 8B 41 20 41 89 D2 44 8D 58 FF 41 80 "
    "E1 7F 41 C1 EA 07 C4 C1 79 6E C1 C4 E2 79 78 C0 45 21 DA 49 69 F2 D0 00 00 00";
// Mod shop (docs/mod-shop-map.md, "Game functions" and "Data"): Worldsmith's car-look calls and data (spawn.rs
// install_items, remove_def, rebuild_look, respray, item_defs, paint_colours, appearance, liveries, is_live_vehicle;
// scriptthread.rs handle_of; worldsmith by worldsmithh, GPL-3.0-or-later). Rel32 and RIP displacements are wildcards;
// none holds a gs:[0x58] read. Each matches once on build 1.0.2.1 (tools/mod_shop_sigs.py check). Function entries:
// the item component lookup (a leaf: entity id -> pool slot -> component).
const char* const kModShopItemComponent =
    "89 C8 25 00 00 3E 00 3D 00 00 04 00 75 3A 81 E1 FF FF 01 00 0F AF 0D ?? ?? ?? ?? 48 8B 05 ?? ?? ?? ?? 83 C1 1E 0F "
    "B7 04 48";
// install item: reads the component's count (+0x304) and list (+0x308) and the definition's item (+0x20).
const char* const kModShopItemInstall =
    "41 57 41 56 41 55 41 54 56 57 55 53 48 81 EC 58 04 00 00 48 89 CE 45 89 C7 48 89 D7 44 8B 42 20 8B 89 04 03 00 00 "
    "44 89 CD 48 8B 96 08 03 00 00";
const char* const kModShopItemRemoveSlot =
    "41 57 41 56 41 55 41 54 56 57 55 53 48 83 EC 68 44 8B A1 04 03 00 00 4D 85 E4 0F 84 ?? ?? ?? ?? 4C 8B B1 08 03 00 "
    "00 89 D7 48 89 CE 45 31 FF 48 8D 5C 24 40";
const char* const kModShopLookRebuild =
    "55 41 57 41 56 41 55 41 54 56 57 53 B8 38 10 00 00 E8 ?? ?? ?? ?? 48 29 C4 48 8D AC 24 80 00 00 00 48 83 79 10 00 0F "
    "84 ?? ?? ?? ?? 4C 89 CE 45 89 C6";
const char* const kModShopEntityHandle =
    "41 56 56 57 53 48 83 EC 38 C5 F8 57 C0 48 89 D6 48 89 CF C5 F8 29 44 24 20 41 83 F8 02 74 20 41 83 F8 01 75 1E 48 "
    "89 F9";
// Data loads, from the start of a game function that makes them to the load itself.
const char* const kModShopItemRegistry =
    "41 56 56 57 55 53 48 81 EC 80 00 00 00 C5 F8 29 7C 24 70 C5 F8 29 74 24 60 4C 8B 15 ?? ?? ?? ??";
const char* const kModShopItemPool =
    "41 56 56 57 55 53 48 83 EC 20 48 89 CE E8 ?? ?? ?? ?? 84 C0 0F 84 ?? ?? ?? ?? 48 8B 4E 20 E8 ?? ?? ?? ?? 4C 8B 05 "
    "?? ?? ?? ?? 4D 85 C0 74 56 8B 48 10 85 C9 74 4F 41 80 78 20 01 75 0B 41 80 78 21 01 0F 85 ?? ?? ?? ?? 41 8B 50 14 "
    "48 85 D2 74 34 4D 8B 40 18 4C 8B 0D ?? ?? ?? ??";
const char* const kModShopPaintRegistry =
    "41 57 41 56 56 57 53 48 83 EC 20 48 89 CE B9 98 00 00 00 E8 ?? ?? ?? ?? 48 85 C0 74 11 48 89 F2 48 89 C1 48 89 C6 "
    "E8 ?? ?? ?? ?? 48 89 F0 48 8B 35 ?? ?? ?? ??";
const char* const kModShopEntityPools =
    "56 57 53 48 83 EC 20 44 0F B6 81 B0 00 00 00 44 3A 82 B0 00 00 00 0F 85 ?? ?? ?? ?? 41 83 F8 01 0F 85 ?? ?? ?? ?? "
    "44 8B 41 60 B9 FF FF 01 00 4C 89 C0 48 25 FF FF 01 00 48 3D FF FF 01 00 75 20 31 C0 8B 52 60 49 89 D0 49 21 C8 49 "
    "39 C8 75 64 31 C9 48 39 C8 0F 94 C0 48 83 C4 20 5B 5F 5E C3 41 B9 11 05 00 00 4C 8D 15 ?? ?? ?? ?? C4 42 30 F7 C8 "
    "4F 8B 0C CA 4D 85 C9 74 C5 4D 8B 51 28 41 8B 71 30 41 BB 11 0A 00 00 41 C1 E8 16 45 8B 14 82 C4 42 20 F7 DA 41 21 "
    "F2 41 31 F2 41 8B 71 08 45 31 D8 0F AF F0 49 03 31 31 C0 45 09 D0 48 0F 44 C6 EB 8E B9 11 05 00 00 4C 8D 0D ?? ?? "
    "?? ??";
const char* const kModShopVtAppearance =
    "56 57 48 83 EC 28 48 8D 05 ?? ?? ?? ?? 48 89 01 C7 81 C4 00 00 00 00 00 00 00 48 8B 81 C8 00 00 00";
// Long: the next function differs only in the vtable it stores, so the signature runs on into it.
const char* const kModShopVtCatalog1 =
    "56 57 48 83 EC 28 48 89 C8 4C 8D 05 ?? ?? ?? ?? 4C 89 00 C7 40 34 00 00 00 00 48 8B 48 38 48 85 C9 75 33 31 C9 89 "
    "48 30 48 C7 40 38 00 00 00 00 89 48 24 48 8B 48 28 48 85 C9 75 2B C7 40 20 00 00 00 00 48 C7 40 28 00 00 00 00 85 "
    "D2 75 29 48 83 C4 28 5F 5E C3 48 89 C6 89 D7 E8 ?? ?? ?? ?? 89 FA 48 89 F0 EB BC 48 89 C6 89 D7 E8 ?? ?? ?? ?? 89 "
    "FA 48 89 F0 EB C4 BA 48 00 00 00 48 89 C1 48 89 C6 E8 ?? ?? ?? ?? 48 89 F0 EB C2 CC CC CC 56 57 48 83 EC 28 48 89 "
    "C8 4C 8D 05 ?? ?? ?? ??";
// Its constructor (no .pdata record), from `mov rax, rcx`.
const char* const kModShopVtCatalog2 =
    "48 89 C8 48 8D 15 ?? ?? ?? ?? C5 F8 57 C0 48 89 10 C5 FC 11 40 08 66 C7 40 28 00 00 C7 40 2A FF 00 00 00";
// Its constructor's store of the type (no .pdata record), from the lea, running into the next stub.
const char* const kModShopVtDecal =
    "48 8D 15 ?? ?? ?? ?? C4 E3 79 1D C1 03 89 48 08 48 89 10 C5 F8 11 40 10 89 48 20 C4 E3 79 15 48 24 00 C6 40 26 01 "
    "89 48 27 C3 CC CC CC CC CC CC CC CC CC CC CC CC CC 48 85 D2 74 08 48 89 D1 E9 ?? ?? ?? ?? C3 CC CC 56";
// Mod-set and kit record constructors (no .pdata record), from `mov rax, rcx` to the end of the zeroing.
const char* const kModShopVtModSet =
    "48 89 C8 48 8D 0D ?? ?? ?? ?? C5 F8 57 C0 48 89 08 31 C9 89 48 08 89 48 0B C5 FC 11 40 10 C5 FC 11 40 26 C5 F8 77 C3";
const char* const kModShopVtKit =
    "48 89 C8 48 8D 15 ?? ?? ?? ?? C5 F8 57 C0 48 89 10 C7 40 08 00 00 00 00 C5 FC 11 40 10 48 C7 40 2E 00 00 00 00 C5 F8 77 C3";
// Entity pools (docs/ws-phase1-plumbing-map.md section 2; worldsmith by worldsmithh, GPL-3.0-or-later: shape.rs
// ENTITY_FROM_ID, game.rs PED_POOL, public.tsv ENTITY_POOL_RECORDS). Each matches once on build 1.0.2.1.
// ENTITY_FROM_ID: the wrapper and the start of its callee (Worldsmith's 8-byte code check alone is not unique).
const char* const kPoolEntityFromId =
    "48 83 EC 28 E8 ?? ?? ?? ?? 48 85 C0 74 09 48 8B 40 30 48 83 C4 28 C3 31 C0 EB F7 CC CC CC CC CC B8 11 05 00 00";
// PED_POOL: the function that loads it, to `mov rax, [rip + d]` at +0x11.
const char* const kPoolPedPool = "56 48 83 EC 20 8B 51 0C 48 81 FA FF FF 01 00 74 57 48 8B 05 ?? ?? ?? ??";
// ENTITY_POOL_RECORDS: its `lea rcx, [rip + d]`.
const char* const kPoolEntityRecords = "48 8D 0D ?? ?? ?? ?? BF 08 00 00 00 45 31 F6 48 01 CD 81 E6 FF FF 01 00";
// Game thread (docs/ws-phase1-plumbing-map.md section 1, "Candidate sites"; worldsmith by worldsmithh,
// GPL-3.0-or-later: gamethread.rs GAMETHREAD_SITE, the function its on_tick runs at). The map's A pattern: the
// function from its 9th byte (set the flush flag, then the first three flush calls). It never covers the 8 bytes
// Worldsmith patches. Each matches once on build 1.0.2.1 (tools/game_thread_sigs.py check).
const char* const kGameThreadBody =
    "53 48 83 EC 28 C6 05 ?? ?? ?? ?? 01 E8 ?? ?? ?? ?? E8 ?? ?? ?? ?? E8 ?? ?? ?? ??";
// The map's C1, C2 and C3 patterns: the three direct callers of that function, each up to and including its call.
const char* const kGameThreadCaller1 =
    "48 8D 05 ?? ?? ?? ?? 48 8D B4 24 18 01 00 00 48 89 06 E8 ?? ?? ?? ?? 48 89 F1 E8 ?? ?? ?? ?? E8 ?? ?? ?? ??";
const char* const kGameThreadCaller2 =
    "56 48 83 EC 30 8B 05 ?? ?? ?? ?? 48 85 C0 74 23 48 C1 E0 04 31 C9 48 8D 15 ?? ?? ?? ?? 45 31 C0 44 03 44 11 0C 48 "
    "83 C1 10 48 39 C8 75 F2 45 85 C0 75 06 48 83 C4 30 5E C3 48 8D 05 ?? ?? ?? ?? 48 8D 74 24 28 48 89 06 E8 ?? ?? ?? "
    "?? 48 89 F1 E8 ?? ?? ?? ?? E8 ?? ?? ?? ??";
const char* const kGameThreadCaller3 =
    "48 83 EC 28 E8 ?? ?? ?? ?? B0 01 48 83 C4 28 C3 48 83 EC 28 E8 ?? ?? ?? ?? B0 01 48 83 C4 28 C3 E9 ?? ?? ?? ?? CC "
    "CC CC CC CC CC CC CC CC CC CC 48 83 EC 28 31 C9";
// Inventory transactions (docs/ws-phase1-plumbing-map.md section 3, "Signatures"; worldsmith by worldsmithh,
// GPL-3.0-or-later: garage.rs add_one / remove_as, spawn.rs give_cash, wallet.rs entry_at / balance). The map's
// patterns verbatim; each matches once on build 1.0.2.1 (tools/inventory_sigs.py check).
// INVENTORY_GET: the wrapper and its ped-component callee (Worldsmith's 8-byte code check alone is not unique).
const char* const kInvInventoryGet =
    "48 83 EC 28 E8 ?? ?? ?? ?? 48 85 C0 74 09 48 8B 40 18 48 83 C4 28 C3 31 C0 EB F7 CC CC CC CC CC 89 C8 25 00 00 3E "
    "00 3D 00 00 06 00 75 3A 81 E1 FF FF 01 00 0F AF 0D ?? ?? ?? ?? 48 8B 05 ?? ?? ?? ?? 83 C1 26 0F B7 04 48 48 3D FF "
    "FF 00 00 74 17 48 8B 0D ?? ?? ?? ?? 48 0F AF 81 68 02 00 00 48 03 81 60 02 00 00 C3 31 C0 C3 CC CC CC CC CC 56";
const char* const kInvBeginTxn = "48 83 EC 28 89 D0 48 8D 54 24 27 44 88 02 41 89 C0 E8 ?? ?? ?? ?? 90 48 83 C4 28";
const char* const kInvOpInit = "41 57 41 56 56 57 55 53 48 81 EC 48 01 00 00 44 8B 94 24 B0 01 00 00 48 89 CE";
const char* const kInvTxnAdd = "41 56 56 57 53 48 81 EC 18 02 00 00 48 8D 5C 24 30 48 89 CE 48 8D 7C 24 2F";
const char* const kInvOpDrop = "41 57 41 56 56 57 53 48 83 EC 20 48 8D 05 ?? ?? ?? ?? 48 89 CE 48 89 01 31 C0";
// INV_SUBMIT_TXN from its 9th byte: Worldsmith hooks its entry (events.rs), so the first 8 bytes are never read here.
// The shortest pattern of the set (unique today, the least robust).
const char* const kInvSubmitTxn = "89 D6 49 8B 10 48 8D 1D ?? ?? ?? ?? 48 85 D2 74 1F";
const char* const kInvTxnRemove = "41 56 56 57 53 48 83 EC 68 48 8D 44 24 2F 48 89 CE 44 88 00 4C 8D 44 24 30";
// INV_ADD_ITEMS_CHECKED (no .pdata record; CC padding after it). Its `mov eax, [rip + d]` at +9 reads INV_NO_TXN.
const char* const kInvAddItemsChecked = "4D 85 C9 0F 8F ?? ?? ?? ?? 8B 05 ?? ?? ?? ?? 89 02 C3 CC CC CC CC CC CC";
const char* const kInvItemDef = "56 57 48 83 EC 28 89 D6 48 89 CF E8 ?? ?? ?? ?? 84 C0 74 13 89 F1 E8 ?? ?? ?? ??";
// ITEM_DB: a `mov r15, [rip + d]` in a game function that walks it.
const char* const kInvItemDb = "4C 8B 3D ?? ?? ?? ?? 44 89 E8 44 39 ED 74 2E FF C5 89 E8 44 39 E8 73 1C";
// MONEY_CASH_NOW and MONEY_BANK_NOW share their body; each runs on into what follows it.
const char* const kInvMoneyCashNow =
    "48 83 EC 28 48 8B 05 ?? ?? ?? ?? 48 85 C0 74 17 8B 88 9C 00 00 00 E8 ?? ?? ?? ?? 48 89 C1 48 83 C4 28 E9 ?? ?? ?? "
    "?? 31 C0 EB F0 CC CC CC CC CC 48 85 C9 74 10 BA 83 70 40 7C 41 B8 61 DE F2 96";
const char* const kInvMoneyBankNow =
    "48 83 EC 28 48 8B 05 ?? ?? ?? ?? 48 85 C0 74 17 8B 88 9C 00 00 00 E8 ?? ?? ?? ?? 48 89 C1 48 83 C4 28 E9 ?? ?? ?? "
    "?? 31 C0 EB F0 CC CC CC CC CC 56";
}  // namespace sig

namespace {
// True if the bytes at image offset `at` match `pattern` (IDA style) over its whole length.
bool PatternAt(std::span<const ScanRegion> regions, uintptr_t at, std::string_view pattern) {
  size_t n = 0;
  for (size_t i = 0; i < pattern.size();) {
    while (i < pattern.size() && pattern[i] == ' ') ++i;
    if (i >= pattern.size()) break;
    ++n;
    while (i < pattern.size() && pattern[i] != ' ') ++i;
  }
  for (const auto& r : regions) {
    if (at < r.rva || at - r.rva > r.bytes.size() || r.bytes.size() - (at - r.rva) < n) continue;
    return FindUnique(r.bytes.subspan(at - r.rva, n), pattern) == std::optional<uintptr_t>(0);
  }
  return false;
}

std::optional<uintptr_t> Plus(std::optional<uintptr_t> match, uintptr_t at) {
  if (!match) return std::nullopt;
  return *match + at;
}
}  // namespace

std::optional<uintptr_t> RipTarget(std::span<const ScanRegion> regions, uintptr_t insn_offset, int disp_at,
                                   int insn_len) {
  if (disp_at < 0 || disp_at + 4 > insn_len) return std::nullopt;
  const uintptr_t at = insn_offset + static_cast<uintptr_t>(disp_at);
  if (at < insn_offset) return std::nullopt;
  for (const auto& r : regions) {
    if (at < r.rva || at - r.rva > r.bytes.size() || r.bytes.size() - (at - r.rva) < 4) continue;
    int32_t disp = 0;
    std::memcpy(&disp, r.bytes.data() + (at - r.rva), sizeof disp);
    const int64_t end = static_cast<int64_t>(insn_offset) + insn_len;
    const int64_t target = end + disp;
    if (target < 0) return std::nullopt;
    return static_cast<uintptr_t>(target);
  }
  return std::nullopt;
}

Addresses ResolveAllRegions(std::span<const ScanRegion> regions) {
  Addresses a;
  a.script_tick = FindUniqueAcross(regions, sig::kScriptTick);
  a.pad_button = FindUniqueAcross(regions, sig::kPadButton);
  a.pad_trigger = FindUniqueAcross(regions, sig::kPadTrigger);
  a.pad_stick = FindUniqueAcross(regions, sig::kPadStick);
  a.native_lock_enter = FindUniqueAcross(regions, sig::kNativeLockEnter);
  a.native_lock_leave = FindUniqueAcross(regions, sig::kNativeLockLeave);
  a.task_pin = FindUniqueAcross(regions, sig::kTaskPin);
  a.task_unpin = FindUniqueAcross(regions, sig::kTaskUnpin);
  const auto by_hash = FindUniqueAcross(regions, sig::kSoftSwapModelByHash);
  a.model_map_count = Plus(by_hash, sig::kSoftSwapMapCountAt);
  a.model_map = Plus(by_hash, sig::kSoftSwapMapAt);
  const auto info = FindUniqueAcross(regions, sig::kSoftSwapModelInfo);
  a.model_info_bits = Plus(info, sig::kSoftSwapInfoBitsAt);
  a.model_info_table = Plus(info, sig::kSoftSwapInfoTableAt);
  a.model_info_stride = Plus(info, sig::kSoftSwapInfoStrideAt);
  a.local_player = Plus(FindUniqueAcross(regions, sig::kSoftSwapLocalPlayer), sig::kSoftSwapLocalPlayerAt);
  // Mask checks: the appearance lookup through its caller's call, only if the target is the expected body.
  if (const auto caller = FindUniqueAcross(regions, sig::kMaskAppearanceCaller)) {
    const auto fn = RipTarget(regions, *caller + sig::kMaskCallAt, sig::kMaskCallDispAt, sig::kMaskCallLen);
    if (fn && PatternAt(regions, *fn, sig::kMaskAppearanceBody)) {
      a.appearance_stride = *fn + sig::kMaskAppearanceStrideAt;
      a.appearance_map = *fn + sig::kMaskAppearanceMapAt;
      a.appearance_pool = *fn + sig::kMaskAppearancePoolAt;
    }
  }
  // The kit wrapper through the variant lookup's call (its caller is unique, the wrappers are not): the target must be
  // a wrapper whose jump lands on the shared lookup body, or nothing is resolved.
  if (const auto caller = FindUniqueAcross(regions, sig::kMaskKitCaller)) {
    const auto wrapper = RipTarget(regions, *caller + sig::kMaskKitCallAt, sig::kMaskCallDispAt, sig::kMaskCallLen);
    if (wrapper && PatternAt(regions, *wrapper, sig::kMaskKitDef)) {
      const auto body = RipTarget(regions, *wrapper + sig::kMaskKitJumpAt, sig::kMaskCallDispAt, sig::kMaskCallLen);
      if (body && PatternAt(regions, *body, sig::kMaskKitLookupBody)) a.kit_table = *wrapper + sig::kMaskKitTableAt;
    }
  }
  a.item_component = FindUniqueAcross(regions, sig::kModShopItemComponent);
  a.item_install = FindUniqueAcross(regions, sig::kModShopItemInstall);
  a.item_remove_slot = FindUniqueAcross(regions, sig::kModShopItemRemoveSlot);
  a.look_rebuild = FindUniqueAcross(regions, sig::kModShopLookRebuild);
  a.entity_handle = FindUniqueAcross(regions, sig::kModShopEntityHandle);
  a.item_registry = Plus(FindUniqueAcross(regions, sig::kModShopItemRegistry), sig::kModShopItemRegistryAt);
  a.item_pool = Plus(FindUniqueAcross(regions, sig::kModShopItemPool), sig::kModShopItemPoolAt);
  a.paint_registry = Plus(FindUniqueAcross(regions, sig::kModShopPaintRegistry), sig::kModShopPaintRegistryAt);
  a.entity_pools = Plus(FindUniqueAcross(regions, sig::kModShopEntityPools), sig::kModShopEntityPoolsAt);
  a.vt_appearance = Plus(FindUniqueAcross(regions, sig::kModShopVtAppearance), sig::kModShopVtAppearanceAt);
  a.vt_catalog1 = Plus(FindUniqueAcross(regions, sig::kModShopVtCatalog1), sig::kModShopVtCatalog1At);
  a.vt_catalog2 = Plus(FindUniqueAcross(regions, sig::kModShopVtCatalog2), sig::kModShopVtCatalog2At);
  a.vt_decal = Plus(FindUniqueAcross(regions, sig::kModShopVtDecal), sig::kModShopVtDecalAt);
  a.vt_modset = Plus(FindUniqueAcross(regions, sig::kModShopVtModSet), sig::kModShopVtModSetAt);
  a.vt_kit = Plus(FindUniqueAcross(regions, sig::kModShopVtKit), sig::kModShopVtKitAt);
  a.entity_from_id = FindUniqueAcross(regions, sig::kPoolEntityFromId);
  a.ped_pool = Plus(FindUniqueAcross(regions, sig::kPoolPedPool), sig::kPoolPedPoolAt);
  a.entity_pool_records = Plus(FindUniqueAcross(regions, sig::kPoolEntityRecords), sig::kPoolEntityRecordsAt);
  if (const auto body = FindUniqueAcross(regions, sig::kGameThreadBody); body && *body >= sig::kGameThreadBodyBack)
    a.game_thread_fn = *body - sig::kGameThreadBodyBack;
  a.game_thread_site1 = Plus(FindUniqueAcross(regions, sig::kGameThreadCaller1), sig::kGameThreadCaller1At);
  a.game_thread_site2 = Plus(FindUniqueAcross(regions, sig::kGameThreadCaller2), sig::kGameThreadCaller2At);
  a.game_thread_site3 = Plus(FindUniqueAcross(regions, sig::kGameThreadCaller3), sig::kGameThreadCaller3At);
  a.inventory_get = FindUniqueAcross(regions, sig::kInvInventoryGet);
  a.inv_begin_txn = FindUniqueAcross(regions, sig::kInvBeginTxn);
  a.inv_op_init = FindUniqueAcross(regions, sig::kInvOpInit);
  a.inv_txn_add = FindUniqueAcross(regions, sig::kInvTxnAdd);
  a.inv_op_drop = FindUniqueAcross(regions, sig::kInvOpDrop);
  if (const auto submit = FindUniqueAcross(regions, sig::kInvSubmitTxn); submit && *submit >= sig::kInvSubmitTxnBack)
    a.inv_submit_txn = *submit - sig::kInvSubmitTxnBack;
  a.inv_txn_remove = FindUniqueAcross(regions, sig::kInvTxnRemove);
  const auto checked = FindUniqueAcross(regions, sig::kInvAddItemsChecked);
  a.inv_add_items_checked = checked;
  a.inv_no_txn = Plus(checked, sig::kInvNoTxnAt);
  a.item_def = FindUniqueAcross(regions, sig::kInvItemDef);
  a.item_db = Plus(FindUniqueAcross(regions, sig::kInvItemDb), sig::kInvItemDbAt);
  a.money_cash_now = FindUniqueAcross(regions, sig::kInvMoneyCashNow);
  a.money_bank_now = FindUniqueAcross(regions, sig::kInvMoneyBankNow);
  return a;
}

Addresses ResolveAll(std::span<const uint8_t> image) {
  const ScanRegion whole{image, 0};
  return ResolveAllRegions(std::span<const ScanRegion>(&whole, 1));
}

}  // namespace leonida
