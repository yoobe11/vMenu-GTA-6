// SPDX-License-Identifier: GPL-3.0-or-later
// Mask checks (src/features/mask_probe.h): the look dump (P1), the rebuild watch (P2) and the model info dump (P3)
// over a fake game laid out as docs/character-mask-map.md section 1 says. The fake memory counts every compare-and-
// swap and every writability question; every test that runs a probe ends by asserting both are 0.
#include <gtest/gtest.h>

#include <algorithm>
#include <memory>
#include <string>
#include <vector>

#include "mask_world.h"

using namespace leonida::features::mask_probe;
using leonida::testing::mask_world::ItemSpec;
using leonida::testing::mask_world::MaskWorld;
using leonida::testing::mask_world::VariantSpec;
namespace sw = leonida::testing::soft_swap_world;

namespace {
constexpr uint32_t kHeadKit = 0x11110001, kHairKit = 0x22220002, kBodyKit = 0x33330003, kParentKit = 0x44440004;
constexpr uint32_t kOddSlot = 0x5a5a5a5a;
constexpr uint32_t kHeadVariant = 0xaaaa0001, kHairVariant = 0xbbbb0002, kBodyVariant = 0xcccc0003;

struct Fixture {
  MaskWorld mw;
  MaskProbe probe;
  uintptr_t rec = 0;  // the player's record

  Fixture() {
    mw.w.entries[0x95460bfdb3907738ull] = 0x00000007;  // Mandy, loaded
    mw.Build();
    // The player: heads, a slot the doc does not name (the hair candidate), a body piece; tone and one more tag.
    rec = mw.AddRecord(MaskWorld::Handle(1),
                       {{kSlotHeads, kHeadKit, kHeadVariant},
                        {kOddSlot, kHairKit, kHairVariant},
                        {kSlotBodyUpper, kBodyKit, kBodyVariant}},
                       {{kTagTone, 0x12345678}, {0x0badf00d, 0x1}});
    mw.AddKit(0, kHeadKit, 0, kSlotHeads, {{kHeadVariant, {0x1111, 0x2222, 0x3333, 0x4444}}});
    // The hair kit does not hold its variant: the parent does (a variant lookup walks the parents).
    mw.AddKit(0, kHairKit, kParentKit, kOddSlot, {{0xdeadbeef, {1, 2, 3, 4}}});
    mw.AddKit(0, kParentKit, 0, kOddSlot, {{kHairVariant, {0xa1, 0xa2, 0xa3, 0xa4}}});
    mw.AddKit(0, kBodyKit, 0, kSlotBodyUpper, {{kBodyVariant, {9, 9, 9, 9}}});
    probe.Attach(std::shared_ptr<leonida::features::soft_swap::GameMemory>(&mw.mem, [](auto*) {}), mw.w.t, mw.m);
  }
  // Nothing was ever written, and nothing asked whether it could be.
  void ExpectReadOnly() const {
    EXPECT_EQ(mw.mem.cas_calls, 0);
    EXPECT_TRUE(mw.mem.cas_done.empty());
    EXPECT_EQ(mw.mem.writable_questions, 0);
  }
};

bool Has(const std::vector<std::string>& lines, const std::string& part) {
  return std::any_of(lines.begin(), lines.end(), [&](const std::string& l) { return l.find(part) != std::string::npos; });
}
std::string All(const std::vector<std::string>& lines) {
  std::string s;
  for (const auto& l : lines) s += l + "\n";
  return s;
}
void AllPrefixed(const std::vector<std::string>& lines) {
  for (const auto& l : lines) EXPECT_EQ(l.rfind("mask check: ", 0), 0u) << l;
}
}  // namespace

