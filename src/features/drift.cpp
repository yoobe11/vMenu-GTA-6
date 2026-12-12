// SPDX-License-Identifier: GPL-3.0-or-later
// Vehicle Menu > Drift (drift.h), reworked after the first in-game test (slides started by themselves, the grip
// settings changed nothing, a slide could not be held or steered). Each script tick while Drift mode is on, for the
// car the player drives:
//   read   GET_ENTITY_SPEED_VECTOR (its own frame and the world's), GET_ENTITY_HEADING (yaw rate = change / time
//          between samples), GET_GAME_TIMER (that time: a tick with no game time passed is skipped),
//          IS_VEHICLE_ON_ALL_WHEELS / IS_ENTITY_IN_AIR, and the driver's inputs (drive_input.h);
//   run    the model (drift_math.h): a slide only on the driver's request; throttle = angle, stick = turn;
//   send   SET_ENTITY_VELOCITY (the slide's direction held at the throttle's angle, plus the speed kept), a yaw couple
//          of two APPLY_FORCE_TO_ENTITY pushes (the turn the stick asks for), and, only if the Checks page picks
//          one, a grip lever (SET_VEHICLE_FRICTION_OVERRIDE, or the unnamed grip switch and level).
// The slide is held by the velocity, so it works with the tyres at full grip: the in-game test showed the friction
// native did not change the grip. Every grip it changed goes back (friction 1.0, the unnamed switch off) when Drift
// mode is turned off, when the player leaves or changes car, when the car is not one it may drift (boat, train,
// bike, a passenger seat), and on unload (ResetAll). No game memory is written: only natives through the hash map.
// Two are inferred and two unnamed, all approved by the user (drift_hashes.h); a native missing from the map logs
// "drift: missed <name>" once and only what needs it stops. Each slide logs one start and one end line with its cause.
// Call shapes: SET_ENTITY_VELOCITY and the force type 1 follow Worldsmith (worldsmith by worldsmithh,
// GPL-3.0-or-later; toggles.rs:964-988); the rest follow the NativeDB (ScriptHook VI, CC BY 4.0).
#include "drift.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <mutex>
#include <optional>
#include <string_view>
#include <utility>

#include "drift_hashes.h"
#include "drift_math.h"
#include "drive_input.h"
#include "hashes.h"
#include "invoke.h"
#include "native_queue.h"
#include "rows.h"

namespace leonida::features {

using drift::DriftOutput;
using drift::DriftPreset;
using drift::DriftSample;
using drift::DriftSettings;

namespace {

constexpr double kPi = 3.14159265358979323846;
// The yaw couple: two equal and opposite sideways pushes 1.5 m ahead of and behind the centre. Force type 1 with
// isForceRel scales by the car's mass (the NativeDB's parameter names; Worldsmith's type 1 on toggles.rs:988), so a
// push is a velocity change and the turn is about the same for a hatchback and a truck. The Force scale row (Checks)
// tunes it in the game.
constexpr float kCoupleArm = 1.5f;        // m
constexpr double kInertiaK2 = 2.2;        // m^2, a car's yaw inertia / mass
constexpr double kMaxPushPerCall = 0.25;  // m/s, the most one push may change the velocity
constexpr int kForceType = 1;             // Worldsmith toggles.rs:988
constexpr double kResendS = 0.5;          // a changed grip is sent again this often
constexpr double kGripEpsilon = 0.004;    // a smaller change is not sent
constexpr double kFrictionCut = 0.6;      // friction at a full grip cut: 1 - this
constexpr double kLevelMax = 3.0;         // unnamed grip level at a full grip cut
constexpr uint32_t kCheckMs = 100;        // the steer bias check's re-send interval
constexpr uint32_t kGripCheckMs = 500;    // the grip checks' re-send interval
constexpr double kMaxSpeedShare = 0.9;    // the speed push stops at this share of the car's top speed
constexpr double kPushTestAccel = 3.0;    // rad/s^2 for the Rear push test, 0.25 s of it

enum class Kind { Unknown, Car, Boat, Train, Bike };
// The grip lever Drift mode uses (Checks > Drift uses grip from); None until an in-game check shows one works.
enum class Lever { None = 0, Friction = 1, Unnamed = 2 };

bool NoCar(EntityHandle h) { return h.lo == 0; }

// A native whose return is not needed, but whether it ran is: false when the invoker refused it (not in the map).
template <class... A>
bool Sent(uint64_t h, A... args) {
  NativeArgs packed;
  (packed.Push(args), ...);
  uint64_t ret[detail::kRetSlots] = {};
  return CurrentInvoker()(h, packed, ret);
}

double WrapDeg(double d) {
  while (d > 180) d -= 360;
  while (d < -180) d += 360;
  return d;
}

}  // namespace

struct DriftState {
  // Settings (script thread; the rows' applies).
  DriftSettings cfg = drift::PresetSettings(DriftPreset::Street);
  double force_scale = 1.0;
  Lever lever = Lever::None;
  bool on = false;
  // The car being driven.
  EntityHandle car;
  Kind kind = Kind::Unknown;
  drift::DriftModel model;
  double heading = 0;
  bool have_heading = false;
  int32_t timer = 0;  // GET_GAME_TIMER at the last sample
  // The friction this session changed and has not given back.
  EntityHandle friction_car;
  bool friction_set = false;
  double friction_sent = 1.0;
  double since_friction = 0;
  // The unnamed grip switch this session turned on and has not turned off.
  EntityHandle unnamed_car;
  bool unnamed_set = false;
  double level_sent = -1;
  double since_unnamed = 0;
  // Missing natives (logged once).
  bool no_friction = false, no_unnamed = false, no_bike_check = false;
  // Checks (testing).
  size_t friction_test = 0, unnamed_test = 0, bias_test = 0;
  EntityHandle test_car;
  bool bias_set = false;
  // Shown by the info rows (overlay thread).
  mutable std::mutex m;
  std::string status = "Off";
  std::string readout = "-";

