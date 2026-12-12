// SPDX-License-Identifier: GPL-3.0-or-later
// Task 8e: the World Menu over a fake queue, a fake invoker and a fake clock (world_rig.h); plus the two
// registry additions it needs (rows on from the start, ticking sliders). The teleport and the Teleport Menu
// moved to teleport_test.cpp (Task 5 fix round 1).
#include <gtest/gtest.h>

#include "world_rig.h"

using namespace leonida;
using namespace leonida::features;
using namespace world_rig;

// ---- registry additions ----

TEST(FeatureFramework, ARowOnFromTheStartTicksAtOnce) {
  Rig r;
  int ticks = 0;
  RowSpec s = rows::Row({"World Menu"}, "Held", ItemKind::Toggle);
  s.init.on = true;
  s.tick = [&] { ++ticks; };
  const int id = r.reg.Add(std::move(s));
  EXPECT_TRUE(r.reg.AnyTicking());
  r.reg.Tick(10);
  EXPECT_EQ(ticks, 1);
  r.Toggle(id, false);
  EXPECT_FALSE(r.reg.AnyTicking());
  RowSpec off = rows::Row({"World Menu"}, "Held but greyed", ItemKind::Toggle);
  off.init.on = true;
  off.tick = [&] { ++ticks; };
  off.unavailable = "no native";
  r.reg.Add(std::move(off));
  EXPECT_FALSE(r.reg.AnyTicking());  // a disabled row never ticks
}

TEST(FeatureFramework, ASliderTicksWhileItsPredicateHoldsAndResetAllKeepsItsValue) {
  Rig r;
  int ticks = 0;
  std::vector<double> applied;
  RowSpec s = rows::Slider({"World Menu"}, "Density", 0, 100, 10, 100);
  s.tick = [&] { ++ticks; };
  s.slider_ticks = [](double v) { return v < 100; };
  s.apply = [&](const RowValue& v) { applied.push_back(v.value); };
  const int id = r.reg.Add(std::move(s));
  EXPECT_FALSE(r.reg.AnyTicking());  // 100: not on
  r.Slide(id, 30);
  EXPECT_TRUE(r.reg.IsTicking(id));
  r.reg.Tick(1);
  EXPECT_EQ(ticks, 1);
  r.Slide(id, 100);
  EXPECT_FALSE(r.reg.AnyTicking());
  r.Slide(id, 40);
  applied.clear();
  EXPECT_EQ(r.reg.ResetAll(), 1u);
  EXPECT_TRUE(applied.empty());       // a setting: no apply
  EXPECT_EQ(r.reg.Value(id).value, 40);  // kept
  EXPECT_FALSE(r.reg.AnyTicking());   // its per-frame work stopped
}

// ---- World Menu ----

