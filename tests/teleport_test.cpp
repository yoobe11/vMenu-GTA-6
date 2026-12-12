// SPDX-License-Identifier: GPL-3.0-or-later
// Task 8e: the teleport and the Teleport Menu over a fake queue, a fake invoker and a fake clock (world_rig.h).
// Split out of world_test.cpp in Task 5 fix round 1.
#include <gtest/gtest.h>

#include <limits>
#include <string>

#include "leonida_tables/places.h"
#include "world_rig.h"

using namespace leonida;
using namespace leonida::features;
using namespace world_rig;

// ---- the teleport ----

TEST(Teleport, ToTheWaypointFollowsWorldsmithsSequenceOnFoot) {
  Rig r;
  r.game.waypoint = Vector3{100, 200, 0};
  r.game.ground = {30.0f, 31.0f};
  r.Teleport();
  r.Run(r.reg.Find("Teleport to waypoint"));
  ExpectActs(r.Acts(), {Coords(kPed, {100, 200, 32}), Freeze(kPed, true)}, "first move");
  const auto probes = r.Of(hash::GET_GROUND_Z_AND_NORMAL);
  ASSERT_EQ(probes.size(), 1u);
  EXPECT_EQ(probes[0].slots[0], V({100, 200, 0}));
  EXPECT_EQ(probes[0].slots[1], F(1000.0f));
  ASSERT_EQ(r.later.size(), 1u);
  EXPECT_EQ(r.later[0].first, 2000u);
  EXPECT_TRUE(r.tp.settling());
  r.game.calls.clear();
  r.Settle();
  ExpectActs(r.Acts(), {Coords(kPed, {100, 200, 31.0f + 1.2f}), Freeze(kPed, false)}, "settle");
  const auto second = r.Of(hash::GET_GROUND_Z_AND_NORMAL);
  ASSERT_EQ(second.size(), 1u);
  EXPECT_EQ(second[0].slots[1], F(80.0f));  // 50 m above the first hit
  EXPECT_FALSE(r.tp.settling());
}

TEST(Teleport, InACarTheCarGoesAndLandsOnItsWheels) {
  Rig r;
  r.game.car = kCar;
  r.game.waypoint = Vector3{-5, 6, 0};
  r.Teleport();
  r.Run(r.reg.Find("Teleport to waypoint"));  // no ground: z 100
  ExpectActs(r.Acts(), {Coords(kCar, {-5, 6, 102}), Freeze(kCar, true)}, "first move");
  r.game.calls.clear();
  r.Settle();  // still no ground: stays where it is
  ExpectActs(r.Acts(), {Freeze(kCar, false), {hash::SET_VEHICLE_ON_GROUND_PROPERLY, Ent(kCar, {0, 0, 0})}}, "settle");
}

TEST(Teleport, NoWaypointNoPlayerNothingMoves) {
  Rig r;
  r.Teleport();
  r.Run(r.reg.Find("Teleport to waypoint"));
  EXPECT_TRUE(r.Acts().empty());
  r.game.waypoint = Vector3{1, 1, 0};
  r.game.ped = {};
  r.Run(r.reg.Find("Teleport to waypoint"));
  EXPECT_TRUE(r.Acts().empty());
  EXPECT_TRUE(r.later.empty());
}

TEST(Teleport, ReleaseOrANewerTeleportEndsTheSettle) {
  Rig r;
  r.game.waypoint = Vector3{100, 200, 0};
  r.Teleport();
  r.Run(r.reg.Find("Teleport to waypoint"));
  auto first = std::move(r.later);
  r.later.clear();
  r.game.calls.clear();
  r.tp.Release();  // unload: unfrozen where it is
  ExpectActs(r.Acts(), {Freeze(kPed, false)}, "release");
  r.game.calls.clear();
  first[0].second();  // the old settle step does nothing
  EXPECT_TRUE(r.Acts().empty());
  r.tp.Release();  // nothing pending: nothing
  EXPECT_TRUE(r.Acts().empty());

  r.Run(r.reg.Find("Teleport to waypoint"));
  r.game.calls.clear();
  r.Run(r.reg.Find("Teleport up", "Movement & height"));  // a newer move lets the settling one go first
  ExpectActs(r.Acts(), {Freeze(kPed, false), Coords(kPed, {1, 2, 1003})}, "newer");
  r.game.calls.clear();
  r.Settle();
  EXPECT_TRUE(r.Acts().empty());
}

TEST(Teleport, AutoTeleportGoesOncePerWaypoint) {
  Rig r;
  r.Teleport();
  const int id = r.reg.Find("Auto teleport to waypoint");
  EXPECT_EQ(r.reg.row(id).config_key, "teleportAutoTeleportToWaypoint");
  r.game.waypoint = Vector3{100, 200, 0};
  r.Toggle(id, true);
  EXPECT_EQ(r.Of(hash::SET_ENTITY_COORDS).size(), 1u);
  r.reg.Tick(0);  // still settling: left alone
  EXPECT_EQ(r.Of(hash::SET_ENTITY_COORDS).size(), 1u);
  r.Settle();
  r.reg.Tick(1000);  // the same waypoint: not again
  EXPECT_EQ(r.Of(hash::SET_ENTITY_COORDS).size(), 1u);
  r.game.waypoint = Vector3{300, 200, 0};
  r.reg.Tick(2000);
  EXPECT_EQ(r.Of(hash::SET_ENTITY_COORDS).size(), 2u);
  r.Settle();
  r.game.waypoint.reset();
  r.reg.Tick(3000);
  r.game.waypoint = Vector3{300, 200, 0};  // marked again: a new waypoint
  r.reg.Tick(4000);
  EXPECT_EQ(r.Of(hash::SET_ENTITY_COORDS).size(), 3u);
  r.Settle();
  r.Toggle(id, false);
  r.game.waypoint = Vector3{5, 5, 0};
  r.reg.Tick(9000);
  EXPECT_EQ(r.Of(hash::SET_ENTITY_COORDS).size(), 3u);
  EXPECT_FALSE(r.reg.AnyTicking());
}

