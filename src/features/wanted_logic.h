// SPDX-License-Identifier: GPL-3.0-or-later
// from worldsmith by worldsmithh (wanted.rs, toggles.rs)
// Wanted Level Menu > Suspect stars / Lock suspect stars: the law-standing tiers and the clear-heat log line.
// Pure, no natives.
#pragma once
#include <cstdint>
#include <cstdio>
#include <string>

namespace leonida::features {

// The faction standing (a hash) of each suspect-star tier 0..6 (wanted.rs:174 CRIME_TIERS).
inline constexpr uint32_t kCrimeTiers[7] = {0, 0xDCE6E966, 0xB846A9F9, 0x79899614, 0x622EEB4E, 0x5D81EFFB, 0x9326A70C};

// The tier a standing hash is: its index in kCrimeTiers, 0 for an unknown value (wanted.rs:177-180).
constexpr int TierOf(uint32_t standing) {
  for (int i = 0; i < 7; ++i)
    if (kCrimeTiers[i] == standing) return i;
  return 0;
}

// wanted.rs:168: "wanted: cleared (records <hex> -> <hex>, law standing <hex> -> <hex>)".
inline std::string ClearedText(uint32_t records_before, uint32_t records_after, uint32_t standing_before,
                               uint32_t standing_after) {
  char buf[128];
  std::snprintf(buf, sizeof buf, "wanted: cleared (records %x -> %x, law standing %x -> %x)", records_before,
                records_after, standing_before, standing_after);
  return buf;
}

}  // namespace leonida::features
