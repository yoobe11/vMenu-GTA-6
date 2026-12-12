// SPDX-License-Identifier: GPL-3.0-or-later
// from worldsmith by worldsmithh (garage.rs, wallet.rs, spawn.rs)
// The inventory transaction wrappers (docs/ws-phase1-plumbing-map.md section 3) on a fake game: the call sequences
// of Worldsmith's add_one, remove_as and give_cash, their refusals, the remove op's layout, and the guarded real calls
// with no targets. The game-thread queue is closed in phase 1, so the tests drive the wrappers inside a private open
// GameQueue's Drain. No menu row calls these (tests/row_counts_test.cpp is unchanged).
#include <gtest/gtest.h>

#include <cstdint>
#include <cstring>
#include <map>
#include <optional>
#include <string>
#include <type_traits>
#include <vector>

#include "addresses.h"
#include "game_thread.h"
#include "inventory.h"

namespace {

using namespace leonida;
using namespace leonida::inventory;

constexpr uintptr_t kInv = 0x20000000;
constexpr uintptr_t kQuery = 0x30000000;
constexpr uint64_t kTxn = 0x77;

Targets AllTargets() {
  Targets t;
  t.inventory_get = 0x1000;
  t.begin_txn = 0x1010;
  t.op_init = 0x1020;
  t.txn_add = 0x1030;
  t.op_drop = 0x1040;
  t.submit_txn = 0x1050;
  t.txn_remove = 0x1060;
  t.add_items_checked = 0x1070;
  t.no_txn = 0x2000;
  t.item_def = 0x1080;
  t.item_db = 0x2008;
  t.cash_now = 0x1090;
  t.bank_now = 0x10A0;
  return t;
}

struct Call {
  std::string name;
  std::vector<uint64_t> args;
};

// Records every call as {name, args}; answers from its fields.
class FakeCalls final : public Calls {
 public:
  Targets t = AllTargets();
  std::vector<Call> calls;
  uintptr_t inv = kInv;
  uint64_t txn = kTxn;
  uint8_t add_ok = 1, remove_ok = 1;
  bool init_ok = true, submit_ok = true;  // false: the call faulted under its guard
  uint32_t out = 0x2a;
  std::map<uintptr_t, uint64_t> mem{{kInv + 0x198, kQuery}};
  std::optional<uint32_t> no_txn = 0xFFFFFFFFu;
  std::optional<uint32_t> new_txn = 0x31;  // what AddItemsChecked stores in *txn (nullopt: leaves it)
  bool op_aligned = false, op_zero = false;
  std::vector<uint8_t> remove_bytes;
  uint64_t submitted_txn = 0;
  uint8_t flag_seen = 0xFF;

  const Targets& targets() const override { return t; }
  bool Read(uintptr_t at, void* o, size_t n) override {
    calls.push_back({"read", {at, n}});
    const auto it = mem.find(at);
    if (it == mem.end() || n != 8) return false;
    std::memcpy(o, &it->second, 8);
    return true;
  }
  uintptr_t InventoryGet(uint32_t id) override {
    calls.push_back({"get", {id}});
    return inv;
  }
  uint64_t BeginTxn(uintptr_t i, uint32_t reason) override {
    calls.push_back({"begin", {i, reason}});
    return txn;
  }
  bool OpInit(AddOp& op, uint32_t hash, int64_t count, const Guid& parent, uint32_t slot, uint32_t reason) override {
    calls.push_back({"init", {hash, uint64_t(count), parent[0], parent[1], slot, reason}});
    op_aligned = reinterpret_cast<uintptr_t>(&op) % 16 == 0;
    op_zero = true;
    for (const uint8_t b : op.bytes) op_zero = op_zero && b == 0;
    return init_ok;
  }
  uint8_t TxnAdd(uint64_t x, AddOp&) override {
    calls.push_back({"add", {x}});
    return add_ok;
  }
  bool OpDrop(AddOp&) override {
    calls.push_back({"drop", {}});
    return true;
  }
  bool Submit(uintptr_t i, uint32_t* o, uint64_t* x) override {
    calls.push_back({"submit", {i}});
    submitted_txn = *x;
    if (!submit_ok) return false;  // faulted: *o is left as the caller set it
    *o = out;
    return true;
  }
  uint8_t TxnRemove(uint64_t x, RemoveOp& op) override {
    calls.push_back({"remove", {x}});
    remove_bytes.assign(op.bytes.begin(), op.bytes.end());
    return remove_ok;
  }
  bool AddItemsChecked(uintptr_t query, uint32_t* x, uint32_t item, int64_t amount, uint32_t kind,
                       const uint8_t* flag) override {
    calls.push_back({"additems", {query, *x, item, uint64_t(amount), kind}});
    flag_seen = *flag;
    if (new_txn) *x = *new_txn;
    return true;
  }
  std::optional<uint32_t> NoTxn() override {
    calls.push_back({"notxn", {}});
    return no_txn;
  }
  uintptr_t ItemDef(uint32_t hash) override {
    calls.push_back({"itemdef", {hash}});
    return 0x5000;
  }
  std::optional<int64_t> CashNow() override {
    calls.push_back({"cash", {}});
    return 120;
  }
  std::optional<int64_t> BankNow() override {
    calls.push_back({"bank", {}});
    return 4500;
  }

