// SPDX-License-Identifier: GPL-3.0-or-later
// Tasks 8a-8b: the feature framework, the Self Menu and Weapon Menu rows, with a fake queue and a fake
// invoker.
#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <bit>
#include <chrono>
#include <thread>
#include <cmath>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "features.h"
#include "hashes.h"
#include "invoke.h"
#include "joaat.h"
#include "native_queue.h"
#include "natives.h"
#include "registry.h"
#include "script_task.h"
#include "drive_input.h"
#include "self.h"
#include "self_logic.h"
#include "weapon.h"

using namespace leonida;
using namespace leonida::features;

namespace {

struct Recorded {
  uint64_t hash;
  std::vector<uint64_t> slots;
};

// The fake game: records every call, answers a few getters.
struct FakeGame {
  std::vector<Recorded> calls;
  EntityHandle ped{0x11, 0x22};
  uint32_t max_health = 200;
  uint32_t health = 200;
  int32_t wanted = 0;
  uint64_t player_index = 0xDEAD'0000'0007;  // only the low 32 bits are the player (M8)
  std::vector<uint32_t> owned;            // weapons HAS_PED_GOT_WEAPON says yes to
  uint32_t ammo_type = 0xA770;            // GET_PED_AMMO_TYPE_FROM_WEAPON's answer
  int32_t max_ammo = 250;                 // what GET_MAX_AMMO writes
  // No clip (ws2): the camera, the entity's place, the game clock, the car in use, the ground and the model's min z.
  Vector3 cam_rot;                        // GET_GAMEPLAY_CAM_ROT's answer (pitch, roll, yaw)
  Vector3 coords;                         // GET_ENTITY_COORDS' answer
  int32_t timer = 0;                      // GET_GAME_TIMER's answer
  EntityHandle vehicle;                   // GET_VEHICLE_PED_IS_USING's answer (null: on foot)
  std::optional<float> ground_z;          // what GET_GROUND_Z_AND_NORMAL writes (nullopt: no hit)
  uint64_t model = 0;                     // GET_ENTITY_MODEL: the whole key
  std::optional<float> model_min_z;       // what GET_MODEL_DIMENSIONS writes as the min corner's z
};
FakeGame* g_game = nullptr;

bool FakeInvoker(uint64_t hash, NativeArgs& args, uint64_t (&ret)[detail::kRetSlots]) noexcept {
  g_game->calls.push_back({hash, std::vector<uint64_t>(args.slots(), args.slots() + args.count())});
  if (hash == kPlayerPedId) {
    ret[0] = g_game->ped.lo;
    ret[1] = g_game->ped.hi;
  } else if (hash == hash::GET_PED_MAX_HEALTH) {
    ret[0] = g_game->max_health;
  } else if (hash == hash::GET_ENTITY_HEALTH) {
    ret[0] = g_game->health;
  } else if (hash == hash::GET_PLAYER_WANTED_LEVEL) {
    ret[0] = uint64_t(int64_t(g_game->wanted));
  } else if (hash == hash::GET_PLAYER_INDEX) {
    ret[0] = g_game->player_index;
  } else if (hash == hash::HAS_PED_GOT_WEAPON) {
    const auto w = uint32_t(args.slots()[2]);
    ret[0] = std::find(g_game->owned.begin(), g_game->owned.end(), w) != g_game->owned.end();
  } else if (hash == hash::GET_PED_AMMO_TYPE_FROM_WEAPON) {
    ret[0] = g_game->ammo_type;
  } else if (hash == hash::GET_MAX_AMMO) {
    *reinterpret_cast<int32_t*>(args.slots()[2]) = g_game->max_ammo;
    ret[0] = 1;
  } else if (hash == hash::GET_VEHICLE_PED_IS_USING) {
    ret[0] = g_game->vehicle.lo;
    ret[1] = g_game->vehicle.hi;
  } else if (hash == hash::GET_GAMEPLAY_CAM_ROT || hash == kGetEntityCoords) {
    const Vector3 v = hash == kGetEntityCoords ? g_game->coords : g_game->cam_rot;
    ret[0] = uint64_t{std::bit_cast<uint32_t>(v.x)} | (uint64_t{std::bit_cast<uint32_t>(v.y)} << 32);
    ret[1] = std::bit_cast<uint32_t>(v.z);
  } else if (hash == hash::GET_GAME_TIMER) {
    ret[0] = uint64_t(int64_t(g_game->timer));
  } else if (hash == hash::GET_GROUND_Z_AND_NORMAL) {
    if (g_game->ground_z) *reinterpret_cast<uint64_t*>(args.slots()[2]) = std::bit_cast<uint32_t>(*g_game->ground_z);
    ret[0] = g_game->ground_z.has_value();
  } else if (hash == hash::GET_ENTITY_MODEL) {
    ret[0] = g_game->model;
  } else if (hash == hash::GET_MODEL_DIMENSIONS) {
    if (g_game->model_min_z) reinterpret_cast<uint64_t*>(args.slots()[1])[1] = std::bit_cast<uint32_t>(*g_game->model_min_z);
  } else if (hash == hash::ARMOUR_ZONE_MAX) {
    const uint64_t zone = args.slots()[2];
    ret[0] = std::bit_cast<uint32_t>(zone == 1 ? 100.0f : zone == 0 ? 50.0f : -1.0f);
  }
  return true;
}

uint64_t F(float f) { return std::bit_cast<uint32_t>(f); }

// A registry with a fake queue: jobs wait in `jobs` until Pump().
struct Rig {
  FakeGame game;
  std::vector<std::function<void()>> jobs;
  FeatureRegistry reg{[this](std::function<void()> j) { jobs.push_back(std::move(j)); }};
  Rig() {
    g_game = &game;
    SetInvoker(&FakeInvoker);
  }
  ~Rig() {
    SetInvoker(nullptr);
    g_game = nullptr;
  }
  void Pump() {
    auto run = std::move(jobs);
    jobs.clear();
    for (auto& j : run) j();
  }
  // Sends the change the menu would send for row `id`.
  void Toggle(int id, bool on) { Send(id, ItemKind::Toggle, on, 0, 0); }
  void Slide(int id, double v) { Send(id, ItemKind::Slider, false, v, 0); }
  void Pick(int id, size_t i) { Send(id, ItemKind::List, false, 0, i); }
  void Run(int id) { Send(id, ItemKind::Action, false, 0, 0); }
  void Send(int id, ItemKind k, bool on, double v, size_t i) {
    Change c;
    c.id = id;
    c.kind = k;
    c.on = on;
    c.value = v;
    c.index = i;
    reg.OnChange(c);
    Pump();
  }
  // Every call except PLAYER_PED_ID.
  std::vector<Recorded> Calls() const {
    std::vector<Recorded> out;
    for (const auto& c : game.calls)
      if (c.hash != kPlayerPedId) out.push_back(c);
    return out;
  }
  int Id(std::string_view label, std::string_view page = {}) const {
    const int id = reg.Find(label, page);
    EXPECT_NE(id, 0) << label;
    return id;
  }
};

RowSpec Toggle(std::vector<std::string> path, std::string label) {
  RowSpec s;
  s.path = std::move(path);
  s.label = std::move(label);
  s.kind = ItemKind::Toggle;
  return s;
}

}  // namespace

// ---- framework ----

TEST(FeatureFramework, ChangeOnlyEnqueuesAndTheJobAppliesTheValue) {
  Rig r;
  std::vector<bool> seen;
  RowSpec s = Toggle({"Self Menu"}, "God mode");
  s.apply = [&](const RowValue& v) { seen.push_back(v.on); };
  const int id = r.reg.Add(std::move(s));
  Change c;
  c.id = id;
  c.kind = ItemKind::Toggle;
  c.on = true;
  r.reg.OnChange(c);
  EXPECT_TRUE(seen.empty());  // nothing runs on the overlay thread
  ASSERT_EQ(r.jobs.size(), 1u);
  r.Pump();
  EXPECT_EQ(seen, std::vector<bool>{true});
  EXPECT_TRUE(r.reg.Value(id).on);
}

TEST(FeatureFramework, UnavailableRowsAndUnknownIdsEnqueueNothing) {
  Rig r;
  bool ran = false;
  RowSpec s = Toggle({"Self Menu"}, "Seatbelt");
  s.apply = [&](const RowValue&) { ran = true; };
  s.unavailable = "no native";
  const int id = r.reg.Add(std::move(s));
  Change c;
  c.id = id;
  c.kind = ItemKind::Toggle;
  c.on = true;
  r.reg.OnChange(c);
  c.id = 0;
  r.reg.OnChange(c);
  c.id = 99;
  r.reg.OnChange(c);
  EXPECT_TRUE(r.jobs.empty());
  EXPECT_FALSE(ran);
}

TEST(FeatureFramework, TickRunsOnlyWhileOnAndAtItsInterval) {
  Rig r;
  int ticks = 0;
  RowSpec s = Toggle({"Self Menu"}, "God mode");
  s.tick = [&] { ++ticks; };
  s.tick_ms = 100;
  const int id = r.reg.Add(std::move(s));
  r.reg.Tick(1000);
  EXPECT_EQ(ticks, 0);
  EXPECT_FALSE(r.reg.AnyTicking());
  r.Toggle(id, true);
  EXPECT_TRUE(r.reg.AnyTicking());
  r.reg.Tick(1000);  // due at once
  r.reg.Tick(1050);  // too soon
  r.reg.Tick(1100);
  EXPECT_EQ(ticks, 2);
  r.Toggle(id, false);
  EXPECT_FALSE(r.reg.AnyTicking());
  r.reg.Tick(5000);
  EXPECT_EQ(ticks, 2);
}

TEST(FeatureFramework, AListTicksWhileNotOnItsFirstOption) {
  Rig r;
  int ticks = 0;
  RowSpec s;
  s.path = {"Self Menu", "Movement"};
  s.label = "Slow motion";
  s.kind = ItemKind::List;
  s.options = {"Off", "75%", "50%"};
  s.tick = [&] { ++ticks; };
  const int id = r.reg.Add(std::move(s));
  r.Pick(id, 2);
  r.reg.Tick(1);
  r.Pick(id, 0);
  r.reg.Tick(2);
  EXPECT_EQ(ticks, 1);
}

TEST(FeatureFramework, BuildMenuPlacesRowsByPathInOrder) {
  Rig r;
  r.reg.Add(Toggle({"Self Menu"}, "God mode"));
  r.reg.Add(Toggle({"Self Menu", "Health & body"}, "No ragdoll"));
  RowSpec off = Toggle({"Self Menu", "Health & body"}, "Infinite breath");
  off.unavailable = "no native";
  const int off_id = r.reg.Add(std::move(off));
  r.reg.Add(Toggle({"Self Menu"}, "Back on the Self page"));
  RowSpec slider;
  slider.path = {"Self Menu"};
  slider.label = "Health (%)";
  slider.kind = ItemKind::Slider;
  slider.min = 5;
  slider.max = 100;
  slider.step = 5;
  slider.init.value = 50;
  r.reg.Add(std::move(slider));

  Menu m = BuildMenu(r.reg);
  const auto& root = m.GetPage(0).items;
  ASSERT_EQ(root.size(), 20u);
  ASSERT_EQ(root[0].label, "Self Menu");
  const Page& self = m.GetPage(root[0].target);
  ASSERT_EQ(self.items.size(), 4u);
  EXPECT_EQ(self.items[0].label, "God mode");
  EXPECT_EQ(self.items[0].id, 1);
  EXPECT_EQ(self.items[1].label, "Health & body");
  EXPECT_EQ(self.items[1].kind, ItemKind::Submenu);
  EXPECT_EQ(self.items[2].label, "Back on the Self page");
  EXPECT_EQ(self.items[3].value, 50);
  EXPECT_EQ(self.items[3].max, 100);
  const Page& hb = m.GetPage(self.items[1].target);
  EXPECT_EQ(hb.title, "Health & body");
  ASSERT_EQ(hb.items.size(), 2u);
  EXPECT_EQ(hb.items[1].label, "Infinite breath (not available on PC yet)");
  EXPECT_TRUE(hb.items[1].disabled);
  EXPECT_EQ(hb.items[1].id, off_id);
  EXPECT_FALSE(hb.items[0].disabled);
}

