// SPDX-License-Identifier: GPL-3.0-or-later
// Vehicle Menu > Drift (src/features/drift.h): the page's rows, the Extras link, the preset / slider coupling, and
// the per-tick glue against a fake game (grip sent and given back, pushes, idle cases, missing natives, the checks).
#include <gtest/gtest.h>

#include <algorithm>
#include <bit>
#include <functional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "drift.h"
#include "drift_hashes.h"
#include "drift_math.h"
#include "drive_input.h"
#include "hashes.h"
#include "invoke.h"
#include "native_queue.h"
#include "natives.h"
#include "registry.h"
#include "vehicle.h"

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
constexpr uint64_t kBoatModel = 0xB0A7, kTrainModel = 0x7EA1;

struct FakeGame {
  std::vector<Recorded> calls;
  EntityHandle ped = kPed;
  EntityHandle car = kCar;
  bool exists = true;
  uint64_t model = 0xC0FFEE;
  bool bike = false;
  int32_t seat = -1;
  Vector3 local{0, 20, 0};  // GET_ENTITY_SPEED_VECTOR (relative)
  Vector3 world{0, 20, 0};  // GET_ENTITY_SPEED_VECTOR (world)
  float heading = 0;
  int32_t timer = 5000;     // GET_GAME_TIMER (ms); Rig::Ticks advances it
  float max_speed = 50;     // GET_VEHICLE_ESTIMATED_MAX_SPEED
  bool on_wheels = true;
  bool in_air = false;
  std::set<uint64_t> missing;  // hashes the invoker refuses (not in the native map)
};
FakeGame* g_game = nullptr;

uint64_t F(float f) { return std::bit_cast<uint32_t>(f); }
float AsF(uint64_t s) { return std::bit_cast<float>(uint32_t(s)); }

bool FakeInvoker(uint64_t h, NativeArgs& args, uint64_t (&ret)[detail::kRetSlots]) noexcept {
  FakeGame& g = *g_game;
  if (g.missing.contains(h)) return false;
  g.calls.push_back({h, std::vector<uint64_t>(args.slots(), args.slots() + args.count())});
  auto vec = [&](Vector3 v) {
    ret[0] = F(v.x) | (F(v.y) << 32);
    ret[1] = F(v.z);
  };
  if (h == kPlayerPedId) {
    ret[0] = g.ped.lo;
    ret[1] = g.ped.hi;
  } else if (h == hash::GET_VEHICLE_PED_IS_USING) {
    ret[0] = g.car.lo;
    ret[1] = g.car.hi;
  } else if (h == hash::DOES_ENTITY_EXIST) {
    ret[0] = g.exists;
  } else if (h == hash::GET_ENTITY_MODEL) {
    ret[0] = g.model;
  } else if (h == hash::IS_THIS_MODEL_A_BOAT) {
    ret[0] = args.slots()[0] == kBoatModel;
  } else if (h == hash::IS_THIS_MODEL_A_TRAIN) {
    ret[0] = args.slots()[0] == kTrainModel;
  } else if (h == hash::IS_PED_ON_ANY_BIKE) {
    ret[0] = g.bike;
  } else if (h == hash::GET_SEAT_PED_IS_USING) {
    ret[0] = uint32_t(g.seat);
  } else if (h == hash::GET_ENTITY_SPEED_VECTOR) {
    vec(args.slots()[2] ? g.local : g.world);
  } else if (h == hash::GET_ENTITY_HEADING) {
    ret[0] = F(g.heading);
  } else if (h == hash::GET_GAME_TIMER) {
    ret[0] = uint32_t(g.timer);
  } else if (h == hash::GET_VEHICLE_ESTIMATED_MAX_SPEED) {
    ret[0] = F(g.max_speed);
  } else if (h == hash::IS_VEHICLE_ON_ALL_WHEELS) {
    ret[0] = g.on_wheels;
  } else if (h == hash::IS_ENTITY_IN_AIR) {
    ret[0] = g.in_air;
  }
  return true;
}