TEST(Teleport, ForwardUpAndSpaceMoveFromWhereThePlayerIs) {
  Rig r;
  r.Teleport();
  r.Run(r.reg.Find("Teleport forward"));
  const auto off = r.Of(hash::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS);
  ASSERT_EQ(off.size(), 1u);
  EXPECT_EQ(off[0].slots, Ent(kPed, {V({0, 25, 0}), F(0)}));
  r.Slide(r.reg.Find("Forward distance (m)"), 100);
  r.Run(r.reg.Find("Teleport up"));
  r.Slide(r.reg.Find("Teleport up altitude (m)"), 200);
  r.Run(r.reg.Find("Teleport up"));
  r.Run(r.reg.Find("Teleport to space (4 km)"));
  r.game.car = kCar;
  r.Run(r.reg.Find("Teleport forward"));
  ExpectActs(r.Acts(),
             {Coords(kPed, {26, 2, 3}), Coords(kPed, {1, 2, 1003}), Coords(kPed, {1, 2, 203}),
              Coords(kPed, {1, 2, 4003}), Coords(kCar, {101, 2, 3}),
              {hash::SET_VEHICLE_ON_GROUND_PROPERLY, Ent(kCar, {0, 0, 0})}},
             "moves");
}

TEST(Teleport, SavedPositionLivesInMemory) {
  Rig r;
  r.Teleport();
  const int go = r.reg.Find("Teleport to saved position");
  r.Run(go);  // nothing saved yet
  EXPECT_TRUE(r.Acts().empty());
  r.game.coords = {10, 20, 30};
  r.game.heading = 45;
  r.Run(r.reg.Find("Save current position"));
  EXPECT_EQ(r.Of(hash::GET_ENTITY_HEADING)[0].slots, Ent(kPed, {}));
  EXPECT_TRUE(r.Acts().empty());  // saving changes nothing in the game
  r.game.coords = {0, 0, 0};
  r.game.car = kCar;
  r.Run(go);
  ExpectActs(r.Acts(),
             {Coords(kCar, {10, 20, 30}), {hash::SET_ENTITY_HEADING, Ent(kCar, {F(45)})},
              {hash::SET_VEHICLE_ON_GROUND_PROPERLY, Ent(kCar, {0, 0, 0})}},
             "back");
}

// Task 9b fix round 1 (I-1): a position or heading that is not a finite number (from a file, or any caller) never
// reaches SET_ENTITY_COORDS / SET_ENTITY_HEADING.
TEST(Teleport, GoToRefusesAPositionOrHeadingThatIsNotFinite) {
  Rig r;
  const float nan = std::numeric_limits<float>::quiet_NaN(), inf = std::numeric_limits<float>::infinity();
  for (const auto& [at, heading] : std::vector<std::pair<Vector3, float>>{
           {{nan, 2, 3}, 0}, {{1, inf, 3}, 0}, {{1, 2, -inf}, 0}, {{1, 2, 3}, inf}, {{1, 2, 3}, nan}}) {
    EXPECT_FALSE(GoTo(r.tp, at, heading));
    EXPECT_TRUE(r.Acts().empty());
    EXPECT_TRUE(r.later.empty());
  }
  EXPECT_TRUE(GoTo(r.tp, Vector3{1, 2, 3}, 90));
  EXPECT_EQ(r.Of(hash::SET_ENTITY_HEADING).size(), 1u);
}

// ---- worldsmith menu.rs / spawn.rs: go back / forward, the mission route end ----

TEST(BackSpot, GoBackThenForward) {
  BackSpot b;
  b.Left({1, 2, 3});
  const auto first = b.GoBack({100, 200, 30});
  ASSERT_TRUE(first);
  EXPECT_FLOAT_EQ(first->x, 1);
  EXPECT_FLOAT_EQ(first->y, 2);
  EXPECT_FLOAT_EQ(first->z, 3.3f);
  ASSERT_TRUE(b.spot);
  EXPECT_FLOAT_EQ(b.spot->x, 100);
  EXPECT_FLOAT_EQ(b.spot->z, 30);
  EXPECT_TRUE(b.backed);
  const auto second = b.GoBack({1, 2, 3.3f});
  ASSERT_TRUE(second);
  EXPECT_FLOAT_EQ(second->x, 100);
  EXPECT_FLOAT_EQ(second->y, 200);
  EXPECT_FLOAT_EQ(second->z, 30.3f);
  EXPECT_FLOAT_EQ(b.spot->x, 1);
  EXPECT_FLOAT_EQ(b.spot->z, 3.3f);
  EXPECT_FALSE(b.backed);
}

TEST(BackSpot, NothingBeforeTheFirstTeleport) {
  BackSpot b;
  EXPECT_FALSE(b.GoBack({1, 2, 3}));
  EXPECT_FALSE(b.spot);
  EXPECT_FALSE(b.backed);
}

TEST(BackSpot, ANewTeleportClearsBacked) {
  BackSpot b;
  b.Left({1, 2, 3});
  b.GoBack({4, 5, 6});
  ASSERT_TRUE(b.backed);
  b.Left({7, 8, 9});
  EXPECT_FALSE(b.backed);
  EXPECT_FLOAT_EQ(b.spot->x, 7);
}

