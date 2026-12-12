// SPDX-License-Identifier: GPL-3.0-or-later
// Task 8f3: the Misc Menu (without its VI-Patches page) and the Debug Menu, over a fake queue and a
// fake invoker; and the two menu-model rows (Remember submenu rows, Reset preview values).
#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <bit>
#include <functional>
#include <map>
#include <string>
#include <thread>
#include <vector>

#include "debug.h"
#include "features.h"
#include "fun.h"
#include "hashes.h"
#include "invoke.h"
#include "misc.h"
#include "model.h"
#include "natives.h"
#include "registry.h"
#include "rows.h"
#include "self.h"

using namespace leonida;
using namespace leonida::features;

namespace {

struct Recorded {
  uint64_t hash;
  std::vector<uint64_t> slots;
};
std::vector<Recorded>* g_calls = nullptr;
std::atomic<int> g_any_calls{0};

bool Invoker(uint64_t hash, NativeArgs& args, uint64_t (&ret)[detail::kRetSlots]) noexcept {
  ++g_any_calls;
  if (g_calls) g_calls->push_back({hash, std::vector<uint64_t>(args.slots(), args.slots() + args.count())});
  if (hash == kPlayerPedId) {
    ret[0] = 0x11;
    ret[1] = 0x22;
  }
  return true;
}

uint64_t F(float f) { return std::bit_cast<uint32_t>(f); }

std::atomic<bool> g_shown{false};
bool Shown() { return g_shown.load(); }

struct Rig {
  std::vector<Recorded> calls;
  std::vector<std::function<void()>> jobs;
  FeatureRegistry reg{[this](std::function<void()> j) { jobs.push_back(std::move(j)); }};

