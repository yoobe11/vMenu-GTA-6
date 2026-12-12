// SPDX-License-Identifier: GPL-3.0-or-later
#include "pe.h"

#include <cstring>

namespace leonida {

namespace {
template <class T>
T At(const uint8_t* p, size_t off) {
  T v;
  std::memcpy(&v, p + off, sizeof v);
  return v;
}
}  // namespace

std::optional<PeIdentity> ReadPeIdentity(const ReadFn& read) {
  uint8_t dos[0x40];
  if (!read(0, dos, sizeof dos) || At<uint16_t>(dos, 0) != 0x5A4D) return std::nullopt;
  const uint32_t nt = At<uint32_t>(dos, 0x3c);
  if (nt < 0x40 || nt > 0x1000) return std::nullopt;

  constexpr size_t kOptSize = 112 + 16 * 8;  // PE32+ optional header with 16 data directories
  uint8_t hdr[24 + kOptSize];
  if (!read(nt, hdr, sizeof hdr)) return std::nullopt;
  if (At<uint32_t>(hdr, 0) != 0x00004550) return std::nullopt;
  if (At<uint16_t>(hdr, 20) < kOptSize) return std::nullopt;
  const uint8_t* opt = hdr + 24;
  if (At<uint16_t>(opt, 0) != 0x20B) return std::nullopt;

  PeIdentity id;
  id.size_of_image = At<uint32_t>(opt, 56);
  const uint32_t dbg_rva = At<uint32_t>(opt, 112 + 6 * 8);
  const uint32_t dbg_size = At<uint32_t>(opt, 112 + 6 * 8 + 4);
  if (id.size_of_image == 0 || dbg_rva == 0 || dbg_rva >= id.size_of_image) return std::nullopt;

  const uint32_t count = dbg_size / 28 > 16 ? 16 : dbg_size / 28;
  for (uint32_t i = 0; i < count; ++i) {
    uint8_t e[28];
    if (!read(dbg_rva + i * 28, e, sizeof e)) return std::nullopt;
    if (At<uint32_t>(e, 12) != 2) continue;  // IMAGE_DEBUG_TYPE_CODEVIEW
    const uint32_t data = At<uint32_t>(e, 20);
    if (data == 0 || data >= id.size_of_image) continue;
    uint8_t cv[24];
    if (!read(data, cv, sizeof cv) || At<uint32_t>(cv, 0) != 0x53445352) continue;  // "RSDS"
    std::memcpy(id.guid.data(), cv + 4, 16);
    id.age = At<uint32_t>(cv, 20);
    return id;
  }
  return std::nullopt;
}

std::optional<std::vector<PeSection>> ReadPeSections(const ReadFn& read) {
  uint8_t dos[0x40];
  if (!read(0, dos, sizeof dos) || At<uint16_t>(dos, 0) != 0x5A4D) return std::nullopt;
  const uint32_t nt = At<uint32_t>(dos, 0x3c);
  if (nt < 0x40 || nt > 0x1000) return std::nullopt;
  uint8_t hdr[24];
  if (!read(nt, hdr, sizeof hdr) || At<uint32_t>(hdr, 0) != 0x00004550) return std::nullopt;
  const uint16_t count = At<uint16_t>(hdr, 6);
  const uint16_t opt_size = At<uint16_t>(hdr, 20);
  if (count == 0 || count > 96) return std::nullopt;
  std::vector<PeSection> out;
  for (uint16_t i = 0; i < count; ++i) {
    uint8_t s[40];
    if (!read(nt + 24 + opt_size + i * 40u, s, sizeof s)) return std::nullopt;
    PeSection sec{At<uint32_t>(s, 12), At<uint32_t>(s, 8), At<uint32_t>(s, 36)};
    std::memcpy(sec.name.data(), s, 8);
    out.push_back(sec);
  }
  return out;
}

std::optional<PeDirectory> ReadPeDirectory(const ReadFn& read, uint32_t index) {
  uint8_t dos[0x40];
  if (index >= 16 || !read(0, dos, sizeof dos) || At<uint16_t>(dos, 0) != 0x5A4D) return std::nullopt;
  const uint32_t nt = At<uint32_t>(dos, 0x3c);
  if (nt < 0x40 || nt > 0x1000) return std::nullopt;
  constexpr size_t kOptSize = 112 + 16 * 8;
  uint8_t hdr[24 + kOptSize];
  if (!read(nt, hdr, sizeof hdr) || At<uint32_t>(hdr, 0) != 0x00004550) return std::nullopt;
  const uint8_t* opt = hdr + 24;
  if (At<uint16_t>(opt, 0) != 0x20B || At<uint32_t>(opt, 108) <= index) return std::nullopt;  // NumberOfRvaAndSizes
  PeDirectory d{At<uint32_t>(opt, 112 + index * 8), At<uint32_t>(opt, 112 + index * 8 + 4)};
  if (d.rva == 0 || d.size == 0) return std::nullopt;
  return d;
}

}  // namespace leonida