TEST(RouteEnd, FirstSlotWithARouteAndAFiniteNonZeroEnd) {
  const auto has = [](uint64_t s) { return s == 1 || s == 3; };
  const auto end = [](uint64_t s) -> std::optional<V3> {
    if (s == 1) return V3{0, 0, 0};
    return V3{5, 6, 7};
  };
  const auto got = RouteEnd(has, end);
  ASSERT_TRUE(got);
  EXPECT_EQ(got->x, 5);
  EXPECT_EQ(got->y, 6);
  EXPECT_EQ(got->z, 7);
  const float nan = std::numeric_limits<float>::quiet_NaN();
  EXPECT_FALSE(RouteEnd(has, [&](uint64_t) -> std::optional<V3> { return V3{nan, 1, 1}; }));
  EXPECT_FALSE(RouteEnd([](uint64_t) { return false; }, end));
}

// ---- Teleport Menu ----

TEST(TeleportMenu, RowsAreLeonidasInLeonidasOrder) {
  Rig r;
  r.Teleport();
  // Every Teleport Menu row of Part C (23), the four place pages now pages (Task 3): their places are the rows.
  ASSERT_EQ(r.reg.size(), 24u - 4u + (1563u + 4u + 9u + 566u));
  for (size_t id = 1; id <= r.reg.size(); ++id) {
    const RowSpec& s = r.reg.row(int(id));
    EXPECT_EQ(s.path.front(), "Teleport Menu") << s.label;
    EXPECT_TRUE(s.available() == bool(s.apply)) << s.label;
  }
  Menu m = BuildMenu(r.reg);
  const Page& tp = SubPage(m, m.GetPage(0), "Teleport Menu");
  EXPECT_EQ(Labels(tp),
            (std::vector<std::string>{"Teleport to waypoint", "Auto teleport to waypoint", "Teleport to objective",
                                      "Go back to where I was (again: forward)", "Teleport to vehicles", "Movement & height", "Places", "Strip clubs",
                                      "Nightclubs", Na("Map locations (clubs, stores ...)"), "Secrets",
                                      "Save current position", "Teleport to saved position", Na("Saved locations")}));
  EXPECT_EQ(Labels(SubPage(m, tp, "Teleport to vehicles")),
            (std::vector<std::string>{Na("Nearest vehicle"), Na("Nearest: type"), Na("Nearest: not closer than (m)"),
                                      "Last used vehicle", Na("Personal vehicles"), Na("Launch vehicle up")}));
  EXPECT_EQ(Labels(SubPage(m, tp, "Movement & height")),
            (std::vector<std::string>{"Teleport forward", "Forward distance (m)", "Teleport up",
                                      "Teleport up altitude (m)", "Teleport to space (4 km)",
                                      Na("Reveal map (fog of war)")}));
  struct S {
    const char* label;
    double min, max, step, init;
    const char* key;
  };
  for (const S& x : {S{"Forward distance (m)", 5, 500, 5, 25, "movementHeightForwardDistance"},
                     S{"Teleport up altitude (m)", 200, 3000, 100, 1000, "movementHeightTeleportUpAltitude"},
                     S{"Nearest: not closer than (m)", 0, 500, 10, 0, "teleportToVehiclesNearestNotCloserThan"}}) {
    const RowSpec& s = r.reg.row(r.reg.Find(x.label));
    EXPECT_EQ(s.min, x.min) << x.label;
    EXPECT_EQ(s.max, x.max) << x.label;
    EXPECT_EQ(s.step, x.step) << x.label;
    EXPECT_EQ(s.init.value, x.init) << x.label;
    EXPECT_EQ(s.config_key, x.key) << x.label;
  }
  EXPECT_EQ(r.reg.row(r.reg.Find("Nearest vehicle")).options, (std::vector<std::string>{"Driver", "Passenger"}));
  EXPECT_EQ(r.reg.row(r.reg.Find("Last used vehicle")).options, (std::vector<std::string>{"Driver", "Passenger"}));
  EXPECT_EQ(r.reg.row(r.reg.Find("Nearest: type")).options,
            (std::vector<std::string>{"All", "Cars", "Bikes", "Aircraft", "Boats"}));
}

TEST(TeleportMenu, DisabledRowsEnqueueNothingAndCarryReasons) {
  Rig r;
  r.Teleport();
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
    r.reg.OnChange(c);
    EXPECT_TRUE(r.jobs.empty()) << s.label;
  }
  EXPECT_EQ(disabled, 24 - 12 - 4);  // 10 rows ported (Last used vehicle: Task 5); the 4 place pages are pages (Task 3)
}

