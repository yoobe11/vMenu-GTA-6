// SPDX-License-Identifier: GPL-3.0-or-later
#include <gtest/gtest.h>

#include "logfmt.h"

using namespace leonida;

TEST(LogFmt, LineHasUnixSecondsWithMillis) {
  EXPECT_EQ(FormatLogLine(1733600000123ULL, "hello"), "[1733600000.123] hello");
  EXPECT_EQ(FormatLogLine(5007ULL, "x"), "[5.007] x");
  EXPECT_EQ(FormatLogLine(0, ""), "[0.000] ");
}

TEST(LogFmt, GameBuildLine) {
  EXPECT_EQ(FormatGameBuildLine("1.0.2.1", 0x7ffdb5cf0000ULL), "game build 1.0.2.1 at 0x7ffdb5cf0000");
}

TEST(LogFmt, NotSupportedLineUsesUnknownWithoutIdentity) {
  EXPECT_EQ(FormatNotSupportedLine(""), "GTA VI unknown is not supported, nothing was changed");
  EXPECT_EQ(FormatNotSupportedLine("1.0.3.0"), "GTA VI 1.0.3.0 is not supported, nothing was changed");
}

TEST(LogFmt, GateLineForSupportedBuild) {
  EXPECT_EQ(FormatGateLine("1.0.2.1"), "version gate: GTA VI 1.0.2.1 is supported");
}

TEST(LogFmt, AddressLines) {
  EXPECT_EQ(FormatAddressLine("script_tick", 0x2a6520, 0x10000000),
            "resolved script_tick at 0x102a6520 (image+0x2a6520)");
  EXPECT_EQ(FormatAddressLine("pad_stick", std::nullopt, 0x10000000),
            "missed pad_stick: signature not found or not unique");
}
