// SPDX-License-Identifier: GPL-3.0-or-later
// Design from Worldsmith's script-thread scan (worldsmith by worldsmithh, GPL-3.0-or-later);
// re-implemented here, see docs/worldsmith-architecture.md §4.
#include "native_map.h"

#include <algorithm>
#include <cstring>
#include <optional>
#include <unordered_set>

namespace leonida {

namespace {
// `len` bytes at `rva`, if they lie entirely inside one region.
std::optional<std::span<const uint8_t>> Bytes(std::span<const ScanRegion> code, uint64_t rva, size_t len) {
  for (const auto& r : code) {
    if (rva >= r.rva && rva - r.rva <= r.bytes.size() && r.bytes.size() - (rva - r.rva) >= len) {
      return r.bytes.subspan(static_cast<size_t>(rva - r.rva), len);
    }
  }
  return std::nullopt;
}

uint32_t U32(const uint8_t* p) {
  uint32_t v;
  std::memcpy(&v, p, 4);
  return v;
}

// The js target after `cmp [rcx+0x10],0` at f[q]; Worldsmith's window is k in [q+4, min(q+16, len-6)).
std::optional<uint64_t> JsTarget(std::span<const uint8_t> f, size_t q, uint64_t begin) {
  const size_t stop = std::min(q + 16, f.size() >= 6 ? f.size() - 6 : 0);
  for (size_t k = q + 4; k < stop; ++k) {
    if (f[k] == 0x78) return begin + k + 2 + static_cast<int64_t>(static_cast<int8_t>(f[k + 1]));
    if (f[k] == 0x0F && f[k + 1] == 0x88) {
      return begin + k + 6 + static_cast<int64_t>(static_cast<int32_t>(U32(&f[k + 2])));
    }
  }
  return std::nullopt;
}
}  // namespace

std::unordered_map<uint64_t, uint32_t> ParseNativeHandlers(std::span<const uint8_t> pdata,
                                                           std::span<const ScanRegion> code) {
  static constexpr uint8_t kCmp[4] = {0x83, 0x79, 0x10, 0x00};
  std::unordered_map<uint64_t, uint32_t> ids;
  std::unordered_set<uint64_t> dups;
  for (size_t at = 0; at + 12 <= pdata.size(); at += 12) {
    const uint32_t begin = U32(&pdata[at]);
    const uint32_t end = U32(&pdata[at + 4]);
    if (end <= begin || end - begin < 0x10) continue;
    if (!Bytes(code, begin, end - begin)) continue;  // whole function inside the code
    const auto f = *Bytes(code, begin, std::min<uint32_t>(end - begin, 0x50));
    size_t q = 0;
    bool found = false;
    for (; q + 4 <= f.size(); ++q) {
      if (std::memcmp(&f[q], kCmp, 4) == 0) {
        found = true;
        break;
      }
    }
    if (!found) continue;
    const auto target = JsTarget(f, q, begin);
    if (!target) continue;
    const auto c = Bytes(code, *target, 24);
    if (!c) continue;
    for (size_t k = 0; k < 14; ++k) {
      const uint8_t rex = (*c)[k], op = (*c)[k + 1];
      if ((rex == 0x48 || rex == 0x49) && op >= 0xB8 && op <= 0xBF) {
        uint64_t id;
        std::memcpy(&id, &(*c)[k + 2], 8);
        if (!ids.emplace(id, begin).second) dups.insert(id);
        break;
      }
    }
  }
  for (uint64_t d : dups) ids.erase(d);
  return ids;
}

}  // namespace leonida