TEST(TeleportMenu, TeleportToObjectiveGoesToTheRouteEnd) {
  Rig r;
  r.Teleport();
  const int id = r.reg.Find("Teleport to objective");
  ASSERT_TRUE(r.reg.row(id).available());
  r.game.routes = {{2, Vector3{500, 600, 20}}};
  r.Run(id);
  std::vector<Recorded> seen;
  for (const auto& c : r.game.calls)
    if (c.hash == hash::HAS_ROUTE_IN_GPS_SLOT || c.hash == hash::GET_LAST_END_POINT_OF_ROUTE_IN_GPS_SLOT ||
        c.hash == hash::SET_ENTITY_COORDS)
      seen.push_back(c);
  ASSERT_EQ(seen.size(), 4u);
  EXPECT_EQ(seen[0].hash, hash::HAS_ROUTE_IN_GPS_SLOT);
  EXPECT_EQ(seen[0].slots, (std::vector<uint64_t>{1}));
  EXPECT_EQ(seen[1].slots, (std::vector<uint64_t>{2}));
  EXPECT_EQ(seen[2].hash, hash::GET_LAST_END_POINT_OF_ROUTE_IN_GPS_SLOT);
  ASSERT_EQ(seen[2].slots.size(), 5u);
  EXPECT_EQ(seen[2].slots[0], 2u);
  EXPECT_EQ(seen[2].slots[4], 1u);
  EXPECT_EQ(r.game.route_dist_seen, -0.001f);
  // the fake wrote junk over the whole of dist, at[4] and dir[4]: the target is still the route end's x, y
  EXPECT_EQ(r.Of(hash::GET_GROUND_Z_AND_NORMAL)[0].slots[0], V({500, 600, 0}));
  // the existing waypoint teleport: ground probe from 1000 m, no hit, so z 100 + 2
  EXPECT_EQ(seen[3].hash, hash::SET_ENTITY_COORDS);
  EXPECT_EQ(seen[3].slots, Ent(kPed, {V({500, 600, 102}), F(102), 0, 1, 1, 0, F(-1.0f)}));
  const auto probes = r.Of(hash::GET_GROUND_Z_AND_NORMAL);
  ASSERT_EQ(probes.size(), 1u);
  EXPECT_EQ(probes[0].slots[0], V({500, 600, 0}));
}

TEST(TeleportMenu, TeleportToObjectiveWithNoRouteLogsAndMovesNothing) {
  Rig r;
  r.Teleport();
  r.Run(r.reg.Find("Teleport to objective"));
  EXPECT_TRUE(r.Acts().empty());
  EXPECT_TRUE(r.later.empty());
  // a route whose end is 0, 0, 0 is refused too
  r.game.routes = {{1, Vector3{0, 0, 0}}};
  r.Run(r.reg.Find("Teleport to objective"));
  EXPECT_TRUE(r.Acts().empty());
}

TEST(TeleportMenu, GoBackUsesTheSpotBeforeTheLastTeleport) {
  Rig r;
  r.Teleport();
  const int back = r.reg.Find("Go back to where I was (again: forward)");
  ASSERT_TRUE(r.reg.row(back).available());
  EXPECT_TRUE(r.reg.row(back).config_key.empty());
  r.Run(back);  // no teleport yet
  EXPECT_TRUE(r.Acts().empty());
  r.game.waypoint = Vector3{100, 200, 0};
  r.Run(r.reg.Find("Teleport to waypoint"));  // from {1, 2, 3}
  r.Settle();
  r.game.coords = {100, 200, 30};
  r.game.calls.clear();
  r.Run(back);
  ExpectActs(r.Acts(), {Coords(kPed, {1, 2, 1.0f * 3 + 0.3f}), Freeze(kPed, true)}, "back");
  ASSERT_EQ(r.later.size(), 1u);
  EXPECT_EQ(r.later[0].first, 2000u);
  r.game.calls.clear();
  r.Settle();
  ExpectActs(r.Acts(), {Coords(kPed, {1, 2, 1.0f * 3 + 0.3f}), Freeze(kPed, false)}, "settled");
  // again: forward to where it was
  r.game.coords = {1, 2, 3.3f};
  r.game.calls.clear();
  r.Run(back);
  ExpectActs(r.Acts(), {Coords(kPed, {100, 200, 30.3f}), Freeze(kPed, true)}, "forward");
}

// ---- Task 5: rows from the NativeDB (Teleport) ----

// Last used vehicle (a list whose Cross runs the action: Driver / Passenger). Leonida: ps5:0x6d9f040 (argc 0) at
// menu 0x29147 for the last vehicle, the seat from helper menu 0x5cc0e (driver -1, else the first free passenger
// seat, at most internal seat 15), then helper menu 0x5c99e -> SET_PED_INTO_VEHICLE (menu 0x5eaae, argc 5), skipped
// when the player already sits there (menu 0x5c9f6-0x5ca24).
TEST(TeleportMenu, LastUsedVehicleSeatsThePlayerAsDriver) {
  Rig r;
  r.Teleport();
  const int id = r.reg.Find("Last used vehicle");
  ASSERT_TRUE(r.reg.row(id).available());
  EXPECT_TRUE(r.reg.row(id).runs_on_cross);
  r.game.last_vehicle = kLast;
  r.game.car = {};  // on foot
  r.Send(id, false, 0, 0);
  ExpectActs(Calls(r),
             {{kPlayerPedId, {}},
              {hash::GET_PLAYERS_LAST_VEHICLE, {}},
              {hash::DOES_ENTITY_EXIST, Ent(kLast, {})},
              {hash::GET_VEHICLE_PED_IS_USING, Ent(kPed, {0})},
              {hash::SET_PED_INTO_VEHICLE, Ent(kPed, Ent(kLast, {0xffffffffu}))}},
             "driver");
  EXPECT_FALSE(r.reg.IsTicking(id));
  EXPECT_EQ(r.reg.ResetAll(), 0u);  // a Cross action: nothing to undo
}

TEST(TeleportMenu, LastUsedVehicleTakesTheFirstFreePassengerSeat) {
  Rig r;
  r.Teleport();
  const int id = r.reg.Find("Last used vehicle");
  r.game.last_vehicle = kLast;
  r.game.passengers = 3;
  r.game.free_seats = {1, 2};
  r.Send(id, false, 0, 1);
  ExpectActs(Calls(r),
             {{kPlayerPedId, {}},
              {hash::GET_PLAYERS_LAST_VEHICLE, {}},
              {hash::DOES_ENTITY_EXIST, Ent(kLast, {})},
              {hash::GET_VEHICLE_MAX_NUMBER_OF_PASSENGERS, Ent(kLast, {})},
              {hash::IS_VEHICLE_SEAT_FREE, Ent(kLast, {0})},
              {hash::IS_VEHICLE_SEAT_FREE, Ent(kLast, {1})},
              {hash::GET_VEHICLE_PED_IS_USING, Ent(kPed, {0})},
              {hash::SET_PED_INTO_VEHICLE, Ent(kPed, Ent(kLast, {1}))}},
             "passenger");
}