  bool TestOwnsGrip() const { return friction_test != 0 || unnamed_test != 0; }
  void Show(std::string_view s) {
    std::lock_guard lock(m);
    if (status != s) status = s;
  }
  std::string Status() const {
    std::lock_guard lock(m);
    return status;
  }
  void Read(std::string s) {
    std::lock_guard lock(m);
    readout = std::move(s);
  }
  std::string Readout() const {
    std::lock_guard lock(m);
    return readout;
  }
};

namespace {

using namespace rows;

constexpr const char* kPresets[] = {"Beginner", "Street", "Pro", "Custom"};
constexpr float kFrictionTests[] = {1.0f, 0.8f, 0.6f, 0.4f, 0.2f, 0.0f};
constexpr float kLevelTests[] = {0.0f, 0.0f, 1.0f, 2.0f, 3.0f};  // index 0 = Off
constexpr float kBiasTests[] = {0.0f, 0.3f, -0.3f, 1.0f, -1.0f};

bool Exists(EntityHandle h) { return !NoCar(h) && Call<bool>(hash::DOES_ENTITY_EXIST, h); }

void Missed(bool& flag, const char* name, const char* what) {
  if (flag) return;
  flag = true;
  NativeLog(std::string("drift: missed ") + name + ": not in the native map; " + what);
}

std::string Format(const char* fmt, double a, double b = 0, double c = 0, double d = 0, double e = 0) {
  char buf[128];
  std::snprintf(buf, sizeof buf, fmt, a, b, c, d, e);
  return buf;
}

// ---- grip levers ----

// Sends the car's friction; false when the native is not in the map (then that lever is off for good).
bool SendFriction(DriftState& st, EntityHandle car, double f) {
  if (st.no_friction) return false;
  if (!Sent(hash::SET_VEHICLE_FRICTION_OVERRIDE, car, float(f))) {
    Missed(st.no_friction, "SET_VEHICLE_FRICTION_OVERRIDE", "the friction lever is off");
    return false;
  }
  st.friction_car = car;
  st.friction_sent = f;
  st.since_friction = 0;
  st.friction_set = f != 1.0;
  return true;
}

// Gives back the friction this session changed (1.0, the game's own), if that car still exists.
void RestoreFriction(DriftState& st) {
  if (!st.friction_set) return;
  const EntityHandle car = st.friction_car;
  st.friction_set = false;
  st.friction_sent = 1.0;
  if (Exists(car)) Sent(hash::SET_VEHICLE_FRICTION_OVERRIDE, car, 1.0f);
}

// Turns the unnamed grip switch on with this level; false when either native is not in the map.
bool SendUnnamed(DriftState& st, EntityHandle car, double level) {
  if (st.no_unnamed) return false;
  if (!Sent(hash::UNNAMED_GRIP_LEVEL, car, float(level)) || !Sent(hash::UNNAMED_GRIP_SWITCH, car, true)) {
    Missed(st.no_unnamed, "_0x119635536CC86D8E / _0x67096786675FFCB9", "the unnamed grip lever is off");
    return false;
  }
  st.unnamed_car = car;
  st.unnamed_set = true;
  st.level_sent = level;
  st.since_unnamed = 0;
  return true;
}

// Turns the unnamed grip switch back off (the level only counts while it is on), if that car still exists.
void RestoreUnnamed(DriftState& st) {
  if (!st.unnamed_set) return;
  const EntityHandle car = st.unnamed_car;
  st.unnamed_set = false;
  st.level_sent = -1;
  if (Exists(car)) Sent(hash::UNNAMED_GRIP_SWITCH, car, false);
}

void RestoreGrip(DriftState& st) {
  RestoreFriction(st);
  RestoreUnnamed(st);
}

// Drift mode's grip for this tick: `cut` 0..1 through the chosen lever (nothing with Lever::None).
void DriveGrip(DriftState& st, EntityHandle car, double cut, double dt) {
  st.since_friction += dt;
  st.since_unnamed += dt;
  if (st.friction_set && (st.lever != Lever::Friction || st.friction_car != car)) RestoreFriction(st);
  if (st.unnamed_set && (st.lever != Lever::Unnamed || st.unnamed_car != car)) RestoreUnnamed(st);
  if (st.lever == Lever::Friction) {
    const double f = 1.0 - kFrictionCut * std::clamp(cut, 0.0, 1.0);
    if (f >= 1.0 - kGripEpsilon) return RestoreFriction(st);
    if (std::abs(f - st.friction_sent) > kGripEpsilon || st.since_friction >= kResendS) SendFriction(st, car, f);
  } else if (st.lever == Lever::Unnamed) {
    if (cut <= 0.05) return RestoreUnnamed(st);
    const double level = kLevelMax * std::clamp(cut, 0.0, 1.0);
    if (!st.unnamed_set || std::abs(level - st.level_sent) > 0.05 || st.since_unnamed >= kResendS)
      SendUnnamed(st, car, level);
  }
}

// ---- forces ----

// Two equal and opposite sideways velocity changes `u` (m/s) ahead of and behind the centre: + turns the nose left.
void Couple(EntityHandle car, double u) {
  const float v = float(std::clamp(u, -kMaxPushPerCall, kMaxPushPerCall));
  // (entity, forceFlags, force, offset, boneIndex, isDirectionRel, ignoreUpVec, isForceRel, p12, p13)
  Call(hash::APPLY_FORCE_TO_ENTITY, car, kForceType, Vector3{-v, 0, 0}, Vector3{0, kCoupleArm, 0}, 0, true, false, true,
       false, true);
  Call(hash::APPLY_FORCE_TO_ENTITY, car, kForceType, Vector3{v, 0, 0}, Vector3{0, -kCoupleArm, 0}, 0, true, false, true,
       false, true);
}

// The velocity change per push, for one tick of `accel` rad/s^2 of yaw.
double CoupleFor(double accel, double scale, double dt) { return accel * scale * dt * kInertiaK2 / (2.0 * kCoupleArm); }

// ---- the car ----

Kind Classify(DriftState& st, EntityHandle ped, EntityHandle car) {
  // from worldsmith by worldsmithh (toggles.rs): the whole 64-bit model key goes on to the model natives
  const uint64_t model = Call<uint64_t>(hash::GET_ENTITY_MODEL, car);
  if (Call<bool>(hash::IS_THIS_MODEL_A_BOAT, model)) return Kind::Boat;
  if (Call<bool>(hash::IS_THIS_MODEL_A_TRAIN, model)) return Kind::Train;
  if (!st.no_bike_check) {
    const std::optional<bool> bike = TryCall<bool>(hash::IS_PED_ON_ANY_BIKE, ped);
    if (!bike) Missed(st.no_bike_check, "IS_PED_ON_ANY_BIKE", "bikes are not told apart from cars");
    else if (*bike) return Kind::Bike;
  }
  return Kind::Car;
}

void EndSlide(DriftState& st, const char* why) {
  if (st.model.drifting()) NativeLog(std::string("drift: end (") + why + ")");
  st.model.Reset();
  st.have_heading = false;
}

// Drift is idle for this car: give back what it changed and say why.
void Idle(DriftState& st, const char* why) {
  if (!st.TestOwnsGrip()) RestoreGrip(st);
  EndSlide(st, why);
  st.Show(why);
}

void LeaveCar(DriftState& st, const char* why) {
  st.car = {};
  st.kind = Kind::Unknown;
  Idle(st, why);
}

const char* ReadyText(const DriftState& st) {
  if (!st.cfg.handbrake_entry) return "Ready: lift, then stab the throttle while steering hard (43+ km/h, already turning)";
  return "Ready: tap the handbrake while steering (30+ km/h)";
}

// The velocity Drift asks for, in the world: the slip of `out` at the car's horizontal speed (from the world vector,
// so a slope adds nothing), plus the speed kept, keeping the vertical part. Heading 0 = north (+y), increasing to the
// left: forward (-sin h, cos h), right (cos h, sin h).
Vector3 WorldVelocity(const DriftOutput& out, double heading_deg, double drive, Vector3 world) {
  const double h = heading_deg * kPi / 180.0;
  const double speed = std::hypot(double(world.x), double(world.y)) + drive;
  const double x = speed * std::sin(out.slip_next), y = speed * std::cos(out.slip_next);
  return Vector3{float(x * std::cos(h) - y * std::sin(h)), float(x * std::sin(h) + y * std::cos(h)), world.z};
}

void Tick(DriftState& st) {
  if (st.TestOwnsGrip()) {  // a grip check owns the grip meanwhile; Drift's own cut on the other lever goes back
    if (st.friction_test == 0) RestoreFriction(st);
    if (st.unnamed_test == 0) RestoreUnnamed(st);
    EndSlide(st, "grip check on");
    return st.Show("A grip check is on (Checks): Drift paused");
  }
  const EntityHandle ped = PlayerPed();
  if (IsNull(ped)) return LeaveCar(st, "No player");
  const EntityHandle car = Call<EntityHandle>(hash::GET_VEHICLE_PED_IS_USING, ped, 0);
  if (NoCar(car)) return LeaveCar(st, "Get in a car");
  if (car != st.car) {
    RestoreGrip(st);  // the old car gets its grip back
    EndSlide(st, "changed car");
    st.car = car;
    st.kind = Classify(st, ped, car);
  }
  // A bike can be the car in use before its rider sits on it (IS_PED_ON_ANY_BIKE false while getting on): ask again.
  if (st.kind == Kind::Car && !st.no_bike_check && TryCall<bool>(hash::IS_PED_ON_ANY_BIKE, ped).value_or(false)) {
    st.kind = Kind::Bike;
  }
  switch (st.kind) {
    case Kind::Boat: return Idle(st, "Not on a boat (cars only)");
    case Kind::Train: return Idle(st, "Not on a train (cars only)");
    case Kind::Bike: return Idle(st, "Not on a bike (cars only)");
    default: break;
  }
  if (Call<int32_t>(hash::GET_SEAT_PED_IS_USING, ped) != -1) return Idle(st, "Only the driver can drift");

  const std::optional<Vector3> local = TryCall<Vector3>(hash::GET_ENTITY_SPEED_VECTOR, car, true);
  if (!local) return Idle(st, "Car speed not readable (see loader.log)");
  const double heading = Call<float>(hash::GET_ENTITY_HEADING, car);
  // The time since the last sample, from the game's clock: a script tick with no game time passed (paused, or two
  // ticks in one frame) is skipped, and a long gap (a load, a pause) starts the yaw rate afresh.
  const int32_t timer = Call<int32_t>(hash::GET_GAME_TIMER);
  const int32_t gap_ms = st.have_heading ? timer - st.timer : 0;
  if (st.have_heading && gap_ms == 0) return;
  const bool fresh = !st.have_heading || gap_ms < 0 || gap_ms > int32_t(drift::kMaxDt * 1000);
  const double dt = fresh ? 1.0 / 60.0 : gap_ms / 1000.0;
  DriftSample s;
  s.dt = dt;
  s.vel = {local->x, local->y};
  s.yaw_rate = fresh ? 0.0 : WrapDeg(heading - st.heading) * kPi / 180.0 / dt;
  st.heading = heading;
  st.timer = timer;
  st.have_heading = true;
  s.on_ground = Call<bool>(hash::IS_VEHICLE_ON_ALL_WHEELS, car) && !Call<bool>(hash::IS_ENTITY_IN_AIR, car);
  s.in = LatestDriveInput();
  const DriftOutput out = st.model.Step(s, st.cfg);
  if (out.event != drift::DriftEvent::None)
    NativeLog("drift: " + std::string(drift::EventName(out.event)) +
              Format(" at %.0f km/h, slip %+.0f deg", std::hypot(s.vel.x, s.vel.y) * 3.6, out.slip_deg));

  DriveGrip(st, car, out.grip_cut, dt);
  if (std::abs(out.yaw_accel) > 1e-3) Couple(car, CoupleFor(out.yaw_accel, st.force_scale, dt));
  if (out.set_velocity) {
    const std::optional<Vector3> world = TryCall<Vector3>(hash::GET_ENTITY_SPEED_VECTOR, car, false);
    if (world) {
      double drive = 0;
      if (out.drive_accel > 1e-3) {  // speed kept, never past the car's own top speed
        const double top = TryCall<float>(hash::GET_VEHICLE_ESTIMATED_MAX_SPEED, car).value_or(0.0f);
        if (top > 1.0 && out.speed < kMaxSpeedShare * top) drive = out.drive_accel * dt;
      }
      Call(hash::SET_ENTITY_VELOCITY, car, WorldVelocity(out, heading, drive, *world));
    }
  }
  if (out.drifting) st.Show(Format("Drifting %.0f deg (aim %.0f)", std::abs(out.slip_deg), std::abs(out.target_deg)));
  else if (!s.on_ground) st.Show("In the air");
  else st.Show(ReadyText(st));
  st.Read(Format("slip %+.0f  aim %+.0f  turn %+.1f  drive %.1f  grip cut %.2f", out.slip_deg, out.target_deg,
                 out.yaw_accel, out.drive_accel, st.lever == Lever::None ? 0.0 : out.grip_cut));
}

void TurnOff(DriftState& st) {
  st.on = false;
  st.car = {};
  st.kind = Kind::Unknown;
  if (!st.TestOwnsGrip()) RestoreGrip(st);  // a grip check that is on keeps its grip
  EndSlide(st, "Drift mode off");
  st.Show("Off");
  st.Read("-");
}

// The toggle's apply and tick, for both linked rows.
RowSpec DriftToggle(std::shared_ptr<DriftState> st, std::vector<std::string> path, std::string label, std::string key) {
  RowSpec s = Row(std::move(path), std::move(label), ItemKind::Toggle, std::move(key));
  s.shared = "driftMode";
  s.apply = [st](const RowValue& v) {
    if (v.on) {
      st->on = true;
      st->Show(ReadyText(*st));
      return;
    }
    TurnOff(*st);
  };
  s.tick = [st] { Tick(*st); };
  s.tick_ms = 0;  // every script tick
  s.engaged = [st] { return st->on; };
  return s;
}

// The car the checks act on: the car in use.
EntityHandle TestCar() {
  const EntityHandle ped = PlayerPed();
  if (IsNull(ped)) return {};
  return Call<EntityHandle>(hash::GET_VEHICLE_PED_IS_USING, ped, 0);
}

// One grip check's tick: out of the car it was on, that car's grip back; in a car, the check's value (again).
void GripCheckTick(DriftState& st) {
  const EntityHandle car = TestCar();
  if (st.friction_set && st.friction_car != car) RestoreFriction(st);
  if (st.unnamed_set && st.unnamed_car != car) RestoreUnnamed(st);
  if (NoCar(car)) return;
  if (st.friction_test != 0) SendFriction(st, car, kFrictionTests[st.friction_test]);
  if (st.unnamed_test != 0) SendUnnamed(st, car, kLevelTests[st.unnamed_test]);
}

}  // namespace

std::shared_ptr<DriftState> AddDriftPage(FeatureRegistry& reg) {
  auto st = std::make_shared<DriftState>();
  const Path page{"Vehicle Menu", kDriftPage};
  const Path checks{"Vehicle Menu", kDriftPage, kDriftChecksPage};

  {
    RowSpec s = Row(page, "Status", ItemKind::Info);
    s.info = [st] { return st->Status(); };
    reg.Add(std::move(s));
  }
  reg.Add(DriftToggle(st, page, "Drift mode", ""));

  // Preset and the four sliders: a preset sets the sliders, moving a slider makes the preset Custom (RowSpec::sets).
  struct Ids {
    int preset = 0, angle = 0, assist = 0, balance = 0, power = 0;
  };
  auto ids = std::make_shared<Ids>();
  {
    RowSpec s = List(page, "Preset", {kPresets[0], kPresets[1], kPresets[2], kPresets[3]}, 1, "vehicleDriftPreset");
    s.apply = [](const RowValue&) {};  // the sliders carry the values; the preset only names them
    s.engaged = [] { return false; };  // a choice, not a change of the game
    s.sets = [ids](const RowValue& v) -> std::vector<RowSet> {
      if (v.index >= 3) return {};
      const DriftSettings p = drift::PresetSettings(DriftPreset(v.index));
      std::vector<RowSet> out;
      for (const auto& [id, value] : {std::pair{ids->angle, p.angle}, std::pair{ids->assist, p.assist},
                                      std::pair{ids->balance, p.balance}, std::pair{ids->power, p.power}}) {
        RowSet r{id, {}};
        r.value.value = value;
        out.push_back(r);
      }
      return out;
    };
    ids->preset = reg.Add(std::move(s));
  }
  const DriftSettings street = drift::PresetSettings(DriftPreset::Street);
  auto slider = [&](const char* label, double init, const char* key, double DriftSettings::*field) {
    RowSpec s = Slider(page, label, 0, 100, 5, init, key);
    s.apply = [st, field](const RowValue& v) { st->cfg.*field = std::clamp(v.value, 0.0, 100.0); };
    s.sets = [ids](const RowValue&) -> std::vector<RowSet> {
      RowSet r{ids->preset, {}};
      r.value.index = 3;  // Custom
      return {r};
    };
    return reg.Add(std::move(s));
  };
  ids->angle = slider("Angle", street.angle, "vehicleDriftAngle", &DriftSettings::angle);
  ids->assist = slider("Counter-steer assist", street.assist, "vehicleDriftAssist", &DriftSettings::assist);
  ids->balance = slider("Grip balance", street.balance, "vehicleDriftBalance", &DriftSettings::balance);
  ids->power = slider("Power in drift", street.power, "vehicleDriftPower", &DriftSettings::power);
  {
    RowSpec s = Row(page, "Handbrake entry", ItemKind::Toggle, "vehicleDriftHandbrake");
    s.init.on = true;
    s.apply = [st](const RowValue& v) { st->cfg.handbrake_entry = v.on; };
    s.engaged = [] { return false; };  // a setting
    reg.Add(std::move(s));
  }
  reg.Add(Off(Slider(page, "Steering lock", 0, 100, 5, 50), kSteeringLockReason));

  // ---- Checks (testing): each part on its own ----
  {
    // Grip check, friction native: SET_VEHICLE_FRICTION_OVERRIDE alone on the car in use (Drift pauses meanwhile).
    RowSpec s = List(checks, "Grip test (friction)", {"Off", "0.8", "0.6", "0.4", "0.2", "0.0"}, 0);
    s.apply = [st](const RowValue& v) {
      st->friction_test = v.index < std::size(kFrictionTests) ? v.index : 0;
      if (st->friction_test == 0) return RestoreFriction(*st);
      GripCheckTick(*st);
    };
    s.tick = [st] { GripCheckTick(*st); };
    s.tick_ms = kGripCheckMs;
    reg.Add(std::move(s));
  }
  {
    // Grip check, unnamed pair: the switch on with this level, on the car in use (Drift pauses meanwhile).
    RowSpec s = List(checks, "Grip test (unnamed)", {"Off", "On, level 0", "On, level 1", "On, level 2", "On, level 3"}, 0);
    s.apply = [st](const RowValue& v) {
      st->unnamed_test = v.index < std::size(kLevelTests) ? v.index : 0;
      if (st->unnamed_test == 0) return RestoreUnnamed(*st);
      GripCheckTick(*st);
    };
    s.tick = [st] { GripCheckTick(*st); };
    s.tick_ms = kGripCheckMs;
    reg.Add(std::move(s));
  }
  {
    // Which grip lever Drift mode cuts during a slide: none until a grip check shows one works. Not saved.
    RowSpec s = List(checks, "Drift uses grip from", {"Nothing (hold only)", "Friction native", "Unnamed pair"}, 0);
    s.apply = [st](const RowValue& v) {
      st->lever = v.index < 3 ? Lever(v.index) : Lever::None;
      if (!st->TestOwnsGrip()) {  // the old lever's grip back now, not at the next slide
        if (st->lever != Lever::Friction) RestoreFriction(*st);
        if (st->lever != Lever::Unnamed) RestoreUnnamed(*st);
      }
    };
    s.engaged = [] { return false; };  // a setting
    reg.Add(std::move(s));
  }
  {
    // Steer bias test: SET_VEHICLE_STEER_BIAS on the car in use; tells whether it adds to the driver's steering (a
    // way to a bigger steering lock) or replaces it. Off: 0.0 back.
    RowSpec s = List(checks, "Steer bias test", {"Off", "+0.3", "-0.3", "+1.0", "-1.0"}, 0);
    auto send = [st] {
      const EntityHandle car = TestCar();
      if (st->bias_set && st->test_car != car) {  // out of that car: its bias back to 0
        if (Exists(st->test_car)) Call(hash::SET_VEHICLE_STEER_BIAS, st->test_car, 0.0f);
        st->bias_set = false;
        st->test_car = {};
      }
      if (NoCar(car)) return;
      Call(hash::SET_VEHICLE_STEER_BIAS, car, kBiasTests[st->bias_test]);
      st->test_car = car;
      st->bias_set = true;
    };
    s.apply = [st, send](const RowValue& v) {
      st->bias_test = v.index < 5 ? v.index : 0;
      if (st->bias_test != 0) return send();
      if (st->bias_set && Exists(st->test_car)) Call(hash::SET_VEHICLE_STEER_BIAS, st->test_car, 0.0f);
      st->bias_set = false;
      st->test_car = {};
    };
    s.tick = send;
    s.tick_ms = kCheckMs;
    reg.Add(std::move(s));
  }
  {
    // Rear push test: 0.25 s of the yaw couple, to see the force's size in this game.
    RowSpec s = CrossAction(List(checks, "Rear push test", {"Nose left", "Nose right"}, 0));
    s.apply = [st](const RowValue& v) {
      const EntityHandle car = TestCar();
      if (NoCar(car)) return;
      const double dir = v.index == 0 ? 1.0 : -1.0;
      for (int i = 0; i < 15; ++i) Couple(car, CoupleFor(dir * kPushTestAccel, st->force_scale, 1.0 / 60.0));
    };
    reg.Add(std::move(s));
  }
  {
    RowSpec s = Slider(checks, "Force scale (%)", 0, 400, 10, 100, "vehicleDriftForceScale");
    s.apply = [st](const RowValue& v) { st->force_scale = std::clamp(v.value, 0.0, 400.0) / 100.0; };
    reg.Add(std::move(s));
  }
  {
    RowSpec s = Row(checks, "Readout", ItemKind::Info);
    s.info = [st] { return st->Readout(); };
    reg.Add(std::move(s));
  }
  return st;
}

RowSpec DriftExtrasRow(std::shared_ptr<DriftState> st, std::vector<std::string> extras) {
  return DriftToggle(std::move(st), std::move(extras), kDriftExtrasLabel, "extrasDriftMode");
}

}  // namespace leonida::features
