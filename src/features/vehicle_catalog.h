// SPDX-License-Identifier: GPL-3.0-or-later
// The vehicle catalog behind Spawn Vehicle (docs/spawn-vehicle-map.md): Leonida's classes and order, the model keys,
// the row labels and where a spawn goes. Pure; no game calls.
// Leonida: classes, order, names.
// from vicehook (MIT, Ethan Aldrich): 64-bit model keys; from gta6master (MIT): the same keys.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

#include "leonida_tables/vehicles.h"
#include "rows.h"

namespace leonida::features {

// MurmurHash3_x64_128 seed 0, low 64 bits, of the lower-cased name.
uint64_t ModelKey(std::string_view name);
// Leonida's label: its own name when it has one, else the model name prettified (mod_shop::PrettyName: "buffalo6"
// -> "Buffalo6"). The game's text for `label` is not resolved (map section 4).
std::string VehicleRowLabel(const leonida_tables::VehicleModel& v);
std::string VehicleClassLabel(const leonida_tables::VehicleClass& c);  // "<title> (<count>)"

inline constexpr uint8_t kClassHelicopters = 14, kClassPlanes = 15, kClassTrailers = 22;
inline bool IsAircraft(const leonida_tables::VehicleModel& v) { return v.cls == kClassHelicopters || v.cls == kClassPlanes; }
inline bool IsPlane(const leonida_tables::VehicleModel& v) { return v.cls == kClassPlanes; }
inline bool IsTrailer(const leonida_tables::VehicleModel& v) { return v.cls == kClassTrailers; }

// Calls row(path, index) for each vehicle in Leonida's order; path = base + the class page label. A class filter
// (Spawn a trailer) lists one class's records directly under base, with no class page.
template <class Fn>
void ForEachVehicleRow(const rows::Path& base, Fn&& row) {
  for (size_t c = 0; c < leonida_tables::kVehicleClassesCount; ++c) {
    const auto& cl = leonida_tables::kVehicleClasses[c];
    rows::Path page = base;
    page.push_back(VehicleClassLabel(cl));
    for (size_t i = cl.first; i < size_t(cl.first) + cl.count; ++i) row(page, i);
  }
}
template <class Fn>
void ForEachVehicleInClass(const rows::Path& base, uint8_t cls, Fn&& row) {
  if (cls >= leonida_tables::kVehicleClassesCount) return;
  const auto& cl = leonida_tables::kVehicleClasses[cls];
  for (size_t i = cl.first; i < size_t(cl.first) + cl.count; ++i) row(base, i);
}

struct SpawnPrefs {
  bool inside = false;
  bool aircraft_in_air = false;
  bool delete_previous = false;
};
enum class SpawnSite { Menu, Spooner, Trailer };
// Where and how a spawn goes (port's values, Leonida's "in front of you" and "400 m up"):
struct Placement {
  float forward_m;      // along the player's facing: 5 (9 when flags & 0x10, large); trailer -10
  float up_m;           // 0, or 400 for an aircraft with aircraft_in_air
  bool seat;            // Menu: prefs.inside, or forced for an aircraft in the air; Spooner / Trailer: false
  bool on_ground;       // SET_VEHICLE_ON_GROUND_PROPERLY: !in the air
  bool engine_on;       // in the air
  float forward_speed;  // 50 for a plane in the air, else 0
};
Placement PlaceSpawn(const leonida_tables::VehicleModel& v, const SpawnPrefs& p, SpawnSite site);

}  // namespace leonida::features