TEST(TeleportMenu, LastUsedVehicleWithNoFreePassengerSeatMovesNobody) {
  Rig r;
  r.Teleport();
  const int id = r.reg.Find("Last used vehicle");
  r.game.last_vehicle = kLast;
  r.game.passengers = 20;  // more than Leonida looks at: seats 0 .. 14 only (internal seats 1 .. 15)
  r.game.free_seats = {15, 16};
  r.Send(id, false, 0, 1);
  EXPECT_TRUE(r.Of(hash::SET_PED_INTO_VEHICLE).empty());
  const std::vector<Recorded> asked = r.Of(hash::IS_VEHICLE_SEAT_FREE);
  ASSERT_EQ(asked.size(), 15u);
  for (uint32_t i = 0; i < 15; ++i) EXPECT_EQ(asked[i].slots, Ent(kLast, {i})) << i;
  r.game.calls.clear();
  r.game.passengers = 0;  // a one-seat vehicle
  r.game.free_seats = {0};
  r.Send(id, false, 0, 1);
  EXPECT_TRUE(r.Of(hash::IS_VEHICLE_SEAT_FREE).empty());
  EXPECT_TRUE(r.Of(hash::SET_PED_INTO_VEHICLE).empty());
}

TEST(TeleportMenu, LastUsedVehicleWithNoPlayerOrNoVehicleMovesNobody) {
  Rig r;
  r.Teleport();
  const int id = r.reg.Find("Last used vehicle");
  r.game.ped = {};  // loading screen
  r.game.last_vehicle = kLast;
  r.Send(id, false, 0, 0);
  ExpectActs(Calls(r), {{kPlayerPedId, {}}}, "no player");
  r.game.calls.clear();
  r.game.ped = kPed;
  r.game.last_vehicle = {};  // no last vehicle
  r.Send(id, false, 0, 0);
  ExpectActs(Calls(r), {{kPlayerPedId, {}}, {hash::GET_PLAYERS_LAST_VEHICLE, {}}}, "no last vehicle");
  r.game.calls.clear();
  r.game.last_vehicle = kLast;
  r.game.exists = false;  // gone
  r.Send(id, false, 0, 1);
  ExpectActs(Calls(r),
             {{kPlayerPedId, {}}, {hash::GET_PLAYERS_LAST_VEHICLE, {}}, {hash::DOES_ENTITY_EXIST, Ent(kLast, {})}},
             "vehicle gone");
}

TEST(TeleportMenu, LastUsedVehicleLeavesThePlayerWhoAlreadySitsInThatSeat) {
  Rig r;
  r.Teleport();
  const int id = r.reg.Find("Last used vehicle");
  r.game.last_vehicle = kLast;
  r.game.car = kLast;  // already in it, as the driver
  r.game.seat = -1;
  r.Send(id, false, 0, 0);
  ExpectActs(Calls(r),
             {{kPlayerPedId, {}},
              {hash::GET_PLAYERS_LAST_VEHICLE, {}},
              {hash::DOES_ENTITY_EXIST, Ent(kLast, {})},
              {hash::GET_VEHICLE_PED_IS_USING, Ent(kPed, {0})},
              {hash::GET_SEAT_PED_IS_USING, Ent(kPed, {})}},
             "already the driver");
  r.game.calls.clear();
  r.game.seat = 0;  // in it as a passenger: Driver moves the player to the wheel
  r.Send(id, false, 0, 0);
  ASSERT_EQ(r.Of(hash::SET_PED_INTO_VEHICLE).size(), 1u);
  EXPECT_EQ(r.Of(hash::SET_PED_INTO_VEHICLE)[0].slots, Ent(kPed, Ent(kLast, {0xffffffffu})));
}

TEST(TeleportMenu, Task5ReasonsNameTheTrustedNativesThatDoNotFit) {
  Rig r;
  r.Teleport();
  for (const char* label : {"Nearest vehicle", "Nearest: type", "Nearest: not closer than (m)"}) {
    const RowSpec& s = r.reg.row(r.reg.Find(label));
    EXPECT_FALSE(s.available()) << label;
    EXPECT_NE(s.unavailable.find("GET_CLOSEST_VEHICLE 0xC9BAE7E4AD0BA2FC"), std::string::npos) << label;
  }
  const RowSpec& fow = r.reg.row(r.reg.Find("Reveal map (fog of war)"));
  EXPECT_FALSE(fow.available());
  EXPECT_NE(fow.unavailable.find("SET_MINIMAP_FOW_REVEAL_COORDINATE 0xA99134918CCB7BFD"), std::string::npos);
}

// ---- Task 3: Leonida's place pages (features/leonida_tables/places.h) ----

