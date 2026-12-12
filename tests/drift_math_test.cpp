// SPDX-License-Identifier: GPL-3.0-or-later
// Drift mode's model (src/features/drift_math.h), as reworked after the first in-game test: a slide starts only on
// the driver's request, the throttle sets the angle, the stick sets the turn, and it ends when the driver
// straightens up and lifts, brakes or slows down.
#include <gtest/gtest.h>

#include <cmath>
#include <limits>

#include "drift_math.h"

using namespace leonida;
using namespace leonida::features::drift;

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kTick = 1.0 / 60.0;
constexpr double kRad = kPi / 180.0;

// A velocity of `speed` m/s at `slip_deg` (+ = velocity to the right of the nose: a left-hand slide).
Vec2 At(double speed, double slip_deg) {
  const double r = slip_deg * kRad;
  return {speed * std::sin(r), speed * std::cos(r)};
}

DriftSample Sample(Vec2 v, double throttle = 0, double steer = 0, bool handbrake = false, double yaw = 0) {
  DriftSample s;
  s.dt = kTick;
  s.vel = v;
  s.yaw_rate = yaw;
  s.in.throttle = float(throttle);
  s.in.steer = float(steer);
  s.in.handbrake = handbrake;
  return s;
}

// A handbrake tap steering left at 20 m/s: a left-hand slide (side +), past the entry grace, held at `slip` with
// full throttle.
DriftModel LeftSlide(const DriftSettings& cfg, double slip = 30) {
  DriftModel m;
  m.Step(Sample(At(20, 0), 0.5, -0.8, true), cfg);
  for (int i = 0; i < 45; ++i) m.Step(Sample(At(20, slip), 1.0, -0.3), cfg);
  return m;
}

}  // namespace

TEST(DriftMath, SlipZeroAtLowSpeed) {
  EXPECT_EQ(SlipAngle(At(2.5, 40)), 0.0);
  EXPECT_NEAR(SlipAngle(At(10, 30)), 30 * kRad, 1e-9);
  EXPECT_NEAR(SlipAngle(At(10, -30)), -30 * kRad, 1e-9);
}

TEST(DriftMath, ReverseIsNotADrift) {
  EXPECT_EQ(SlipAngle({1.0, -10.0}), 0.0);
  DriftModel m;
  DriftSettings cfg;
  DriftOutput o;
  for (int i = 0; i < 60; ++i) o = m.Step(Sample({2.0, -15.0}, 1.0, 1.0, i % 2 == 0, 1.0), cfg);
  EXPECT_FALSE(o.drifting);
  EXPECT_FALSE(o.set_velocity);
  EXPECT_EQ(o.yaw_accel, 0.0);
}

// The in-game complaint: slides started by themselves. Hard driving without the handbrake never starts one: lifting
// mid-corner, a quick left-right flick, the tail stepping out under full throttle, full lock at speed.
TEST(DriftMath, NothingButTheDriverStartsASlide) {
  DriftModel m;
  DriftSettings cfg;
  for (int i = 0; i < 600; ++i) {
    const double t = i * kTick;
    const double throttle = (i / 30) % 2 ? 1.0 : 0.0;           // stabbing and lifting
    const double steer = std::sin(t * 6.0) > 0 ? 1.0 : -1.0;    // flicking lock to lock
    const double slip = 25.0 * std::sin(t * 3.0);               // the tail out both ways
    const DriftOutput o = m.Step(Sample(At(25, slip), throttle, steer, false, 1.5 * steer), cfg);
    ASSERT_FALSE(o.drifting) << "tick " << i;
    ASSERT_FALSE(o.set_velocity);
    ASSERT_EQ(o.yaw_accel, 0.0);
    ASSERT_EQ(o.drive_accel, 0.0);
  }
}

TEST(DriftMath, HandbrakeTapStartsWithSteerAndSpeed) {
  DriftSettings cfg;
  {
    DriftModel m;  // no steering: no slide
    EXPECT_FALSE(m.Step(Sample(At(20, 0), 0.5, 0.0, true), cfg).drifting);
  }
  {
    DriftModel m;  // too slow
    EXPECT_FALSE(m.Step(Sample(At(6, 0), 0.5, 0.8, true), cfg).drifting);
  }
  {
    DriftModel m;  // in the air
    DriftSample s = Sample(At(20, 0), 0.5, 0.8, true);
    s.on_ground = false;
    EXPECT_FALSE(m.Step(s, cfg).drifting);
  }
  DriftModel m;
  const DriftOutput o = m.Step(Sample(At(20, 0), 0.5, 0.8, true), cfg);
  EXPECT_TRUE(o.drifting);
  EXPECT_EQ(o.event, DriftEvent::StartHandbrake);
  EXPECT_LT(o.target_deg, 0.0);  // steering right: a right-hand slide
}

