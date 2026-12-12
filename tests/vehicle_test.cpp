// SPDX-License-Identifier: GPL-3.0-or-later
// Task 8c: the Vehicle Menu rows and the one-at-a-time vehicle spawn, with a fake queue, a fake
// invoker and a fake spawn backend.
#include <gtest/gtest.h>

#include <algorithm>
#include <bit>
#include <format>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

#include "features.h"
#include "hashes.h"
#include "invoke.h"
#include "native_queue.h"
#include "natives.h"
#include "mod_shop.h"
#include "registry.h"
#include "script_task.h"
#include "spawn.h"
#include "vehicle.h"
#include "vehicle_catalog.h"
#include "vehicle_logic.h"

using namespace leonida;
using namespace leonida::features;

namespace {

struct Recorded {
  uint64_t hash;
  std::vector<uint64_t> slots;
};

constexpr EntityHandle kPed{0x11, 0x22};
constexpr EntityHandle kCar{0x33, 0x44};
constexpr EntityHandle kCar2{0x55, 0x66};

struct FakeGame {
  std::vector<Recorded> calls;
  EntityHandle ped = kPed;
  EntityHandle car = kCar;        // GET_VEHICLE_PED_IS_USING's answer (null: on foot)
  bool exists = true;             // DOES_ENTITY_EXIST's answer
  bool has_nitrous = false;
  uint64_t model = 0xB779A091;    // GET_ENTITY_MODEL's answer (the whole 64-bit key)
  Vector3 rotation{10, 170, 90};  // GET_ENTITY_ROTATION's answer
  Vector3 coords{1, 2, 3};        // GET_ENTITY_COORDS's answer
  std::optional<Vector3> waypoint;  // IS_WAYPOINT_ACTIVE / GET_WAYPOINT_COORDS
  std::optional<float> ground;      // GET_GROUND_Z_AND_NORMAL's hit (none: no hit)
  bool on_fire = false;             // IS_ENTITY_ON_FIRE's answer
  int32_t seat = -1;                // GET_SEAT_PED_IS_USING's answer (-1: the driver's seat)
  int32_t passengers = 3;           // GET_VEHICLE_MAX_NUMBER_OF_PASSENGERS's answer
  std::vector<uint32_t> taken;      // seats IS_VEHICLE_SEAT_FREE says are not free
  uint32_t lock_status = 1;         // GET_VEHICLE_DOOR_LOCK_STATUS's answer
  std::optional<Vector3> car_coords;  // GET_ENTITY_COORDS's answer for the car (none: coords, like any entity)
};
FakeGame* g_game = nullptr;

uint64_t F(float f) { return std::bit_cast<uint32_t>(f); }
uint64_t V(Vector3 v) { return F(v.x) | (F(v.y) << 32); }

bool FakeInvoker(uint64_t hash, NativeArgs& args, uint64_t (&ret)[detail::kRetSlots]) noexcept {
  g_game->calls.push_back({hash, std::vector<uint64_t>(args.slots(), args.slots() + args.count())});
  auto vec = [&](Vector3 v) {
    ret[0] = V(v);
    ret[1] = F(v.z);
  };
  if (hash == kPlayerPedId) {
    ret[0] = g_game->ped.lo;
    ret[1] = g_game->ped.hi;
  } else if (hash == hash::GET_VEHICLE_PED_IS_USING) {
    ret[0] = g_game->car.lo;
    ret[1] = g_game->car.hi;
  } else if (hash == hash::DOES_ENTITY_EXIST) {
    ret[0] = g_game->exists;
  } else if (hash == hash::HAS_NITROUS) {
    ret[0] = g_game->has_nitrous;
  } else if (hash == hash::GET_ENTITY_MODEL) {
    ret[0] = g_game->model;
  } else if (hash == hash::GET_ENTITY_ROTATION) {
    vec(g_game->rotation);
  } else if (hash == kGetEntityCoords) {
    vec(g_game->car_coords && args.slots()[0] == kCar.lo ? *g_game->car_coords : g_game->coords);
  } else if (hash == hash::IS_WAYPOINT_ACTIVE) {
    ret[0] = g_game->waypoint.has_value();
  } else if (hash == hash::GET_WAYPOINT_COORDS) {
    vec(g_game->waypoint.value_or(Vector3{}));
  } else if (hash == hash::GET_GROUND_Z_AND_NORMAL) {
    if (g_game->ground) *reinterpret_cast<uint64_t*>(args.slots()[2]) = F(*g_game->ground);
    ret[0] = g_game->ground.has_value();
  } else if (hash == hash::GET_VEHICLE_DOOR_LOCK_STATUS) {
    ret[0] = g_game->lock_status;
  } else if (hash == hash::IS_ENTITY_ON_FIRE) {
    ret[0] = g_game->on_fire;
  } else if (hash == hash::GET_SEAT_PED_IS_USING) {
    ret[0] = uint32_t(g_game->seat);  // an int return fills the low 32 bits
  } else if (hash == hash::GET_VEHICLE_MAX_NUMBER_OF_PASSENGERS) {
    ret[0] = uint32_t(g_game->passengers);
  } else if (hash == hash::IS_VEHICLE_SEAT_FREE) {
    const auto& t = g_game->taken;
    ret[0] = std::find(t.begin(), t.end(), uint32_t(args.slots()[2])) == t.end();
  }
  return true;
}

struct Rig {
  FakeGame game;
  GarageSlots garage;
  std::vector<std::function<void()>> jobs;
  FeatureRegistry reg{[this](std::function<void()> j) { jobs.push_back(std::move(j)); }};
  explicit Rig(bool add = true) {
    g_game = &game;
    SetInvoker(&FakeInvoker);
    if (add) AddVehicleMenu(reg, garage);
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
  // What the rows did to the game: every call except the lookups (player, car, entity exists).
  std::vector<Recorded> Acts() const {
    std::vector<Recorded> out;
    for (const auto& c : game.calls)
      if (c.hash != kPlayerPedId && c.hash != hash::GET_VEHICLE_PED_IS_USING && c.hash != hash::DOES_ENTITY_EXIST)
        out.push_back(c);
    return out;
  }
  int Id(std::string_view label, std::string_view page = {}) const {
    const int id = reg.Find(label, page);
    EXPECT_NE(id, 0) << label;
    return id;
  }
};

std::vector<uint64_t> Car(std::vector<uint64_t> rest, EntityHandle car = kCar) {
  rest.insert(rest.begin(), {car.lo, car.hi});
  return rest;
}

void ExpectActs(const std::vector<Recorded>& got, const std::vector<Recorded>& want, const char* what) {
  ASSERT_EQ(got.size(), want.size()) << what;
  for (size_t i = 0; i < want.size(); ++i) {
    EXPECT_EQ(got[i].hash, want[i].hash) << what << " call " << i;
    EXPECT_EQ(got[i].slots, want[i].slots) << what << " call " << i;
  }
}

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

}  // namespace

// ---- rows and shapes ----

TEST(VehicleMenu, RowsAreLeonidasInLeonidasOrder) {
  Rig r;
  // Every Vehicle Menu row of Part C, plus the PC port's Drift page (16 rows); Spawn Vehicle's placeholder became its
  // 327 vehicle rows (Task 7).
  ASSERT_EQ(r.reg.size(), 134u - 1u + 327u);
  for (size_t id = 1; id <= r.reg.size(); ++id) {
    const RowSpec& s = r.reg.row(int(id));
    EXPECT_EQ(s.path.front(), "Vehicle Menu") << s.label;
    if (s.kind == ItemKind::Info) {
      EXPECT_TRUE(bool(s.info)) << s.label;
      EXPECT_TRUE(s.available()) << s.label;
    } else {
      EXPECT_TRUE(s.available() == bool(s.apply)) << s.label;
    }
  }
  Menu m = BuildMenu(r.reg);
  const Page& vp = SubPage(m, m.GetPage(0), "Vehicle Menu");
  EXPECT_EQ(Labels(vp),
            (std::vector<std::string>{
                "Spawn Vehicle", Na("Spawn by name (type it)"), "Spawn Options Menu", "Paint", Na("Customize"),
                Na("Handling"), "Drift", "Stance & wheels", "Repair vehicle", "Auto-repair", Na("Repair car (doors, glass)"), Na("Fix engine"),
                "Refill fuel & charger", "Flip upright", "Wash", "God mode", Na("No visual damage"),
                Na("No contact (pass through cars)"), "Bulletproof tyres", "Infinite fuel", Na("Auto flip"),
                Na("Remove tracker (no police)"), Na("Remove trackers on nearby cars"), "Lock doors",
                "Nitro (fire with L3)", "Infinite nitro", "Boost now", Na("Jump (L3)"),
                Na("Flying car (R1 up, R1 twice glides down)"), Na("Flying top speed"),
                Na("No speed cap (over 335 mph)"), Na("R2 boost to (km/h, 0 = off)"), Na("Stick to ground"),
                Na("Drive in air"), Na("Lift car (m)"), Na("Drive on water"), Na("Speedometer"), "Extras",
                Na("Max performance"), Na("Max out nearby cars (chrome)"), Na("Max out look"), Na("All parts (modded)"),
                Na("Neon underglow"), "Dirt (%)", "Lights", "Open doors", "Door (0 = all)", Na("Door"),
                Na("All windows"), "Funny car", Na("Alarm"), Na("Make personal vehicle"), "Garage slot", "In this slot",
                "Save current car here", Na("Spawn saved car"), "Clear this slot", "Garage file", "Kill engine",
                "Empty fuel", Na("Burst tyres"), Na("Destroy body"), "Explode vehicle"}));
  EXPECT_EQ(Labels(SubPage(m, vp, "Spawn Options Menu")),
            (std::vector<std::string>{Na("Spawn inside"), Na("Aircraft spawn in the air"), Na("Delete previous spawn"),
                                      Na("Random style"), Na("Spawn customized"), Na("Delete last spawned")}));
  std::vector<std::string> classes;
  for (const auto& c : leonida_tables::kVehicleClasses) classes.push_back(VehicleClassLabel(c));
  ASSERT_EQ(classes.size(), 24u);
  EXPECT_EQ(Labels(SubPage(m, vp, "Spawn Vehicle")), classes);
  EXPECT_EQ(Labels(SubPage(m, vp, "Paint")),
            (std::vector<std::string>{Na("Colour"), Na("Finish"), Na("Rainbow paint"), Na("Rainbow speed"),
                                      Na("Paint types (pearl, flake)"), Na("Respray colours (by name)"),
                                      Na("Wraps & liveries (gold)"), Na("Body trim (gold, carbon)")}));
  std::vector<std::string> stance;
  for (const char* s : {"Ride height", "Camber", "Track width", "Rim size", "Wheel size", "Wheel width"})
    for (const char* side : {"", " front", " rear"}) stance.push_back(Na(std::string(s) + side));
  for (const char* s : {"Wheel design (Customize)", "Tail light tint (?)", "Headlight tint (?)", "Reset to stock"})
    stance.push_back(Na(s));
  EXPECT_EQ(Labels(SubPage(m, vp, "Stance & wheels")), stance);
  EXPECT_EQ(Labels(SubPage(m, vp, "Extras")),
            (std::vector<std::string>{
                "Freeze vehicle", "Car on fire", "Keep engine on", "Drift mode (low tyre grip)",
                Na("Instant stop (L2+X)"), Na("Car weapons (hold R3)"), Na("Hydraulics (L1 + stick)"),
                Na("Collision bomb"), Na("Trick (in a car, X runs it)"), Na("Speed limiter (my car)"),
                "Auto-drive to waypoint (driver)", Na("R1 stunt (hold R1)"), Na("Spin"), "Indicators",
                Na("Siren"), Na("Mute siren"), "See-through", "Next seat", Na("Shuffle seat (animated)"),
                Na("Carry nearest car"), Na("Last car: come to me"), Na("Clone last car (model)")}));
  EXPECT_EQ(Labels(SubPage(m, vp, "Funny car")),
            (std::vector<std::string>{Na("Disguise"), Na("Height (m)"), Na("Disguise my car")}));
}

TEST(VehicleMenu, SliderAndListShapesFollowLeonida) {
  Rig r;
  auto opts = [&](std::string_view l) { return r.reg.row(r.Id(l)).options; };
  using V = std::vector<std::string>;
  EXPECT_EQ(opts("Finish"), (V{"Gloss", "Metallic", "Matte", "Satin", "Matte metallic", "Satin metallic", "Chrome"}));
  const V tints{"Stock",      "None",  "Red",  "Smoked 30%", "Smoked 50%", "Smoked 70%", "Smoked 90%",
                "Blue",       "Cyan",  "Green", "Orange",    "Pink",       "Purple",     "Yellow"};
  EXPECT_EQ(opts("Tail light tint (?)"), tints);
  EXPECT_EQ(opts("Headlight tint (?)"), tints);
  EXPECT_EQ(opts("Speedometer"), (V{"Off", "km/h", "mph"}));
  EXPECT_EQ(opts("Car weapons (hold R3)"), (V{"Off", "MG", "Grenade", "Rocket", "Flare", "Bombs (aircraft)"}));
  EXPECT_EQ(opts("Trick (in a car, X runs it)"),
            (V{"Kickflip", "Backflip", "Bunny hop", "360 spin", "Launch", "Front flip", "Slingshot"}));
  EXPECT_EQ(opts("Speed limiter (my car)"), (V{"Off", "30 km/h", "50 km/h", "80 km/h", "120 km/h", "160 km/h"}));
  EXPECT_EQ(opts("R1 stunt (hold R1)"), (V{"Off", "Wheelie", "Stoppie", "Two wheels L", "Two wheels R"}));
  EXPECT_EQ(opts("Indicators"), (V{"Off", "Hazards", "Left", "Right"}));
  EXPECT_EQ(opts("See-through"), (V{"Off", "25 %", "50 %", "75 %", "90 %"}));
  EXPECT_EQ(opts("Carry nearest car"), (V{"Off", "Tow behind", "On my roof", "On the forks"}));
  EXPECT_EQ(opts("Max out look"), (V{"Chrome paint", "Chrome (shop)", "Chrome wrap", "Gold wrap"}));
  EXPECT_EQ(opts("Neon underglow"),
            (V{"Off", "Red", "Green", "Blue", "Pink", "Purple", "White", "Cyan", "Yellow", "Orange", "Rainbow"}));
  EXPECT_EQ(opts("Lights"), (V{"Auto", "Off", "On"}));
  EXPECT_EQ(r.reg.row(r.Id("Door", "Vehicle Menu")).options, (V{"Open", "Shut", "Break off"}));
  EXPECT_EQ(opts("All windows"), (V{"Roll down", "Roll up", "Smash", "Remove glass"}));
  EXPECT_EQ(opts("Disguise"), (V{"Bike ramp", "Bowling ramp", "Shipping container", "Giant tyre", "Hay bale",
                                 "Dumpster", "Sofa", "Piano", "Portable toilet", "Coffin", "Shopping cart", "Dinghy"}));
  struct S {
    const char* label;
    double min, max, step, init;
  };
  for (const S& s : {S{"Colour", 0, 140, 1, 20}, S{"Rainbow speed", 1, 10, 1, 3}, S{"Ride height", -30, 30, 1, 0},
                     S{"Ride height rear", -30, 30, 1, 0}, S{"Camber front", -10, 10, 1, 0},
                     S{"Track width", -8, 30, 1, 0}, S{"Rim size", -15, 20, 1, 0}, S{"Wheel size rear", -8, 15, 1, 0},
                     S{"Wheel width", -6, 10, 1, 0}, S{"Flying top speed", 50, 500, 25, 200},
                     S{"R2 boost to (km/h, 0 = off)", 0, 2000, 50, 0}, S{"Lift car (m)", 0, 100, 5, 0},
                     S{"Dirt (%)", 0, 100, 10, 0}, S{"Door (0 = all)", 0, 8, 1, 0}, S{"Height (m)", -100, 300, 10, 50},
                     S{"Garage slot", 1, 10, 1, 1}}) {
    const RowSpec& row = r.reg.row(r.Id(s.label));
    EXPECT_EQ(row.kind, ItemKind::Slider) << s.label;
    EXPECT_EQ(row.min, s.min) << s.label;
    EXPECT_EQ(row.max, s.max) << s.label;
    EXPECT_EQ(row.step, s.step) << s.label;
    EXPECT_EQ(row.init.value, s.init) << s.label;
  }
  EXPECT_EQ(r.reg.row(r.Id("God mode", "Vehicle Menu")).config_key, "vehicleGodMode");
  EXPECT_EQ(r.reg.row(r.Id("Bulletproof tyres")).config_key, "bulletproofTyres");
  EXPECT_EQ(r.reg.row(r.Id("Infinite fuel")).config_key, "infiniteFuel");
  EXPECT_EQ(r.reg.row(r.Id("Nitro (fire with L3)")).config_key, "vehicleNitro");
  EXPECT_EQ(r.reg.row(r.Id("Infinite nitro")).config_key, "vehicleInfiniteNitro");
  EXPECT_EQ(r.reg.row(r.Id("See-through")).config_key, "extrasSeeThrough");
  EXPECT_EQ(r.reg.row(r.Id("Lights")).config_key, "vehicleLights");
  EXPECT_EQ(r.reg.row(r.Id("Door (0 = all)")).config_key, "vehicleDoor");
  EXPECT_EQ(r.reg.row(r.Id("Car weapons (hold R3)")).config_key, "extrasCarWeapons");
  EXPECT_EQ(r.reg.row(r.Id("Spawn inside")).config_key, "spawnInside");
  EXPECT_EQ(r.reg.row(r.Id("Speedometer")).config_key, "speedometer");
}

// ---- ported rows ----

TEST(VehicleMenu, QuickFixesCallWorldsmithsNativesOnTheCarInUse) {
  Rig r;
  struct Case {
    const char* label;
    std::vector<Recorded> want;
  };
  const std::vector<Case> cases = {
      {"Repair vehicle", {{hash::SET_VEHICLE_FIXED, Car({})}, {hash::SET_VEHICLE_DIRT_LEVEL, Car({F(0)})}}},
      {"Refill fuel & charger", {{hash::SET_PETROL_LEVEL_FRACTION, Car({F(1)})}}},
      {"Flip upright",
       {{hash::GET_ENTITY_ROTATION, Car({2})},
        {hash::SET_ENTITY_ROTATION, Car({0, F(90), 2, 1})},
        {hash::SET_VEHICLE_ON_GROUND_PROPERLY, Car({0, 0, 0})}}},
      {"Wash",
       {{hash::RESET_ALL_VEHICLE_DIRT, Car({})},
        {hash::REMOVE_DECALS_FROM_VEHICLE, Car({})},
        {hash::SET_VEHICLE_DIRT_LEVEL, Car({F(0)})},
        {hash::SET_VEHICLE_MUD_LEVEL, Car({F(0)})},
        {hash::SET_INTERIOR_DIRT_LEVEL, Car({F(0)})},
        {hash::SET_VEHICLE_WET_LEVEL, Car({F(0)})}}},
      {"Boost now", {{hash::SET_VEHICLE_FORWARD_SPEED, Car({F(45), 0})}}},
      {"Kill engine", {{hash::SET_VEHICLE_ENGINE_ON, Car({0, 1, 1})}}},
      {"Empty fuel", {{hash::SET_PETROL_LEVEL_FRACTION, Car({F(0)})}}},
      {"Explode vehicle",
       {{kGetEntityCoords, Car({0})}, {hash::ADD_EXPLOSION, {V({1, 2, 3}), F(3), 55, F(10), 1, 0, F(1)}}}},
  };
  for (const Case& c : cases) {
    r.game.calls.clear();
    r.Run(r.Id(c.label));
    ExpectActs(r.Acts(), c.want, c.label);
    // The car is the one the player is using: GET_VEHICLE_PED_IS_USING (ped, 0).
    bool asked = false;
    for (const auto& call : r.game.calls)
      if (call.hash == hash::GET_VEHICLE_PED_IS_USING) {
        EXPECT_EQ(call.slots, (std::vector<uint64_t>{0x11, 0x22, 0})) << c.label;
        asked = true;
      }
    EXPECT_TRUE(asked) << c.label;
  }
}

TEST(VehicleMenu, OnFootOrNoPlayerMeansNoCarCall) {
  Rig r;
  r.game.car = {};
  r.game.exists = false;  // and no last car either
  for (const char* label : {"Repair vehicle", "Refill fuel & charger", "Flip upright", "Wash", "Boost now",
                            "Kill engine", "Empty fuel", "Explode vehicle", "Save current car here"})
    r.Run(r.Id(label));
  r.Toggle(r.Id("God mode", "Vehicle Menu"), true);
  r.Toggle(r.Id("Freeze vehicle"), true);
  r.Pick(r.Id("See-through"), 2);
  r.Slide(r.Id("Dirt (%)"), 50);
  // Task 4 (NativeDB): Car on fire, Keep engine on and Next seat act only on the car in use.
  r.Toggle(r.Id("Car on fire"), true);
  r.Toggle(r.Id("Keep engine on"), true);
  r.Run(r.Id("Next seat"));
  r.reg.Tick(5000);
  r.Toggle(r.Id("Car on fire"), false);
  r.Toggle(r.Id("Keep engine on"), false);
  EXPECT_TRUE(r.Acts().empty());
  r.game.ped = {};
  r.game.calls.clear();
  r.Run(r.Id("Repair vehicle"));
  r.Run(r.Id("Next seat"));
  for (const auto& c : r.game.calls) EXPECT_EQ(c.hash, kPlayerPedId);  // no player: nothing else
}

TEST(VehicleMenu, GodModeAndBulletproofTyresShareTheTyreNative) {
  Rig r;
  const int god = r.Id("God mode", "Vehicle Menu");
  const int tyres = r.Id("Bulletproof tyres");
  r.Toggle(god, true);
  ExpectActs(r.Acts(),
             {{hash::SET_ENTITY_INVINCIBLE, Car({1})},
              {hash::SET_VEHICLE_STRONG, Car({1})},
              {hash::SET_VEHICLE_TYRES_CAN_BURST, Car({0})}},
             "god on");
  EXPECT_TRUE(r.reg.IsTicking(god));
  r.game.calls.clear();
  r.Toggle(tyres, true);
  ExpectActs(r.Acts(), {{hash::SET_VEHICLE_TYRES_CAN_BURST, Car({0})}}, "tyres on");
  // God mode off keeps the tyres bulletproof while that row is on.
  r.game.calls.clear();
  r.Toggle(god, false);
  ExpectActs(r.Acts(),
             {{hash::SET_ENTITY_INVINCIBLE, Car({0})},
              {hash::SET_VEHICLE_STRONG, Car({0})},
              {hash::SET_VEHICLE_TYRES_CAN_BURST, Car({0})}},
             "god off");
  r.game.calls.clear();
  r.Toggle(tyres, false);
  ExpectActs(r.Acts(), {{hash::SET_VEHICLE_TYRES_CAN_BURST, Car({1})}}, "tyres off");
  EXPECT_FALSE(r.reg.AnyTicking());
}

TEST(VehicleMenu, GodModeFollowsTheCarAndRestoresTheOneItProtected) {
  Rig r;
  const int god = r.Id("God mode", "Vehicle Menu");
  r.Toggle(god, true);
  r.game.calls.clear();
  r.reg.Tick(1);
  r.reg.Tick(1000);  // too soon
  ExpectActs(r.Acts(),
             {{hash::SET_ENTITY_INVINCIBLE, Car({1})},
              {hash::SET_VEHICLE_STRONG, Car({1})},
              {hash::SET_VEHICLE_TYRES_CAN_BURST, Car({0})}},
             "re-applied every 2 s");
  // The player gets out: off restores the car God mode protected, if it still exists.
  r.game.car = {};
  r.game.calls.clear();
  r.Toggle(god, false);
  ExpectActs(r.Acts(),
             {{hash::SET_ENTITY_INVINCIBLE, Car({0})},
              {hash::SET_VEHICLE_STRONG, Car({0})},
              {hash::SET_VEHICLE_TYRES_CAN_BURST, Car({1})}},
             "off on foot");
}

// Fix round 1: a car the player leaves gets God mode, bulletproof tyres and forced lights undone when
// the tick takes over the new car, so Off / unload never leave an old car changed.
TEST(VehicleMenu, GodModeLetsTheOldCarGoOnACarSwitch) {
  Rig r;
  const int god = r.Id("God mode", "Vehicle Menu");
  r.Toggle(god, true);
  r.game.car = kCar2;
  r.game.calls.clear();
  r.reg.Tick(5000);
  ExpectActs(r.Acts(),
             {{hash::SET_ENTITY_INVINCIBLE, Car({0})},
              {hash::SET_VEHICLE_STRONG, Car({0})},
              {hash::SET_VEHICLE_TYRES_CAN_BURST, Car({1})},
              {hash::SET_ENTITY_INVINCIBLE, Car({1}, kCar2)},
              {hash::SET_VEHICLE_STRONG, Car({1}, kCar2)},
              {hash::SET_VEHICLE_TYRES_CAN_BURST, Car({0}, kCar2)}},
             "switch");
  r.game.calls.clear();
  r.Toggle(god, false);
  ExpectActs(r.Acts(),
             {{hash::SET_ENTITY_INVINCIBLE, Car({0}, kCar2)},
              {hash::SET_VEHICLE_STRONG, Car({0}, kCar2)},
              {hash::SET_VEHICLE_TYRES_CAN_BURST, Car({1}, kCar2)}},
             "off");
  // The old car is gone: nothing is sent to it.
  r.Toggle(god, true);
  r.game.car = kCar;
  r.game.exists = false;
  r.game.calls.clear();
  r.reg.Tick(10000);
  ExpectActs(r.Acts(),
             {{hash::SET_ENTITY_INVINCIBLE, Car({1})},
              {hash::SET_VEHICLE_STRONG, Car({1})},
              {hash::SET_VEHICLE_TYRES_CAN_BURST, Car({0})}},
             "old car gone");
}

TEST(VehicleMenu, BulletproofTyresLetTheOldCarGoOnACarSwitch) {
  Rig r;
  const int tyres = r.Id("Bulletproof tyres");
  r.Toggle(tyres, true);
  r.game.car = kCar2;
  r.game.calls.clear();
  r.reg.Tick(5000);
  ExpectActs(r.Acts(),
             {{hash::SET_VEHICLE_TYRES_CAN_BURST, Car({1})}, {hash::SET_VEHICLE_TYRES_CAN_BURST, Car({0}, kCar2)}},
             "switch");
  r.game.calls.clear();
  r.Toggle(tyres, false);
  ExpectActs(r.Acts(), {{hash::SET_VEHICLE_TYRES_CAN_BURST, Car({1}, kCar2)}}, "off");
}

TEST(VehicleMenu, GodModeAndTyresBothOnLeaveTheOldCarsTyresBurstable) {
  Rig r;
  r.Toggle(r.Id("God mode", "Vehicle Menu"), true);
  r.Toggle(r.Id("Bulletproof tyres"), true);
  r.game.car = kCar2;
  r.game.calls.clear();
  r.reg.Tick(5000);  // both rows take over kCar2 and let kCar go
  uint64_t old_tyres = 9, new_tyres = 9;
  for (const auto& c : r.Acts())
    if (c.hash == hash::SET_VEHICLE_TYRES_CAN_BURST) (c.slots[0] == kCar.lo ? old_tyres : new_tyres) = c.slots.back();
  EXPECT_EQ(old_tyres, 1u);
  EXPECT_EQ(new_tyres, 0u);
}

TEST(VehicleMenu, LightsLetTheOldCarGoOnACarSwitch) {
  Rig r;
  const int lights = r.Id("Lights");
  r.Pick(lights, 2);
  r.game.car = kCar2;
  r.game.calls.clear();
  r.reg.Tick(5000);
  ExpectActs(r.Acts(), {{hash::SET_VEHICLE_LIGHTS, Car({0})}, {hash::SET_VEHICLE_LIGHTS, Car({2}, kCar2)}}, "switch");
  // Auto on foot hands the lights of the car it forced back to the game.
  r.game.car = {};
  r.game.calls.clear();
  r.Pick(lights, 0);
  ExpectActs(r.Acts(), {{hash::SET_VEHICLE_LIGHTS, Car({0}, kCar2)}}, "auto on foot");
}

TEST(VehicleMenu, FreezeVehicleFollowsTheCarAndUnfreezesIt) {
  Rig r;
  const int id = r.Id("Freeze vehicle", "Extras");
  r.Toggle(id, true);
  ExpectActs(r.Acts(), {{hash::FREEZE_ENTITY_POSITION, Car({1})}}, "on");
  EXPECT_TRUE(r.reg.IsTicking(id));
  // Another car: the old one is let go, the new one frozen.
  r.game.car = kCar2;
  r.game.calls.clear();
  r.reg.Tick(5000);
  ExpectActs(r.Acts(), {{hash::FREEZE_ENTITY_POSITION, Car({0})}, {hash::FREEZE_ENTITY_POSITION, Car({1}, kCar2)}},
             "new car");
  // On foot: the frozen car stays frozen.
  r.game.car = {};
  r.game.calls.clear();
  r.reg.Tick(10000);
  ExpectActs(r.Acts(), {{hash::FREEZE_ENTITY_POSITION, Car({1}, kCar2)}}, "on foot");
  r.game.calls.clear();
  r.Toggle(id, false);
  ExpectActs(r.Acts(), {{hash::FREEZE_ENTITY_POSITION, Car({0}, kCar2)}}, "off");
  EXPECT_FALSE(r.reg.IsTicking(id));
}

TEST(VehicleMenu, FreezeAndExplodeUseTheLastCarOnFoot) {
  Rig r;
  r.Run(r.Id("Repair vehicle"));  // the player was seen in kCar
  r.game.car = {};
  r.game.calls.clear();
  r.Toggle(r.Id("Freeze vehicle"), true);
  ExpectActs(r.Acts(), {{hash::FREEZE_ENTITY_POSITION, Car({1})}}, "freeze last car");
  bool checked = false;
  for (const auto& c : r.game.calls)
    if (c.hash == hash::DOES_ENTITY_EXIST) {
      EXPECT_EQ(c.slots, Car({}));
      checked = true;
    }
  EXPECT_TRUE(checked);
  r.game.calls.clear();
  r.Run(r.Id("Explode vehicle"));
  ExpectActs(r.Acts(),
             {{kGetEntityCoords, Car({0})}, {hash::ADD_EXPLOSION, {V({1, 2, 3}), F(3), 55, F(10), 1, 0, F(1)}}},
             "explode last car");
  // The last car is gone: nothing.
  r.game.exists = false;
  r.game.calls.clear();
  r.Run(r.Id("Explode vehicle"));
  EXPECT_TRUE(r.Acts().empty());
}

TEST(VehicleMenu, FuelAndNitroAreKeptUp) {
  Rig r;
  const int fuel = r.Id("Infinite fuel");
  r.Toggle(fuel, true);
  ExpectActs(r.Acts(), {{hash::SET_PETROL_LEVEL_FRACTION, Car({F(1)})}}, "fuel on");
  r.game.calls.clear();
  r.reg.Tick(1);
  r.reg.Tick(500);  // too soon
  r.reg.Tick(1001);
  ExpectActs(r.Acts(),
             {{hash::SET_PETROL_LEVEL_FRACTION, Car({F(1)})}, {hash::SET_PETROL_LEVEL_FRACTION, Car({F(1)})}},
             "fuel every second");
  r.game.calls.clear();
  r.Toggle(fuel, false);
  EXPECT_TRUE(r.Acts().empty());  // nothing to restore
  EXPECT_FALSE(r.reg.AnyTicking());

  r.game.calls.clear();
  r.Toggle(r.Id("Nitro (fire with L3)"), true);
  ExpectActs(r.Acts(), {{hash::HAS_NITROUS, Car({})}, {hash::FIT_NITROUS, Car({0x587B20F4})}}, "nitro fitted");
  r.game.has_nitrous = true;
  r.game.calls.clear();
  r.Toggle(r.Id("Infinite nitro"), true);
  ExpectActs(r.Acts(), {{hash::HAS_NITROUS, Car({})}, {hash::SET_NITROUS_LEVEL, Car({F(1)})}}, "nitro full");
  EXPECT_EQ(r.reg.row(r.Id("Infinite nitro")).tick_ms, 100u);
  EXPECT_EQ(r.reg.row(r.Id("Nitro (fire with L3)")).tick_ms, 2000u);
}

TEST(VehicleMenu, SeeThroughLightsDirtAndDoors) {
  Rig r;
  const int see = r.Id("See-through");
  for (const auto& [i, alpha] : std::vector<std::pair<size_t, uint64_t>>{{1, 191}, {2, 127}, {3, 63}, {4, 25}}) {
    r.game.calls.clear();
    r.Pick(see, i);
    ExpectActs(r.Acts(), {{hash::SET_ENTITY_ALPHA, Car({alpha, 0})}}, "see-through");
  }
  r.game.calls.clear();
  r.Pick(see, 0);
  ExpectActs(r.Acts(), {{hash::RESET_ENTITY_ALPHA, Car({})}}, "see-through off");

  const int lights = r.Id("Lights");
  for (size_t i : {2u, 1u, 0u}) {
    r.game.calls.clear();
    r.Pick(lights, i);
    ExpectActs(r.Acts(), {{hash::SET_VEHICLE_LIGHTS, Car({i})}}, "lights");
  }

  r.game.calls.clear();
  r.Slide(r.Id("Dirt (%)"), 30);
  ExpectActs(r.Acts(), {{hash::SET_VEHICLE_DIRT_LEVEL, Car({F(0.3f)})}}, "dirt");

  const int open = r.Id("Open doors");
  r.game.calls.clear();
  r.Toggle(open, true);
  std::vector<Recorded> all;
  for (uint64_t d = 0; d < 6; ++d) all.push_back({hash::SET_VEHICLE_DOOR_OPEN, Car({d, 0, 0})});
  ExpectActs(r.Acts(), all, "all doors");
  r.game.calls.clear();
  r.Toggle(open, false);
  ExpectActs(r.Acts(), {{hash::SET_VEHICLE_DOORS_SHUT, Car({0})}}, "doors shut");
  r.Slide(r.Id("Door (0 = all)"), 3);
  r.game.calls.clear();
  r.Toggle(open, true);
  ExpectActs(r.Acts(), {{hash::SET_VEHICLE_DOOR_OPEN, Car({2, 0, 0})}}, "door 3");
}

TEST(VehicleMenu, GarageSlotsLiveInMemory) {
  Rig r;
  Menu m = BuildMenu(r.reg);
  const Page& vp = SubPage(m, m.GetPage(0), "Vehicle Menu");
  const Item* slot_text = nullptr;
  const Item* file_text = nullptr;
  for (const Item& it : vp.items) {
    if (it.label == "In this slot") slot_text = &it;
    if (it.label == "Garage file") file_text = &it;
  }
  ASSERT_TRUE(slot_text && file_text);
  EXPECT_EQ(slot_text->kind, ItemKind::Info);
  EXPECT_FALSE(slot_text->disabled);
  ASSERT_TRUE(bool(slot_text->text) && bool(file_text->text));
  EXPECT_EQ(slot_text->text(), "Empty");
  EXPECT_EQ(file_text->text(), kGarageFileText);

  r.Slide(r.Id("Garage slot"), 3);
  EXPECT_EQ(r.garage.Selected(), 3);
  r.game.calls.clear();
  r.Run(r.Id("Save current car here"));
  ExpectActs(r.Acts(), {{hash::GET_ENTITY_MODEL, Car({})}}, "save");
  EXPECT_EQ(r.garage.At(3), std::optional<uint64_t>(0xB779A091));
  EXPECT_EQ(slot_text->text(), "model 0x00000000B779A091");
  r.Slide(r.Id("Garage slot"), 4);
  EXPECT_EQ(slot_text->text(), "Empty");
  r.Slide(r.Id("Garage slot"), 3);
  r.Run(r.Id("Clear this slot"));
  EXPECT_FALSE(r.garage.At(3).has_value());
  EXPECT_EQ(slot_text->text(), "Empty");
  // No model (0): nothing is saved.
  r.game.model = 0;
  r.Run(r.Id("Save current car here"));
  EXPECT_FALSE(r.garage.At(3).has_value());
}

TEST(GarageSlots, SelectClampsAndLoadFillsASlot) {
  GarageSlots g;
  EXPECT_EQ(g.Selected(), 1);
  g.Select(0);
  EXPECT_EQ(g.Selected(), 1);
  g.Select(11);
  EXPECT_EQ(g.Selected(), 10);
  g.Load(10, 0x1234ABCDu);
  EXPECT_EQ(g.SlotText(), "model 0x000000001234ABCD");
  g.Load(42, 1u);  // out of range: ignored
  EXPECT_FALSE(g.At(42).has_value());
  EXPECT_FALSE(g.At(0).has_value());
}

TEST(GarageSlots, HoldSixtyFourBitKeysAndNameThem) {
  GarageSlots g;
  g.Save(0x9132B1FA6B156C7Cull);
  EXPECT_EQ(g.At(1), std::optional<uint64_t>(0x9132B1FA6B156C7Cull));
  EXPECT_EQ(g.SlotText(), "Emerus");
  g.Save(0x1);
  EXPECT_EQ(g.SlotText(), "model 0x0000000000000001");
}

TEST(VehicleMenu, SaveCurrentCarKeepsTheWholeKey) {
  Rig r;
  r.game.model = 0x9132B1FA6B156C7Cull;
  r.Run(r.Id("Save current car here"));
  EXPECT_EQ(r.garage.At(1), std::optional<uint64_t>(0x9132B1FA6B156C7Cull));
}

TEST(VehicleMenu, UnavailableRowsEnqueueNothing) {
  // The gate is shut here: kSpawnVehicleApproved is on, so build the menu as it was before the user's OK.
  Rig r(false);
  AddVehicleMenu(r.reg, r.garage, nullptr, nullptr, false);
  for (const char* label :
       {"Emerus", "Spawn by name (type it)", "Spawn inside", "Delete last spawned", "Spawn saved car",
        "Clone last car (model)", "Car weapons (hold R3)", "Speedometer", "Colour", "Ride height", "Burst tyres", "Make personal vehicle"}) {
    const int id = r.Id(label);
    const RowSpec& s = r.reg.row(id);
    EXPECT_FALSE(s.available()) << label;
    EXPECT_FALSE(s.unavailable.empty()) << label;
    Change c;
    c.id = id;
    c.kind = s.kind;
    c.on = true;
    c.index = 1;
    c.value = 1;
    r.reg.OnChange(c);
    EXPECT_TRUE(r.jobs.empty()) << label;
  }
  // With approved = false the spawn rows wait for the user's OK, and say so.
  EXPECT_EQ(r.reg.row(r.Id("Spawn saved car")).unavailable, std::string(kSpawnAwaitingApproval));
  EXPECT_EQ(r.reg.row(r.Id("Emerus")).unavailable, std::string(kSpawnAwaitingApproval));
  EXPECT_EQ(r.reg.row(r.Id("Spawn by name (type it)")).unavailable, "needs on-screen text entry (not ported yet)");
}

TEST(VehicleMenu, ResetAllRestoresTheGame) {
  Rig r;
  r.Toggle(r.Id("God mode", "Vehicle Menu"), true);
  r.Toggle(r.Id("Bulletproof tyres"), true);
  r.Toggle(r.Id("Infinite fuel"), true);
  r.Toggle(r.Id("Nitro (fire with L3)"), true);
  r.Toggle(r.Id("Infinite nitro"), true);
  r.Toggle(r.Id("Freeze vehicle"), true);
  r.Pick(r.Id("See-through"), 2);
  r.Pick(r.Id("Lights"), 2);
  r.Toggle(r.Id("Open doors"), true);
  r.game.calls.clear();
  EXPECT_EQ(r.reg.ResetAll(), 9u);
  EXPECT_FALSE(r.reg.AnyTicking());
  uint64_t invincible = 9, tyres = 9, frozen = 9, lights = 9;
  bool alpha_reset = false, shut = false;
  for (const auto& c : r.Acts()) {
    if (c.hash == hash::SET_ENTITY_INVINCIBLE) invincible = c.slots.back();
    if (c.hash == hash::SET_VEHICLE_TYRES_CAN_BURST) tyres = c.slots.back();
    if (c.hash == hash::FREEZE_ENTITY_POSITION) frozen = c.slots.back();
    if (c.hash == hash::SET_VEHICLE_LIGHTS) lights = c.slots.back();
    alpha_reset |= c.hash == hash::RESET_ENTITY_ALPHA;
    shut |= c.hash == hash::SET_VEHICLE_DOORS_SHUT;
  }
  EXPECT_EQ(invincible, 0u);
  EXPECT_EQ(tyres, 1u);
  EXPECT_EQ(frozen, 0u);
  EXPECT_EQ(lights, 0u);
  EXPECT_TRUE(alpha_reset);
  EXPECT_TRUE(shut);
}

// ---- Task 4: rows from the NativeDB (docs/leonida-features.md Part F) ----

// Car on fire: IS_ENTITY_ON_FIRE (car), then START_ENTITY_FIRE (car, 1.0f, 0, 0) unless it burns already; the next
// car in use is set alight on the tick; Off: STOP_ENTITY_FIRE (car, 0, 0) only to the car the port last set alight,
// once, and only if that car still exists.
TEST(VehicleMenu, CarOnFireLightsTheCarInUseAndPutsItOut) {
  Rig r;
  const int id = r.Id("Car on fire");
  ASSERT_TRUE(r.reg.row(id).available());
  EXPECT_EQ(r.reg.row(id).config_key, "");  // CONFIG.md: car on fire is not saved
  r.Toggle(id, true);
  ExpectActs(r.Acts(), {{hash::IS_ENTITY_ON_FIRE, Car({})}, {hash::START_ENTITY_FIRE, Car({F(1.0f), 0, 0})}}, "on");
  r.game.calls.clear();
  r.reg.Tick(5000);  // the same car: Leonida applies it only when the car changes
  EXPECT_TRUE(r.Acts().empty());
  // A new car that burns already is not set alight again.
  r.game.car = kCar2;
  r.game.on_fire = true;
  r.reg.Tick(10000);
  ExpectActs(r.Acts(), {{hash::IS_ENTITY_ON_FIRE, Car({}, kCar2)}}, "new car on fire");
  r.game.calls.clear();
  r.reg.Tick(15000);
  EXPECT_TRUE(r.Acts().empty());
  // Off puts out the car the port set alight (kCar), not the car that was burning already (kCar2).
  r.Toggle(id, false);
  ExpectActs(r.Acts(), {{hash::STOP_ENTITY_FIRE, Car({0, 0})}}, "off");
  r.game.calls.clear();
  r.Toggle(id, false);  // off again: nothing applied since
  EXPECT_TRUE(r.game.calls.empty());
  // The car it set alight is gone by the Off: no STOP to it, and none to the car in use either.
  r.game.car = kCar;
  r.game.on_fire = false;
  r.Toggle(id, true);
  ExpectActs(r.Acts(), {{hash::IS_ENTITY_ON_FIRE, Car({})}, {hash::START_ENTITY_FIRE, Car({F(1.0f), 0, 0})}}, "on 2");
  r.game.calls.clear();
  r.game.exists = false;
  r.Toggle(id, false);
  EXPECT_TRUE(r.Acts().empty()) << "the car set alight no longer exists";
}

// Car on fire on a car that burns already: no START, so the port set nothing alight and its Off sends no STOP.
TEST(VehicleMenu, CarOnFireLeavesACarThatBurnsAlreadyAlone) {
  Rig r;
  const int id = r.Id("Car on fire");
  r.game.on_fire = true;
  r.Toggle(id, true);
  ExpectActs(r.Acts(), {{hash::IS_ENTITY_ON_FIRE, Car({})}}, "on, burning already");
  r.game.calls.clear();
  r.reg.Tick(5000);  // the same car: not asked again
  EXPECT_TRUE(r.Acts().empty());
  r.Toggle(id, false);
  EXPECT_TRUE(r.Acts().empty()) << "no STOP_ENTITY_FIRE to a car the port did not set alight";
  r.game.calls.clear();
  EXPECT_EQ(r.reg.ResetAll(), 0u);
  EXPECT_TRUE(r.Acts().empty());
}

// Keep engine on: SET_VEHICLE_KEEP_ENGINE_ON_WHEN_ABANDONED (car, 1) and SET_VEHICLE_ENGINE_ON (car, 1, 1, 0), on
// the car in use and on the next car; Off: (car, 0) to the car it holds, once.
TEST(VehicleMenu, KeepEngineOnHoldsTheEngineOfTheCarInUseAndLetsGo) {
  Rig r;
  const int id = r.Id("Keep engine on");
  ASSERT_TRUE(r.reg.row(id).available());
  EXPECT_EQ(r.reg.row(id).config_key, "extrasKeepEngineOn");
  r.Toggle(id, true);
  ExpectActs(r.Acts(),
             {{hash::SET_VEHICLE_KEEP_ENGINE_ON_WHEN_ABANDONED, Car({1})}, {hash::SET_VEHICLE_ENGINE_ON, Car({1, 1, 0})}},
             "on");
  r.game.calls.clear();
  r.reg.Tick(5000);
  EXPECT_TRUE(r.Acts().empty());
  r.game.car = kCar2;
  r.reg.Tick(10000);
  ExpectActs(r.Acts(),
             {{hash::SET_VEHICLE_KEEP_ENGINE_ON_WHEN_ABANDONED, Car({1}, kCar2)},
              {hash::SET_VEHICLE_ENGINE_ON, Car({1, 1, 0}, kCar2)}},
             "new car");
  // The player gets out and walks away: the engine keeps running; Off lets the car it holds go.
  r.game.car = {};
  r.game.calls.clear();
  r.reg.Tick(15000);
  EXPECT_TRUE(r.Acts().empty());
  r.Toggle(id, false);
  ExpectActs(r.Acts(), {{hash::SET_VEHICLE_KEEP_ENGINE_ON_WHEN_ABANDONED, Car({0}, kCar2)}}, "off on foot");
  r.game.calls.clear();
  r.Toggle(id, false);
  EXPECT_TRUE(r.game.calls.empty());
}

// Final review M2: Keep engine on's Off goes only to the car it held, and only while that car still exists: never to
// a car in use that this session did not hold.
TEST(VehicleMenu, KeepEngineOnOffSkipsACarItNeverHeld) {
  Rig r;
  const int id = r.Id("Keep engine on");
  r.Toggle(id, true);  // held: kCar
  ExpectActs(r.Acts(),
             {{hash::SET_VEHICLE_KEEP_ENGINE_ON_WHEN_ABANDONED, Car({1})}, {hash::SET_VEHICLE_ENGINE_ON, Car({1, 1, 0})}},
             "on");
  // The held car is gone (blown up and cleared, or despawned) and the player sits in another car, not yet ticked.
  r.game.car = kCar2;
  r.game.exists = false;
  r.game.calls.clear();
  r.Toggle(id, false);
  EXPECT_TRUE(r.Acts().empty()) << "no Off to kCar2, which this session never held, nor to the gone kCar";
  r.game.calls.clear();
  r.Toggle(id, false);
  EXPECT_TRUE(r.game.calls.empty());
  // Held and still there while the player sits in another car: the Off goes to the held car only.
  r.game.car = kCar;
  r.game.exists = true;
  r.Toggle(id, true);
  r.game.car = kCar2;
  r.game.calls.clear();
  r.Toggle(id, false);
  ExpectActs(r.Acts(), {{hash::SET_VEHICLE_KEEP_ENGINE_ON_WHEN_ABANDONED, Car({0})}}, "off to the held car");
}

// The Off values go only to a car this session changed: a saved Off, an Off after an On with no car, and a second
// reset send nothing (Task 2b / 3 rule).
TEST(VehicleMenu, CarOnFireAndKeepEngineOnSendTheirOffOnlyAfterAnOn) {
  Rig r;
  const int fire = r.Id("Car on fire");
  const int engine = r.Id("Keep engine on");
  Change saved;
  saved.id = engine;
  saved.kind = ItemKind::Toggle;
  saved.on = false;
  r.reg.ApplyFromFile(saved);
  r.Pump();
  r.Toggle(fire, false);
  EXPECT_TRUE(r.game.calls.empty()) << "a row loaded or switched off with nothing applied makes no call";
  r.game.car = {};
  r.Toggle(fire, true);
  r.Toggle(engine, true);
  r.Toggle(fire, false);
  r.Toggle(engine, false);
  EXPECT_TRUE(r.Acts().empty()) << "on with no car applied nothing";
  r.game.car = kCar;
  r.Toggle(fire, true);
  r.Toggle(engine, true);
  r.game.calls.clear();
  EXPECT_EQ(r.reg.ResetAll(), 2u);
  ExpectActs(r.Acts(),
             {{hash::STOP_ENTITY_FIRE, Car({0, 0})}, {hash::SET_VEHICLE_KEEP_ENGINE_ON_WHEN_ABANDONED, Car({0})}},
             "reset");
  r.game.calls.clear();
  EXPECT_EQ(r.reg.ResetAll(), 0u);
  EXPECT_TRUE(r.game.calls.empty());
}

namespace {
std::vector<uint64_t> PedCarSeat(uint32_t seat) { return {kPed.lo, kPed.hi, kCar.lo, kCar.hi, seat}; }
// Next seat's reads: the player's seat, then how many passengers the car takes.
std::vector<Recorded> SeatReads() {
  return {{hash::GET_SEAT_PED_IS_USING, {kPed.lo, kPed.hi}}, {hash::GET_VEHICLE_MAX_NUMBER_OF_PASSENGERS, Car({})}};
}
std::vector<Recorded> Plus(std::vector<Recorded> a, const std::vector<Recorded>& b) {
  a.insert(a.end(), b.begin(), b.end());
  return a;
}
}  // namespace

// Next seat: the next free seat after the player's, in order -1 (driver), 0 .. passengers - 1, wrapping round
// (Worldsmith's seat numbers); SET_PED_INTO_VEHICLE (ped, car, seat).
TEST(VehicleMenu, NextSeatPutsThePlayerInTheNextFreeSeat) {
  Rig r;
  const int id = r.Id("Next seat");
  ASSERT_TRUE(r.reg.row(id).available());
  r.game.seat = -1;
  r.game.taken = {0};
  r.Run(id);
  ExpectActs(r.Acts(),
             Plus(SeatReads(), {{hash::IS_VEHICLE_SEAT_FREE, Car({0})},
                                {hash::IS_VEHICLE_SEAT_FREE, Car({1})},
                                {hash::SET_PED_INTO_VEHICLE, PedCarSeat(1)}}),
             "driver, seat 0 taken");
  // From the last passenger seat it wraps round to the driver's seat (Worldsmith's DRIVER, 0xffffffff).
  r.game.calls.clear();
  r.game.seat = 2;
  r.game.taken = {};
  r.Run(id);
  ExpectActs(r.Acts(),
             Plus(SeatReads(), {{hash::IS_VEHICLE_SEAT_FREE, Car({hash::kDriverSeat})},
                                {hash::SET_PED_INTO_VEHICLE, PedCarSeat(hash::kDriverSeat)}}),
             "wrap to the driver");
  // Every other seat taken: each is asked once, nobody moves.
  r.game.calls.clear();
  r.game.seat = 0;
  r.game.taken = {hash::kDriverSeat, 1, 2};
  r.Run(id);
  ExpectActs(r.Acts(),
             Plus(SeatReads(), {{hash::IS_VEHICLE_SEAT_FREE, Car({1})},
                                {hash::IS_VEHICLE_SEAT_FREE, Car({2})},
                                {hash::IS_VEHICLE_SEAT_FREE, Car({hash::kDriverSeat})}}),
             "full");
  // A one-seat car, or a seat outside the car's seats (not seated): nothing to move to.
  for (const auto& [seat, passengers] : {std::pair{-1, 0}, std::pair{-2, 3}, std::pair{3, 3}}) {
    r.game.calls.clear();
    r.game.seat = seat;
    r.game.passengers = passengers;
    r.Run(id);
    ExpectActs(r.Acts(), SeatReads(), "no seat to move to");
  }
}

// Final review M5: Next seat says why nothing moved, as Last used vehicle does, and looks at passenger seats 0 .. 14
// only (Leonida's seat helper menu 0x5cc0e stops at internal seat 15, menu 0x5cc89; teleport.cpp kMaxPassengerSeats).
TEST(VehicleMenu, NextSeatLogsWhyNothingMovedAndCapsThePassengerSeats) {
  Rig r;
  const int id = r.Id("Next seat");
  std::vector<std::string> log;
  SetNativeLogSink([&](std::string_view s) { log.emplace_back(s); });
  // A full car: every seat asked once, nobody moves, one line.
  r.game.seat = 0;
  r.game.taken = {hash::kDriverSeat, 1, 2};
  r.Run(id);
  ExpectActs(r.Acts(),
             Plus(SeatReads(), {{hash::IS_VEHICLE_SEAT_FREE, Car({1})},
                                {hash::IS_VEHICLE_SEAT_FREE, Car({2})},
                                {hash::IS_VEHICLE_SEAT_FREE, Car({hash::kDriverSeat})}}),
             "full");
  EXPECT_EQ(log, (std::vector<std::string>{"next seat: no free seat in this car"}));
  // Not in one of the car's seats: nothing asked or moved, one line.
  log.clear();
  r.game.calls.clear();
  r.game.seat = -2;
  r.game.taken = {};
  r.Run(id);
  ExpectActs(r.Acts(), SeatReads(), "not seated");
  EXPECT_EQ(log, (std::vector<std::string>{"next seat: the player is not in one of this car's seats"}));
  // A car that reports 40 passenger seats: from passenger seat 14, the last one looked at, the next is the driver's.
  log.clear();
  r.game.calls.clear();
  r.game.seat = 14;
  r.game.passengers = 40;
  r.Run(id);
  ExpectActs(r.Acts(),
             Plus(SeatReads(), {{hash::IS_VEHICLE_SEAT_FREE, Car({hash::kDriverSeat})},
                                {hash::SET_PED_INTO_VEHICLE, PedCarSeat(hash::kDriverSeat)}}),
             "capped: 14 wraps to the driver");
  EXPECT_TRUE(log.empty());
  // Every seat taken there: driver, then passenger seats 0 .. 13 are asked, never seat 15 or above.
  r.game.calls.clear();
  r.game.taken = {hash::kDriverSeat};
  for (uint32_t s = 0; s < 40; ++s) r.game.taken.push_back(s);
  r.Run(id);
  std::vector<Recorded> want = SeatReads();
  want.push_back({hash::IS_VEHICLE_SEAT_FREE, Car({hash::kDriverSeat})});
  for (uint32_t s = 0; s < 14; ++s) want.push_back({hash::IS_VEHICLE_SEAT_FREE, Car({s})});
  ExpectActs(r.Acts(), want, "capped and full");
  EXPECT_EQ(log, (std::vector<std::string>{"next seat: no free seat in this car"}));
  // In passenger seat 15 or above of such a car: outside the seats looked at, so not in one of them.
  log.clear();
  r.game.calls.clear();
  r.game.seat = 15;
  r.game.taken = {};
  r.Run(id);
  ExpectActs(r.Acts(), SeatReads(), "seat 15");
  EXPECT_EQ(log, (std::vector<std::string>{"next seat: the player is not in one of this car's seats"}));
  SetNativeLogSink({});
}

// ---- Auto-drive to waypoint (Task 8f2 commit 1: Worldsmith's extra trailing slot is allowed) ----

namespace {
// car.rs:125: TASK_VEHICLE_DRIVE_TO_DESTINATION's 13 slots for the player in kCar to `at`.
std::vector<uint64_t> DriveSlots(Vector3 at) {
  return {kPed.lo, kPed.hi, kCar.lo, kCar.hi, V(at), F(at.z), F(30.0f), 0x00104017, 1, F(4.0f), F(5.0f), 0, 0};
}
}  // namespace

TEST(VehicleMenu, AutoDriveRunsWorldsmithsAutopilotAndStopsItWithItsFourSlots) {
  Rig r;
  const int id = r.Id("Auto-drive to waypoint (driver)");
  EXPECT_TRUE(r.reg.row(id).available());
  r.game.waypoint = Vector3{500, 600, 0};
  r.game.ground = 12.5f;
  r.game.calls.clear();
  r.Toggle(id, true);
  // spawn.rs ground_z from 1000 m (car.rs:121), then the drive task with Worldsmith's constants.
  const std::vector<Recorded> acts = r.Acts();
  ASSERT_EQ(acts.size(), 4u);
  EXPECT_EQ(acts[0].hash, hash::IS_WAYPOINT_ACTIVE);
  EXPECT_EQ(acts[1].hash, hash::GET_WAYPOINT_COORDS);
  EXPECT_EQ(acts[2].hash, hash::GET_GROUND_Z_AND_NORMAL);
  EXPECT_EQ(acts[2].slots[0], V({500, 600, 0}));
  EXPECT_EQ(acts[2].slots[1], F(1000.0f));
  EXPECT_EQ(acts[3].hash, hash::TASK_VEHICLE_DRIVE_TO_DESTINATION);
  EXPECT_EQ(acts[3].slots, DriveSlots({500, 600, 12.5f}));
  EXPECT_FALSE(r.reg.IsTicking(id));
  r.game.calls.clear();
  r.Toggle(id, false);
  // car.rs:115: CLEAR_PED_TASKS (ped, 1, 0): four slots, Worldsmith's shape (the map's argc is 3).
  ExpectActs(r.Acts(), {{hash::CLEAR_PED_TASKS, {kPed.lo, kPed.hi, 1, 0}}}, "off");
}

TEST(VehicleMenu, AutoDriveWithoutAWaypointOrACarStartsNothingAndOffClearsNothing) {
  Rig r;
  const int id = r.Id("Auto-drive to waypoint (driver)");
  r.Toggle(id, true);  // no waypoint
  for (const auto& c : r.Acts()) EXPECT_NE(c.hash, hash::TASK_VEHICLE_DRIVE_TO_DESTINATION);
  r.game.calls.clear();
  r.Toggle(id, false);
  EXPECT_TRUE(r.Acts().empty());
  r.game.waypoint = Vector3{500, 600, 0};
  r.game.car = {};  // on foot
  r.Toggle(id, true);
  for (const auto& c : r.Acts()) EXPECT_NE(c.hash, hash::TASK_VEHICLE_DRIVE_TO_DESTINATION);
  r.game.calls.clear();
  r.Toggle(id, false);
  EXPECT_TRUE(r.Acts().empty());
}

TEST(VehicleMenu, AutoDriveWithNoGroundHitDrivesToHeightZeroAndResetAllStopsIt) {
  Rig r;
  const int id = r.Id("Auto-drive to waypoint (driver)");
  r.game.waypoint = Vector3{-10, 20, 0};
  r.Toggle(id, true);
  bool drove = false;
  for (const auto& c : r.Acts())
    if (c.hash == hash::TASK_VEHICLE_DRIVE_TO_DESTINATION) {
      EXPECT_EQ(c.slots, DriveSlots({-10, 20, 0}));  // car.rs:121 unwrap_or(0.0)
      drove = true;
    }
  EXPECT_TRUE(drove);
  r.game.calls.clear();
  EXPECT_EQ(r.reg.ResetAll(), 1u);
  ExpectActs(r.Acts(), {{hash::CLEAR_PED_TASKS, {kPed.lo, kPed.hi, 1, 0}}}, "reset");
  r.game.calls.clear();
  EXPECT_EQ(r.reg.ResetAll(), 0u);
  EXPECT_TRUE(r.Acts().empty());
}

TEST(VehicleMenu, TheProcessRegistryHasTheVehicleMenu) {
  const FeatureRegistry& reg = Features();
  const int id = reg.Find("Repair vehicle");
  ASSERT_NE(id, 0);
  EXPECT_EQ(reg.row(id).path, std::vector<std::string>{"Vehicle Menu"});
  const int weapons = reg.Find("Car weapons (hold R3)", "Extras");
  ASSERT_NE(weapons, 0);
  EXPECT_EQ(reg.row(weapons).path, (std::vector<std::string>{"Vehicle Menu", "Extras"}));
  EXPECT_NE(reg.Find("God mode", "Vehicle Menu"), reg.Find("God mode", "Self Menu"));
}

// ---- the spawn state machine ----

namespace {
std::string HexKey(uint64_t v) { return std::format("{:x}", v); }

struct SpawnRig {
  std::vector<std::function<void()>> jobs;
  uint64_t now = 1000;
  std::vector<std::string> said;
  std::vector<std::string> game;  // backend calls, in order
  bool loaded = false;
  bool valid = true;
  CarFn answer;                                        // the pending create task's CarFn
  std::vector<SpawnRequest> created;                   // what create was given
  std::function<void(bool gone)> removed;              // the pending delete's answer
  VehicleSpawner spawner;
  explicit SpawnRig(bool backend = true)
      : spawner(backend ? Backend() : SpawnBackend{}, [this](std::function<void()> j) { jobs.push_back(std::move(j)); },
                [this] { return now; }, [this](std::string_view s) { said.emplace_back(s); }) {}
  SpawnBackend Backend() {
    SpawnBackend b;
    b.valid = [this](uint64_t m) {
      game.push_back("valid? " + HexKey(m));
      return valid;
    };
    b.request = [this](uint64_t m) { game.push_back("request " + HexKey(m)); };
    b.loaded = [this](uint64_t m) {
      game.push_back("loaded? " + HexKey(m));
      return loaded;
    };
    b.create = [this](const SpawnRequest& r, CarFn fn) {
      game.push_back("create " + HexKey(r.model));
      created.push_back(r);
      answer = std::move(fn);
    };
    b.release = [this](uint64_t m) { game.push_back("release " + HexKey(m)); };
    b.remove = [this](EntityHandle h, std::function<void(bool)> done) {
      game.push_back("remove {" + HexKey(h.lo) + "," + HexKey(h.hi) + "}");
      removed = std::move(done);
    };
    return b;
  }
  void Pump() {
    auto run = std::move(jobs);
    jobs.clear();
    for (auto& j : run) j();
  }
  // Spawns model 7 and pumps until the create task is running (waiting on its answer).
  void SpawnToTheTask(VehicleSpawner::DoneFn done = {}) {
    ASSERT_EQ(spawner.Spawn({7, {}}, std::move(done)), SpawnResult::Started);
    loaded = true;
    Pump();
    ASSERT_TRUE(answer);
  }
};
constexpr EntityHandle kSpawned{0x44, 0x45};
}  // namespace

TEST(VehicleSpawn, LoadsAcrossTicksThenCreatesAndReleasesAfterTheTaskAnswers) {
  SpawnRig s;
  EntityHandle got{};
  SpawnRequest req{7, {}};
  req.place.forward_m = 5;
  req.place.seat = true;
  EXPECT_EQ(s.spawner.Spawn(req, [&](EntityHandle h) { got = h; }), SpawnResult::Started);
  EXPECT_TRUE(s.spawner.busy());
  EXPECT_EQ(s.spawner.pending_model(), 7u);
  EXPECT_EQ(s.game, (std::vector<std::string>{"valid? 7", "request 7"}));  // nothing waits on the script thread
  ASSERT_EQ(s.jobs.size(), 1u);
  s.Pump();  // not loaded yet: looks again next Pump
  ASSERT_EQ(s.jobs.size(), 1u);
  EXPECT_TRUE(s.spawner.busy());
  s.loaded = true;
  s.now += 500;
  s.Pump();
  EXPECT_EQ(s.game,
            (std::vector<std::string>{"valid? 7", "request 7", "loaded? 7", "loaded? 7", "create 7"}));
  EXPECT_TRUE(s.jobs.empty());
  EXPECT_TRUE(s.spawner.busy());  // the task has not answered: the model is still held
  ASSERT_EQ(s.created.size(), 1u);
  EXPECT_EQ(s.created[0].place.forward_m, 5.0f);
  EXPECT_TRUE(s.created[0].place.seat);
  ASSERT_TRUE(s.answer);
  s.answer(kSpawned);
  EXPECT_EQ(s.game, (std::vector<std::string>{"valid? 7", "request 7", "loaded? 7", "loaded? 7", "create 7",
                                              "release 7"}));
  EXPECT_FALSE(s.spawner.busy());
  EXPECT_EQ(s.spawner.pending_model(), 0u);
  EXPECT_EQ(s.spawner.last(), kSpawned);
  EXPECT_EQ(got, kSpawned);
  EXPECT_TRUE(s.said.empty());
}

TEST(VehicleSpawn, ReleasesTheModelOnceAfterTheTaskAnswers) {
  SpawnRig s;
  s.SpawnToTheTask();
  s.answer(kSpawned);
  ASSERT_EQ(s.spawner.last(), kSpawned);
  s.answer = {};
  bool done = false;
  s.SpawnToTheTask([&](EntityHandle) { done = true; });
  CarFn answer = s.answer;
  s.game.clear();
  answer({});  // the game made no car
  EXPECT_EQ(s.game, (std::vector<std::string>{"release 7"}));
  EXPECT_EQ(s.said, (std::vector<std::string>{"the car could not be made"}));
  EXPECT_EQ(s.spawner.last(), kSpawned);  // unchanged
  EXPECT_FALSE(s.spawner.busy());
  EXPECT_FALSE(done);
  answer(EntityHandle{0x66, 0x67});  // a second answer through the same CarFn is ignored
  EXPECT_EQ(s.game, (std::vector<std::string>{"release 7"}));
  EXPECT_EQ(s.spawner.last(), kSpawned);
  EXPECT_EQ(s.said.size(), 1u);
  EXPECT_FALSE(done);
}

TEST(VehicleSpawn, ASecondRequestWhileSpawningIsRefused) {
  SpawnRig s;
  ASSERT_EQ(s.spawner.Spawn({7, {}}), SpawnResult::Started);
  const std::vector<std::string> before = s.game;
  EXPECT_EQ(s.spawner.Spawn({8, {}}), SpawnResult::Busy);
  EXPECT_EQ(s.said, (std::vector<std::string>{"a car is still spawning"}));
  EXPECT_EQ(s.game, before);  // the second request did nothing
  EXPECT_EQ(s.jobs.size(), 1u);
  EXPECT_EQ(s.spawner.pending_model(), 7u);
  s.loaded = true;
  s.Pump();
  ASSERT_TRUE(s.answer);
  // Also while waiting on the create task.
  s.said.clear();
  const std::vector<std::string> waiting = s.game;
  EXPECT_EQ(s.spawner.Spawn({8, {}}), SpawnResult::Busy);
  EXPECT_EQ(s.said, (std::vector<std::string>{"a car is still spawning"}));
  EXPECT_EQ(s.game, waiting);
  EXPECT_TRUE(s.jobs.empty());
  EXPECT_EQ(s.spawner.pending_model(), 7u);
  s.answer(kSpawned);
  EXPECT_FALSE(s.spawner.busy());
  EXPECT_EQ(s.spawner.pending_model(), 0u);  // idle: nothing pending
  EXPECT_EQ(s.spawner.Spawn({8, {}}), SpawnResult::Started);  // free again
}

TEST(VehicleSpawn, ATimeoutGivesUpCleanly) {
  SpawnRig s;
  bool done = false;
  ASSERT_EQ(s.spawner.Spawn({7, {}}, [&](EntityHandle) { done = true; }), SpawnResult::Started);
  s.now += 9999;
  s.Pump();
  EXPECT_TRUE(s.spawner.busy());
  s.now += 1;  // 10 000 ms after the request
  s.Pump();
  EXPECT_FALSE(s.spawner.busy());
  EXPECT_TRUE(s.jobs.empty());
  EXPECT_EQ(s.game.back(), "release 7");
  EXPECT_EQ(std::count(s.game.begin(), s.game.end(), "release 7"), 1);
  EXPECT_EQ(std::count(s.game.begin(), s.game.end(), "create 7"), 0);
  EXPECT_EQ(s.said, (std::vector<std::string>{std::string(kModelDidNotLoad)}));
  EXPECT_FALSE(done);
  EXPECT_TRUE(IsNull(s.spawner.last()));
}

TEST(VehicleSpawn, AnInvalidModelIsRefusedBeforeAnyRequest) {
  SpawnRig s;
  s.valid = false;
  EXPECT_EQ(s.spawner.Spawn({7, {}}), SpawnResult::Invalid);
  EXPECT_EQ(s.said, (std::vector<std::string>{"that model is not a vehicle in this game"}));
  EXPECT_EQ(s.game, (std::vector<std::string>{"valid? 7"}));
  EXPECT_FALSE(s.spawner.busy());
  EXPECT_TRUE(s.jobs.empty());
  EXPECT_EQ(kModelNotVehicle, "that model is not a vehicle in this game");
}

TEST(VehicleSpawn, AbandonReleasesAndIgnoresALateAnswer) {
  SpawnRig s;
  bool done = false;
  s.SpawnToTheTask([&](EntityHandle) { done = true; });
  s.game.clear();
  s.spawner.Abandon();
  EXPECT_EQ(s.game, (std::vector<std::string>{"release 7"}));
  EXPECT_FALSE(s.spawner.busy());
  s.answer(kSpawned);  // the task answers after the unload began: the car is left in the world
  EXPECT_EQ(s.game, (std::vector<std::string>{"release 7"}));
  EXPECT_TRUE(IsNull(s.spawner.last()));
  EXPECT_FALSE(done);
  EXPECT_TRUE(s.said.empty());
  s.spawner.Abandon();  // idle: nothing to release
  EXPECT_EQ(s.game.size(), 1u);
}

TEST(VehicleSpawn, AbandonWhileTheModelLoadsReleasesItAndForgetsTheCar) {
  SpawnRig s;
  s.SpawnToTheTask();
  s.answer(kSpawned);
  ASSERT_EQ(s.spawner.last(), kSpawned);
  s.loaded = false;
  ASSERT_EQ(s.spawner.Spawn({9, {}}), SpawnResult::Started);
  s.game.clear();
  s.spawner.Abandon();
  EXPECT_EQ(s.game, (std::vector<std::string>{"release 9"}));  // the car itself is never deleted
  EXPECT_FALSE(s.spawner.busy());
  EXPECT_TRUE(IsNull(s.spawner.last()));
  s.loaded = true;
  s.Pump();  // the stale step does nothing
  EXPECT_EQ(s.game, (std::vector<std::string>{"release 9"}));
}

TEST(VehicleSpawn, KeysAreSixtyFourBit) {
  SpawnRig s;
  ASSERT_EQ(s.spawner.Spawn({0x9132B1FA6B156C7C, {}}), SpawnResult::Started);
  EXPECT_EQ(s.game, (std::vector<std::string>{"valid? 9132b1fa6b156c7c", "request 9132b1fa6b156c7c"}));
  EXPECT_EQ(s.spawner.pending_model(), 0x9132B1FA6B156C7Cull);
  s.loaded = true;
  s.Pump();
  ASSERT_EQ(s.created.size(), 1u);
  EXPECT_EQ(s.created[0].model, 0x9132B1FA6B156C7Cull);
  s.answer({});
  EXPECT_EQ(s.game.back(), "release 9132b1fa6b156c7c");
}

TEST(VehicleSpawn, NoBackendIsUnavailable) {
  SpawnRig s(false);
  EXPECT_EQ(s.spawner.Spawn({7, {}}), SpawnResult::Unavailable);
  EXPECT_FALSE(s.spawner.busy());
  EXPECT_TRUE(s.jobs.empty());
  EXPECT_EQ(kSpawnUnavailable, "script tasks are not available on this game image (PIN / UNPIN)");
  EXPECT_EQ(s.said, (std::vector<std::string>{std::string(kSpawnUnavailable)}));
  bool gone = true;
  s.spawner.Delete(kSpawned, [&](bool g) { gone = g; });  // nothing to delete with
  EXPECT_FALSE(gone);
}

TEST(VehicleSpawn, SetBackendMakesASpawnerAvailable) {
  SpawnRig s(false);
  s.spawner.SetBackend(s.Backend());
  EXPECT_EQ(s.spawner.Spawn({7, {}}), SpawnResult::Started);
  SpawnBackend partial = s.Backend();
  partial.remove = {};
  EXPECT_FALSE(partial.complete());
  EXPECT_TRUE(s.Backend().complete());
}

TEST(VehicleSpawn, DeleteRemovesTheCarAndForgetsItWhenGone) {
  SpawnRig s;
  s.SpawnToTheTask();
  s.answer(EntityHandle{9, 9});
  ASSERT_EQ(s.spawner.last(), (EntityHandle{9, 9}));
  s.game.clear();
  std::optional<bool> gone;
  s.spawner.Delete({9, 9}, [&](bool g) { gone = g; });
  EXPECT_EQ(s.game, (std::vector<std::string>{"remove {9,9}"}));
  EXPECT_FALSE(gone.has_value());  // async: the answer comes in a later Pump
  ASSERT_TRUE(s.removed);
  s.removed(false);  // still there
  EXPECT_EQ(gone, std::optional<bool>(false));
  EXPECT_EQ(s.spawner.last(), (EntityHandle{9, 9}));
  s.spawner.Delete({9, 9}, [&](bool g) { gone = g; });
  s.removed(true);
  EXPECT_EQ(gone, std::optional<bool>(true));
  EXPECT_TRUE(IsNull(s.spawner.last()));
}

TEST(VehicleSpawn, ForgetClearsOnlyThatCar) {
  SpawnRig s;
  s.SpawnToTheTask();
  s.answer(kSpawned);
  s.spawner.Forget({0x10, 0x11});
  EXPECT_EQ(s.spawner.last(), kSpawned);
  s.spawner.Forget(kSpawned);
  EXPECT_TRUE(IsNull(s.spawner.last()));
}

TEST(VehicleSpawn, TheProcessSpawnerHasNoBackendOnThisBuild) {
  EXPECT_EQ(Spawner().Spawn({0x12345678, {}}), SpawnResult::Unavailable);
  EXPECT_FALSE(Spawner().busy());
}

// ---- Phase 2 (ws2) Task 5: Lock doors, Indicators (hazards), Auto-repair ----

TEST(VehicleLogic, LockValue) {
  EXPECT_EQ(LockValue(true, 50.0f), 2);
  EXPECT_EQ(LockValue(false, 2.9f), 1);
  EXPECT_EQ(LockValue(false, 3.0f), 1);
  EXPECT_EQ(LockValue(false, 3.1f), 2);
}

namespace {
std::vector<Recorded> Of(const Rig& r, uint64_t h) {
  std::vector<Recorded> out;
  for (const auto& c : r.game.calls)
    if (c.hash == h) out.push_back(c);
  return out;
}
}  // namespace

TEST(VehicleMenu, LockDoorsLocksInTheCarAndUnlocksNearOnFoot) {
  Rig r;
  const int id = r.Id("Lock doors");
  ASSERT_TRUE(r.reg.row(id).available());
  EXPECT_EQ(r.reg.row(id).config_key, "vehicleLockDoors");
  r.Toggle(id, true);
  r.game.calls.clear();
  r.game.lock_status = 1;
  r.reg.Tick(1000);
  ExpectActs(Of(r, hash::SET_VEHICLE_DOORS_LOCKED), {{hash::SET_VEHICLE_DOORS_LOCKED, Car({2})}}, "in car");
  // On foot, 2 m from the last car, locked: unlock it.
  r.game.car = {};
  r.game.coords = {0, 0, 0};
  r.game.car_coords = Vector3{2, 0, 0};
  r.game.lock_status = 2;
  r.game.calls.clear();
  r.reg.Tick(2000);
  ExpectActs(Of(r, hash::SET_VEHICLE_DOORS_LOCKED), {{hash::SET_VEHICLE_DOORS_LOCKED, Car({1})}}, "near");
  // 10 m away, unlocked: lock it.
  r.game.car_coords = Vector3{10, 0, 0};
  r.game.lock_status = 1;
  r.game.calls.clear();
  r.reg.Tick(3000);
  ExpectActs(Of(r, hash::SET_VEHICLE_DOORS_LOCKED), {{hash::SET_VEHICLE_DOORS_LOCKED, Car({2})}}, "far");
  // Already locked: no SET.
  r.game.lock_status = 2;
  r.game.calls.clear();
  r.reg.Tick(4000);
  EXPECT_TRUE(Of(r, hash::SET_VEHICLE_DOORS_LOCKED).empty());
  // Between ticks (500 ms): nothing at all.
  r.game.lock_status = 1;
  r.game.calls.clear();
  r.reg.Tick(4200);
  EXPECT_TRUE(Of(r, hash::SET_VEHICLE_DOORS_LOCKED).empty());
}

TEST(VehicleMenu, LockDoorsOffUnlocksTheCarItLockedOnce) {
  Rig r;
  const int id = r.Id("Lock doors");
  r.Toggle(id, true);
  r.reg.Tick(1000);  // locks kCar
  r.game.car = kCar2;
  r.game.calls.clear();
  r.Toggle(id, false);
  ExpectActs(Of(r, hash::SET_VEHICLE_DOORS_LOCKED), {{hash::SET_VEHICLE_DOORS_LOCKED, Car({1})}}, "off");
  r.game.calls.clear();
  r.reg.ResetAll();
  r.Toggle(id, false);
  EXPECT_TRUE(Of(r, hash::SET_VEHICLE_DOORS_LOCKED).empty());
  // Nothing locked this session: off sends nothing.
  Rig q;
  const int qid = q.Id("Lock doors");
  q.Toggle(qid, true);
  q.Toggle(qid, false);
  EXPECT_TRUE(Of(q, hash::SET_VEHICLE_DOORS_LOCKED).empty());
}

TEST(VehicleMenu, LockDoorsOffUnlocksEveryCarThisSessionLocked) {
  Rig r;
  const int id = r.Id("Lock doors");
  r.Toggle(id, true);
  r.game.lock_status = 1;
  r.reg.Tick(1000);  // locks kCar
  r.game.car = kCar2;
  r.reg.Tick(2000);  // the player took another car: locks kCar2 too
  r.game.calls.clear();
  r.Toggle(id, false);
  ExpectActs(Of(r, hash::SET_VEHICLE_DOORS_LOCKED),
             {{hash::SET_VEHICLE_DOORS_LOCKED, Car({1}, kCar)}, {hash::SET_VEHICLE_DOORS_LOCKED, Car({1}, kCar2)}},
             "both");
  r.game.calls.clear();
  r.Toggle(id, false);
  EXPECT_TRUE(Of(r, hash::SET_VEHICLE_DOORS_LOCKED).empty());  // cleared: once only
}

TEST(VehicleMenu, LockDoorsResetAllUnlocksEveryCarThisSessionLockedThatStillExists) {
  Rig r;
  const int id = r.Id("Lock doors");
  r.Toggle(id, true);
  r.game.lock_status = 1;
  r.reg.Tick(1000);
  r.game.car = kCar2;
  r.reg.Tick(2000);
  r.game.calls.clear();
  r.reg.ResetAll();
  ExpectActs(Of(r, hash::SET_VEHICLE_DOORS_LOCKED),
             {{hash::SET_VEHICLE_DOORS_LOCKED, Car({1}, kCar)}, {hash::SET_VEHICLE_DOORS_LOCKED, Car({1}, kCar2)}},
             "reset");
  // A car that is gone gets no call.
  Rig g;
  const int gid = g.Id("Lock doors");
  g.Toggle(gid, true);
  g.game.lock_status = 1;
  g.reg.Tick(1000);
  g.game.exists = false;
  g.game.calls.clear();
  g.Toggle(gid, false);
  EXPECT_TRUE(Of(g, hash::SET_VEHICLE_DOORS_LOCKED).empty());
}

TEST(VehicleMenu, IndicatorsHazardsLightsBothSides) {
  Rig r;
  const int id = r.Id("Indicators");
  ASSERT_TRUE(r.reg.row(id).available());
  EXPECT_EQ(r.reg.row(id).config_key, "extrasIndicators");
  r.Pick(id, 1);
  ExpectActs(Of(r, hash::SET_VEHICLE_INDICATOR_LIGHTS),
             {{hash::SET_VEHICLE_INDICATOR_LIGHTS, Car({0, 1})}, {hash::SET_VEHICLE_INDICATOR_LIGHTS, Car({1, 1})}},
             "hazards");
}

TEST(VehicleMenu, IndicatorsOffGoesToTheCarItLit) {
  Rig r;
  const int id = r.Id("Indicators");
  r.Pick(id, 1);
  r.game.car = kCar2;
  r.game.calls.clear();
  r.Pick(id, 0);
  ExpectActs(Of(r, hash::SET_VEHICLE_INDICATOR_LIGHTS),
             {{hash::SET_VEHICLE_INDICATOR_LIGHTS, Car({0, 0})}, {hash::SET_VEHICLE_INDICATOR_LIGHTS, Car({1, 0})}},
             "off");
  r.game.calls.clear();
  r.Pick(id, 0);
  EXPECT_TRUE(Of(r, hash::SET_VEHICLE_INDICATOR_LIGHTS).empty());
}

TEST(VehicleMenu, IndicatorsLeftRightSendNothing) {
  Rig r;
  const int id = r.Id("Indicators");
  r.Pick(id, 2);
  r.reg.Tick(5000);
  r.Pick(id, 3);
  r.reg.Tick(10000);
  EXPECT_TRUE(Of(r, hash::SET_VEHICLE_INDICATOR_LIGHTS).empty());
}

TEST(VehicleMenu, AutoRepairFixesTheCarEverySecond) {
  Rig r;
  const int id = r.Id("Auto-repair");
  ASSERT_TRUE(r.reg.row(id).available());
  EXPECT_EQ(r.reg.row(id).config_key, "vehicleAutoRepair");
  r.Toggle(id, true);
  ExpectActs(Of(r, hash::SET_VEHICLE_FIXED), {{hash::SET_VEHICLE_FIXED, Car({})}}, "on");
  r.game.calls.clear();
  r.reg.Tick(1000);
  ExpectActs(Of(r, hash::SET_VEHICLE_FIXED), {{hash::SET_VEHICLE_FIXED, Car({})}}, "tick");
  r.game.calls.clear();
  r.reg.Tick(1500);
  EXPECT_TRUE(Of(r, hash::SET_VEHICLE_FIXED).empty());
  r.game.car = {};
  r.game.calls.clear();
  r.reg.Tick(2000);
  EXPECT_TRUE(Of(r, hash::SET_VEHICLE_FIXED).empty());
  r.game.calls.clear();
  r.Toggle(id, false);
  EXPECT_TRUE(Of(r, hash::SET_VEHICLE_FIXED).empty());
}

// ---- Task 7: Spawn Vehicle pages and Spawn Options (docs/spawn-vehicle-map.md section 5) ----

namespace {

TaskEnv StubTaskEnv() {
  TaskEnv e;
  e.read = [](uint64_t, void*, size_t) { return false; };
  e.tls = [] { return uint64_t{0}; };
  e.call = [](uint64_t, uint64_t) { return uint64_t{0}; };
  e.pin = [](uint64_t*, uint64_t) {};
  e.unpin = [](uint64_t*) {};
  e.image_lo = 1;
  e.image_hi = 2;
  return e;
}

// The script-task functions found (or not) while the menu is built; cleared again after.
struct TaskEnvScope {
  explicit TaskEnvScope(bool tasks) { SetTaskEnv(tasks ? StubTaskEnv() : TaskEnv{}); }
  ~TaskEnvScope() { SetTaskEnv({}); }
};

std::string Lo(EntityHandle h) { return std::format("{:x}", h.lo); }

// The Vehicle Menu over a spawner with a fake backend: every model is a vehicle and loaded; create records the request
// and answers `next_car` in a later Pump; remove records the car and answers gone in a later Pump.
struct MenuSpawnRig {
  TaskEnvScope env;
  Rig r{false};
  mod_shop::Shop shop;  // never attached: its paint and parts rows say why not
  std::vector<SpawnRequest> requests;
  std::vector<EntityHandle> deleted;
  std::vector<std::string> events;  // "create <key>", "answer <lo>", "delete <lo>", in order
  std::vector<std::string> said;    // the spawner's notices
  std::vector<std::string> logs;    // NativeLog
  EntityHandle next_car{0x44, 0x45};
  VehicleSpawner spawner;

