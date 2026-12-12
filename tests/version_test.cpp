// SPDX-License-Identifier: GPL-3.0-or-later
#include <gtest/gtest.h>

#include <array>

#include "version.h"

using namespace leonida;

namespace {
constexpr std::array<uint8_t, 16> kGuid = {0xBA, 0x12, 0x69, 0x2A, 0x4F, 0xEB, 0x7F, 0x42,
                                           0x4C, 0x4C, 0x44, 0x20, 0x50, 0x44, 0x42, 0x2E};
}

TEST(Version, VersionGate_RejectsUnknownBuild) {
  EXPECT_TRUE(IsSupportedBuild("1.0.2.1"));
  EXPECT_FALSE(IsSupportedBuild("1.0.3.0"));
  EXPECT_FALSE(IsSupportedBuild(""));
}

TEST(Version, IdentifyBuild_KnownIdentity) {
  auto b = IdentifyBuild(0x0B06D000, kGuid, 1);
  ASSERT_TRUE(b.has_value());
  EXPECT_EQ(*b, "1.0.2.1");
  EXPECT_TRUE(IsSupportedBuild(*b));
}

TEST(Version, IdentifyBuild_WrongSizeGuidOrAge) {
  EXPECT_FALSE(IdentifyBuild(0x0B06D001, kGuid, 1));
  EXPECT_FALSE(IdentifyBuild(0x0B06D000, kGuid, 2));
  auto bad = kGuid;
  bad[15] ^= 1;
  EXPECT_FALSE(IdentifyBuild(0x0B06D000, bad, 1));
}
