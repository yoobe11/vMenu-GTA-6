// SPDX-License-Identifier: GPL-3.0-or-later
// from worldsmith by worldsmithh (garage.rs, wallet.rs, spawn.rs)
// The inventory calls, the Windows side (leonida-win): the real game behind inventory::Calls. Each game function is
// called at its target with Worldsmith's `extern "system"` shape (x64: the one Windows calling convention), inside one
// __try guard per call shape, as mod_shop_win.cpp does: an access violation inside the game function gives 0 / false /
// nullopt instead of crashing the game. A missing target calls nothing. Reads are ReadProcessMemory.
//
// Phase 1: nothing calls ProcessInventory except its test; the game-thread queue is closed, and the sequences in
// inventory.cpp refuse off the game thread.
#include "inventory.h"

#define NOMINMAX
#include <windows.h>

#include "entity_pools.h"

namespace leonida::inventory {

namespace {

// Worldsmith's shapes (garage.rs add_one / remove_as, spawn.rs give_cash, wallet.rs entry_at / balance).
using InventoryGetFn = uint64_t (*)(uint32_t);                                  // (u32) -> u64
using BeginTxnFn = uint64_t (*)(uint64_t, uint32_t, uint8_t, uint64_t);         // (u64, u32, u8, u64) -> u64
using OpInitFn = void (*)(void*, uint32_t, int64_t, const uint64_t*, uint32_t, uint8_t, uint32_t, const uint64_t*,
                          uint64_t, uint8_t);                                   // (op, hash, count, &guid, slot, 0,
                                                                                //  reason, &zero, 0, 1)
using TxnOpFn = uint8_t (*)(uint64_t, void*, uint8_t);                          // INV_TXN_ADD / INV_TXN_REMOVE
using OpDropFn = void (*)(void*);
using SubmitFn = void (*)(uint64_t, uint32_t*, uint64_t*);
using AddItemsCheckedFn = void (*)(uint64_t, uint32_t*, uint32_t, int64_t, uint32_t, const uint8_t*);
using ItemDefFn = uint64_t (*)(uint64_t, uint32_t);
using MoneyFn = int64_t (*)();

// The guards hold no C++ objects (SEH and unwinding do not mix).
int Filter(unsigned long code) {
  return code == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH;
}
bool GuardInventoryGet(InventoryGetFn f, uint32_t id, uint64_t* out) {
  __try {
    *out = f(id);
    return true;
  } __except (Filter(GetExceptionCode())) {
    return false;
  }
}
bool GuardBegin(BeginTxnFn f, uint64_t inv, uint32_t reason, uint64_t* out) {
  __try {
    *out = f(inv, reason, 0, 0);
    return true;
  } __except (Filter(GetExceptionCode())) {
    return false;
  }
}
bool GuardOpInit(OpInitFn f, void* op, uint32_t hash, int64_t count, const uint64_t* parent, uint32_t slot,
                 uint32_t reason, const uint64_t* zero) {
  __try {
    f(op, hash, count, parent, slot, 0, reason, zero, 0, 1);
    return true;
  } __except (Filter(GetExceptionCode())) {
    return false;
  }
}
bool GuardTxnOp(TxnOpFn f, uint64_t txn, void* op, uint8_t* out) {
  __try {
    *out = f(txn, op, 0);
    return true;
  } __except (Filter(GetExceptionCode())) {
    return false;
  }
}
bool GuardOpDrop(OpDropFn f, void* op) {
  __try {
    f(op);
    return true;
  } __except (Filter(GetExceptionCode())) {
    return false;
  }
}
bool GuardSubmit(SubmitFn f, uint64_t inv, uint32_t* out, uint64_t* txn) {
  __try {
    f(inv, out, txn);
    return true;
  } __except (Filter(GetExceptionCode())) {
    return false;
  }
}
bool GuardAddItemsChecked(AddItemsCheckedFn f, uint64_t query, uint32_t* txn, uint32_t item, int64_t amount,
                          uint32_t kind, const uint8_t* flag) {
  __try {
    f(query, txn, item, amount, kind, flag);
    return true;
  } __except (Filter(GetExceptionCode())) {
    return false;
  }
}
bool GuardItemDef(ItemDefFn f, uint64_t db, uint32_t hash, uint64_t* out) {
  __try {
    *out = f(db, hash);
    return true;
  } __except (Filter(GetExceptionCode())) {
    return false;
  }
}
bool GuardMoney(MoneyFn f, int64_t* out) {
  __try {
    *out = f();
    return true;
  } __except (Filter(GetExceptionCode())) {
    return false;
  }
}

template <class F>
F As(uintptr_t at) {
  return reinterpret_cast<F>(at);
}

class Process final : public Calls {
 public:
  explicit Process(const Targets& t) : t_(t) {}