TEST(MaskProbe, DumpsHeaderItemsAndTags) {
  Fixture f;
  const auto lines = f.probe.DumpLooks({{"Lucia", 0, f.probe.PlayerPed()}});
  AllPrefixed(lines);
  const std::string all = All(lines);
  EXPECT_TRUE(Has(lines, "Lucia: handle 0x00060001 ped 0x600000")) << all;
  EXPECT_TRUE(Has(lines, "model 0x6b13b6b43f959856 (Lucia Caminos)")) << all;
  EXPECT_TRUE(Has(lines, "Lucia: appearance items 3")) << all;
  EXPECT_TRUE(Has(lines, "item 0 slot 0x378ad10c (heads) kit 0x11110001 variant 0xaaaa0001")) << all;
  EXPECT_TRUE(Has(lines, "item 1 slot 0x5a5a5a5a kit 0x22220002 variant 0xbbbb0002")) << all;
  EXPECT_TRUE(Has(lines, "item 2 slot 0x110a4625 (bodyupper) kit 0x33330003 variant 0xcccc0003")) << all;
  EXPECT_TRUE(Has(lines, "tags group 0: 0x0e56e910=0x12345678 (tone) 0x0badf00d=0x00000001")) << all;
  f.ExpectReadOnly();
}

TEST(MaskProbe, DumpsKitDefinitionForHeadsAndUnknownSlotsOnly) {
  Fixture f;
  const auto lines = f.probe.DumpLooks({{"Lucia", 0, f.probe.PlayerPed()}});
  const std::string all = All(lines);
  // heads: the kit's definition and the chosen variant's four asset references, raw.
  EXPECT_TRUE(Has(lines, "kit 0x11110001 def slot 0x378ad10c parent 0x00000000 variants 1")) << all;
  EXPECT_TRUE(Has(lines, "variant 0xaaaa0001 assets 0x0000000000001111 0x0000000000002222 0x0000000000003333 "
                         "0x0000000000004444"))
      << all;
  // a slot the doc does not name: the variant lives in the parent kit.
  EXPECT_TRUE(Has(lines, "kit 0x22220002 def slot 0x5a5a5a5a parent 0x44440004 variants 1")) << all;
  EXPECT_TRUE(Has(lines, "variant 0xbbbb0002 (in parent kit 0x44440004) assets 0x00000000000000a1")) << all;
  // a known body slot gets no definition lines.
  EXPECT_FALSE(Has(lines, "kit 0x33330003 def")) << all;
  f.ExpectReadOnly();
}

TEST(MaskProbe, VariantNotInTheKitChainIsSaidSo) {
  Fixture f;
  const uintptr_t r = f.mw.AddRecord(MaskWorld::Handle(2), {{kSlotHeads, 0x77770007, 0x1}}, {});
  (void)r;
  f.mw.AddKit(0, 0x77770007, 0, kSlotHeads, {{0x2, {0, 0, 0, 0}}});
  const auto lines = f.probe.DumpLooks({{"Other", MaskWorld::Handle(2), 0}});
  EXPECT_TRUE(Has(lines, "variant 0x00000001 not in the kit or its parents")) << All(lines);
  EXPECT_TRUE(Has(lines, "Other: handle 0x00060002 ped unknown")) << All(lines);
  f.ExpectReadOnly();
}

TEST(MaskProbe, MissingKitDefinitionIsALineNotAFailure) {
  Fixture f;
  f.mw.AddRecord(MaskWorld::Handle(3), {{kSlotHeads, 0x88880008, 0x1}, {kSlotBodyUpper, kBodyKit, kBodyVariant}}, {});
  const auto lines = f.probe.DumpLooks({{"P3", MaskWorld::Handle(3), 0}});
  EXPECT_TRUE(Has(lines, "kit 0x88880008 definition not found")) << All(lines);
  EXPECT_TRUE(Has(lines, "item 1 slot 0x110a4625 (bodyupper)")) << All(lines);  // the dump went on
  f.ExpectReadOnly();
}

TEST(MaskProbe, ItemsAreCutAt64) {
  Fixture f;
  std::vector<ItemSpec> many;
  for (uint32_t i = 0; i < 70; ++i) many.push_back({kSlotBodyUpper, kBodyKit, 0x100 + i});
  f.mw.AddRecord(MaskWorld::Handle(4), many, {});
  const auto lines = f.probe.DumpLooks({{"Big", MaskWorld::Handle(4), 0}});
  EXPECT_TRUE(Has(lines, "Big: appearance items 70")) << All(lines);
  EXPECT_TRUE(Has(lines, "item 63 slot")) << All(lines);
  EXPECT_FALSE(Has(lines, "item 64 slot")) << All(lines);
  EXPECT_TRUE(Has(lines, "item list cut at 64 of 70")) << All(lines);
  f.ExpectReadOnly();
}