TEST(DriftMath, AHeldHandbrakeStartsOnlyOnce) {
  DriftSettings cfg;
  DriftModel m;
  // Held from below the entry speed: the press was too early, holding on does not start a slide later.
  m.Step(Sample(At(6, 0), 0.5, 0.8, true), cfg);
  EXPECT_FALSE(m.Step(Sample(At(20, 0), 0.5, 0.8, true), cfg).drifting);
  // Released and pressed again: a slide.
  m.Step(Sample(At(20, 0), 0.5, 0.8, false), cfg);
  EXPECT_TRUE(m.Step(Sample(At(20, 0), 0.5, 0.8, true), cfg).drifting);
}

TEST(DriftMath, HandbrakeEntryOffUsesAThrottleStab) {
  DriftSettings cfg;
  cfg.handbrake_entry = false;
  DriftModel m;
  EXPECT_FALSE(m.Step(Sample(At(20, 0), 0.5, 0.8, true, -0.5), cfg).drifting);  // the handbrake does nothing
  m.Step(Sample(At(20, 0), 0.0, 0.8, false, -0.5), cfg);                       // lift ...
  const DriftOutput o = m.Step(Sample(At(20, 0), 1.0, 0.8, false, -0.5), cfg);  // ... and stab
  EXPECT_TRUE(o.drifting);
  EXPECT_EQ(o.event, DriftEvent::StartThrottle);
  // Holding full throttle through a corner is not a stab.
  DriftModel held;
  for (int i = 0; i < 60; ++i) ASSERT_FALSE(held.Step(Sample(At(20, 0), 1.0, 0.8, false, -0.5), cfg).drifting);
}

TEST(DriftMath, ThrottleSetsTheAngle) {
  DriftSettings cfg;
  DriftModel m = LeftSlide(cfg);
  const double full = TargetAngleDeg(cfg.angle);
  EXPECT_NEAR(m.Step(Sample(At(20, 30), 1.0, -0.3), cfg).target_deg, full, 1e-6);
  EXPECT_NEAR(m.Step(Sample(At(20, 30), 0.5, -0.3), cfg).target_deg, full * (0.15 + 0.85 * 0.5), 1e-6);
  EXPECT_NEAR(m.Step(Sample(At(20, 30), 0.0, -0.3), cfg).target_deg, full * 0.15, 1e-6);
  // A bigger Angle slider, a bigger angle.
  DriftSettings wide = cfg;
  wide.angle = 100;
  DriftModel w = LeftSlide(wide);
  EXPECT_GT(w.Step(Sample(At(20, 30), 1.0, -0.3), wide).target_deg, full);
}

TEST(DriftMath, TheStickSetsTheTurn) {
  DriftSettings cfg;
  const double full = TargetAngleDeg(cfg.angle);
  auto yaw_for = [&](double steer) {
    DriftModel m = LeftSlide(cfg, full);  // at the target angle, so only the stick asks for a turn
    return m.Step(Sample(At(20, full), 1.0, steer, false, 0.0), cfg).yaw_accel;
  };
  const double into = yaw_for(-1.0), centred = yaw_for(0.0), counter = yaw_for(0.6), full_counter = yaw_for(1.0);
  EXPECT_GT(into, centred);         // into the corner: tighter
  EXPECT_GT(centred, 0.0);          // centred: the slide keeps turning its own way, gently
  EXPECT_GT(centred, counter);      // counter-steer: straighter
  EXPECT_LT(full_counter, 0.0);     // full counter-steer turns the nose back
}

TEST(DriftMath, TheCarIsTurnedTowardTheTargetAngle) {
  DriftSettings cfg;
  const double full = TargetAngleDeg(cfg.angle);
  DriftModel under = LeftSlide(cfg, 10);
  DriftModel over = LeftSlide(cfg, full + 25);
  // Under the angle: the nose is turned further in (+, left); over it: back out, even with the stick centred.
  EXPECT_GT(under.Step(Sample(At(20, 10), 1.0, 0.0), cfg).yaw_accel,
            over.Step(Sample(At(20, full + 25), 1.0, 0.0), cfg).yaw_accel);
  EXPECT_LT(over.Step(Sample(At(20, full + 25), 1.0, 0.0), cfg).yaw_accel, 0.0);
}