TEST(WorldMenu, RowsAreLeonidasInLeonidasOrder) {
  Rig r;
  r.World();
  ASSERT_EQ(r.reg.size(), 62u);  // every World Menu row of Part C
  for (size_t id = 1; id <= r.reg.size(); ++id) {
    const RowSpec& s = r.reg.row(int(id));
    EXPECT_EQ(s.path.front(), "World Menu") << s.label;
    if (s.kind == ItemKind::Info) {
      EXPECT_TRUE(bool(s.info)) << s.label;
    } else {
      EXPECT_TRUE(s.available() == bool(s.apply)) << s.label;
    }
  }
  Menu m = BuildMenu(r.reg);
  const Page& wp = SubPage(m, m.GetPage(0), "World Menu");
  EXPECT_EQ(Labels(wp), (std::vector<std::string>{"Weather Menu", "Time Menu", "Water Menu", Na("Blackout"),
                                                  Na("EMP mode"), "Clear area", "Ghost town", "Ped god mode",
                                                  "Interiors", "Traffic"}));
  std::vector<std::string> weather{"Natural weather", "Hold the picked weather", Na("Waves & wind"), Na("Clouds")};
  for (const WeatherRow& w : kLeonidaWeathers) weather.emplace_back(w.label);
  EXPECT_EQ(Labels(SubPage(m, wp, "Weather Menu")), weather);
  EXPECT_EQ(Labels(SubPage(m, wp, "Time Menu")),
            (std::vector<std::string>{"Sync with console clock", "Console time", "Hour", "Minute", "Freeze time",
                                      "+1 hour", "-1 hour", "Midnight 00:00", "Dawn 05:00", "Morning 08:00",
                                      "Noon 12:00", "Afternoon 16:00", "Sunset 19:00", "Night 22:00"}));
  EXPECT_EQ(Labels(SubPage(m, wp, "Water Menu")),
            (std::vector<std::string>{Na("Water level (m)"), Na("Water look"), Na("Wave height")}));
  EXPECT_EQ(Labels(SubPage(m, wp, "Clear area")),
            (std::vector<std::string>{Na("Radius (m)"), Na("Vehicles"), Na("Peds"), Na("Animals"), Na("Objects"),
                                      Na("Clear area")}));
  EXPECT_EQ(Labels(SubPage(m, wp, "Ped god mode")),
            (std::vector<std::string>{Na("Partner & mission allies"), Na("All nearby peds"), Na("Pick nearby peds")}));
  EXPECT_EQ(Labels(SubPage(m, wp, "Interiors")),
            (std::vector<std::string>{Na("Mission props (entity sets)"), Na("Cecilia's Mansion"),
                                      Na("Cellerica Center"), Na("Anglin Courthouse"), Na("Galina Opera House"),
                                      Na("Vice-Dale Police Dept."), Na("Limit Tower"), Na("Kensinger Tower"),
                                      Na("Leonida State Prison"), Na("Unload interior")}));
  EXPECT_EQ(Labels(SubPage(m, wp, "Traffic")),
            (std::vector<std::string>{"Traffic density (%)", Na("Freeze traffic"), Na("Ghost traffic (hidden cars)"),
                                      Na("Open doors (parked cars)"), Na("Push cars away")}));
}

TEST(WorldMenu, ShapesAreTheMenuImage) {
  Rig r;
  r.World();
  struct S {
    const char* label;
    const char* page;
    double min, max, step, init;
    const char* key;
  };
  for (const S& x : {S{"Hour", "Time Menu", 0, 23, 1, 0, ""}, S{"Minute", "Time Menu", 0, 59, 1, 0, ""},
                     S{"Water level (m)", "Water Menu", -50, 300, 1, 0, "waterWaterLevel"},
                     S{"Wave height", "Water Menu", 0, 120, 5, 0, "waterWaveHeight"},
                     S{"Radius (m)", "Clear area", 10, 200, 10, 50, "clearAreaRadius"},
                     S{"Traffic density (%)", "Traffic", 0, 100, 10, 100, "trafficTrafficDensity"}}) {
    const RowSpec& s = r.reg.row(r.Id(x.label, x.page, ItemKind::Slider));
    EXPECT_EQ(s.min, x.min) << x.label;
    EXPECT_EQ(s.max, x.max) << x.label;
    EXPECT_EQ(s.step, x.step) << x.label;
    EXPECT_EQ(s.init.value, x.init) << x.label;
    EXPECT_EQ(s.config_key, x.key) << x.label;
  }
  auto options = [&](const char* label, const char* page) {
    return r.reg.row(r.Id(label, page, ItemKind::List)).options;
  };
  EXPECT_EQ(options("Waves & wind", "Weather Menu"),
            (std::vector<std::string>{"Game", "Calm", "Light", "Medium", "Strong", "Storm", "Hurricane"}));
  EXPECT_EQ(options("Clouds", "Weather Menu"),
            (std::vector<std::string>{"Game", "Cloudless", "Clear", "Scattered", "Thin layer", "Thick layer",
                                      "Hurricane", "Mixed", "Mixed heavy", "Tropical storm"}));
  EXPECT_EQ(options("Water look", "Water Menu").size(), 11u);
  EXPECT_EQ(options("Water look", "Water Menu").back(), "Milk white");
  EXPECT_EQ(options("Blackout", "World Menu"), (std::vector<std::string>{"Off", "City", "Everything"}));
  // Toggle defaults: the menu image's variables.
  EXPECT_TRUE(r.reg.row(r.Id("Hold the picked weather", "Weather Menu", ItemKind::Toggle)).init.on);
  EXPECT_TRUE(r.reg.row(r.Id("Vehicles", "Clear area", ItemKind::Toggle)).init.on);
  EXPECT_TRUE(r.reg.row(r.Id("Peds", "Clear area", ItemKind::Toggle)).init.on);
  EXPECT_FALSE(r.reg.row(r.Id("Animals", "Clear area", ItemKind::Toggle)).init.on);
  EXPECT_FALSE(r.reg.row(r.Id("Freeze time", "Time Menu", ItemKind::Toggle)).init.on);
  EXPECT_EQ(r.reg.row(r.Id("Hold the picked weather", "Weather Menu", ItemKind::Toggle)).config_key,
            "weatherHoldThePickedWeather");
  EXPECT_EQ(r.reg.row(r.Id("Freeze time", "Time Menu", ItemKind::Toggle)).config_key, "timeFreezeTime");
  EXPECT_EQ(r.reg.row(r.Id("Sync with console clock", "Time Menu", ItemKind::Toggle)).config_key,
            "timeSyncWithConsoleClock");
}