  std::vector<std::string> Names() const {
    std::vector<std::string> n;
    for (const auto& c : calls) n.push_back(c.name);
    return n;
  }
  const Call* Find(const std::string& name) const {
    for (const auto& c : calls)
      if (c.name == name) return &c;
    return nullptr;
  }
};

// Runs f inside an open GameQueue's Drain, where InGameThread() is true.
template <class F>
auto OnGameThread(F f) {
  game_thread::GameQueue q(true);
  std::optional<std::invoke_result_t<F>> r;
  EXPECT_TRUE(q.Enqueue([&] { r.emplace(f()); }));
  q.Drain();
  EXPECT_TRUE(r.has_value());
  return *r;
}

AddRequest SampleAdd() {
  AddRequest r;
  r.entity_id = 0x60123;
  r.parent = {0x1111222233334444ull, 0x5555666677778888ull};
  r.slot = 0x9E5F7B71;
  r.hash = 0x7C407083;
  r.count = 3;
  r.reason = 0xBC9403C8;
  return r;
}

RemoveRequest SampleRemove() {
  RemoveRequest r;
  r.entity_id = 0x60123;
  r.guid = {0x0102030405060708ull, 0x1112131415161718ull};
  r.count = -2;  // i64: the sign must survive
  r.hash = 0xA1B2C3D4;
  return r;
}

using Names = std::vector<std::string>;

}  // namespace

TEST(Inventory, OpBuffersAreSizedAndAligned) {
  static_assert(sizeof(AddOp) == 0x400);
  static_assert(alignof(AddOp) == 16);
  static_assert(sizeof(RemoveOp) == 0x40);
  EXPECT_EQ(kOpSize, 0x400u);
  EXPECT_EQ(kRemoveOpSize, 0x40u);
  FakeCalls c;
  EXPECT_EQ(OnGameThread([&] { return AddOne(c, SampleAdd()); }), "");
  EXPECT_TRUE(c.op_aligned);
  EXPECT_TRUE(c.op_zero);
}

TEST(Inventory, AddOneCallsTheSequenceInOrder) {
  FakeCalls c;
  const AddRequest r = SampleAdd();
  EXPECT_EQ(OnGameThread([&] { return AddOne(c, r); }), "");
  EXPECT_EQ(c.Names(), (Names{"get", "begin", "init", "add", "drop", "submit"}));
  EXPECT_EQ(c.Find("get")->args, (std::vector<uint64_t>{r.entity_id}));
  EXPECT_EQ(c.Find("begin")->args, (std::vector<uint64_t>{kInv, r.reason}));
  EXPECT_EQ(c.Find("init")->args,
            (std::vector<uint64_t>{r.hash, uint64_t(r.count), r.parent[0], r.parent[1], r.slot, r.reason}));
  EXPECT_EQ(c.Find("add")->args, (std::vector<uint64_t>{kTxn}));
  EXPECT_EQ(c.Find("submit")->args, (std::vector<uint64_t>{kInv}));
  EXPECT_EQ(c.submitted_txn, kTxn);
}

