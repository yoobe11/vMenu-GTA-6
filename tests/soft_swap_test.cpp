// SPDX-License-Identifier: GPL-3.0-or-later
// Task 3 (soft swap plan): the swap engine and its undo journal, on a fake game memory. The world below lays out the
// model map, the model-info table and the player's ped exactly as docs/soft-swap-map.md describes the Xbox build
// ("On Xbox 1.0.2.1"), at made-up addresses.
#define NOMINMAX
#include <windows.h>

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "soft_swap.h"
#include "soft_swap_world.h"

namespace {

using namespace leonida;
using namespace leonida::features::soft_swap;
using namespace leonida::testing::soft_swap_world;

std::string Hex(uint64_t v) {
  std::ostringstream s;
  s << std::hex << v;
  return s.str();
}

std::filesystem::path FreshDir(const char* name) {
  static std::atomic<int> n{0};
  const auto tick = std::chrono::steady_clock::now().time_since_epoch().count();
  auto dir = std::filesystem::temp_directory_path() /
             (std::string("leonida-soft-swap-") + name + "-" + std::to_string(tick) + "-" + std::to_string(++n));
  std::filesystem::create_directories(dir);
  return dir;
}
std::string ReadLog(const LogFile& log) {
  std::ifstream f(log.path(), std::ios::binary);
  std::stringstream s;
  s << f.rdbuf();
  return s.str();
}
// Collects the engine's log lines (LogFn).
struct Lines {
  std::string text;
  LogFn fn() {
    return [this](std::string_view line) {
      text += line;
      text += '\n';
    };
  }
};
size_t Count(const std::string& hay, const std::string& needle) {
  size_t n = 0;
  for (size_t p = hay.find(needle); p != std::string::npos; p = hay.find(needle, p + 1)) ++n;
  return n;
}

// A fake whose read of one address runs a change once, as the game regrowing the bucket mid-lookup.
struct Moving : FakeMemory {
  uintptr_t trigger = 0;
  std::function<void()> change;
  std::optional<uint64_t> Read(uintptr_t at, int width) override {
    if (at == trigger && change) {
      auto c = std::move(change);
      change = nullptr;
      const auto v = FakeMemory::Read(at, width);
      c();
      return v;
    }
    return FakeMemory::Read(at, width);
  }
};

// Moves the value array of `key`'s bucket to `to` (a copy), as the game does when it regrows it. Returns the new slot.
uintptr_t MoveValues(FakeMemory& m, const World& w, uint64_t key, uintptr_t to) {
  const uintptr_t bucket = World::BucketAt(key);
  const uintptr_t old_vals = m.Get(bucket + 0x20, 8);
  const uint32_t n = static_cast<uint32_t>(m.Get(bucket + 0x0c, 4));
  for (uint32_t k = 0; k < n; ++k) m.Put32(to + 4 * k, static_cast<uint32_t>(m.Get(old_vals + 4 * k, 4)));
  m.Put64(bucket + 0x20, to);
  return to + (w.slot_of.at(key) - old_vals);
}

std::vector<FieldWrite> TwoFields(FakeMemory& m) {
  m.Put32(0x1000, 0x11);
  m.Put64(0x2000, 0x22);
  return {{0x1000, 4, 0x11, 0xAA, "map slot 1: 11 -> aa"}, {0x2000, 8, 0x22, 0xBB, "info 2000 +0x60: 22 -> bb"}};
}

// --- Journal ---------------------------------------------------------------------------------------------------

TEST(SoftSwapJournal, ApplyWritesEveryFieldAndJournalsOldValues) {
  FakeMemory m;
  const auto w = TwoFields(m);
  Journal j;
  std::string why;
  ASSERT_TRUE(j.Apply(m, w, &why)) << why;
  EXPECT_EQ(m.Get(0x1000, 4), 0xAAu);
  EXPECT_EQ(m.Get(0x2000, 8), 0xBBu);
  ASSERT_EQ(j.fields().size(), 2u);
  EXPECT_EQ(j.fields()[0].at, 0x1000u);
  EXPECT_EQ(j.fields()[0].old_value, 0x11u);
  EXPECT_EQ(j.fields()[1].at, 0x2000u);
  EXPECT_EQ(j.fields()[1].old_value, 0x22u);
  EXPECT_FALSE(j.empty());
  // A second Apply on a journal that holds a swap is refused and writes nothing.
  const size_t before = m.cas_done.size();
  EXPECT_FALSE(j.Apply(m, w, &why));
  EXPECT_EQ(m.cas_done.size(), before);
}

TEST(SoftSwapJournal, UndoRestoresInReverseOrder) {
  FakeMemory m;
  const auto w = TwoFields(m);
  Journal j;
  ASSERT_TRUE(j.Apply(m, w, nullptr));
  const auto applied = m.cas_done;
  m.cas_done.clear();
  EXPECT_EQ(j.Undo(m), 2u);
  ASSERT_EQ(m.cas_done.size(), 2u);
  EXPECT_EQ(m.cas_done[0], std::make_pair(applied[1].first, uint64_t{0x22}));
  EXPECT_EQ(m.cas_done[1], std::make_pair(applied[0].first, uint64_t{0x11}));
  EXPECT_EQ(m.Get(0x1000, 4), 0x11u);
  EXPECT_EQ(m.Get(0x2000, 8), 0x22u);
  EXPECT_TRUE(j.empty());
}

TEST(SoftSwapJournal, ApplyRollsBackOnFailure) {
  FakeMemory m;
  const auto w = TwoFields(m);
  m.fail_cas_at = 1;  // the 2nd CAS fails
  Journal j;
  std::string why;
  EXPECT_FALSE(j.Apply(m, w, &why));
  EXPECT_FALSE(why.empty());
  EXPECT_NE(why.find("info 2000 +0x60"), std::string::npos) << why;
  EXPECT_EQ(m.Get(0x1000, 4), 0x11u);  // the 1st is put back
  EXPECT_EQ(m.Get(0x2000, 8), 0x22u);
  EXPECT_TRUE(j.empty());
  // A compare mismatch (the field no longer holds the planned old value) also fails the whole apply.
  FakeMemory m2;
  auto w2 = TwoFields(m2);
  m2.Put64(0x2000, 0x99);
  EXPECT_FALSE(j.Apply(m2, w2, &why));
  EXPECT_EQ(m2.Get(0x1000, 4), 0x11u);
  EXPECT_EQ(m2.Get(0x2000, 8), 0x99u);
  EXPECT_TRUE(j.empty());
}

TEST(SoftSwapJournal, ApplyRefusesNonDataPage) {
  FakeMemory m;
  const auto w = TwoFields(m);
  m.read_only.insert(0x2000);
  Journal j;
  std::string why;
  EXPECT_FALSE(j.Apply(m, w, &why));
  EXPECT_FALSE(why.empty());
  EXPECT_EQ(m.cas_calls, 0);  // nothing written, not even the first field
  EXPECT_EQ(m.Get(0x1000, 4), 0x11u);
  EXPECT_TRUE(j.empty());
  // Unaligned fields and odd widths are refused the same way.
  FakeMemory m2;
  m2.Put64(0x3000, 0);
  const FieldWrite odd[] = {{0x3002, 4, 0, 1, "map slot 3: 0 -> 1"}};
  EXPECT_FALSE(j.Apply(m2, odd, &why));
  const FieldWrite wide[] = {{0x3000, 2, 0, 1, "map slot 3: 0 -> 1"}};
  EXPECT_FALSE(j.Apply(m2, wide, &why));
  EXPECT_EQ(m2.cas_calls, 0);
}

TEST(SoftSwapJournal, UndoSkipsAFieldTheGameChanged) {
  Lines log;
  FakeMemory m;
  const auto w = TwoFields(m);
  Journal j;
  ASSERT_TRUE(j.Apply(m, w, nullptr));
  m.Put32(0x1000, 0x77);  // the game changed T1 after the apply
  EXPECT_EQ(j.Undo(m, log.fn()), 1u);
  EXPECT_EQ(m.Get(0x1000, 4), 0x77u);  // left as is
  EXPECT_EQ(m.Get(0x2000, 8), 0x22u);  // the other one restored
  EXPECT_TRUE(j.empty());
  const std::string text = log.text;
  EXPECT_NE(text.find("soft swap undo: map slot 1 is 77, not ours (aa): left alone"), std::string::npos) << text;
  EXPECT_NE(text.find("soft swap undo: info 2000 +0x60: bb -> 22"), std::string::npos) << text;
}

TEST(SoftSwapJournal, UndoLeavesAFieldItsCheckRefuses) {
  FakeMemory m;
  const auto w = TwoFields(m);
  Journal j;
  ASSERT_TRUE(j.Apply(m, w, nullptr));
  const FieldCheck keep_info = [](FieldWrite& f) { return f.at == 0x2000 ? std::string("a real protagonist") : ""; };
  EXPECT_EQ(j.Undo(m, {}, keep_info), 1u);
  EXPECT_EQ(m.Get(0x1000, 4), 0x11u);
  EXPECT_EQ(m.Get(0x2000, 8), 0xBBu);
}

TEST(SoftSwapJournal, ReassertRewritesOnlyFromOriginal) {
  Lines log;
  FakeMemory m;
  const auto w = TwoFields(m);
  Journal j;
  ASSERT_TRUE(j.Apply(m, w, nullptr));
  EXPECT_EQ(j.Reassert(m, log.fn()), "");  // both hold: nothing to do
  m.cas_done.clear();

  m.Put32(0x1000, 0x11);  // the game put the original back: re-asserted
  EXPECT_EQ(j.Reassert(m, log.fn()), "");
  EXPECT_EQ(m.Get(0x1000, 4), 0xAAu);
  ASSERT_EQ(m.cas_done.size(), 1u);

  m.Put64(0x2000, 0x55);  // a third value: left alone, logged once, reported
  const std::string status = j.Reassert(m, log.fn());
  EXPECT_NE(status.find("info 2000 +0x60"), std::string::npos) << status;
  EXPECT_EQ(m.Get(0x2000, 8), 0x55u);
  EXPECT_FALSE(j.Reassert(m, log.fn()).empty());
  EXPECT_EQ(Count(log.text, "info 2000 +0x60 is 55"), 1u);
  EXPECT_EQ(m.cas_done.size(), 1u);

  // Undo after that restores what is still ours and leaves the third value.
  EXPECT_EQ(j.Undo(m, log.fn()), 1u);
  EXPECT_EQ(m.Get(0x1000, 4), 0x11u);
  EXPECT_EQ(m.Get(0x2000, 8), 0x55u);
}

// --- PlanSwap --------------------------------------------------------------------------------------------------

TEST(SoftSwapPlan, PlanSwapMatchesTheMap) {
  World w;
  w.Build();
  const PlanResult p = PlanSwap(w.mem, w.t, kLucia);
  ASSERT_EQ(p.error, "");
  ASSERT_EQ(p.writes.size(), 2u);
  // T1: the map's value for Lucia's key (u32, whole value) gets the body's map value.
  EXPECT_EQ(p.writes[0].at, w.slot_of.at(kLuciaKey));
  EXPECT_EQ(p.writes[0].width, 4);
  EXPECT_EQ(p.writes[0].old_value, kLuciaValue);
  EXPECT_EQ(p.writes[0].new_value, kBodyValue);
  EXPECT_EQ(p.writes[0].what, "map slot " + Hex(kLuciaKey) + ": " + Hex(kLuciaValue) + " -> " + Hex(kBodyValue));
  EXPECT_EQ(p.writes[0].kind, FieldKind::kMapSlot);
  // T2: the body's info +0x60 (u64) gets Lucia's key.
  const uintptr_t info = World::InfoAt(kBodyValue);
  EXPECT_EQ(p.writes[1].at, info + 0x60);
  EXPECT_EQ(p.writes[1].width, 8);
  EXPECT_EQ(p.writes[1].old_value, kBodyKey);
  EXPECT_EQ(p.writes[1].new_value, kLuciaKey);
  EXPECT_EQ(p.writes[1].what, "info " + Hex(info) + " +0x60: " + Hex(kBodyKey) + " -> " + Hex(kLuciaKey));
  EXPECT_EQ(p.writes[1].kind, FieldKind::kInfoKey);
  // The real infos (R13) were resolved through the map.
  EXPECT_EQ(p.real.info[kLucia], World::InfoAt(kLuciaValue));
  EXPECT_EQ(p.real.info[kJason], World::InfoAt(kJasonValue));
  EXPECT_EQ(p.body_info, info);
  EXPECT_EQ(p.body_key, kBodyKey);
  // Planning writes nothing.
  EXPECT_EQ(w.mem.cas_calls, 0);
}

TEST(SoftSwapPlan, PlanSwapRefusesUnresolvedTarget) {
  World w;
  w.Build();
  const std::pair<std::optional<uintptr_t> SwapTargets::*, const char*> fields[] = {
      {&SwapTargets::model_map, "model_map"},
      {&SwapTargets::model_map_count, "model_map_count"},
      {&SwapTargets::model_info_table, "model_info_table"},
      {&SwapTargets::model_info_bits, "model_info_bits"},
      {&SwapTargets::model_info_stride, "model_info_stride"},
      {&SwapTargets::local_player, "local_player"}};
  for (const auto& [field, name] : fields) {
    SwapTargets t = w.t;
    t.*field = std::nullopt;
    const PlanResult p = PlanSwap(w.mem, t, kLucia);
    EXPECT_EQ(p.error, std::string("soft swap refused: ") + name + " not found");
    EXPECT_EQ(p.reason, std::string(name) + " not found");
    EXPECT_TRUE(p.writes.empty());
  }
}

TEST(SoftSwapPlan, PlanSwapRefusesWithoutAPlayer) {
  World w;
  w.Build();
  w.mem.Put64(World::kLocalPlayer, 0);  // no ped (R14)
  EXPECT_EQ(PlanSwap(w.mem, w.t, kLucia).reason, kBusy);
  w.mem.Put64(World::kLocalPlayer, 0x7000000);  // a ped that cannot be read
  EXPECT_EQ(PlanSwap(w.mem, w.t, kLucia).reason, kNoPlayerPed);
  w.mem.Put64(World::kLocalPlayer, World::kPed);
  w.mem.Put64(World::kPed + 0x20, 0);  // R2: no body info
  EXPECT_EQ(PlanSwap(w.mem, w.t, kLucia).reason, kNoPlayerPed);
  w.mem.Put64(World::kPed + 0x20, World::InfoAt(kBodyValue));
  w.mem.Put64(World::InfoAt(kBodyValue) + 0x60, 0);  // R2: key 0
  EXPECT_EQ(PlanSwap(w.mem, w.t, kLucia).reason, kNoPlayerPed);
}

TEST(SoftSwapPlan, PlanSwapRefusesAProtagonistBody) {
  World lucia;
  lucia.Build(kLuciaValue);  // R3: the player is still Lucia
  EXPECT_EQ(PlanSwap(lucia.mem, lucia.t, kLucia).reason, kChangeModelFirst);
  World jason;
  jason.Build(kJasonValue);
  EXPECT_EQ(PlanSwap(jason.mem, jason.t, kLucia).reason, kChangeModelFirst);
  // R5: a body renamed to Lucia's key that is not Lucia's real info.
  World renamed;
  renamed.Build();
  renamed.mem.Put64(World::InfoAt(kBodyValue) + 0x60, kLuciaKey);
  EXPECT_EQ(PlanSwap(renamed.mem, renamed.t, kLucia).reason, kBodyRenamed);
  // R4: the other protagonist's swap is on with this body.
  World other;
  other.Build();
  OtherSwap o;
  o.body_info = World::InfoAt(kBodyValue);
  o.real.info[kLucia] = World::InfoAt(kLuciaValue);
  o.real.info[kJason] = World::InfoAt(kJasonValue);
  EXPECT_EQ(PlanSwap(other.mem, other.t, kLucia, &o).reason, kAlreadyPlaysJason);
  EXPECT_EQ(PlanSwap(other.mem, other.t, kJason, &o).reason, kAlreadyPlaysLucia);
}

TEST(SoftSwapPlan, PlanSwapRefusesWhenTheMapCannotBeRead) {
  // R7: Lucia's key has no slot.
  World no_lucia;
  no_lucia.entries.erase(kLuciaKey);
  no_lucia.Build();
  EXPECT_EQ(PlanSwap(no_lucia.mem, no_lucia.t, kLucia).reason, kLuciaNotFound);
  // Jason's slot missing only matters for Jason.
  World no_jason;
  no_jason.entries.erase(kJasonKey);
  no_jason.Build();
  EXPECT_EQ(PlanSwap(no_jason.mem, no_jason.t, kJason).reason, kJasonNotFound);
  EXPECT_EQ(PlanSwap(no_jason.mem, no_jason.t, kLucia).error, "");
  // R8: the body's key has no slot.
  World no_body;  // the body's info stays in the table, but its key is not in the map
  no_body.entries.erase(kBodyKey);
  const uint32_t idx = kBodyValue & 0x3fffff;
  no_body.Build();
  no_body.mem.bytes[World::kBits + idx / 8] |= static_cast<uint8_t>(1u << (idx % 8));
  no_body.mem.Put64(World::kTable + 8 * idx, World::InfoAt(kBodyValue));
  no_body.mem.Put64(World::InfoAt(kBodyValue) + 0x60, kBodyKey);
  EXPECT_EQ(PlanSwap(no_body.mem, no_body.t, kLucia).reason, kNotInModelMap);
  // The game's own guard: a bucket count of 0 finds nothing (no division by zero).
  World zero;
  zero.Build();
  zero.mem.Put32(World::kMap + 4, 0);
  EXPECT_EQ(PlanSwap(zero.mem, zero.t, kLucia).reason, kLuciaNotFound);
  // The body's map value resolves to another info than the player's body: refused, never a mismatched write.
  World moved;
  moved.Build();
  moved.mem.Put64(World::kTable + 8 * idx, World::InfoAt(kOtherValue));
  EXPECT_EQ(PlanSwap(moved.mem, moved.t, kLucia).reason, kNotInModelMap);
}

TEST(SoftSwapPlan, PlanSwapRefusesAPendingBody) {
  // R12: the body's index (masked) in Lucia's bucket's second list.
  World in_lucia;
  in_lucia.pending[World::BucketOf(kLuciaKey)] = {0x00000009, 0xFFC00005};  // upper bits set: masked
  in_lucia.Build();
  EXPECT_EQ(PlanSwap(in_lucia.mem, in_lucia.t, kLucia).reason, kBusy);
  // In the body's own bucket's list.
  World in_body;
  in_body.pending[World::BucketOf(kBodyKey)] = {kBodyValue & 0x3fffff};
  in_body.Build();
  EXPECT_EQ(PlanSwap(in_body.mem, in_body.t, kLucia).reason, kBusy);
  // Another bucket's list does not matter.
  World elsewhere;
  uint32_t b = 0;
  while (b == World::BucketOf(kLuciaKey) || b == World::BucketOf(kBodyKey)) ++b;
  elsewhere.pending[b] = {kBodyValue};
  elsewhere.Build();
  EXPECT_EQ(PlanSwap(elsewhere.mem, elsewhere.t, kLucia).error, "");
  // The body's value does not resolve (bit clear).
  World unresolved;
  unresolved.Build();
  const uint32_t idx = kBodyValue & 0x3fffff;
  unresolved.mem.bytes[World::kBits + idx / 8] &= static_cast<uint8_t>(~(1u << (idx % 8)));
  EXPECT_EQ(PlanSwap(unresolved.mem, unresolved.t, kLucia).reason, kBusy);
}

// --- SoftSwap (the records) ------------------------------------------------------------------------------------

TEST(SoftSwapState, SwitchOnAndOff) {
  Lines log;
  World w;
  w.Build();
  SoftSwap s;
  ASSERT_TRUE(s.Attach(Borrow(w.mem), w.t));
  EXPECT_EQ(s.SwitchOff(kLucia, log.fn()), kWasNotOn);
  EXPECT_EQ(s.SwitchOn(kLucia, log.fn()), "ON for Lucia: now load a save");
  EXPECT_TRUE(s.active(kLucia));
  EXPECT_EQ(w.Slot(kLuciaKey), kBodyValue);
  EXPECT_EQ(w.KeyOf(kBodyValue), kLuciaKey);
  EXPECT_FALSE(s.Attach(Borrow(w.mem), w.t));  // not while on
  EXPECT_EQ(s.SwitchOn(kLucia, log.fn()), kAlreadyOn);  // R1
  EXPECT_EQ(s.Tick(log.fn()), "");
  EXPECT_EQ(s.SwitchOff(kLucia, log.fn()), "Lucia off (load your save)");
  EXPECT_FALSE(s.active(kLucia));
  EXPECT_EQ(w.Slot(kLuciaKey), kLuciaValue);
  EXPECT_EQ(w.KeyOf(kBodyValue), kBodyKey);
  const std::string text = log.text;
  EXPECT_NE(text.find("soft swap off: Lucia was not on"), std::string::npos) << text;
  EXPECT_NE(text.find("soft swap ON: Lucia " + Hex(kLuciaKey) + " -> body " + Hex(kBodyKey)), std::string::npos)
      << text;
  EXPECT_NE(text.find("soft swap ON: map slot " + Hex(kLuciaKey) + ": " + Hex(kLuciaValue) + " -> " +
                      Hex(kBodyValue)),
            std::string::npos)
      << text;
  EXPECT_NE(text.find("soft swap refused: already on (switch it off first)"), std::string::npos) << text;
}

TEST(SoftSwapState, RefusalWritesNothing) {
  Lines log;
  World w;
  w.Build(kLuciaValue);
  SoftSwap s;
  ASSERT_TRUE(s.Attach(Borrow(w.mem), w.t));
  EXPECT_EQ(s.SwitchOn(kLucia, log.fn()), kChangeModelFirst);
  EXPECT_FALSE(s.active(kLucia));
  EXPECT_EQ(w.mem.cas_calls, 0);
  EXPECT_NE(log.text.find("soft swap refused: change model first (you are Jason / Lucia)"), std::string::npos);
  SoftSwap unattached;
  EXPECT_EQ(unattached.SwitchOn(kLucia, log.fn()), "model_map not found");
}

TEST(SoftSwapState, TickReassertsOnlyWhenTheBodyIsReady) {
  Lines log;
  World w;
  w.Build();
  SoftSwap s;
  ASSERT_TRUE(s.Attach(Borrow(w.mem), w.t));
  ASSERT_EQ(s.SwitchOn(kLucia, log.fn()), "ON for Lucia: now load a save");
  const uintptr_t slot = w.slot_of.at(kLuciaKey);

  w.mem.Put32(slot, kLuciaValue);  // the game put Lucia's value back
  w.mem.Put64(World::kLocalPlayer, 0);  // no player ped: the tick is skipped (R14)
  s.Tick(log.fn());
  EXPECT_EQ(w.Slot(kLuciaKey), kLuciaValue);

  w.mem.Put64(World::kLocalPlayer, World::kPed);
  const uintptr_t lucia_bucket = World::BucketAt(kLuciaKey);
  const uintptr_t list = w.mem.Get(lucia_bucket + 0x30, 8);
  w.mem.Put32(list, kBodyValue);  // the body is pending in Lucia's bucket (R12): T1 is not written
  w.mem.Put32(lucia_bucket + 0x2c, 1);
  EXPECT_EQ(s.Tick(log.fn()), kBusy);
  EXPECT_EQ(w.Slot(kLuciaKey), kLuciaValue);

  w.mem.Put32(lucia_bucket + 0x2c, 0);  // ready again
  EXPECT_EQ(s.Tick(log.fn()), "");
  EXPECT_EQ(w.Slot(kLuciaKey), kBodyValue);

  s.UndoAll(log.fn());
  EXPECT_EQ(w.Slot(kLuciaKey), kLuciaValue);
  EXPECT_EQ(w.KeyOf(kBodyValue), kBodyKey);
}

TEST(SoftSwapState, UndoFollowsAMovedMapSlot) {
  World w;
  w.Build();
  SoftSwap s;
  ASSERT_TRUE(s.Attach(Borrow(w.mem), w.t));
  ASSERT_EQ(s.SwitchOn(kLucia, {}), "ON for Lucia: now load a save");
  // The game regrew Lucia's bucket's value array: the slot now lives elsewhere, holding our value.
  const uintptr_t bucket = World::BucketAt(kLuciaKey);
  const uintptr_t old_vals = w.mem.Get(bucket + 0x20, 8);
  const uint32_t n = static_cast<uint32_t>(w.mem.Get(bucket + 0x0c, 4));
  const uintptr_t new_vals = 0x700000;
  for (uint32_t k = 0; k < n; ++k) w.mem.Put32(new_vals + 4 * k, static_cast<uint32_t>(w.mem.Get(old_vals + 4 * k, 4)));
  w.mem.Put64(bucket + 0x20, new_vals);
  const uintptr_t new_slot = new_vals + (w.slot_of.at(kLuciaKey) - old_vals);
  s.UndoAll({});
  EXPECT_EQ(w.mem.Get(new_slot, 4), kLuciaValue);
  EXPECT_EQ(w.KeyOf(kBodyValue), kBodyKey);
}

TEST(SoftSwapPlan, FindMapSlotGivesUpWhenTheBucketMovesUnderIt) {
  World w;
  w.Build();
  Moving m;
  m.bytes = w.mem.bytes;
  const uintptr_t bucket = World::BucketAt(kLuciaKey);
  const uintptr_t old_vals = m.Get(bucket + 0x20, 8);
  const uintptr_t new_vals = 0x700000;
  const uint32_t n = static_cast<uint32_t>(m.Get(bucket + 0x0c, 4));
  for (uint32_t k = 0; k < n; ++k) m.Put32(new_vals + 4 * k, static_cast<uint32_t>(m.Get(old_vals + 4 * k, 4)));
  m.trigger = w.slot_of.at(kLuciaKey);  // right after the value is read, the value array moves
  m.change = [&] { m.Put64(bucket + 0x20, new_vals); };
  EXPECT_FALSE(FindMapSlot(m, w.t, kLuciaKey).has_value());
  const auto again = FindMapSlot(m, w.t, kLuciaKey);  // the next lookup finds the slot where it is now
  ASSERT_TRUE(again.has_value());
  EXPECT_EQ(again->slot, new_vals + (w.slot_of.at(kLuciaKey) - old_vals));
  EXPECT_EQ(again->value, kLuciaValue);
  // The bucket count changes mid-lookup: not found either.
  Moving c;
  c.bytes = w.mem.bytes;
  c.trigger = w.slot_of.at(kLuciaKey);
  c.change = [&] { c.Put32(World::kMap + 4, World::kCount + 4); };
  EXPECT_FALSE(FindMapSlot(c, w.t, kLuciaKey).has_value());
}

TEST(SoftSwapState, UndoRetriesTheMapSlotLookup) {
  World w;
  w.Build();
  Moving m;
  m.bytes = w.mem.bytes;
  SoftSwap s;
  ASSERT_TRUE(s.Attach(Borrow(m), w.t));
  ASSERT_EQ(s.SwitchOn(kLucia, {}), "ON for Lucia: now load a save");
  // The first lookup of the undo meets a regrow under it (not found); the retry finds the slot where it is now.
  uintptr_t new_slot = 0;
  m.trigger = w.slot_of.at(kLuciaKey);
  m.change = [&] { new_slot = MoveValues(m, w, kLuciaKey, 0x700000); };
  EXPECT_EQ(s.SwitchOff(kLucia, {}), "Lucia off (load your save)");
  ASSERT_NE(new_slot, 0u);
  EXPECT_EQ(m.Get(new_slot, 4), kLuciaValue);
  EXPECT_EQ(m.Get(World::InfoAt(kBodyValue) + 0x60, 8), kBodyKey);
}

TEST(SoftSwapState, TickKeepsT1WhenTheBodyWasReRegistered) {
  Lines log;
  World w;
  w.Build();
  SoftSwap s;
  ASSERT_TRUE(s.Attach(Borrow(w.mem), w.t));
  ASSERT_EQ(s.SwitchOn(kLucia, log.fn()), "ON for Lucia: now load a save");
  // The game re-registered the body under a new index (a new info), and put Lucia's own value back.
  constexpr uint32_t kNewValue = 0x00000007;
  w.mem.bytes[World::kBits + kNewValue / 8] |= static_cast<uint8_t>(1u << (kNewValue % 8));
  w.mem.Put64(World::kTable + 8 * kNewValue, World::InfoAt(kNewValue));
  w.mem.Put64(World::InfoAt(kNewValue) + 0x60, kBodyKey);
  w.mem.Put32(w.slot_of.at(kBodyKey), kNewValue);
  w.mem.Put32(w.slot_of.at(kLuciaKey), kLuciaValue);
  w.mem.cas_done.clear();
  EXPECT_EQ(s.Tick(log.fn()), kBodyLeftTheMap);
  EXPECT_EQ(s.status(kLucia), kBodyLeftTheMap);
  EXPECT_TRUE(w.mem.cas_done.empty());
  EXPECT_EQ(w.Slot(kLuciaKey), kLuciaValue);
  // The same when only the info moved (same value, another info in the table).
  w.mem.Put32(w.slot_of.at(kBodyKey), kBodyValue);
  w.mem.Put64(World::kTable + 8 * (kBodyValue & 0x3fffff), World::InfoAt(kNewValue));
  EXPECT_EQ(s.Tick(log.fn()), kBodyLeftTheMap);
  EXPECT_TRUE(w.mem.cas_done.empty());
}

TEST(SoftSwapState, SwitchOnRollsBackAMidApplyFailure) {
  Lines log;
  World w;
  w.Build();
  const auto before = w.mem.bytes;
  w.mem.fail_cas_at = 1;  // T2's CAS fails after T1 was written
  SoftSwap s;
  ASSERT_TRUE(s.Attach(Borrow(w.mem), w.t));
  const std::string st = s.SwitchOn(kLucia, log.fn());
  EXPECT_NE(st.find("info " + Hex(World::InfoAt(kBodyValue)) + " +0x60"), std::string::npos) << st;
  EXPECT_FALSE(s.active(kLucia));
  EXPECT_EQ(s.status(kLucia), st);
  EXPECT_NE(log.text.find("soft swap refused: " + st), std::string::npos) << log.text;
  EXPECT_EQ(w.mem.bytes, before);
}

TEST(SoftSwapState, IncompleteUndoSaysWhatIsLeft) {
  World w;
  w.Build();
  SoftSwap s;
  ASSERT_TRUE(s.Attach(Borrow(w.mem), w.t));
  ASSERT_EQ(s.SwitchOn(kLucia, {}), "ON for Lucia: now load a save");
  w.mem.Put64(World::InfoAt(kBodyValue) + 0x60, 0x999);  // the game changed T2: undo leaves it
  EXPECT_EQ(s.SwitchOff(kLucia, {}), "Lucia off: 1 field left (restart the game)");
  EXPECT_EQ(s.status(kLucia), "Lucia off: 1 field left (restart the game)");
  EXPECT_EQ(w.Slot(kLuciaKey), kLuciaValue);
}

TEST(SoftSwapState, ShutdownUndoesAndDetaches) {
  Lines log;
  World w;
  w.Build();
  SoftSwap s;
  ASSERT_TRUE(s.Attach(Borrow(w.mem), w.t));
  ASSERT_EQ(s.SwitchOn(kLucia, log.fn()), "ON for Lucia: now load a save");
  s.Shutdown(log.fn());
  EXPECT_FALSE(s.active(kLucia));
  EXPECT_EQ(w.Slot(kLuciaKey), kLuciaValue);
  EXPECT_EQ(w.KeyOf(kBodyValue), kBodyKey);
  EXPECT_NE(log.text.find("soft swap: menu reload / unload, undoing it"), std::string::npos);
  w.mem.cas_done.clear();
  EXPECT_EQ(s.SwitchOn(kLucia, log.fn()), "game memory not found");  // detached: refused, nothing written
  EXPECT_TRUE(w.mem.cas_done.empty());
  EXPECT_FALSE(s.active(kLucia));
  s.Shutdown(log.fn());  // again: harmless
  ASSERT_TRUE(s.Attach(Borrow(w.mem), w.t));  // attached again, it works
  EXPECT_EQ(s.SwitchOn(kLucia, log.fn()), "ON for Lucia: now load a save");
  s.Shutdown({});
}

TEST(SoftSwapState, InfoKeyGuardKeepsARealProtagonistInfo) {
  // R13's undo guard. SwitchOn never journals a protagonist's real info (R3 refuses it first), so the branch is
  // checked on CheckField itself.
  World w;
  w.Build();
  PlanResult plan;
  plan.real.info[kLucia] = World::InfoAt(kLuciaValue);
  plan.real.info[kJason] = World::InfoAt(kJasonValue);
  plan.body_key = kLuciaKey;
  FieldWrite f{World::InfoAt(kLuciaValue) + 0x60, 8, kBodyKey, kLuciaKey, "info x +0x60: a -> b", FieldKind::kInfoKey};
  EXPECT_EQ(CheckField(w.mem, w.t, kLucia, plan, f, false), "a protagonist's real info");
  f.at = World::InfoAt(kJasonValue) + 0x60;
  EXPECT_EQ(CheckField(w.mem, w.t, kLucia, plan, f, true), "a protagonist's real info");
  FieldWrite other{0x1000, 4, 0, 1, "x: 0 -> 1"};
  EXPECT_EQ(CheckField(w.mem, w.t, kLucia, plan, other, false), "");  // kOther: no check
}

TEST(SoftSwapState, InfoKeyLeftAloneWhenTheBodyLeftTheMap) {
  Lines log;
  World w;
  w.Build();
  SoftSwap s;
  ASSERT_TRUE(s.Attach(Borrow(w.mem), w.t));
  ASSERT_EQ(s.SwitchOn(kLucia, log.fn()), "ON for Lucia: now load a save");
  // The game unregistered the body: its key is gone from its bucket.
  const uintptr_t keys = w.mem.Get(World::BucketAt(kBodyKey) + 0x10, 8);
  for (uintptr_t k = 0;; ++k) {
    if (w.mem.Get(keys + 8 * k, 8) == kBodyKey) {
      w.mem.Put64(keys + 8 * k, 0x5555555555555555ull);
      break;
    }
  }
  w.mem.cas_done.clear();
  s.UndoAll(log.fn());
  EXPECT_EQ(w.KeyOf(kBodyValue), kLuciaKey);  // T2 left alone, no CAS on it
  ASSERT_EQ(w.mem.cas_done.size(), 1u);
  EXPECT_EQ(w.mem.cas_done[0], std::make_pair(w.slot_of.at(kLuciaKey), uint64_t{kLuciaValue}));  // T1 restored
  EXPECT_NE(log.text.find("left alone (the body is no longer in the game's model map)"), std::string::npos)
      << log.text;
  EXPECT_FALSE(s.active(kLucia));
}

TEST(SoftSwapState, BothSwapsUseTheRealInfosKeptBeforeLuciasMapSlot) {
  Lines log;
  World w;
  w.Build();
  SoftSwap s;
  ASSERT_TRUE(s.Attach(Borrow(w.mem), w.t));
  ASSERT_EQ(s.SwitchOn(kLucia, log.fn()), "ON for Lucia: now load a save");
  // Lucia's slot now leads to the body. Back in Lucia's real body, Jason's switch-on must still know it is Lucia's
  // (R13: the real infos kept by Lucia's swap), not take it for a renamed body.
  w.mem.Put64(World::kPed + 0x20, World::InfoAt(kLuciaValue));
  EXPECT_EQ(s.SwitchOn(kJason, log.fn()), kChangeModelFirst);
  w.mem.Put64(World::kPed + 0x20, World::InfoAt(kBodyValue));  // R4: Lucia plays this body
  EXPECT_EQ(s.SwitchOn(kJason, log.fn()), kAlreadyPlaysLucia);
  w.mem.Put64(World::kPed + 0x20, World::InfoAt(kOtherValue));
  EXPECT_EQ(s.SwitchOn(kJason, log.fn()), "ON for Jason: now load a save");
  EXPECT_EQ(w.Slot(kLuciaKey), kBodyValue);
  EXPECT_EQ(w.KeyOf(kBodyValue), kLuciaKey);
  EXPECT_EQ(w.Slot(kJasonKey), kOtherValue);
  EXPECT_EQ(w.KeyOf(kOtherValue), kJasonKey);
  EXPECT_EQ(s.Tick(log.fn()), "");
  s.UndoAll(log.fn());
  EXPECT_FALSE(s.active(kLucia));
  EXPECT_FALSE(s.active(kJason));
  EXPECT_EQ(w.Slot(kLuciaKey), kLuciaValue);
  EXPECT_EQ(w.KeyOf(kBodyValue), kBodyKey);
  EXPECT_EQ(w.Slot(kJasonKey), kJasonValue);
  EXPECT_EQ(w.KeyOf(kOtherValue), kOtherKey);
}

TEST(SoftSwapState, TickLeavesThirdValuesAlone) {
  Lines log;
  World w;
  w.Build();
  SoftSwap s;
  ASSERT_TRUE(s.Attach(Borrow(w.mem), w.t));
  ASSERT_EQ(s.SwitchOn(kLucia, log.fn()), "ON for Lucia: now load a save");
  const uintptr_t slot = w.slot_of.at(kLuciaKey);
  const uintptr_t key_at = World::InfoAt(kBodyValue) + 0x60;
  w.mem.Put32(slot, 0x777);
  w.mem.Put64(key_at, 0x999);
  w.mem.cas_done.clear();
  const std::string st = s.Tick(log.fn());
  EXPECT_NE(st.find("changed by the game: left alone"), std::string::npos) << st;
  EXPECT_EQ(s.status(kLucia), st);
  EXPECT_FALSE(s.Tick(log.fn()).empty());
  EXPECT_EQ(w.mem.Get(slot, 4), 0x777u);
  EXPECT_EQ(w.mem.Get(key_at, 8), 0x999u);
  EXPECT_TRUE(w.mem.cas_done.empty());
  EXPECT_EQ(Count(log.text, "soft swap: map slot " + Hex(kLuciaKey) + " is 777"), 1u) << log.text;
  EXPECT_EQ(Count(log.text, "soft swap: info " + Hex(World::InfoAt(kBodyValue)) + " +0x60 is 999"), 1u) << log.text;
  s.UndoAll(log.fn());  // neither is ours any more: both left alone
  EXPECT_EQ(w.mem.Get(slot, 4), 0x777u);
  EXPECT_EQ(w.mem.Get(key_at, 8), 0x999u);
  EXPECT_TRUE(w.mem.cas_done.empty());
  EXPECT_NE(log.text.find("soft swap undo: Lucia: 0 of 2 fields restored"), std::string::npos) << log.text;
}

TEST(SoftSwapState, UndoRunsWithoutScriptTick) {
  // The CoreStop path: no script tick, no natives, only the memory the swap was applied through.
  const LogFile log(FreshDir("stop"));
  World w;
  w.Build();
  ASSERT_TRUE(ProcessSwap().Attach(Borrow(w.mem), w.t));
  ASSERT_EQ(ProcessSwap().SwitchOn(kLucia, {}), "ON for Lucia: now load a save");
  UndoSoftSwapOnStop(log);
  EXPECT_FALSE(ProcessSwap().active(kLucia));
  EXPECT_EQ(w.Slot(kLuciaKey), kLuciaValue);
  EXPECT_EQ(w.KeyOf(kBodyValue), kBodyKey);
  EXPECT_NE(ReadLog(log).find("soft swap: menu reload / unload, undoing it"), std::string::npos);
  UndoSoftSwapOnStop(log);  // nothing on: harmless
  ASSERT_TRUE(ProcessSwap().Attach(nullptr, SwapTargets{}));
  // A journal alone needs only the memory as well.
  FakeMemory m;
  const auto fields = TwoFields(m);
  Journal j;
  ASSERT_TRUE(j.Apply(m, fields, nullptr));
  EXPECT_EQ(j.Undo(m), 2u);
}

// --- The real memory and the targets ---------------------------------------------------------------------------

TEST(SoftSwapProcessMemory, WritesOnlyAlignedDataPages) {
  auto* rw = static_cast<uint8_t*>(VirtualAlloc(nullptr, 0x3000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
  ASSERT_NE(rw, nullptr);
  DWORD old = 0;
  ASSERT_TRUE(VirtualProtect(rw + 0x1000, 0x1000, PAGE_READONLY, &old));
  ASSERT_TRUE(VirtualFree(rw + 0x2000, 0x1000, MEM_DECOMMIT));
  const uintptr_t data = reinterpret_cast<uintptr_t>(rw);
  const uintptr_t ro = data + 0x1000, gone = data + 0x2000;

  GameImage game;  // pretend the last 0x100 bytes of the data page are an executable section of the image
  game.base = data;
  static const uint8_t dummy[0x100] = {};
  game.regions.push_back({{dummy, sizeof dummy}, 0xF00});
  auto mem = ProcessMemory(game);

  std::memcpy(rw + 8, "\x11\x22\x33\x44\x55\x66\x77\x88", 8);
  EXPECT_EQ(mem->Read(data + 8, 8), 0x8877665544332211ull);
  EXPECT_EQ(mem->Read(data + 8, 4), 0x44332211ull);
  EXPECT_FALSE(mem->Read(gone, 8).has_value());
  EXPECT_FALSE(mem->Read(0, 8).has_value());
  EXPECT_FALSE(mem->Read(data, 2).has_value());

  EXPECT_TRUE(mem->IsWritableData(data + 8, 8));
  EXPECT_FALSE(mem->IsWritableData(ro, 4));
  EXPECT_FALSE(mem->IsWritableData(gone, 4));
  EXPECT_FALSE(mem->IsWritableData(data + 0xF00, 4));  // inside an executable section
  EXPECT_FALSE(mem->IsWritableData(data + 0xEFC, 8));  // straddles into it
  EXPECT_FALSE(mem->IsWritableData(data + 0xFFC, 8));  // straddles into the read-only page

  EXPECT_TRUE(mem->Cas(data + 8, 8, 0x8877665544332211ull, 0x0102030405060708ull));
  EXPECT_EQ(mem->Read(data + 8, 8), 0x0102030405060708ull);
  EXPECT_FALSE(mem->Cas(data + 8, 8, 0x8877665544332211ull, 0));  // compare mismatch
  EXPECT_TRUE(mem->Cas(data + 16, 4, 0, 0xCAFEu));
  EXPECT_EQ(mem->Read(data + 16, 4), 0xCAFEull);
  EXPECT_FALSE(mem->Cas(data + 18, 4, 0, 1));  // unaligned
  EXPECT_FALSE(mem->Cas(ro, 4, 0, 1));
  EXPECT_FALSE(mem->Cas(gone, 4, 0, 1));
  EXPECT_FALSE(mem->Cas(data + 0xF00, 4, 0, 1));
  EXPECT_EQ(rw[0xF00], 0);
  VirtualFree(rw, 0, MEM_RELEASE);
}

TEST(SoftSwapTargets, TargetsFromAddressesAddTheBase) {
  // Two 7-byte RIP-relative loads at image offsets 0x10 and 0x20, displacements at +3.
  std::vector<uint8_t> code(0x40, 0x90);
  const int32_t d1 = 0x1000, d2 = -0x8;
  std::memcpy(&code[0x13], &d1, 4);
  std::memcpy(&code[0x23], &d2, 4);
  const ScanRegion regions[] = {{{code.data(), code.size()}, 0}};
  Addresses a;
  a.model_map = 0x10;
  a.local_player = 0x20;
  const SwapTargets t = TargetsFrom(a, regions, 0x140000000);
  EXPECT_EQ(t.model_map, 0x140000000u + 0x17 + 0x1000);
  EXPECT_EQ(t.local_player, 0x140000000u + 0x27 - 0x8);
  EXPECT_FALSE(t.model_map_count.has_value());
  EXPECT_FALSE(t.model_info_table.has_value());
}

// In-game fix 1: Watch reads what the game built the player from, and says so once per change. Read-only.
TEST(SoftSwapEngine, WatchLogsOncePerChange) {
  World w;
  w.Build();
  SoftSwap swap;
  ASSERT_TRUE(swap.Attach(Borrow(w.mem), w.t));
  EXPECT_EQ(swap.Watch(kLucia), "");  // off: nothing to watch
  EXPECT_FALSE(swap.body_key(kLucia).has_value());
  ASSERT_EQ(swap.SwitchOn(kLucia, {}), "ON for Lucia: now load a save");
  ASSERT_TRUE(swap.body_key(kLucia).has_value());
  EXPECT_EQ(*swap.body_key(kLucia), kBodyKey);
  const size_t cas = w.mem.cas_calls;
  const auto done = w.mem.cas_done;
  const auto before = w.mem.bytes;
  const std::string first = swap.Watch(kLucia);
  EXPECT_EQ(first, "soft swap watch: player info " + Hex(World::InfoAt(kBodyValue)) + " (the body) key " +
                       Hex(kLuciaKey) + ", Lucia's slot " + Hex(kBodyValue));
  EXPECT_EQ(swap.Watch(kLucia), "");  // unchanged
  // The game builds the player from Lucia's own info.
  w.mem.Put64(World::kPed + 0x20, World::InfoAt(kLuciaValue));
  const std::string second = swap.Watch(kLucia);
  EXPECT_NE(second.find("(Lucia's own)"), std::string::npos) << second;
  EXPECT_EQ(swap.Watch(kLucia), "");
  // No ped, an unreadable slot.
  w.mem.Put64(World::kLocalPlayer, 0);
  EXPECT_NE(swap.Watch(kLucia).find("(none)"), std::string::npos);
  w.mem.Put64(World::kLocalPlayer, World::kPed);
  w.mem.Put64(World::kPed + 0x20, World::InfoAt(kOtherValue));
  EXPECT_NE(swap.Watch(kLucia).find("(other)"), std::string::npos);
  EXPECT_EQ(w.mem.cas_calls, static_cast<int>(cas));  // never wrote
  EXPECT_EQ(w.mem.cas_done, done);
  w.mem.Put64(World::kPed + 0x20, World::InfoAt(kBodyValue));
  EXPECT_EQ(w.mem.bytes.size(), before.size());
  // A switch-off resets it: the next switch-on logs again.
  swap.SwitchOff(kLucia, {});
  EXPECT_EQ(swap.Watch(kLucia), "");
  ASSERT_EQ(swap.SwitchOn(kLucia, {}), "ON for Lucia: now load a save");
  EXPECT_NE(swap.Watch(kLucia), "");
}

// Review round 2: SwitchOn can expect a body; another one is refused after PlanSwap and before any write.
TEST(SoftSwapEngine, SwitchOnRefusesAWrongExpectedBody) {
  World w;
  w.Build();
  SoftSwap swap;
  ASSERT_TRUE(swap.Attach(Borrow(w.mem), w.t));
  const auto before = w.mem.bytes;
  EXPECT_EQ(swap.SwitchOn(kLucia, {}, kOtherKey), std::string(kNotTheChosenBody));
  EXPECT_FALSE(swap.active(kLucia));
  EXPECT_EQ(w.mem.cas_calls, 0);
  EXPECT_EQ(w.mem.bytes, before);
  EXPECT_EQ(swap.SwitchOn(kLucia, {}, kBodyKey), "ON for Lucia: now load a save");
  EXPECT_TRUE(swap.active(kLucia));
}

}  // namespace
