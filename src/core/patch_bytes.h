// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace leonida {

// What sits at a function entry or a call site, read before Leonida patches anything.
enum class EntryKind {
  Unpatched,   // none of the jump forms below
  JmpRel8,     // EB rel8
  JmpRel32,    // E9 rel32 (MinHook, Worldsmith's vmhook, most detour libraries)
  CallRel32,   // E8 rel32
  JmpAbsRip,   // FF 25 00000000 + imm64 (14-byte absolute jump)
  MovRaxJmp,   // 48 B8 imm64, FF E0 (mov rax, imm64; jmp rax)
};

struct EntryInfo {
  EntryKind kind = EntryKind::Unpatched;
  // Absolute destination when it can be computed from the bytes alone (rel forms use `address`,
  // FF 25 with a zero displacement and mov rax/jmp rax carry it inline).
  std::optional<uint64_t> target;
  bool patched() const { return kind != EntryKind::Unpatched && kind != EntryKind::CallRel32; }
};

// `bytes` are the first bytes at `address` (at least 14 to recognise every form).
EntryInfo ClassifyEntry(std::span<const uint8_t> bytes, uint64_t address);
std::string_view EntryKindName(EntryKind k);

}  // namespace leonida