TEST(WorldMenu, WeatherRowsUseLeonidasTableWithWorldsmithsNatives) {
  // menu.elf 0xbd650: {name, hash} rows, in the order of the 14 weather rows.
  const uint32_t want[14] = {1632247697u, 916995460u,  821931868u,  3146353965u, 433385945u,
                             1500834021u, 3592150529u, 2572975940u, 3878058453u, 1420204096u,
                             3061285535u, 2082228755u, 839715153u,  2977915153u};
  Rig r;
  r.World();
  for (size_t k = 0; k < 14; ++k) {
    EXPECT_EQ(kLeonidaWeathers[k].hash, want[k]) << kLeonidaWeathers[k].label;
    r.game.calls.clear();
    r.Run(r.Id(kLeonidaWeathers[k].label, "Weather Menu", ItemKind::Action));
    ExpectActs(r.Acts(),
               {{hash::SET_WEATHER_TYPE, {want[k], 1, 1, 0, F(0.0f), 0, 1}}, {hash::SET_WEATHER_TYPE_FROZEN, {1}}},
               kLeonidaWeathers[k].label);
  }
}

TEST(WorldMenu, HoldReappliesThePickedWeatherAndOffHandsItBack) {
  Rig r;
  r.World();
  const int hold = r.Id("Hold the picked weather", "Weather Menu", ItemKind::Toggle);
  EXPECT_TRUE(r.reg.IsTicking(hold));  // on by default
  r.reg.Tick(0);
  EXPECT_TRUE(r.Acts().empty());  // nothing picked: nothing held
  r.Run(r.Id("Rain", "Weather Menu", ItemKind::Action));
  r.game.calls.clear();
  r.reg.Tick(rows::kReapplyMs);
  ExpectActs(r.Acts(), {{hash::SET_WEATHER_TYPE, {1420204096u, 1, 1, 0, F(0.0f), 0, 1}}, {hash::SET_WEATHER_TYPE_FROZEN, {1}}},
             "hold tick");
  r.game.calls.clear();
  r.Toggle(hold, false);
  ExpectActs(r.Acts(), {{hash::SET_WEATHER_TYPE_FROZEN, {0}}}, "hold off");
  r.game.calls.clear();
  r.Run(r.Id("Fog", "Weather Menu", ItemKind::Action));
  ExpectActs(r.Acts(), {{hash::SET_WEATHER_TYPE, {3592150529u, 1, 1, 0, F(0.0f), 0, 1}}}, "pick without hold");
  r.game.calls.clear();
  r.Toggle(hold, true);  // holds the weather picked before
  ExpectActs(r.Acts(), {{hash::SET_WEATHER_TYPE, {3592150529u, 1, 1, 0, F(0.0f), 0, 1}}, {hash::SET_WEATHER_TYPE_FROZEN, {1}}},
             "hold on");
  r.game.calls.clear();
  r.Run(r.Id("Natural weather", "Weather Menu", ItemKind::Action));
  ExpectActs(r.Acts(),
             {{hash::SET_WEATHER_TYPE_FROZEN, {0}}, {hash::CLEAR_WEATHER_TYPE_PERSIST, {}},
              {hash::CLEAR_OVERRIDE_WEATHER, {}}},
             "natural");
  r.game.calls.clear();
  r.reg.Tick(10 * rows::kReapplyMs);
  EXPECT_TRUE(r.Acts().empty());  // back to the game's weather: nothing held
  EXPECT_EQ(r.reg.ResetAll(), 0u);  // hold switched off, but it froze nothing any more: not counted (8f1)
  EXPECT_TRUE(r.Acts().empty());
}