  Rig() {
    g_calls = &calls;
    SetInvoker(&Invoker);
    g_shown.store(false);
    SetMenuShownQuery(&Shown);
    // The time scale is file-level state shared with other tests: start from the game's normal speed.
    SlowMotionRow({"Self Menu"}).apply(RowValue{});
    TimeWhileMenuOpenRow({"Misc Menu"}).apply(RowValue{});
    calls.clear();
  }
  ~Rig() {
    SetMenuShownQuery(nullptr);
    SetInvoker(nullptr);
    g_calls = nullptr;
  }
  void Pump() {
    auto run = std::move(jobs);
    jobs.clear();
    for (auto& j : run) j();
  }
  int Id(std::string_view label, std::string_view page = {}) {
    const int id = reg.Find(label, page);
    EXPECT_NE(id, 0) << label;
    return id;
  }
  void Send(int id, bool on, size_t index) {
    Change c;
    c.id = id;
    c.kind = reg.row(id).kind;
    c.on = on;
    c.index = index;
    reg.OnChange(c);
    Pump();
  }
  std::vector<Recorded> Of(uint64_t hash) const {
    std::vector<Recorded> out;
    for (const auto& c : calls)
      if (c.hash == hash) out.push_back(c);
    return out;
  }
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
const Item& ItemOf(const Page& p, std::string_view label) {
  for (const Item& it : p.items)
    if (it.label == label) return it;
  ADD_FAILURE() << "no row " << label;
  static const Item kNone{};
  return kNone;
}
std::string Na(std::string s) { return s + std::string(kUnavailableSuffix); }
std::vector<std::string> NaAll(std::vector<std::string> v) {
  for (auto& s : v) s = Na(s);
  return v;
}

// Every disabled row: a reason, no apply, no tick, and a change enqueues nothing and calls nothing.
void ExpectDisabledRowsEnqueueNothing(Rig& r) {
  for (size_t id = 1; id <= r.reg.size(); ++id) {
    const RowSpec& s = r.reg.row(int(id));
    if (s.available()) continue;
    EXPECT_FALSE(s.unavailable.empty()) << s.label;
    EXPECT_FALSE(s.apply) << s.label;
    EXPECT_FALSE(s.tick) << s.label;
    Change c;
    c.id = int(id);
    c.kind = s.kind;
    c.on = true;
    c.index = 1;
    c.value = 1;
    r.reg.OnChange(c);
  }
  EXPECT_TRUE(r.jobs.empty());
  EXPECT_TRUE(r.calls.empty());
}

const std::vector<std::string> kEspLabels = {
    "NPC ESP",       "Ped model names",       "Vehicle names",  "Object model hashes", "Snap lines",
    "Snap line from", "Box",                  "Skeleton",       "Head circle",         "Distance (m)",
    "Health bar",    "Model name",            "Model hash",     "Relationship & status", "Weapon in hand",
    "Vehicle",       "Snap line colour",      "Box colour",     "Skeleton colour",     "Line thickness (px)",
    "Animals too",   "Dead NPCs too",         "Only NPCs on screen", "Max distance (m)", "Max NPCs drawn",
    "Anchor to the world", "Lag compensation (frames)"};

// menu.elf records 0xcd080-0xcd4c0, Leonida's VI-Patches page.
const std::vector<std::string> kViPatchesLabels = {
    "FPS",         "Resolution (restart)", "PS5 Pro preset (restart)", "Ultrawide (restart)",
    "Skip intro logos (restart)", "Weather fix", "No Bloom", "No Dark Edges", "No Motion Blur", "No Vignette",
    "No depth of field", "No lens flare", "First person", "Freecam (R3 + Left)", "Lucia replaced by",
    "No clothing (restart, Down + R3)", "Uncensored", "Close game fix"};

bool IsPs5Only(const std::string& label) {
  for (const char* l : {"FPS", "Resolution (restart)", "PS5 Pro preset (restart)", "Ultrawide (restart)",
                        "Skip intro logos (restart)", "Close game fix"})
    if (label == l) return true;
  return false;
}

}  // namespace

// ======================= Misc Menu: shape =======================

TEST(MiscMenu, RowsAreLeonidasInLeonidasOrder) {
  Rig r;
  AddMiscMenu(r.reg);
  // Part C's 121 Misc rows (the VI-Patches page's 18 since Task 8g).
  ASSERT_EQ(r.reg.size(), 121u);
  Menu m = BuildMenu(r.reg);
  const Page& misc = SubPage(m, m.GetPage(0), "Misc Menu");
  EXPECT_EQ(Labels(misc),
            (std::vector<std::string>{"View & Camera", "Screen Effects", "Effects Menu", "ESP", "ViceOnline Menu",
                                      "VI-Patches Menu", Na("Mission Replay"), "Overlay Menu",
                                      "Time while menu is open"}));
  const Page& view = SubPage(m, misc, "View & Camera");
  EXPECT_EQ(Labels(view), (std::vector<std::string>{Na("FOV (50 = game)"), Na("Reset FOV"), "Camera",
                                                    "Post Effects Camera Menu", Na("Driving camera"),
                                                    Na("First person in vehicles (?)")}));
  // Task 8 (NativeDB rows): Camera shake and Shake amount are ported (tests/misc_nativedb_test.cpp).
  std::vector<std::string> camera =
      NaAll({"Free cam (Square: land there)", "Top-down cam (up = aim, red line)", "Top-down height (m)",
             "Wardrobe cam (on foot, frozen)", "Orbit cam (360)", "Orbit distance (m, no collision)",
             "Orbit speed (deg/s)"});
  camera.push_back("Camera shake");
  camera.push_back("Shake amount");
  EXPECT_EQ(Labels(SubPage(m, view, "Camera")), camera);
  EXPECT_EQ(Labels(SubPage(m, view, "Post Effects Camera Menu")),
            NaAll({"Clear effect", "Screen effects", "Camera & grading", "Fog & haze"}));
  EXPECT_EQ(Labels(SubPage(m, misc, "Screen Effects")),
            NaAll({"No vignette", "No depth of field", "No dark edges", "No lens flare", "Night vision",
                   "Night vision goggles"}));
  EXPECT_EQ(Labels(SubPage(m, misc, "Effects Menu")),
            NaAll({"Reset defaults", "Exposure", "Contrast", "Highlights", "Shadows", "Saturation", "Sharpness",
                   "Grain", "Temperature", "Tint", "Gamma", "Lens flare", "Bloom", "Chromatic aberration"}));
  EXPECT_EQ(Labels(SubPage(m, misc, "ESP")), NaAll(kEspLabels));
  const Page& vice = SubPage(m, misc, "ViceOnline Menu");
  EXPECT_EQ(Labels(vice),
            (std::vector<std::string>{Na("!!!READ THIS!!!"), Na("Status"), Na("Create session (name, password)"),
                                      Na("Join session (ID, password)"), Na("Leave session"), Na("Session name"),
                                      Na("Session ID (give it to friends)"), Na("Send message"), Na("Host"),
                                      Na("Player 1"), Na("Player 2"), Na("Nickname"), Na("Change nickname"),
                                      Na("Use console name"), "Session options", Na("Sessions are not listed"),
                                      Na("Your IP address")}));
  EXPECT_EQ(Labels(SubPage(m, vice, "Session options")),
            NaAll({"Host the world", "Sync area (peds + traffic)", "Shared world up to (m)", "Friendly fire",
                   "Teleport to player", "Bring player here", "Accept teleport requests", "Show name tag",
                   "Show map blip", "Share waypoint", "Status bar (top of the screen)", "Player",
                   "Player fps / version", "Debug overlay", "Sync engine (set by the session)"}));
  EXPECT_EQ(Labels(SubPage(m, misc, "Overlay Menu")),
            NaAll({"FPS", "Frame time (ms)", "CPU temperature", "GPU temperature", "Fan speed", "Temperature unit"}));
  // Task 8g fix 1 (R2): the six PS5-only patches show " (PS5 only)", the other twelve the usual suffix.
  std::vector<std::string> vi;
  for (const std::string& l : kViPatchesLabels)
    vi.push_back(l + std::string(IsPs5Only(l) ? kPs5OnlySuffix : kUnavailableSuffix));
  EXPECT_EQ(Labels(SubPage(m, misc, "VI-Patches Menu")), vi);
  EXPECT_EQ(Labels(SubPage(m, misc, "VI-Patches Menu"))[0], "FPS (PS5 only)");
  EXPECT_EQ(Labels(SubPage(m, misc, "VI-Patches Menu"))[5], "Weather fix (not available on PC yet)");
}

TEST(MiscMenu, RangesDefaultsAndOptionsAreTheMenuRecords) {
  Rig r;
  AddMiscMenu(r.reg);
  struct Want {
    const char* label;
    const char* page;
    double min, max, step, init;
  };
  // menu.elf: a = min | max << 32, b = step; defaults from .data (bss is 0).
  for (const Want& w : std::vector<Want>{{"FOV (50 = game)", "View & Camera", 30, 120, 5, 50},
                                         {"Top-down height (m)", "Camera", 5, 200, 5, 20},
                                         {"Orbit distance (m, no collision)", "Camera", 2, 30, 1, 6},
                                         {"Orbit speed (deg/s)", "Camera", -90, 90, 5, 20},
                                         {"Shake amount", "Camera", 1, 30, 1, 10},
                                         {"Exposure", "Effects Menu", -100, 100, 2, 0},
                                         {"Contrast", "Effects Menu", -100, 100, 2, 0},
                                         {"Highlights", "Effects Menu", -100, 100, 2, 0},
                                         {"Shadows", "Effects Menu", 0, 100, 1, 50},
                                         {"Saturation", "Effects Menu", 0, 100, 1, 50},
                                         {"Sharpness", "Effects Menu", 0, 100, 1, 0},
                                         {"Grain", "Effects Menu", 0, 100, 1, 0},
                                         {"Temperature", "Effects Menu", -100, 100, 2, 0},
                                         {"Tint", "Effects Menu", -100, 100, 2, 0},
                                         {"Gamma", "Effects Menu", 0, 100, 1, 50},
                                         {"Lens flare", "Effects Menu", 0, 100, 1, 50},
                                         {"Bloom", "Effects Menu", 0, 100, 1, 50},
                                         {"Chromatic aberration", "Effects Menu", 0, 100, 1, 0},
                                         {"Line thickness (px)", "ESP", 1, 6, 1, 2},
                                         {"Max distance (m)", "ESP", 10, 500, 10, 100},
                                         {"Max NPCs drawn", "ESP", 1, 16, 1, 10},
                                         {"Lag compensation (frames)", "ESP", 0, 30, 1, 10},
                                         {"Shared world up to (m)", "Session options", 100, 1000, 50, 500}}) {
    const RowSpec& s = r.reg.row(r.Id(w.label, w.page));
    EXPECT_EQ(s.kind, ItemKind::Slider) << w.label;
    EXPECT_EQ(s.min, w.min) << w.label;
    EXPECT_EQ(s.max, w.max) << w.label;
    EXPECT_EQ(s.step, w.step) << w.label;
    EXPECT_EQ(s.init.value, w.init) << w.label;
  }
  struct WantList {
    const char* label;
    const char* page;
    std::vector<std::string> options;
    size_t init;
  };
  const std::vector<std::string> colours = {"White", "Red", "Green", "Blue", "Yellow", "Pink", "Cyan", "Orange", "Black"};
  for (const WantList& w : std::vector<WantList>{{"Camera shake", "Camera", {"Off", "Hand", "Drunk"}, 0},
                                                 {"Driving camera", "View & Camera",
                                                  {"Off", "Close", "Far", "Very far", "Low & wide"}, 0},
                                                 {"Snap line from", "ESP", {"Top", "Centre", "Bottom"}, 0},
                                                 {"Snap line colour", "ESP", colours, 0},
                                                 {"Box colour", "ESP", colours, 1},
                                                 {"Skeleton colour", "ESP", colours, 0},
                                                 {"Temperature unit", "Overlay Menu", {"Celsius", "Fahrenheit"}, 0},
                                                 {"Time while menu is open", "Misc Menu", {"Off", "Slow motion"}, 0}}) {
    const RowSpec& s = r.reg.row(r.Id(w.label, w.page));
    EXPECT_EQ(s.kind, ItemKind::List) << w.label;
    EXPECT_EQ(s.options, w.options) << w.label;
    EXPECT_EQ(s.init.index, w.init) << w.label;
    EXPECT_FALSE(s.runs_on_cross) << w.label;  // every Misc list record has t = 0x4: a value list
  }
  // Toggles on from .data (menu.elf): every other toggle is in bss (off).
  std::vector<std::string> on;
  for (size_t id = 1; id <= r.reg.size(); ++id) {
    const RowSpec& s = r.reg.row(int(id));
    if (s.kind == ItemKind::Toggle && s.init.on) on.push_back(s.label);
  }
  EXPECT_EQ(on, (std::vector<std::string>{"Snap lines", "Box", "Skeleton", "Head circle", "Distance (m)",
                                          "Health bar", "Model name", "Only NPCs on screen", "Anchor to the world",
                                          "Host the world", "Sync area (peds + traffic)", "Accept teleport requests",
                                          "Show name tag", "Show map blip", "Share waypoint",
                                          "Status bar (top of the screen)"}));
  // CONFIG.md keys of the Misc rows.
  EXPECT_EQ(r.reg.row(r.Id("FOV (50 = game)")).config_key, "viewCameraFOV");
  EXPECT_EQ(r.reg.row(r.Id("Driving camera")).config_key, "viewCameraDrivingCamera");
  EXPECT_EQ(r.reg.row(r.Id("First person in vehicles (?)")).config_key, "viewCameraFirstPersonInVehicles");
  EXPECT_EQ(r.reg.row(r.Id("No vignette")).config_key, "noVignette");
  EXPECT_EQ(r.reg.row(r.Id("No depth of field")).config_key, "noDepthOfField");
  EXPECT_EQ(r.reg.row(r.Id("No dark edges")).config_key, "noDarkEdges");
  EXPECT_EQ(r.reg.row(r.Id("No lens flare")).config_key, "noLensFlare");
  EXPECT_EQ(r.reg.row(r.Id("Night vision")).config_key, "screenEffectsNightVision");
  EXPECT_EQ(r.reg.row(r.Id("Night vision goggles")).config_key, "screenEffectsNightVisionGoggles");
  EXPECT_EQ(r.reg.row(r.Id("Time while menu is open")).config_key, "miscTimeWhileMenuIsOpen");
}

TEST(MiscMenu, DisabledRowsEnqueueNothing) {
  Rig r;
  AddMiscMenu(r.reg);
  // The available rows are pinned in tests/misc_nativedb_test.cpp (Time while menu is open; Task 8: Camera shake,
  // Shake amount).
  ExpectDisabledRowsEnqueueNothing(r);
}

TEST(MiscMenu, ViceOnlineRowsAreOffForTheOnlineRuling) {
  Rig r;
  AddMiscMenu(r.reg);
  int n = 0;
  for (size_t id = 1; id <= r.reg.size(); ++id) {
    const RowSpec& s = r.reg.row(int(id));
    if (s.path.size() < 2 || s.path[1] != "ViceOnline Menu") continue;
    ++n;
    EXPECT_EQ(s.unavailable, "online features are not part of the PC port yet") << s.label;
  }
  EXPECT_EQ(n, 16 + 15);  // Part C: the page's 16 rows and Session options' 15
  // Leonida's status rows stay status rows (shown greyed, with no value).
  EXPECT_EQ(r.reg.row(r.Id("Status", "ViceOnline Menu")).kind, ItemKind::Info);
  EXPECT_EQ(r.reg.row(r.Id("Player fps / version", "Session options")).kind, ItemKind::Info);
}

TEST(MiscMenu, DisabledReasonsNameWhatIsMissing) {
  Rig r;
  AddMiscMenu(r.reg);
  auto why = [&](std::string_view label, std::string_view page = {}) { return r.reg.row(r.Id(label, page)).unavailable; };
  EXPECT_NE(why("NPC ESP").find("ped pool"), std::string::npos);
  EXPECT_NE(why("NPC ESP").find("GET_SCREEN_COORD_FROM_WORLD_COORD"), std::string::npos);
  EXPECT_NE(why("Free cam (Square: land there)").find("CREATE_CAMERA"), std::string::npos);
  EXPECT_NE(why("No vignette").find("fixed address"), std::string::npos);
  EXPECT_NE(why("First person in vehicles (?)").find("fixed addresses"), std::string::npos);
  EXPECT_NE(why("FPS", "Overlay Menu").find("frame"), std::string::npos);
  EXPECT_NE(why("CPU temperature").find("sensor"), std::string::npos);
}

// ======================= Misc Menu: VI-Patches (Task 8g) =======================

TEST(MiscMenu, ViPatchesRowsAreLeonidasShapesAllUnavailable) {
  Rig r;
  AddViPatchesRows(r.reg, {"Misc Menu", "VI-Patches Menu"});
  ASSERT_EQ(r.reg.size(), 18u);  // Part C
  std::vector<std::string> labels;
  for (size_t id = 1; id <= r.reg.size(); ++id) labels.push_back(r.reg.row(int(id)).label);
  EXPECT_EQ(labels, kViPatchesLabels);
  struct WantList {
    const char* label;
    std::vector<std::string> options;
  };
  // menu.elf: kind 4, t = 0x4 (value lists), options from the c arrays; every variable is in bss (index 0).
  for (const WantList& w : std::vector<WantList>{
           {"FPS", {"Game", "40 FPS", "60 FPS", "Unlock FPS"}},                         // 0xccfc0
           {"Resolution (restart)", {"Game", "1080p", "720p"}},                       // 0xccfe0
           {"PS5 Pro preset (restart)", {"Game", "PS5 preset with TAA", "PS5 preset with PSSR"}},  // 0xcd000
           {"Ultrawide (restart)", {"Off", "21:9", "32:9"}},                          // 0xcd020
           {"Weather fix", {"Weather fix", "Weather fix Classic", "Off"}},            // 0xcd040
           {"Lucia replaced by", {"Off", "Mandy", "Vicky"}}}) {                       // 0xcd060
    const RowSpec& s = r.reg.row(r.Id(w.label, "VI-Patches Menu"));
    EXPECT_EQ(s.kind, ItemKind::List) << w.label;
    EXPECT_EQ(s.options, w.options) << w.label;
    EXPECT_EQ(s.init.index, 0u) << w.label;
    EXPECT_FALSE(s.runs_on_cross) << w.label;
  }
  for (size_t id = 1; id <= r.reg.size(); ++id) {
    const RowSpec& s = r.reg.row(int(id));
    if (s.kind != ItemKind::List) {
      EXPECT_EQ(s.kind, ItemKind::Toggle) << s.label;
      EXPECT_FALSE(s.init.on) << s.label;  // bss
    }
    EXPECT_EQ(s.config_key, "") << s.label;  // Part C: no config keys on this page
    EXPECT_TRUE(s.shared.empty()) << s.label;
  }
  ExpectDisabledRowsEnqueueNothing(r);
  EXPECT_FALSE(r.reg.AnyTicking());
  EXPECT_EQ(r.reg.ResetAll(), 0u);
  EXPECT_TRUE(r.calls.empty());
}

TEST(MiscMenu, ViPatchesReasonsFollowTheNoGamePatchRuling) {
  Rig r;
  AddViPatchesRows(r.reg, {"Misc Menu", "VI-Patches Menu"});
  const std::vector<std::string> ps5 = {"FPS", "Resolution (restart)", "PS5 Pro preset (restart)",
                                        "Ultrawide (restart)", "Close game fix", "Skip intro logos (restart)"};
  for (size_t id = 1; id <= r.reg.size(); ++id) {
    const RowSpec& s = r.reg.row(int(id));
    if (std::find(ps5.begin(), ps5.end(), s.label) != ps5.end()) {
      EXPECT_EQ(s.unavailable, "PS5-only patch; not applicable on PC") << s.label;
      EXPECT_EQ(s.disabled_suffix, kPs5OnlySuffix) << s.label;
    } else {
      EXPECT_EQ(s.disabled_suffix, "") << s.label;  // the usual " (not available on PC yet)"
      EXPECT_EQ(s.unavailable.rfind("needs a game-code patch (not in the first PC release)", 0), 0u) << s.label;
    }
  }
  const std::string& vignette = r.reg.row(r.Id("No Vignette", "VI-Patches Menu")).unavailable;
  // Task 8: Leonida's handler, not a hash (the old hash came from the rejected order alignment, Part B).
  EXPECT_NE(vignette.find("ps5:0x6b80110"), std::string::npos);
  EXPECT_NE(vignette.find("fixed address"), std::string::npos);
  const std::string& fp = r.reg.row(r.Id("First person", "VI-Patches Menu")).unavailable;
  EXPECT_NE(fp.find("request_view"), std::string::npos);
  EXPECT_NE(fp.find("SET_GAMEPLAY_CAM_BASE_VIEW_MODE"), std::string::npos);
}

// ======================= Misc Menu: Time while menu is open =======================

TEST(MiscMenu, TimeWhileMenuIsOpenSlowsTimeOnlyWhileTheMenuIsShownAndOffRestores) {
  Rig r;
  AddMiscMenu(r.reg);
  const int id = r.Id("Time while menu is open");
  g_shown.store(true);  // the user picks it inside the open menu
  r.Send(id, false, 1);
  // menu.elf 0xac76-0xacd2: with Slow motion picked here and the menu open, the time-scale call gets the
  // slow-motion table's 25 % entry (0xfb700: 1, 0.75, 0.5, 0.25). Worldsmith's SET_TIME_SCALE (toggles.rs:172).
  auto ts = r.Of(hash::SET_TIME_SCALE);
  ASSERT_EQ(ts.size(), 1u);
  EXPECT_EQ(ts[0].slots, std::vector<uint64_t>{F(0.25f)});
  EXPECT_TRUE(r.reg.IsTicking(id));
  r.calls.clear();
  r.reg.Tick(1000);  // nothing changed: no call (it re-asserts only every 10th tick)
  EXPECT_TRUE(r.calls.empty());
  g_shown.store(false);  // the menu closes: the game's speed is back at once
  r.reg.Tick(2000);
  ts = r.Of(hash::SET_TIME_SCALE);
  ASSERT_EQ(ts.size(), 1u);
  EXPECT_EQ(ts[0].slots, std::vector<uint64_t>{F(1.0f)});
  r.calls.clear();
  for (uint64_t t = 3000; t < 30000; t += 1000) r.reg.Tick(t);  // closed and normal: nothing is applied by itself
  EXPECT_TRUE(r.calls.empty());
  g_shown.store(true);
  r.reg.Tick(31000);
  ts = r.Of(hash::SET_TIME_SCALE);
  ASSERT_EQ(ts.size(), 1u);
  EXPECT_EQ(ts[0].slots, std::vector<uint64_t>{F(0.25f)});
  r.calls.clear();
  r.Send(id, false, 0);  // Off restores the game's speed
  ts = r.Of(hash::SET_TIME_SCALE);
  ASSERT_EQ(ts.size(), 1u);
  EXPECT_EQ(ts[0].slots, std::vector<uint64_t>{F(1.0f)});
  EXPECT_FALSE(r.reg.IsTicking(id));
  r.calls.clear();
  r.Send(id, false, 0);  // Off again: nothing to restore
  EXPECT_TRUE(r.calls.empty());
}

TEST(MiscMenu, TimeWhileMenuIsOpenReassertsWhileShownAndOverridesSlowMotion) {
  Rig r;
  AddSelfMenu(r.reg);
  AddMiscMenu(r.reg);
  const int slow = r.Id("Slow motion", "Movement");
  const int id = r.Id("Time while menu is open");
  r.Send(slow, false, 1);  // 75 %
  ASSERT_EQ(r.Of(hash::SET_TIME_SCALE).back().slots, std::vector<uint64_t>{F(0.75f)});
  g_shown.store(true);
  r.Send(id, false, 1);
  EXPECT_EQ(r.Of(hash::SET_TIME_SCALE).back().slots, std::vector<uint64_t>{F(0.25f)});
  r.calls.clear();
  r.reg.Tick(5000);  // Slow motion's own tick follows the menu's 25 % while it is shown
  for (const auto& c : r.Of(hash::SET_TIME_SCALE)) EXPECT_EQ(c.slots, std::vector<uint64_t>{F(0.25f)});
  r.calls.clear();
  for (int i = 1; i <= 10; ++i) r.reg.Tick(5000 + uint64_t(i) * 1000);
  bool asserted = false;
  for (const auto& c : r.Of(hash::SET_TIME_SCALE)) {
    EXPECT_EQ(c.slots, std::vector<uint64_t>{F(0.25f)});
    asserted = true;
  }
  EXPECT_TRUE(asserted);
  g_shown.store(false);
  r.calls.clear();
  r.reg.Tick(20000);
  for (const auto& c : r.Of(hash::SET_TIME_SCALE)) EXPECT_EQ(c.slots, std::vector<uint64_t>{F(0.75f)});
  EXPECT_FALSE(r.Of(hash::SET_TIME_SCALE).empty());
  // ResetAll: both off, the game is at normal speed; the menu row is counted only if it was holding 25 %.
  g_shown.store(true);
  r.reg.Tick(21000);
  r.calls.clear();
  EXPECT_EQ(r.reg.ResetAll(), 2u);
  EXPECT_EQ(r.Of(hash::SET_TIME_SCALE).back().slots, std::vector<uint64_t>{F(1.0f)});
  EXPECT_FALSE(r.reg.IsTicking(id));
  EXPECT_FALSE(r.reg.IsTicking(slow));
}

TEST(MiscMenu, TimeWhileMenuIsOpenWithNoMenuQueryNeverSlowsTime) {
  Rig r;
  SetMenuShownQuery(nullptr);  // no overlay (tests, a failed install): the menu is never shown
  AddMiscMenu(r.reg);
  const int id = r.Id("Time while menu is open");
  r.Send(id, false, 1);
  r.reg.Tick(1000);
  for (const auto& c : r.Of(hash::SET_TIME_SCALE)) EXPECT_EQ(c.slots, std::vector<uint64_t>{F(1.0f)});
  r.calls.clear();
  EXPECT_EQ(r.reg.ResetAll(), 0u);  // it never changed the game
  EXPECT_TRUE(r.calls.empty());
}

// Task 8f3 review minor: Slow motion switched Off while "Time while menu is open" holds the menu's 25 % and the
// menu is shown: the game stays at 25 % (the menu wins while it is shown), then goes back to normal speed (the
// Slow motion rows' Off) when the menu is hidden.
TEST(MiscMenu, SlowMotionOffWhileTheMenuHoldsTimeKeepsTheMenuScaleUntilHidden) {
  Rig r;
  AddSelfMenu(r.reg);
  AddMiscMenu(r.reg);
  const int slow = r.Id("Slow motion", "Movement");
  const int id = r.Id("Time while menu is open");
  r.Send(slow, false, 2);  // 50 %
  g_shown.store(true);
  r.Send(id, false, 1);  // engaged: the menu's 25 % is sent
  ASSERT_EQ(r.Of(hash::SET_TIME_SCALE).back().slots, std::vector<uint64_t>{F(0.25f)});
  ASSERT_TRUE(r.reg.row(id).engaged());
  r.calls.clear();
  r.Send(slow, false, 0);  // Slow motion Off while the menu is shown
  auto ts = r.Of(hash::SET_TIME_SCALE);
  ASSERT_FALSE(ts.empty());
  for (const auto& c : ts) EXPECT_EQ(c.slots, std::vector<uint64_t>{F(0.25f)});
  EXPECT_FALSE(r.reg.IsTicking(slow));
  EXPECT_TRUE(r.reg.IsTicking(id));
  r.calls.clear();
  g_shown.store(false);  // hidden: the game's normal speed (Slow motion is Off)
  r.reg.Tick(1000);
  ts = r.Of(hash::SET_TIME_SCALE);
  ASSERT_EQ(ts.size(), 1u);
  EXPECT_EQ(ts[0].slots, std::vector<uint64_t>{F(1.0f)});
  EXPECT_FALSE(r.reg.row(id).engaged());
  r.calls.clear();
  for (uint64_t t = 2000; t < 30000; t += 1000) r.reg.Tick(t);  // hidden and normal: nothing more is sent
  EXPECT_TRUE(r.calls.empty());
  EXPECT_EQ(r.reg.ResetAll(), 0u);  // nothing to give back: the row is switched off without a call
  EXPECT_TRUE(r.calls.empty());
}

// Task 8f3 review minor: the Fun Menu's row of the shared Slow motion pair drives the same scale under "Time
// while menu is open" as the Self Menu's row does.
TEST(MiscMenu, TheFunMenusSlowMotionRowWorksWithTimeWhileMenuIsOpen) {
  Rig r;
  AddSelfMenu(r.reg);
  AddFunMenu(r.reg);
  AddMiscMenu(r.reg);
  const int self = r.Id("Slow motion", "Movement");
  const int fun = r.Id("Slow motion", "Fun Menu");
  const int id = r.Id("Time while menu is open");
  r.Send(fun, false, 1);  // 75 % from the Fun Menu
  ASSERT_EQ(r.Of(hash::SET_TIME_SCALE).back().slots, std::vector<uint64_t>{F(0.75f)});
  EXPECT_EQ(r.reg.Value(self).index, 1u);  // one Leonida variable: the Self row shows it too
  EXPECT_TRUE(r.reg.IsTicking(fun));
  EXPECT_FALSE(r.reg.IsTicking(self));
  g_shown.store(true);
  r.Send(id, false, 1);
  EXPECT_EQ(r.Of(hash::SET_TIME_SCALE).back().slots, std::vector<uint64_t>{F(0.25f)});
  r.calls.clear();
  r.reg.Tick(5000);  // the Fun row's tick follows the menu's 25 % while shown
  for (const auto& c : r.Of(hash::SET_TIME_SCALE)) EXPECT_EQ(c.slots, std::vector<uint64_t>{F(0.25f)});
  EXPECT_FALSE(r.Of(hash::SET_TIME_SCALE).empty());
  r.calls.clear();
  r.Send(fun, false, 2);  // 50 % while shown: the menu's 25 % still wins
  for (const auto& c : r.Of(hash::SET_TIME_SCALE)) EXPECT_EQ(c.slots, std::vector<uint64_t>{F(0.25f)});
  g_shown.store(false);
  r.calls.clear();
  r.reg.Tick(10000);  // hidden: the Fun row's 50 %
  ASSERT_FALSE(r.Of(hash::SET_TIME_SCALE).empty());
  EXPECT_EQ(r.Of(hash::SET_TIME_SCALE).back().slots, std::vector<uint64_t>{F(0.5f)});
  EXPECT_EQ(r.reg.Value(self).index, 2u);
  // ResetAll: the shared variable is switched off once, the menu row too; the game ends at normal speed.
  g_shown.store(true);
  r.reg.Tick(11000);
  r.calls.clear();
  EXPECT_EQ(r.reg.ResetAll(), 2u);
  EXPECT_EQ(r.Of(hash::SET_TIME_SCALE).back().slots, std::vector<uint64_t>{F(1.0f)});
  EXPECT_FALSE(r.reg.IsTicking(fun));
  EXPECT_FALSE(r.reg.IsTicking(self));
  EXPECT_FALSE(r.reg.IsTicking(id));
}

// Task 8f3 review minor: a config key names one row (Leonida's config.json: one key, one value). Rows that
// show one Leonida variable on two pages (RowSpec::shared) carry no key, so they never collide either.
TEST(FeatureFramework, EveryConfigKeyIsUniqueAcrossTheProcessRegistry) {
  const FeatureRegistry& reg = Features();
  std::map<std::string, int> seen;
  size_t keys = 0;
  for (int id = 1; id <= int(reg.size()); ++id) {
    const RowSpec& s = reg.row(id);
    if (s.config_key.empty()) continue;
    ++keys;
    const auto [at, fresh] = seen.emplace(s.config_key, id);
    EXPECT_TRUE(fresh) << "config key " << s.config_key << " on \"" << s.label << "\" and on \""
                       << reg.row(at->second).label << "\"";
  }
  EXPECT_GT(keys, 0u);
}

// ======================= Debug Menu =======================

TEST(DebugMenu, RowsAreLeonidasInLeonidasOrder) {
  Rig r;
  AddDebugMenu(r.reg);
  // Part C's 29 Debug rows; ESP is Leonida's same ESP page (page 0x1c), so its 27 rows are listed again.
  ASSERT_EQ(r.reg.size(), 29u - 1u + 27u);
  Menu m = BuildMenu(r.reg);
  const Page& dbg = SubPage(m, m.GetPage(0), "Debug Menu");
  EXPECT_EQ(Labels(dbg), (std::vector<std::string>{"Preview", "Notification Menu", "ESP", Na("Sounds"), "Textures",
                                                   "Navigation"}));
  const Page& preview = SubPage(m, dbg, "Preview");
  EXPECT_EQ(Labels(preview), (std::vector<std::string>{"Toggle", "Toggle (on by default)", "Int slider",
                                                       "Float slider", "Signed slider", "List",
                                                       Na("Action (plays a sound)"), "Sub Menu", "Info",
                                                       "Reset preview values"}));
  EXPECT_EQ(Labels(SubPage(m, preview, "Sub Menu")), (std::vector<std::string>{"Nested toggle", "Depth"}));
  EXPECT_EQ(Labels(SubPage(m, dbg, "Notification Menu")),
            NaAll({"Help text", "Help text, timed 10 s", "Ticker", "Toast", "Toast, skinny", "Toast, special",
                   "Game update banner", "Central message", "Objective text", "Clear help and objective"}));
  EXPECT_EQ(Labels(SubPage(m, dbg, "ESP")), NaAll(kEspLabels));
  EXPECT_EQ(Labels(SubPage(m, dbg, "Textures")), NaAll({"Blips", "Images", "Animated"}));
  EXPECT_EQ(Labels(SubPage(m, dbg, "Navigation")),
            (std::vector<std::string>{"Remember submenu rows", Na("Search this page (R3)"), Na("Button hints")}));
}

TEST(DebugMenu, PreviewValuesAreTheMenuRecords) {
  Rig r;
  AddDebugMenu(r.reg);
  // menu.elf .data 0x11a0c0..0x11a0d8 = 0, 1, 50, 25, 0, 1, 0; navigation 0x11a114 = 1, 0x11a118 = 1, 0x184f80 bss.
  EXPECT_FALSE(r.reg.row(r.Id("Toggle", "Preview")).init.on);
  EXPECT_TRUE(r.reg.row(r.Id("Toggle (on by default)")).init.on);
  struct Want {
    const char* label;
    double min, max, step, init;
  };
  for (const Want& w : std::vector<Want>{{"Int slider", 0, 100, 5, 50}, {"Float slider", 0, 100, 5, 25},
                                         {"Signed slider", -10, 10, 1, 0}}) {
    const RowSpec& s = r.reg.row(r.Id(w.label));
    EXPECT_EQ(s.kind, ItemKind::Slider) << w.label;
    EXPECT_EQ(s.min, w.min) << w.label;
    EXPECT_EQ(s.max, w.max) << w.label;
    EXPECT_EQ(s.step, w.step) << w.label;
    EXPECT_EQ(s.init.value, w.init) << w.label;
  }
  const RowSpec& list = r.reg.row(r.Id("List", "Preview"));
  EXPECT_EQ(list.options, (std::vector<std::string>{"Low", "Medium", "High", "Ultra"}));
  EXPECT_EQ(list.init.index, 1u);
  EXPECT_FALSE(list.runs_on_cross);  // t = 0x4
  EXPECT_FALSE(r.reg.row(r.Id("Nested toggle")).init.on);
  EXPECT_TRUE(r.reg.row(r.Id("Remember submenu rows")).init.on);
  EXPECT_TRUE(r.reg.row(r.Id("Search this page (R3)")).init.on);
  EXPECT_FALSE(r.reg.row(r.Id("Button hints")).init.on);
  EXPECT_TRUE(r.reg.row(r.Id("Remember submenu rows")).remember_rows);
}

TEST(DebugMenu, PreviewAndNavigationRowsCallNoNativeAndDisabledRowsEnqueueNothing) {
  Rig r;
  AddDebugMenu(r.reg);
  ExpectDisabledRowsEnqueueNothing(r);
  // Every available row is pure menu state: its apply runs (on the script thread) and calls nothing.
  for (size_t id = 1; id <= r.reg.size(); ++id) {
    const RowSpec& s = r.reg.row(int(id));
    if (!s.available() || s.kind == ItemKind::Info) continue;
    EXPECT_TRUE(s.apply) << s.label;
    EXPECT_FALSE(s.tick) << s.label;
    r.Send(int(id), !s.init.on, 1);
  }
  EXPECT_TRUE(r.calls.empty());
  // ResetAll switches the on rows off but counts none: none of them changed the game.
  EXPECT_EQ(r.reg.ResetAll(), 0u);
  EXPECT_TRUE(r.calls.empty());
}

TEST(DebugMenu, InfoRowsAreLeonidasFixedTextsAndSafeOnAnyThread) {
  Rig r;
  AddDebugMenu(r.reg);
  const RowSpec& depth = r.reg.row(r.Id("Depth"));
  const RowSpec& info = r.reg.row(r.Id("Info", "Preview"));
  ASSERT_EQ(depth.kind, ItemKind::Info);
  ASSERT_EQ(info.kind, ItemKind::Info);
  ASSERT_TRUE(depth.info);
  ASSERT_TRUE(info.info);
  // menu.elf: Depth's d = 0xd94d1 "2", Info's d = 0xe057a "v0.6".
  EXPECT_EQ(depth.info(), "2");
  EXPECT_EQ(info.info(), "v0.6");
  // The overlay thread reads them while the script thread runs: fixed texts, no native, no shared state.
  g_any_calls.store(0);
  std::vector<std::thread> ts;
  std::atomic<int> bad{0};
  for (int t = 0; t < 4; ++t)
    ts.emplace_back([&] {
      for (int i = 0; i < 2000; ++i) bad += depth.info() != "2" || info.info() != "v0.6";
    });
  for (auto& t : ts) t.join();
  EXPECT_EQ(bad.load(), 0);
  EXPECT_EQ(g_any_calls.load(), 0);
}

TEST(DebugMenu, ResetPreviewValuesPutsThePreviewRowsBackAndReportsEachChange) {
  Rig r;
  AddDebugMenu(r.reg);
  const RowSpec& reset = r.reg.row(r.Id("Reset preview values"));
  // menu.elf 0xabc93: the reset copies 7 ints (0x1c bytes) from 0x116950 to 0x11a0c0: the six Preview values
  // and the Nested toggle.
  std::vector<std::string> targets;
  for (int t : reset.resets) targets.push_back(r.reg.row(t).label);
  EXPECT_EQ(targets, (std::vector<std::string>{"Toggle", "Toggle (on by default)", "Int slider", "Float slider",
                                               "Signed slider", "List", "Nested toggle"}));
  Menu m = BuildMenu(r.reg);
  std::vector<Change> changes;
  m.SetOnChange([&](const Change& c) {
    changes.push_back(c);
    r.reg.OnChange(c);
  });
  const Page& dbg = SubPage(m, m.GetPage(0), "Debug Menu");
  // Walk to Debug Menu > Preview and change some values.
  const auto enter = [&](std::string_view label) {
    const Page& p = m.Current();
    for (size_t i = 0; i < p.items.size(); ++i)
      if (p.items[i].label == label) {
        while (m.Cursor() != i) m.Move(1);
        m.Activate();
        return;
      }
    ADD_FAILURE() << label;
  };
  (void)dbg;
  enter("Debug Menu");
  enter("Preview");
  enter("Toggle");             // on
  enter("Toggle (on by default)");  // off
  m.Move(1);                   // Int slider
  m.Adjust(1);                 // 55
  enter("Sub Menu");
  enter("Nested toggle");      // on
  m.Back();
  changes.clear();
  enter("Reset preview values");
  const Page& p = m.Current();
  EXPECT_FALSE(ItemOf(p, "Toggle").on);
  EXPECT_TRUE(ItemOf(p, "Toggle (on by default)").on);
  EXPECT_EQ(ItemOf(p, "Int slider").value, 50);
  EXPECT_EQ(ItemOf(p, "Float slider").value, 25);
  EXPECT_EQ(ItemOf(SubPage(m, p, "Sub Menu"), "Nested toggle").on, false);
  // Four rows changed back (each reports, so the registry follows), then the action itself.
  ASSERT_EQ(changes.size(), 5u);
  EXPECT_EQ(changes.back().id, r.Id("Reset preview values"));
  r.Pump();
  EXPECT_FALSE(r.reg.Value(r.Id("Toggle", "Preview")).on);
  EXPECT_TRUE(r.reg.Value(r.Id("Toggle (on by default)")).on);
  EXPECT_EQ(r.reg.Value(r.Id("Int slider")).value, 50);
  EXPECT_FALSE(r.reg.Value(r.Id("Nested toggle")).on);
  EXPECT_TRUE(r.calls.empty());
  changes.clear();
  enter("Reset preview values");  // nothing to put back: only the action reports
  EXPECT_EQ(changes.size(), 1u);
}

TEST(DebugMenu, RememberSubmenuRowsIsReadByTheMenuItself) {
  Rig r;
  AddDebugMenu(r.reg);
  Menu m = BuildMenu(r.reg);
  m.SetOnChange([&](const Change& c) { r.reg.OnChange(c); });
  const auto go = [&](std::string_view label) {
    const Page& p = m.Current();
    for (size_t i = 0; i < p.items.size(); ++i)
      if (p.items[i].label == label) {
        while (m.Cursor() != i) m.Move(1);
        m.Activate();
        return;
      }
    ADD_FAILURE() << label;
  };
  EXPECT_TRUE(m.RememberRows());  // on from the start (.data 0x11a114 = 1)
  go("Debug Menu");
  go("Preview");
  m.Move(3);
  m.Back();
  go("Preview");
  EXPECT_EQ(m.Cursor(), 3u);  // remembered
  m.Back();
  go("Navigation");
  go("Remember submenu rows");  // off: the menu model reads its own row, on the overlay thread
  EXPECT_FALSE(m.RememberRows());
  m.Back();
  go("Preview");
  EXPECT_EQ(m.Cursor(), 0u);  // a submenu opens on its first row
  r.Pump();
  EXPECT_TRUE(r.calls.empty());
}

TEST(DebugMenu, TheProcessRegistryHasTheMiscAndDebugMenus) {
  const FeatureRegistry& reg = Features();
  const int t = reg.Find("Time while menu is open", "Misc Menu");
  ASSERT_NE(t, 0);
  EXPECT_TRUE(reg.row(t).available());
  EXPECT_NE(reg.Find("NPC ESP", "ESP"), 0);
  EXPECT_NE(reg.Find("Remember submenu rows", "Navigation"), 0);
  EXPECT_NE(reg.Find("Reset preview values", "Preview"), 0);
  Menu m = BuildMenu(reg);
  const Page& root = m.GetPage(0);
  EXPECT_FALSE(SubPage(m, root, "Misc Menu").items.empty());
  EXPECT_FALSE(SubPage(m, root, "Debug Menu").items.empty());
}

// ======================= Menu model: the two Debug rows =======================

TEST(MenuModel, ResetsPutTargetsBackToTheirStartingValues) {
  Menu m;
  const int root = m.AddPage("Leonida");
  const size_t t = m.AddToggle(root, "T", true, 1);
  const size_t s = m.AddSlider(root, "S", 30, 0, 100, 10, 2);
  const size_t l = m.AddList(root, "L", {"a", "b", "c"}, 2, 3);
  const size_t off = m.AddToggle(root, "Greyed", false, 4);
  m.SetDisabled(root, off, true);
  const size_t a = m.AddAction(root, "Reset", 5);
  EXPECT_TRUE(m.SetResets(root, a, {{root, t}, {root, s}, {root, l}, {root, off}}));
  EXPECT_FALSE(m.SetResets(root, t, {{root, s}}));  // only an action resets
  std::vector<int> ids;
  m.SetOnChange([&](const Change& c) { ids.push_back(c.id); });
  m.Activate();  // T off
  m.Move(1);
  m.Adjust(1);   // S 40
  m.Move(1);
  m.Adjust(1);   // L 0
  EXPECT_TRUE(m.SetToggle(root, off, true));
  ids.clear();
  m.Move(2);
  ASSERT_EQ(m.Cursor(), a);
  m.Activate();
  EXPECT_TRUE(m.GetPage(root).items[t].on);
  EXPECT_EQ(m.GetPage(root).items[s].value, 30);
  EXPECT_EQ(m.GetPage(root).items[l].index, 2u);
  EXPECT_TRUE(m.GetPage(root).items[off].on);  // a disabled row is left alone
  EXPECT_EQ(ids, (std::vector<int>{1, 2, 3, 5}));
}

TEST(MenuModel, RememberRowsFollowsTheBoundToggle) {
  Menu m;
  const int root = m.AddPage("Leonida");
  const int sub = m.AddPage("Sub");
  m.AddSubmenu(root, "Sub", sub);
  const size_t remember = m.AddToggle(root, "Remember", true, 1);
  m.AddAction(sub, "A");
  m.AddAction(sub, "B");
  m.AddAction(sub, "C");
  EXPECT_TRUE(m.RememberRows());  // unbound: remembered (the model's behaviour before Task 8f3)
  EXPECT_FALSE(m.BindRememberRows(sub, 0));  // only a toggle
  EXPECT_TRUE(m.BindRememberRows(root, remember));
  m.Activate();
  m.Move(2);
  m.Back();
  m.Activate();
  EXPECT_EQ(m.Cursor(), 2u);
  m.Back();
  EXPECT_TRUE(m.SetToggle(root, remember, false));
  EXPECT_FALSE(m.RememberRows());
  m.Activate();
  EXPECT_EQ(m.Cursor(), 0u);
  EXPECT_EQ(m.Visible(2).first, 0u);
}