namespace {

namespace lt = leonida::features::leonida_tables;

// The registry id of the place row `label` on the page `page` (the last path element).
int PlaceId(const Rig& r, std::string_view page, std::string_view label) {
  for (int id = 1; id <= int(r.reg.size()); ++id) {
    const RowSpec& s = r.reg.row(id);
    if (s.label == label && s.path.back() == page && s.kind == ItemKind::Action) return id;
  }
  ADD_FAILURE() << "no place row " << label << " on " << page;
  return 0;
}

std::string CategoryTitle(const lt::Category& c) { return std::string(c.title) + " (" + std::to_string(c.count) + ")"; }

// Every call with its hash and every slot; a ground probe's two out-pointer slots are not compared (only that it has
// four slots), its position and height are.
void ExpectCalls(const std::vector<Recorded>& got, const std::vector<Recorded>& want, const char* what) {
  ASSERT_EQ(got.size(), want.size()) << what;
  for (size_t i = 0; i < want.size(); ++i) {
    EXPECT_EQ(got[i].hash, want[i].hash) << what << " call " << i;
    if (want[i].hash == hash::GET_GROUND_Z_AND_NORMAL) {
      ASSERT_EQ(got[i].slots.size(), 4u) << what << " call " << i;
      EXPECT_EQ(std::vector<uint64_t>(got[i].slots.begin(), got[i].slots.begin() + 2), want[i].slots)
          << what << " call " << i;
    } else {
      EXPECT_EQ(got[i].slots, want[i].slots) << what << " call " << i;
    }
  }
}

Recorded Probe(float x, float y, float from) { return {hash::GET_GROUND_Z_AND_NORMAL, {V({x, y, 0}), F(from)}}; }
// Enters the submenu (or runs the row) `label` of the current page.
void Enter(Menu& m, std::string_view label) {
  const Page& p = m.Current();
  for (size_t i = 0; i < p.items.size(); ++i) {
    if (p.items[i].label != label) continue;
    m.Move(int(i) - int(m.Cursor()));
    m.Activate();
    return;
  }
  ADD_FAILURE() << "no row " << label << " on " << p.title;
}

}  // namespace

TEST(TeleportPlaces, PlacePagesAreSubmenus) {
  Rig r;
  r.Teleport();
  Menu m = BuildMenu(r.reg);
  const Page& tp = SubPage(m, m.GetPage(0), "Teleport Menu");
  EXPECT_EQ(Labels(tp),
            (std::vector<std::string>{"Teleport to waypoint", "Auto teleport to waypoint", "Teleport to objective",
                                      "Go back to where I was (again: forward)", "Teleport to vehicles", "Movement & height", "Places", "Strip clubs",
                                      "Nightclubs", Na("Map locations (clubs, stores ...)"), "Secrets",
                                      "Save current position", "Teleport to saved position", Na("Saved locations")}));
  ASSERT_EQ(lt::kPlacePagesCount, 4u);
  for (const lt::PlacePage& pp : lt::kPlacePages) {
    const Page& page = SubPage(m, tp, pp.title);
    auto expect_places = [&](const Page& p, const lt::Category& c) {
      ASSERT_EQ(p.items.size(), size_t(c.count)) << c.title;
      for (uint32_t i = 0; i < c.count; ++i) {
        const Item& it = p.items[i];
        EXPECT_EQ(it.kind, ItemKind::Action) << c.title << " " << i;
        EXPECT_FALSE(it.disabled) << it.label;
        EXPECT_EQ(it.label, pp.places[c.first + i].label) << c.title << " " << i;
        ASSERT_NE(it.id, 0);
        EXPECT_EQ(r.reg.row(it.id).label, pp.places[c.first + i].label);
      }
    };
    if (pp.category_count == 1) {
      expect_places(page, pp.categories[0]);  // Strip clubs, Nightclubs: the places themselves
      continue;
    }
    ASSERT_EQ(page.items.size(), pp.category_count) << pp.title;  // Places, Secrets: one submenu per category
    for (size_t c = 0; c < pp.category_count; ++c) {
      EXPECT_EQ(page.items[c].kind, ItemKind::Submenu) << pp.title << " " << c;
      EXPECT_EQ(page.items[c].label, CategoryTitle(pp.categories[c])) << pp.title << " " << c;
      expect_places(SubPage(m, page, page.items[c].label), pp.categories[c]);
    }
  }
  EXPECT_EQ(SubPage(m, tp, "Places").items.size(), 50u);
  EXPECT_EQ(SubPage(m, tp, "Strip clubs").items.size(), 4u);
  EXPECT_EQ(SubPage(m, tp, "Nightclubs").items.size(), 9u);
  EXPECT_EQ(SubPage(m, tp, "Secrets").items.size(), 26u);
}

// The first place of Places (Strip Clubs > Delights Cabaret, an interior) on foot: Worldsmith's saved-position return
// (GoTo, positions.rs activate) at the record's x, y, z exactly, with the player's current heading (R11). Nothing is
// held, probed or queued.
TEST(TeleportPlaces, PlaceRowGoesToItsStoredPositionWithTheCurrentHeading) {
  Rig r;
  r.Teleport();
  r.game.coords = {1, 2, 3};
  r.game.heading = 90;
  const lt::Place& p = lt::kPlaces[0];
  ASSERT_STREQ(p.label, "Delights Cabaret");
  ASSERT_GT(p.z, kGroundProbeZ);
  const int id = PlaceId(r, CategoryTitle(lt::kPlaceCategories[0]), p.label);
  ASSERT_TRUE(r.reg.row(id).available());
  r.Run(id);
  ExpectCalls(Calls(r),
              {{kPlayerPedId, {}},
               {hash::GET_VEHICLE_PED_IS_USING, Ent(kPed, {0})},
               {kGetEntityCoords, Ent(kPed, {0})},
               {hash::GET_ENTITY_HEADING, Ent(kPed, {})},
               {kPlayerPedId, {}},
               {hash::GET_VEHICLE_PED_IS_USING, Ent(kPed, {0})},
               {kGetEntityCoords, Ent(kPed, {0})},  // Back().Left: the spot a teleport leaves
               Coords(kPed, {p.x, p.y, p.z}),
               {hash::SET_ENTITY_HEADING, Ent(kPed, {F(90)})}},
              "on foot");
  EXPECT_TRUE(r.later.empty());
  EXPECT_FALSE(r.tp.settling());
}

