// SPDX-License-Identifier: GPL-3.0-or-later
#include "resolver.h"

#include <cstring>
#include <vector>

namespace leonida {
namespace {
struct Token {
  uint8_t value;
  bool wild;
};

int HexVal(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

bool Parse(std::string_view s, std::vector<Token>& out) {
  size_t i = 0;
  while (i < s.size()) {
    if (s[i] == ' ') { ++i; continue; }
    size_t j = i;
    while (j < s.size() && s[j] != ' ') ++j;
    std::string_view tok = s.substr(i, j - i);
    if (tok == "?" || tok == "??") {
      out.push_back({0, true});
    } else if (tok.size() == 2 && HexVal(tok[0]) >= 0 && HexVal(tok[1]) >= 0) {
      out.push_back({static_cast<uint8_t>(HexVal(tok[0]) * 16 + HexVal(tok[1])), false});
    } else {
      return false;
    }
    i = j;
  }
  return !out.empty();
}
}  // namespace

std::vector<uintptr_t> FindMatches(std::span<const uint8_t> image, std::string_view ida_pattern, size_t limit) {
  std::vector<uintptr_t> out;
  std::vector<Token> pat;
  if (limit == 0 || !Parse(ida_pattern, pat) || image.size() < pat.size()) return out;

  size_t anchor = 0;
  while (anchor < pat.size() && pat[anchor].wild) ++anchor;
  if (anchor == pat.size()) return out;  // all wildcards: meaningless

  const uint8_t* base = image.data();
  const size_t last_start = image.size() - pat.size();
  size_t pos = 0;
  while (pos <= last_start) {
    // Find the next candidate by the first concrete byte.
    const void* hit = std::memchr(base + pos + anchor, pat[anchor].value, last_start - pos + 1);
    if (!hit) break;
    const size_t start = static_cast<const uint8_t*>(hit) - base - anchor;
    bool ok = start <= last_start;
    for (size_t k = 0; ok && k < pat.size(); ++k) {
      if (!pat[k].wild && base[start + k] != pat[k].value) ok = false;
    }
    if (ok) {
      out.push_back(start);
      if (out.size() >= limit) break;
    }
    pos = start + 1;
  }
  return out;
}

std::optional<uintptr_t> FindUnique(std::span<const uint8_t> image, std::string_view ida_pattern) {
  auto m = FindMatches(image, ida_pattern, 2);
  if (m.size() != 1) return std::nullopt;
  return m[0];
}

std::optional<uintptr_t> FindUniqueAcross(std::span<const ScanRegion> regions, std::string_view ida_pattern) {
  std::optional<uintptr_t> found;
  for (const auto& r : regions) {
    auto m = FindMatches(r.bytes, ida_pattern, 2);
    if (m.size() > 1) return std::nullopt;
    if (m.size() == 1) {
      if (found) return std::nullopt;
      found = r.rva + m[0];
    }
  }
  return found;
}

}  // namespace leonida