TEST(MaskProbe, AnAbsurdItemCountIsCutNotTrusted) {
  Fixture f;
  f.mw.AddRecord(MaskWorld::Handle(5), {{kSlotBodyUpper, kBodyKit, 1}}, {}, 0xfffffff0u);
  const auto lines = f.probe.DumpLooks({{"Absurd", MaskWorld::Handle(5), 0}});
  EXPECT_TRUE(Has(lines, "item list cut at 64 of 4294967280")) << All(lines);
  EXPECT_TRUE(Has(lines, "item 1 unreadable")) << All(lines);  // only one item exists: the rest are not there
  f.ExpectReadOnly();
}

TEST(MaskProbe, TagGroupsAreCutAt16) {
  Fixture f;
  std::vector<std::pair<uint32_t, uint32_t>> tags;
  for (uint32_t i = 0; i < 20 * 16; ++i) tags.emplace_back(0x1000 + i, i);  // 20 full groups
  f.mw.AddRecord(MaskWorld::Handle(6), {{kSlotBodyUpper, kBodyKit, 1}}, tags);
  const auto lines = f.probe.DumpLooks({{"Tags", MaskWorld::Handle(6), 0}});
  EXPECT_TRUE(Has(lines, "tags group 15:")) << All(lines);
  EXPECT_FALSE(Has(lines, "tags group 16:")) << All(lines);
  EXPECT_TRUE(Has(lines, "tag groups cut at 16 of 20")) << All(lines);
  f.ExpectReadOnly();
}

TEST(MaskProbe, AnUnreadableItemIsOneLineAndTheDumpGoesOn) {
  Fixture f;
  const uintptr_t rec = f.mw.AddRecord(MaskWorld::Handle(7),
                                       {{kSlotHeads, kHeadKit, kHeadVariant},
                                        {kSlotBodyUpper, kBodyKit, kBodyVariant},
                                        {kSlotBodyLower, kBodyKit, kBodyVariant}},
                                       {});
  // Item 1's resolved pointer points nowhere.
  const uintptr_t chunk = f.mw.mem.Get(rec + 0x168, 8);
  f.mw.mem.Put64(chunk + 0x28, 0xdead0000);
  const auto lines = f.probe.DumpLooks({{"Hole", MaskWorld::Handle(7), 0}});
  EXPECT_TRUE(Has(lines, "Hole: item 1 unreadable")) << All(lines);
  EXPECT_TRUE(Has(lines, "item 0 slot 0x378ad10c (heads)")) << All(lines);
  EXPECT_TRUE(Has(lines, "item 2 slot 0x58c5c99c (bodylower)")) << All(lines);
  f.ExpectReadOnly();
}

TEST(MaskProbe, AHandleWithoutARecordIsSaidSo) {
  Fixture f;
  auto lines = f.probe.DumpLooks({{"None", MaskWorld::Handle(9), 0}});  // the slot map says 0xffff
  EXPECT_TRUE(Has(lines, "None: no appearance record for handle 0x00060009")) << All(lines);
  lines = f.probe.DumpLooks({{"Bad", 0x00010009, 0}});  // wrong handle type bits
  EXPECT_TRUE(Has(lines, "Bad: no appearance record for handle 0x00010009")) << All(lines);
  lines = f.probe.DumpLooks({{"Nobody", 0, 0}});
  EXPECT_TRUE(Has(lines, "Nobody: skipped, no handle and no ped pointer")) << All(lines);
  AllPrefixed(lines);
  f.ExpectReadOnly();
}

TEST(MaskProbe, UnreadableGlobalsGiveALine) {
  Fixture f;
  f.mw.mem.bytes.erase(MaskWorld::kPoolAt);  // the pool pointer is gone
  const auto lines = f.probe.DumpLooks({{"Lucia", 0, f.probe.PlayerPed()}});
  EXPECT_TRUE(Has(lines, "appearance pool unreadable")) << All(lines);
  AllPrefixed(lines);
  f.ExpectReadOnly();
}

