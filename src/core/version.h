// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace leonida {

// True only for the game build this mod supports ("1.0.2.1").
bool IsSupportedBuild(std::string_view build);

// Identifies the game by SizeOfImage + CodeView (RSDS) GUID + age, never by an RVA.
// Returns the build name for a known identity, nullopt otherwise.
std::optional<std::string> IdentifyBuild(uint32_t size_of_image, std::span<const uint8_t, 16> guid,
                                         uint32_t age);

}  // namespace leonida