// In a car: the car goes, keeps its heading and is put on its wheels (GoTo).
TEST(TeleportPlaces, PlaceRowTakesTheCarAlong) {
  Rig r;
  r.Teleport();
  r.game.car = kCar;
  r.game.heading = 45;
  const lt::Place& p = lt::kPlaces[0];
  r.Run(PlaceId(r, CategoryTitle(lt::kPlaceCategories[0]), p.label));
  ExpectCalls(Calls(r),
              {{kPlayerPedId, {}},
               {hash::GET_VEHICLE_PED_IS_USING, Ent(kPed, {0})},
               {kGetEntityCoords, Ent(kCar, {0})},
               {hash::GET_ENTITY_HEADING, Ent(kCar, {})},
               {kPlayerPedId, {}},
               {hash::GET_VEHICLE_PED_IS_USING, Ent(kPed, {0})},
               {kGetEntityCoords, Ent(kCar, {0})},  // Back().Left
               Coords(kCar, {p.x, p.y, p.z}),
               {hash::SET_ENTITY_HEADING, Ent(kCar, {F(45)})},
               {hash::SET_VEHICLE_ON_GROUND_PROPERLY, Ent(kCar, {0, 0, 0})}},
              "car");
  EXPECT_TRUE(r.later.empty());
}

// No player (loading screen): nothing moves.
TEST(TeleportPlaces, PlaceRowWithNoPlayerDoesNothing) {
  Rig r;
  r.Teleport();
  r.game.ped = {};
  const lt::Place& p = lt::kPlaces[0];
  r.Run(PlaceId(r, CategoryTitle(lt::kPlaceCategories[0]), p.label));
  ExpectCalls(Calls(r), {{kPlayerPedId, {}}}, "no player");
  r.game.calls.clear();
  EXPECT_FALSE(GoToPlace(r.tp, p));
  EXPECT_FALSE(GoToPlace(r.tp, lt::kPlaces[11]));  // the ground-probe path too
  EXPECT_TRUE(r.Acts().empty());
  EXPECT_TRUE(r.later.empty());
}

// A place with no height (z -100000.0, Nightclubs > VYB): Leonida probes the ground (menu 0x5cd74); the port's
// map-point teleport (as Teleport to waypoint): probe from 1000 m, 2 m above the hit, frozen, after 2 s re-probed
// from 50 m above the first hit and put 1.2 m above it, let go. The heading is not touched.
TEST(TeleportPlaces, APlaceWithNoHeightUsesTheGroundProbeTeleport) {
  Rig r;
  r.Teleport();
  const lt::Place& p = lt::kPlaces[11];
  ASSERT_STREQ(p.label, "VYB");
  ASSERT_LE(p.z, kGroundProbeZ);
  r.game.ground = {30.0f, 31.0f};
  r.Run(PlaceId(r, "Nightclubs", "VYB"));
  ExpectCalls(Calls(r),
              {{kPlayerPedId, {}},
               {hash::GET_VEHICLE_PED_IS_USING, Ent(kPed, {0})},
               {kGetEntityCoords, Ent(kPed, {0})},  // Back().Left
               Probe(p.x, p.y, 1000.0f),
               Coords(kPed, {p.x, p.y, 32.0f}),
               Freeze(kPed, true)},
              "first move");
  ASSERT_EQ(r.later.size(), 1u);
  EXPECT_EQ(r.later[0].first, 2000u);
  EXPECT_TRUE(r.tp.settling());
  r.game.calls.clear();
  r.Settle();
  ExpectCalls(Calls(r),
              {{hash::DOES_ENTITY_EXIST, Ent(kPed, {})},
               Probe(p.x, p.y, 80.0f),
               Coords(kPed, {p.x, p.y, 31.0f + 1.2f}),
               Freeze(kPed, false)},
              "settle");
  EXPECT_TRUE(r.later.empty());
  EXPECT_FALSE(r.tp.settling());
  size_t no_height = 0;
  for (const lt::Place& q : lt::kPlaces) no_height += q.z <= kGroundProbeZ;
  EXPECT_EQ(no_height, 16u);
}

TEST(TeleportPlaces, GreyedPlaceDoesNothing) {
  static constexpr lt::Place kOne[] = {{"Nowhere", std::numeric_limits<float>::quiet_NaN(), 1, 2}};
  static constexpr lt::Category kCat[] = {{"Only", 0, 1}};
  const lt::PlacePage page{"Test page", kOne, 1, kCat, 1};
  Rig r;
  AddPlacePage(r.reg, &r.tp, page);
  ASSERT_EQ(r.reg.size(), 1u);
  const RowSpec& s = r.reg.row(1);
  EXPECT_FALSE(s.available());
  EXPECT_FALSE(s.unavailable.empty());
  EXPECT_EQ(s.path, (std::vector<std::string>{"Teleport Menu", "Test page"}));
  Menu m = BuildMenu(r.reg);
  const Page& p = SubPage(m, SubPage(m, m.GetPage(0), "Teleport Menu"), "Test page");
  ASSERT_EQ(p.items.size(), 1u);
  EXPECT_EQ(p.items[0].label, Na("Nowhere"));
  EXPECT_TRUE(p.items[0].disabled);
  Change c;
  c.id = 1;
  c.kind = ItemKind::Action;
  r.reg.OnChange(c);
  EXPECT_TRUE(r.jobs.empty());
  EXPECT_TRUE(Calls(r).empty());
  EXPECT_FALSE(GoToPlace(r.tp, kOne[0]));
  EXPECT_TRUE(Calls(r).empty());

  // R7: Map locations stays greyed; Leonida builds it from game memory.
  Rig t;
  t.Teleport();
  const RowSpec& map = t.reg.row(t.reg.Find("Map locations (clubs, stores ...)"));
  EXPECT_FALSE(map.available());
  EXPECT_NE(map.unavailable.find("game memory"), std::string::npos) << map.unavailable;
  EXPECT_NE(map.unavailable.find("0x45"), std::string::npos) << map.unavailable;
}