TEST(WorldMenu, ResetAllUnfreezesAHeldWeather) {
  Rig r;
  r.World();
  r.Run(r.Id("Thunderstorm", "Weather Menu", ItemKind::Action));
  r.game.calls.clear();
  r.reg.ResetAll();
  ExpectActs(r.Acts(), {{hash::SET_WEATHER_TYPE_FROZEN, {0}}}, "reset");
}

TEST(WorldMenu, TimeRowsSetTheClockAndFreezeIt) {
  Rig r;
  r.World();
  r.Slide(r.Id("Hour", "Time Menu", ItemKind::Slider), 7);
  r.Slide(r.Id("Minute", "Time Menu", ItemKind::Slider), 30);
  r.Run(r.Id("Noon 12:00", "Time Menu", ItemKind::Action));
  r.Run(r.Id("Midnight 00:00", "Time Menu", ItemKind::Action));
  ExpectActs(r.Acts(),
             {{hash::SET_CLOCK_TIME, {7, 0, 0, 0}},
              {hash::SET_CLOCK_TIME, {7, 30, 0, 0}},
              {hash::SET_CLOCK_TIME, {12, 0, 0, 0}},
              {hash::SET_CLOCK_TIME, {0, 0, 0, 0}}},
             "clock");
  struct P {
    const char* label;
    uint64_t hour;
  };
  for (const P& p : {P{"Dawn 05:00", 5}, P{"Morning 08:00", 8}, P{"Afternoon 16:00", 16}, P{"Sunset 19:00", 19},
                     P{"Night 22:00", 22}}) {
    r.game.calls.clear();
    r.Run(r.Id(p.label, "Time Menu", ItemKind::Action));
    ExpectActs(r.Acts(), {{hash::SET_CLOCK_TIME, {p.hour, 0, 0, 0}}}, p.label);
  }
  r.game.calls.clear();
  const int freeze = r.Id("Freeze time", "Time Menu", ItemKind::Toggle);
  r.Toggle(freeze, true);
  r.reg.Tick(0);
  r.Toggle(freeze, false);
  ExpectActs(r.Acts(), {{hash::PAUSE_CLOCK, {1, 0}}, {hash::PAUSE_CLOCK, {1, 0}}, {hash::PAUSE_CLOCK, {0, 0}}}, "freeze");
  r.Toggle(freeze, true);
  r.game.calls.clear();
  r.reg.ResetAll();
  ExpectActs(r.Acts(), {{hash::PAUSE_CLOCK, {0, 0}}}, "reset");
}

TEST(WorldMenu, SyncWithConsoleClockFollowsThePcClock) {
  Rig r;
  r.World();
  const RowSpec& info = r.reg.row(r.Id("Console time", "Time Menu", ItemKind::Info));
  EXPECT_EQ(info.info(), "13:45");
  const int sync = r.Id("Sync with console clock", "Time Menu", ItemKind::Toggle);
  r.Toggle(sync, true);
  r.clock = {14, 0, 5};
  r.reg.Tick(0);
  r.reg.Tick(500);  // once a second
  r.reg.Tick(1000);
  EXPECT_EQ(info.info(), "14:00");
  ExpectActs(r.Acts(), {{hash::SET_CLOCK_TIME, {13, 45, 10, 0}}, {hash::SET_CLOCK_TIME, {14, 0, 5, 0}},
                        {hash::SET_CLOCK_TIME, {14, 0, 5, 0}}},
             "sync");
  r.game.calls.clear();
  r.Toggle(sync, false);
  r.reg.Tick(5000);
  EXPECT_TRUE(r.Acts().empty());  // off: the clock runs on from where it is
}