// Task 8g fix 1 (R2): an unavailable row may carry its own disabled suffix (the PS5-only VI-Patches show
// " (PS5 only)"); every other unavailable row keeps kUnavailableSuffix, an available row shows its plain label, and
// the disabled behaviour is the same either way.
TEST(FeatureFramework, AnUnavailableRowMayCarryItsOwnDisabledSuffix) {
  Rig r;
  RowSpec ps5 = Toggle({"Misc Menu"}, "FPS");
  ps5.unavailable = "PS5-only patch; not applicable on PC";
  ps5.disabled_suffix = std::string(kPs5OnlySuffix);
  const int ps5_id = r.reg.Add(std::move(ps5));
  RowSpec plain = Toggle({"Misc Menu"}, "No Bloom");
  plain.unavailable = "needs a game-code patch";
  r.reg.Add(std::move(plain));
  RowSpec live = Toggle({"Misc Menu"}, "Live");
  live.disabled_suffix = std::string(kPs5OnlySuffix);  // ignored: the row is available
  r.reg.Add(std::move(live));
  EXPECT_EQ(kPs5OnlySuffix, " (PS5 only)");

  Menu m = BuildMenu(r.reg);
  const auto& root = m.GetPage(0).items;
  const auto misc = std::find_if(root.begin(), root.end(), [](const Item& it) { return it.label == "Misc Menu"; });
  ASSERT_NE(misc, root.end());
  const Page& page = m.GetPage(misc->target);
  ASSERT_EQ(page.items.size(), 3u);
  EXPECT_EQ(page.items[0].label, "FPS (PS5 only)");
  EXPECT_TRUE(page.items[0].disabled);
  EXPECT_EQ(page.items[1].label, "No Bloom (not available on PC yet)");
  EXPECT_TRUE(page.items[1].disabled);
  EXPECT_EQ(page.items[2].label, "Live");
  EXPECT_FALSE(page.items[2].disabled);

  Change c;
  c.id = ps5_id;
  c.kind = ItemKind::Toggle;
  c.on = true;
  r.reg.OnChange(c);  // still unavailable: nothing is enqueued
  EXPECT_TRUE(r.jobs.empty());
}

TEST(FeatureFramework, TheMenuChangeCallbackReachesTheRow) {
  Rig r;
  std::vector<bool> seen;
  RowSpec s = Toggle({"Self Menu"}, "God mode");
  s.apply = [&](const RowValue& v) { seen.push_back(v.on); };
  r.reg.Add(std::move(s));
  Menu m = BuildMenu(r.reg);
  m.SetOnChange([&](const Change& c) { r.reg.OnChange(c); });
  m.Activate();  // enter Self Menu
  m.Activate();  // God mode on
  r.Pump();
  EXPECT_EQ(seen, std::vector<bool>{true});
}

// ---- the Self Menu ----

TEST(SelfMenu, RowsAreLeonidasInLeonidasOrder) {
  Rig r;
  AddSelfMenu(r.reg);
  ASSERT_EQ(r.reg.size(), 68u);
  EXPECT_EQ(r.reg.row(1).label, "God mode");
  EXPECT_EQ(r.reg.row(1).config_key, "godMode");
  EXPECT_EQ(r.reg.row(68).label, "Delete clones");
  Menu m = BuildMenu(r.reg);
  const Page& self = m.GetPage(m.GetPage(0).items[0].target);
  std::vector<std::string> labels;
  for (const Item& it : self.items) labels.push_back(it.label);
  EXPECT_EQ(labels, (std::vector<std::string>{"God mode", "Full heal", "Refill armour",
                                              "First person (on foot) (not available on PC yet)", "Health & body",
                                              "Movement", "Abilities", "Stealth & invisibility",
                                              "Possess, clone, forcefield"}));
  for (size_t id = 1; id <= r.reg.size(); ++id) {
    const RowSpec& s = r.reg.row(int(id));
    EXPECT_EQ(s.path.front(), "Self Menu");
    EXPECT_TRUE(s.available() == bool(s.apply)) << s.label;  // a ported row does something
  }
}

TEST(SelfMenu, SliderAndListShapesFollowLeonida) {
  Rig r;
  AddSelfMenu(r.reg);
  const RowSpec& hp = r.reg.row(r.Id("Health (%)"));
  EXPECT_EQ(hp.min, 5);
  EXPECT_EQ(hp.max, 100);
  EXPECT_EQ(hp.step, 5);
  EXPECT_EQ(hp.init.value, 50);
  EXPECT_EQ(r.reg.row(r.Id("Possess radius (m)")).init.value, 150);
  // Every Self list, in full (v0.6 option arrays: last index + 1 entries).
  auto opts = [&](std::string_view l) { return r.reg.row(r.Id(l)).options; };
  using V = std::vector<std::string>;
  EXPECT_EQ(opts("Wet clothes up to (% of body)"), (V{"Off", "25", "50", "75", "100"}));
  EXPECT_EQ(opts("Run speed"), (V{"x2", "x3", "x4", "x5"}));
  EXPECT_EQ(opts("Slow motion"), (V{"Off", "75%", "50%", "25%"}));
  EXPECT_EQ(opts("No clip speed"), (V{"Slow", "Normal", "Fast", "Very fast", "Max"}));
  EXPECT_EQ(opts("Fast swim"), (V{"Off", "x2", "x3", "x4"}));
  EXPECT_EQ(opts("Walk on"), (V{"Off", "Water", "Air (R1 up, L1 down)"}));
  EXPECT_EQ(opts("Stance"), (V{"Off", "Crouch", "Action mode"}));
  EXPECT_EQ(opts("Noise (?)"), (V{"Off", "Silent", "25 %", "50 %", "75 %"}));
  EXPECT_EQ(opts("Forcefield"), (V{"Off", "Push", "Destroy", "Push + Destroy"}));
  const V expl = opts("Explode myself (deadly)");
  ASSERT_EQ(expl.size(), 29u);
  EXPECT_EQ(expl.back(), "Bird crap");
  EXPECT_EQ(r.reg.row(r.Id("Run speed")).init.index, 1u);
  EXPECT_EQ(r.reg.row(r.Id("No clip speed")).init.index, 1u);
  // Every Self slider: min / max / step / default.
  struct S {
    const char* label;
    double min, max, step, init;
  };
  for (const S& s : {S{"Health (%)", 5, 100, 5, 50}, S{"Sweat (%)", 0, 100, 10, 0}, S{"Jump height", 1, 10, 1, 5},
                     S{"Damage pack #", 0, 1066, 1, 0}, S{"Invisible alpha (%)", 0, 100, 10, 0},
                     S{"Possess radius (m)", 10, 500, 10, 150}}) {
    const RowSpec& row = r.reg.row(r.Id(s.label));
    EXPECT_EQ(row.min, s.min) << s.label;
    EXPECT_EQ(row.max, s.max) << s.label;
    EXPECT_EQ(row.step, s.step) << s.label;
    EXPECT_EQ(row.init.value, s.init) << s.label;
  }
}

// ---- Phase 2 (ws2): proofs, Stagger-proof, No fall damage, Fast health regen ----

namespace {
const char* const kWs2Labels[] = {"Bulletproof", "Fireproof", "Explosion-proof", "Stagger-proof", "No fall damage",
                                  "Fast health regen"};
const char* const kWs2Keys[] = {"healthBodyBulletproof", "healthBodyFireproof", "healthBodyExplosionProof",
                                "healthBodyStaggerProof", "healthBodyNoFallDamage", "healthBodyFastHealthRegen"};
using Slots = std::vector<uint64_t>;
}  // namespace

TEST(SelfLogic, ProofMaskBits) {
  EXPECT_EQ(ProofMask(true, false, false), 1u);
  EXPECT_EQ(ProofMask(false, true, false), 2u);
  EXPECT_EQ(ProofMask(false, false, true), 4u);
  EXPECT_EQ(ProofMask(true, true, true), 7u);
  EXPECT_EQ(ProofMask(false, false, false), 0u);
}

TEST(SelfMenu, Ws2RowsAreLastOnTheHealthPageWithTheirKeys) {
  Rig r;
  AddSelfMenu(r.reg);
  int prev = 0;
  for (size_t i = 0; i < 6; ++i) {
    const int id = r.Id(kWs2Labels[i], "Health & body");
    EXPECT_EQ(r.reg.row(id).config_key, kWs2Keys[i]);
    EXPECT_EQ(r.reg.row(id).tick_ms, hash::kWsSlowTickMs);
    EXPECT_EQ(r.reg.row(id).kind, ItemKind::Toggle);
    EXPECT_TRUE(r.reg.row(id).available());
    if (prev) EXPECT_EQ(id, prev + 1);
    prev = id;
  }
  EXPECT_EQ(r.reg.row(prev + 1).path.back(), "Movement");
}

TEST(SelfMenu, ProofRowsShareOneMask) {
  Rig r;
  AddSelfMenu(r.reg);
  const int bullet = r.Id("Bulletproof"), fire = r.Id("Fireproof");
  auto only = [&](Slots want) {
    const auto c = r.Calls();
    ASSERT_EQ(c.size(), 1u);
    EXPECT_EQ(c[0].hash, hash::SET_ENTITY_PROOFS);
    EXPECT_EQ(c[0].slots, want);
    r.game.calls.clear();
  };
  r.Toggle(bullet, true);
  only({0x11, 0x22, 1, 0});
  r.Toggle(fire, true);
  only({0x11, 0x22, 3, 0});
  r.Toggle(bullet, false);
  only({0x11, 0x22, 2, 0});
  r.Toggle(fire, false);
  only({0x11, 0x22, 0, 0});
}

TEST(SelfMenu, ProofsReassertEverySecond) {
  Rig r;
  AddSelfMenu(r.reg);
  r.Toggle(r.Id("Explosion-proof"), true);
  r.game.calls.clear();
  r.reg.Tick(1000);
  auto c = r.Calls();
  ASSERT_EQ(c.size(), 1u);
  EXPECT_EQ(c[0].hash, hash::SET_ENTITY_PROOFS);
  EXPECT_EQ(c[0].slots, (Slots{0x11, 0x22, 4, 0}));
  r.game.calls.clear();
  r.reg.Tick(1500);
  EXPECT_TRUE(r.Calls().empty());
}

