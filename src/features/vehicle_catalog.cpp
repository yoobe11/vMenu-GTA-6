// SPDX-License-Identifier: GPL-3.0-or-later
#include "vehicle_catalog.h"

#include <cctype>

#include "mod_shop_names.h"

namespace leonida::features {

namespace {

constexpr uint64_t Rotl(uint64_t x, int r) { return (x << r) | (x >> (64 - r)); }
constexpr uint64_t Fmix(uint64_t k) {
  k ^= k >> 33;
  k *= 0xff51afd7ed558ccdull;
  k ^= k >> 33;
  k *= 0xc4ceb9fe1a85ec53ull;
  k ^= k >> 33;
  return k;
}
uint64_t Load(const std::string& s, size_t at, size_t n) {  // little-endian, n <= 8 bytes
  uint64_t v = 0;
  for (size_t i = 0; i < n; ++i) v |= uint64_t(uint8_t(s[at + i])) << (8 * i);
  return v;
}

}  // namespace

// from vicehook (MIT, Ethan Aldrich): model keys are MurmurHash3_x64_128 (seed 0) lo64.
// from gta6master (MIT): the same model keys.
uint64_t ModelKey(std::string_view name) {
  std::string s(name);
  for (char& ch : s) ch = char(std::tolower(uint8_t(ch)));
  constexpr uint64_t c1 = 0x87c37b91114253d5ull, c2 = 0x4cf5ad432745937full;
  uint64_t h1 = 0, h2 = 0;
  const size_t len = s.size(), blocks = len / 16;
  for (size_t b = 0; b < blocks; ++b) {
    uint64_t k1 = Load(s, b * 16, 8), k2 = Load(s, b * 16 + 8, 8);
    k1 *= c1; k1 = Rotl(k1, 31); k1 *= c2; h1 ^= k1;
    h1 = Rotl(h1, 27); h1 += h2; h1 = h1 * 5 + 0x52dce729;
    k2 *= c2; k2 = Rotl(k2, 33); k2 *= c1; h2 ^= k2;
    h2 = Rotl(h2, 31); h2 += h1; h2 = h2 * 5 + 0x38495ab5;
  }
  const size_t at = blocks * 16, tail = len & 15;
  if (tail > 8) {
    uint64_t k2 = Load(s, at + 8, tail - 8);
    k2 *= c2; k2 = Rotl(k2, 33); k2 *= c1; h2 ^= k2;
  }
  if (tail > 0) {
    uint64_t k1 = Load(s, at, tail > 8 ? 8 : tail);
    k1 *= c1; k1 = Rotl(k1, 31); k1 *= c2; h1 ^= k1;
  }
  h1 ^= len; h2 ^= len;
  h1 += h2; h2 += h1;
  h1 = Fmix(h1); h2 = Fmix(h2);
  h1 += h2;
  return h1;
}

// Leonida: its own name, else the prettified model name.
std::string VehicleRowLabel(const leonida_tables::VehicleModel& v) {
  if (v.leonida_name && v.leonida_name[0] != '\0') return v.leonida_name;
  return mod_shop::PrettyName(v.model);
}

std::string VehicleClassLabel(const leonida_tables::VehicleClass& c) {
  return std::string(c.title) + " (" + std::to_string(c.count) + ")";
}

Placement PlaceSpawn(const leonida_tables::VehicleModel& v, const SpawnPrefs& p, SpawnSite site) {
  Placement r{5.0f, 0.0f, false, true, false, 0.0f};
  if (site == SpawnSite::Trailer) {
    r.forward_m = -10.0f;
    return r;
  }
  if (v.flags & 0x10) r.forward_m = 9.0f;
  if (site == SpawnSite::Spooner) return r;
  const bool air = p.aircraft_in_air && IsAircraft(v);
  r.seat = p.inside || air;
  if (air) {
    r.up_m = 400.0f;
    r.on_ground = false;
    r.engine_on = true;
    if (IsPlane(v)) r.forward_speed = 50.0f;
  }
  return r;
}

}  // namespace leonida::features
