// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <string_view>

namespace leonida {

// Jenkins one-at-a-time hash over the bytes as given (no case folding), the same as Worldsmith's
// garage::joaat; control names such as "INPUT_FRONTEND_UP" are hashed in upper case.
constexpr uint32_t Joaat(std::string_view s) {
  uint32_t h = 0;
  for (const char c : s) {
    h += static_cast<uint8_t>(c);
    h += h << 10;
    h ^= h >> 6;
  }
  h += h << 3;
  h ^= h >> 11;
  h += h << 15;
  return h;
}

}  // namespace leonida