TEST(SelfMenu, StaggerProofBlocksAndGivesBack) {
  Rig r;
  AddSelfMenu(r.reg);
  const int id = r.Id("Stagger-proof");
  r.Toggle(id, true);
  auto c = r.Calls();
  ASSERT_EQ(c.size(), 2u);
  EXPECT_EQ(c[0].hash, hash::SET_RAGDOLL_BLOCKING_FLAGS);
  EXPECT_EQ(c[0].slots, (Slots{0x11, 0x22, 0x2F7F7}));
  EXPECT_EQ(c[1].hash, hash::SET_PED_CAN_RAGDOLL_FROM_PLAYER_IMPACT);
  EXPECT_EQ(c[1].slots, (Slots{0x11, 0x22, 0}));
  r.game.calls.clear();
  r.Toggle(id, false);
  c = r.Calls();
  ASSERT_EQ(c.size(), 2u);
  EXPECT_EQ(c[0].hash, hash::CLEAR_RAGDOLL_BLOCKING_FLAGS);
  EXPECT_EQ(c[0].slots, (Slots{0x11, 0x22, 0x2F7F7}));
  EXPECT_EQ(c[1].hash, hash::SET_PED_CAN_RAGDOLL_FROM_PLAYER_IMPACT);
  EXPECT_EQ(c[1].slots, (Slots{0x11, 0x22, 1}));
}

TEST(SelfMenu, NoFallDamageZeroesTheModifierAndScale) {
  Rig r;
  AddSelfMenu(r.reg);
  const int id = r.Id("No fall damage");
  r.Toggle(id, true);
  auto c = r.Calls();
  ASSERT_EQ(c.size(), 3u);
  EXPECT_EQ(c[0].hash, hash::GET_PLAYER_INDEX);
  EXPECT_EQ(c[1].hash, hash::SET_PLAYER_DEFENSE_TYPE_MODIFIER);
  EXPECT_EQ(c[1].slots, (Slots{0x7, 10, 0x00000000}));
  EXPECT_EQ(c[2].hash, hash::SET_PED_FALL_DAMAGE_SCALE);
  EXPECT_EQ(c[2].slots, (Slots{0x11, 0x22, 0xBF800000}));
  r.game.calls.clear();
  r.Toggle(id, false);
  c = r.Calls();
  ASSERT_EQ(c.size(), 3u);
  EXPECT_EQ(c[0].hash, hash::GET_PLAYER_INDEX);
  EXPECT_EQ(c[1].hash, hash::SET_PED_FALL_DAMAGE_SCALE);
  EXPECT_EQ(c[1].slots, (Slots{0x11, 0x22, 0x41700000}));
  EXPECT_EQ(c[2].hash, hash::SET_PLAYER_DEFENSE_TYPE_MODIFIER);
  EXPECT_EQ(c[2].slots, (Slots{0x7, 10, 0x3F800000}));
}

TEST(SelfMenu, FastHealthRegenSetsEightAndGivesBackOne) {
  Rig r;
  AddSelfMenu(r.reg);
  const int id = r.Id("Fast health regen");
  r.Toggle(id, true);
  auto c = r.Calls();
  ASSERT_EQ(c.size(), 2u);
  EXPECT_EQ(c[1].hash, hash::SET_PLAYER_HEALTH_RECHARGE_MULTIPLIER);
  EXPECT_EQ(c[1].slots, (Slots{0x7, 0x41000000}));
  r.game.calls.clear();
  r.Toggle(id, false);
  c = r.Calls();
  ASSERT_EQ(c.size(), 2u);
  EXPECT_EQ(c[1].hash, hash::SET_PLAYER_HEALTH_RECHARGE_MULTIPLIER);
  EXPECT_EQ(c[1].slots, (Slots{0x7, 0x3F800000}));
}

TEST(SelfMenu, Ws2OffValuesOnlyAfterThisSessionsOn) {
  for (const char* label : kWs2Labels) {
    SCOPED_TRACE(label);
    {  // loaded off from settings: nothing
      Rig r;
      AddSelfMenu(r.reg);
      r.Toggle(r.Id(label), false);
      EXPECT_TRUE(r.Calls().empty());
      r.reg.ResetAll();
      EXPECT_TRUE(r.Calls().empty());
    }
    Rig r;
    AddSelfMenu(r.reg);
    r.Toggle(r.Id(label), true);
    r.game.calls.clear();
    r.reg.ResetAll();
    EXPECT_FALSE(r.Calls().empty());
    size_t sets = 0;
    for (const Recorded& c : r.Calls())
      if (c.hash != hash::GET_PLAYER_INDEX) ++sets;
    EXPECT_GE(sets, 1u);
    EXPECT_LE(sets, 2u);
    r.game.calls.clear();
    r.reg.ResetAll();
    EXPECT_TRUE(r.Calls().empty());
  }
}

TEST(SelfMenu, Ws2RowsWithNoPlayerMakeNoCall) {
  Rig r;
  AddSelfMenu(r.reg);
  r.game.ped = {};
  for (const char* label : kWs2Labels) r.Toggle(r.Id(label), true);
  r.reg.Tick(1000);
  r.reg.ResetAll();
  EXPECT_TRUE(r.Calls().empty());
}

TEST(SelfMenu, GodModeSetsInvincibleReappliesAndRestores) {
  Rig r;
  AddSelfMenu(r.reg);
  const int id = r.Id("God mode");
  r.Toggle(id, true);
  auto calls = r.Calls();
  ASSERT_EQ(calls.size(), 1u);
  EXPECT_EQ(calls[0].hash, hash::SET_ENTITY_INVINCIBLE);
  EXPECT_EQ(calls[0].slots, (std::vector<uint64_t>{0x11, 0x22, 1}));
  EXPECT_TRUE(r.reg.IsTicking(id));
  r.game.calls.clear();
  r.reg.Tick(10);
  ASSERT_EQ(r.Calls().size(), 1u);
  EXPECT_EQ(r.Calls()[0].slots.back(), 1u);
  r.game.calls.clear();
  r.Toggle(id, false);
  calls = r.Calls();
  ASSERT_EQ(calls.size(), 1u);
  EXPECT_EQ(calls[0].slots, (std::vector<uint64_t>{0x11, 0x22, 0}));
  EXPECT_FALSE(r.reg.IsTicking(id));
}

TEST(SelfMenu, NoPlayerMeansNoCall) {
  Rig r;
  AddSelfMenu(r.reg);
  r.game.ped = {};
  r.Toggle(r.Id("God mode"), true);
  r.Run(r.Id("Full heal"));
  EXPECT_TRUE(r.Calls().empty());
}

TEST(SelfMenu, FullHealSetHealthAndSuicide) {
  Rig r;
  AddSelfMenu(r.reg);
  r.Run(r.Id("Full heal"));
  auto calls = r.Calls();
  ASSERT_EQ(calls.size(), 2u);
  EXPECT_EQ(calls[0].hash, hash::GET_PED_MAX_HEALTH);
  EXPECT_EQ(calls[1].hash, hash::SET_ENTITY_HEALTH);
  EXPECT_EQ(calls[1].slots, (std::vector<uint64_t>{0x11, 0x22, 200, 0, 0, 1, 1}));

  r.game.calls.clear();
  r.Slide(r.Id("Health (%)"), 25);  // a setting: no native
  EXPECT_TRUE(r.Calls().empty());
  r.Run(r.Id("Set health"));
  calls = r.Calls();
  ASSERT_EQ(calls.size(), 2u);
  EXPECT_EQ(calls[1].slots, (std::vector<uint64_t>{0x11, 0x22, 50, 0, 0, 1, 1}));

  r.game.calls.clear();
  r.Run(r.Id("Suicide"));
  calls = r.Calls();
  ASSERT_EQ(calls.size(), 1u);
  EXPECT_EQ(calls[0].slots, (std::vector<uint64_t>{0x11, 0x22, 0, 0, 0, 1, 1}));
}

TEST(SelfMenu, SetHealthUsesTheDefaultFiftyPercent) {
  Rig r;
  AddSelfMenu(r.reg);
  r.Run(r.Id("Set health"));
  EXPECT_EQ(r.Calls().back().slots[2], 100u);
}

TEST(SelfMenu, RefillArmourFillsTheWornZones) {
  Rig r;
  AddSelfMenu(r.reg);
  r.Run(r.Id("Refill armour"));
  std::vector<Recorded> sets;
  const auto calls = r.Calls();
  ASSERT_FALSE(calls.empty());
  EXPECT_EQ(calls[0].hash, hash::SET_ARMOUR_PROFILE);
  EXPECT_EQ(calls[0].slots, (std::vector<uint64_t>{0x11, 0x22, Joaat("standard_player_armour")}));
  for (const auto& c : calls)
    if (c.hash == hash::SET_ARMOUR_ZONE_HEALTH) sets.push_back(c);
  ASSERT_EQ(sets.size(), 2u);  // zones 1 and 0 have a max; the others report none
  EXPECT_EQ(sets[0].slots, (std::vector<uint64_t>{0x11, 0x22, F(100.0f), 1}));
  EXPECT_EQ(sets[1].slots, (std::vector<uint64_t>{0x11, 0x22, F(50.0f), 0}));
}

TEST(SelfMenu, InfiniteHealthRefillsOnlyWhenHurt) {
  Rig r;
  AddSelfMenu(r.reg);
  const int id = r.Id("Infinite health (ragdoll)");
  r.Toggle(id, true);
  r.game.calls.clear();
  r.reg.Tick(1);  // full health: read only
  for (const auto& c : r.Calls()) EXPECT_NE(c.hash, hash::SET_ENTITY_HEALTH);
  r.game.health = 120;
  r.reg.Tick(100000);
  EXPECT_EQ(r.Calls().back().hash, hash::SET_ENTITY_HEALTH);
  EXPECT_EQ(r.Calls().back().slots[2], 200u);
  r.game.calls.clear();
  r.game.health = 0;  // dead: not revived
  r.reg.Tick(200000);
  for (const auto& c : r.Calls()) EXPECT_NE(c.hash, hash::SET_ENTITY_HEALTH);
}

TEST(SelfMenu, NoRaggdollStaminaFocusFreezeIgnore) {
  Rig r;
  AddSelfMenu(r.reg);
  struct Case {
    const char* label;
    uint64_t hash;
    std::vector<uint64_t> on, off;
  };
  const std::vector<Case> cases = {
      {"No ragdoll", hash::SET_PED_CAN_RAGDOLL, {0x11, 0x22, 0}, {0x11, 0x22, 1}},
      {"Infinite stamina", hash::SET_PED_CONFIG_FLAG, {0x11, 0x22, 540, 1}, {0x11, 0x22, 540, 0}},
      {"Freeze position", hash::FREEZE_ENTITY_POSITION, {0x11, 0x22, 1}, {0x11, 0x22, 0}},
      {"Everyone ignores you", hash::SET_EVERYONE_IGNORE_PLAYER, {0x11, 0x22, 1}, {0x11, 0x22, 0}},
  };
  for (const Case& c : cases) {
    r.game.calls.clear();
    const int id = r.Id(c.label);
    r.Toggle(id, true);
    ASSERT_EQ(r.Calls().size(), 1u) << c.label;
    EXPECT_EQ(r.Calls()[0].hash, c.hash) << c.label;
    EXPECT_EQ(r.Calls()[0].slots, c.on) << c.label;
    r.game.calls.clear();
    r.Toggle(id, false);
    ASSERT_EQ(r.Calls().size(), 1u) << c.label;
    EXPECT_EQ(r.Calls()[0].slots, c.off) << c.label;
  }
}

TEST(SelfMenu, InfiniteFocusFillsTheMeterEachTick) {
  Rig r;
  AddSelfMenu(r.reg);
  const int id = r.Id("Infinite focus");
  r.Toggle(id, true);
  r.game.calls.clear();
  r.reg.Tick(1);
  ASSERT_EQ(r.Calls().size(), 1u);
  EXPECT_EQ(r.Calls()[0].hash, hash::SET_SPECIAL_ABILITY_METER);
  EXPECT_EQ(r.Calls()[0].slots, (std::vector<uint64_t>{0x11, 0x22, 0, F(1.0f)}));
}

