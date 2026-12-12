// SPDX-License-Identifier: GPL-3.0-or-later
// Task 6: Leonida's animation tables (src/features/animation_table.h), read from the v0.6 menu ELF. The counts and the
// golden records pin what was read; the names must be the rows' own option lists in the Bodyguard Menu.
#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <set>
#include <string>
#include <vector>

#include "animation_table.h"
#include "bodyguard.h"
#include "registry.h"

using namespace leonida::features;
namespace at = leonida::features::animation_table;

namespace {

const RowSpec& RowOf(const FeatureRegistry& reg, std::string_view label, std::string_view page) {
  const int id = reg.Find(label, page);
  EXPECT_NE(id, 0) << label;
  return reg.row(id);
}

template <class T, size_t N>
std::vector<std::string> Names(const T (&table)[N]) {
  std::vector<std::string> out;
  for (const T& r : table) out.emplace_back(r.name);
  return out;
}

FeatureRegistry Menu() {
  FeatureRegistry reg{[](std::function<void()>) {}};
  AddBodyguardMenu(reg);
  return reg;
}

}  // namespace

TEST(AnimationTable, ScenariosAreLeonidasElevenInTheScenarioListsOrder) {
  // menu 0x102220, read by case 3 of menu 0x959e2 (0x95cca) at var 0x184254 * 4, the Scenario row's list index.
  ASSERT_EQ(std::size(at::kScenarios), 11u);
  EXPECT_STREQ(at::kScenarios[0].name, "Smoke");
  EXPECT_EQ(at::kScenarios[0].hash, 0x9C6DD335u);
  EXPECT_STREQ(at::kScenarios[5].name, "Sit ground");
  EXPECT_EQ(at::kScenarios[5].hash, 0xA1D77BBFu);
  EXPECT_STREQ(at::kScenarios[10].name, "Lean wall 2");
  EXPECT_EQ(at::kScenarios[10].hash, 0x3A3DEBC6u);
  std::set<uint32_t> distinct;
  for (const at::Scenario& s : at::kScenarios) {
    EXPECT_NE(s.hash, 0u) << s.name;
    distinct.insert(s.hash);
  }
  EXPECT_EQ(distinct.size(), 11u);
  const FeatureRegistry reg = Menu();
  EXPECT_EQ(RowOf(reg, "Scenario", "Face, scenarios, voice").options, Names(at::kScenarios));
}

TEST(AnimationTable, WalkStylesAreTheListWithOffAsZero) {
  // menu 0xfbb90, read at menu 0x12320-0x12353 with var 0x1535c8 (Walk style (mood)).
  ASSERT_EQ(std::size(at::kWalkStyles), 17u);
  EXPECT_STREQ(at::kWalkStyles[0].name, "Off");
  EXPECT_EQ(at::kWalkStyles[0].mood, 0u);
  EXPECT_STREQ(at::kWalkStyles[1].name, "Angry");
  EXPECT_EQ(at::kWalkStyles[1].mood, 0x502D5CE1u);
  EXPECT_STREQ(at::kWalkStyles[16].name, "Sexy (Lucia)");
  EXPECT_EQ(at::kWalkStyles[16].mood, 0xD089DDCAu);
  for (size_t i = 1; i < std::size(at::kWalkStyles); ++i) EXPECT_NE(at::kWalkStyles[i].mood, 0u) << i;
  const FeatureRegistry reg = Menu();
  EXPECT_EQ(RowOf(reg, "Walk style (mood)", "Animations (play on bodyguards)").options, Names(at::kWalkStyles));
}

