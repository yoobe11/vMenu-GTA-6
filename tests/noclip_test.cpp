// SPDX-License-Identifier: GPL-3.0-or-later
// from worldsmith by worldsmithh (toggles.rs)
// Self Menu > Movement > No clip: the fly step along the camera and the landing height (src/features/noclip.h).
#include <gtest/gtest.h>

#include <numbers>
#include <optional>

#include "noclip.h"

using namespace leonida;
using namespace leonida::features;

namespace {

FlyInput Fwd(float f) {
  FlyInput in;
  in.fwd = f;
  return in;
}

}  // namespace

TEST(Noclip, ForwardAtYawZeroIsPlusY) {
  const auto p = NoclipStep({0, 0, 0}, 0, 0, Fwd(1), 12, 0.1f);
  ASSERT_TRUE(p.has_value());
  EXPECT_NEAR(p->x, 0.0f, 1e-5);
  EXPECT_NEAR(p->y, 1.2f, 1e-5);
  EXPECT_NEAR(p->z, 0.0f, 1e-5);
}

TEST(Noclip, QuarterTurnForwardIsMinusX) {
  const auto p = NoclipStep({0, 0, 0}, 0, std::numbers::pi_v<float> / 2, Fwd(1), 12, 0.1f);
  ASSERT_TRUE(p.has_value());
  EXPECT_NEAR(p->x, -1.2f, 1e-5);
  EXPECT_NEAR(p->y, 0.0f, 1e-5);
  EXPECT_NEAR(p->z, 0.0f, 1e-5);
}

TEST(Noclip, PitchUpClimbs) {
  const auto p = NoclipStep({0, 0, 0}, std::numbers::pi_v<float> / 2, 0, Fwd(1), 12, 0.1f);
  ASSERT_TRUE(p.has_value());
  EXPECT_NEAR(p->x, 0.0f, 1e-5);
  EXPECT_NEAR(p->y, 0.0f, 1e-5);
  EXPECT_NEAR(p->z, 1.2f, 1e-5);
}

TEST(Noclip, FastTriplesAndDtIsCapped) {
  FlyInput in = Fwd(1);
  in.fast = true;
  const auto p = NoclipStep({0, 0, 0}, 0, 0, in, 12, 0.5f);
  ASSERT_TRUE(p.has_value());
  EXPECT_NEAR(p->y, 3.6f, 1e-5);
}

TEST(Noclip, SideAndUp) {
  FlyInput side;
  side.side = 1;
  const auto s = NoclipStep({0, 0, 0}, 0, 0, side, 12, 0.1f);
  ASSERT_TRUE(s.has_value());
  EXPECT_NEAR(s->x, 1.2f, 1e-5);
  EXPECT_NEAR(s->y, 0.0f, 1e-5);
  EXPECT_NEAR(s->z, 0.0f, 1e-5);
  FlyInput up;
  up.up = 1;
  const auto u = NoclipStep({0, 0, 0}, 0, 0, up, 12, 0.1f);
  ASSERT_TRUE(u.has_value());
  EXPECT_NEAR(u->x, 0.0f, 1e-5);
  EXPECT_NEAR(u->y, 0.0f, 1e-5);
  EXPECT_NEAR(u->z, 1.2f, 1e-5);
}

TEST(Noclip, NoInputNoMove) {
  EXPECT_FALSE(NoclipStep({1, 2, 3}, 0.3f, 1.0f, FlyInput{}, 12, 0.1f).has_value());
  FlyInput fast_only;
  fast_only.fast = true;
  EXPECT_FALSE(NoclipStep({1, 2, 3}, 0, 0, fast_only, 12, 0.1f).has_value());
}

TEST(Noclip, LandZ) {
  EXPECT_NEAR(NoclipLandZ(10, -0.9f), 11.0f, 1e-5);
  EXPECT_NEAR(NoclipLandZ(10, std::nullopt), 11.1f, 1e-5);
}

TEST(Noclip, SpeedsAreTheListOrder) {
  ASSERT_EQ(std::size(kNoclipSpeedMps), 5u);
  EXPECT_EQ(kNoclipSpeedMps[0], 4.0f);
  EXPECT_EQ(kNoclipSpeedMps[1], 12.0f);
  EXPECT_EQ(kNoclipSpeedMps[2], 24.0f);
  EXPECT_EQ(kNoclipSpeedMps[3], 48.0f);
  EXPECT_EQ(kNoclipSpeedMps[4], 90.0f);
  EXPECT_EQ(kNoclipMaxDt, 0.1f);
  EXPECT_EQ(kNoclipFastMult, 3.0f);
}
