// SPDX-License-Identifier: GPL-3.0-or-later
// The World / Teleport test rig (Task 8e, split out of world_test.cpp in Task 5 fix round 1): a fake queue, a fake
// invoker and a fake clock, shared by world_test.cpp and teleport_test.cpp.
#pragma once
#include <gtest/gtest.h>

#include <algorithm>
#include <bit>
#include <deque>
#include <functional>
#include <limits>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "features.h"
#include "hashes.h"
#include "invoke.h"
#include "joaat.h"
#include "natives.h"
#include "registry.h"
#include "rows.h"
#include "teleport.h"
#include "world.h"

namespace world_rig {

using namespace leonida;
using namespace leonida::features;

struct Recorded {
  uint64_t hash;
  std::vector<uint64_t> slots;
};

inline constexpr EntityHandle kPed{0x11, 0x22};
inline constexpr EntityHandle kCar{0x33, 0x44};

struct Game {
  std::vector<Recorded> calls;
  EntityHandle ped = kPed;
  EntityHandle car{};                  // GET_VEHICLE_PED_IS_USING (null: on foot)
  bool exists = true;                  // DOES_ENTITY_EXIST
  Vector3 coords{1, 2, 3};             // GET_ENTITY_COORDS
  float heading = 90;                  // GET_ENTITY_HEADING
  std::optional<Vector3> waypoint;     // IS_WAYPOINT_ACTIVE / GET_WAYPOINT_COORDS
  std::deque<std::optional<float>> ground;  // GET_GROUND_Z_AND_NORMAL answers, in order (empty: no hit)
  int32_t hours = 13, minutes = 45, seconds = 10;  // GET_CLOCK_HOURS / _MINUTES / _SECONDS (Task 5)
  EntityHandle last_vehicle{};                     // GET_PLAYERS_LAST_VEHICLE (Task 5; null: none)
  int32_t passengers = 0;                          // GET_VEHICLE_MAX_NUMBER_OF_PASSENGERS
  std::vector<uint32_t> free_seats;                // IS_VEHICLE_SEAT_FREE answers true for these seats
  int32_t seat = -1;                               // GET_SEAT_PED_IS_USING
  std::vector<uint64_t> refuse;                    // the invoker refuses these hashes (returns false)
  std::vector<std::pair<uint64_t, Vector3>> routes;  // HAS_ROUTE_IN_GPS_SLOT true for these slots; the route's end
  float route_dist_seen = 0;                       // *(float*)slot 1 of GET_LAST_END_POINT_OF_ROUTE_IN_GPS_SLOT at call time
};
inline Game* g = nullptr;

inline uint64_t F(float f) { return std::bit_cast<uint32_t>(f); }
inline uint64_t V(Vector3 v) { return F(v.x) | (F(v.y) << 32); }

inline bool Invoker(uint64_t hash, NativeArgs& args, uint64_t (&ret)[detail::kRetSlots]) noexcept {
  g->calls.push_back({hash, std::vector<uint64_t>(args.slots(), args.slots() + args.count())});
  if (std::find(g->refuse.begin(), g->refuse.end(), hash) != g->refuse.end()) return false;
  auto vec = [&](Vector3 v) {
    ret[0] = V(v);
    ret[1] = F(v.z);
  };
  if (hash == kPlayerPedId) {
    ret[0] = g->ped.lo;
    ret[1] = g->ped.hi;
  } else if (hash == hash::GET_VEHICLE_PED_IS_USING) {
    ret[0] = g->car.lo;
    ret[1] = g->car.hi;
  } else if (hash == hash::DOES_ENTITY_EXIST) {
    ret[0] = g->exists;
  } else if (hash == kGetEntityCoords) {
    vec(g->coords);
  } else if (hash == hash::GET_ENTITY_HEADING) {
    ret[0] = F(g->heading);
  } else if (hash == hash::IS_WAYPOINT_ACTIVE) {
    ret[0] = g->waypoint.has_value();
  } else if (hash == hash::GET_WAYPOINT_COORDS) {
    vec(g->waypoint.value_or(Vector3{}));
  } else if (hash == hash::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS) {
    // The entity faces +x here: local (0, d, 0) is d along +x, 7 m higher (the height must be ignored).
    const float d = std::bit_cast<float>(uint32_t(args.slots()[2] >> 32));
    vec({g->coords.x + d, g->coords.y, g->coords.z + 7});
  } else if (hash == hash::GET_CLOCK_HOURS) {
    ret[0] = uint64_t(int64_t(g->hours));  // movsxd (NativeDB return_evidence)
  } else if (hash == hash::GET_CLOCK_MINUTES) {
    ret[0] = uint64_t(int64_t(g->minutes));
  } else if (hash == hash::GET_CLOCK_SECONDS) {
    ret[0] = uint64_t(int64_t(g->seconds));
  } else if (hash == hash::GET_PLAYERS_LAST_VEHICLE) {
    ret[0] = g->last_vehicle.lo;
    ret[1] = g->last_vehicle.hi;
  } else if (hash == hash::GET_VEHICLE_MAX_NUMBER_OF_PASSENGERS) {
    ret[0] = uint64_t(int64_t(g->passengers));
  } else if (hash == hash::IS_VEHICLE_SEAT_FREE) {
    const uint32_t seat = uint32_t(args.slots()[2]);
    ret[0] = std::find(g->free_seats.begin(), g->free_seats.end(), seat) != g->free_seats.end();
  } else if (hash == hash::GET_SEAT_PED_IS_USING) {
    ret[0] = uint64_t(int64_t(g->seat));
  } else if (hash == hash::HAS_ROUTE_IN_GPS_SLOT) {
    ret[0] = std::any_of(g->routes.begin(), g->routes.end(), [&](const auto& r) { return r.first == args.slots()[0]; });
  } else if (hash == hash::GET_LAST_END_POINT_OF_ROUTE_IN_GPS_SLOT) {
    // The game writes whole 8-byte slots: dist (1), at[4] (2), dir[4] (3). A buffer smaller than WS's u64 /
    // [u64; 4] is overrun here: the junk lands on the caller's stack (the test then crashes or misdecodes).
    // The unused halves and elements carry junk, so a decode that reads past x, y, z also fails.
    uint64_t* dist = reinterpret_cast<uint64_t*>(args.slots()[1]);
    g->route_dist_seen = std::bit_cast<float>(uint32_t(*dist));
    constexpr uint64_t kJunk = 0xDEADBEEFDEADBEEFull;
    *dist = kJunk;
    uint64_t* at = reinterpret_cast<uint64_t*>(args.slots()[2]);
    uint64_t* dir = reinterpret_cast<uint64_t*>(args.slots()[3]);
    for (int i = 0; i < 4; ++i) at[i] = dir[i] = kJunk;
    for (const auto& [slot, end] : g->routes)
      if (slot == args.slots()[0]) {
        at[0] = V(end);
        at[1] = F(end.z);
      }
  } else if (hash == hash::GET_GROUND_Z_AND_NORMAL) {
    std::optional<float> z;
    if (!g->ground.empty()) {
      z = g->ground.front();
      g->ground.pop_front();
    }
    if (z) *reinterpret_cast<uint64_t*>(args.slots()[2]) = F(*z);
    ret[0] = z.has_value();
  }
  return true;
}

inline const std::vector<uint64_t> kLookups = {kPlayerPedId,          hash::GET_VEHICLE_PED_IS_USING,
                                               hash::DOES_ENTITY_EXIST, kGetEntityCoords,
                                               hash::GET_ENTITY_HEADING, hash::IS_WAYPOINT_ACTIVE,
                                               hash::GET_WAYPOINT_COORDS, hash::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS,
                                               hash::GET_GROUND_Z_AND_NORMAL,
                                               hash::HAS_ROUTE_IN_GPS_SLOT,
                                               hash::GET_LAST_END_POINT_OF_ROUTE_IN_GPS_SLOT};

struct Rig {
  Game game;
  std::vector<std::function<void()>> jobs;
  FeatureRegistry reg{[this](std::function<void()> j) { jobs.push_back(std::move(j)); }};
  std::vector<std::pair<uint32_t, std::function<void()>>> later;  // Teleporter's After steps
  std::vector<std::string> said;
  Teleporter tp{[this](uint32_t ms, std::function<void()> fn) { later.emplace_back(ms, std::move(fn)); },
                [this](std::string_view s) { said.emplace_back(s); }};
  LocalClock clock{13, 45, 10};