TEST(WorldMenu, GhostTownAndTrafficDensityUseWorldsmithsLevels) {
  Rig r;
  r.World();
  auto levels = [](float peds, float cars, bool with_peds) {
    std::vector<Recorded> v;
    if (with_peds)
      for (const uint64_t id : hash::PED_DENSITY) v.push_back({id, {F(peds)}});
    for (const uint64_t id : hash::TRAFFIC_DENSITY) v.push_back({id, {F(cars)}});
    return v;
  };
  const int ghost = r.Id("Ghost town", "World Menu", ItemKind::Toggle);
  const int density = r.Id("Traffic density (%)", "Traffic", ItemKind::Slider);
  r.Toggle(ghost, true);
  auto want = levels(0, 0, true);
  want.insert(want.begin(), Recorded{hash::SET_RANDOM_TRAINS, {0}});
  ExpectActs(r.Acts(), want, "ghost on");
  r.game.calls.clear();
  r.reg.Tick(1);
  r.reg.Tick(2);  // every frame
  auto twice = levels(0, 0, true);
  for (const auto& c : levels(0, 0, true)) twice.push_back(c);
  ExpectActs(r.Acts(), twice, "ghost ticks");
  r.game.calls.clear();
  r.Slide(density, 30);  // the ghost town wins while it is on
  r.reg.Tick(3);
  ExpectActs(r.Acts(), levels(0, 0, true), "ghost over traffic");
  r.game.calls.clear();
  r.Toggle(ghost, false);
  r.reg.Tick(4);
  auto after = std::vector<Recorded>{{hash::SET_RANDOM_TRAINS, {1}}};
  for (const auto& c : levels(0, 0.3f, false)) after.push_back(c);
  ExpectActs(r.Acts(), after, "ghost off, traffic 30 %");
  r.game.calls.clear();
  r.Slide(density, 100);
  r.reg.Tick(5);
  EXPECT_TRUE(r.Acts().empty());  // 100 %: left to the game
  EXPECT_FALSE(r.reg.AnyTicking() && r.reg.IsTicking(density));
  r.Slide(density, 50);
  r.Toggle(ghost, true);
  r.game.calls.clear();
  EXPECT_EQ(r.reg.ResetAll(), 2u);  // ghost town and the density slider (the hold froze nothing: not counted)
  ExpectActs(r.Acts(), {{hash::SET_RANDOM_TRAINS, {1}}}, "reset");
  EXPECT_EQ(r.reg.Value(density).value, 50);
  EXPECT_FALSE(r.reg.IsTicking(density));
  EXPECT_FALSE(r.reg.IsTicking(ghost));
}

TEST(WorldMenu, DisabledRowsEnqueueNothingAndCarryReasons) {
  Rig r;
  r.World();
  int disabled = 0;
  for (int id = 1; id <= int(r.reg.size()); ++id) {
    const RowSpec& s = r.reg.row(id);
    if (s.available()) continue;
    ++disabled;
    EXPECT_FALSE(s.unavailable.empty()) << s.label;
    Change c;
    c.id = id;
    c.kind = s.kind;
    c.on = true;
    c.index = 1;
    c.value = 1;
    r.reg.OnChange(c);
    EXPECT_TRUE(r.jobs.empty()) << s.label;
  }
  EXPECT_EQ(disabled, 62 - 32);  // 32 rows ported: 16 weather, 14 time (+1 / -1 hour: Task 5), ghost town, traffic density
}

TEST(WorldMenu, TheProcessRegistryHasTheWorldAndTeleportMenus) {
  const FeatureRegistry& reg = Features();
  const int hold = reg.Find("Hold the picked weather", "Weather Menu");
  ASSERT_NE(hold, 0);
  EXPECT_EQ(reg.row(hold).path, (std::vector<std::string>{"World Menu", "Weather Menu"}));
  const int wp = reg.Find("Teleport to waypoint");
  ASSERT_NE(wp, 0);
  EXPECT_EQ(reg.row(wp).path, (std::vector<std::string>{"Teleport Menu"}));
  EXPECT_NE(reg.Find("Teleport forward", "Movement & height"), 0);
}

// ---- Task 8f1: carried fixes ----

TEST(FeatureFramework, TheProcessRegistryTicksOnlyTheHoldAtConstruction) {
  // A row on from the start ticks at once (8e); its tick must do nothing until the user acts. Pin the
  // set so a new default-on row is a deliberate change. Task 8f2's Attack my target is on from the start
  // too, but it is greyed (and so never ticks) without script tasks, as in this test process; with them
  // its tick is pinned (and does nothing without guards) in Bodyguards.AttackTickWithNoGuardsDoesNothing.
  const FeatureRegistry& reg = Features();
  std::vector<std::string> ticking;
  for (int id = 1; id <= int(reg.size()); ++id)
    if (reg.IsTicking(id)) ticking.push_back(reg.row(id).label);
  // Player Model Menu's Soft swap Status owns the swap's main tick (in-game fix 3); it does nothing while the swap is off.
  EXPECT_EQ(ticking, (std::vector<std::string>{"Status", "Hold the picked weather"}));
}

