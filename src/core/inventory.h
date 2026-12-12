// SPDX-License-Identifier: GPL-3.0-or-later
// from worldsmith by worldsmithh (garage.rs, wallet.rs, spawn.rs)
// Inventory transactions (docs/ws-phase1-plumbing-map.md section 3): thin wrappers over the game's own inventory
// functions, in Worldsmith's order (garage.rs add_one and remove_as, spawn.rs give_cash, wallet.rs balance and
// entry_at). A submitted transaction creates or removes items in the player's inventory, which the game saves: this
// changes SAVED PROGRESS. So no menu row calls these, and every saved-progress row stays greyed; phase 1 only
// resolves the signatures and tests the sequences.
//
// Every sequence refuses, before any call, off the game thread (game_thread::InGameThread) or when a call it needs
// was not found. The game-thread queue is closed in phase 1, so in the game they cannot run at all.
//
// Pure logic: the game is behind Calls (inventory_win.cpp is the real one, each call SEH-guarded; tests use a fake).
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>

#include "addresses.h"

namespace leonida::inventory {

inline constexpr size_t kOpSize = 0x400;        // INV_ADD_OP_SIZE is withheld; INV_OP_INIT writes up to +0x1e7
inline constexpr size_t kRemoveOpSize = 0x40;
inline constexpr size_t kRemoveOpReason = 0x10, kRemoveOpGuid = 0x18, kRemoveOpCount = 0x28, kRemoveOpHash = 0x30;
inline constexpr uint32_t kReasonRemove = 0x3B8F078A, kCashItem = 0x7C407083, kCashKind = 0xBC9403C8;
inline constexpr uintptr_t kInventoryQuery = 0x190;  // query pointer at [inv + 0x190 + 8]

using Guid = std::array<uint64_t, 2>;
// The ops live in Yoobe's own memory, 16-aligned as Worldsmith's `#[repr(C, align(16))]` buffers. The add op is
// oversized on purpose: INV_OP_INIT and INV_OP_DROP touch only the op's own fields, so no size is guessed.
struct alignas(16) AddOp { std::array<uint8_t, kOpSize> bytes{}; };
struct alignas(16) RemoveOp { std::array<uint8_t, kRemoveOpSize> bytes{}; };

// Absolute addresses (game base + offset); 0 = missed. no_txn and item_db are the data the two loads read.
struct Targets { uintptr_t inventory_get = 0, begin_txn = 0, op_init = 0, txn_add = 0, op_drop = 0, submit_txn = 0,
                 txn_remove = 0, add_items_checked = 0, no_txn = 0, item_def = 0, item_db = 0, cash_now = 0,
                 bank_now = 0; };  // absolute; 0 = missed
// From the resolved signatures: function entries plus base; the INV_NO_TXN and ITEM_DB loads decoded.
Targets TargetsFrom(const Addresses& a, std::span<const ScanRegion> regions, uintptr_t base);

enum class Need { Add, Remove, Cash, Balance, ItemDef };
// The Addresses names of the targets `n` needs that are missing, ", "-joined; "" when none is.
std::string MissingFor(const Targets& t, Need n);
// The startup log line: "inventory: wrappers ready (<missing names>|none missing); no menu row uses them,
// saved-progress rows stay greyed".
std::string StartupLine(const Targets& t);

// The game's inventory functions. Every method gives 0 / false / nullopt when its target is missing or the call
// faulted. Only the game thread may call the game functions (the sequences below check it).
class Calls {
 public:
  virtual ~Calls() = default;
  virtual const Targets& targets() const = 0;
  virtual bool Read(uintptr_t at, void* out, size_t n) = 0;                               // fault-safe
  virtual uintptr_t InventoryGet(uint32_t entity_id) = 0;
  virtual uint64_t BeginTxn(uintptr_t inv, uint32_t reason) = 0;                          // (inv, reason, 0, 0)
  virtual bool OpInit(AddOp& op, uint32_t hash, int64_t count, const Guid& parent, uint32_t slot,
                      uint32_t reason) = 0;                                               // (..., 0, reason, &zero, 0, 1)
  virtual uint8_t TxnAdd(uint64_t txn, AddOp& op) = 0;                                    // (txn, &op, 0)
  virtual bool OpDrop(AddOp& op) = 0;
  virtual bool Submit(uintptr_t inv, uint32_t* out, uint64_t* txn) = 0;
  virtual uint8_t TxnRemove(uint64_t txn, RemoveOp& op) = 0;                              // (txn, &op, 0)
  virtual bool AddItemsChecked(uintptr_t query, uint32_t* txn, uint32_t item, int64_t amount, uint32_t kind,
                               const uint8_t* flag) = 0;
  virtual std::optional<uint32_t> NoTxn() = 0;                                            // [INV_NO_TXN]
  virtual uintptr_t ItemDef(uint32_t hash) = 0;                                           // ITEM_DEF([ITEM_DB], hash)
  virtual std::optional<int64_t> CashNow() = 0;
  virtual std::optional<int64_t> BankNow() = 0;
};

struct AddRequest { uint32_t entity_id = 0; Guid parent{}; uint32_t slot = 0; uint32_t hash = 0; int64_t count = 1; uint32_t reason = 0; };
struct RemoveRequest { uint32_t entity_id = 0; Guid guid{}; int64_t count = 0; uint32_t hash = 0; uint32_t reason = kReasonRemove; };

// The 0x40-byte remove op: reason +0x10, GUID +0x18 (lo) / +0x20 (hi), count (i64) +0x28, hash +0x30, the rest 0.
RemoveOp BuildRemoveOp(const RemoveRequest& r);       // tag left 0 (REMOVE_OP_TAG withheld; worldsmith passes 0)

// The sequences. Each returns "" on success, else why. In order, each refuses with "not on the game thread" off the
// game thread, then with "the inventory call is missing: <names>" (MissingFor) - in both cases before any call -,
// then "no inventory for this entity" when INVENTORY_GET gives an implausible pointer.
//
// AddOne (garage.rs add_one): BEGIN (0: "the game refused the transaction"), OP_INIT into a zeroed 16-aligned op,
// TXN_ADD, OP_DROP, then SUBMIT always; a refused add gives "op refused (txn id 0x<out>)". If OP_INIT faulted, the
// add and the drop are skipped (the op is not a whole one), the transaction is still submitted (empty) and the result
// is kOpInitFailed.
//
// Both AddOne and RemoveOne: once BEGIN gave a transaction, SUBMIT always runs once. If it faulted (Submit false),
// kCommitFailed is the result, or is appended to the refusal already found ("<refusal>; <kCommitFailed>").
inline constexpr const char* kOpInitFailed = "the add op could not be built (INV_OP_INIT faulted)";
inline constexpr const char* kCommitFailed = "the transaction commit failed";
std::string AddOne(Calls& c, const AddRequest& r);    // "" = ok
// RemoveOne (garage.rs remove_as): BEGIN, BuildRemoveOp, TXN_REMOVE, then SUBMIT always, with no drop; a refused
// remove gives "the game refused it".
std::string RemoveOne(Calls& c, const RemoveRequest& r);
// GiveCash (spawn.rs give_cash): the query at [inv + kInventoryQuery + 8] (it must pass PtrOk), txn = [INV_NO_TXN],
// INV_ADD_ITEMS_CHECKED(query, &txn, kCashItem, amount, kCashKind, &zero flag); ok only if the game changed txn,
// else "the game refused it".
std::string GiveCash(Calls& c, uint32_t entity_id, uint32_t amount);
// MONEY_CASH_NOW / MONEY_BANK_NOW (wallet.rs balance); nullopt off the game thread or when that target is missing.
std::optional<int64_t> Balance(Calls& c, bool bank);

// inventory_win.cpp (leonida-win): ReadProcessMemory for reads, and each game function at its target, called inside
// one __try guard per call shape (an access violation gives 0 / false / nullopt instead of crashing the game). A
// missing target calls nothing. Nothing calls this in phase 1 except its test.
std::shared_ptr<Calls> ProcessInventory(const Targets& t);   // inventory_win.cpp: SEH-guarded calls

}  // namespace leonida::inventory