TEST(SelfMenu, SlowMotionScalesTimeAndRestores) {
  Rig r;
  AddSelfMenu(r.reg);
  const int id = r.Id("Slow motion");
  r.Pick(id, 2);
  ASSERT_EQ(r.Calls().size(), 1u);
  EXPECT_EQ(r.Calls()[0].hash, hash::SET_TIME_SCALE);
  EXPECT_EQ(r.Calls()[0].slots, (std::vector<uint64_t>{F(0.5f)}));
  r.game.calls.clear();
  r.reg.Tick(1);
  EXPECT_EQ(r.Calls()[0].slots, (std::vector<uint64_t>{F(0.5f)}));
  r.Pick(id, 1);
  EXPECT_EQ(r.Calls().back().slots, (std::vector<uint64_t>{F(0.75f)}));
  r.Pick(id, 3);  // Leonida's fourth option, 25%: the same native at 0.25
  EXPECT_EQ(r.Calls().back().hash, hash::SET_TIME_SCALE);
  EXPECT_EQ(r.Calls().back().slots, (std::vector<uint64_t>{F(0.25f)}));
  r.game.calls.clear();
  r.Pick(id, 0);
  ASSERT_EQ(r.Calls().size(), 1u);
  EXPECT_EQ(r.Calls()[0].slots, (std::vector<uint64_t>{F(1.0f)}));
  EXPECT_FALSE(r.reg.IsTicking(id));
}

TEST(SelfMenu, InvisibleUsesTheAlphaSliderAndResets) {
  Rig r;
  AddSelfMenu(r.reg);
  const int inv = r.Id("Invisible", "Stealth & invisibility"), alpha = r.Id("Invisible alpha (%)");
  r.Slide(alpha, 40);  // Invisible off: only remembered
  EXPECT_TRUE(r.Calls().empty());
  r.Toggle(inv, true);
  ASSERT_EQ(r.Calls().size(), 1u);
  EXPECT_EQ(r.Calls()[0].hash, hash::SET_ENTITY_ALPHA);
  EXPECT_EQ(r.Calls()[0].slots, (std::vector<uint64_t>{0x11, 0x22, 102, 0}));  // 40% of 255
  r.game.calls.clear();
  r.Slide(alpha, 0);
  EXPECT_EQ(r.Calls().back().slots, (std::vector<uint64_t>{0x11, 0x22, 0, 0}));
  r.game.calls.clear();
  r.Toggle(inv, false);
  ASSERT_EQ(r.Calls().size(), 1u);
  EXPECT_EQ(r.Calls()[0].hash, hash::RESET_ENTITY_ALPHA);
  EXPECT_EQ(r.Calls()[0].slots, (std::vector<uint64_t>{0x11, 0x22}));
}

// ---- NativeDB rows (docs/leonida-features.md Part F) ----

TEST(SelfMenu, CleanPlayerClearsBloodDirtAndWetness) {
  Rig r;
  AddSelfMenu(r.reg);
  const int id = r.Id("Clean player");
  ASSERT_TRUE(r.reg.row(id).available());
  r.Run(id);
  const auto calls = r.Calls();
  ASSERT_EQ(calls.size(), 3u);
  EXPECT_EQ(calls[0].hash, 0x5A5BA7E8701DD98Au);  // CLEAR_PED_BLOOD_DAMAGE
  EXPECT_EQ(calls[0].slots, (std::vector<uint64_t>{0x11, 0x22}));
  EXPECT_EQ(calls[1].hash, 0x597BAD5A9A7A26AAu);  // CLEAR_PED_ENV_DIRT
  EXPECT_EQ(calls[1].slots, (std::vector<uint64_t>{0x11, 0x22}));
  EXPECT_EQ(calls[2].hash, 0x255BC181638DF889u);  // CLEAR_PED_WETNESS
  EXPECT_EQ(calls[2].slots, (std::vector<uint64_t>{0x11, 0x22}));
  EXPECT_FALSE(r.reg.IsTicking(id));  // an action
}

TEST(SelfMenu, AutoCleanClearsBloodAndDirtWhileOn) {
  Rig r;
  AddSelfMenu(r.reg);
  const int id = r.Id("Auto-clean");
  ASSERT_TRUE(r.reg.row(id).available());
  EXPECT_EQ(r.reg.row(id).config_key, "healthBodyAutoClean");
  r.reg.Tick(1);  // off: no tick, no call
  EXPECT_TRUE(r.Calls().empty());
  r.Toggle(id, true);
  EXPECT_TRUE(r.Calls().empty());  // the tick does the work
  EXPECT_TRUE(r.reg.IsTicking(id));
  r.reg.Tick(10);
  auto calls = r.Calls();
  ASSERT_EQ(calls.size(), 2u);
  EXPECT_EQ(calls[0].hash, 0x5A5BA7E8701DD98Au);  // CLEAR_PED_BLOOD_DAMAGE
  EXPECT_EQ(calls[0].slots, (std::vector<uint64_t>{0x11, 0x22}));
  EXPECT_EQ(calls[1].hash, 0x597BAD5A9A7A26AAu);  // CLEAR_PED_ENV_DIRT
  EXPECT_EQ(calls[1].slots, (std::vector<uint64_t>{0x11, 0x22}));
  r.game.calls.clear();
  r.reg.Tick(400);  // too soon
  EXPECT_TRUE(r.Calls().empty());
  r.reg.Tick(510);
  EXPECT_EQ(r.Calls().size(), 2u);
  r.game.calls.clear();
  r.Toggle(id, false);  // nothing to give back: cleaning is not undone
  EXPECT_TRUE(r.Calls().empty());
  EXPECT_FALSE(r.reg.IsTicking(id));
  r.reg.Tick(5000);
  EXPECT_TRUE(r.Calls().empty());
}

TEST(SelfMenu, AutoCleanStopsOnResetAll) {
  Rig r;
  AddSelfMenu(r.reg);
  const int id = r.Id("Auto-clean");
  r.Toggle(id, true);
  r.game.calls.clear();
  EXPECT_EQ(r.reg.ResetAll(), 1u);
  EXPECT_TRUE(r.Calls().empty());
  EXPECT_FALSE(r.reg.Value(id).on);
  EXPECT_FALSE(r.reg.IsTicking(id));
  r.reg.Tick(10000);
  EXPECT_TRUE(r.Calls().empty());
}

TEST(SelfMenu, CleanRowsWithNoPlayerMakeNoCall) {
  Rig r;
  AddSelfMenu(r.reg);
  r.game.ped = {};
  r.Run(r.Id("Clean player"));
  r.Toggle(r.Id("Auto-clean"), true);
  r.reg.Tick(10);
  EXPECT_TRUE(r.Calls().empty());
}

// Task 2b: rows enabled with Leonida's call arguments (docs/leonida-features.md Part G).

TEST(SelfMenu, InfiniteBreathSetsLeonidasUnderwaterTimes) {
  Rig r;
  AddSelfMenu(r.reg);
  const int id = r.Id("Infinite breath");
  ASSERT_TRUE(r.reg.row(id).available());
  EXPECT_EQ(r.reg.row(id).config_key, "infiniteBreath");
  r.reg.Tick(1);  // off: no tick, no call
  EXPECT_TRUE(r.Calls().empty());
  r.Toggle(id, true);
  auto calls = r.Calls();
  ASSERT_EQ(calls.size(), 1u);
  EXPECT_EQ(calls[0].hash, 0xD7261ADD945BD73Au);  // SET_PED_MAX_TIME_UNDERWATER
  EXPECT_EQ(calls[0].slots, (std::vector<uint64_t>{0x11, 0x22, 0x47c35000}));  // 100000.0f
  EXPECT_TRUE(r.reg.IsTicking(id));
  r.game.calls.clear();
  r.reg.Tick(10);  // re-applied, so it follows a new ped
  calls = r.Calls();
  ASSERT_EQ(calls.size(), 1u);
  EXPECT_EQ(calls[0].hash, 0xD7261ADD945BD73Au);
  EXPECT_EQ(calls[0].slots, (std::vector<uint64_t>{0x11, 0x22, 0x47c35000}));
  r.game.calls.clear();
  r.Toggle(id, false);
  calls = r.Calls();
  ASSERT_EQ(calls.size(), 1u);
  EXPECT_EQ(calls[0].hash, 0xD7261ADD945BD73Au);
  EXPECT_EQ(calls[0].slots, (std::vector<uint64_t>{0x11, 0x22, 0xbf800000}));  // -1.0f
  EXPECT_FALSE(r.reg.IsTicking(id));
  r.game.calls.clear();
  r.reg.Tick(100000);
  EXPECT_TRUE(r.Calls().empty());
}

TEST(SelfMenu, InfiniteBreathIsGivenBackOnResetAll) {
  Rig r;
  AddSelfMenu(r.reg);
  const int id = r.Id("Infinite breath");
  r.Toggle(id, true);
  r.game.calls.clear();
  EXPECT_EQ(r.reg.ResetAll(), 1u);
  const auto calls = r.Calls();
  ASSERT_EQ(calls.size(), 1u);
  EXPECT_EQ(calls[0].hash, 0xD7261ADD945BD73Au);  // SET_PED_MAX_TIME_UNDERWATER
  EXPECT_EQ(calls[0].slots, (std::vector<uint64_t>{0x11, 0x22, 0xbf800000}));  // -1.0f
  EXPECT_FALSE(r.reg.Value(id).on);
  EXPECT_FALSE(r.reg.IsTicking(id));
}

TEST(SelfMenu, ClearBloodClearsOnlyBloodDamage) {
  Rig r;
  AddSelfMenu(r.reg);
  const int id = r.Id("Clear blood");
  ASSERT_TRUE(r.reg.row(id).available());
  r.Run(id);
  const auto calls = r.Calls();
  ASSERT_EQ(calls.size(), 1u);
  EXPECT_EQ(calls[0].hash, 0x5A5BA7E8701DD98Au);  // CLEAR_PED_BLOOD_DAMAGE
  EXPECT_EQ(calls[0].slots, (std::vector<uint64_t>{0x11, 0x22}));
  EXPECT_FALSE(r.reg.IsTicking(id));  // an action
}

TEST(SelfMenu, WetClothesSetsLeonidasHeightPerOption) {
  Rig r;
  AddSelfMenu(r.reg);
  const int id = r.Id("Wet clothes up to (% of body)");
  ASSERT_TRUE(r.reg.row(id).available());
  EXPECT_EQ(r.reg.row(id).config_key, "healthBodyWetClothesUpTo");
  r.reg.Tick(1);  // "Off": no tick, no call
  EXPECT_TRUE(r.Calls().empty());
  // Options 25 / 50 / 75 / 100 (numbers 1-4): height = option number * 0.4975f, in float as Leonida computes it.
  const uint64_t heights[] = {0, 0x3efeb852, 0x3f7eb852, 0x3fbf0a3e, 0x3ffeb852};
  for (size_t i = 1; i <= 4; ++i) {
    r.game.calls.clear();
    r.Pick(id, i);
    const auto calls = r.Calls();
    ASSERT_EQ(calls.size(), 1u) << i;
    EXPECT_EQ(calls[0].hash, 0x2DA8E55FBB349BB8u) << i;  // SET_PED_WETNESS_HEIGHT
    EXPECT_EQ(calls[0].slots, (std::vector<uint64_t>{0x11, 0x22, heights[i]})) << i;
  }
  EXPECT_TRUE(r.reg.IsTicking(id));
  r.game.calls.clear();
  r.reg.Tick(5000);  // re-applied while not "Off"
  auto calls = r.Calls();
  ASSERT_EQ(calls.size(), 1u);
  EXPECT_EQ(calls[0].hash, 0x2DA8E55FBB349BB8u);
  EXPECT_EQ(calls[0].slots, (std::vector<uint64_t>{0x11, 0x22, heights[4]}));
  r.game.calls.clear();
  r.reg.Tick(5500);  // too soon
  EXPECT_TRUE(r.Calls().empty());
  r.reg.Tick(6000);
  EXPECT_EQ(r.Calls().size(), 1u);
  r.game.calls.clear();
  r.Pick(id, 0);  // "Off": dried
  calls = r.Calls();
  ASSERT_EQ(calls.size(), 1u);
  EXPECT_EQ(calls[0].hash, 0x255BC181638DF889u);  // CLEAR_PED_WETNESS
  EXPECT_EQ(calls[0].slots, (std::vector<uint64_t>{0x11, 0x22}));
  EXPECT_FALSE(r.reg.IsTicking(id));
  r.game.calls.clear();
  r.reg.Tick(100000);
  EXPECT_TRUE(r.Calls().empty());
}

