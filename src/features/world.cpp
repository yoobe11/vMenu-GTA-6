// SPDX-License-Identifier: GPL-3.0-or-later
// Task 8e: the World Menu. Labels and order from the v0.6 menu (Task 2's menu tree); ranges,
// defaults, list options and the weather hashes from the menu's own records, variables and tables
// in the v0.6 menu image; config keys from CONFIG.md (docs/leonida-features.md Part C). Natives and
// their argument order follow Worldsmith (worldsmith by worldsmithh, GPL-3.0-or-later; see world.h
// and hashes.h). Rows whose native is not identified with confidence on this build are registered
// unavailable, with the reason. Task 5 (NativeDB rows) enabled Time Menu > +1 hour and -1 hour from trusted
// NativeDB entries with Leonida's call arguments (docs/leonida-features.md Parts F and G).
#include "world.h"

#include <cstdio>
#include <ctime>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "hashes.h"
#include "invoke.h"
#include "rows.h"

namespace leonida::features {

LocalClock SystemLocalClock() {
  const std::time_t t = std::time(nullptr);
  std::tm tm{};
  if (localtime_s(&tm, &t) != 0) return {};
  return {tm.tm_hour, tm.tm_min, tm.tm_sec};
}

namespace {

using namespace rows;

// Script-thread state shared by the World Menu rows.
struct WorldState {
  uint32_t weather = 0;  // the weather last picked (0: none, or Natural weather since)
  bool hold = true;      // "Hold the picked weather", menu.elf var 0x118f2c = 1
  bool frozen = false;   // this menu froze the weather (so it unfreezes it)
  int hour = 0, minute = 0;  // "Hour" / "Minute" (vars 0x13ff90 / 0x13ff94 in bss: 0)
  bool ghost = false;    // "Ghost town"
  double traffic = 100;  // "Traffic density (%)", var 0x11a044 = 100
};

void SetClock(int hour, int minute, int second) {
  // player.rs set_time: (hour, minute, second, 0); Worldsmith passes 0 for the last slot.
  Call(hash::SET_CLOCK_TIME, uint32_t(hour), uint32_t(minute), uint32_t(second), 0);
}

// toggles.rs set_weather, a named type: the type, then frozen while the hold is on.
void ApplyWeather(WorldState& st) {
  Call(hash::SET_WEATHER_TYPE, st.weather, 1, 1, 0, 0.0f, 0, 1);
  if (st.hold) {
    Call(hash::SET_WEATHER_TYPE_FROZEN, 1);
    st.frozen = true;
  }
}

// toggles.rs "People" / "Traffic" levels, every frame: in a ghost town people and traffic at 0;
// otherwise traffic at Traffic density (%) / 100 while that is below 100 (people left to the game).
void Densities(const WorldState& st) {
  if (st.ghost) {
    for (const uint64_t id : hash::PED_DENSITY) Call(id, 0.0f);
    for (const uint64_t id : hash::TRAFFIC_DENSITY) Call(id, 0.0f);
    return;
  }
  if (st.traffic >= 100) return;
  for (const uint64_t id : hash::TRAFFIC_DENSITY) Call(id, float(st.traffic / 100.0));
}

// +1 hour / -1 hour (Task 5, NativeDB; docs/leonida-features.md Parts F and G). Leonida reads the game clock's hour,
// minute and second from game memory (menu 0x5342-0x5352: three consecutive ints at a fixed game address), adds 1
// (pending 0x13ff88 == 100) or 23 (== 101) to the hour, takes it mod 24 and keeps the minute and second (menu
// 0x539d-0x5450, read by hand), then sets the clock through its helper menu 0x638dc (call 0x6391b, ps5:0x6b144d0,
// argc 4: h, m, s and arg 3 = 0; rows.tsv: medium helper of both rows); SET_CLOCK_TIME (Worldsmith, (h, m, s, 0),
// player.rs:18, :104) fits it (rule 2). rule 3: SET_CLOCK_TIME matches Leonida's call at menu 0x6391b (argc 4);
// GET_CLOCK_HOURS/_MINUTES/_SECONDS are read-only stand-ins for Leonida's memory read at menu 0x5342 (no Leonida call
// to compare), allowed as verified-high natives (controller ruling, Task 5). NativeDB has them behaviour-checked as
// the clock's +0x10, +0x14, +0x18 ints (three consecutive ints, as Leonida reads them), the hours read confirmed in
// game after SET_CLOCK_TIME (runs 4, 33). Sibling not chosen: ADD_TO_CLOCK_TIME 0x88FE2CC95483DAE3 (corroborated,
// argc 3: hours, minutes, seconds) has no argc-3 call among Leonida's for the rows, and adding 23 hours would also
// move the date where Leonida's set keeps it.
// The reads go through TryCall<int32_t> (invoke.h), which reports a refused call: unless all three reads ran, nothing
// is set (a refused Call<int32_t> would give 0, a valid-looking hour). Range check: the port refuses a read outside
// 0..23 / 0..59 / 0..59, negatives and seconds included; Leonida checks only hour < 24 and minute < 60 (menu
// 0x5360-0x5370, unsigned compares), so the port's check is the stricter one.
// Not ported: after a set Leonida copies the hour and minute into its Hour / Minute rows (menu 0x55e1-0x55f6; the
// port's Hour and Minute rows keep their own values), and it shows a message through its feedback helper menu 0x5c645
// (rdi 3, call at menu 0x547a; game function 0x2312970).
// An int (NativeDB return_evidence wrapper:movsxd): detail::FromRet<int32_t> keeps the low 32 bits of the return
// slot, read as a signed int.
std::optional<int32_t> ClockRead(uint64_t h) { return TryCall<int32_t>(h); }

void ShiftHour(int add) {
  const std::optional<int32_t> h = ClockRead(hash::GET_CLOCK_HOURS);
  if (!h) return;
  const std::optional<int32_t> m = ClockRead(hash::GET_CLOCK_MINUTES);
  if (!m) return;
  const std::optional<int32_t> s = ClockRead(hash::GET_CLOCK_SECONDS);
  if (!s) return;
  if (*h < 0 || *h > 23 || *m < 0 || *m > 59 || *s < 0 || *s > 59) return;
  SetClock((*h + add) % 24, *m, *s);
}

// Reasons, shared by many rows.
const char* const kTodoMap =
    "Leonida does it without a native call the extraction could find (memory write or detour hook, Part C TODO-map)";
const char* const kNoNative = "no native for it is identified on this build (Leonida's PS5 handlers are not mapped to hashes)";
const char* const kPedPool =
    "needs the nearby-ped search: Leonida's (Part C: ps5:0x6c7c390, ps5:0x6c5c570; Part G links no call site) and "
    "Worldsmith's peds_near read the game's ped pool from memory at fixed offsets; the trusted GET_PED_NEARBY_PEDS "
    "0x8173B594DC070A03 (NativeDB corroborated, argc 4) matches none of Leonida's calls for the row, and the layout of "
    "the ped array it fills has no source on this build; not ported";
const char* const kInteriors =
    "loading an interior needs natives not identified on this build (Worldsmith has none), and the interior data in "
    "the menu image (menu 0xf8e10 / 0xf8f10) is not decoded with confidence";
const char* const kClearArea =
    "the trusted CLEAR_AREA 0x15882A4EC477D569 (NativeDB corroborated, argc 4: position, radius, one flag) matches none "
    "of the calls Part G links to Leonida's Clear area (argc 0, 1, 3 and 9 only), has no choice of vehicles, peds, "
    "animals or objects, and its flag value has no source; Worldsmith clears an area through game functions at fixed "
    "addresses over the game's entity pools (world.rs clear_area); not ported";
// Freeze traffic, Ghost traffic, Open doors: one consumer, menu 0x9a606, reads the three rows (0x9a621, 0x9a62d,
// 0x9a63c) and walks Leonida's own table of cars (menu 0x1827a8 + 0x190, 32-byte entries), reading each car's object
// in game memory (+0x9c, type byte +0x30, flags +0xe8; menu 0x9a680-0x9a707).
const char* const kTrafficTable =
    "Leonida applies it to the cars of its own table, whose game objects it reads from memory (consumer menu "
    "0x9a606), through helpers (menu 0x9ab95, 0x9ac0d, 0x6d5d7; Part G medium links: ps5:0x6b641e0, ps5:0x6b60110, "
    "ps5:0x6b5e3a0, ps5:0x6d9e3b0, ps5:0x6d9aa50) not identified on this build; the game's nearby cars have no "
    "sourced native here (the trusted GET_PED_NEARBY_VEHICLES 0x05DEF27D30079634 fills an array whose layout has no "
    "source); not ported";

}  // namespace

void AddWorldMenu(FeatureRegistry& reg, LocalClockFn clock_in) {
  LocalClockFn clock = clock_in ? std::move(clock_in) : LocalClockFn(&SystemLocalClock);
  auto st = std::make_shared<WorldState>();
  const Path world{"World Menu"};
  const Path weather{"World Menu", "Weather Menu"};
  const Path time{"World Menu", "Time Menu"};
  const Path water{"World Menu", "Water Menu"};
  const Path clear{"World Menu", "Clear area"};
  const Path godmode{"World Menu", "Ped god mode"};
  const Path interiors{"World Menu", "Interiors"};
  const Path traffic{"World Menu", "Traffic"};

  // ---- Weather Menu ----
  {
    // toggles.rs set_weather "Game": the game's own weather again.
    RowSpec s = Row(weather, "Natural weather", ItemKind::Action);
    s.apply = [st](const RowValue&) {
      st->weather = 0;
      st->frozen = false;
      Call(hash::SET_WEATHER_TYPE_FROZEN, 0);
      Call(hash::CLEAR_WEATHER_TYPE_PERSIST);
      Call(hash::CLEAR_OVERRIDE_WEATHER);
    };
    reg.Add(std::move(s));
  }
  {
    // On (Leonida's default): the picked weather is frozen and re-applied every 2 s. Off: the weather
    // is unfrozen (toggles.rs "No rain" restore, SET_WEATHER_TYPE_FROZEN 0) and the game moves on
    // from it.
    RowSpec s = Row(weather, "Hold the picked weather", ItemKind::Toggle, "weatherHoldThePickedWeather");
    s.init.on = true;  // menu.elf var 0x118f2c = 1
    s.apply = [st](const RowValue& v) {
      st->hold = v.on;
      if (v.on) {
        if (st->weather != 0) ApplyWeather(*st);
        return;
      }
      if (st->frozen) Call(hash::SET_WEATHER_TYPE_FROZEN, 0);
      st->frozen = false;
    };
    s.tick = [st] {
      if (st->weather != 0) ApplyWeather(*st);
    };
    s.tick_ms = kReapplyMs;
    s.engaged = [st] { return st->frozen; };  // counted at unload only if it froze a weather
    reg.Add(std::move(s));
  }
  reg.Add(Off(List(weather, "Waves & wind", {"Game", "Calm", "Light", "Medium", "Strong", "Storm", "Hurricane"}, 0,
                   "weatherWavesWind"),
              kTodoMap));
  reg.Add(Off(List(weather, "Clouds",
                   {"Game", "Cloudless", "Clear", "Scattered", "Thin layer", "Thick layer", "Hurricane", "Mixed",
                    "Mixed heavy", "Tropical storm"},
                   0, "weatherClouds"),
              kTodoMap));
  for (const WeatherRow& w : kLeonidaWeathers) {
    RowSpec s = Row(weather, w.label, ItemKind::Action);
    const uint32_t h = w.hash;
    s.apply = [st, h](const RowValue&) {
      st->weather = h;
      ApplyWeather(*st);
    };
    reg.Add(std::move(s));
  }

  // ---- Time Menu ----
  {
    // The game's clock follows the PC's local time (set every second). Off: the clock runs on from
    // where it is.
    RowSpec s = Row(time, "Sync with console clock", ItemKind::Toggle, "timeSyncWithConsoleClock");
    auto sync = [clock] {
      const LocalClock c = clock();
      SetClock(c.hour, c.minute, c.second);
    };
    s.apply = [sync](const RowValue& v) {
      if (v.on) sync();
    };
    s.tick = sync;
    s.tick_ms = 1000;
    reg.Add(std::move(s));
  }
  {
    // Leonida's status row: the console's (here the PC's) time. Overlay thread; no natives.
    RowSpec s = Row(time, "Console time", ItemKind::Info);
    s.info = [clock] {
      const LocalClock c = clock();
      char buf[16];
      std::snprintf(buf, sizeof buf, "%02d:%02d", c.hour, c.minute);
      return std::string(buf);
    };
    reg.Add(std::move(s));
  }
  {
    RowSpec s = Slider(time, "Hour", 0, 23, 1, 0);
    s.apply = [st](const RowValue& v) {
      st->hour = int(v.value);
      SetClock(st->hour, st->minute, 0);
    };
    reg.Add(std::move(s));
  }
  {
    RowSpec s = Slider(time, "Minute", 0, 59, 1, 0);
    s.apply = [st](const RowValue& v) {
      st->minute = int(v.value);
      SetClock(st->hour, st->minute, 0);
    };
    reg.Add(std::move(s));
  }
  {
    // toggles.rs "Freeze time of day": PAUSE_CLOCK (1, 0) / (0, 0); re-applied every 2 s while on.
    RowSpec s = Row(time, "Freeze time", ItemKind::Toggle, "timeFreezeTime");
    s.apply = [](const RowValue& v) { Call(hash::PAUSE_CLOCK, v.on, 0); };
    s.tick = [] { Call(hash::PAUSE_CLOCK, true, 0); };
    s.tick_ms = kReapplyMs;
    reg.Add(std::move(s));
  }
  {
    RowSpec s = Row(time, "+1 hour", ItemKind::Action);  // pending 0x13ff88 == 100: hour + 1
    s.apply = [](const RowValue&) { ShiftHour(1); };
    reg.Add(std::move(s));
  }
  {
    RowSpec s = Row(time, "-1 hour", ItemKind::Action);  // pending 0x13ff88 == 101: hour + 23 (mod 24)
    s.apply = [](const RowValue&) { ShiftHour(23); };
    reg.Add(std::move(s));
  }
  struct Preset {
    const char* label;
    int hour;
  };
  for (const Preset& p : {Preset{"Midnight 00:00", 0}, Preset{"Dawn 05:00", 5}, Preset{"Morning 08:00", 8},
                          Preset{"Noon 12:00", 12}, Preset{"Afternoon 16:00", 16}, Preset{"Sunset 19:00", 19},
                          Preset{"Night 22:00", 22}}) {
    RowSpec s = Row(time, p.label, ItemKind::Action);
    const int h = p.hour;
    s.apply = [h](const RowValue&) { SetClock(h, 0, 0); };  // player.rs set_time
    reg.Add(std::move(s));
  }

  // ---- Water Menu ----
  const char* const kWater = "no water native is identified on this build (Worldsmith has none)";
  reg.Add(Off(Slider(water, "Water level (m)", -50, 300, 1, 0, "waterWaterLevel"), kWater));
  reg.Add(Off(List(water, "Water look",
                   {"Game", "Crystal clear", "Muddy brown", "Blood red", "Tropical turquoise", "Deep blue", "Murky",
                    "Swamp green", "Toxic green", "Black oil", "Milk white"},
                   0, "waterWaterLook"),
              kTodoMap));
  reg.Add(Off(Slider(water, "Wave height", 0, 120, 5, 0, "waterWaveHeight"), kTodoMap));

  // ---- World ----
  reg.Add(Off(List(world, "Blackout", {"Off", "City", "Everything"}, 0, "worldBlackout"),
              "no blackout native is identified on this build (Worldsmith has none)"));
  reg.Add(Off(Row(world, "EMP mode", ItemKind::Toggle), kNoNative));

  // ---- Clear area ----
  reg.Add(Off(Slider(clear, "Radius (m)", 10, 200, 10, 50, "clearAreaRadius"), kClearArea));
  {
    RowSpec s = Row(clear, "Vehicles", ItemKind::Toggle, "clearAreaVehicles");
    s.init.on = true;  // menu.elf var 0x119348 = 1
    reg.Add(Off(std::move(s), kClearArea));
  }
  {
    RowSpec s = Row(clear, "Peds", ItemKind::Toggle, "clearAreaPeds");
    s.init.on = true;  // menu.elf var 0x11934c = 1
    reg.Add(Off(std::move(s), kClearArea));
  }
  reg.Add(Off(Row(clear, "Animals", ItemKind::Toggle, "clearAreaAnimals"), kClearArea));
  reg.Add(Off(Row(clear, "Objects", ItemKind::Toggle, "clearAreaObjects"), kClearArea));
  reg.Add(Off(Row(clear, "Clear area", ItemKind::Action), kClearArea));

  {
    // No people and no traffic: Worldsmith's People and Traffic levels at 0 % every frame, and no
    // random trains. Off: the per-frame multipliers stop (the game's densities come back) and
    // trains run again (toggles.rs Traffic restore).
    RowSpec s = Row(world, "Ghost town", ItemKind::Toggle);
    s.apply = [st](const RowValue& v) {
      st->ghost = v.on;
      Call(hash::SET_RANDOM_TRAINS, !v.on);
      if (v.on) Densities(*st);
    };
    s.tick = [st] { Densities(*st); };
    s.tick_ms = 0;  // per-frame multipliers
    reg.Add(std::move(s));
  }

  // ---- Ped god mode ----
  reg.Add(Off(Row(godmode, "Partner & mission allies", ItemKind::Toggle), kTodoMap));
  reg.Add(Off(Row(godmode, "All nearby peds", ItemKind::Toggle), kPedPool));
  reg.Add(Off(Row(godmode, "Pick nearby peds", ItemKind::Action),
              std::string("Leonida builds this page at run time from the peds around the player; ") + kPedPool));

  // ---- Interiors ----
  reg.Add(Off(Row(interiors, "Mission props (entity sets)", ItemKind::Toggle), kInteriors));
  for (const char* place : {"Cecilia's Mansion", "Cellerica Center", "Anglin Courthouse", "Galina Opera House",
                            "Vice-Dale Police Dept.", "Limit Tower", "Kensinger Tower", "Leonida State Prison",
                            "Unload interior"})
    reg.Add(Off(Row(interiors, place, ItemKind::Action), kInteriors));

  // ---- Traffic ----
  {
    // Worldsmith's Traffic level as a percentage: below 100 % the three TRAFFIC_DENSITY multipliers
    // are set every frame (Ghost town wins while it is on); at 100 % they are left to the game.
    RowSpec s = Slider(traffic, "Traffic density (%)", 0, 100, 10, 100, "trafficTrafficDensity");
    s.apply = [st](const RowValue& v) {
      st->traffic = v.value;
      if (!st->ghost) Densities(*st);
    };
    s.tick = [st] {
      if (!st->ghost) Densities(*st);
    };
    s.tick_ms = 0;
    s.slider_ticks = [](double v) { return v < 100; };
    reg.Add(std::move(s));
  }
  reg.Add(Off(Row(traffic, "Freeze traffic", ItemKind::Toggle, "trafficFreezeTraffic"), kTrafficTable));
  reg.Add(Off(Row(traffic, "Ghost traffic (hidden cars)", ItemKind::Toggle, "trafficGhostTraffic"), kTrafficTable));
  reg.Add(Off(Row(traffic, "Open doors (parked cars)", ItemKind::Toggle), kTrafficTable));
  reg.Add(Off(Row(traffic, "Push cars away", ItemKind::Action),
              "needs the nearby-vehicle search over the game's vehicle pool (memory at fixed offsets; Part G links only "
              "Leonida's player-position helper, menu 0x5c598); the trusted GET_PED_NEARBY_VEHICLES 0x05DEF27D30079634 "
              "(NativeDB corroborated, argc 3) matches none of Leonida's calls for the row, and the layout of the "
              "vehicle array it fills has no source on this build; not ported"));
}

}  // namespace leonida::features
