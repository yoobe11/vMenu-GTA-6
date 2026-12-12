// SPDX-License-Identifier: GPL-3.0-or-later
#include "drift_math.h"

#include <algorithm>
#include <cmath>

namespace leonida::features::drift {
namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kDeg = 180.0 / kPi;

double Clamp01(double v) { return std::clamp(v, 0.0, 1.0); }
double Sign(double v) { return v > 0 ? 1.0 : (v < 0 ? -1.0 : 0.0); }
bool Finite(double v) { return std::isfinite(v); }

double Approach(double v, double target, double up, double down, double dt) {
  if (target > v) return std::min(target, v + up * dt);
  return std::max(target, v - down * dt);
}

}  // namespace

const char* EventName(DriftEvent e) {
  switch (e) {
    case DriftEvent::StartHandbrake: return "start (handbrake)";
    case DriftEvent::StartThrottle: return "start (throttle stab)";
    case DriftEvent::EndStraightened: return "end (straightened and lifted)";
    case DriftEvent::EndBraked: return "end (braked)";
    case DriftEvent::EndSlow: return "end (too slow)";
    case DriftEvent::EndBackwards: return "end (rolling backwards)";
    case DriftEvent::EndAirborne: return "end (in the air)";
    case DriftEvent::None:
    default: return "";
  }
}

DriftSettings PresetSettings(DriftPreset p) {
  switch (p) {
    case DriftPreset::Beginner: return {40, 85, 35, 40, true};
    case DriftPreset::Pro: return {70, 30, 70, 70, true};
    case DriftPreset::Street:
    case DriftPreset::Custom:
    default: return {55, 55, 50, 55, true};
  }
}

double SlipAngle(Vec2 v) {
  if (!Finite(v.x) || !Finite(v.y)) return 0;
  if (std::hypot(v.x, v.y) < kSlipMinSpeed || v.y < 0) return 0;
  return std::atan2(v.x, v.y);
}

double TargetAngleDeg(double angle_slider) { return 15.0 + 0.5 * std::clamp(angle_slider, 0.0, 100.0); }

// A handbrake held through a reset (an idle spell, a pause) is not a new press: it must be let go first.
void DriftModel::Reset() {
  *this = DriftModel{};
  handbrake_was_ = true;
}

