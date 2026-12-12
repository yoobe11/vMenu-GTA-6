// SPDX-License-Identifier: GPL-3.0-or-later
// The build's version label: v<major>.<minor>.<build> + " · " + the short commit hash (+ "+" for uncommitted
// changes). The build number is the number of commits on HEAD, so it counts the iterations. The values come from
// a file generated at build time (cmake/gen_build_info.cmake), so every build is current without re-running CMake.
// Shown in the menu's footer and written to the log's start line.
#pragma once
#include <string>
#include <string_view>

namespace leonida {

struct BuildInfo {
  int major = 0, minor = 0, build = 0;
  const char* hash = "unknown";  // the short commit hash, "unknown" without git
  bool dirty = false;            // tracked files had uncommitted changes at build time
};

// The values this binary was built with (generated: build/generated/build_info_gen.cpp).
const BuildInfo& GetBuildInfo();

// "v0.1.234 · 72256a5", or "v0.1.234 · 72256a5+" when dirty. An empty hash reads "unknown" (never given a "+").
// The separator is U+00B7 in UTF-8.
std::string FormatBuildVersion(int major, int minor, int build, std::string_view hash, bool dirty);
// "0.1.234": the release version package-release.cmd names the zip from.
std::string FormatReleaseVersion(int major, int minor, int build);
// FormatBuildVersion of GetBuildInfo(), built once.
const std::string& BuildVersionText();

}  // namespace leonida