  Rig() {
    g = &game;
    SetInvoker(&Invoker);
  }
  ~Rig() {
    SetInvoker(nullptr);
    g = nullptr;
  }
  void World() { AddWorldMenu(reg, [this] { return clock; }); }
  void Teleport() { AddTeleportMenu(reg, &tp); }
  void Pump() {
    auto run = std::move(jobs);
    jobs.clear();
    for (auto& j : run) j();
  }
  void Send(int id, bool on, double v, size_t i) {
    ASSERT_NE(id, 0);
    Change c;
    c.id = id;
    c.kind = reg.row(id).kind;
    c.on = on;
    c.value = v;
    c.index = i;
    reg.OnChange(c);
    Pump();
  }
  void Toggle(int id, bool on) { Send(id, on, 0, 0); }
  void Slide(int id, double v) { Send(id, false, v, 0); }
  void Run(int id) { Send(id, false, 0, 0); }
  // The first row with this label on this page and of this kind.
  int Id(std::string_view label, std::string_view page, ItemKind kind) const {
    for (int id = 1; id <= int(reg.size()); ++id) {
      const RowSpec& s = reg.row(id);
      if (s.label == label && s.path.back() == page && s.kind == kind) return id;
    }
    ADD_FAILURE() << "no row " << label;
    return 0;
  }
  // What the rows did to the game: every call except the lookups.
  std::vector<Recorded> Acts() const {
    std::vector<Recorded> out;
    for (const auto& c : game.calls)
      if (std::find(kLookups.begin(), kLookups.end(), c.hash) == kLookups.end()) out.push_back(c);
    return out;
  }
  std::vector<Recorded> Of(uint64_t h) const {
    std::vector<Recorded> out;
    for (const auto& c : game.calls)
      if (c.hash == h) out.push_back(c);
    return out;
  }
  void Settle() {
    auto run = std::move(later);
    later.clear();
    for (auto& [ms, fn] : run) fn();
  }
};

inline void ExpectActs(const std::vector<Recorded>& got, const std::vector<Recorded>& want, const char* what) {
  ASSERT_EQ(got.size(), want.size()) << what;
  for (size_t i = 0; i < want.size(); ++i) {
    EXPECT_EQ(got[i].hash, want[i].hash) << what << " call " << i;
    EXPECT_EQ(got[i].slots, want[i].slots) << what << " call " << i;
  }
}

inline std::vector<uint64_t> Ent(EntityHandle e, std::vector<uint64_t> rest) {
  rest.insert(rest.begin(), {e.lo, e.hi});
  return rest;
}
// SET_ENTITY_COORDS (e, at, 0, 1, 1, 0, -1.0): spawn.rs teleport.
inline Recorded Coords(EntityHandle e, Vector3 at) {
  return {hash::SET_ENTITY_COORDS, Ent(e, {V(at), F(at.z), 0, 1, 1, 0, F(-1.0f)})};
}
inline Recorded Freeze(EntityHandle e, bool on) { return {hash::FREEZE_ENTITY_POSITION, Ent(e, {uint64_t(on)})}; }

inline std::vector<std::string> Labels(const Page& p) {
  std::vector<std::string> out;
  for (const Item& it : p.items) out.push_back(it.label);
  return out;
}
inline const Page& SubPage(const Menu& m, const Page& parent, std::string_view label) {
  for (const Item& it : parent.items)
    if (it.label == label) return m.GetPage(it.target);
  ADD_FAILURE() << "no submenu " << label;
  return m.GetPage(0);
}
inline std::string Na(std::string s) { return s + std::string(kUnavailableSuffix); }

// Task 5: every call, lookups included; the Last used vehicle tests' vehicle.
inline std::vector<Recorded> Calls(const Rig& r) { return r.game.calls; }
inline constexpr EntityHandle kLast{0x55, 0x66};

}  // namespace world_rig