TEST(DriftMath, AssistOffNeverTurnsTheCar) {
  DriftSettings cfg;
  cfg.assist = 0;
  DriftModel m = LeftSlide(cfg);
  for (double steer : {-1.0, 0.0, 1.0})
    for (double slip : {5.0, 30.0, 80.0})
      EXPECT_EQ(m.Step(Sample(At(20, slip), 1.0, steer, false, 2.0), cfg).yaw_accel, 0.0);
}

TEST(DriftMath, TheVelocityTurnsTowardTheTargetAtALimitedRate) {
  DriftSettings tight;
  tight.balance = 0;
  DriftSettings loose;
  loose.balance = 100;
  DriftModel a = LeftSlide(tight, 10);
  DriftModel b = LeftSlide(loose, 10);
  const DriftOutput oa = a.Step(Sample(At(20, 10), 1.0, -0.3), tight);
  const DriftOutput ob = b.Step(Sample(At(20, 10), 1.0, -0.3), loose);
  ASSERT_TRUE(oa.set_velocity);
  EXPECT_NEAR(oa.speed, 20.0, 1e-9);
  const double step_a = oa.slip_next - 10 * kRad, step_b = ob.slip_next - 10 * kRad;
  EXPECT_GT(step_a, 0.0);  // toward the bigger target
  EXPECT_LE(step_a, 40.0 * kRad * kTick + 1e-9);
  EXPECT_GT(step_b, step_a);  // looser = faster
  EXPECT_LE(step_b, 200.0 * kRad * kTick + 1e-9);
  // Already at the target: it stays there.
  const double full = TargetAngleDeg(tight.angle);
  DriftModel c = LeftSlide(tight, full);
  EXPECT_NEAR(c.Step(Sample(At(20, full), 1.0, -0.3), tight).slip_next, full * kRad, 1e-9);
}

TEST(DriftMath, SwingingTheOtherWayLinksIntoANewSlide) {
  DriftSettings cfg;
  DriftModel m = LeftSlide(cfg);
  DriftOutput o;
  for (int i = 0; i < 30; ++i) o = m.Step(Sample(At(20, -15), 1.0, 0.8), cfg);  // the car swung into a right-hand slide
  EXPECT_TRUE(o.drifting);
  EXPECT_NEAR(o.target_deg, -TargetAngleDeg(cfg.angle), 1e-6);
}

TEST(DriftMath, StraightenedAndLiftedEndsTheSlide) {
  DriftSettings cfg;
  DriftModel m = LeftSlide(cfg);
  DriftOutput o;
  int ticks = 0;
  do {
    o = m.Step(Sample(At(20, 3), 0.0, 0.0), cfg);
    ++ticks;
  } while (o.drifting && ticks < 120);
  EXPECT_FALSE(o.drifting);
  EXPECT_EQ(o.event, DriftEvent::EndStraightened);
  EXPECT_NEAR(ticks * kTick, kExitHold, 2 * kTick);
  EXPECT_FALSE(o.set_velocity);
  EXPECT_EQ(o.yaw_accel, 0.0);
  // The grip comes back within the fade-out.
  for (int i = 0; i < int(kEngageOut / kTick) + 2; ++i) o = m.Step(Sample(At(20, 3), 0.0, 0.0), cfg);
  EXPECT_EQ(o.grip_cut, 0.0);
  EXPECT_EQ(o.event, DriftEvent::None);
}

TEST(DriftMath, ThrottleOrHandbrakeKeepsTheSlide) {
  DriftSettings cfg;
  DriftModel m = LeftSlide(cfg);
  for (int i = 0; i < 120; ++i) ASSERT_TRUE(m.Step(Sample(At(20, 3), 0.8, 0.0), cfg).drifting);
  for (int i = 0; i < 120; ++i) ASSERT_TRUE(m.Step(Sample(At(20, 3), 0.0, 0.0, true), cfg).drifting);
}