TEST(Inventory, AddOneStopsWhenInventoryMissing) {
  for (const uintptr_t bad : {uintptr_t{0}, uintptr_t{0x1234}, uintptr_t{0x20000001}}) {
    FakeCalls c;
    c.inv = bad;
    EXPECT_EQ(OnGameThread([&] { return AddOne(c, SampleAdd()); }), "no inventory for this entity") << bad;
    EXPECT_EQ(c.Names(), (Names{"get"})) << bad;
  }
}

TEST(Inventory, AddOneStopsWhenBeginRefuses) {
  FakeCalls c;
  c.txn = 0;
  EXPECT_EQ(OnGameThread([&] { return AddOne(c, SampleAdd()); }), "the game refused the transaction");
  EXPECT_EQ(c.Names(), (Names{"get", "begin"}));
}

TEST(Inventory, AddOneStillDropsAndSubmitsWhenAddRefuses) {
  FakeCalls c;
  c.add_ok = 0;
  EXPECT_EQ(OnGameThread([&] { return AddOne(c, SampleAdd()); }), "op refused (txn id 0x2a)");
  EXPECT_EQ(c.Names(), (Names{"get", "begin", "init", "add", "drop", "submit"}));
}

TEST(Inventory, RemoveOpLayout) {
  EXPECT_EQ(kRemoveOpReason, 0x10u);
  EXPECT_EQ(kRemoveOpGuid, 0x18u);
  EXPECT_EQ(kRemoveOpCount, 0x28u);
  EXPECT_EQ(kRemoveOpHash, 0x30u);
  EXPECT_EQ(kReasonRemove, 0x3B8F078Au);
  RemoveRequest r = SampleRemove();
  r.reason = 0xDEADBEEF;
  const RemoveOp op = BuildRemoveOp(r);
  std::vector<uint8_t> want(kRemoveOpSize, 0);
  auto put = [&](size_t at, const void* v, size_t n) { std::memcpy(want.data() + at, v, n); };
  put(0x10, &r.reason, 4);
  put(0x18, &r.guid[0], 8);
  put(0x20, &r.guid[1], 8);
  put(0x28, &r.count, 8);
  put(0x30, &r.hash, 4);
  EXPECT_EQ(std::vector<uint8_t>(op.bytes.begin(), op.bytes.end()), want);
  EXPECT_EQ(RemoveRequest{}.reason, kReasonRemove);
}

TEST(Inventory, RemoveOneSequence) {
  FakeCalls c;
  const RemoveRequest r = SampleRemove();
  EXPECT_EQ(OnGameThread([&] { return RemoveOne(c, r); }), "");
  EXPECT_EQ(c.Names(), (Names{"get", "begin", "remove", "submit"}));
  EXPECT_EQ(c.Find("begin")->args, (std::vector<uint64_t>{kInv, kReasonRemove}));
  EXPECT_EQ(c.Find("remove")->args, (std::vector<uint64_t>{kTxn}));
  const RemoveOp want = BuildRemoveOp(r);
  EXPECT_EQ(c.remove_bytes, std::vector<uint8_t>(want.bytes.begin(), want.bytes.end()));

  FakeCalls refused;
  refused.remove_ok = 0;
  EXPECT_EQ(OnGameThread([&] { return RemoveOne(refused, r); }), "the game refused it");
  EXPECT_EQ(refused.Names(), (Names{"get", "begin", "remove", "submit"}));  // still submitted, never dropped

  FakeCalls no_begin;
  no_begin.txn = 0;
  EXPECT_EQ(OnGameThread([&] { return RemoveOne(no_begin, r); }), "the game refused the transaction");
  EXPECT_EQ(no_begin.Names(), (Names{"get", "begin"}));
}

