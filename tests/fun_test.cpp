// SPDX-License-Identifier: GPL-3.0-or-later
// Task 8f2: the Fun Menu and the Particles Menu, over a fake queue and a fake invoker.
#include <gtest/gtest.h>

#include <bit>
#include <functional>
#include <set>
#include <string>
#include <vector>

#include "fake_task_env.h"
#include "features.h"
#include "fun.h"
#include "hashes.h"
#include "invoke.h"
#include "natives.h"
#include "particles.h"
#include "player_model.h"
#include "registry.h"
#include "script_task.h"
#include "self.h"

using namespace leonida;
using namespace leonida::features;
using leonida::testing::FakeTaskGame;

namespace {

struct Recorded {
  uint64_t hash;
  std::vector<uint64_t> slots;
};
std::vector<Recorded>* g_calls = nullptr;
std::set<uint64_t> g_refuse;    // hashes the fake invoker refuses (recorded, returns false)
bool g_no_player = false;       // PLAYER_PED_ID answers a null handle
Vector3 g_offset{100.0f, 200.0f, 30.0f};  // what GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS answers

bool Invoker(uint64_t hash, NativeArgs& args, uint64_t (&ret)[detail::kRetSlots]) noexcept {
  g_calls->push_back({hash, std::vector<uint64_t>(args.slots(), args.slots() + args.count())});
  if (g_refuse.count(hash)) return false;
  if (hash == kPlayerPedId && !g_no_player) {
    ret[0] = 0x11;
    ret[1] = 0x22;
  }
  if (hash == hash::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS) {
    ret[0] = uint64_t{std::bit_cast<uint32_t>(g_offset.x)} | (uint64_t{std::bit_cast<uint32_t>(g_offset.y)} << 32);
    ret[1] = std::bit_cast<uint32_t>(g_offset.z);
  }
  return true;
}

uint64_t F(float f) { return std::bit_cast<uint32_t>(f); }
uint64_t XY(float x, float y) { return F(x) | (F(y) << 32); }

struct Rig {
  FakeTaskGame task_game{task_hash::PED_TASK};
  std::vector<Recorded> calls;
  std::vector<std::function<void()>> jobs;
  std::vector<std::string> said;
  ScriptTasks tasks{[this](std::function<void()> j) { jobs.push_back(std::move(j)); }, [] { return uint64_t(1000); },
                    [](std::string_view) {}};
  PlayerModels pm{tasks, ModelBackend{}, [this](std::string_view s) { said.emplace_back(s); }};
  FeatureRegistry reg{[this](std::function<void()> j) { jobs.push_back(std::move(j)); }};