TEST(SelfMenu, WetClothesIsDriedOnResetAll) {
  Rig r;
  AddSelfMenu(r.reg);
  const int id = r.Id("Wet clothes up to (% of body)");
  r.Pick(id, 2);
  r.game.calls.clear();
  EXPECT_EQ(r.reg.ResetAll(), 1u);
  const auto calls = r.Calls();
  ASSERT_EQ(calls.size(), 1u);
  EXPECT_EQ(calls[0].hash, 0x255BC181638DF889u);  // CLEAR_PED_WETNESS
  EXPECT_EQ(calls[0].slots, (std::vector<uint64_t>{0x11, 0x22}));
  EXPECT_EQ(r.reg.Value(id).index, 0u);
  EXPECT_FALSE(r.reg.IsTicking(id));
}

TEST(SelfMenu, LeonidaArgumentRowsWithNoPlayerMakeNoCall) {
  Rig r;
  AddSelfMenu(r.reg);
  r.game.ped = {};
  const int breath = r.Id("Infinite breath"), wet = r.Id("Wet clothes up to (% of body)");
  r.Toggle(breath, true);
  r.Run(r.Id("Clear blood"));
  r.Pick(wet, 3);
  r.reg.Tick(10);
  r.reg.Tick(100000);
  r.Toggle(breath, false);
  r.Pick(wet, 0);
  EXPECT_TRUE(r.Calls().empty());
}

// Task 3 carried fix (M4): Leonida sends Infinite breath's -1.0f only to a ped it set (flag var 0x14ea30) and Wet
// clothes' "Off" call only when the value changes to 0 (var 0x1843a8); the port sends each Off value only after this
// session applied the row.

TEST(SelfMenu, OffRowsLoadedFromSettingsMakeNoCall) {
  Rig r;
  AddSelfMenu(r.reg);
  const int breath = r.Id("Infinite breath"), wet = r.Id("Wet clothes up to (% of body)");
  Change c;
  c.id = breath;
  c.kind = ItemKind::Toggle;
  c.on = false;
  r.reg.ApplyFromFile(c);
  c = Change{};
  c.id = wet;
  c.kind = ItemKind::List;
  c.index = 0;
  r.reg.ApplyFromFile(c);
  r.Pump();
  EXPECT_TRUE(r.Calls().empty());  // a player wet from swimming stays wet
}

TEST(SelfMenu, OffValuesAreSentOncePerApply) {
  Rig r;
  AddSelfMenu(r.reg);
  const int breath = r.Id("Infinite breath"), wet = r.Id("Wet clothes up to (% of body)");
  r.Toggle(breath, true);
  r.Pick(wet, 1);
  r.game.calls.clear();
  r.Toggle(breath, false);  // on -> off: exactly the Off call
  r.Pick(wet, 0);
  auto calls = r.Calls();
  ASSERT_EQ(calls.size(), 2u);
  EXPECT_EQ(calls[0].hash, 0xD7261ADD945BD73Au);  // SET_PED_MAX_TIME_UNDERWATER
  EXPECT_EQ(calls[0].slots, (std::vector<uint64_t>{0x11, 0x22, 0xbf800000}));  // -1.0f
  EXPECT_EQ(calls[1].hash, 0x255BC181638DF889u);  // CLEAR_PED_WETNESS
  EXPECT_EQ(calls[1].slots, (std::vector<uint64_t>{0x11, 0x22}));
  r.game.calls.clear();
  r.Toggle(breath, false);  // off again: nothing left to give back
  r.Pick(wet, 0);
  EXPECT_TRUE(r.Calls().empty());
}

TEST(SelfMenu, ResetAllGivesBackOnlyWhatThisSessionApplied) {
  Rig r;
  AddSelfMenu(r.reg);
  const int breath = r.Id("Infinite breath"), wet = r.Id("Wet clothes up to (% of body)");
  EXPECT_EQ(r.reg.ResetAll(), 0u);  // never applied: nothing
  EXPECT_TRUE(r.Calls().empty());
  // Switched on with no player: nothing was sent, so the reset with a player back sends nothing either.
  const EntityHandle ped = r.game.ped;
  r.game.ped = {};
  r.Toggle(breath, true);
  r.Pick(wet, 2);
  r.game.ped = ped;
  r.reg.ResetAll();
  EXPECT_TRUE(r.Calls().empty());
  // Applied, then reset: each Off value once, and a second reset sends nothing.
  r.Toggle(breath, true);
  r.Pick(wet, 2);
  r.game.calls.clear();
  r.reg.ResetAll();
  auto calls = r.Calls();
  ASSERT_EQ(calls.size(), 2u);
  EXPECT_EQ(calls[0].hash, 0xD7261ADD945BD73Au);
  EXPECT_EQ(calls[0].slots, (std::vector<uint64_t>{0x11, 0x22, 0xbf800000}));
  EXPECT_EQ(calls[1].hash, 0x255BC181638DF889u);
  EXPECT_EQ(calls[1].slots, (std::vector<uint64_t>{0x11, 0x22}));
  r.game.calls.clear();
  r.reg.ResetAll();
  EXPECT_TRUE(r.Calls().empty());
}

TEST(SelfMenu, ATickThatAppliedTheRowLetsOffGiveItBack) {
  Rig r;
  AddSelfMenu(r.reg);
  const int breath = r.Id("Infinite breath"), wet = r.Id("Wet clothes up to (% of body)");
  const EntityHandle ped = r.game.ped;
  r.game.ped = {};
  r.Toggle(breath, true);  // no player yet: the tick applies it later
  r.Pick(wet, 1);
  r.game.ped = ped;
  r.reg.Tick(10);
  r.game.calls.clear();
  r.Toggle(breath, false);
  r.Pick(wet, 0);
  const auto calls = r.Calls();
  ASSERT_EQ(calls.size(), 2u);
  EXPECT_EQ(calls[0].slots, (std::vector<uint64_t>{0x11, 0x22, 0xbf800000}));
  EXPECT_EQ(calls[1].hash, 0x255BC181638DF889u);
}

TEST(SelfMenu, UnavailableRowsCarryTheirReason) {
  Rig r;
  AddSelfMenu(r.reg);
  for (const char* label : {"First person (on foot)", "Lock sweat", "Sweat (%)", "Super jump", "Hulk: god, jump, punch",
                            "Burn mode (fire-proof)", "Possess nearest ped"}) {
    const RowSpec& s = r.reg.row(r.Id(label));
    EXPECT_FALSE(s.available()) << label;
    EXPECT_FALSE(s.apply) << label;
  }
}

// ---- Phase 2 (ws2): No clip (from worldsmith by worldsmithh, toggles.rs fly / land) ----

namespace {
const char* const kNoClip = "No clip (L1/R1 down/up, L3 fast)";

FlyInput Forward() {
  FlyInput in;
  in.fwd = 1;
  return in;
}

// The no clip calls only, in order (the reads in between are left out).
std::vector<Recorded> NoClipCalls(const Rig& r) {
  std::vector<Recorded> out;
  for (const auto& c : r.Calls()) {
    if (c.hash == hash::FREEZE_ENTITY_POSITION || c.hash == hash::SET_ENTITY_COLLISION ||
        c.hash == hash::GET_GAMEPLAY_CAM_ROT || c.hash == hash::SET_ENTITY_HEADING ||
        c.hash == hash::SET_ENTITY_COORDS_NO_OFFSET || c.hash == hash::SET_VEHICLE_ON_GROUND_PROPERLY)
      out.push_back(c);
  }
  return out;
}

std::vector<Recorded> Moves(const Rig& r) {
  std::vector<Recorded> out;
  for (const auto& c : r.Calls())
    if (c.hash == hash::SET_ENTITY_COORDS_NO_OFFSET) out.push_back(c);
  return out;
}

uint64_t XY(float x, float y) { return F(x) | (F(y) << 32); }
float Lo(uint64_t slot) { return std::bit_cast<float>(uint32_t(slot)); }
float Hi(uint64_t slot) { return std::bit_cast<float>(uint32_t(slot >> 32)); }
}  // namespace

TEST(SelfMenu, NoClipHoldsTurnsAndFlies) {
  Rig r;
  AddSelfMenu(r.reg);
  r.game.coords = {1, 2, 3};
  r.game.timer = 1000;
  PublishFlyInput(Forward());
  r.Toggle(r.Id(kNoClip), true);
  r.game.calls.clear();
  r.reg.Tick(1);
  auto calls = NoClipCalls(r);
  ASSERT_EQ(calls.size(), 4u);  // no move: dt is 0 on the first sample
  EXPECT_EQ(calls[0].hash, hash::FREEZE_ENTITY_POSITION);
  EXPECT_EQ(calls[0].slots, (Slots{0x11, 0x22, 1}));
  EXPECT_EQ(calls[1].hash, hash::SET_ENTITY_COLLISION);
  EXPECT_EQ(calls[1].slots, (Slots{0x11, 0x22, 0, 0, 0}));
  EXPECT_EQ(calls[2].hash, hash::GET_GAMEPLAY_CAM_ROT);
  EXPECT_EQ(calls[2].slots, (Slots{2}));
  EXPECT_EQ(calls[3].hash, hash::SET_ENTITY_HEADING);
  EXPECT_EQ(calls[3].slots, (Slots{0x11, 0x22, 0}));

  r.game.timer = 1100;
  r.game.calls.clear();
  r.reg.Tick(2);
  const auto moves = Moves(r);
  ASSERT_EQ(moves.size(), 1u);
  EXPECT_EQ(moves[0].slots, (Slots{0x11, 0x22, XY(1, 3.2f), F(3), 0, 1, 1, 0xBF800000}));
  PublishFlyInput({});
}

TEST(SelfMenu, NoClipSpeedListPicksTheMps) {
  Rig r;
  AddSelfMenu(r.reg);
  r.game.coords = {1, 2, 3};
  r.game.timer = 1000;
  PublishFlyInput(Forward());
  r.Pick(r.Id("No clip speed"), 4);
  r.Toggle(r.Id(kNoClip), true);
  r.reg.Tick(1);
  r.game.timer = 1100;
  r.game.calls.clear();
  r.reg.Tick(2);
  const auto moves = Moves(r);
  ASSERT_EQ(moves.size(), 1u);
  EXPECT_NEAR(Hi(moves[0].slots[2]) - 2.0f, 9.0f, 1e-5);
  EXPECT_NEAR(Lo(moves[0].slots[2]), 1.0f, 1e-5);
  PublishFlyInput({});
}