TEST(Inventory, GiveCashSucceedsOnlyWhenTxnChanges) {
  EXPECT_EQ(kCashItem, 0x7C407083u);
  EXPECT_EQ(kCashKind, 0xBC9403C8u);
  EXPECT_EQ(kInventoryQuery, 0x190u);
  FakeCalls c;
  EXPECT_EQ(OnGameThread([&] { return GiveCash(c, 0x60123, 5000); }), "");
  EXPECT_EQ(c.Names(), (Names{"get", "read", "notxn", "additems"}));
  EXPECT_EQ(c.Find("read")->args, (std::vector<uint64_t>{kInv + 0x198, 8}));
  EXPECT_EQ(c.Find("additems")->args, (std::vector<uint64_t>{kQuery, 0xFFFFFFFFu, kCashItem, 5000, kCashKind}));
  EXPECT_EQ(c.flag_seen, 0);

  FakeCalls same;
  same.new_txn.reset();  // the game left the txn at "none"
  EXPECT_EQ(OnGameThread([&] { return GiveCash(same, 0x60123, 5000); }), "the game refused it");

  FakeCalls no_query;
  no_query.mem.clear();
  EXPECT_NE(OnGameThread([&] { return GiveCash(no_query, 0x60123, 5000); }), "");
  EXPECT_EQ(no_query.Names(), (Names{"get", "read"}));

  FakeCalls bad_query;
  bad_query.mem[kInv + 0x198] = 0x10;  // fails PtrOk
  EXPECT_NE(OnGameThread([&] { return GiveCash(bad_query, 0x60123, 5000); }), "");
  EXPECT_EQ(bad_query.Names(), (Names{"get", "read"}));

  FakeCalls no_inv;
  no_inv.inv = 0;
  EXPECT_EQ(OnGameThread([&] { return GiveCash(no_inv, 0x60123, 5000); }), "no inventory for this entity");
  EXPECT_EQ(no_inv.Names(), (Names{"get"}));
}

TEST(Inventory, BalanceReadsCashOrBank) {
  FakeCalls c;
  EXPECT_EQ(OnGameThread([&] { return Balance(c, false); }), std::optional<int64_t>(120));
  EXPECT_EQ(OnGameThread([&] { return Balance(c, true); }), std::optional<int64_t>(4500));
  EXPECT_EQ(c.Names(), (Names{"cash", "bank"}));
  FakeCalls no_bank;
  no_bank.t.bank_now = 0;
  EXPECT_EQ(OnGameThread([&] { return Balance(no_bank, true); }), std::nullopt);
  EXPECT_EQ(OnGameThread([&] { return Balance(no_bank, false); }), std::optional<int64_t>(120));
  EXPECT_EQ(no_bank.Names(), (Names{"cash"}));
}

TEST(Inventory, EverySequenceRefusedOffTheGameThread) {
  ASSERT_FALSE(game_thread::InGameThread());
  FakeCalls c;
  EXPECT_EQ(AddOne(c, SampleAdd()), "not on the game thread");
  EXPECT_EQ(RemoveOne(c, SampleRemove()), "not on the game thread");
  EXPECT_EQ(GiveCash(c, 0x60123, 10), "not on the game thread");
  EXPECT_EQ(Balance(c, false), std::nullopt);
  EXPECT_EQ(Balance(c, true), std::nullopt);
  EXPECT_TRUE(c.calls.empty());
}

TEST(Inventory, MissingTargetRefusesBeforeAnyCall) {
  FakeCalls c;
  c.t.op_drop = 0;
  EXPECT_EQ(OnGameThread([&] { return AddOne(c, SampleAdd()); }), "the inventory call is missing: inv_op_drop");
  EXPECT_TRUE(c.calls.empty());
  // A remove does not need the drop.
  EXPECT_EQ(OnGameThread([&] { return RemoveOne(c, SampleRemove()); }), "");

  FakeCalls cash;
  cash.t.no_txn = 0;
  cash.t.inventory_get = 0;
  EXPECT_EQ(OnGameThread([&] { return GiveCash(cash, 1, 1); }),
            "the inventory call is missing: inventory_get, inv_no_txn");
  EXPECT_TRUE(cash.calls.empty());
}

