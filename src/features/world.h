// SPDX-License-Identifier: GPL-3.0-or-later
// Task 8e: Leonida v0.6's World Menu (docs/leonida-features.md Part C): Weather Menu, Time Menu,
// Water Menu, Blackout, EMP mode, Clear area, Ghost town, Ped god mode, Interiors and Traffic, in
// Leonida's order.
//
// Natives from Worldsmith (worldsmith by worldsmithh, GPL-3.0-or-later; reference/worldsmith-src/core/src):
//  - time: player.rs:103-110 set_time, SET_CLOCK_TIME (hour, 0, 0, 0); the minute is the second
//    argument (the handler passes args 0..2 to the game's clock set, image+0x4ebb720, whose check at
//    image+0x4ebb770 is hour < 24, minute < 60, second < 60);
//  - freeze time: toggles.rs "Freeze time of day", PAUSE_CLOCK (on, 0) / (0, 0);
//  - weather: toggles.rs:310-323 set_weather: SET_WEATHER_TYPE (hash, 1, 1, 0, 0.0, 0, 1) then
//    SET_WEATHER_TYPE_FROZEN 1; back to the game's weather: SET_WEATHER_TYPE_FROZEN 0,
//    CLEAR_WEATHER_TYPE_PERSIST, CLEAR_OVERRIDE_WEATHER. The weather hashes are Leonida's own table
//    (menu 0xbd650, below);
//  - ghost town / traffic density: toggles.rs "People" / "Traffic" levels: the three PED_DENSITY and
//    three TRAFFIC_DENSITY per-frame multipliers, and SET_RANDOM_TRAINS.
#pragma once
#include <cstdint>
#include <functional>
#include <string>

#include "registry.h"

namespace leonida::features {

// Leonida's weather table (menu.elf 0xbd650, 16 bytes a row: name pointer, then the hash at +8;
// Part C's "table at 0xbd658" is the first hash): the 14 weather rows in order. 13 hashes are joaat
// of the lower-case label; Dark overcast's is joaat("overcastdark") = 433385945 (the words swapped).
struct WeatherRow {
  const char* label;
  uint32_t hash;
};
inline constexpr WeatherRow kLeonidaWeathers[14] = {
    {"Sunny", 1632247697u},        {"Clear", 916995460u},     {"Clouds", 821931868u},
    {"Overcast", 3146353965u},     {"Dark overcast", 433385945u}, {"Misty", 1500834021u},
    {"Fog", 3592150529u},          {"Drizzle", 2572975940u},  {"Shower", 3878058453u},
    {"Rain", 1420204096u},         {"Thunder", 3061285535u},  {"Thunderstorm", 2082228755u},
    {"Hurricane", 839715153u},     {"Sandstorm", 2977915153u}};

// The PC's local time, for "Sync with console clock" and "Console time".
struct LocalClock {
  int hour = 0, minute = 0, second = 0;
};
using LocalClockFn = std::function<LocalClock()>;
LocalClock SystemLocalClock();  // thread-safe

// The World Menu rows, in Leonida's order. `clock` defaults to SystemLocalClock.
void AddWorldMenu(FeatureRegistry& reg, LocalClockFn clock = {});

}  // namespace leonida::features
