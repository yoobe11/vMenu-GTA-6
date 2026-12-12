// SPDX-License-Identifier: GPL-3.0-or-later
// Task 8g: the IPL Menu, the Game Mods Menu (Radio, TV, Web Browser) and the XML Community Menu, over a fake
// queue and a fake invoker. No row of these menus has a Worldsmith-named native, so every row is unavailable;
// the tests pin Leonida's labels, order and shapes (menu.elf) and that nothing reaches the game.
#include <gtest/gtest.h>

#include <atomic>
#include <functional>
#include <string>
#include <vector>

#include "features.h"
#include "game_mods.h"
#include "invoke.h"
#include "ipl.h"
#include "model.h"
#include "natives.h"
#include "registry.h"
#include "runtime_pages.h"
#include "xml_community.h"

using namespace leonida;
using namespace leonida::features;

namespace {

std::atomic<int> g_calls{0};

bool Invoker(uint64_t, NativeArgs&, uint64_t (&)[detail::kRetSlots]) noexcept {
  ++g_calls;
  return true;
}

struct Rig {
  std::vector<std::function<void()>> jobs;
  FeatureRegistry reg{[this](std::function<void()> j) { jobs.push_back(std::move(j)); }};

  Rig() {
    g_calls.store(0);
    SetInvoker(&Invoker);
  }
  ~Rig() { SetInvoker(nullptr); }
  int Id(std::string_view label, std::string_view page = {}) {
    const int id = reg.Find(label, page);
    EXPECT_NE(id, 0) << label;
    return id;
  }
  const RowSpec& Row(std::string_view label, std::string_view page = {}) { return reg.row(Id(label, page)); }
};

std::vector<std::string> Labels(const Page& p) {
  std::vector<std::string> out;
  for (const Item& it : p.items) out.push_back(it.label);
  return out;
}
const Page& SubPage(const Menu& m, const Page& parent, std::string_view label) {
  for (const Item& it : parent.items)
    if (it.label == label && it.kind == ItemKind::Submenu) return m.GetPage(it.target);
  ADD_FAILURE() << "no submenu " << label;
  return m.GetPage(0);
}
std::string Na(std::string s) { return s + std::string(kUnavailableSuffix); }
std::vector<std::string> NaAll(std::vector<std::string> v) {
  for (auto& s : v) s = Na(s);
  return v;
}

// Every row of the rig is unavailable: a reason, no apply, no tick; a change enqueues nothing, nothing ticks,
// ResetAll resets nothing, and no native is called.
void ExpectAllUnavailableAndInert(Rig& r) {
  ASSERT_GT(r.reg.size(), 0u);
  for (size_t id = 1; id <= r.reg.size(); ++id) {
    const RowSpec& s = r.reg.row(int(id));
    EXPECT_FALSE(s.available()) << s.label;
    EXPECT_FALSE(s.apply) << s.label;
    EXPECT_FALSE(s.tick) << s.label;
    EXPECT_FALSE(s.runs_on_cross) << s.label;  // no list record of these pages has t != 0x4
    Change c;
    c.id = int(id);
    c.kind = s.kind;
    c.on = true;
    c.index = 1;
    c.value = 1;
    r.reg.OnChange(c);
  }
  EXPECT_TRUE(r.jobs.empty());
  EXPECT_FALSE(r.reg.AnyTicking());
  r.reg.Tick(1000);
  EXPECT_EQ(r.reg.ResetAll(), 0u);
  EXPECT_TRUE(r.jobs.empty());
  EXPECT_EQ(g_calls.load(), 0);
}

const std::vector<std::string> kPlaces = {"Street Trash III",     "Time Jackers",         "Tenebrae Lux",
                                          "Bang For Your Buck 1", "Bang For Your Buck 2", "Bang For Your Buck 3",
                                          "UFO mothership",       "Telenovela town",      "Malibu Club",
                                          "Cargo ship",           "President's office",   "Jason's crash pad"};

}  // namespace

// ======================= IPL Menu =======================

TEST(IplMenu, RowsAreLeonidasInLeonidasOrder) {
  Rig r;
  AddIplMenu(r.reg);
  ASSERT_EQ(r.reg.size(), 14u);  // Part C: 12 places, All IPLs, Unload / back (the 3 headers are not rows)
  Menu m = BuildMenu(r.reg);
  std::vector<std::string> want = kPlaces;
  want.push_back("All IPLs");
  want.push_back("Unload / back");
  EXPECT_EQ(Labels(SubPage(m, m.GetPage(0), "IPL Menu")), NaAll(want));
  for (size_t id = 1; id <= r.reg.size(); ++id) {
    const RowSpec& s = r.reg.row(int(id));
    EXPECT_EQ(s.kind, ItemKind::Action) << s.label;  // menu.elf records 0xcf300-0xcf6c0: kind 0 (action)
    EXPECT_EQ(s.config_key, "") << s.label;
    EXPECT_EQ(s.path, std::vector<std::string>{"IPL Menu"}) << s.label;
  }
}

