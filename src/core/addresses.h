// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <optional>
#include <span>

#include "resolver.h"

namespace leonida {

// Image OFFSETS (not absolute addresses); the module base is added at run time.
// A missing signature leaves only its own field empty.
struct Addresses {
  std::optional<uintptr_t> script_tick;         // PLAYER_PED_ID handler (script hook; call site is +0x1a)
  std::optional<uintptr_t> pad_button;          // pad button bitmask writer
  std::optional<uintptr_t> pad_trigger;         // pad trigger writer
  std::optional<uintptr_t> pad_stick;           // pad left-stick writer
  std::optional<uintptr_t> native_lock_enter;   // native lock enter helper
  std::optional<uintptr_t> native_lock_leave;   // native lock leave helper
  // Task 8s: Worldsmith's script-task hold / release (scriptspawn.rs:9-10 PIN / UNPIN), the only game
  // functions its spawn and give path calls directly.
  std::optional<uintptr_t> task_pin;            // PIN (holder*, task): holds a running script task
  std::optional<uintptr_t> task_unpin;          // UNPIN (holder*): releases it once it is done
  // Soft swap (docs/soft-swap-map.md, "On Xbox 1.0.2.1"). Each is the image offset of a RIP-relative load in the
  // game's own code; RipTarget(regions, field, sig::kSoftSwapRipDispAt, sig::kSoftSwapRipLen) gives the data offset.
  std::optional<uintptr_t> model_map;           // lea of the model map (T1): buckets of 0x58 bytes from here
  std::optional<uintptr_t> model_map_count;     // load of the map's u32 bucket count (the map + 4)
  std::optional<uintptr_t> model_info_table;    // load of the pointer to the array of model-info pointers
  std::optional<uintptr_t> model_info_bits;     // load of the pointer to the table's validity bitset
  std::optional<uintptr_t> model_info_stride;   // load of the table's u32 stride
  std::optional<uintptr_t> local_player;        // load of the pointer to the player's ped (+0x20: its model info)
  // Mask checks (docs/character-mask-map.md section 1; read-only data). Each is the image offset of a RIP-relative
  // load, like the soft swap's; RipTarget(..., sig::kSoftSwapRipDispAt, sig::kSoftSwapRipLen) gives the data offset.
  std::optional<uintptr_t> appearance_stride;   // load of the u32 the appearance lookup multiplies a handle index by
  std::optional<uintptr_t> appearance_map;      // load of the pointer to the u16 slot map of that lookup
  std::optional<uintptr_t> appearance_pool;     // load of the pointer to the appearance records' pool (+0x70, +0x78)
  std::optional<uintptr_t> kit_table;           // load of the pointer to the kit tables (0x30 bytes per kit type)
  // Mod shop (docs/mod-shop-map.md; Worldsmith's spawn.rs calls). Game functions: their entries.
  std::optional<uintptr_t> item_component;      // (u32 entity id = vehicle + 0x9c) -> the car's item component
  std::optional<uintptr_t> item_install;        // (component, item definition, u32 more, 0)
  std::optional<uintptr_t> item_remove_slot;    // (component, u32 slot)
  std::optional<uintptr_t> look_rebuild;        // (component + 0x10, vehicle, 0xb, component + 0x60)
  std::optional<uintptr_t> entity_handle;       // (entity, out u64[2], 2): the entity's script handle
  // Mod shop data: each is the image offset of a 7-byte RIP-relative load or lea (displacement at +3); RipTarget(
  // regions, field, sig::kModShopRipDispAt, sig::kModShopRipLen) gives the data offset.
  std::optional<uintptr_t> item_registry;       // load of the item registry pointer
  std::optional<uintptr_t> item_pool;           // load of the item pool base (definition = pool + offset)
  std::optional<uintptr_t> paint_registry;      // load of the paint colour registry pointer
  std::optional<uintptr_t> entity_pools;        // lea of the entity pool array (vehicles: element 2)
  std::optional<uintptr_t> vt_appearance;       // lea of the appearance object's type (vtable)
  std::optional<uintptr_t> vt_catalog1;         // lea of a catalog entry's type (item, slot)
  std::optional<uintptr_t> vt_catalog2;         // lea of the other catalog entry type
  std::optional<uintptr_t> vt_decal;            // lea of the decal value type (a livery that is a decal)
  std::optional<uintptr_t> vt_modset;           // lea of the mod-set record type (a named list of parts)
  std::optional<uintptr_t> vt_kit;              // lea of the kit record type (a named list of mod sets)
  // Entity pools (docs/ws-phase1-plumbing-map.md section 2; read only). ENTITY_FROM_ID is a function entry; the other
  // two are 7-byte RIP-relative loads: RipTarget(regions, field, sig::kPoolRipDispAt, sig::kPoolRipLen) gives the data.
  std::optional<uintptr_t> entity_from_id;      // (u32 entity id) -> the entity (0: none)
  std::optional<uintptr_t> ped_pool;            // load of the ped pool pointer (fallback for entity pool element 3)
  std::optional<uintptr_t> entity_pool_records; // lea of the entity pool records (0x238 bytes each)
  // Game thread (docs/ws-phase1-plumbing-map.md section 1, option C). The function Worldsmith hooks at its entry (its
  // first 8 bytes are Worldsmith's, never read or written here), and the `E8 rel32` of each of its three direct
  // callers. Whether each call still targets the function is checked at run time (game_thread::PlanSites).
  std::optional<uintptr_t> game_thread_fn;      // the game-thread (frame flush) function's entry
  std::optional<uintptr_t> game_thread_site1;   // call site in caller 1 (the five-lock path)
  std::optional<uintptr_t> game_thread_site2;   // call site in caller 2 (reached through a vtable)
  std::optional<uintptr_t> game_thread_site3;   // call site in caller 3 (a frame-pipeline callback wrapper)
  // Inventory transactions (docs/ws-phase1-plumbing-map.md section 3; worldsmith by worldsmithh, garage.rs, wallet.rs,
  // spawn.rs). Function entries, except the two loads: RipTarget(regions, inv_no_txn, sig::kInvNoTxnDispAt,
  // sig::kInvNoTxnLen) and RipTarget(regions, item_db, sig::kInvRipDispAt, sig::kInvRipLen) give their data. These
  // change saved progress: no menu row calls them (inventory.h).
  std::optional<uintptr_t> inventory_get;          // (u32 entity id) -> the entity's inventory
  std::optional<uintptr_t> inv_begin_txn;          // (inventory, reason, 0, 0) -> transaction (0: refused)
  std::optional<uintptr_t> inv_op_init;            // builds an add op in the caller's buffer
  std::optional<uintptr_t> inv_txn_add;            // (txn, op, 0) -> ok
  std::optional<uintptr_t> inv_op_drop;            // frees what the op init allocated
  std::optional<uintptr_t> inv_submit_txn;         // (inventory, out u32, in/out txn): commits (Worldsmith hooks its entry)
  std::optional<uintptr_t> inv_txn_remove;         // (txn, remove op, 0) -> ok
  std::optional<uintptr_t> inv_add_items_checked;  // (query, in/out txn, item, amount, kind, flag): adds a stack
  std::optional<uintptr_t> inv_no_txn;             // load of the u32 "no transaction" value (inside the checked add)
  std::optional<uintptr_t> item_def;               // (item db, hash) -> item definition
  std::optional<uintptr_t> item_db;                // load of the item database pointer
  std::optional<uintptr_t> money_cash_now;         // () -> i64 cash balance
  std::optional<uintptr_t> money_bank_now;         // () -> i64 bank balance
};

Addresses ResolveAll(std::span<const uint8_t> image);
// Same, over several in-place regions (the executable sections); uniqueness is image-wide.
Addresses ResolveAllRegions(std::span<const ScanRegion> regions);

// The data offset a RIP-relative instruction at image offset `insn_offset` refers to: its end (`insn_offset +
// insn_len`) plus the signed 32-bit displacement at `insn_offset + disp_at`. Reads the displacement from the region
// that holds it; nullopt if none does, if the geometry is not 0 <= disp_at, disp_at + 4 <= insn_len, or if the
// target falls below the image start.
std::optional<uintptr_t> RipTarget(std::span<const ScanRegion> regions, uintptr_t insn_offset, int disp_at,
                                   int insn_len);

// The signatures, exposed so tests can build synthetic images.
namespace sig {
extern const char* const kScriptTick;
extern const char* const kPadButton;
extern const char* const kPadTrigger;
extern const char* const kPadStick;
extern const char* const kNativeLockEnter;
extern const char* const kNativeLockLeave;
extern const char* const kTaskPin;
extern const char* const kTaskUnpin;
// Soft swap: three of the game's own functions. Each field above is its signature's match + its *At offset.
extern const char* const kSoftSwapModelByHash;   // the model map lookup (key -> map value -> model info)
extern const char* const kSoftSwapModelInfo;     // its tail: map value -> model info, through the table
extern const char* const kSoftSwapLocalPlayer;   // the game's "is the player Lucia or Jason" test
inline constexpr uintptr_t kSoftSwapMapCountAt = 0x09;     // mov r10d, [rip + count]
inline constexpr uintptr_t kSoftSwapMapAt = 0x20;          // lea r10, [rip + map]
inline constexpr uintptr_t kSoftSwapInfoBitsAt = 0x0e;     // mov rax, [rip + bitset pointer]
inline constexpr uintptr_t kSoftSwapInfoTableAt = 0x26;    // mov rax, [rip + table pointer]
inline constexpr uintptr_t kSoftSwapInfoStrideAt = 0x3d;   // imul ecx, [rip + stride]
inline constexpr uintptr_t kSoftSwapLocalPlayerAt = 0x1f;  // mov rax, [rip + player ped pointer]
// Every soft swap load is 7 bytes with its displacement at +3.
inline constexpr int kSoftSwapRipDispAt = 3;
inline constexpr int kSoftSwapRipLen = 7;
// Mask checks. The appearance lookup has a byte-identical twin (another component pool), so it is not found by its
// own bytes: its one caller (kMaskAppearanceCaller, unique) calls it with an E8 at +0x12, and the call's target must
// then match kMaskAppearanceBody or nothing is resolved. The kit definition lookup is a 22-byte wrapper; two other
// wrappers of other tables look the same, so the right one is found through its caller and checked by where its jump lands (kMaskKitLookupBody).
extern const char* const kMaskAppearanceCaller;
extern const char* const kMaskAppearanceBody;
extern const char* const kMaskKitCaller;
extern const char* const kMaskKitDef;
extern const char* const kMaskKitLookupBody;
inline constexpr uintptr_t kMaskCallAt = 0x12;           // call rel32 inside kMaskAppearanceCaller
inline constexpr int kMaskCallDispAt = 1;                // E8 rel32: 5 bytes
inline constexpr int kMaskCallLen = 5;
inline constexpr uintptr_t kMaskAppearanceStrideAt = 0x14;  // imul ecx, [rip + stride]
inline constexpr uintptr_t kMaskAppearanceMapAt = 0x1b;     // mov rax, [rip + map pointer]
inline constexpr uintptr_t kMaskAppearancePoolAt = 0x31;    // mov rcx, [rip + pool pointer]
inline constexpr uintptr_t kMaskKitCallAt = 0x0b;           // call rel32 inside kMaskKitCaller
inline constexpr uintptr_t kMaskKitJumpAt = 0x11;           // jmp rel32 inside kMaskKitDef (E9, 5 bytes)
inline constexpr uintptr_t kMaskKitTableAt = 0x0a;          // add rcx, [rip + kit tables pointer]
// Mod shop (docs/mod-shop-map.md). Function entries:
extern const char* const kModShopItemComponent;
extern const char* const kModShopItemInstall;
extern const char* const kModShopItemRemoveSlot;
extern const char* const kModShopLookRebuild;
extern const char* const kModShopEntityHandle;
// Data: each signature starts at a function of the game that loads it; the field is the match + its *At offset.
extern const char* const kModShopItemRegistry;
extern const char* const kModShopItemPool;
extern const char* const kModShopPaintRegistry;
extern const char* const kModShopEntityPools;
extern const char* const kModShopVtAppearance;
extern const char* const kModShopVtCatalog1;
extern const char* const kModShopVtCatalog2;
extern const char* const kModShopVtDecal;
extern const char* const kModShopVtModSet;
extern const char* const kModShopVtKit;
inline constexpr uintptr_t kModShopItemRegistryAt = 0x19;   // mov r10, [rip + registry pointer]
inline constexpr uintptr_t kModShopItemPoolAt = 0x55;       // mov r9, [rip + pool]
inline constexpr uintptr_t kModShopPaintRegistryAt = 0x2e;  // mov rsi, [rip + paint registry pointer]
inline constexpr uintptr_t kModShopEntityPoolsAt = 0xb9;    // lea r9, [rip + pools]
inline constexpr uintptr_t kModShopVtAppearanceAt = 0x06;   // lea rax, [rip + vtable]
inline constexpr uintptr_t kModShopVtCatalog1At = 0x09;     // lea r8, [rip + vtable]
inline constexpr uintptr_t kModShopVtCatalog2At = 0x03;     // lea rdx, [rip + vtable]
inline constexpr uintptr_t kModShopVtDecalAt = 0x00;        // lea rdx, [rip + vtable]
inline constexpr uintptr_t kModShopVtModSetAt = 0x03;       // lea rcx, [rip + vtable]
inline constexpr uintptr_t kModShopVtKitAt = 0x03;          // lea rdx, [rip + vtable]
inline constexpr int kModShopRipDispAt = 3;
inline constexpr int kModShopRipLen = 7;
// Entity pools (docs/ws-phase1-plumbing-map.md section 2, "New signatures"). ENTITY_FROM_ID: its entry (match + 0).
extern const char* const kPoolEntityFromId;
extern const char* const kPoolPedPool;
extern const char* const kPoolEntityRecords;
inline constexpr uintptr_t kPoolPedPoolAt = 0x11;       // mov rax, [rip + ped pool pointer]
inline constexpr uintptr_t kPoolEntityRecordsAt = 0x00;  // lea rcx, [rip + records]
inline constexpr int kPoolRipDispAt = 3;
inline constexpr int kPoolRipLen = 7;
// Game thread (docs/ws-phase1-plumbing-map.md section 1). The body starts 8 bytes into the function, past the bytes
// Worldsmith patches: game_thread_fn = match - kGameThreadBodyBack (only if the match is at least that far in). Each
// caller's site is its match + its *At offset, where the `E8 rel32` into the function is.
extern const char* const kGameThreadBody;
extern const char* const kGameThreadCaller1;
extern const char* const kGameThreadCaller2;
extern const char* const kGameThreadCaller3;
inline constexpr uintptr_t kGameThreadBodyBack = 8;
inline constexpr uintptr_t kGameThreadCaller1At = 0x1f;  // its rel32 fits one aligned qword
inline constexpr uintptr_t kGameThreadCaller2At = 0x55;  // its rel32 fits one 16-aligned block
inline constexpr uintptr_t kGameThreadCaller3At = 0x04;  // its rel32 fits one 16-aligned block
// Inventory transactions (docs/ws-phase1-plumbing-map.md section 3, "Signatures"). Function entries are the match,
// except INV_SUBMIT_TXN: its signature starts kInvSubmitTxnBack bytes in, past the entry Worldsmith hooks, so
// inv_submit_txn = match - kInvSubmitTxnBack (only if the match is at least that far in). INV_NO_TXN is the 6-byte
// `mov eax, [rip + d]` (displacement at +2) at kInvAddItemsChecked's match + kInvNoTxnAt; ITEM_DB the 7-byte
// `mov r15, [rip + d]` (displacement at +3) at kInvItemDb's match + kInvItemDbAt.
extern const char* const kInvInventoryGet;
extern const char* const kInvBeginTxn;
extern const char* const kInvOpInit;
extern const char* const kInvTxnAdd;
extern const char* const kInvOpDrop;
extern const char* const kInvSubmitTxn;
extern const char* const kInvTxnRemove;
extern const char* const kInvAddItemsChecked;
extern const char* const kInvItemDef;
extern const char* const kInvItemDb;
extern const char* const kInvMoneyCashNow;
extern const char* const kInvMoneyBankNow;
inline constexpr uintptr_t kInvSubmitTxnBack = 8;
inline constexpr uintptr_t kInvNoTxnAt = 0x09;
inline constexpr int kInvNoTxnDispAt = 2;
inline constexpr int kInvNoTxnLen = 6;
inline constexpr uintptr_t kInvItemDbAt = 0x00;
inline constexpr int kInvRipDispAt = 3;
inline constexpr int kInvRipLen = 7;
}  // namespace sig

}  // namespace leonida
