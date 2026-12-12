// SPDX-License-Identifier: GPL-3.0-or-later
#include "patch_bytes.h"

#include <cstring>

namespace leonida {

EntryInfo ClassifyEntry(std::span<const uint8_t> b, uint64_t address) {
  auto rel32 = [&](size_t at) {
    int32_t v;
    std::memcpy(&v, &b[at], 4);
    return static_cast<int64_t>(v);
  };
  auto u64 = [&](size_t at) {
    uint64_t v;
    std::memcpy(&v, &b[at], 8);
    return v;
  };
  if (b.size() >= 5 && (b[0] == 0xE9 || b[0] == 0xE8)) {
    return {b[0] == 0xE9 ? EntryKind::JmpRel32 : EntryKind::CallRel32, address + 5 + rel32(1)};
  }
  if (b.size() >= 2 && b[0] == 0xEB) {
    return {EntryKind::JmpRel8, address + 2 + static_cast<int64_t>(static_cast<int8_t>(b[1]))};
  }
  if (b.size() >= 6 && b[0] == 0xFF && b[1] == 0x25) {
    // jmp [rip+disp32]; the target is inline only when disp32 == 0.
    if (b.size() >= 14 && rel32(2) == 0) return {EntryKind::JmpAbsRip, u64(6)};
    return {EntryKind::JmpAbsRip, std::nullopt};
  }
  if (b.size() >= 12 && b[0] == 0x48 && b[1] == 0xB8 && b[10] == 0xFF && b[11] == 0xE0) {
    return {EntryKind::MovRaxJmp, u64(2)};
  }
  return {};
}

std::string_view EntryKindName(EntryKind k) {
  switch (k) {
    case EntryKind::Unpatched: return "unpatched";
    case EntryKind::JmpRel8: return "jmp rel8";
    case EntryKind::JmpRel32: return "jmp rel32";
    case EntryKind::CallRel32: return "call rel32";
    case EntryKind::JmpAbsRip: return "jmp [rip]";
    case EntryKind::MovRaxJmp: return "mov rax/jmp rax";
  }
  return "?";
}

}  // namespace leonida
