// SPDX-License-Identifier: GPL-3.0-or-later
#include "build_info.h"

namespace leonida {

std::string FormatBuildVersion(int major, int minor, int build, std::string_view hash, bool dirty) {
  const bool known = !hash.empty() && hash != "unknown";
  std::string s = "v" + std::to_string(major) + "." + std::to_string(minor) + "." + std::to_string(build);
  s += " \xC2\xB7 ";
  s += known ? hash : std::string_view("unknown");
  if (known && dirty) s += '+';
  return s;
}

std::string FormatReleaseVersion(int major, int minor, int build) {
  return std::to_string(major) + "." + std::to_string(minor) + "." + std::to_string(build);
}

const std::string& BuildVersionText() {
  static const std::string text = [] {
    const BuildInfo& b = GetBuildInfo();
    return FormatBuildVersion(b.major, b.minor, b.build, b.hash, b.dirty);
  }();
  return text;
}

}  // namespace leonida