TEST(FeatureFramework, ResetAllCountsARowOnFromTheStartOnlyOnceItChangedTheGame) {
  Rig r;
  bool changed = false;
  int offs = 0;
  RowSpec s = rows::Row({"World Menu"}, "Held", ItemKind::Toggle);
  s.init.on = true;
  s.tick = [] {};
  s.apply = [&](const RowValue& v) { offs += !v.on; };
  s.engaged = [&] { return changed; };
  const int id = r.reg.Add(std::move(s));
  EXPECT_EQ(r.reg.ResetAll(), 0u);  // switched off, but it had done nothing: not counted
  EXPECT_EQ(offs, 1);
  EXPECT_FALSE(r.reg.IsTicking(id));
  r.Toggle(id, true);
  changed = true;
  EXPECT_EQ(r.reg.ResetAll(), 1u);
  EXPECT_EQ(offs, 2);
}

TEST(WorldMenu, ResetAllCountsTheHoldOnlyWhenItFrozeTheWeather) {
  Rig r;
  r.World();
  const int hold = r.Id("Hold the picked weather", "Weather Menu", ItemKind::Toggle);
  EXPECT_EQ(r.reg.ResetAll(), 0u);  // fresh: the hold is on but froze nothing
  EXPECT_TRUE(r.Acts().empty());
  r.Toggle(hold, true);
  r.Run(r.Id("Rain", "Weather Menu", ItemKind::Action));
  r.game.calls.clear();
  EXPECT_EQ(r.reg.ResetAll(), 1u);
  ExpectActs(r.Acts(), {{hash::SET_WEATHER_TYPE_FROZEN, {0}}}, "reset");
}

TEST(WorldMenu, DarkOvercastIsTheJoaatOfOvercastdark) {
  EXPECT_STREQ(kLeonidaWeathers[4].label, "Dark overcast");
  EXPECT_EQ(kLeonidaWeathers[4].hash, Joaat("overcastdark"));
  EXPECT_EQ(Joaat("overcastdark"), 433385945u);
}

// ---- Task 5: rows from the NativeDB (World) ----

// +1 hour / -1 hour: Leonida reads the clock's hour, minute and second (menu 0x5342-0x5352), sets
// (hour + 1) % 24 or (hour + 23) % 24 with the same minute and second (menu 0x539d-0x5450) through its
// SET_CLOCK_TIME helper (menu 0x638dc, call 0x6391b: h, m, s, 0).
TEST(WorldMenu, PlusAndMinusOneHourMoveTheGameClockAndKeepMinutesAndSeconds) {
  Rig r;
  r.World();
  const int plus = r.Id("+1 hour", "Time Menu", ItemKind::Action);
  const int minus = r.Id("-1 hour", "Time Menu", ItemKind::Action);
  EXPECT_TRUE(r.reg.row(plus).available());
  EXPECT_TRUE(r.reg.row(minus).available());
  const std::vector<Recorded> reads = {
      {hash::GET_CLOCK_HOURS, {}}, {hash::GET_CLOCK_MINUTES, {}}, {hash::GET_CLOCK_SECONDS, {}}};
  auto with = [&](Recorded set) {
    std::vector<Recorded> v = reads;
    v.push_back(std::move(set));
    return v;
  };
  r.game.hours = 13;
  r.game.minutes = 45;
  r.game.seconds = 10;
  r.Run(plus);
  ExpectActs(Calls(r), with({hash::SET_CLOCK_TIME, {14, 45, 10, 0}}), "+1 at 13:45:10");
  r.game.calls.clear();
  r.Run(minus);
  ExpectActs(Calls(r), with({hash::SET_CLOCK_TIME, {12, 45, 10, 0}}), "-1 at 13:45:10");
  r.game.calls.clear();
  r.game.hours = 23;
  r.game.minutes = 0;
  r.game.seconds = 59;
  r.Run(plus);
  ExpectActs(Calls(r), with({hash::SET_CLOCK_TIME, {0, 0, 59, 0}}), "+1 at 23:00:59 wraps to 00");
  r.game.calls.clear();
  r.game.hours = 0;
  r.Run(minus);
  ExpectActs(Calls(r), with({hash::SET_CLOCK_TIME, {23, 0, 59, 0}}), "-1 at 00:00:59 wraps to 23");
  EXPECT_FALSE(r.reg.IsTicking(plus));
  EXPECT_EQ(r.reg.ResetAll(), 0u);  // an action: nothing to undo
}