TEST(SelfMenu, NoClipMenuOpenOnlyHolds) {
  Rig r;
  AddSelfMenu(r.reg);
  r.game.coords = {1, 2, 3};
  r.game.timer = 1000;
  PublishFlyInput({});  // what the input layer publishes while the menu is open
  r.Toggle(r.Id(kNoClip), true);
  r.game.calls.clear();
  r.reg.Tick(1);
  r.game.timer = 1100;
  r.reg.Tick(2);
  EXPECT_TRUE(Moves(r).empty());
  size_t holds = 0;
  for (const auto& c : r.Calls())
    if (c.hash == hash::FREEZE_ENTITY_POSITION && c.slots == Slots{0x11, 0x22, 1}) ++holds;
  EXPECT_EQ(holds, 2u);
}

TEST(SelfMenu, NoClipResetAllLands) {
  Rig r;
  AddSelfMenu(r.reg);
  r.game.coords = {1, 2, 3};
  r.game.timer = 1000;
  PublishFlyInput({});
  r.Toggle(r.Id(kNoClip), true);
  r.reg.Tick(1);
  r.game.ground_z = 10.0f;
  r.game.model_min_z = -1.0f;
  r.game.calls.clear();
  EXPECT_EQ(r.reg.ResetAll(), 1u);  // No clip only: the speed list is a setting
  const auto calls = NoClipCalls(r);
  ASSERT_EQ(calls.size(), 3u);  // no SET_VEHICLE_ON_GROUND_PROPERLY for a ped
  EXPECT_EQ(calls[0].hash, hash::FREEZE_ENTITY_POSITION);
  EXPECT_EQ(calls[0].slots, (Slots{0x11, 0x22, 0}));
  EXPECT_EQ(calls[1].hash, hash::SET_ENTITY_COLLISION);
  EXPECT_EQ(calls[1].slots, (Slots{0x11, 0x22, 1, 0, 0}));
  EXPECT_EQ(calls[2].hash, hash::SET_ENTITY_COORDS_NO_OFFSET);
  ASSERT_EQ(calls[2].slots.size(), 8u);
  EXPECT_EQ(calls[2].slots[2], XY(1, 2));
  EXPECT_NEAR(Lo(calls[2].slots[3]), 11.1f, 1e-5);
  EXPECT_EQ(calls[2].slots[7], 0xBF800000u);
  // The ground is probed from 1 m above the entity first (toggles.rs land).
  for (const auto& c : r.Calls()) {
    if (c.hash != hash::GET_GROUND_Z_AND_NORMAL) continue;
    EXPECT_NEAR(Lo(c.slots[1]), 4.0f, 1e-5);
    break;
  }
  r.game.calls.clear();
  EXPECT_EQ(r.reg.ResetAll(), 0u);  // landed once: nothing held any more
  EXPECT_TRUE(r.Calls().empty());
}

TEST(SelfMenu, NoClipPassesTheWholeModelKeyToTheDimensions) {
  Rig r;
  AddSelfMenu(r.reg);
  r.game.coords = {1, 2, 3};
  r.game.timer = 1000;
  r.game.model = 0x9132B1FA6B156C7Cull;
  PublishFlyInput({});
  r.Toggle(r.Id(kNoClip), true);
  r.reg.Tick(1);
  r.game.ground_z = 10.0f;
  r.game.model_min_z = -1.0f;
  r.game.calls.clear();
  r.reg.ResetAll();
  uint64_t seen = 0;
  for (const auto& c : r.Calls())
    if (c.hash == hash::GET_MODEL_DIMENSIONS) seen = c.slots[0];
  EXPECT_EQ(seen, 0x9132B1FA6B156C7Cull);
}

TEST(SelfMenu, NoClipWithNoGroundLetsGoWithoutMoving) {
  Rig r;
  AddSelfMenu(r.reg);
  r.game.coords = {1, 2, 3};
  PublishFlyInput({});
  r.Toggle(r.Id(kNoClip), true);
  r.reg.Tick(1);
  r.game.calls.clear();
  r.Toggle(r.Id(kNoClip), false);  // no ground hit: let go, not moved
  EXPECT_TRUE(Moves(r).empty());
  std::vector<float> probes;
  for (const auto& c : r.Calls())
    if (c.hash == hash::GET_GROUND_Z_AND_NORMAL) probes.push_back(Lo(c.slots[1]));
  EXPECT_EQ(probes, (std::vector<float>{4.0f, 1000.0f}));
}

TEST(SelfMenu, NoClipOffWithoutAHoldSendsNothing) {
  Rig r;
  AddSelfMenu(r.reg);
  const int id = r.Id(kNoClip);
  r.Toggle(id, true);
  r.Toggle(id, false);  // never ticked: nothing was held
  EXPECT_TRUE(r.Calls().empty());
  r.game.ped = {};
  r.Toggle(id, true);
  r.reg.Tick(1);  // no player: nothing held
  r.Toggle(id, false);
  EXPECT_TRUE(r.Calls().empty());
}

TEST(SelfMenu, NoClipLetsTheOldEntityGoWhenTheCarChanges) {
  Rig r;
  AddSelfMenu(r.reg);
  r.game.coords = {1, 2, 3};
  PublishFlyInput({});
  const int id = r.Id(kNoClip);
  r.Toggle(id, true);
  r.reg.Tick(1);
  r.game.vehicle = {0x33, 0x44};
  r.game.calls.clear();
  r.reg.Tick(2);
  auto calls = NoClipCalls(r);
  ASSERT_GE(calls.size(), 3u);
  EXPECT_EQ(calls[0].hash, hash::FREEZE_ENTITY_POSITION);
  EXPECT_EQ(calls[0].slots, (Slots{0x11, 0x22, 0}));
  EXPECT_EQ(calls[1].hash, hash::SET_ENTITY_COLLISION);
  EXPECT_EQ(calls[1].slots, (Slots{0x11, 0x22, 1, 0, 0}));
  EXPECT_EQ(calls[2].hash, hash::FREEZE_ENTITY_POSITION);
  EXPECT_EQ(calls[2].slots, (Slots{0x33, 0x44, 1}));

  r.game.ground_z = 10.0f;
  r.game.calls.clear();
  r.Toggle(id, false);
  calls = NoClipCalls(r);
  ASSERT_FALSE(calls.empty());
  EXPECT_EQ(calls[0].slots, (Slots{0x33, 0x44, 0}));
  EXPECT_EQ(calls.back().hash, hash::SET_VEHICLE_ON_GROUND_PROPERLY);
  EXPECT_EQ(calls.back().slots, (Slots{0x33, 0x44, 0, 0, 0}));
}

// ---- fix round 1: restore on unload ----

TEST(FeatureFramework, ResetAllSendsOffOnlyForRowsThatAreOn) {
  Rig r;
  std::vector<std::string> seen;
  auto add = [&](RowSpec s) {
    const std::string label = s.label;
    s.apply = [&seen, label](const RowValue& v) {
      seen.push_back(label + (v.on ? ":on" : ":off") + ":" + std::to_string(v.index));
    };
    s.tick = [] {};
    return r.reg.Add(std::move(s));
  };
  const int god = add(Toggle({"Self Menu"}, "God mode"));
  add(Toggle({"Self Menu"}, "No ragdoll"));  // never switched on
  RowSpec list;
  list.path = {"Self Menu", "Movement"};
  list.label = "Slow motion";
  list.kind = ItemKind::List;
  list.options = {"Off", "75%", "50%"};
  const int slow = add(std::move(list));
  RowSpec slider;
  slider.path = {"Self Menu"};
  slider.label = "Health (%)";
  slider.kind = ItemKind::Slider;
  const int hp = add(std::move(slider));
  RowSpec off = Toggle({"Self Menu"}, "Seatbelt");
  off.unavailable = "no native";
  r.reg.Add(std::move(off));

  r.Toggle(god, true);
  r.Pick(slow, 2);
  r.Slide(hp, 30);
  seen.clear();
  EXPECT_TRUE(r.reg.AnyTicking());
  EXPECT_EQ(r.reg.ResetAll(), 2u);
  EXPECT_EQ(seen, (std::vector<std::string>{"God mode:off:0", "Slow motion:off:0"}));
  EXPECT_FALSE(r.reg.Value(god).on);
  EXPECT_EQ(r.reg.Value(slow).index, 0u);
  EXPECT_FALSE(r.reg.IsTicking(god));
  EXPECT_FALSE(r.reg.AnyTicking());
  EXPECT_EQ(r.reg.Value(hp).value, 30);  // settings are not toggles: kept
  seen.clear();
  EXPECT_EQ(r.reg.ResetAll(), 0u);  // nothing on any more
  EXPECT_TRUE(seen.empty());
}

TEST(SelfMenu, ResetAllRestoresTheGame) {
  Rig r;
  AddSelfMenu(r.reg);
  r.Toggle(r.Id("God mode"), true);
  r.Pick(r.Id("Slow motion"), 1);
  r.game.calls.clear();
  r.reg.ResetAll();
  const auto calls = r.Calls();
  ASSERT_EQ(calls.size(), 2u);
  EXPECT_EQ(calls[0].hash, hash::SET_ENTITY_INVINCIBLE);
  EXPECT_EQ(calls[0].slots, (std::vector<uint64_t>{0x11, 0x22, 0}));
  EXPECT_EQ(calls[1].hash, hash::SET_TIME_SCALE);
  EXPECT_EQ(calls[1].slots, (std::vector<uint64_t>{F(1.0f)}));
}

TEST(SelfMenu, FreezePositionIsReappliedEveryTwoSeconds) {
  Rig r;
  AddSelfMenu(r.reg);
  const int id = r.Id("Freeze position");
  r.Toggle(id, true);
  r.game.calls.clear();
  r.reg.Tick(1);
  r.reg.Tick(1000);  // too soon
  r.reg.Tick(2001);
  const auto calls = r.Calls();
  ASSERT_EQ(calls.size(), 2u);
  EXPECT_EQ(calls[0].hash, hash::FREEZE_ENTITY_POSITION);
  EXPECT_EQ(calls[1].slots, (std::vector<uint64_t>{0x11, 0x22, 1}));
}