TEST(MaskProbe, UnavailableNamesTheMissingTargets) {
  MaskProbe probe;
  EXPECT_FALSE(probe.UnavailableLooks().empty());  // not attached
  MaskWorld mw;
  mw.Build();
  MaskTargets m = mw.m;
  m.appearance_map = std::nullopt;
  m.kit_table = std::nullopt;
  auto mem = std::shared_ptr<leonida::features::soft_swap::GameMemory>(&mw.mem, [](auto*) {});
  probe.Attach(mem, mw.w.t, m);
  EXPECT_NE(probe.UnavailableLooks().find("appearance_map"), std::string::npos) << probe.UnavailableLooks();
  EXPECT_EQ(probe.UnavailableLooks().find("kit_table"), std::string::npos);  // only adds the definition lines
  EXPECT_EQ(probe.UnavailableWatch(), "");
  EXPECT_EQ(probe.UnavailableInfos(), "");
  EXPECT_EQ(MissingTargets(mw.m), "");
  EXPECT_EQ(MissingTargets(m), "appearance_map, kit_table not found");
  SwapTargets none = mw.w.t;
  none.local_player = std::nullopt;
  none.model_info_bits = std::nullopt;
  probe.Attach(mem, none, mw.m);
  EXPECT_NE(probe.UnavailableWatch().find("local_player"), std::string::npos);
  EXPECT_NE(probe.UnavailableInfos().find("model_info_bits"), std::string::npos);
}

// ---- P3 ----

TEST(MaskProbe, ModelInfoDumpHas0x300BytesPerLoadedModelAndNotLoadedOtherwise) {
  MaskWorld mw2;  // Mandy is not loaded here (the fixture adds her; this world does not)
  mw2.Build();
  MaskProbe probe;
  probe.Attach(std::shared_ptr<leonida::features::soft_swap::GameMemory>(&mw2.mem, [](auto*) {}), mw2.w.t, mw2.m);
  const auto lines = probe.DumpModelInfos();
  AllPrefixed(lines);
  EXPECT_TRUE(Has(lines, "model info Mandy (key 0x95460bfdb3907738): not loaded")) << All(lines);
  EXPECT_TRUE(Has(lines, "model info Lucia (key 0x6b13b6b43f959856): info 0x")) << All(lines);
  EXPECT_TRUE(Has(lines, "model info Jason (key 0xfbf1dae41545b75d): info 0x")) << All(lines);
  size_t rows = 0;
  for (const auto& l : lines)
    if (l.find("model info Lucia +0x") != std::string::npos) ++rows;
  EXPECT_EQ(rows, 0x300u / 16u) << All(lines);
  EXPECT_TRUE(Has(lines, "model info Lucia +0x0000: 00 01 02 03 04 05 06 07 08 09 0a 0b 0c 0d 0e 0f")) << All(lines);
  EXPECT_TRUE(Has(lines, "model info Lucia +0x02f0: f0 f1 f2 f3 f4 f5 f6 f7 f8 f9 fa fb fc fd fe ff")) << All(lines);
  EXPECT_EQ(mw2.mem.cas_calls, 0);
  EXPECT_TRUE(mw2.mem.cas_done.empty());
  EXPECT_EQ(mw2.mem.writable_questions, 0);
}

TEST(MaskProbe, ModelInfoDumpOfALoadedMandyAndAnUnreadableRow) {
  Fixture f;
  f.mw.mem.bytes.erase(sw::World::InfoAt(0x00000007) + 0x120);             // Mandy's row at +0x120 loses a byte
  const auto lines = f.probe.DumpModelInfos();
  EXPECT_TRUE(Has(lines, "model info Mandy (key 0x95460bfdb3907738): info 0x")) << All(lines);
  EXPECT_TRUE(Has(lines, "model info Mandy +0x0120 unreadable")) << All(lines);
  EXPECT_TRUE(Has(lines, "model info Mandy +0x0130:")) << All(lines);  // the dump went on
  f.ExpectReadOnly();
}

// ---- P2 ----

namespace {
Flags NoFlags() { return {}; }
}  // namespace

