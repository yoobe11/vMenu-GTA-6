// SPDX-License-Identifier: GPL-3.0-or-later
// The build-version label's text (build_info.h): pure formatting, plus the generated build's own values.
#include <gtest/gtest.h>

#include <string>

#include "build_info.h"

using namespace leonida;

namespace {
const std::string kDot = " \xC2\xB7 ";  // U+00B7 in UTF-8
}

TEST(BuildInfo, FormatsMajorMinorBuildAndHash) {
  EXPECT_EQ(FormatBuildVersion(0, 1, 234, "72256a5", false), "v0.1.234" + kDot + "72256a5");
}

TEST(BuildInfo, ADirtyTreeAddsAPlus) {
  EXPECT_EQ(FormatBuildVersion(0, 1, 234, "72256a5", true), "v0.1.234" + kDot + "72256a5+");
}

TEST(BuildInfo, NoGitIsUnknown) {
  EXPECT_EQ(FormatBuildVersion(0, 1, 0, "", false), "v0.1.0" + kDot + "unknown");
  EXPECT_EQ(FormatBuildVersion(0, 1, 0, "unknown", true), "v0.1.0" + kDot + "unknown");  // no plus on "unknown"
}

TEST(BuildInfo, TheReleaseVersionIsMajorMinorBuild) {
  EXPECT_EQ(FormatReleaseVersion(0, 1, 234), "0.1.234");
}

TEST(BuildInfo, TheGeneratedBuildInfoMatchesTheText) {
  const BuildInfo& b = GetBuildInfo();
  EXPECT_GE(b.build, 0);
  EXPECT_EQ(BuildVersionText(), FormatBuildVersion(b.major, b.minor, b.build, b.hash, b.dirty));
  EXPECT_EQ(BuildVersionText().rfind("v", 0), 0u);
}
