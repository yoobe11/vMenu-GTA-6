// SPDX-License-Identifier: GPL-3.0-or-later
#include "version.h"

#include <algorithm>
#include <array>

namespace leonida {
namespace {
constexpr std::string_view kSupportedBuild = "1.0.2.1";
constexpr uint32_t kSizeOfImage = 0x0B06D000;
constexpr uint32_t kAge = 1;
constexpr std::array<uint8_t, 16> kGuid = {0xBA, 0x12, 0x69, 0x2A, 0x4F, 0xEB, 0x7F, 0x42,
                                           0x4C, 0x4C, 0x44, 0x20, 0x50, 0x44, 0x42, 0x2E};
}  // namespace

bool IsSupportedBuild(std::string_view build) { return build == kSupportedBuild; }

std::optional<std::string> IdentifyBuild(uint32_t size_of_image, std::span<const uint8_t, 16> guid,
                                         uint32_t age) {
  if (size_of_image == kSizeOfImage && age == kAge && std::equal(guid.begin(), guid.end(), kGuid.begin()))
    return std::string(kSupportedBuild);
  return std::nullopt;
}

}  // namespace leonida