TEST(MaskWatch, LogsTheStateOnceThenNothingWhileNothingChanges) {
  Fixture f;
  f.probe.WatchStart();
  auto first = f.probe.WatchPoll(NoFlags(), 1000);
  ASSERT_EQ(first.size(), 1u) << All(first);
  EXPECT_NE(first[0].find("mask check: watch on: "), std::string::npos) << first[0];
  EXPECT_NE(first[0].find("handle=0x60001"), std::string::npos) << first[0];
  EXPECT_NE(first[0].find("model=0x6b13b6b43f959856"), std::string::npos) << first[0];
  EXPECT_NE(first[0].find("heads=0x11110001"), std::string::npos) << first[0];
  EXPECT_NE(first[0].find("hair=0x22220002"), std::string::npos) << first[0];
  EXPECT_NE(first[0].find("items=3"), std::string::npos) << first[0];
  EXPECT_NE(first[0].find("dead=0 arrested=0 loading=0 switching=0"), std::string::npos) << first[0];
  for (uint64_t t = 1250; t < 6000; t += 250) EXPECT_TRUE(f.probe.WatchPoll(NoFlags(), t).empty()) << t;
  f.ExpectReadOnly();
}

TEST(MaskWatch, OneLinePerChange) {
  Fixture f;
  f.probe.WatchStart();
  f.probe.WatchPoll(NoFlags(), 1000);
  // The heads kit changes (a rebuild).
  f.mw.SetKit(f.rec, 0, 0x99990009);
  auto l = f.probe.WatchPoll(NoFlags(), 1250);
  ASSERT_EQ(l.size(), 1u) << All(l);
  EXPECT_NE(l[0].find("mask check: change: "), std::string::npos) << l[0];
  EXPECT_NE(l[0].find("heads=0x99990009"), std::string::npos) << l[0];
  EXPECT_TRUE(f.probe.WatchPoll(NoFlags(), 1500).empty());
  // The hair candidate changes.
  f.mw.SetKit(f.rec, 1, 0x88880008);
  l = f.probe.WatchPoll(NoFlags(), 1750);
  ASSERT_EQ(l.size(), 1u);
  EXPECT_NE(l[0].find("hair=0x88880008"), std::string::npos) << l[0];
  // The player model changes (a different info pointer and key).
  f.mw.mem.Put64(sw::World::kPed + 0x20, sw::World::InfoAt(sw::kJasonValue));
  l = f.probe.WatchPoll(NoFlags(), 2000);
  ASSERT_EQ(l.size(), 1u);
  EXPECT_NE(l[0].find("model=0xfbf1dae41545b75d"), std::string::npos) << l[0];
  // [local_player] changes to another ped (new handle, no record: kits read n/a).
  f.mw.mem.Put64(sw::World::kLocalPlayer, 0x610000);
  f.mw.mem.Put32(0x610000 + 0x9c, MaskWorld::Handle(2));
  f.mw.mem.Put64(0x610000 + 0x20, sw::World::InfoAt(sw::kLuciaValue));
  l = f.probe.WatchPoll(NoFlags(), 2250);
  ASSERT_EQ(l.size(), 1u);
  EXPECT_NE(l[0].find("ped=0x610000"), std::string::npos) << l[0];
  EXPECT_NE(l[0].find("handle=0x60002"), std::string::npos) << l[0];
  EXPECT_NE(l[0].find("heads=n/a"), std::string::npos) << l[0];
  f.ExpectReadOnly();
}

TEST(MaskWatch, AFlagOnlyChangeLogsALine) {
  Fixture f;
  f.probe.WatchStart();
  f.probe.WatchPoll(NoFlags(), 1000);
  Flags dead;
  dead.dead = true;
  auto l = f.probe.WatchPoll(dead, 1250);
  ASSERT_EQ(l.size(), 1u);
  EXPECT_NE(l[0].find("dead=1"), std::string::npos) << l[0];
  EXPECT_TRUE(f.probe.WatchPoll(dead, 1500).empty());
  Flags load;
  load.loading = true;
  load.switching = true;
  l = f.probe.WatchPoll(load, 1750);
  ASSERT_EQ(l.size(), 1u);
  EXPECT_NE(l[0].find("dead=0 arrested=0 loading=1 switching=1"), std::string::npos) << l[0];
  Flags arrested;
  arrested.arrested = true;
  l = f.probe.WatchPoll(arrested, 2000);
  ASSERT_EQ(l.size(), 1u);
  EXPECT_NE(l[0].find("arrested=1"), std::string::npos) << l[0];
  f.ExpectReadOnly();
}