struct Rig {
  FakeGame game;
  GarageSlots garage;
  std::vector<std::function<void()>> jobs;
  FeatureRegistry reg{[this](std::function<void()> j) { jobs.push_back(std::move(j)); }};
  uint64_t now = 1000;
  std::vector<std::string> logs;
  Rig() {
    g_game = &game;
    SetInvoker(&FakeInvoker);
    SetNativeLogSink([this](std::string_view s) { logs.emplace_back(s); });
    PublishDriveInput({});
    AddVehicleMenu(reg, garage);
  }
  ~Rig() {
    PublishDriveInput({});
    SetNativeLogSink({});
    SetInvoker(nullptr);
    g_game = nullptr;
  }
  void Pump() {
    auto run = std::move(jobs);
    jobs.clear();
    for (auto& j : run) j();
  }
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
  void Toggle(int id, bool on) { Send(id, ItemKind::Toggle, on, 0, 0); }
  void Pick(int id, size_t i) { Send(id, ItemKind::List, false, 0, i); }
  void Ticks(int n) {
    for (int i = 0; i < n; ++i) {
      now += 16;
      game.timer += 16;
      reg.Tick(now);
    }
  }
  int Id(std::string_view label, std::string_view page = {}) const {
    const int id = reg.Find(label, page);
    EXPECT_NE(id, 0) << label;
    return id;
  }
  std::string Info(std::string_view label, std::string_view page) const { return reg.row(Id(label, page)).info(); }
  // The grip values sent to `car`, in order.
  std::vector<float> Grips(EntityHandle car = kCar) const {
    std::vector<float> out;
    for (const auto& c : game.calls)
      if (c.hash == hash::SET_VEHICLE_FRICTION_OVERRIDE && c.slots[0] == car.lo && c.slots[1] == car.hi)
        out.push_back(AsF(c.slots[2]));
    return out;
  }
  // The unnamed grip switch values (true / false) sent to `car`, in order.
  std::vector<bool> Switches(EntityHandle car = kCar) const {
    std::vector<bool> out;
    for (const auto& c : game.calls)
      if (c.hash == hash::UNNAMED_GRIP_SWITCH && c.slots[0] == car.lo && c.slots[1] == car.hi) out.push_back(c.slots[2] != 0);
    return out;
  }
  // The velocities sent with SET_ENTITY_VELOCITY, in order.
  std::vector<Vector3> Velocities() const {
    std::vector<Vector3> out;
    for (const auto& c : game.calls)
      if (c.hash == hash::SET_ENTITY_VELOCITY) out.push_back({AsF(c.slots[2]), AsF(c.slots[2] >> 32), AsF(c.slots[3])});
    return out;
  }
  size_t Logged(std::string_view part) const {
    return size_t(std::count_if(logs.begin(), logs.end(), [part](const std::string& l) { return l.find(part) != std::string::npos; }));
  }
  size_t Count(uint64_t h) const {
    return size_t(std::count_if(game.calls.begin(), game.calls.end(), [h](const Recorded& c) { return c.hash == h; }));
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

// A handbrake tap steering right at 20 m/s, full throttle: a right-hand slide.
void Flick() {
  DriveInput in;
  in.throttle = 1;
  in.steer = 0.8f;
  in.handbrake = true;
  PublishDriveInput(in);
}

// Holding the slide: full throttle, a little counter-steer, the handbrake let go.
void Hold() {
  DriveInput in;
  in.throttle = 1;
  in.steer = -0.2f;
  PublishDriveInput(in);
}

// Drift mode on, a tick of driving (the car is picked up; a handbrake already held then would not count), a handbrake
// tap, then `n` ticks of holding.
void StartSlide(Rig& r, int n = 20) {
  r.Toggle(r.Id("Drift mode", "Drift"), true);
  PublishDriveInput({});
  r.Ticks(1);
  Flick();
  r.Ticks(1);
  Hold();
  r.Ticks(n);
}

float Len(Vector3 v) { return std::hypot(v.x, v.y); }

}  // namespace

TEST(DriftPage, PageRowsInOrder) {
  Rig r;
  Menu m = BuildMenu(r.reg);
  const Page& vp = SubPage(m, m.GetPage(0), "Vehicle Menu");
  const auto labels = Labels(vp);
  const auto handling = std::find(labels.begin(), labels.end(), "Handling" + std::string(kUnavailableSuffix));
  ASSERT_NE(handling, labels.end());
  ASSERT_NE(handling + 1, labels.end());
  EXPECT_EQ(*(handling + 1), "Drift");  // right after Handling
  const Page& dp = SubPage(m, vp, "Drift");
  EXPECT_EQ(Labels(dp), (std::vector<std::string>{"Status", "Drift mode", "Preset", "Angle", "Counter-steer assist",
                                                  "Grip balance", "Power in drift", "Handbrake entry",
                                                  "Steering lock" + std::string(kUnavailableSuffix),
                                                  "Checks (testing)"}));
  EXPECT_EQ(Labels(SubPage(m, dp, "Checks (testing)")),
            (std::vector<std::string>{"Grip test (friction)", "Grip test (unnamed)", "Drift uses grip from",
                                      "Steer bias test", "Rear push test", "Force scale (%)", "Readout"}));
  // Preset starts on Street, and the sliders hold Street's values.
  const drift::DriftSettings street = drift::PresetSettings(drift::DriftPreset::Street);
  EXPECT_EQ(r.reg.row(r.Id("Preset", "Drift")).init.index, 1u);
  EXPECT_EQ(r.reg.row(r.Id("Angle", "Drift")).init.value, street.angle);
  EXPECT_EQ(r.reg.row(r.Id("Counter-steer assist", "Drift")).init.value, street.assist);
  EXPECT_EQ(r.reg.row(r.Id("Grip balance", "Drift")).init.value, street.balance);
  EXPECT_EQ(r.reg.row(r.Id("Power in drift", "Drift")).init.value, street.power);
  EXPECT_TRUE(r.reg.row(r.Id("Handbrake entry", "Drift")).init.on);
  // Config keys; the grip lever choice and the checks are not saved.
  EXPECT_EQ(r.reg.row(r.Id("Preset", "Drift")).config_key, "vehicleDriftPreset");
  EXPECT_EQ(r.reg.row(r.Id("Angle", "Drift")).config_key, "vehicleDriftAngle");
  EXPECT_EQ(r.reg.row(r.Id("Counter-steer assist", "Drift")).config_key, "vehicleDriftAssist");
  EXPECT_EQ(r.reg.row(r.Id("Grip balance", "Drift")).config_key, "vehicleDriftBalance");
  EXPECT_EQ(r.reg.row(r.Id("Power in drift", "Drift")).config_key, "vehicleDriftPower");
  EXPECT_EQ(r.reg.row(r.Id("Handbrake entry", "Drift")).config_key, "vehicleDriftHandbrake");
  EXPECT_EQ(r.reg.row(r.Id("Drift mode", "Drift")).config_key, "");  // the Extras row carries the key
  for (const char* label : {"Grip test (friction)", "Grip test (unnamed)", "Drift uses grip from", "Steer bias test"})
    EXPECT_EQ(r.reg.row(r.Id(label, "Checks (testing)")).config_key, "") << label;
}

TEST(DriftPage, ExtrasRowKeepsLabelAndKey) {
  Rig r;
  const RowSpec& s = r.reg.row(r.Id("Drift mode (low tyre grip)", "Extras"));
  EXPECT_EQ(s.kind, ItemKind::Toggle);
  EXPECT_EQ(s.config_key, "extrasDriftMode");
  EXPECT_TRUE(s.available());
  EXPECT_EQ(s.shared, r.reg.row(r.Id("Drift mode", "Drift")).shared);
  EXPECT_FALSE(s.shared.empty());
}

TEST(DriftPage, ExtrasAndPageToggleShared) {
  Rig r;
  const int extras = r.Id("Drift mode (low tyre grip)", "Extras"), page = r.Id("Drift mode", "Drift");
  r.Toggle(extras, true);
  EXPECT_TRUE(r.reg.Value(page).on);
  EXPECT_TRUE(r.reg.IsTicking(extras));
  EXPECT_FALSE(r.reg.IsTicking(page));  // one of them ticks
  EXPECT_EQ(r.Info("Status", "Drift"), "Ready: tap the handbrake while steering (30+ km/h)");
  r.Toggle(page, false);
  EXPECT_FALSE(r.reg.Value(extras).on);
  EXPECT_FALSE(r.reg.AnyTicking());
  EXPECT_EQ(r.Info("Status", "Drift"), "Off");
}

TEST(DriftPage, PresetSetsSliders) {
  Rig r;
  const RowSpec& preset = r.reg.row(r.Id("Preset", "Drift"));
  ASSERT_TRUE(bool(preset.sets));
  RowValue v;
  v.index = 0;  // Beginner
  const auto sets = preset.sets(v);
  const drift::DriftSettings b = drift::PresetSettings(drift::DriftPreset::Beginner);
  ASSERT_EQ(sets.size(), 4u);
  EXPECT_EQ(sets[0].id, r.Id("Angle", "Drift"));
  EXPECT_EQ(sets[0].value.value, b.angle);
  EXPECT_EQ(sets[1].id, r.Id("Counter-steer assist", "Drift"));
  EXPECT_EQ(sets[1].value.value, b.assist);
  EXPECT_EQ(sets[2].id, r.Id("Grip balance", "Drift"));
  EXPECT_EQ(sets[2].value.value, b.balance);
  EXPECT_EQ(sets[3].id, r.Id("Power in drift", "Drift"));
  EXPECT_EQ(sets[3].value.value, b.power);
  v.index = 3;  // Custom keeps the sliders
  EXPECT_TRUE(preset.sets(v).empty());
}

TEST(DriftPage, SliderSetsCustom) {
  Rig r;
  for (const char* label : {"Angle", "Counter-steer assist", "Grip balance", "Power in drift"}) {
    const RowSpec& s = r.reg.row(r.Id(label, "Drift"));
    ASSERT_TRUE(bool(s.sets)) << label;
    const auto sets = s.sets(RowValue{});
    ASSERT_EQ(sets.size(), 1u) << label;
    EXPECT_EQ(sets[0].id, r.Id("Preset", "Drift"));
    EXPECT_EQ(sets[0].value.index, 3u);  // Custom
  }
}

TEST(DriftPage, SteeringLockDisabledWithReason) {
  Rig r;
  const RowSpec& s = r.reg.row(r.Id("Steering lock", "Drift"));
  EXPECT_FALSE(s.available());
  EXPECT_EQ(s.unavailable, kSteeringLockReason);
}

// ---- the slide ----

TEST(DriftGlue, AHandbrakeTapHoldsTheSlideWithoutTouchingTheGrip) {
  Rig r;
  StartSlide(r);
  const auto v = r.Velocities();
  ASSERT_GE(v.size(), 20u);
  EXPECT_GT(r.Count(hash::APPLY_FORCE_TO_ENTITY), 0u);
  for (const auto& c : r.game.calls)
    if (c.hash == hash::APPLY_FORCE_TO_ENTITY) EXPECT_EQ(c.slots.size(), 13u);  // the couple's call shape
  // A right-hand slide at heading 0: the velocity is turned to the left of the nose (x < 0), the climb kept.
  EXPECT_LT(v.back().x, 0.0f);
  EXPECT_GT(v.back().y, 0.0f);
  EXPECT_FLOAT_EQ(v.back().z, r.game.world.z);
  // No grip lever is chosen: no grip native is sent.
  EXPECT_TRUE(r.Grips().empty());
  EXPECT_TRUE(r.Switches().empty());
  EXPECT_EQ(r.Count(hash::UNNAMED_GRIP_LEVEL), 0u);
  EXPECT_NE(r.Info("Status", "Drift").find("Drifting"), std::string::npos) << r.Info("Status", "Drift");
  EXPECT_EQ(r.Logged("drift: start (handbrake) at 72 km/h"), 1u);
}

// A slide steered right turns the nose right: the front push goes right (+x in the car's frame), the rear one left.
TEST(DriftGlue, TheCoupleTurnsTheNoseTheWayTheSlideGoes) {
  Rig r;
  StartSlide(r, 5);
  std::vector<float> front, rear;
  for (const auto& c : r.game.calls) {
    if (c.hash != hash::APPLY_FORCE_TO_ENTITY) continue;
    // (car lo, car hi, type, force x|y, force z, offset x|y, ...): the offset's y says front (+) or rear (-).
    (AsF(c.slots[5] >> 32) > 0 ? front : rear).push_back(AsF(c.slots[3]));
  }
  ASSERT_FALSE(front.empty());
  ASSERT_EQ(front.size(), rear.size());
  EXPECT_GT(front.back(), 0.0f);
  EXPECT_LT(rear.back(), 0.0f);
}

// A grip test pauses Drift, and Drift's own cut on the other lever goes back at once.
TEST(DriftChecks, AGripTestGivesBackDriftsOtherLever) {
  Rig r;
  r.Pick(r.Id("Drift uses grip from", "Checks (testing)"), 1);
  StartSlide(r);
  ASSERT_LT(r.Grips().back(), 1.0f);
  r.Pick(r.Id("Grip test (unnamed)", "Checks (testing)"), 1);
  r.Ticks(1);
  EXPECT_EQ(r.Grips().back(), 1.0f);
  EXPECT_TRUE(r.Switches().back());
}

// On a slope the held velocity keeps the car's horizontal speed, not the speed along its tilted frame.
TEST(DriftGlue, ASlopeAddsNoSpeed) {
  Rig r;
  r.Send(r.Id("Power in drift", "Drift"), ItemKind::Slider, false, 0, 0);
  r.game.local = {0, 21.28f, 0};  // 20 m/s level, climbing 20 degrees: the car's own frame reads more
  r.game.world = {0, 20, 7.28f};
  StartSlide(r, 5);
  EXPECT_NEAR(Len(r.Velocities().back()), 20.0f, 1e-3f);
  EXPECT_FLOAT_EQ(r.Velocities().back().z, 7.28f);
}

// A handbrake already held when the car is picked up (or after a pause) is not a tap: it must be let go first.
TEST(DriftGlue, AHandbrakeHeldBeforehandIsNotATap) {
  Rig r;
  r.Toggle(r.Id("Drift mode", "Drift"), true);
  Flick();
  r.Ticks(10);
  EXPECT_TRUE(r.Velocities().empty());
  PublishDriveInput({});
  r.Ticks(1);
  Flick();
  r.Ticks(1);
  EXPECT_EQ(r.Logged("drift: start (handbrake)"), 1u);
}

TEST(DriftGlue, TheVelocityIsSentInTheWorldFrame) {
  Rig r;
  r.game.heading = 90;  // facing west: forward is -x
  r.game.world = {-20, 0, -1.5f};
  StartSlide(r, 5);
  const auto v = r.Velocities();
  ASSERT_FALSE(v.empty());
  EXPECT_NEAR(v.back().x, -20.0f, 1.0f);  // still mostly forward
  EXPECT_LT(v.back().y, 0.0f);            // turned to the left of the nose: south of west
  EXPECT_FLOAT_EQ(v.back().z, -1.5f);
}

// The in-game complaint: slides started by themselves. Without the handbrake, hard driving sends nothing.
TEST(DriftGlue, HardDrivingWithoutTheHandbrakeSendsNothing) {
  Rig r;
  r.Toggle(r.Id("Drift mode", "Drift"), true);
  for (int i = 0; i < 20; ++i) {
    DriveInput in;
    in.throttle = (i % 2) ? 1.0f : 0.0f;
    in.steer = (i % 2) ? 1.0f : -1.0f;
    PublishDriveInput(in);
    r.game.local = {(i % 2) ? 6.0f : -6.0f, 18, 0};  // the tail stepping out both ways
    r.Ticks(6);
  }
  EXPECT_TRUE(r.Velocities().empty());
  EXPECT_EQ(r.Count(hash::APPLY_FORCE_TO_ENTITY), 0u);
  EXPECT_TRUE(r.Grips().empty());
  EXPECT_EQ(r.Logged("drift: start"), 0u);
  EXPECT_NE(r.Info("Status", "Drift").find("Ready"), std::string::npos);
}

TEST(DriftGlue, StraightenedAndLiftedEndsAndLogsIt) {
  Rig r;
  StartSlide(r, 45);
  PublishDriveInput({});
  r.game.local = {0, 20, 0};
  r.Ticks(40);
  EXPECT_EQ(r.Logged("drift: end (straightened and lifted)"), 1u);
  const size_t calls = r.Velocities().size();
  r.Ticks(20);
  EXPECT_EQ(r.Velocities().size(), calls);  // nothing more is held
}

TEST(DriftGlue, OffStopsEverything) {
  Rig r;
  StartSlide(r);
  r.Toggle(r.Id("Drift mode", "Drift"), false);
  EXPECT_EQ(r.Logged("drift: end (Drift mode off)"), 1u);
  const size_t calls = r.game.calls.size();
  r.Ticks(30);
  EXPECT_EQ(r.game.calls.size(), calls);
}

// ---- the grip levers ----

TEST(DriftGlue, FrictionLeverCutsDuringTheSlideAndRestores) {
  Rig r;
  r.Pick(r.Id("Drift uses grip from", "Checks (testing)"), 1);
  StartSlide(r);
  ASSERT_FALSE(r.Grips().empty());
  EXPECT_LT(r.Grips().back(), 1.0f);
  EXPECT_GE(r.Grips().back(), 0.4f - 1e-6f);
  r.Toggle(r.Id("Drift mode", "Drift"), false);
  EXPECT_EQ(r.Grips().back(), 1.0f);
}

TEST(DriftGlue, UnnamedLeverSwitchesOnDuringTheSlideAndOff) {
  Rig r;
  r.Pick(r.Id("Drift uses grip from", "Checks (testing)"), 2);
  StartSlide(r);
  ASSERT_FALSE(r.Switches().empty());
  EXPECT_TRUE(r.Switches().back());
  EXPECT_GT(r.Count(hash::UNNAMED_GRIP_LEVEL), 0u);
  EXPECT_TRUE(r.Grips().empty());
  r.Toggle(r.Id("Drift mode", "Drift"), false);
  EXPECT_FALSE(r.Switches().back());
}

TEST(DriftGlue, ChangingTheLeverGivesTheOldOneBack) {
  Rig r;
  const int lever = r.Id("Drift uses grip from", "Checks (testing)");
  r.Pick(lever, 1);
  StartSlide(r);
  ASSERT_LT(r.Grips().back(), 1.0f);
  r.Pick(lever, 0);
  EXPECT_EQ(r.Grips().back(), 1.0f);
}

TEST(DriftGlue, ResetAllRestores) {
  Rig r;
  r.Pick(r.Id("Drift uses grip from", "Checks (testing)"), 1);
  StartSlide(r);
  ASSERT_LT(r.Grips().back(), 1.0f);
  EXPECT_GE(r.reg.ResetAll(), 1u);
  EXPECT_EQ(r.Grips().back(), 1.0f);
}

TEST(DriftGlue, CarChangeRestoresOldCar) {
  Rig r;
  r.Pick(r.Id("Drift uses grip from", "Checks (testing)"), 1);
  StartSlide(r);
  ASSERT_LT(r.Grips(kCar).back(), 1.0f);
  r.game.car = kCar2;
  PublishDriveInput({});
  r.Ticks(1);
  EXPECT_EQ(r.Grips(kCar).back(), 1.0f);  // the old car gets its grip back
  EXPECT_TRUE(r.Grips(kCar2).empty());    // the new one starts clean
  EXPECT_EQ(r.Logged("drift: end (changed car)"), 1u);
  // Leaving the car mid-slide gives the grip back too.
  Flick();
  r.Ticks(1);
  Hold();
  r.Ticks(20);
  ASSERT_LT(r.Grips(kCar2).back(), 1.0f);
  r.game.car = {};
  r.Ticks(1);
  EXPECT_EQ(r.Grips(kCar2).back(), 1.0f);
  EXPECT_EQ(r.Info("Status", "Drift"), "Get in a car");
}

TEST(DriftGlue, MissingFrictionNativeKeepsTheHold) {
  Rig r;
  r.game.missing.insert(hash::SET_VEHICLE_FRICTION_OVERRIDE);
  r.Pick(r.Id("Drift uses grip from", "Checks (testing)"), 1);
  StartSlide(r);
  EXPECT_FALSE(r.Velocities().empty());  // the slide is held without the grip
  EXPECT_EQ(r.Logged("drift: missed SET_VEHICLE_FRICTION_OVERRIDE"), 1u);
  r.Toggle(r.Id("Drift mode", "Drift"), false);  // and turning off does not crash or retry
}

TEST(DriftGlue, MissingUnnamedNativesKeepTheHold) {
  Rig r;
  r.game.missing.insert(hash::UNNAMED_GRIP_LEVEL);
  r.Pick(r.Id("Drift uses grip from", "Checks (testing)"), 2);
  StartSlide(r);
  EXPECT_FALSE(r.Velocities().empty());
  EXPECT_TRUE(r.Switches().empty());  // the switch is never turned on without its level
  EXPECT_EQ(r.Logged("drift: missed _0x119635536CC86D8E"), 1u);
}

// ---- where Drift does nothing ----

TEST(DriftGlue, BoatBikeTrainIdleWithStatus) {
  struct Case {
    uint64_t model;
    bool bike;
    const char* status;
  };
  for (const Case& c : {Case{kBoatModel, false, "Not on a boat (cars only)"},
                        Case{kTrainModel, false, "Not on a train (cars only)"},
                        Case{0x1234, true, "Not on a bike (cars only)"}}) {
    Rig r;
    r.game.model = c.model;
    r.game.bike = c.bike;
    StartSlide(r);
    EXPECT_TRUE(r.Velocities().empty()) << c.status;
    EXPECT_EQ(r.Count(hash::APPLY_FORCE_TO_ENTITY), 0u) << c.status;
    EXPECT_EQ(r.Info("Status", "Drift"), c.status);
  }
}

TEST(DriftGlue, TheWholeModelKeyReachesTheModelNatives) {
  // A key with high bits set is not cut to 32 bits on its way to IS_THIS_MODEL_A_BOAT / _TRAIN.
  for (uint64_t key : {0x9132B1FA00000000ull | kBoatModel, 0x9132B1FA00000000ull | kTrainModel}) {
    Rig r;
    r.game.model = key;
    StartSlide(r);
    uint64_t seen = 0;
    for (const auto& c : r.game.calls)
      if (c.hash == hash::IS_THIS_MODEL_A_BOAT) seen = c.slots[0];
    EXPECT_EQ(seen, key);
  }
}

TEST(DriftGlue, BikeSeenAfterGettingOnIdles) {
  // GET_VEHICLE_PED_IS_USING names the bike before the rider sits on it: IS_PED_ON_ANY_BIKE turns true later.
  Rig r;
  r.Toggle(r.Id("Drift mode", "Drift"), true);
  r.Ticks(3);
  r.game.bike = true;
  Flick();
  r.Ticks(1);
  Hold();
  r.Ticks(20);
  EXPECT_TRUE(r.Velocities().empty());
  EXPECT_EQ(r.Info("Status", "Drift"), "Not on a bike (cars only)");
}

TEST(DriftGlue, NotDriverIdle) {
  Rig r;
  r.game.seat = 0;
  StartSlide(r);
  EXPECT_TRUE(r.Velocities().empty());
  EXPECT_EQ(r.Info("Status", "Drift"), "Only the driver can drift");
}

TEST(DriftGlue, InTheAirNothingIsPushed) {
  Rig r;
  r.Toggle(r.Id("Drift mode", "Drift"), true);
  r.Ticks(1);
  Flick();
  r.Ticks(1);
  r.game.on_wheels = false;
  r.game.in_air = true;
  const size_t calls = r.Velocities().size(), pushes = r.Count(hash::APPLY_FORCE_TO_ENTITY);
  Hold();
  r.Ticks(20);
  EXPECT_EQ(r.Velocities().size(), calls);
  EXPECT_EQ(r.Count(hash::APPLY_FORCE_TO_ENTITY), pushes);
}

TEST(DriftGlue, MissingBikeCheckTreatsAsCar) {
  Rig r;
  r.game.missing.insert(hash::IS_PED_ON_ANY_BIKE);
  StartSlide(r);
  EXPECT_FALSE(r.Velocities().empty());
}

TEST(DriftGlue, NoGameTimePassedSkipsTheTick) {
  // Two script ticks in one game frame (or a pause): the second sends nothing.
  Rig r;
  StartSlide(r, 10);
  const size_t pushes = r.Count(hash::APPLY_FORCE_TO_ENTITY), held = r.Velocities().size();
  for (int i = 0; i < 10; ++i) r.reg.Tick(r.now += 16);  // the game clock does not move
  EXPECT_EQ(r.Count(hash::APPLY_FORCE_TO_ENTITY), pushes);
  EXPECT_EQ(r.Velocities().size(), held);
}

// ---- settings ----

TEST(DriftGlue, PowerAddsSpeedUnderTheTopSpeedOnly) {
  {
    Rig r;  // top speed 50 m/s: the speed is kept and grows
    StartSlide(r);
    EXPECT_GT(Len(r.Velocities().back()), 20.0f);
  }
  {
    Rig r;  // 20 m/s is past 90 % of a 21 m/s top speed: no speed added
    r.game.max_speed = 21;
    StartSlide(r);
    EXPECT_NEAR(Len(r.Velocities().back()), 20.0f, 1e-3f);
  }
  {
    Rig r;  // Power in drift 0: no speed added
    r.Send(r.Id("Power in drift", "Drift"), ItemKind::Slider, false, 0, 0);
    StartSlide(r);
    EXPECT_NEAR(Len(r.Velocities().back()), 20.0f, 1e-3f);
  }
}

TEST(DriftGlue, HandbrakeEntryOffIgnoresTheHandbrake) {
  Rig r;
  r.Toggle(r.Id("Handbrake entry", "Drift"), false);
  StartSlide(r);
  EXPECT_TRUE(r.Velocities().empty());
  EXPECT_NE(r.Info("Status", "Drift").find("stab the throttle"), std::string::npos);
}

TEST(DriftGlue, AssistOffNeverTurnsTheCar) {
  Rig r;
  r.Send(r.Id("Counter-steer assist", "Drift"), ItemKind::Slider, false, 0, 0);
  StartSlide(r);
  EXPECT_FALSE(r.Velocities().empty());
  EXPECT_EQ(r.Count(hash::APPLY_FORCE_TO_ENTITY), 0u);
}

// ---- the checks ----

TEST(DriftChecks, FrictionTestSetsAndRestores) {
  Rig r;
  const int id = r.Id("Grip test (friction)", "Checks (testing)");
  r.Pick(id, 2);  // 0.6
  ASSERT_FALSE(r.Grips().empty());
  EXPECT_FLOAT_EQ(r.Grips().back(), 0.6f);
  r.Ticks(40);
  EXPECT_FLOAT_EQ(r.Grips().back(), 0.6f);
  r.Pick(id, 0);
  EXPECT_FLOAT_EQ(r.Grips().back(), 1.0f);
  // Leaving the car with the test on gives that car its grip back; the next car gets the test.
  r.Pick(id, 5);  // 0.0
  r.game.car = {};
  r.Ticks(40);
  EXPECT_FLOAT_EQ(r.Grips(kCar).back(), 1.0f);
  r.game.car = kCar2;
  r.Ticks(40);
  EXPECT_FLOAT_EQ(r.Grips(kCar2).back(), 0.0f);
  EXPECT_FLOAT_EQ(r.Grips(kCar).back(), 1.0f);
}

TEST(DriftChecks, UnnamedTestSetsAndRestores) {
  Rig r;
  const int id = r.Id("Grip test (unnamed)", "Checks (testing)");
  r.Pick(id, 3);  // on, level 2
  ASSERT_FALSE(r.Switches().empty());
  EXPECT_TRUE(r.Switches().back());
  float level = -1;
  for (const auto& c : r.game.calls)
    if (c.hash == hash::UNNAMED_GRIP_LEVEL) level = AsF(c.slots[2]);
  EXPECT_FLOAT_EQ(level, 2.0f);
  r.Pick(id, 0);
  EXPECT_FALSE(r.Switches().back());
  // Leaving the car with the test on: that car's switch off.
  r.Pick(id, 1);
  r.game.car = {};
  r.Ticks(40);
  EXPECT_FALSE(r.Switches(kCar).back());
}

TEST(DriftChecks, AGripCheckPausesDrift) {
  Rig r;
  r.Pick(r.Id("Grip test (friction)", "Checks (testing)"), 3);
  StartSlide(r);
  EXPECT_TRUE(r.Velocities().empty());
  EXPECT_EQ(r.Info("Status", "Drift"), "A grip check is on (Checks): Drift paused");
  r.Toggle(r.Id("Drift mode", "Drift"), false);
  EXPECT_FLOAT_EQ(r.Grips().back(), 0.4f);  // the check keeps its grip until it is turned off
}

TEST(DriftChecks, SteerBiasTestSetsAndRestores) {
  Rig r;
  const int id = r.Id("Steer bias test", "Checks (testing)");
  auto sent = [&] {
    std::vector<float> out;
    for (const auto& c : r.game.calls)
      if (c.hash == hash::SET_VEHICLE_STEER_BIAS) out.push_back(AsF(c.slots[2]));
    return out;
  };
  r.Pick(id, 1);  // +0.3
  ASSERT_FALSE(sent().empty());
  EXPECT_FLOAT_EQ(sent().back(), 0.3f);
  r.Pick(id, 0);
  EXPECT_FLOAT_EQ(sent().back(), 0.0f);
  // Leaving the car with the test on: that car's bias back to 0.
  r.Pick(id, 3);  // +1.0
  r.game.calls.clear();
  r.game.car = {};
  r.Ticks(20);
  ASSERT_EQ(sent().size(), 1u);
  EXPECT_FLOAT_EQ(sent()[0], 0.0f);
}

TEST(DriftChecks, RearPushTestPushesOnce) {
  Rig r;
  r.Pick(r.Id("Rear push test", "Checks (testing)"), 0);
  EXPECT_EQ(r.Count(hash::APPLY_FORCE_TO_ENTITY), 30u);  // 15 couples of two pushes
  EXPECT_FALSE(r.reg.AnyTicking());
}
