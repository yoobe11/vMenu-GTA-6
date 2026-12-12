// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

namespace leonida {

struct PeIdentity {
  uint32_t size_of_image = 0;
  std::array<uint8_t, 16> guid{};
  uint32_t age = 0;
};

// Reads `n` bytes at image offset `rva`; returns false if they cannot be read (never faults).
using ReadFn = std::function<bool(uint32_t rva, void* dst, size_t n)>;

// Parses the mapped PE headers through `read`: SizeOfImage plus the CodeView (type 2) RSDS GUID
// and age from the debug directory. Every length and offset is bounds-checked.
std::optional<PeIdentity> ReadPeIdentity(const ReadFn& read);

struct PeSection {
  uint32_t rva = 0;
  uint32_t virtual_size = 0;
  uint32_t characteristics = 0;
  std::array<char, 8> name{};  // not NUL-terminated when 8 characters long
  bool executable() const { return (characteristics & (0x20000000u | 0x20u)) != 0; }
};

// Section table of the mapped image, bounds-checked (at most 96 sections).
std::optional<std::vector<PeSection>> ReadPeSections(const ReadFn& read);

struct PeDirectory {
  uint32_t rva = 0;
  uint32_t size = 0;
};
// Data directory `index` of a PE32+ image (3 = exception directory, i.e. .pdata); nullopt if the
// headers are unreadable or the entry is absent.
std::optional<PeDirectory> ReadPeDirectory(const ReadFn& read, uint32_t index);

}  // namespace leonida