TEST(IplMenu, NoIplNativeIsNamedSoEveryRowIsUnavailableAndInert) {
  Rig r;
  AddIplMenu(r.reg);
  for (const std::string& place : kPlaces) {
    const std::string& why = r.Row(place).unavailable;
    EXPECT_NE(why.find("no IPL (map data) native is named in Worldsmith's source"), std::string::npos) << place;
    EXPECT_NE(why.find("0xf8f10"), std::string::npos) << place;  // Leonida's place table: hashes, not names
  }
  EXPECT_NE(r.Row("All IPLs").unavailable.find("no trustworthy IPL name list"), std::string::npos);
  EXPECT_NE(r.Row("Unload / back").unavailable.find("nothing to unload"), std::string::npos);
  ExpectAllUnavailableAndInert(r);
}

// ======================= Game Mods Menu =======================

TEST(GameModsMenu, RowsAreLeonidasInLeonidasOrder) {
  Rig r;
  AddGameModsMenu(r.reg);
  ASSERT_EQ(r.reg.size(), 3u + 2u);  // Radio's three port rows, then TV Menu and the Web Browser
  Menu m = BuildMenu(r.reg);
  const Page& mods = SubPage(m, m.GetPage(0), "Game Mods Menu");
  EXPECT_EQ(Labels(mods), (std::vector<std::string>{"Radio Menu", Na("TV Menu"), Na("Web Broweser (phone app)")}));
  // Task 8g fix 1 (M1), menu.elf: the Radio page (0x69) lists case ids 0x1028a8 = {-1, 0, 1, 2, 3, -2, 24..28};
  // cases 24..28 are its submenus Controls, Stations & songs, Options, AirPlay, Leonida Player (labels 0xd2110,
  // pages 0xc8..0xcc). Options (0xca, list 0x1028bb = {11, 23}) holds Radio on foot then Volume; Leonida Player
  // (0xcc, list 0x1028c1 = {17, 22, 20, 18, 19, 21, 23}) holds Shuffle (case 21). Only the keyed port rows are built.
  const Page& radio = SubPage(m, mods, "Radio Menu");
  EXPECT_EQ(Labels(radio), (std::vector<std::string>{"Options", "Leonida Player"}));
  EXPECT_EQ(Labels(SubPage(m, radio, "Options")), NaAll({"Radio on foot (headphones)", "Volume (%)"}));
  EXPECT_EQ(Labels(SubPage(m, radio, "Leonida Player")), NaAll({"Shuffle"}));
}

TEST(GameModsMenu, RadioRowsHaveLeonidasShapesAndKeysButNoRadioNative) {
  Rig r;
  AddGameModsMenu(r.reg);
  const RowSpec& foot = r.Row("Radio on foot (headphones)", "Options");
  EXPECT_EQ(foot.kind, ItemKind::Toggle);  // builder case 0xa4452: kind 2, var 0x159f80 (bss: off)
  EXPECT_FALSE(foot.init.on);
  EXPECT_EQ(foot.config_key, "radioRadioOnFoot");
  const RowSpec& vol = r.Row("Volume (%)", "Options");
  EXPECT_EQ(vol.kind, ItemKind::Slider);  // case 0xa428f: kind 3, a = 0 | 400 << 32, b = 10 (0xd43f0)
  EXPECT_EQ(vol.min, 0);
  EXPECT_EQ(vol.max, 400);
  EXPECT_EQ(vol.step, 10);
  EXPECT_EQ(vol.init.value, 100);  // var 0x11a234 = 100 (.data)
  EXPECT_EQ(vol.config_key, "radioVolume");
  EXPECT_FALSE(vol.slider_ticks);
  const RowSpec& shuffle = r.Row("Shuffle", "Leonida Player");
  EXPECT_EQ(shuffle.kind, ItemKind::Toggle);  // case 0xa44f2: kind 2, var 0x15b238 (bss: off)
  EXPECT_FALSE(shuffle.init.on);
  EXPECT_EQ(shuffle.config_key, "radioShuffle");
  for (const RowSpec* s : {&foot, &vol, &shuffle})
    EXPECT_NE(s->unavailable.find("no radio or audio native is named in Worldsmith's source"), std::string::npos)
        << s->label;
}