TEST(DriftMath, BrakeSlowOrBackwardsEndsIt) {
  DriftSettings cfg;
  {
    DriftModel m = LeftSlide(cfg);
    DriftSample s = Sample(At(20, 30), 0.0, -0.3);
    s.in.brake = 0.9f;
    DriftOutput o;
    for (int i = 0; i < 12; ++i) o = m.Step(s, cfg);
    EXPECT_FALSE(o.drifting);
    EXPECT_FALSE(m.drifting());
  }
  {
    DriftModel m = LeftSlide(cfg);
    EXPECT_EQ(m.Step(Sample(At(4, 30), 1.0, -0.3), cfg).event, DriftEvent::EndSlow);
  }
  {
    DriftModel m = LeftSlide(cfg);
    EXPECT_EQ(m.Step(Sample({3.0, -8.0}, 1.0, -0.3), cfg).event, DriftEvent::EndBackwards);
  }
}

TEST(DriftMath, NothingIsPushedInTheAirAndALongJumpEndsIt) {
  DriftSettings cfg;
  DriftModel m = LeftSlide(cfg);
  DriftSample s = Sample(At(20, 30), 1.0, -0.3);
  s.on_ground = false;
  DriftOutput o = m.Step(s, cfg);
  EXPECT_TRUE(o.drifting);
  EXPECT_FALSE(o.set_velocity);
  EXPECT_EQ(o.yaw_accel, 0.0);
  EXPECT_EQ(o.drive_accel, 0.0);
  for (int i = 0; i < 70; ++i) o = m.Step(s, cfg);
  EXPECT_FALSE(o.drifting);
}

TEST(DriftMath, DriveScalesWithThrottleAndPower) {
  DriftSettings cfg;
  DriftModel m = LeftSlide(cfg);
  const double full = m.Step(Sample(At(20, 30), 1.0, -0.3), cfg).drive_accel;
  const double half = m.Step(Sample(At(20, 30), 0.5, -0.3), cfg).drive_accel;
  EXPECT_NEAR(full, cfg.power / 100.0 * kDriveMax, 1e-9);
  EXPECT_NEAR(half, full / 2, 1e-9);
  cfg.power = 0;
  EXPECT_EQ(m.Step(Sample(At(20, 30), 1.0, -0.3), cfg).drive_accel, 0.0);
}

TEST(DriftMath, BadInputsAreSafe) {
  DriftSettings cfg;
  DriftModel m = LeftSlide(cfg);
  const double nan = std::numeric_limits<double>::quiet_NaN();
  DriftSample s = Sample(At(20, 30), 1.0, -0.3);
  s.dt = nan;
  s.yaw_rate = std::numeric_limits<double>::infinity();
  s.in.throttle = std::numeric_limits<float>::quiet_NaN();
  DriftOutput o = m.Step(s, cfg);
  EXPECT_TRUE(std::isfinite(o.yaw_accel));
  EXPECT_TRUE(std::isfinite(o.slip_next));
  EXPECT_TRUE(std::isfinite(o.drive_accel));
  s = Sample({nan, nan}, 1.0, -0.3);
  s.dt = 5.0;  // clamped to kMaxDt
  o = m.Step(s, cfg);
  EXPECT_TRUE(std::isfinite(o.slip_next));
  EXPECT_FALSE(o.drifting);  // a velocity that cannot be read is not moving forward
}

TEST(DriftMath, PresetsOrdered) {
  const DriftSettings b = PresetSettings(DriftPreset::Beginner), s = PresetSettings(DriftPreset::Street),
                      p = PresetSettings(DriftPreset::Pro);
  EXPECT_LT(b.angle, s.angle);
  EXPECT_LT(s.angle, p.angle);
  EXPECT_GT(b.assist, s.assist);
  EXPECT_GT(s.assist, p.assist);
  EXPECT_LT(b.balance, p.balance);
  EXPECT_EQ(PresetSettings(DriftPreset::Custom).angle, s.angle);
}

TEST(DriftMath, ResetClearsState) {
  DriftSettings cfg;
  DriftModel m = LeftSlide(cfg);
  ASSERT_TRUE(m.drifting());
  m.Reset();
  EXPECT_FALSE(m.drifting());
  EXPECT_EQ(m.Step(Sample(At(20, 30), 1.0, -0.3), cfg).grip_cut, 0.0);
}

// A handbrake held through a reset (an idle spell, a grip check) is not a press: it must be let go first.
TEST(DriftMath, AHandbrakeHeldThroughAResetIsNotAPress) {
  DriftSettings cfg;
  DriftModel m;
  m.Reset();
  EXPECT_FALSE(m.Step(Sample(At(20, 0), 1.0, -0.8, true), cfg).drifting);
  m.Step(Sample(At(20, 0), 1.0, -0.8, false), cfg);
  EXPECT_TRUE(m.Step(Sample(At(20, 0), 1.0, -0.8, true), cfg).drifting);
}
