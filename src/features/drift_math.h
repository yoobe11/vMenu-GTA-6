// SPDX-License-Identifier: GPL-3.0-or-later
// Drift mode's model (Vehicle Menu > Drift): pure maths, no game calls, so it is unit-tested
// (tests/drift_math_test.cpp). Design: docs/superpowers/specs/2026-12-11-drift-mode-design.md (with the rework of
// 2026-12-11 after the first in-game test); what the game offers on this build: docs/drift-mode-map.md.
//
// The driver is in charge (rework after the in-game test, where slides started by themselves and could not be held):
//  - a slide starts only when the driver asks: a handbrake tap with some steering at speed (or, with Handbrake entry
//    off, a throttle stab while steering hard); nothing else starts one;
//  - in the slide, the THROTTLE sets the angle (more gas = more sideways, lifting closes it) and the STICK sets the
//    turn (into the corner = tighter, counter-steer = straighter, the other way hard = link into the next corner);
//  - it ends when the driver straightens up and lifts, brakes, or slows down; the hold fades out in about 0.3 s.
// Each script tick the glue (drift.cpp) samples the car and the driver, and Step returns:
//  - slip_next / speed: the car's velocity in its own frame for the next tick (the slide's direction is held at the
//    throttle's angle, so it works even with the tyres at full grip), applied with SET_ENTITY_VELOCITY;
//  - yaw_accel: rad/s^2 for the yaw couple, turning the car at the rate the stick asks for (0 at assist Off);
//  - drive_accel: m/s^2 added along the travel (speed kept through the slide);
//  - grip_cut: 0..1, how much a grip lever should take away (used only if the Checks page picks a working one).
#pragma once
#include <cstdint>

#include "drive_input.h"

namespace leonida::features::drift {

struct Vec2 {
  double x = 0;  // to the car's right, m/s
  double y = 0;  // forward, m/s
};

// The page's sliders, 0..100 each.
struct DriftSettings {
  double angle = 55;    // the angle at full throttle
  double assist = 55;   // how hard the car is turned to the rate the stick asks for; 0 = Off (never steers itself)
  double balance = 50;  // 0 = the slide re-grips quickly .. 100 = it stays loose
  double power = 55;    // extra drive while sideways
  bool handbrake_entry = true;
};

enum class DriftPreset : uint8_t { Beginner = 0, Street = 1, Pro = 2, Custom = 3 };
inline constexpr const char* kPresetNames[] = {"Beginner", "Street", "Pro", "Custom"};

// The preset's slider values; Custom returns Street's (the page keeps the sliders as they are for Custom).
DriftSettings PresetSettings(DriftPreset p);

struct DriftSample {
  double dt = 0;         // s since the previous sample (clamped to 0..kMaxDt)
  Vec2 vel;              // velocity in the car's frame
  double yaw_rate = 0;   // rad/s, + = nose turning left (heading increasing)
  bool on_ground = true;
  DriveInput in;
};

// Why a slide started or ended (logged by the glue, one line each).
enum class DriftEvent : uint8_t {
  None,
  StartHandbrake,
  StartThrottle,
  EndStraightened,
  EndBraked,
  EndSlow,
  EndBackwards,
  EndAirborne,
};
const char* EventName(DriftEvent e);

struct DriftOutput {
  double engagement = 0;   // 0..1, how much of the hold is applied
  bool drifting = false;   // the slide state (engagement may still be fading in or out)
  DriftEvent event = DriftEvent::None;
  double slip_deg = 0;     // the measured slip, signed, + = velocity to the right of the nose (a left-hand slide)
  double target_deg = 0;   // the slip the throttle asks for, signed
  bool set_velocity = false;  // apply slip_next / speed this tick
  double slip_next = 0;    // rad, the slip to give the velocity
  double speed = 0;        // m/s, its size (before drive_accel)
  double yaw_accel = 0;    // rad/s^2, + = nose to the left
  double drive_accel = 0;  // m/s^2, >= 0
  double grip_cut = 0;     // 0..1
};

inline constexpr double kMaxDt = 0.1;
inline constexpr double kSlipMinSpeed = 3.0;     // m/s: slower, the slip angle reads 0
inline constexpr double kEngageSpeed = 8.0;      // m/s (about 29 km/h): the least speed a slide starts at
inline constexpr double kHoldSpeed = 5.0;        // m/s: slower, a slide ends
inline constexpr double kEntrySteer = 0.25;      // the least steering for a handbrake entry
inline constexpr double kDriveMax = 4.0;         // m/s^2 at Power 100 and full throttle
inline constexpr double kEngageIn = 0.10;        // s, engagement 0 -> 1
inline constexpr double kEngageOut = 0.30;       // s, engagement 1 -> 0 (the exit)
inline constexpr double kEntryGrace = 0.6;       // s after an entry: the angle is held at least half the target
inline constexpr double kExitSlipDeg = 7.0;      // straightened: under this, lifted, for kExitHold
inline constexpr double kExitHold = 0.3;         // s
inline constexpr double kBrakeExit = 0.6;        // brake past this for kBrakeHold ends the slide
inline constexpr double kBrakeHold = 0.15;       // s
inline constexpr double kAirExit = 1.0;          // s in the air ends the slide
inline constexpr double kMaxTurn = 1.5;          // rad/s, the fastest turn the stick asks for
inline constexpr double kTurnRadius = 8.0;       // m: below kMaxTurn the turn is speed / this
inline constexpr double kNeutralTurn = 0.35;     // share of the turn kept with the stick centred (the slide's own way)
inline constexpr double kAngleGain = 2.5;        // 1/s: extra turn to bring the angle to the target
inline constexpr double kYawGain = 4.0;          // 1/s: how fast the couple chases the turn rate
inline constexpr double kYawAccelMax = 6.0;      // rad/s^2 at assist 100
inline constexpr double kSideFlip = 0.3;         // s for the slide's side to swap (linking corners)

// The slip angle in radians: + when the velocity points to the right of the nose. 0 below kSlipMinSpeed and when
// rolling backwards (reversing is not a drift).
double SlipAngle(Vec2 vel);
// The angle at full throttle for this Angle slider value, in degrees (15 at 0 .. 65 at 100).
double TargetAngleDeg(double angle_slider);

class DriftModel {
 public:
  DriftOutput Step(const DriftSample& s, const DriftSettings& cfg);
  void Reset();
  bool drifting() const { return drifting_; }

 private:
  bool drifting_ = false;
  double engagement_ = 0;
  double side_ = 0;            // -1..1: the slide's side, + = a left-hand slide; swaps smoothly
  double since_entry_ = 0;     // s since the slide started
  double settled_for_ = 0;     // s straightened and lifted
  double braked_for_ = 0;      // s braking
  double air_for_ = 0;         // s in the air
  bool handbrake_was_ = false; // last tick's handbrake (an entry is a press, not a hold; Reset sets it true)
  double low_throttle_for_ = 99;  // s the throttle has been under 0.2 (a stab comes from a lift)
};

}  // namespace leonida::features::drift