TEST(TeleportPlaces, NonFinitePlaceGreyed) {
  static constexpr lt::Place kSome[] = {{"Good", 1, 2, 3},
                                        {"NaN x", std::numeric_limits<float>::quiet_NaN(), 2, 3},
                                        {"Zero", 0, 0, 0},
                                        {"Inf z", 1, 2, std::numeric_limits<float>::infinity()}};
  static constexpr lt::Category kCats[] = {{"A", 0, 2}, {"B", 2, 2}};
  const lt::PlacePage page{"Test page", kSome, 4, kCats, 2};
  Rig r;
  AddPlacePage(r.reg, &r.tp, page);
  ASSERT_EQ(r.reg.size(), 4u);
  Menu m = BuildMenu(r.reg);
  const Page& p = SubPage(m, SubPage(m, m.GetPage(0), "Teleport Menu"), "Test page");
  EXPECT_EQ(Labels(p), (std::vector<std::string>{"A (2)", "B (2)"}));
  EXPECT_EQ(Labels(SubPage(m, p, "A (2)")), (std::vector<std::string>{"Good", Na("NaN x")}));
  EXPECT_EQ(Labels(SubPage(m, p, "B (2)")), (std::vector<std::string>{Na("Zero"), Na("Inf z")}));
  EXPECT_TRUE(r.reg.row(1).available());
  for (int id = 2; id <= 4; ++id) {
    EXPECT_FALSE(r.reg.row(id).available()) << r.reg.row(id).label;
    r.Run(id);
  }
  EXPECT_TRUE(Calls(r).empty());
  r.Run(1);
  EXPECT_EQ(r.Of(hash::SET_ENTITY_COORDS).size(), 1u);
}

// The largest page (Places > Food & Drink, 294 places): the menu model scrolls to its last row and runs it.
TEST(TeleportPlaces, LongPageScrollsToLastRow) {
  const lt::Category* big = nullptr;
  for (size_t i = 0; i < lt::kPlaceCategoriesCount; ++i)
    if (!big || lt::kPlaceCategories[i].count > big->count) big = &lt::kPlaceCategories[i];
  for (size_t i = 0; i < lt::kSecretCategoriesCount; ++i) ASSERT_LT(lt::kSecretCategories[i].count, big->count);
  ASSERT_EQ(std::string(big->title), "Food & Drink");
  ASSERT_EQ(big->count, 294u);
  const lt::Place& last = lt::kPlaces[big->first + big->count - 1];
  Rig r;
  r.Teleport();
  Menu m = BuildMenu(r.reg);
  m.SetOnChange([&](const Change& c) { r.reg.OnChange(c); });
  Enter(m, "Teleport Menu");
  Enter(m, "Places");
  Enter(m, CategoryTitle(*big));
  ASSERT_EQ(m.Current().items.size(), size_t(big->count));
  for (uint32_t i = 1; i < big->count; ++i) m.Move(1);
  EXPECT_EQ(m.Cursor(), size_t(big->count - 1));
  const Window w = m.Visible(12);
  EXPECT_EQ(w.first + w.count, size_t(big->count));
  ASSERT_NE(m.CursorItem(), nullptr);
  EXPECT_EQ(m.CursorItem()->label, last.label);
  m.Activate();
  r.Pump();
  const auto moves = r.Of(hash::SET_ENTITY_COORDS);
  ASSERT_EQ(moves.size(), 1u);
  ASSERT_GT(last.z, kGroundProbeZ);
  EXPECT_EQ(moves[0].slots[2], V({last.x, last.y, 0}));
  EXPECT_EQ(moves[0].slots[3], F(last.z));  // the stored height, exactly
}

// Labels are LDT1's UTF-8 strings; the row and the menu item keep their bytes (the renderer turns UTF-8 into UTF-16
// for DrawTextW, features/../menu/render.cpp Wide).
TEST(TeleportPlaces, Utf8LabelShownAsIs) {
  Rig r;
  r.Teleport();
  const std::string pawn = "Martez Empe\xC3\xB1os";
  const lt::Place* found = nullptr;
  for (const lt::Place& q : lt::kPlaces)
    if (q.label == pawn) found = &q;
  ASSERT_NE(found, nullptr);
  int id = 0;
  for (int i = 1; i <= int(r.reg.size()); ++i)
    if (r.reg.row(i).label == pawn) id = i;
  ASSERT_NE(id, 0);
  Menu m = BuildMenu(r.reg);
  const auto at = m.Locate(id);
  ASSERT_TRUE(at.has_value());
  EXPECT_EQ(m.GetPage(at->first).items[at->second].label, pawn);
  const Page& secrets = SubPage(m, SubPage(m, m.GetPage(0), "Teleport Menu"), "Secrets");
  const std::string club = "Cards: Vice City Club de F\xC3\xBAtbol (27)";
  EXPECT_EQ(SubPage(m, secrets, club).items.size(), 27u);
}