TEST(Inventory, MissingForNamesEachNeed) {
  const Targets all = AllTargets();
  for (const Need n : {Need::Add, Need::Remove, Need::Cash, Need::Balance, Need::ItemDef})
    EXPECT_EQ(MissingFor(all, n), "") << int(n);
  const Targets none{};
  EXPECT_EQ(MissingFor(none, Need::Add),
            "inventory_get, inv_begin_txn, inv_op_init, inv_txn_add, inv_op_drop, inv_submit_txn");
  EXPECT_EQ(MissingFor(none, Need::Remove), "inventory_get, inv_begin_txn, inv_txn_remove, inv_submit_txn");
  EXPECT_EQ(MissingFor(none, Need::Cash), "inventory_get, inv_add_items_checked, inv_no_txn");
  EXPECT_EQ(MissingFor(none, Need::Balance), "money_cash_now, money_bank_now");
  EXPECT_EQ(MissingFor(none, Need::ItemDef), "item_def, item_db");
}

TEST(Inventory, StartupLine) {
  EXPECT_EQ(StartupLine(AllTargets()),
            "inventory: wrappers ready (none missing); no menu row uses them, saved-progress rows stay greyed");
  Targets t = AllTargets();
  t.op_drop = 0;
  t.item_db = 0;
  EXPECT_EQ(StartupLine(t),
            "inventory: wrappers ready (inv_op_drop, item_db); no menu row uses them, saved-progress rows stay greyed");
}

TEST(Inventory, TargetsFromAddsTheBaseAndDecodesTheLoads) {
  // A code region at image offset 0x1000: INV_NO_TXN's `mov eax, [rip + d]` (6 bytes, disp at +2) at 0x1010, ITEM_DB's
  // `mov r15, [rip + d]` (7 bytes, disp at +3) at 0x1020.
  std::vector<uint8_t> code(0x40, 0x90);
  const int32_t d1 = 0x400, d2 = 0x800;
  code[0x10] = 0x8B;
  code[0x11] = 0x05;
  std::memcpy(code.data() + 0x12, &d1, 4);
  code[0x20] = 0x4C;
  code[0x21] = 0x8B;
  code[0x22] = 0x3D;
  std::memcpy(code.data() + 0x23, &d2, 4);
  const ScanRegion regions[] = {{std::span<const uint8_t>(code.data(), code.size()), 0x1000}};
  Addresses a;
  a.inventory_get = 0x100;
  a.inv_begin_txn = 0x110;
  a.inv_op_init = 0x120;
  a.inv_txn_add = 0x130;
  a.inv_op_drop = 0x140;
  a.inv_submit_txn = 0x150;
  a.inv_txn_remove = 0x160;
  a.inv_add_items_checked = 0x170;
  a.inv_no_txn = 0x1010;
  a.item_def = 0x180;
  a.item_db = 0x1020;
  a.money_cash_now = 0x190;
  a.money_bank_now = 0x1A0;
  constexpr uintptr_t kBase = 0x140000000;
  const Targets t = TargetsFrom(a, regions, kBase);
  EXPECT_EQ(t.inventory_get, kBase + 0x100);
  EXPECT_EQ(t.begin_txn, kBase + 0x110);
  EXPECT_EQ(t.op_init, kBase + 0x120);
  EXPECT_EQ(t.txn_add, kBase + 0x130);
  EXPECT_EQ(t.op_drop, kBase + 0x140);
  EXPECT_EQ(t.submit_txn, kBase + 0x150);
  EXPECT_EQ(t.txn_remove, kBase + 0x160);
  EXPECT_EQ(t.add_items_checked, kBase + 0x170);
  EXPECT_EQ(t.no_txn, kBase + 0x1016 + 0x400);
  EXPECT_EQ(t.item_def, kBase + 0x180);
  EXPECT_EQ(t.item_db, kBase + 0x1027 + 0x800);
  EXPECT_EQ(t.cash_now, kBase + 0x190);
  EXPECT_EQ(t.bank_now, kBase + 0x1A0);
  // Missing fields, or a load outside every region: 0.
  Addresses b;
  b.inv_no_txn = 0x9000;
  const Targets none = TargetsFrom(b, regions, kBase);
  EXPECT_EQ(none.no_txn, 0u);
  EXPECT_EQ(none.inventory_get, 0u);
  EXPECT_EQ(MissingFor(none, Need::Add).empty(), false);
}