TEST(FeaturesUnload, ResetRunsOnlyThroughAPump) {
  ClearQueue();
  // No script thread pumping: the reset is skipped (never run off the script thread).
  EXPECT_FALSE(ResetFeaturesBeforeUnload(50));
  ClearQueue();
  // A pumping "script thread": the reset runs there and is reported.
  std::atomic<bool> stop{false};
  std::thread pump([&] {
    while (!stop.load()) {
      Pump();
      std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
  });
  EXPECT_TRUE(ResetFeaturesBeforeUnload(500));
  stop.store(true);
  pump.join();
}

// ---- Task 8b: the Weapon Menu ----

namespace {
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
constexpr std::string_view kNa = " (not available on PC yet)";
std::string Na(std::string s) { return s + std::string(kNa); }
}  // namespace

TEST(WeaponMenu, RowsAreLeonidasInLeonidasOrder) {
  Rig r;
  AddWeaponMenu(r.reg);
  ASSERT_EQ(r.reg.size(), 64u + 111u);  // Give weapon: Leonida's 111 weapons on 14 category pages
  for (size_t id = 1; id <= r.reg.size(); ++id) {
    const RowSpec& s = r.reg.row(int(id));
    EXPECT_EQ(s.path.front(), "Weapon Menu") << s.label;
    EXPECT_TRUE(s.available() == bool(s.apply)) << s.label;
  }
  Menu m = BuildMenu(r.reg);
  const Page& wp = SubPage(m, m.GetPage(0), "Weapon Menu");
  EXPECT_EQ(Labels(wp), (std::vector<std::string>{
                            "Give weapon", Na("All weapons & variants"), Na("Type weapon name"),
                            Na("Weapon Editor (held gun)"), "Inventory", "Aimbot", "Bullets", "Fun guns",
                            "Gun modes and aim", "Infinite ammo", "No reload", "Max ammo", Na("Refill clip"),
                            Na("Crosshair style")}));
  EXPECT_EQ(Labels(SubPage(m, wp, "Inventory")),
            (std::vector<std::string>{Na("Give all weapons"), Na("Put moved weapons back"),
                                      Na("Remove all weapons (reset owned)"), Na("Reset owned weapons"),
                                      Na("Carry every gun"), Na("Next carried gun"), Na("Save loadout"),
                                      Na("Restore loadout"), Na("Give parachute"), Na("Infinite parachutes")}));
  EXPECT_EQ(Labels(SubPage(m, wp, "Aimbot")),
            (std::vector<std::string>{Na("Aimbot (hold L2)"), Na("Silent aim"), Na("Silent aim mode"), Na("Aim at"),
                                      Na("Target animals"), Na("Target police"), Na("Target people in vehicles"),
                                      Na("No recoil"), Na("No sway")}));
  EXPECT_EQ(Labels(SubPage(m, wp, "Bullets")),
            (std::vector<std::string>{Na("Explosive bullets"), "Explosive ammo", Na("One shot kill"), Na("Rapid fire (hold R2)"),
                                      Na("No explosion effects"), Na("No explosion camera shake"),
                                      "Fire ammo (hit point burns)", Na("Bullet type")}));
  EXPECT_EQ(Labels(SubPage(m, wp, "Fun guns")),
            (std::vector<std::string>{Na("Teleport gun"), Na("Shoot vehicles"), Na("Gravity gun (hold R2)"),
                                      Na("Black hole"), Na("Black hole strength"), Na("Shoot peds"),
                                      Na("Shoot anywhere"), Na("Launch power"), Na("Grab reach (m)"),
                                      Na("Pull in / out (L1 / R1)"), Na("Super punch"), Na("Punch power"),
                                      Na("Explosive punch"), Na("One hit kill (melee)")}));
  EXPECT_EQ(Labels(SubPage(m, wp, "Gun modes and aim")),
            (std::vector<std::string>{
                Na("Airstrike gun (shoot > 10 m)"), Na("Tenfold bullets"), Na("Guided rocket"), Na("Gun mode"),
                Na("Objects: prop # (0 random)"), Na("Slow-mo aim"), Na("Night vision on aim (L2)"),
                Na("Invisible weapon"), Na("Triggerbot (aim)"), Na("Aim snap"), Na("Laser sight (L2)"),
                Na("Laser colour"), Na("Impact FX"), Na("Flamethrower (R2)"), Na("Firework muzzle")}));
}

TEST(WeaponMenu, SliderAndListShapesFollowLeonida) {
  Rig r;
  AddWeaponMenu(r.reg);
  auto opts = [&](std::string_view l) { return r.reg.row(r.Id(l)).options; };
  EXPECT_EQ(opts("Silent aim mode"), (std::vector<std::string>{"Normal", "Knock down"}));
  EXPECT_EQ(opts("Aim at"), (std::vector<std::string>{"Head", "Body"}));
  const auto expl = opts("Explosive bullets");
  ASSERT_EQ(expl.size(), 29u);
  EXPECT_EQ(expl.front(), "Off");
  EXPECT_EQ(expl[1], "Grenade");
  EXPECT_EQ(expl.back(), "Bird crap");
  EXPECT_EQ(opts("Bullet type"), (std::vector<std::string>{"Off", "Rocket", "Grenade", "Flare", "Stun", "Spear"}));
  EXPECT_EQ(opts("Shoot peds"), (std::vector<std::string>{"Off", "Person", "Dog", "Cat", "Pig", "Chicken", "Alligator",
                                                          "Flamingo", "Pelican", "Deer"}));
  EXPECT_EQ(opts("Gun mode"),
            (std::vector<std::string>{"Off", "Delete", "Force", "Revive", "Repair", "Info", "Grapple", "Paint",
                                      "Open doors", "Duplicate", "Objects", "Magnet", "Tether", "Speed (aim)"}));
  EXPECT_EQ(opts("Slow-mo aim"), (std::vector<std::string>{"Off", "While aiming", "While shooting"}));
  EXPECT_EQ(opts("Laser colour"),
            (std::vector<std::string>{"Red", "Green", "Blue", "White", "Yellow", "Pink", "Cyan", "Orange"}));
  EXPECT_EQ(opts("Impact FX"), (std::vector<std::string>{"Off", "Firework", "Flashbang", "RPG blast", "Sparks",
                                                         "Electric", "Embers", "Blood burst", "Glass", "Dust", "Sand",
                                                         "Water"}));
  EXPECT_EQ(opts("Crosshair style"),
            (std::vector<std::string>{"Game", "None", "Dot", "Simple", "Pistol", "Auto", "Shotgun", "Sniper",
                                      "Rocket launcher", "Grenade launcher", "Centre dot"}));
  struct S {
    const char* label;
    double min, max, step, init;
  };
  for (const S& s : {S{"Black hole strength", 1, 10, 1, 5}, S{"Launch power", 1, 20, 1, 4},
                     S{"Grab reach (m)", 20, 300, 10, 120}, S{"Punch power", 1, 10, 1, 3},
                     S{"Objects: prop # (0 random)", 0, 49, 1, 0}}) {
    const RowSpec& row = r.reg.row(r.Id(s.label));
    EXPECT_EQ(row.kind, ItemKind::Slider) << s.label;
    EXPECT_EQ(row.min, s.min) << s.label;
    EXPECT_EQ(row.max, s.max) << s.label;
    EXPECT_EQ(row.step, s.step) << s.label;
    EXPECT_EQ(row.init.value, s.init) << s.label;
  }
  EXPECT_EQ(r.reg.row(r.Id("Infinite ammo")).config_key, "infiniteAmmo");
  EXPECT_EQ(r.reg.row(r.Id("No reload")).config_key, "noReload");
  EXPECT_EQ(r.reg.row(r.Id("Fire ammo (hit point burns)")).config_key, "bulletsFireAmmo");
  EXPECT_EQ(r.reg.row(r.Id("Invisible weapon")).config_key, "gunModesAndAimInvisibleWeapon");
  EXPECT_EQ(r.reg.row(r.Id("Explosive bullets")).config_key, "bulletsExplosiveBullets");
  EXPECT_EQ(r.reg.row(r.Id("Explosive ammo")).config_key, "bulletsExplosiveAmmo");
}

TEST(WeaponMenu, InfiniteAmmoAndNoReloadShareTheClipNative) {
  Rig r;
  AddWeaponMenu(r.reg);
  const int ammo = r.Id("Infinite ammo");
  const int reload = r.Id("No reload");
  r.Toggle(ammo, true);
  auto calls = r.Calls();
  ASSERT_EQ(calls.size(), 2u);
  EXPECT_EQ(calls[0].hash, hash::SET_PED_INFINITE_AMMO_CLIP);
  EXPECT_EQ(calls[0].slots, (std::vector<uint64_t>{0x11, 0x22, 1}));
  EXPECT_EQ(calls[1].hash, hash::SET_PED_INFINITE_AMMO_ALL_WEAPONS);
  EXPECT_EQ(calls[1].slots, (std::vector<uint64_t>{0x11, 0x22, 1}));
  EXPECT_TRUE(r.reg.IsTicking(ammo));

  r.game.calls.clear();
  r.Toggle(reload, true);
  calls = r.Calls();
  ASSERT_EQ(calls.size(), 1u);
  EXPECT_EQ(calls[0].hash, hash::SET_PED_INFINITE_AMMO_CLIP);
  EXPECT_EQ(calls[0].slots, (std::vector<uint64_t>{0x11, 0x22, 1}));
  EXPECT_TRUE(r.reg.IsTicking(reload));

  // Infinite ammo off keeps the clip full while No reload is on.
  r.game.calls.clear();
  r.Toggle(ammo, false);
  calls = r.Calls();
  ASSERT_EQ(calls.size(), 2u);
  EXPECT_EQ(calls[0].slots, (std::vector<uint64_t>{0x11, 0x22, 1}));  // clip: No reload still on
  EXPECT_EQ(calls[1].slots, (std::vector<uint64_t>{0x11, 0x22, 0}));  // all weapons: off

  r.game.calls.clear();
  r.Toggle(reload, false);
  calls = r.Calls();
  ASSERT_EQ(calls.size(), 1u);
  EXPECT_EQ(calls[0].hash, hash::SET_PED_INFINITE_AMMO_CLIP);
  EXPECT_EQ(calls[0].slots, (std::vector<uint64_t>{0x11, 0x22, 0}));
  EXPECT_FALSE(r.reg.AnyTicking());
}

TEST(WeaponMenu, NoReloadIsReappliedEveryTwoSeconds) {
  Rig r;
  AddWeaponMenu(r.reg);
  r.Toggle(r.Id("No reload"), true);
  r.game.calls.clear();
  r.reg.Tick(1);
  r.reg.Tick(1000);  // too soon
  r.reg.Tick(2001);
  const auto calls = r.Calls();
  ASSERT_EQ(calls.size(), 2u);
  EXPECT_EQ(calls[1].hash, hash::SET_PED_INFINITE_AMMO_CLIP);
  EXPECT_EQ(calls[1].slots, (std::vector<uint64_t>{0x11, 0x22, 1}));
}

TEST(WeaponMenu, FireAmmoSetsTheCheatOnThePlayerAndRestores) {
  Rig r;
  AddWeaponMenu(r.reg);
  const int id = r.Id("Fire ammo (hit point burns)", "Bullets");
  r.Toggle(id, true);
  auto calls = r.Calls();
  ASSERT_EQ(calls.size(), 2u);
  EXPECT_EQ(calls[0].hash, hash::GET_PLAYER_INDEX);
  EXPECT_TRUE(calls[0].slots.empty());
  EXPECT_EQ(calls[1].hash, hash::SET_FIRE_AMMO);
  EXPECT_EQ(calls[1].slots, (std::vector<uint64_t>{0x7, 1}));
  EXPECT_TRUE(r.reg.IsTicking(id));
  r.game.calls.clear();
  r.reg.Tick(1);
  EXPECT_EQ(r.Calls().back().slots, (std::vector<uint64_t>{0x7, 1}));
  r.game.calls.clear();
  r.Toggle(id, false);
  calls = r.Calls();
  ASSERT_EQ(calls.size(), 2u);
  EXPECT_EQ(calls[1].hash, hash::SET_FIRE_AMMO);
  EXPECT_EQ(calls[1].slots, (std::vector<uint64_t>{0x7, 0}));
  EXPECT_FALSE(r.reg.IsTicking(id));
}

TEST(WeaponMenu, ExplosiveAmmoIsWorldsmithsToggle) {
  Rig r;
  AddWeaponMenu(r.reg);
  const int id = r.Id("Explosive ammo", "Bullets");
  r.Toggle(id, true);
  auto calls = r.Calls();
  ASSERT_EQ(calls.size(), 2u);
  EXPECT_EQ(calls[0].hash, hash::GET_PLAYER_INDEX);
  EXPECT_EQ(calls[1].hash, hash::SET_EXPLOSIVE_AMMO);
  EXPECT_EQ(calls[1].slots, (std::vector<uint64_t>{0x7, 1}));
  EXPECT_TRUE(r.reg.IsTicking(id));
  r.game.calls.clear();
  r.reg.Tick(1000);
  ASSERT_FALSE(r.Calls().empty());
  EXPECT_EQ(r.Calls().back().hash, hash::SET_EXPLOSIVE_AMMO);
  EXPECT_EQ(r.Calls().back().slots, (std::vector<uint64_t>{0x7, 1}));
  r.game.calls.clear();
  r.Toggle(id, false);
  calls = r.Calls();
  ASSERT_EQ(calls.size(), 2u);
  EXPECT_EQ(calls[1].hash, hash::SET_EXPLOSIVE_AMMO);
  EXPECT_EQ(calls[1].slots, (std::vector<uint64_t>{0x7, 0}));
  EXPECT_FALSE(r.reg.IsTicking(id));
}

TEST(WeaponMenu, ExplosiveAmmoLoadedOffSendsNothing) {
  Rig r;
  AddWeaponMenu(r.reg);
  const int id = r.Id("Explosive ammo", "Bullets");
  Change c;
  c.id = id;
  c.kind = ItemKind::Toggle;
  c.on = false;
  r.reg.ApplyFromFile(c);  // a saved false, applied at load
  r.Pump();
  r.reg.ResetAll();
  r.reg.Tick(1000);
  for (const auto& call : r.Calls()) EXPECT_NE(call.hash, hash::SET_EXPLOSIVE_AMMO);
}

TEST(WeaponMenu, ExplosiveAmmoOnThenOffSendsOneOffAndResetAllNone) {
  Rig r;
  AddWeaponMenu(r.reg);
  const int id = r.Id("Explosive ammo", "Bullets");
  r.Toggle(id, true);
  r.game.calls.clear();
  r.Toggle(id, false);
  size_t offs = 0;
  for (const auto& call : r.Calls())
    if (call.hash == hash::SET_EXPLOSIVE_AMMO) {
      ++offs;
      EXPECT_EQ(call.slots, (std::vector<uint64_t>{0x7, 0}));
    }
  EXPECT_EQ(offs, 1u);
  r.game.calls.clear();
  r.reg.ResetAll();
  r.Toggle(id, false);
  for (const auto& call : r.Calls()) EXPECT_NE(call.hash, hash::SET_EXPLOSIVE_AMMO);
}

TEST(WeaponMenu, MaxAmmoFillsEveryOwnedWeaponOfWorldsmithsList) {
  Rig r;
  AddWeaponMenu(r.reg);
  r.game.owned = {0x63900E61, 0x42A2194A};  // one of Worldsmith's set, one of its long guns
  r.Run(r.Id("Max ammo"));
  const auto calls = r.Calls();
  size_t asked = 0;
  std::vector<std::vector<uint64_t>> fills;
  std::vector<uint64_t> max_for;
  for (const auto& c : calls) {
    if (c.hash == hash::HAS_PED_GOT_WEAPON) {
      ++asked;
      ASSERT_EQ(c.slots.size(), 5u);
      EXPECT_EQ(c.slots[3], 0xffffffffu);
      EXPECT_EQ(c.slots[4], 0u);
    }
    if (c.hash == hash::GET_PED_AMMO_TYPE_FROM_WEAPON) EXPECT_EQ(c.slots.size(), 3u);
    if (c.hash == hash::GET_MAX_AMMO) {
      ASSERT_EQ(c.slots.size(), 4u);
      max_for.push_back(c.slots[3]);
    }
    if (c.hash == hash::SET_PED_AMMO_BY_TYPE) fills.push_back(c.slots);
  }
  EXPECT_EQ(asked, 20u);  // Worldsmith's 8 + its 14 long guns, 2 shared
  EXPECT_EQ(max_for, (std::vector<uint64_t>{0x63900E61, 0x42A2194A}));
  ASSERT_EQ(fills.size(), 2u);
  EXPECT_EQ(fills[0], (std::vector<uint64_t>{0x11, 0x22, 0xA770, 250, 0x4EB1D11A}));

  // No ammo type or no max: nothing is set.
  r.game.calls.clear();
  r.game.max_ammo = 0;
  r.Run(r.Id("Max ammo"));
  for (const auto& c : r.Calls()) EXPECT_NE(c.hash, hash::SET_PED_AMMO_BY_TYPE);
  r.game.calls.clear();
  r.game.max_ammo = 250;
  r.game.ammo_type = 0;
  r.Run(r.Id("Max ammo"));
  for (const auto& c : r.Calls()) EXPECT_NE(c.hash, hash::SET_PED_AMMO_BY_TYPE);
}

// Task 3: Give weapon is Leonida's category pages over its weapon table (src/features/weapon_table.h).
TEST(WeaponMenu, GiveWeaponHoldsLeonidasCategoriesAndWeapons) {
  Rig r;
  AddWeaponMenu(r.reg);
  Menu m = BuildMenu(r.reg);
  const Page& wp = SubPage(m, m.GetPage(0), "Weapon Menu");
  const Page& give = SubPage(m, wp, "Give weapon");
  EXPECT_EQ(Labels(give), (std::vector<std::string>{"Pistols", "Revolvers", "Submachine Guns", "Shotguns",
                                                    "Assault Rifles", "Tactical Rifles", "Sniper Rifles",
                                                    "Machine Guns", "Launchers", "Explosives", "Special", "Melee",
                                                    "Sports", "Equipment"}));
  // Without script tasks (this rig has none) every weapon row is greyed with the script-task reason.
  EXPECT_EQ(Labels(SubPage(m, give, "Pistols")),
            (std::vector<std::string>{Na("Duke 1922"), Na("Fairview Kalinga .50"), Na("Girardi ES18"),
                                      Na("Girardi ES9"), Na("Klose K17"), Na("Klose K17 MCD"), Na("Schlamm DRX"),
                                      Na("Scorpio Nipper .38")}));
  EXPECT_EQ(Labels(SubPage(m, give, "Revolvers")),
            (std::vector<std::string>{Na("Duke Mustang .357"), Na("Hawk & Little .38"), Na("Hawk & Little Morgan"),
                                      Na("Scorpio Akulus"), Na("Wortham WCR1")}));
  EXPECT_EQ(SubPage(m, give, "Melee").items.size(), 28u);
  EXPECT_EQ(SubPage(m, give, "Equipment").items.back().label, Na("Metal Detector"));
  size_t rows = 0;
  for (const Item& cat : give.items) rows += m.GetPage(cat.target).items.size();
  EXPECT_EQ(rows, 111u);
  const RowSpec& duke = r.reg.row(r.Id("Duke 1922", "Pistols"));
  EXPECT_EQ(duke.path, (std::vector<std::string>{"Weapon Menu", "Give weapon", "Pistols"}));
  EXPECT_EQ(duke.kind, ItemKind::Action);
  EXPECT_FALSE(duke.available());
  EXPECT_EQ(duke.unavailable, std::string(kNoScriptTask));
}

TEST(WeaponMenu, NoPlayerMeansNoCall) {
  Rig r;
  AddWeaponMenu(r.reg);
  r.game.ped = {};
  r.Toggle(r.Id("Infinite ammo"), true);
  r.Toggle(r.Id("No reload"), true);
  r.Run(r.Id("Max ammo"));
  EXPECT_TRUE(r.Calls().empty());
}

TEST(WeaponMenu, UnavailableRowsEnqueueNothing) {
  Rig r;
  AddWeaponMenu(r.reg);
  for (const char* label : {"All weapons & variants", "Type weapon name", "Give all weapons", "Invisible weapon",
                            "Aimbot (hold L2)",
                            "Silent aim", "Explosive bullets", "Refill clip", "Super punch", "Crosshair style"}) {
    const int id = r.Id(label);
    const RowSpec& s = r.reg.row(id);
    EXPECT_FALSE(s.available()) << label;
    EXPECT_FALSE(s.unavailable.empty()) << label;
    Change c;
    c.id = id;
    c.kind = s.kind;
    c.on = true;
    c.index = 1;
    r.reg.OnChange(c);
    EXPECT_TRUE(r.jobs.empty()) << label;
  }
}

TEST(WeaponMenu, ResetAllRestoresTheGame) {
  Rig r;
  AddWeaponMenu(r.reg);
  r.Toggle(r.Id("Infinite ammo"), true);
  r.Toggle(r.Id("No reload"), true);
  r.Toggle(r.Id("Fire ammo (hit point burns)"), true);
  r.game.calls.clear();
  EXPECT_EQ(r.reg.ResetAll(), 3u);
  EXPECT_FALSE(r.reg.AnyTicking());
  const auto calls = r.Calls();
  // The last clip call leaves the clip normal, all weapons normal, fire ammo off.
  uint64_t clip = 9, all = 9, fire = 9;
  for (const auto& c : calls) {
    if (c.hash == hash::SET_PED_INFINITE_AMMO_CLIP) clip = c.slots.back();
    if (c.hash == hash::SET_PED_INFINITE_AMMO_ALL_WEAPONS) all = c.slots.back();
    if (c.hash == hash::SET_FIRE_AMMO) fire = c.slots.back();
  }
  EXPECT_EQ(clip, 0u);
  EXPECT_EQ(all, 0u);
  EXPECT_EQ(fire, 0u);
}

TEST(WeaponMenu, TheProcessRegistryHasOneInfiniteAmmoOnTheWeaponPage) {
  const FeatureRegistry& reg = Features();
  const int id = reg.Find("Infinite ammo");
  ASSERT_NE(id, 0);
  EXPECT_EQ(reg.row(id).path, std::vector<std::string>{"Weapon Menu"});
  int n = 0;
  for (size_t i = 1; i <= reg.size(); ++i) n += reg.row(int(i)).label == "Infinite ammo";
  EXPECT_EQ(n, 1);
  EXPECT_NE(reg.Find("Fire ammo (hit point burns)", "Bullets"), 0);
  EXPECT_NE(reg.Find("Clear wanted level"), 0);
}

// ---- Task 8f1: Call<bool> reads the low byte (Worldsmith: r[0] & 0xff != 0) ----

TEST(FeatureFramework, CallBoolTestsOnlyTheLowByte) {
  uint64_t ret[detail::kRetSlots] = {};
  ret[0] = 0x100;  // a bool handler leaves garbage above al
  EXPECT_FALSE(detail::FromRet<bool>(ret));
  ret[0] = 0xdeadbeef00000000ull;
  EXPECT_FALSE(detail::FromRet<bool>(ret));
  ret[0] = 0xffffff01;
  EXPECT_TRUE(detail::FromRet<bool>(ret));
  ret[0] = 0x80;
  EXPECT_TRUE(detail::FromRet<bool>(ret));
}

namespace {
uint64_t g_bool_answer = 0;
bool BoolInvoker(uint64_t, NativeArgs&, uint64_t (&ret)[detail::kRetSlots]) noexcept {
  ret[0] = g_bool_answer;
  return true;
}
}  // namespace

TEST(FeatureFramework, CallBoolThroughTheInvokerTestsOnlyTheLowByte) {
  SetInvoker(&BoolInvoker);
  g_bool_answer = 0x7700;
  EXPECT_FALSE(Call<bool>(hash::DOES_ENTITY_EXIST, EntityHandle{1, 2}));
  g_bool_answer = 0x7701;
  EXPECT_TRUE(Call<bool>(hash::DOES_ENTITY_EXIST, EntityHandle{1, 2}));
  SetInvoker(nullptr);
}
