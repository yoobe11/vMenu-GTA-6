// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace leonida {

// "[<unix secs>.<ms>] <text>", the same shape Worldsmith's log uses.
std::string FormatLogLine(uint64_t unix_ms, std::string_view text);

std::string FormatGameBuildLine(std::string_view build, uintptr_t base);
// `build` empty means no identity at all, printed as "unknown".
std::string FormatNotSupportedLine(std::string_view build);
std::string FormatGateLine(std::string_view build);
std::string FormatAddressLine(std::string_view name, std::optional<uintptr_t> rva, uintptr_t base);

}  // namespace leonida
