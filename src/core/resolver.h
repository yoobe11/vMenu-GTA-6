// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace leonida {

// Scans `image` for an IDA-style pattern ("48 8B ?? 05", "?" or "??" are wildcards).
// Returns the offset of the match only if there is exactly one; nullopt for 0 or 2+ matches,
// an empty image, or a malformed pattern.
std::optional<uintptr_t> FindUnique(std::span<const uint8_t> image, std::string_view ida_pattern);

// Up to `limit` match offsets (ascending). Used to prove uniqueness across several regions.
std::vector<uintptr_t> FindMatches(std::span<const uint8_t> image, std::string_view ida_pattern,
                                   size_t limit = 2);

// A piece of the mapped image scanned in place; `rva` is where bytes[0] sits in the image.
struct ScanRegion {
  std::span<const uint8_t> bytes;
  uintptr_t rva = 0;
};

// Note: a signature that straddles the boundary between two regions is not found (a false negative,
// never a false positive).
// Image-wide uniqueness over several regions: one match in total, else nullopt. Returns the RVA.
std::optional<uintptr_t> FindUniqueAcross(std::span<const ScanRegion> regions, std::string_view ida_pattern);

}  // namespace leonida