TEST(GameModsMenu, TvMenuAndWebBrowserAreFirstReleaseExclusions) {
  Rig r;
  AddGameModsMenu(r.reg);
  const RowSpec& tv = r.Row("TV Menu", "Game Mods Menu");
  EXPECT_EQ(tv.kind, ItemKind::Action);  // Leonida's run-time page 0xc6: a disabled placeholder
  EXPECT_EQ(tv.unavailable, "not part of the PC port yet");
  const RowSpec& web = r.Row("Web Broweser (phone app)", "Game Mods Menu");
  EXPECT_EQ(web.kind, ItemKind::Toggle);
  EXPECT_TRUE(web.init.on);  // var 0x11a11c = 1 (menu.elf .data); unavailable, so it does nothing
  EXPECT_EQ(web.unavailable, "not part of the PC port yet");
  ExpectAllUnavailableAndInert(r);
}

// ======================= XML Community Menu =======================

// Task 9b: the six rows are placeholders that the overlay's XML pages (xml_community.h, tests/xml_community_test.cpp)
// turn into entries onto pages built at run time; registry-only they stay disabled.
TEST(XmlCommunityMenu, SixFilePagesInLeonidasOrderArePlaceholdersForTheXmlPages) {
  Rig r;
  AddXmlCommunityMenu(r.reg);
  ASSERT_EQ(r.reg.size(), 6u);
  Menu m = BuildMenu(r.reg);
  EXPECT_EQ(Labels(SubPage(m, m.GetPage(0), "XML Community Menu")),
            NaAll({"Teleport Menu", "Outfits", "Garage", "Model favorites", "Spooner maps", "Spooner vehicles"}));
  for (size_t id = 1; id <= r.reg.size(); ++id) {
    const RowSpec& s = r.reg.row(int(id));
    EXPECT_EQ(s.unavailable, kXmlPageReason) << s.label;
    EXPECT_EQ(s.config_key, "") << s.label;
  }
  ExpectAllUnavailableAndInert(r);
}

// ======================= The process registry =======================

TEST(GameModsMenu, TheProcessRegistryHasTheIplGameModsAndXmlCommunityMenus) {
  const FeatureRegistry& reg = Features();
  EXPECT_NE(reg.Find("Street Trash III", "IPL Menu"), 0);
  EXPECT_NE(reg.Find("Unload / back", "IPL Menu"), 0);
  EXPECT_NE(reg.Find("Volume (%)", "Options"), 0);
  EXPECT_NE(reg.Find("TV Menu", "Game Mods Menu"), 0);
  EXPECT_NE(reg.Find("Spooner vehicles", "XML Community Menu"), 0);
  EXPECT_NE(reg.Find("Uncensored", "VI-Patches Menu"), 0);
  Menu m = BuildMenu(reg);
  const Page& root = m.GetPage(0);
  // Every root menu has rows now (Task 8g fix 1, R1: the Animations Menu, built wholly at run time in Leonida,
  // shows one disabled info row; Task 9a: the Settings Menu has CONFIG.md's settings rows).
  std::vector<std::string> empty;
  for (const Item& it : root.items)
    if (it.kind == ItemKind::Submenu && m.GetPage(it.target).items.empty()) empty.push_back(it.label);
  EXPECT_TRUE(empty.empty());
  const Page& p = SubPage(m, root, "Animations Menu");
  ASSERT_EQ(p.items.size(), 1u);
  EXPECT_EQ(p.items[0].label, "Built at run time in Leonida (not available on PC yet)");
  EXPECT_EQ(p.items[0].kind, ItemKind::Info);
  EXPECT_TRUE(p.items[0].disabled);
  std::vector<std::string> settings;
  for (const Item& it : SubPage(m, root, "Settings Menu").items) {
    settings.push_back(it.label);
    EXPECT_FALSE(it.disabled) << it.label;
  }
  EXPECT_EQ(settings, (std::vector<std::string>{"Load on start", "Save settings", "Load saved settings",
                                                "Delete saved settings", "Saved settings", "Language", "Menu theme",
                                                "Theme effects", "Flashing effects", "Credits"}));
}

TEST(RunTimeRootPages, AnimationsShowsOneDisabledInfoRow) {
  Rig r;
  AddRunTimeRootPages(r.reg);
  ASSERT_EQ(r.reg.size(), 1u);  // Task 9a: the Settings Menu has its own rows (settings.h)
  const RowSpec& anim = r.reg.row(1);
  EXPECT_EQ(anim.path, std::vector<std::string>{"Animations Menu"});
  EXPECT_EQ(anim.label, "Built at run time in Leonida");
  EXPECT_EQ(anim.kind, ItemKind::Info);
  EXPECT_FALSE(anim.info);  // no value text: nothing is read on the overlay thread
  EXPECT_NE(anim.unavailable.find("built at run time in Leonida"), std::string::npos);
  EXPECT_EQ(anim.config_key, "");
  ExpectAllUnavailableAndInert(r);
}