  const Targets& targets() const override { return t_; }

  bool Read(uintptr_t at, void* out, size_t n) override {
    if (n == 0) return true;
    SIZE_T got = 0;
    return ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<LPCVOID>(at), out, n, &got) && got == n;
  }
  uintptr_t InventoryGet(uint32_t entity_id) override {
    uint64_t v = 0;
    return t_.inventory_get && GuardInventoryGet(As<InventoryGetFn>(t_.inventory_get), entity_id, &v) ? uintptr_t(v)
                                                                                                      : 0;
  }
  uint64_t BeginTxn(uintptr_t inv, uint32_t reason) override {
    uint64_t v = 0;
    return t_.begin_txn && GuardBegin(As<BeginTxnFn>(t_.begin_txn), inv, reason, &v) ? v : 0;
  }
  bool OpInit(AddOp& op, uint32_t hash, int64_t count, const Guid& parent, uint32_t slot, uint32_t reason) override {
    const uint64_t zero[2] = {0, 0};
    return t_.op_init &&
           GuardOpInit(As<OpInitFn>(t_.op_init), op.bytes.data(), hash, count, parent.data(), slot, reason, zero);
  }
  uint8_t TxnAdd(uint64_t txn, AddOp& op) override {
    uint8_t ok = 0;
    return t_.txn_add && GuardTxnOp(As<TxnOpFn>(t_.txn_add), txn, op.bytes.data(), &ok) ? ok : uint8_t{0};
  }
  bool OpDrop(AddOp& op) override { return t_.op_drop && GuardOpDrop(As<OpDropFn>(t_.op_drop), op.bytes.data()); }
  bool Submit(uintptr_t inv, uint32_t* out, uint64_t* txn) override {
    return t_.submit_txn && GuardSubmit(As<SubmitFn>(t_.submit_txn), inv, out, txn);
  }
  uint8_t TxnRemove(uint64_t txn, RemoveOp& op) override {
    uint8_t ok = 0;
    return t_.txn_remove && GuardTxnOp(As<TxnOpFn>(t_.txn_remove), txn, op.bytes.data(), &ok) ? ok : uint8_t{0};
  }
  bool AddItemsChecked(uintptr_t query, uint32_t* txn, uint32_t item, int64_t amount, uint32_t kind,
                       const uint8_t* flag) override {
    return t_.add_items_checked &&
           GuardAddItemsChecked(As<AddItemsCheckedFn>(t_.add_items_checked), query, txn, item, amount, kind, flag);
  }
  std::optional<uint32_t> NoTxn() override {
    uint32_t v = 0;
    if (!t_.no_txn || !Read(t_.no_txn, &v, sizeof v)) return std::nullopt;
    return v;
  }
  uintptr_t ItemDef(uint32_t hash) override {
    if (!t_.item_def || !t_.item_db) return 0;
    uint64_t db = 0;
    if (!Read(t_.item_db, &db, sizeof db) || !pools::PtrOk(db)) return 0;
    uint64_t def = 0;
    return GuardItemDef(As<ItemDefFn>(t_.item_def), db, hash, &def) ? uintptr_t(def) : 0;
  }
  std::optional<int64_t> CashNow() override { return Money(t_.cash_now); }
  std::optional<int64_t> BankNow() override { return Money(t_.bank_now); }

 private:
  static std::optional<int64_t> Money(uintptr_t fn) {
    int64_t v = 0;
    if (!fn || !GuardMoney(As<MoneyFn>(fn), &v)) return std::nullopt;
    return v;
  }

  Targets t_;
};

}  // namespace

std::shared_ptr<Calls> ProcessInventory(const Targets& t) { return std::make_shared<Process>(t); }

}  // namespace leonida::inventory
