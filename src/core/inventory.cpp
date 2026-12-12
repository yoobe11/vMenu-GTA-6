// SPDX-License-Identifier: GPL-3.0-or-later
// from worldsmith by worldsmithh (garage.rs, wallet.rs, spawn.rs)
// The inventory sequences (inventory.h): Worldsmith's add_one and remove_as (garage.rs), give_cash (spawn.rs) and
// balance (wallet.rs), behind the game-thread and missing-target refusals. No game memory is touched here: every
// game call goes through Calls.
#include "inventory.h"

#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <utility>

#include "entity_pools.h"
#include "game_thread.h"

namespace leonida::inventory {

namespace {

using Field = std::pair<const char*, uintptr_t>;

std::string Join(std::initializer_list<Field> fields) {
  std::string out;
  for (const auto& [name, at] : fields) {
    if (at) continue;
    if (!out.empty()) out += ", ";
    out += name;
  }
  return out;
}

// "" when the sequence may run; otherwise why not. No call is made either way.
std::string Refusal(const Calls& c, Need n) {
  if (!game_thread::InGameThread()) return "not on the game thread";
  const std::string missing = MissingFor(c.targets(), n);
  if (!missing.empty()) return "the inventory call is missing: " + missing;
  return {};
}

// A commit that faulted (Submit false) is never success, and never hides an earlier refusal: it is appended to it.
std::string AndCommit(std::string result, bool committed) {
  if (committed) return result;
  return result.empty() ? std::string(kCommitFailed) : result + "; " + kCommitFailed;
}

void Put(RemoveOp& op, size_t at, const void* v, size_t n) { std::memcpy(op.bytes.data() + at, v, n); }

}  // namespace

Targets TargetsFrom(const Addresses& a, std::span<const ScanRegion> regions, uintptr_t base) {
  auto fn = [&](const std::optional<uintptr_t>& f) -> uintptr_t { return f ? base + *f : 0; };
  auto data = [&](const std::optional<uintptr_t>& f, int disp_at, int len) -> uintptr_t {
    const auto at = f ? RipTarget(regions, *f, disp_at, len) : std::nullopt;
    return at ? base + *at : 0;
  };
  Targets t;
  t.inventory_get = fn(a.inventory_get);
  t.begin_txn = fn(a.inv_begin_txn);
  t.op_init = fn(a.inv_op_init);
  t.txn_add = fn(a.inv_txn_add);
  t.op_drop = fn(a.inv_op_drop);
  t.submit_txn = fn(a.inv_submit_txn);
  t.txn_remove = fn(a.inv_txn_remove);
  t.add_items_checked = fn(a.inv_add_items_checked);
  t.no_txn = data(a.inv_no_txn, sig::kInvNoTxnDispAt, sig::kInvNoTxnLen);
  t.item_def = fn(a.item_def);
  t.item_db = data(a.item_db, sig::kInvRipDispAt, sig::kInvRipLen);
  t.cash_now = fn(a.money_cash_now);
  t.bank_now = fn(a.money_bank_now);
  return t;
}

std::string MissingFor(const Targets& t, Need n) {
  switch (n) {
    case Need::Add:
      return Join({{"inventory_get", t.inventory_get}, {"inv_begin_txn", t.begin_txn}, {"inv_op_init", t.op_init},
                   {"inv_txn_add", t.txn_add}, {"inv_op_drop", t.op_drop}, {"inv_submit_txn", t.submit_txn}});
    case Need::Remove:
      return Join({{"inventory_get", t.inventory_get}, {"inv_begin_txn", t.begin_txn},
                   {"inv_txn_remove", t.txn_remove}, {"inv_submit_txn", t.submit_txn}});
    case Need::Cash:
      return Join({{"inventory_get", t.inventory_get}, {"inv_add_items_checked", t.add_items_checked},
                   {"inv_no_txn", t.no_txn}});
    case Need::Balance:
      return Join({{"money_cash_now", t.cash_now}, {"money_bank_now", t.bank_now}});
    case Need::ItemDef:
      return Join({{"item_def", t.item_def}, {"item_db", t.item_db}});
  }
  return {};
}

std::string StartupLine(const Targets& t) {
  const std::string missing =
      Join({{"inventory_get", t.inventory_get}, {"inv_begin_txn", t.begin_txn}, {"inv_op_init", t.op_init},
            {"inv_txn_add", t.txn_add}, {"inv_op_drop", t.op_drop}, {"inv_submit_txn", t.submit_txn},
            {"inv_txn_remove", t.txn_remove}, {"inv_add_items_checked", t.add_items_checked},
            {"inv_no_txn", t.no_txn}, {"item_def", t.item_def}, {"item_db", t.item_db},
            {"money_cash_now", t.cash_now}, {"money_bank_now", t.bank_now}});
  return "inventory: wrappers ready (" + (missing.empty() ? std::string("none missing") : missing) +
         "); no menu row uses them, saved-progress rows stay greyed";
}

RemoveOp BuildRemoveOp(const RemoveRequest& r) {
  RemoveOp op;  // zeroed; the tag (REMOVE_OP_TAG, withheld) stays 0 as Worldsmith passes it
  Put(op, kRemoveOpReason, &r.reason, sizeof r.reason);
  Put(op, kRemoveOpGuid, &r.guid[0], sizeof r.guid[0]);
  Put(op, kRemoveOpGuid + 8, &r.guid[1], sizeof r.guid[1]);
  Put(op, kRemoveOpCount, &r.count, sizeof r.count);
  Put(op, kRemoveOpHash, &r.hash, sizeof r.hash);
  return op;
}

std::string AddOne(Calls& c, const AddRequest& r) {
  if (std::string why = Refusal(c, Need::Add); !why.empty()) return why;
  const uintptr_t inv = c.InventoryGet(r.entity_id);
  if (!pools::PtrOk(inv)) return "no inventory for this entity";
  uint64_t txn = c.BeginTxn(inv, r.reason);
  if (txn == 0) return "the game refused the transaction";
  AddOp op;  // zeroed, 16-aligned
  const bool built = c.OpInit(op, r.hash, r.count, r.parent, r.slot, r.reason);
  const uint8_t ok = built ? c.TxnAdd(txn, op) : uint8_t{0};
  if (built) c.OpDrop(op);  // its result is not used: Worldsmith's drop has none, and nothing else can be done
  uint32_t out = 0;
  const bool committed = c.Submit(inv, &out, &txn);  // always: a begun transaction is never left open
  if (!built) return AndCommit(kOpInitFailed, committed);
  if (ok == 0) {
    char buf[48];
    std::snprintf(buf, sizeof buf, "op refused (txn id 0x%x)", static_cast<unsigned>(out));
    return AndCommit(buf, committed);
  }
  return AndCommit("", committed);
}

std::string RemoveOne(Calls& c, const RemoveRequest& r) {
  if (std::string why = Refusal(c, Need::Remove); !why.empty()) return why;
  const uintptr_t inv = c.InventoryGet(r.entity_id);
  if (!pools::PtrOk(inv)) return "no inventory for this entity";
  uint64_t txn = c.BeginTxn(inv, r.reason);
  if (txn == 0) return "the game refused the transaction";
  RemoveOp op = BuildRemoveOp(r);
  const uint8_t ok = c.TxnRemove(txn, op);
  uint32_t out = 0;
  const bool committed = c.Submit(inv, &out, &txn);  // always, with no drop (Worldsmith's remove_as)
  return AndCommit(ok == 0 ? "the game refused it" : "", committed);
}

std::string GiveCash(Calls& c, uint32_t entity_id, uint32_t amount) {
  if (std::string why = Refusal(c, Need::Cash); !why.empty()) return why;
  const uintptr_t inv = c.InventoryGet(entity_id);
  if (!pools::PtrOk(inv)) return "no inventory for this entity";
  uint64_t query = 0;
  if (!c.Read(inv + kInventoryQuery + 8, &query, sizeof query) || !pools::PtrOk(query))
    return "no inventory query for this entity";
  const std::optional<uint32_t> none = c.NoTxn();
  if (!none) return "the no-transaction value cannot be read";
  uint32_t txn = *none;
  const uint8_t flag = 0;
  const bool called = c.AddItemsChecked(uintptr_t(query), &txn, kCashItem, int64_t{amount}, kCashKind, &flag);
  return called && txn != *none ? "" : "the game refused it";
}

std::optional<int64_t> Balance(Calls& c, bool bank) {
  if (!game_thread::InGameThread()) return std::nullopt;
  const Targets& t = c.targets();
  if (!(bank ? t.bank_now : t.cash_now)) return std::nullopt;
  return bank ? c.BankNow() : c.CashNow();
}

}  // namespace leonida::inventory
