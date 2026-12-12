// SPDX-License-Identifier: GPL-3.0-or-later
#include "logfmt.h"

#include <cstdio>

namespace leonida {

namespace {
std::string Hex(uint64_t v) {
  char buf[32];
  std::snprintf(buf, sizeof buf, "%llx", static_cast<unsigned long long>(v));
  return buf;
}
}  // namespace

std::string FormatLogLine(uint64_t unix_ms, std::string_view text) {
  char buf[48];
  std::snprintf(buf, sizeof buf, "[%llu.%03llu] ", static_cast<unsigned long long>(unix_ms / 1000),
                static_cast<unsigned long long>(unix_ms % 1000));
  return std::string(buf).append(text);
}

std::string FormatGameBuildLine(std::string_view build, uintptr_t base) {
  return "game build " + std::string(build) + " at 0x" + Hex(base);
}

std::string FormatNotSupportedLine(std::string_view build) {
  return "GTA VI " + std::string(build.empty() ? "unknown" : build) +
         " is not supported, nothing was changed";
}

std::string FormatGateLine(std::string_view build) {
  return "version gate: GTA VI " + std::string(build) + " is supported";
}

std::string FormatAddressLine(std::string_view name, std::optional<uintptr_t> rva, uintptr_t base) {
  if (!rva) return "missed " + std::string(name) + ": signature not found or not unique";
  return "resolved " + std::string(name) + " at 0x" + Hex(base + *rva) + " (image+0x" + Hex(*rva) + ")";
}

}  // namespace leonida