TEST(Inventory, ProcessInventoryWithoutTargetsCallsNothing) {
  const std::shared_ptr<Calls> p = ProcessInventory(Targets{});
  ASSERT_NE(p, nullptr);
  EXPECT_EQ(p->targets().inventory_get, 0u);
  uint64_t v = 0;
  EXPECT_FALSE(p->Read(0, &v, sizeof v));
  EXPECT_EQ(p->InventoryGet(1), 0u);
  EXPECT_EQ(p->BeginTxn(kInv, kReasonRemove), 0u);
  AddOp op;
  EXPECT_FALSE(p->OpInit(op, 1, 1, Guid{}, 0, 0));
  EXPECT_EQ(p->TxnAdd(kTxn, op), 0);
  EXPECT_FALSE(p->OpDrop(op));
  uint32_t out = 7;
  uint64_t txn = kTxn;
  EXPECT_FALSE(p->Submit(kInv, &out, &txn));
  EXPECT_EQ(out, 7u);
  EXPECT_EQ(txn, kTxn);
  RemoveOp rop;
  EXPECT_EQ(p->TxnRemove(kTxn, rop), 0);
  uint32_t t32 = 5;
  const uint8_t flag = 0;
  EXPECT_FALSE(p->AddItemsChecked(kQuery, &t32, kCashItem, 1, kCashKind, &flag));
  EXPECT_EQ(t32, 5u);
  EXPECT_EQ(p->NoTxn(), std::nullopt);
  EXPECT_EQ(p->ItemDef(kCashItem), 0u);
  EXPECT_EQ(p->CashNow(), std::nullopt);
  EXPECT_EQ(p->BankNow(), std::nullopt);
  // Every op buffer is untouched.
  for (const uint8_t b : op.bytes) ASSERT_EQ(b, 0);
}

TEST(Inventory, AddOneReportsAFaultedOpInitAndStillSubmits) {
  FakeCalls c;
  c.init_ok = false;
  EXPECT_EQ(OnGameThread([&] { return AddOne(c, SampleAdd()); }), kOpInitFailed);
  EXPECT_EQ(std::string(kOpInitFailed), "the add op could not be built (INV_OP_INIT faulted)");
  EXPECT_EQ(c.Names(), (Names{"get", "begin", "init", "submit"}));  // no add, no drop; the begun txn is submitted
  EXPECT_EQ(c.submitted_txn, kTxn);

  FakeCalls both;
  both.init_ok = false;
  both.submit_ok = false;
  EXPECT_EQ(OnGameThread([&] { return AddOne(both, SampleAdd()); }),
            "the add op could not be built (INV_OP_INIT faulted); the transaction commit failed");
}

TEST(Inventory, AFaultedCommitIsNeverSuccess) {
  EXPECT_EQ(std::string(kCommitFailed), "the transaction commit failed");
  FakeCalls add;
  add.submit_ok = false;
  EXPECT_EQ(OnGameThread([&] { return AddOne(add, SampleAdd()); }), "the transaction commit failed");
  EXPECT_EQ(add.Names(), (Names{"get", "begin", "init", "add", "drop", "submit"}));

  FakeCalls remove;
  remove.submit_ok = false;
  EXPECT_EQ(OnGameThread([&] { return RemoveOne(remove, SampleRemove()); }), "the transaction commit failed");
  EXPECT_EQ(remove.Names(), (Names{"get", "begin", "remove", "submit"}));
}

TEST(Inventory, AFaultedCommitDoesNotHideARefusal) {
  FakeCalls add;
  add.add_ok = 0;
  add.submit_ok = false;  // out is never written: the id stays 0
  EXPECT_EQ(OnGameThread([&] { return AddOne(add, SampleAdd()); }),
            "op refused (txn id 0x0); the transaction commit failed");
  EXPECT_EQ(add.Names(), (Names{"get", "begin", "init", "add", "drop", "submit"}));

  FakeCalls remove;
  remove.remove_ok = 0;
  remove.submit_ok = false;
  EXPECT_EQ(OnGameThread([&] { return RemoveOne(remove, SampleRemove()); }),
            "the game refused it; the transaction commit failed");
}