  explicit Rig(bool task_env = true) {
    g_calls = &calls;
    g_refuse.clear();
    g_no_player = false;
    g_offset = {100.0f, 200.0f, 30.0f};
    SetInvoker(&Invoker);
    if (task_env) SetTaskEnv(task_game.Env());
  }
  ~Rig() {
    SetTaskEnv({});
    SetInvoker(nullptr);
    g_calls = nullptr;
    g_refuse.clear();
    g_no_player = false;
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
  void SendValue(int id, double v) {
    Change c;
    c.id = id;
    c.kind = reg.row(id).kind;
    c.value = v;
    reg.OnChange(c);
    Pump();
  }
};

std::vector<std::string> Labels(const Page& p) {
  std::vector<std::string> out;
  for (const Item& it : p.items) out.push_back(it.label);
  return out;
}
const Page& SubPage(const Menu& m, const Page& parent, std::string_view label) {
  for (const Item& it : parent.items)
    if (it.label == label) return m.GetPage(it.target);
  ADD_FAILURE() << "no submenu " << label;
  return m.GetPage(0);
}
std::string Na(std::string s) { return s + std::string(kUnavailableSuffix); }
std::vector<std::string> NaAll(std::vector<std::string> v) {
  for (auto& s : v) s = Na(s);
  return v;
}

void ExpectDisabledRowsEnqueueNothing(Rig& r) {
  for (size_t id = 1; id <= r.reg.size(); ++id) {
    const RowSpec& s = r.reg.row(int(id));
    EXPECT_EQ(s.available(), bool(s.apply)) << s.label;
    if (s.available()) continue;
    EXPECT_FALSE(s.unavailable.empty()) << s.label;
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

const std::vector<std::string> kLooped = {"Off",    "Fire",      "Lightning",   "Smoke",  "Sparks", "Flare",
                                          "Sparkler", "Bonfire", "Steam",       "Snow",   "Fireflies",
                                          "Butterflies", "Bees",  "Embers",      "Fountain", "Leaves"};

}  // namespace

// ======================= Fun Menu =======================

TEST(FunMenu, RowsAreLeonidasInLeonidasOrder) {
  Rig r;
  AddFunMenu(r.reg, &r.pm);
  ASSERT_EQ(r.reg.size(), 49u);  // Part C's 49 rows
  Menu m = BuildMenu(r.reg);
  const Page& fun = SubPage(m, m.GetPage(0), "Fun Menu");
  EXPECT_EQ(Labels(fun), (std::vector<std::string>{"Chaos & zombies", "Nearby peds & vehicles", "Insanity",
                                                   "World & sky", "Alien & UFO", Na("Drunk mode"), "Slow motion",
                                                   "Light aura", "Aura range m"}));
  EXPECT_EQ(Labels(SubPage(m, fun, "Chaos & zombies")),
            NaAll({"Chaos mode", "Chaos every (s)", "Ped chaos", "Arm nearby peds", "Massacre", "Jump-around",
                   "Waypoint blasts", "Lightning strike (aim)", "Lightning storm", "Zombie mode", "Zombies"}));
  EXPECT_EQ(Labels(SubPage(m, fun, "Nearby peds & vehicles")),
            (std::vector<std::string>{Na("Nearby radius (m)"), Na("Kill nearby peds"), Na("Explode nearby peds"),
                                      Na("Nearby peds into the sky"), Na("Knock down nearby peds"),
                                      Na("Set nearby peds on fire"), "Everyone flees", Na("Strip nearest ped (30 m)"),
                                      Na("Strip nearby peds"), Na("Strip everyone (loop)"),
                                      Na("Explode nearby vehicles"), Na("Launch nearby vehicles"),
                                      Na("Kill nearby engines"), Na("Burst nearby tyres"), Na("Set off car alarms"),
                                      Na("Disco lights")}));
  EXPECT_EQ(Labels(SubPage(m, fun, "Insanity")),
            NaAll({"Launch everything into the sky", "Launch everything (loop)", "Crazy traffic", "Magnet mode",
                   "Pinball mode", "Blood & gore"}));
  EXPECT_EQ(Labels(SubPage(m, fun, "World & sky")),
            NaAll({"No gravity (nearby)", "Meteor shower", "Fireworks", "Money rain", "Black hole",
                   "Black hole strength", "Black hole follows aim"}));
  EXPECT_EQ(Labels(SubPage(m, fun, "Alien & UFO")),
            (std::vector<std::string>{Na("Ufo Abduction Cattle"), "Back to my character", Na("Fly UFO"),
                                      Na("UFO effects"), Na("Clear effect")}));
}

TEST(FunMenu, ShapesAreTheMenuImages) {
  Rig r;
  AddFunMenu(r.reg, &r.pm);
  auto slider = [&](std::string_view label, double lo, double hi, double step, double init) {
    const RowSpec& s = r.reg.row(r.Id(label));
    EXPECT_EQ(s.kind, ItemKind::Slider) << label;
    EXPECT_EQ(s.min, lo) << label;
    EXPECT_EQ(s.max, hi) << label;
    EXPECT_EQ(s.step, step) << label;
    EXPECT_EQ(s.init.value, init) << label;
  };
  auto list = [&](std::string_view label, std::vector<std::string> opts) {
    const RowSpec& s = r.reg.row(r.Id(label));
    EXPECT_EQ(s.kind, ItemKind::List) << label;
    EXPECT_EQ(s.options, opts) << label;
    EXPECT_EQ(s.init.index, 0u) << label;  // every list variable here is in .bss
    EXPECT_FALSE(s.runs_on_cross) << label;  // every list record here has t = 0x4
  };
  slider("Chaos every (s)", 5, 120, 5, 20);    // var 0x119358 = 20
  slider("Zombies", 1, 24, 1, 10);             // var 0x11935c = 10
  slider("Nearby radius (m)", 5, 300, 5, 40);  // var 0x1186ac = 40
  slider("Black hole strength", 1, 10, 1, 5);  // var 0x119404 = 5
  slider("Aura range m", 1, 30, 1, 6);         // var 0x11a068 = 6
  list("Ped chaos", {"Off", "Riot", "Aggressive", "Purge"});
  list("Waypoint blasts", {"Off", "Visible", "Invisible"});
  list("Blood & gore", {"Game", "No blood", "Extra gore"});
  list("Slow motion", {"Off", "75%", "50%", "25%"});
  list("Light aura", {"Off", "White", "Red", "Blue", "Green", "Rainbow", "Strobe", "Police"});
  for (size_t id = 1; id <= r.reg.size(); ++id) {
    EXPECT_EQ(r.reg.row(int(id)).config_key, "") << r.reg.row(int(id)).label;  // CONFIG.md names no Fun key
    if (r.reg.row(int(id)).kind == ItemKind::Toggle) EXPECT_FALSE(r.reg.row(int(id)).init.on);
  }
}

TEST(FunMenu, DisabledRowsEnqueueNothingAndSayWhy) {
  Rig r;
  AddFunMenu(r.reg, &r.pm);
  int disabled = 0;
  for (size_t id = 1; id <= r.reg.size(); ++id) disabled += !r.reg.row(int(id)).available();
  EXPECT_EQ(disabled, 49 - 5);  // Slow motion, Back to my character, Light aura, Aura range m, Everyone flees
  ExpectDisabledRowsEnqueueNothing(r);
  EXPECT_NE(r.reg.row(r.Id("Kill nearby peds")).unavailable.find("ped pool"), std::string::npos);
}

TEST(FunMenu, SlowMotionIsTheSelfMenusTimeScale) {
  Rig r;
  AddSelfMenu(r.reg);
  AddFunMenu(r.reg, &r.pm);
  const int fun = r.Id("Slow motion", "Fun Menu");
  const int self = r.Id("Slow motion", "Movement");
  ASSERT_NE(fun, self);
  r.Send(fun, false, 2);
  ASSERT_EQ(r.calls.size(), 1u);
  EXPECT_EQ(r.calls[0].hash, hash::SET_TIME_SCALE);
  EXPECT_EQ(r.calls[0].slots, std::vector<uint64_t>{F(0.5f)});
  EXPECT_EQ(r.reg.Value(self).index, 2u);  // var 0x14ea68 is one variable: both rows hold the pick
  r.Send(self, false, 1);
  EXPECT_EQ(r.reg.Value(fun).index, 1u);
  EXPECT_FALSE(r.reg.IsTicking(fun));  // only one row re-applies the scale
  r.calls.clear();
  r.reg.Tick(1);
  ASSERT_EQ(r.calls.size(), 1u);
  EXPECT_EQ(r.calls[0].slots, std::vector<uint64_t>{F(0.75f)});
  r.calls.clear();
  r.Send(fun, false, 0);  // Off on either row is Off for both: no stale tick remains
  ASSERT_EQ(r.calls.size(), 1u);
  EXPECT_EQ(r.calls[0].slots, std::vector<uint64_t>{F(1.0f)});
  EXPECT_EQ(r.reg.Value(self).index, 0u);
  EXPECT_FALSE(r.reg.AnyTicking());
  r.Send(self, false, 3);
  r.calls.clear();
  EXPECT_EQ(r.reg.ResetAll(), 1u);  // one variable: restored once, counted once
  ASSERT_EQ(r.calls.size(), 1u);
  EXPECT_EQ(r.calls[0].slots, std::vector<uint64_t>{F(1.0f)});
}

TEST(FunMenu, BothSlowMotionItemsAreLinkedInTheMenu) {
  Rig r;
  AddSelfMenu(r.reg);
  AddFunMenu(r.reg, &r.pm);
  Menu m = BuildMenu(r.reg);
  std::vector<int> links;
  for (size_t p = 0; p < m.PageCount(); ++p)
    for (const Item& it : m.GetPage(int(p)).items)
      if (it.label == "Slow motion") links.push_back(it.link);
  ASSERT_EQ(links.size(), 2u);
  EXPECT_NE(links[0], 0);
  EXPECT_EQ(links[0], links[1]);
  for (size_t p = 0; p < m.PageCount(); ++p)
    for (const Item& it : m.GetPage(int(p)).items)
      if (it.label != "Slow motion") EXPECT_EQ(it.link, 0) << it.label;
}

TEST(FunMenu, BackToMyCharacterIsThePlayerModelSwapBack) {
  Rig r;
  AddFunMenu(r.reg, &r.pm);
  r.Send(r.Id("Back to my character", "Alien & UFO"), false, 0);
  ASSERT_FALSE(r.said.empty());
  EXPECT_EQ(r.said.back(), kYouAreYourself);  // swap.rs:148: nothing borrowed, nothing done
  EXPECT_TRUE(r.calls.empty());
}

TEST(FunMenu, WithoutScriptTasksBackToMyCharacterIsGreyed) {
  Rig r(false);
  AddFunMenu(r.reg, &r.pm);
  EXPECT_EQ(r.reg.row(r.Id("Back to my character", "Alien & UFO")).unavailable, kNoScriptTask);
  EXPECT_TRUE(r.reg.row(r.Id("Slow motion", "Fun Menu")).available());
}

// ---- Task 7 (NativeDB rows): Light aura, Aura range m, Everyone flees ----

namespace {

// The light Leonida draws: GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS (player, 0, 0, 0.5) then
// DRAW_LIGHT_WITH_RANGE (pos, r, g, b, float(range), 4.0f) (menu 0x999da-0x99a53).
std::vector<Recorded> AuraCalls(uint64_t r, uint64_t g, uint64_t b, float range) {
  return {{kPlayerPedId, {}},
          {hash::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS, {0x11, 0x22, XY(0.0f, 0.0f), F(0.5f)}},
          {hash::DRAW_LIGHT_WITH_RANGE, {XY(100.0f, 200.0f), F(30.0f), r, g, b, F(range), F(4.0f)}}};
}

void ExpectCalls(const std::vector<Recorded>& got, const std::vector<Recorded>& want) {
  ASSERT_EQ(got.size(), want.size());
  for (size_t i = 0; i < want.size(); ++i) {
    EXPECT_EQ(got[i].hash, want[i].hash) << i;
    EXPECT_EQ(got[i].slots, want[i].slots) << i;
  }
}

// Menu 0x9bb39 (Rainbow), written out again for the test: each channel is a triangle wave of the frame
// counter over 180 frames (0..90..0), scaled to 0..255; green and blue lead by 60 and 120 frames.
uint64_t Tri(uint32_t c) {
  const uint32_t rem = c % 180;
  const uint32_t t = rem < 90 ? rem : 180 - rem;
  return t * 255 / 90;
}

}  // namespace

TEST(FunAura, EachColourDrawsLeonidasLightOnThePlayerEveryTick) {
  struct Case {
    size_t index;
    uint64_t r, g, b;
  };
  // Leonida's colour table at menu 0x10234b (3 bytes each), index = option - 1.
  for (const Case& c : {Case{1, 255, 255, 255}, Case{2, 255, 40, 40}, Case{3, 40, 80, 255}, Case{4, 40, 255, 80}}) {
    Rig r;
    AddFunMenu(r.reg, &r.pm);
    const int aura = r.Id("Light aura");
    r.Send(aura, false, c.index);
    EXPECT_TRUE(r.calls.empty());  // the pick only arms the per-frame draw
    EXPECT_TRUE(r.reg.IsTicking(aura));
    for (int t = 0; t < 3; ++t) {
      r.calls.clear();
      r.reg.Tick(uint64_t(t));
      ExpectCalls(r.calls, AuraCalls(c.r, c.g, c.b, 6.0f));  // Aura range m starts at 6 (var 0x11a068)
    }
  }
}

TEST(FunAura, AuraRangeIsTheLightsRange) {
  Rig r;
  AddFunMenu(r.reg, &r.pm);
  const int range = r.Id("Aura range m");
  EXPECT_TRUE(r.reg.row(range).available());
  r.SendValue(range, 12);
  EXPECT_TRUE(r.calls.empty());  // a setting: it sends nothing by itself
  r.Send(r.Id("Light aura"), false, 2);
  r.reg.Tick(1);
  ExpectCalls(r.calls, AuraCalls(255, 40, 40, 12.0f));
}

TEST(FunAura, RainbowStrobeAndPoliceFollowTheFrameCounter) {
  {
    Rig r;
    AddFunMenu(r.reg, &r.pm);
    r.Send(r.Id("Light aura"), false, 5);  // Rainbow
    for (uint32_t frame = 1; frame <= 200; ++frame) {
      r.calls.clear();
      r.reg.Tick(frame);
      ExpectCalls(r.calls, AuraCalls(Tri(frame), Tri(frame + 60), Tri(frame + 120), 6.0f));
    }
  }
  {
    Rig r;
    AddFunMenu(r.reg, &r.pm);
    r.Send(r.Id("Light aura"), false, 6);  // Strobe: white on the frames with bit 3 set, else nothing
    for (uint32_t frame = 1; frame <= 32; ++frame) {
      r.calls.clear();
      r.reg.Tick(frame);
      if (frame & 8) ExpectCalls(r.calls, AuraCalls(255, 255, 255, 6.0f));
      else EXPECT_TRUE(r.calls.empty()) << frame;
    }
  }
  {
    Rig r;
    AddFunMenu(r.reg, &r.pm);
    r.Send(r.Id("Light aura"), false, 7);  // Police: red, then blue when bit 3 is set
    for (uint32_t frame = 1; frame <= 32; ++frame) {
      r.calls.clear();
      r.reg.Tick(frame);
      if (frame & 8) ExpectCalls(r.calls, AuraCalls(40, 80, 255, 6.0f));
      else ExpectCalls(r.calls, AuraCalls(255, 40, 40, 6.0f));
    }
  }
}

TEST(FunAura, NoPlayerOrARefusedPositionReadDrawsNothing) {
  Rig r;
  AddFunMenu(r.reg, &r.pm);
  r.Send(r.Id("Light aura"), false, 1);
  g_no_player = true;
  r.reg.Tick(1);
  ExpectCalls(r.calls, {{kPlayerPedId, {}}});
  g_no_player = false;
  r.calls.clear();
  g_refuse.insert(hash::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS);
  r.reg.Tick(2);
  ASSERT_EQ(r.calls.size(), 2u);  // a refused read would be (0, 0, 0): no light there
  EXPECT_EQ(r.calls[1].hash, hash::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS);
  g_refuse.insert(kPlayerPedId);
  r.calls.clear();
  r.reg.Tick(3);
  ExpectCalls(r.calls, {{kPlayerPedId, {}}});
}

TEST(FunAura, OffResetAndASettingsLoadSendNothing) {
  Rig r;
  AddFunMenu(r.reg, &r.pm);
  const int aura = r.Id("Light aura");
  Change c;
  c.id = aura;
  c.kind = ItemKind::List;
  c.index = 0;
  r.reg.ApplyFromFile(c);
  r.Pump();
  r.reg.Tick(1);
  EXPECT_TRUE(r.calls.empty());
  r.Send(aura, false, 3);
  r.Send(aura, false, 0);  // a per-frame light: off just stops drawing
  EXPECT_FALSE(r.reg.IsTicking(aura));
  r.calls.clear();
  r.reg.Tick(2);
  EXPECT_TRUE(r.calls.empty());
  r.Send(aura, false, 4);
  r.calls.clear();
  r.reg.ResetAll();
  EXPECT_TRUE(r.calls.empty());
  EXPECT_FALSE(r.reg.AnyTicking());
}

TEST(FunFlee, OnSendsTheFleeEveryTickForThePlayerOffStops) {
  Rig r;
  AddFunMenu(r.reg, &r.pm);
  const int flee = r.Id("Everyone flees");
  r.Send(flee, true, 0);
  EXPECT_TRUE(r.calls.empty());
  for (int t = 0; t < 3; ++t) {
    r.calls.clear();
    r.reg.Tick(uint64_t(t));
    ExpectCalls(r.calls, {{kPlayerPedId, {}}, {hash::SET_ALL_RANDOM_PEDS_FLEE_THIS_FRAME, {0x11, 0x22}}});
  }
  r.calls.clear();
  r.Send(flee, false, 0);
  r.reg.Tick(9);
  EXPECT_TRUE(r.calls.empty());  // nothing to undo: the flee lasts one frame
  EXPECT_FALSE(r.reg.IsTicking(flee));
}

TEST(FunFlee, NoPlayerResetAndASettingsLoadSendNothing) {
  Rig r;
  AddFunMenu(r.reg, &r.pm);
  const int flee = r.Id("Everyone flees");
  Change c;
  c.id = flee;
  c.kind = ItemKind::Toggle;
  c.on = false;
  r.reg.ApplyFromFile(c);
  r.Pump();
  r.reg.Tick(1);
  EXPECT_TRUE(r.calls.empty());
  r.Send(flee, true, 0);
  g_no_player = true;
  r.reg.Tick(2);
  ExpectCalls(r.calls, {{kPlayerPedId, {}}});
  r.calls.clear();
  r.reg.ResetAll();
  EXPECT_TRUE(r.calls.empty());
  EXPECT_FALSE(r.reg.AnyTicking());
}

TEST(FunMenu, NewReasonsNameLeonidasCallsAndTheMissingNatives) {
  Rig r;
  AddFunMenu(r.reg, &r.pm);
  auto why = [&](std::string_view l) { return r.reg.row(r.Id(l)).unavailable; };
  EXPECT_NE(why("Drunk mode").find("_SET_PED_DRUNKNESS"), std::string::npos);
  EXPECT_NE(why("Lightning storm").find("ADD_OWNED_EXPLOSION"), std::string::npos);
  EXPECT_NE(why("Lightning strike (aim)").find("ADD_OWNED_EXPLOSION"), std::string::npos);
  EXPECT_NE(why("Waypoint blasts").find("ADD_EXPLOSION_WITH_USER_VFX"), std::string::npos);
  EXPECT_NE(why("Clear effect").find("CLEAR_TIMECYCLE_MODIFIER"), std::string::npos);
  EXPECT_NE(why("Clear effect").find("ps5:0x6b87970"), std::string::npos);  // fix round 1
  EXPECT_NE(why("Drunk mode").find("read by hand"), std::string::npos);     // fix round 1
  EXPECT_NE(why("Fireworks").find("read by hand"), std::string::npos);  // a hand-read guard is not a source
}

// ======================= Particles Menu =======================

TEST(ParticlesMenu, RowsShapesAndCrossActionsAreLeonidasAllDisabled) {
  Rig r;
  AddParticlesMenu(r.reg);
  ASSERT_EQ(r.reg.size(), 13u);  // Part C's 13 rows
  Menu m = BuildMenu(r.reg);
  const Page& p = SubPage(m, m.GetPage(0), "Particles Menu");
  std::vector<std::string> want = NaAll({"One-shot FX", "One-shot on", "Looped body FX", "Car wheel trail", "FX scale"});
  want.push_back("More particles");
  EXPECT_EQ(Labels(p), want);
  EXPECT_EQ(Labels(SubPage(m, p, "More particles")),
            NaAll({"One-shot target", "Repeat one-shot", "Repeat every s", "Looped on last aimed",
                   "Looped on my vehicle", "Loop colour", "Place looped FX here", "Remove placed FX"}));
  auto opts = [&](std::string_view label) { return r.reg.row(r.Id(label)).options; };
  EXPECT_EQ(opts("One-shot FX"), (std::vector<std::string>{"Cash burst", "Flashbang", "Barrel blast", "Blood mist",
                                                           "Sparks", "Firework", "Feathers", "Water blast",
                                                           "Cash debris"}));
  EXPECT_EQ(opts("One-shot on"), (std::vector<std::string>{"Head", "Right hand", "Left hand", "Right foot", "Body"}));
  for (const char* l : {"Looped body FX", "Car wheel trail", "Looped on last aimed", "Looped on my vehicle",
                        "Place looped FX here"})
    EXPECT_EQ(opts(l), kLooped) << l;
  EXPECT_EQ(opts("One-shot target"), (std::vector<std::string>{"Me", "Last aimed", "My vehicle"}));
  EXPECT_EQ(opts("Loop colour"),
            (std::vector<std::string>{"Natural", "Red", "Green", "Blue", "Purple", "Gold", "Rainbow"}));
  const RowSpec& scale = r.reg.row(r.Id("FX scale"));  // t = 0x1000003, var 0x11a04c = 10
  EXPECT_EQ(scale.min, 2);
  EXPECT_EQ(scale.max, 30);
  EXPECT_EQ(scale.init.value, 10);
  const RowSpec& every = r.reg.row(r.Id("Repeat every s"));  // var 0x11a064 = 10
  EXPECT_EQ(every.min, 2);
  EXPECT_EQ(every.max, 50);
  EXPECT_EQ(every.init.value, 10);
  std::vector<std::string> marked;
  for (size_t id = 1; id <= r.reg.size(); ++id)
    if (r.reg.row(int(id)).runs_on_cross) marked.push_back(r.reg.row(int(id)).label);
  EXPECT_EQ(marked, (std::vector<std::string>{"One-shot FX", "Place looped FX here"}));
  ExpectDisabledRowsEnqueueNothing(r);
  EXPECT_NE(r.reg.row(r.Id("One-shot FX")).unavailable.find("PTFX"), std::string::npos);
  EXPECT_NE(r.reg.row(r.Id("One-shot FX")).unavailable.find("START_PARTICLE_FX"), std::string::npos);  // Task 7
  EXPECT_NE(r.reg.row(r.Id("One-shot FX")).unavailable.find("ps5:0x6b50fe0"), std::string::npos);  // fix round 1
}