DriftOutput DriftModel::Step(const DriftSample& s, const DriftSettings& cfg) {
  const double dt = Finite(s.dt) ? std::clamp(s.dt, 0.0, kMaxDt) : 0.0;
  const bool finite_vel = Finite(s.vel.x) && Finite(s.vel.y);
  const double speed = finite_vel ? std::hypot(s.vel.x, s.vel.y) : 0.0;
  const bool forward = finite_vel && s.vel.y > 0;
  const double beta = SlipAngle(s.vel);
  const double yaw = Finite(s.yaw_rate) ? s.yaw_rate : 0.0;
  const double throttle = Clamp01(Finite(s.in.throttle) ? s.in.throttle : 0.0);
  const double brake = Clamp01(Finite(s.in.brake) ? s.in.brake : 0.0);
  const double steer = std::clamp(Finite(s.in.steer) ? double(s.in.steer) : 0.0, -1.0, 1.0);
  const double full_angle = TargetAngleDeg(cfg.angle) / kDeg;  // rad

  DriftOutput out;
  out.slip_deg = beta * kDeg;

  // ---- entry: only on the driver's request ----
  const bool press = s.in.handbrake && !handbrake_was_;
  const bool can_start = !drifting_ && s.on_ground && forward && speed >= kEngageSpeed;
  if (can_start) {
    const bool by_handbrake = cfg.handbrake_entry && press && std::abs(steer) >= kEntrySteer;
    // With Handbrake entry off: a stab from a lift to full throttle while steering hard and really turning.
    const bool by_throttle = !cfg.handbrake_entry && throttle >= 0.9 && low_throttle_for_ <= 0.25 &&
                             std::abs(steer) >= 0.5 && speed >= 12.0 && std::abs(yaw) >= 0.3;
    if (by_handbrake || by_throttle) {
      drifting_ = true;
      side_ = -Sign(steer);  // steering right starts a right-hand slide (the tail goes left)
      since_entry_ = settled_for_ = braked_for_ = air_for_ = 0;
      out.event = by_handbrake ? DriftEvent::StartHandbrake : DriftEvent::StartThrottle;
    }
  }
  handbrake_was_ = s.in.handbrake;
  low_throttle_for_ = throttle < 0.2 ? 0.0 : low_throttle_for_ + dt;

  // ---- exit ----
  if (drifting_ && out.event == DriftEvent::None) {
    since_entry_ += dt;
    braked_for_ = brake >= kBrakeExit ? braked_for_ + dt : 0.0;
    air_for_ = s.on_ground ? 0.0 : air_for_ + dt;
    const bool straight = std::abs(beta) * kDeg < kExitSlipDeg && throttle < 0.2 && !s.in.handbrake;
    settled_for_ = (since_entry_ >= kEntryGrace && straight) ? settled_for_ + dt : 0.0;
    DriftEvent end = DriftEvent::None;
    if (!forward) end = DriftEvent::EndBackwards;
    else if (speed < kHoldSpeed) end = DriftEvent::EndSlow;
    else if (braked_for_ >= kBrakeHold) end = DriftEvent::EndBraked;
    else if (air_for_ >= kAirExit) end = DriftEvent::EndAirborne;
    else if (settled_for_ >= kExitHold) end = DriftEvent::EndStraightened;
    if (end != DriftEvent::None) {
      drifting_ = false;
      out.event = end;
    }
  }
  engagement_ = Approach(engagement_, drifting_ ? 1.0 : 0.0, 1.0 / kEngageIn, 1.0 / kEngageOut, dt);
  out.drifting = drifting_;
  out.engagement = engagement_;
  const double e = engagement_;
  const double b = Clamp01(cfg.balance / 100.0);
  out.grip_cut = e * (0.3 + 0.5 * b) * (0.5 + 0.5 * throttle);
  if (!drifting_) return out;

  // ---- the slide's side: follows the slip once it is clear, so a swing the other way links into a new slide ----
  if (std::abs(beta) * kDeg >= 4.0) side_ = Approach(side_, Sign(beta), 2.0 / kSideFlip, 2.0 / kSideFlip, dt);

  // ---- the angle: the throttle's share of the full angle; lifting closes it ----
  double want = full_angle * (0.15 + 0.85 * throttle);
  if (since_entry_ < kEntryGrace) want = std::max(want, 0.5 * full_angle);
  const double target = side_ * want;
  out.target_deg = target * kDeg;
  if (!s.on_ground) return out;  // nothing is pushed in the air

  // ---- the turn the stick asks for: some of the slide's own way when centred, into the corner = tighter,
  // counter-steer = straighter; plus what brings the angle to the target ----
  const double turn = std::min(kMaxTurn, speed / kTurnRadius) * std::clamp(kNeutralTurn * side_ - steer, -1.0, 1.0);
  const double want_rate = turn + kAngleGain * (target - beta);
  const double assist = Clamp01(cfg.assist / 100.0);
  out.yaw_accel = e * assist * std::clamp(kYawGain * (want_rate - yaw), -kYawAccelMax, kYawAccelMax);

  // ---- the slide's direction: the velocity turns toward the target slip (looser = faster) ----
  const double rate = e * (40.0 + 160.0 * b) / kDeg;  // rad/s
  out.slip_next = beta + std::clamp(target - beta, -rate * dt, rate * dt);
  out.speed = speed;
  out.set_velocity = e > 0;

  // ---- speed kept ----
  out.drive_accel = e * throttle * Clamp01(cfg.power / 100.0) * kDriveMax;
  return out;
}

}  // namespace leonida::features::drift