TEST(AnimationTable, FaceDictsSplitTheClipTableByLeonidasCounts) {
  // Dicts menu 0x102030, first-clip bytes menu 0x10201c (0, 26, 55, 90, 103, 115), clips menu 0x102050.
  ASSERT_EQ(std::size(at::kFaceDicts), 5u);
  const size_t want_count[] = {26, 29, 35, 13, 12};
  size_t first = 0;
  for (size_t i = 0; i < 5; ++i) {
    EXPECT_EQ(at::kFaceDicts[i].first, first) << i;
    EXPECT_EQ(at::kFaceDicts[i].count, want_count[i]) << i;
    // The label's "(N)" is the dict's clip count.
    EXPECT_NE(std::string(at::kFaceDicts[i].name).find("(" + std::to_string(want_count[i]) + ")"), std::string::npos);
    first += want_count[i];
  }
  EXPECT_EQ(std::size(at::kFaceClips), 115u);
  EXPECT_EQ(at::kFaceDicts[0].dict, 0xE9C742BDu);
  EXPECT_EQ(at::kFaceDicts[4].dict, 0xBA93031Au);
  EXPECT_EQ(at::kFaceClips[0], 0x024BF420u);
  for (uint32_t c : at::kFaceClips) EXPECT_NE(c, 0u);
  const FeatureRegistry reg = Menu();
  EXPECT_EQ(RowOf(reg, "Face dict", "Face, scenarios, voice").options, Names(at::kFaceDicts));
  EXPECT_EQ(RowOf(reg, "Face clip #", "Face, scenarios, voice").max, 35.0);  // the largest dict
}

TEST(AnimationTable, QuickAnimsFillTheFiveQuickPages) {
  // menu 0xbda30: 67 records {dict, page, name}; the page builder (menu 0xa5288-0xa52b9) counts a page's rows by
  // the page byte, and the Quick rows play record (row - 0x10) (menu 0x1cd8a-0x1cdae and menu 0x4a502-0x4a519).
  ASSERT_EQ(std::size(at::kQuickAnims), 67u);
  ASSERT_EQ(std::size(at::kQuickPages), 5u);
  size_t per_page[5] = {};
  for (const at::QuickAnim& q : at::kQuickAnims) {
    ASSERT_LT(q.page, 5u) << q.name;
    ++per_page[q.page];
    EXPECT_NE(q.dict, 0u) << q.name;
  }
  EXPECT_EQ(per_page[0], 16u);  // Dances
  EXPECT_EQ(per_page[1], 12u);  // Strip club
  EXPECT_EQ(per_page[2], 16u);  // Sexy
  EXPECT_EQ(per_page[3], 9u);   // Gestures
  EXPECT_EQ(per_page[4], 14u);  // Fun
  EXPECT_STREQ(at::kQuickAnims[0].name, "Techno (male)");
  EXPECT_EQ(at::kQuickAnims[0].dict, 0xFEDE5FB8u);
  EXPECT_STREQ(at::kQuickAnims[22].name, "Drunk dance");
  EXPECT_EQ(at::kQuickAnims[22].dict, 0xECC06FB9u);
  EXPECT_STREQ(at::kQuickAnims[66].name, "Selfie (kneel)");
  EXPECT_EQ(at::kQuickAnims[66].dict, 0x957015EEu);
  EXPECT_EQ(at::kQuickAnims[66].page, 4u);
  // The page names are the Quick rows of the Animations page, in the menu's order.
  const std::vector<std::string> pages(std::begin(at::kQuickPages), std::end(at::kQuickPages));
  EXPECT_EQ(pages, (std::vector<std::string>{"Dances", "Strip club", "Sexy", "Gestures", "Fun"}));
  const FeatureRegistry reg = Menu();
  for (const char* p : at::kQuickPages) EXPECT_NE(reg.Find(p, "Animations (play on bodyguards)"), 0) << p;
}

TEST(AnimationTable, PairedAnimsAreLeonidasTen) {
  // menu 0xbd4a0: 10 records {dict, dict, name}; menu 0x7181e plays one of the two dicts (clip 0).
  ASSERT_EQ(std::size(at::kPairedAnims), 10u);
  EXPECT_STREQ(at::kPairedAnims[0].name, "Fist bump");
  EXPECT_EQ(at::kPairedAnims[0].dict_flag_set, 0xBE04BB44u);
  EXPECT_EQ(at::kPairedAnims[0].dict_flag_clear, 0xDA538ED9u);
  EXPECT_STREQ(at::kPairedAnims[9].name, "Playful");
  EXPECT_EQ(at::kPairedAnims[9].dict_flag_set, 0x3ED92A89u);
  EXPECT_EQ(at::kPairedAnims[9].dict_flag_clear, 0x2D560A19u);
}