  explicit MenuSpawnRig(bool approved = true, bool tasks = true, bool style = false)
      : env(tasks),
        spawner(Backend(), [this](std::function<void()> j) { r.jobs.push_back(std::move(j)); }, [] { return uint64_t{0}; },
                [this](std::string_view s) { said.emplace_back(s); }) {
    SetNativeLogSink([this](std::string_view s) { logs.emplace_back(s); });
    AddVehicleMenu(r.reg, r.garage, &shop, &spawner, approved, style);
  }
  ~MenuSpawnRig() { SetNativeLogSink({}); }
  SpawnBackend Backend() {
    SpawnBackend b;
    b.valid = [](uint64_t) { return true; };
    b.request = [](uint64_t) {};
    b.loaded = [](uint64_t) { return true; };
    b.create = [this](const SpawnRequest& req, CarFn fn) {
      requests.push_back(req);
      events.push_back("create " + HexKey(req.model));
      const EntityHandle car = next_car;
      r.jobs.push_back([this, car, fn = std::move(fn)] {
        events.push_back("answer " + Lo(car));
        fn(car);
      });
    };
    b.release = [](uint64_t) {};
    b.remove = [this](EntityHandle car, std::function<void(bool)> done) {
      deleted.push_back(car);
      events.push_back("delete " + Lo(car));
      r.jobs.push_back([done = std::move(done)] { done(true); });
    };
    return b;
  }
  // Runs a row, then pumps until nothing is queued (the spawn's steps, the task's answer, a delete's answer).
  void Run(std::string_view label, std::string_view page = {}) {
    r.Run(r.Id(label, page));
    for (int i = 0; i < 20 && !r.jobs.empty(); ++i) r.Pump();
    EXPECT_TRUE(r.jobs.empty()) << label;
  }
};

void ExpectPlace(const Placement& got, const Placement& want, const char* what) {
  EXPECT_EQ(got.forward_m, want.forward_m) << what;
  EXPECT_EQ(got.up_m, want.up_m) << what;
  EXPECT_EQ(got.seat, want.seat) << what;
  EXPECT_EQ(got.on_ground, want.on_ground) << what;
  EXPECT_EQ(got.engine_on, want.engine_on) << what;
  EXPECT_EQ(got.forward_speed, want.forward_speed) << what;
}

bool UnderSpawnVehicle(const RowSpec& s) {
  return s.path.size() == 3 && s.path[0] == "Vehicle Menu" && s.path[1] == "Spawn Vehicle";
}

// The Spawn Options and garage rows that need the vehicle spawn (Random style and Spawn customized have their own gate).
const char* const kSpawnOptionRows[] = {"Spawn inside",       "Aircraft spawn in the air", "Delete previous spawn",
                                        "Delete last spawned", "Clone last car (model)",    "Spawn saved car"};

// Every spawn row greyed with `why`, with nothing to run.
void ExpectSpawnRowsGreyed(const FeatureRegistry& reg, std::string_view why) {
  size_t cars = 0;
  for (size_t id = 1; id <= reg.size(); ++id) {
    const RowSpec& s = reg.row(int(id));
    if (!UnderSpawnVehicle(s)) continue;
    ++cars;
    EXPECT_EQ(s.kind, ItemKind::Action) << s.label;
    EXPECT_EQ(s.unavailable, why) << s.label;
    EXPECT_FALSE(bool(s.apply)) << s.label;
  }
  EXPECT_EQ(cars, 327u);
  for (const char* label : kSpawnOptionRows) {
    const int id = reg.Find(label);
    ASSERT_NE(id, 0) << label;
    EXPECT_EQ(reg.row(id).unavailable, why) << label;
    EXPECT_FALSE(bool(reg.row(id).apply)) << label;
  }
}

constexpr EntityHandle kCarA{0x44, 0x45};
constexpr EntityHandle kCarB{0x46, 0x47};

}  // namespace

TEST(VehicleMenu, SpawnRowsWaitForApproval) {
  MenuSpawnRig m(/*approved=*/false);
  ExpectSpawnRowsGreyed(m.r.reg, kSpawnAwaitingApproval);
  m.r.Run(m.r.Id("Emerus", "Super (7)"));
  EXPECT_TRUE(m.r.jobs.empty());
  EXPECT_TRUE(m.requests.empty());
}

TEST(VehicleMenu, SpawnRowsGreyedWithoutScriptTasks) {
  MenuSpawnRig m(/*approved=*/true, /*tasks=*/false);
  ExpectSpawnRowsGreyed(m.r.reg, kNoScriptTask);
}

TEST(VehicleMenu, SpawnVehicleRowSpawnsLeonidasKey) {
  MenuSpawnRig m;
  const RowSpec& emerus = m.r.reg.row(m.r.Id("Emerus", "Super (7)"));
  EXPECT_TRUE(emerus.available());
  EXPECT_EQ(emerus.kind, ItemKind::Action);
  m.Run("Emerus", "Super (7)");
  ASSERT_EQ(m.requests.size(), 1u);
  EXPECT_EQ(m.requests[0].model, 0x9132B1FA6B156C7Cull);
  ExpectPlace(m.requests[0].place, {5, 0, false, true, false, 0}, "Emerus");
  EXPECT_EQ(m.spawner.last(), kCarA);

  m.r.Toggle(m.r.Id("Spawn inside"), true);
  m.Run("Emerus", "Super (7)");
  ASSERT_EQ(m.requests.size(), 2u);
  EXPECT_TRUE(m.requests[1].place.seat);

  m.Run("Transgressor");
  ASSERT_EQ(m.requests.size(), 3u);
  EXPECT_EQ(m.requests[2].model, 0x72439F02BA1A9AC3ull);
}

TEST(VehicleMenu, SpawnRowsNeedAPlayer) {
  MenuSpawnRig m;
  m.r.game.ped = {};  // no player ped: nothing to place the car in front of
  m.Run("Emerus", "Super (7)");
  EXPECT_TRUE(m.requests.empty());
  EXPECT_FALSE(m.spawner.busy());
  EXPECT_EQ(m.logs, (std::vector<std::string>{"vehicle spawn: no player ped, so no car is spawned"}));
}

TEST(VehicleMenu, AircraftSpawnInTheAirOnlyLiftsAircraft) {
  MenuSpawnRig m;
  m.r.Toggle(m.r.Id("Aircraft spawn in the air"), true);
  m.Run("Buzzard", "Helicopters (12)");
  ASSERT_EQ(m.requests.size(), 1u);
  EXPECT_EQ(m.requests[0].place.up_m, 400.0f);
  EXPECT_TRUE(m.requests[0].place.seat);
  m.Run("Emerus", "Super (7)");
  ASSERT_EQ(m.requests.size(), 2u);
  EXPECT_EQ(m.requests[1].place.up_m, 0.0f);
  EXPECT_FALSE(m.requests[1].place.seat);
}

TEST(VehicleMenu, DeletePreviousSpawnDeletesTheOldCarAfterTheNewOneButNotMine) {
  const std::string emerus = HexKey(0x9132B1FA6B156C7Cull), furia = HexKey(0x53A3F4AE497E0C3Bull);
  {
    MenuSpawnRig m;
    m.r.Toggle(m.r.Id("Delete previous spawn"), true);
    m.next_car = kCarA;
    m.Run("Emerus", "Super (7)");
    m.next_car = kCarB;
    m.Run("Furia", "Super (7)");
    EXPECT_EQ(m.deleted, (std::vector<EntityHandle>{kCarA}));
    EXPECT_EQ(m.events, (std::vector<std::string>{"create " + emerus, "answer 44", "create " + furia, "answer 46",
                                                  "delete 44"}));
    EXPECT_EQ(m.spawner.last(), kCarB);
  }
  {
    MenuSpawnRig m;  // the player sits in the old car: it stays
    m.r.Toggle(m.r.Id("Delete previous spawn"), true);
    m.r.game.car = kCarA;
    m.next_car = kCarA;
    m.Run("Emerus", "Super (7)");
    m.next_car = kCarB;
    m.Run("Furia", "Super (7)");
    EXPECT_TRUE(m.deleted.empty());
  }
  {
    // The car I sit in, as GET_VEHICLE_PED_IS_USING gives it: the task's handle with another high half. A car is
    // known by its low half (NoCar, Worldsmith r[0]), so it is still mine and stays.
    MenuSpawnRig m;
    m.r.Toggle(m.r.Id("Delete previous spawn"), true);
    m.r.game.car = {kCarA.lo, 0x99};
    m.next_car = kCarA;
    m.Run("Emerus", "Super (7)");
    m.next_car = kCarB;
    m.Run("Furia", "Super (7)");
    EXPECT_TRUE(m.deleted.empty());
  }
  {
    MenuSpawnRig m;  // the option off
    m.next_car = kCarA;
    m.Run("Emerus", "Super (7)");
    m.next_car = kCarB;
    m.Run("Furia", "Super (7)");
    EXPECT_TRUE(m.deleted.empty());
  }
}

TEST(VehicleMenu, DeleteLastSpawnedDeletesTheLastCarOnce) {
  MenuSpawnRig m;
  ASSERT_TRUE(m.r.reg.row(m.r.Id("Delete last spawned")).available());
  m.Run("Emerus", "Super (7)");
  ASSERT_EQ(m.spawner.last(), kCarA);
  m.Run("Delete last spawned");
  EXPECT_EQ(m.deleted, (std::vector<EntityHandle>{kCarA}));
  EXPECT_TRUE(IsNull(m.spawner.last()));
  EXPECT_TRUE(m.logs.empty());
  m.Run("Delete last spawned");
  EXPECT_EQ(m.deleted.size(), 1u);
  EXPECT_EQ(m.logs, (std::vector<std::string>{"vehicle spawn: Nothing spawned yet"}));
}

TEST(VehicleMenu, RandomStyleAndSpawnCustomizedStayGreyed) {
  const std::string w3 =
      "not enabled: respray on spawned cars was not approved (W3)";
  const std::string w4 =
      "not enabled: Max upgrades on spawned cars were not approved (W4)";
  {
    Rig r;  // the defaults: kSpawnVehicleApproved, kSpawnStyleApproved
    EXPECT_EQ(r.reg.row(r.Id("Random style")).unavailable, w3);
    EXPECT_EQ(r.reg.row(r.Id("Spawn customized")).unavailable, w4);
  }
  MenuSpawnRig m;  // the spawn approved, the style not
  for (const auto& [label, key, why] : {std::tuple{"Random style", "randomStyle", w3},
                                        std::tuple{"Spawn customized", "spawnCustomized", w4}}) {
    const RowSpec& s = m.r.reg.row(m.r.Id(label));
    EXPECT_EQ(s.kind, ItemKind::Toggle) << label;
    EXPECT_EQ(s.config_key, key) << label;
    EXPECT_EQ(s.unavailable, why) << label;
    EXPECT_FALSE(bool(s.apply)) << label;
  }
}

TEST(VehicleMenu, StyledSpawnsNeedTheShop) {
  // Style approved (a test only): the toggles work; with the shop's paint and parts unavailable (never attached) a
  // spawn sends nothing more than without them.
  MenuSpawnRig m(/*approved=*/true, /*tasks=*/true, /*style=*/true);
  for (const char* label : {"Random style", "Spawn customized"}) {
    ASSERT_TRUE(m.r.reg.row(m.r.Id(label)).available()) << label;
    m.r.Toggle(m.r.Id(label), true);
  }
  m.r.game.calls.clear();
  m.Run("Emerus", "Super (7)");
  ASSERT_EQ(m.requests.size(), 1u);
  EXPECT_EQ(m.spawner.last(), kCarA);
  EXPECT_TRUE(m.r.Acts().empty());
}

TEST(VehicleMenu, CloneLastCarSpawnsItsModel) {
  MenuSpawnRig m;
  m.r.game.car = kCarA;
  m.r.game.model = 0x4A107770FE63D53Aull;  // buffalo
  m.Run("Clone last car (model)");
  ASSERT_EQ(m.requests.size(), 1u);
  EXPECT_EQ(m.requests[0].model, 0x4A107770FE63D53Aull);
  ExpectPlace(m.requests[0].place, {5, 0, false, true, false, 0}, "buffalo");
  // A model that is not in the catalog is spawned as a plain car.
  m.r.game.model = 0x1122334455667788ull;
  m.Run("Clone last car (model)");
  ASSERT_EQ(m.requests.size(), 2u);
  EXPECT_EQ(m.requests[1].model, 0x1122334455667788ull);
  ExpectPlace(m.requests[1].place, {5, 0, false, true, false, 0}, "plain car");
}

TEST(VehicleMenu, CloneLastCarNeedsACarAndAPlayer) {
  MenuSpawnRig m;
  m.r.game.car = {};  // on foot, no last car
  m.Run("Clone last car (model)");
  EXPECT_TRUE(m.requests.empty());
  m.r.game.car = kCarA;
  m.r.game.ped = {};  // a car, but no player ped
  m.Run("Clone last car (model)");
  EXPECT_TRUE(m.requests.empty());
}

TEST(VehicleMenu, SpawnSavedCarSpawnsTheSlot) {
  MenuSpawnRig m;
  m.Run("Spawn saved car");
  EXPECT_TRUE(m.requests.empty());
  EXPECT_EQ(m.logs, (std::vector<std::string>{"Empty"}));
  m.r.garage.Load(1, 0x9132B1FA6B156C7Cull);
  m.Run("Spawn saved car");
  ASSERT_EQ(m.requests.size(), 1u);
  EXPECT_EQ(m.requests[0].model, 0x9132B1FA6B156C7Cull);
  m.r.game.ped = {};
  m.Run("Spawn saved car");
  EXPECT_EQ(m.requests.size(), 1u);
}