TEST(WorldMenu, OneHourRowsSetNothingWhenTheClockReadIsOutOfRange) {
  Rig r;
  r.World();
  const int plus = r.Id("+1 hour", "Time Menu", ItemKind::Action);
  const int minus = r.Id("-1 hour", "Time Menu", ItemKind::Action);
  struct T {
    int32_t h, m, s;
  };
  for (const T& t : {T{24, 0, 0}, T{-1, 0, 0}, T{12, 60, 0}, T{12, -1, 0}, T{12, 0, 60}, T{12, 0, -1}}) {
    r.game.hours = t.h;
    r.game.minutes = t.m;
    r.game.seconds = t.s;
    r.game.calls.clear();
    r.Run(plus);
    r.Run(minus);
    EXPECT_TRUE(r.Of(hash::SET_CLOCK_TIME).empty()) << t.h << ":" << t.m << ":" << t.s;
  }
}

// Task 5 fix round 1 (I2): a refused read is not a clock value (Call<int32_t> would give 0, a valid hour). Unless all
// three reads ran, the rows set nothing; after a refused read they read no further.
TEST(WorldMenu, OneHourRowsSetNothingWhenAClockReadIsRefused) {
  Rig r;
  r.World();
  const int plus = r.Id("+1 hour", "Time Menu", ItemKind::Action);
  const int minus = r.Id("-1 hour", "Time Menu", ItemKind::Action);
  const std::vector<uint64_t> reads = {hash::GET_CLOCK_HOURS, hash::GET_CLOCK_MINUTES, hash::GET_CLOCK_SECONDS};
  for (size_t i = 0; i < reads.size(); ++i) {
    r.game.refuse = {reads[i]};
    for (const int id : {plus, minus}) {
      r.game.calls.clear();
      r.Run(id);
      std::vector<Recorded> want;
      for (size_t k = 0; k <= i; ++k) want.push_back({reads[k], {}});
      ExpectActs(Calls(r), want, id == plus ? "+1, a read refused" : "-1, a read refused");
    }
  }
  r.game.refuse.clear();
  r.game.calls.clear();
  r.Run(plus);
  EXPECT_EQ(r.Of(hash::SET_CLOCK_TIME).size(), 1u);  // the same rig sets the clock once the reads run
}

// Task 5: the greyed rows whose old reason stopped being true now name the trusted native that was looked at and
// why it is not used.
TEST(WorldMenu, Task5ReasonsNameTheTrustedNativesThatDoNotFit) {
  Rig r;
  r.World();
  auto why = [&](const char* label, const char* page, ItemKind kind) {
    const RowSpec& s = r.reg.row(r.Id(label, page, kind));
    EXPECT_FALSE(s.available()) << label;
    return s.unavailable;
  };
  for (const char* label : {"Vehicles", "Peds", "Animals", "Objects"})
    EXPECT_NE(why(label, "Clear area", ItemKind::Toggle).find("CLEAR_AREA 0x15882A4EC477D569"), std::string::npos);
  EXPECT_NE(why("Radius (m)", "Clear area", ItemKind::Slider).find("CLEAR_AREA"), std::string::npos);
  EXPECT_NE(why("Clear area", "Clear area", ItemKind::Action).find("argc 4"), std::string::npos);
  EXPECT_NE(why("All nearby peds", "Ped god mode", ItemKind::Toggle).find("GET_PED_NEARBY_PEDS 0x8173B594DC070A03"),
            std::string::npos);
  EXPECT_NE(why("Pick nearby peds", "Ped god mode", ItemKind::Action).find("GET_PED_NEARBY_PEDS"), std::string::npos);
  EXPECT_NE(why("Push cars away", "Traffic", ItemKind::Action).find("GET_PED_NEARBY_VEHICLES 0x05DEF27D30079634"),
            std::string::npos);
  for (const char* label : {"Freeze traffic", "Ghost traffic (hidden cars)", "Open doors (parked cars)"}) {
    const std::string w = why(label, "Traffic", ItemKind::Toggle);
    EXPECT_EQ(w.find("TODO-map"), std::string::npos) << label;  // Part G finds its native calls now
    EXPECT_NE(w.find("menu 0x9a606"), std::string::npos) << label;
  }
}