TEST(MaskWatch, NoPlayerPedIsAState) {
  Fixture f;
  f.mw.mem.Put64(sw::World::kLocalPlayer, 0);
  f.probe.WatchStart();
  auto l = f.probe.WatchPoll(NoFlags(), 1000);
  ASSERT_EQ(l.size(), 1u);
  EXPECT_NE(l[0].find("ped=0x0"), std::string::npos) << l[0];
  EXPECT_NE(l[0].find("model=n/a"), std::string::npos) << l[0];
  EXPECT_TRUE(f.probe.WatchPoll(NoFlags(), 1250).empty());
  f.ExpectReadOnly();
}

TEST(MaskWatch, MoreThan20LinesInASecondAreCappedAndSummarisedOnce) {
  Fixture f;
  f.probe.WatchStart();
  f.probe.WatchPoll(NoFlags(), 1000);  // line 1 (watch on)
  size_t logged = 1, polls = 0;
  for (uint32_t i = 0; i < 40; ++i) {  // a change every 10 ms for 400 ms
    f.mw.SetKit(f.rec, 0, 0x50000000 + i);
    logged += f.probe.WatchPoll(NoFlags(), 1010 + 10 * i).size();
    ++polls;
  }
  EXPECT_EQ(logged, 20u);  // never more than 20 within one second
  // Still changing: nothing more is logged and no summary yet.
  f.mw.SetKit(f.rec, 0, 0x60000000);
  EXPECT_TRUE(f.probe.WatchPoll(NoFlags(), 1500).empty());
  // Quiet for a second after the last change: exactly one summary line.
  EXPECT_TRUE(f.probe.WatchPoll(NoFlags(), 2000).empty());
  auto l = f.probe.WatchPoll(NoFlags(), 2600);
  ASSERT_EQ(l.size(), 1u) << All(l);
  EXPECT_EQ(l[0].rfind("mask check: 22 changes not logged; now: ped=0x600000", 0), 0u) << l[0];
  EXPECT_NE(l[0].find("heads=0x60000000"), std::string::npos) << l[0];  // the settled state, with the summary
  EXPECT_TRUE(f.probe.WatchPoll(NoFlags(), 2850).empty());  // the settled state was in the summary: not repeated
  // Logging resumes with the next change.
  f.mw.SetKit(f.rec, 0, 0x70000000);
  l = f.probe.WatchPoll(NoFlags(), 3100);
  ASSERT_EQ(l.size(), 1u);
  EXPECT_NE(l[0].find("heads=0x70000000"), std::string::npos);
  (void)polls;
  f.ExpectReadOnly();
}

TEST(MaskWatch, SwitchingOffSaysSoAndFlushesAnOpenSummary) {
  Fixture f;
  f.probe.WatchStart();
  f.probe.WatchPoll(NoFlags(), 1000);
  auto off = f.probe.WatchStop();
  ASSERT_EQ(off.size(), 1u);
  EXPECT_EQ(off[0], "mask check: watch off");
  // Off again: nothing to say.
  EXPECT_TRUE(f.probe.WatchStop().empty());
  // Polling while off logs nothing.
  EXPECT_TRUE(f.probe.WatchPoll(NoFlags(), 2000).empty());
  // A summary still open when it is switched off comes first.
  f.probe.WatchStart();
  f.probe.WatchPoll(NoFlags(), 3000);
  for (uint32_t i = 0; i < 30; ++i) {
    f.mw.SetKit(f.rec, 0, 0x50000000 + i);
    f.probe.WatchPoll(NoFlags(), 3010 + i);
  }
  off = f.probe.WatchStop();
  ASSERT_EQ(off.size(), 2u) << All(off);
  EXPECT_NE(off[0].find("changes not logged"), std::string::npos) << off[0];
  EXPECT_EQ(off[1], "mask check: watch off");
  f.ExpectReadOnly();
}

TEST(MaskWatch, RestartingLogsTheStateAgain) {
  Fixture f;
  f.probe.WatchStart();
  EXPECT_EQ(f.probe.WatchPoll(NoFlags(), 1000).size(), 1u);
  f.probe.WatchStop();
  f.probe.WatchStart();
  auto l = f.probe.WatchPoll(NoFlags(), 5000);
  ASSERT_EQ(l.size(), 1u);
  EXPECT_NE(l[0].find("watch on: "), std::string::npos);
}

TEST(MaskProbe, ScriptHandleIsLoggedNextToThePlusNineC) {
  Fixture f;
  PedRef p{"player", 0, f.probe.PlayerPed(), true, 0x60001, 0x7};
  EXPECT_TRUE(Has(f.probe.DumpLooks({p}), "script handle 0x60001:0x7, +0x9c handle 0x00060001, low 32 bits equal"));
  p.script_lo = 0x99;
  EXPECT_TRUE(Has(f.probe.DumpLooks({p}), "low 32 bits differ"));
  f.ExpectReadOnly();
}

TEST(MaskProbe, AKitProbeIsCappedAt64Groups) {
  Fixture f;
  // A damaged table: 1024 groups, every group full of other keys and none empty.
  const uintptr_t tab = MaskWorld::kKitTables;
  const uintptr_t groups = 0x900000;
  f.mw.mem.Put32(tab + 0x18, 1024);
  f.mw.mem.Put64(tab + 0x20, groups);
  for (uint32_t g = 0; g < 70; ++g)  // the probe starts at group 0 for this kit
    for (int i = 0; i < 16; ++i) f.mw.mem.bytes[groups + g * 0xd0 + i] = 0x01;
  f.mw.AddRecord(MaskWorld::Handle(8), {{kSlotHeads, 0x12340008, 0x1}}, {});
  const int reads_before = f.mw.mem.reads;
  const auto lines = f.probe.DumpLooks({{"Cap", MaskWorld::Handle(8), 0}});
  EXPECT_TRUE(Has(lines, "kit 0x12340008 definition not found (probe cap)")) << All(lines);
  EXPECT_LT(f.mw.mem.reads - reads_before, 600u);
  f.ExpectReadOnly();
}

TEST(MaskProbe, AnUnreadableVariantIdIsUnreadableNotMissing) {
  Fixture f;
  f.mw.AddRecord(MaskWorld::Handle(10), {{kSlotHeads, 0x55550005, 0x7}}, {});
  f.mw.AddKit(0, 0x55550005, 0, kSlotHeads, {{0x9, {0, 0, 0, 0}}});
  // The variants array points at nothing readable.
  const uintptr_t def = [&] {  // the definition's address through the table, as the lookup finds it
    const uintptr_t tab = MaskWorld::kKitTables;
    return f.mw.mem.Get(tab + 0x10, 8) + (f.mw.defs_used[0] - 1) * 0x58;
  }();
  f.mw.mem.Put64(def + 0x10, 0xdead0000);
  const auto lines = f.probe.DumpLooks({{"Var", MaskWorld::Handle(10), 0}});
  EXPECT_TRUE(Has(lines, "variant 0x00000007 unreadable")) << All(lines);
  EXPECT_FALSE(Has(lines, "not in the kit or its parents")) << All(lines);
  f.ExpectReadOnly();
}

TEST(MaskProbe, TheReadOnlyViewNeverWritesAndNeverAsks) {
  MaskWorld mw;
  mw.Build();
  const uintptr_t at = sw::World::kLocalPlayer;
  const uint64_t before = mw.mem.Get(at, 8);
  auto view = ReadOnlyView(std::shared_ptr<leonida::features::soft_swap::GameMemory>(&mw.mem, [](auto*) {}));
  EXPECT_EQ(view->Read(at, 8), std::optional<uint64_t>(before));  // reads pass through
  EXPECT_FALSE(view->Cas(at, 8, before, 0x1234));
  EXPECT_FALSE(view->IsWritableData(at, 8));
  EXPECT_EQ(mw.mem.Get(at, 8), before);
  EXPECT_EQ(mw.mem.cas_calls, 0);  // not even forwarded
  EXPECT_EQ(mw.mem.writable_questions, 0);
}
