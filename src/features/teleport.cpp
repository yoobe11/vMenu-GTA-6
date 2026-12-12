// SPDX-License-Identifier: GPL-3.0-or-later
// Task 8e: the Teleport Menu. Labels and order from the v0.6 menu (Task 2's menu tree); ranges and
// defaults from the menu's own records and variables in the v0.6 menu image; config keys from
// CONFIG.md (docs/leonida-features.md Part C). The teleport follows Worldsmith (worldsmith by
// worldsmithh, GPL-3.0-or-later; menu.rs teleport_xy / carried, spawn.rs teleport / waypoint /
// ground_z, positions.rs activate); see teleport.h. Task 5 (NativeDB rows) enabled Teleport to vehicles > Last used
// vehicle from trusted NativeDB entries with Leonida's call arguments (docs/leonida-features.md Parts F and G).
// Task 3 (Leonida's tables) built Places, Strip clubs, Nightclubs and Secrets from Leonida's data table (AddPlacePage).
#include "teleport.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <utility>

#include "hashes.h"
#include "invoke.h"
#include "leonida_tables/places.h"
#include "native_queue.h"
#include "xml_community.h"
#include "rows.h"
#include "script_task.h"

namespace leonida::features {

namespace {

bool Exists(EntityHandle h) { return !IsNull(h) && Call<bool>(hash::DOES_ENTITY_EXIST, h); }

void Freeze(EntityHandle e, bool on) { Call(hash::FREEZE_ENTITY_POSITION, e, on); }

void OnWheels(EntityHandle car) { Call(hash::SET_VEHICLE_ON_GROUND_PROPERLY, car, 0, 0, 0); }

std::string Xy(float x, float y) {
  char buf[64];
  std::snprintf(buf, sizeof buf, "%.0f, %.0f", double(x), double(y));
  return buf;
}

}  // namespace

Carried CarriedEntity() {
  const EntityHandle ped = PlayerPed();
  if (IsNull(ped)) return {};
  const EntityHandle car = Call<EntityHandle>(hash::GET_VEHICLE_PED_IS_USING, ped, 0);
  if (car.lo != 0) return {car, true};  // Worldsmith: GET_VEHICLE_PED_IS_USING r[0] != 0
  return {ped, false};
}

std::optional<float> GroundZ(float x, float y, float from_z) {
  // spawn.rs:937-946: (v3(x, y, from), &z, &n); z is read as the f32 in z's low 32 bits.
  uint64_t z = 0;
  uint64_t n[4] = {};
  if (!Call<bool>(hash::GET_GROUND_Z_AND_NORMAL, Vector3{x, y, from_z}, &z, n)) return std::nullopt;
  const float f = std::bit_cast<float>(static_cast<uint32_t>(z));
  if (!std::isfinite(f)) return std::nullopt;
  return f;
}

std::optional<Vector3> WaypointXY() {
  if (!Call<bool>(hash::IS_WAYPOINT_ACTIVE)) return std::nullopt;
  const Vector3 v = Call<Vector3>(hash::GET_WAYPOINT_COORDS);
  if (!std::isfinite(v.x) || !std::isfinite(v.y)) return std::nullopt;
  return Vector3{v.x, v.y, 0};
}

void BackSpot::Left(V3 from) {
  spot = from;
  backed = false;
}

std::optional<V3> BackSpot::GoBack(V3 here) {
  if (!spot) return std::nullopt;
  const V3 to{spot->x, spot->y, spot->z + 0.3f};  // menu.rs:1855
  const bool was = backed;
  Left(here);
  backed = !was;
  return to;
}

std::optional<V3> RouteEnd(const std::function<bool(uint64_t)>& has_route,
                           const std::function<std::optional<V3>(uint64_t)>& end_of) {
  for (const uint64_t slot : hash::kMissionGpsSlots) {
    if (!has_route(slot)) continue;
    const auto v = end_of(slot);
    if (!v || !std::isfinite(v->x) || !std::isfinite(v->y) || !std::isfinite(v->z)) continue;
    if (v->x == 0 && v->y == 0 && v->z == 0) continue;
    return v;
  }
  return std::nullopt;
}

Teleporter::Teleporter(AfterFn after, NotifyFn notify) : after_(std::move(after)), notify_(std::move(notify)) {}

void Teleporter::Say(std::string_view text) const {
  if (notify_) notify_(text);
}

void Teleporter::Release() {
  ++id_;  // a settle step still queued does nothing
  if (!pending_) return;
  const Pending p = *pending_;
  pending_.reset();
  if (Exists(p.entity)) Freeze(p.entity, false);
}

void Teleporter::Left(EntityHandle e) {
  const Vector3 p = Call<Vector3>(kGetEntityCoords, e, 0);
  if (std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z)) back_.Left(V3{p.x, p.y, p.z});
}

void Teleporter::Place(EntityHandle e, Vector3 at) {
  Release();
  Left(e);
  Call(hash::SET_ENTITY_COORDS, e, at, 0, 1, 1, 0, -1.0f);
}

bool Teleporter::PutHeld(Vector3 at) {
  const Carried c = CarriedEntity();
  if (IsNull(c.entity)) return false;
  Release();
  Left(c.entity);
  Call(hash::SET_ENTITY_COORDS, c.entity, at, 0, 1, 1, 0, -1.0f);
  Freeze(c.entity, true);
  const uint64_t id = id_;
  pending_ = Pending{id, c.entity, c.car, at.x, at.y, at.z, true};
  after_(kSettleMs, [this, id] { Settle(id); });
  return true;
}

bool Teleporter::ToMapPoint(float x, float y) {
  const Carried c = CarriedEntity();
  if (IsNull(c.entity)) return false;
  Release();
  Left(c.entity);
  const float z = GroundZ(x, y, kProbeFromZ).value_or(kNoGroundZ);
  Call(hash::SET_ENTITY_COORDS, c.entity, Vector3{x, y, z + kFirstLift}, 0, 1, 1, 0, -1.0f);
  Freeze(c.entity, true);
  const uint64_t id = id_;
  pending_ = Pending{id, c.entity, c.car, x, y, z};
  after_(kSettleMs, [this, id] { Settle(id); });
  Say("teleport: to " + Xy(x, y) + (c.car ? ", with the car" : ""));
  return true;
}

void Teleporter::Settle(uint64_t id) {
  if (id != id_ || !pending_) return;  // a newer teleport (or an unload) came first
  const Pending p = *pending_;
  pending_.reset();
  if (!Exists(p.entity)) return;
  if (p.held) {
    Call(hash::SET_ENTITY_COORDS, p.entity, Vector3{p.x, p.y, p.z}, 0, 1, 1, 0, -1.0f);
    Freeze(p.entity, false);
    return;
  }
  if (const auto z2 = GroundZ(p.x, p.y, p.z + kSecondProbeUp))
    Call(hash::SET_ENTITY_COORDS, p.entity, Vector3{p.x, p.y, *z2 + kSecondLift}, 0, 1, 1, 0, -1.0f);
  Freeze(p.entity, false);
  if (p.car) OnWheels(p.entity);
}

bool GoTo(Teleporter& tp, Vector3 at, float heading) {
  // Every caller (a file's location among them): a NaN or infinite position or heading never reaches the game.
  if (!std::isfinite(at.x) || !std::isfinite(at.y) || !std::isfinite(at.z) || !std::isfinite(heading)) return false;
  const Carried c = CarriedEntity();
  if (IsNull(c.entity)) return false;
  tp.Place(c.entity, at);
  Call(hash::SET_ENTITY_HEADING, c.entity, heading);
  if (c.car) OnWheels(c.entity);
  return true;
}

std::optional<Spot> CarriedSpot() {
  const Carried c = CarriedEntity();
  if (IsNull(c.entity)) return std::nullopt;
  Spot s;
  s.at = Call<Vector3>(kGetEntityCoords, c.entity, 0);
  s.heading = Call<float>(hash::GET_ENTITY_HEADING, c.entity);
  s.car = c.car;
  return s;
}

Teleporter& Teleports() {
  static Teleporter t([](uint32_t ms, std::function<void()> fn) { Tasks().After(ms, std::move(fn)); },
                      [](std::string_view text) { NativeLog(text); });
  return t;
}

// ---- the menu ----

namespace {

using namespace rows;

// Script-thread state of the Teleport Menu rows.
struct TeleportState {
  double forward_m = 25;   // "Forward distance (m)", menu.elf var 0x1180a4 = 25
  double up_m = 1000;      // "Teleport up altitude (m)", menu.elf var 0x119354 = 1000
  std::optional<Vector3> auto_target;  // the waypoint Auto teleport last went to
  struct Saved {
    Vector3 at;
    float heading;
    bool car;
  };
  std::optional<Saved> saved;  // in memory only (the saved-location files are the Saved locations page, Task 9b)
};

// Leonida's "Teleport to space (4 km)": 4000 m above where the player is.
constexpr float kSpaceM = 4000.0f;

// R7 (Task 3): Map locations is the one place page Leonida does not take from its data table.
const char* const kMapLocations =
    "Leonida builds this list at run time from game memory (menu page 0x45: the tick reads the game's map entries, "
    "menu 0x4812f-0x48231, their positions at +0xd0, ordered by distance; its data table LDT1 holds only their icon "
    "names, section 5); the port does not read game memory";
// A place of the tables whose position cannot be teleported to (none in Leonida's v0.6 tables; checked so a bad
// table never reaches SET_ENTITY_COORDS).
const char* const kNoPosition = "the table's position for this place is not a finite number, or is 0, 0, 0";
const char* const kNoPool =
    "Leonida picks the vehicle with game functions over the game's vehicle pool (Part C: 0xaccc70, 0xc962f0, "
    "0x4029d0; Nearest: type and Nearest: not closer than are its filters, read at menu 0x291fb and 0x29202), as "
    "Worldsmith's nearest_vehicle does from memory at fixed offsets; the trusted GET_CLOSEST_VEHICLE "
    "0xC9BAE7E4AD0BA2FC (NativeDB corroborated, argc 5) matches none of Leonida's calls for the row (its one argc-5 "
    "call is the seat call ps5:0x6aed140), has no type filter or minimum distance, and its flags value has no "
    "source; not ported";

// Leonida's seat helper (menu 0x5cc0e) looks at internal seats 1 .. 15 at most (menu 0x5cc89: cmp 0xf), i.e.
// Worldsmith's passenger seats 0 .. 14.
constexpr int32_t kMaxPassengerSeats = 15;

// Teleport to vehicles > Last used vehicle (Task 5, NativeDB; docs/leonida-features.md Parts F and G), pending
// 0x1287dc == 10, menu 0x29120-0x295f4 and helpers menu 0x5cc0e (seat) and 0x5c99e (move), read by hand:
//  - the vehicle: Leonida's call at menu 0x29147, ps5:0x6d9f040, argc 0 (Part G high path), returns a 16-byte handle
//    it checks for null. GET_PLAYERS_LAST_VEHICLE 0xF4F4E615D069188D (NativeDB verified-medium, argc 0, returns a
//    Vehicle: the player's last vehicle reference) fits (rule 2), argc matches (rule 3). Siblings not chosen:
//    VI_GET_PLAYERS_LAST_VEHICLE_B 0x4696A1E656B0C1F5 (verified-descriptive, argc 0) has the same body (NativeDB
//    comment: a second command id for the same query); the one with the reference name and the higher confidence is
//    used. GET_LAST_DRIVEN_VEHICLE, another argc-0 vehicle getter, has no entry of its own in this NativeDB (no hash,
//    no trust level): the name appears only as a layout bracket, e.g. both ends of VI_GET_PLAYERS_LAST_VEHICLE_B's.
//    The port then asks Worldsmith's DOES_ENTITY_EXIST and does nothing for a vehicle that is gone.
//  - the seat (menu 0x5cc0e): Driver (list index 0; index 1 = Passenger, menu 0x29593) = seat -1 whoever sits there
//    (Worldsmith DRIVER = 0xffffffff, people.rs:926); Passenger = the first free passenger seat, else nothing moves
//    (Leonida: -99 and a message). Leonida gives -1 for Driver only when its seat count (helper menu 0x5ee68: the
//    car's seat layout byte +0x83d, 0 when the layout is not found) is not 0; with a count of 0 it gives -99 (menu
//    0x5cc61-0x5cc67) and nothing moves (menu 0x295a7). The port does not read that count: for Driver it always
//    sends seat -1 to SET_PED_INTO_VEHICLE, and what the game does with a car that has no seat layout is untested.
//    Leonida reads seat count and occupants from game memory (menu 0x5ee68, 0x5ea2c); for Passenger the port uses
//    Worldsmith's GET_VEHICLE_MAX_NUMBER_OF_PASSENGERS and IS_VEHICLE_SEAT_FREE (people.rs:918-920, :1022-1023), as
//    Next seat does.
//  - the move (helper 0x5c99e): when the player does not already sit in that seat (menu 0x5c9f6-0x5ca24; the port
//    asks Worldsmith's GET_VEHICLE_PED_IS_USING and GET_SEAT_PED_IS_USING), SET_PED_INTO_VEHICLE (ped, vehicle,
//    seat): Leonida's call at menu 0x5eaae (Part G medium helper), argc 5, a2 / a3 = the vehicle, a4 = the seat.
// PARTIAL PORT, left out:
//  - helper menu 0x5eb86 (called at menu 0x5c9e3), which calls ps5:0x6c3ee80 at menu 0x5ebc2 (argc 4: the ped,
//    a2 = 51, a3 = seat >= 0), as in Next seat: the native is not identified on this build;
//  - Leonida's check of the vehicle's position (menu 0x291a3: ps5:0x6b5d2e0 (vehicle, 1), argc 3, returns x, y;
//    at 0, 0 nothing moves): not identified; the port's DOES_ENTITY_EXIST check stands in for it;
//  - Leonida's fallback when the handle does not resolve to a vehicle object (game function 0xaccc70 at menu
//    0x29168, type byte +0x30 == 2 at menu 0x2957e): it puts the player next to it through helper menu 0x5c7c2
//    (ps5:0x6cd1af0, argc `?`); the port moves nobody then (SET_PED_INTO_VEHICLE gets only a vehicle handle);
//  - Leonida's follow-up over the next ticks. After its move, helper 0x5c99e sets var 0x1287a0 = 1 (menu 0x5ca33) and
//    saves the x, y it was passed (xmm0 / xmm1, menu 0x5c9b4-0x5c9b9) at 0x1287b8 / 0x1287bc and the car object's float
//    +0x78 at 0x1287c0 (menu 0x5ca3d-0x5ca57), with the car at 0x1287c8 and the seat at 0x1287d0 (menu
//    0x5c9e8-0x5c9ef); none of this runs when the player already sat there. While 0x1287a0 is set, the main tick (menu
//    0x28c61-0x28e6a): gets PLAYER_PED_ID (menu 0x28c8c); if the seat is free (helper 0x5ea2c returns 0x1ffff) it sends
//    SET_PED_INTO_VEHICLE again (helper 0x5ea6b at menu 0x28cc8); when var 0x1287a0 is 15 and another ped sits in the
//    seat (0x1287d4 is 0 and the player object is found, menu 0x28cee-0x28d2b) it moves that ped out through helper
//    0x5eac0 (menu 0x28e12), which calls helper 0x5e809 (menu 0x5eb4a) -> ps5:0x6b753e0 (argc 8, menu 0x5e851) to place
//    that ped beside the car, and sets 0x1287d4 = 1; when the player sits in the seat and 0x1287d4 is 0 it stops (menu
//    0x28d6e); otherwise (a move-out tick included) it adds 1 to 0x1287a0 (menu 0x28e21-0x28e29), and at 31 (menu
//    0x28e2f) it clears 0x1287a0 and 0x1287d4 and puts the player at the saved x, y, +0x78 (1.0 added to the third in
//    the helper, menu 0x5c7c6; a fourth argument of 1e9, constant at 0xd3a14) through helper 0x5c7c2 (menu 0x28e6a;
//    ps5:0x6cd1af0, argc `?`). The port sends SET_PED_INTO_VEHICLE once and has no follow-up: when the move does not
//    seat the player (e.g. a ped in the target seat), nobody moves;
//  - Leonida's feedback message (helper menu 0x5c645: rdi 3 on success, tail call at menu 0x5ca6c; rdi 6 on
//    failure, menu 0x295af; it queues the id in a four-slot table and, when all four are taken, tail-calls game
//    function 0x2312970, menu 0x5c6ae); the port only writes a log line for a failure.
void SeatInLastVehicle(bool passenger) {
  const EntityHandle ped = PlayerPed();
  if (IsNull(ped)) return;
  const EntityHandle veh = Call<EntityHandle>(hash::GET_PLAYERS_LAST_VEHICLE);
  if (!Exists(veh)) {
    NativeLog("teleport: no last used vehicle");
    return;
  }
  std::optional<uint32_t> seat;
  if (!passenger) {
    seat = hash::kDriverSeat;
  } else {
    const int32_t n = std::min(Call<int32_t>(hash::GET_VEHICLE_MAX_NUMBER_OF_PASSENGERS, veh), kMaxPassengerSeats);
    for (int32_t i = 0; i < n && !seat; ++i)
      if (Call<bool>(hash::IS_VEHICLE_SEAT_FREE, veh, uint32_t(i))) seat = uint32_t(i);
  }
  if (!seat) {
    NativeLog("teleport: no free passenger seat in the last used vehicle");
    return;
  }
  if (Call<EntityHandle>(hash::GET_VEHICLE_PED_IS_USING, ped, 0) == veh &&
      uint32_t(Call<int32_t>(hash::GET_SEAT_PED_IS_USING, ped)) == *seat)
    return;  // already there
  Call(hash::SET_PED_INTO_VEHICLE, ped, veh, *seat);
}

// The player's (or the car's) position, then where to put it; false without a player.
bool MoveCarried(Teleporter* tp, Vector3 (*to)(const TeleportState&, EntityHandle, Vector3),
                 const TeleportState& st, bool wheels) {
  const Carried c = CarriedEntity();
  if (IsNull(c.entity)) return false;
  const Vector3 p = Call<Vector3>(kGetEntityCoords, c.entity, 0);
  tp->Place(c.entity, to(st, c.entity, p));
  if (wheels && c.car) OnWheels(c.entity);
  return true;
}

}  // namespace

void AddTeleportMenu(FeatureRegistry& reg, Teleporter* tp_in) {
  Teleporter* tp = tp_in ? tp_in : &Teleports();
  auto st = std::make_shared<TeleportState>();
  const Path root{"Teleport Menu"};
  const Path cars{"Teleport Menu", "Teleport to vehicles"};
  const Path move{"Teleport Menu", "Movement & height"};

  {
    RowSpec s = Row(root, "Teleport to waypoint", ItemKind::Action);
    s.apply = [tp](const RowValue&) {
      const auto wp = WaypointXY();
      if (!wp) {
        NativeLog(std::string("teleport: ") + std::string(kNoWaypoint));
        return;
      }
      tp->ToMapPoint(wp->x, wp->y);
    };
    reg.Add(std::move(s));
  }
  {
    // Teleports to the waypoint whenever one is set that it has not gone to yet (checked every
    // 500 ms; a teleport still settling is left to finish). Off: nothing to restore.
    RowSpec s = Row(root, "Auto teleport to waypoint", ItemKind::Toggle, "teleportAutoTeleportToWaypoint");
    auto check = [tp, st] {
      if (tp->settling()) return;
      const auto wp = WaypointXY();
      if (!wp) {
        st->auto_target.reset();  // the same spot marked again later is a new waypoint
        return;
      }
      if (st->auto_target && std::hypot(wp->x - st->auto_target->x, wp->y - st->auto_target->y) < 1.0f) return;
      if (tp->ToMapPoint(wp->x, wp->y)) st->auto_target = wp;
    };
    s.apply = [st, check](const RowValue& v) {
      st->auto_target.reset();
      if (v.on) check();
    };
    s.tick = check;
    s.tick_ms = 500;
    reg.Add(std::move(s));
  }
  {
    // from worldsmith by worldsmithh (spawn.rs route_end, menu.rs): the end of the mission route on the GPS.
    RowSpec s = Row(root, "Teleport to objective", ItemKind::Action);
    s.apply = [tp](const RowValue&) {
      const auto end = RouteEnd(
          [](uint64_t slot) { return Call<bool>(hash::HAS_ROUTE_IN_GPS_SLOT, slot); },
          [](uint64_t slot) -> std::optional<V3> {
            // WS's buffers (spawn.rs:944): u64 dist (the f32 in its low 32 bits) and [u64; 4] at / dir; the game
            // writes whole slots through these pointers, as GroundZ's buffers.
            uint64_t dist = std::bit_cast<uint32_t>(hash::kRouteEndDistIn);
            uint64_t at[4] = {};
            uint64_t dir[4] = {};
            Call(hash::GET_LAST_END_POINT_OF_ROUTE_IN_GPS_SLOT, slot, &dist, at, dir, 1);
            // x, y in at[0]'s halves, z in at[1]'s low half (the packed vector, as Vector3 is passed).
            return V3{std::bit_cast<float>(uint32_t(at[0])), std::bit_cast<float>(uint32_t(at[0] >> 32)),
                      std::bit_cast<float>(uint32_t(at[1]))};
          });
      if (!end) {
        NativeLog("teleport: no mission route on the GPS");
        return;
      }
      tp->ToMapPoint(end->x, end->y);
    };
    reg.Add(std::move(s));
  }
  {
    // from worldsmith by worldsmithh (menu.rs:1840-1863): the spot before the last teleport; again, the way forward.
    RowSpec s = Row(root, "Go back to where I was (again: forward)", ItemKind::Action);
    s.apply = [tp](const RowValue&) {
      const Carried c = CarriedEntity();
      if (IsNull(c.entity)) return;
      const Vector3 p = Call<Vector3>(kGetEntityCoords, c.entity, 0);
      const auto to = tp->Back().GoBack(V3{p.x, p.y, p.z});
      if (!to) {
        NativeLog("teleport: no teleport to go back from yet");
        return;
      }
      const bool backed = tp->Back().backed;
      if (tp->PutHeld(Vector3{to->x, to->y, to->z})) tp->Back().backed = backed;  // PutHeld's Left cleared it
    };
    reg.Add(std::move(s));
  }

  // ---- Teleport to vehicles ----
  reg.Add(Off(CrossAction(List(cars, "Nearest vehicle", {"Driver", "Passenger"}, 0)), kNoPool));
  reg.Add(Off(List(cars, "Nearest: type", {"All", "Cars", "Bikes", "Aircraft", "Boats"}, 0,
                   "teleportToVehiclesNearestType"),
              kNoPool));
  reg.Add(Off(Slider(cars, "Nearest: not closer than (m)", 0, 500, 10, 0, "teleportToVehiclesNearestNotCloserThan"),
              kNoPool));
  {
    // A list whose Cross runs the action (never saved, never reset): Driver or Passenger. See SeatInLastVehicle.
    RowSpec s = CrossAction(List(cars, "Last used vehicle", {"Driver", "Passenger"}, 0));
    s.apply = [](const RowValue& v) { SeatInLastVehicle(v.index == 1); };
    reg.Add(std::move(s));
  }
  reg.Add(Off(Row(cars, "Personal vehicles", ItemKind::Action),
              "Leonida builds this page at run time from the player's personal vehicles; Worldsmith reads them from "
              "game memory at fixed offsets (not ported)"));
  reg.Add(Off(Row(cars, "Launch vehicle up", ItemKind::Action),
              "Leonida's launch speed is not known (its handler is not mapped to a hash); not ported"));

  // ---- Movement & height ----
  {
    RowSpec s = Row(move, "Teleport forward", ItemKind::Action);
    s.apply = [tp, st](const RowValue&) {
      MoveCarried(
          tp,
          [](const TeleportState& t, EntityHandle e, Vector3 p) {
            // The entity's forward axis (local +y, Worldsmith's rot[1]) times the distance, same height.
            const Vector3 o = Call<Vector3>(hash::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS, e,
                                            Vector3{0, float(t.forward_m), 0});
            return Vector3{o.x, o.y, p.z};
          },
          *st, true);
    };
    reg.Add(std::move(s));
  }
  {
    RowSpec s = Slider(move, "Forward distance (m)", 5, 500, 5, 25, "movementHeightForwardDistance");
    s.apply = [st](const RowValue& v) { st->forward_m = v.value; };
    reg.Add(std::move(s));
  }
  {
    RowSpec s = Row(move, "Teleport up", ItemKind::Action);
    s.apply = [tp, st](const RowValue&) {
      MoveCarried(
          tp, [](const TeleportState& t, EntityHandle, Vector3 p) { return Vector3{p.x, p.y, p.z + float(t.up_m)}; },
          *st, false);
    };
    reg.Add(std::move(s));
  }
  {
    RowSpec s = Slider(move, "Teleport up altitude (m)", 200, 3000, 100, 1000, "movementHeightTeleportUpAltitude");
    s.apply = [st](const RowValue& v) { st->up_m = v.value; };
    reg.Add(std::move(s));
  }
  {
    RowSpec s = Row(move, "Teleport to space (4 km)", ItemKind::Action);
    s.apply = [tp, st](const RowValue&) {
      MoveCarried(
          tp, [](const TeleportState&, EntityHandle, Vector3 p) { return Vector3{p.x, p.y, p.z + kSpaceM}; }, *st,
          false);
    };
    reg.Add(std::move(s));
  }
  reg.Add(Off(Row(move, "Reveal map (fog of war)", ItemKind::Action),
              "no whole-map reveal native is identified on this build (Worldsmith has none): Leonida's handler "
              "ps5:0x6d15a90 (pending 0x146b90, shared with Launch vehicle up) is not mapped to a hash, and the "
              "trusted SET_MINIMAP_FOW_REVEAL_COORDINATE 0xA99134918CCB7BFD (NativeDB corroborated, argc 3) reveals "
              "one point and takes a hash value that has no source"));

  // ---- Locations (Task 3: Leonida's tables) ----
  AddPlacePages(reg, tp);

  // ---- Saved position (in memory; the files are the Saved locations page, Task 9b) ----
  {
    RowSpec s = Row(root, "Save current position", ItemKind::Action);
    s.apply = [st](const RowValue&) {
      const auto spot = CarriedSpot();
      if (!spot) return;
      const Vector3 p = spot->at;
      st->saved = TeleportState::Saved{p, spot->heading, spot->car};
      char buf[96];
      std::snprintf(buf, sizeof buf, "teleport: saved %.0f, %.0f, %.0f (in memory)", double(p.x), double(p.y),
                    double(p.z));
      NativeLog(buf);
    };
    reg.Add(std::move(s));
  }
  {
    RowSpec s = Row(root, "Teleport to saved position", ItemKind::Action);
    s.apply = [tp, st](const RowValue&) {
      if (!st->saved) {
        NativeLog(std::string("teleport: ") + std::string(kNoSavedPosition));
        return;
      }
      GoTo(*tp, st->saved->at, st->saved->heading);
    };
    reg.Add(std::move(s));
  }
  // Leonida's run-time page of saved-location files (xml/teleports/): the overlay's XML pages point this row at
  // their Teleport page (features/xml_community.h); without them it stays a disabled placeholder.
  reg.Add(Off(Row(root, "Saved locations", ItemKind::Action), std::string(kXmlPageReason)));
}

// ---- Task 3: Leonida's place pages (features/leonida_tables/places.h; docs/leonida-tables.md sections 2 and 3) ----
//
// The pages (docs/leonida-tables.md): Places (menu page 0xc) lists the 50 place categories, each a submenu to page
// 0xd of its places; Strip clubs and Nightclubs (Teleport Menu rows 7 and 8, page 0xb) are page 0xd with parameter 0
// and 1, i.e. place categories 0 and 1 shown directly; Secrets (page 0xe) lists the 26 secret categories, each a
// submenu to page 0xf. A category row reads "<name> (<count>)" (menu 0xa294a-0xa297f, both lists). A place row is
// action 0xd (places) or 0xe (secrets) with the record's index (menu 0xa2a29, 0xa40e8).
// PARTIAL PORT (labels, R5): a row's label is the record's LDT1 string 0, Leonida's English fallback. Leonida shows
// the game's own text for the record's two text hashes (and the suffix) when the game resolves them (label builder
// menu 0xa61e3), and the game's text for a category's hash (menu 0xa61c5); the port has no game-text lookup.
//
// What Leonida does when a place row is selected, read by hand (menu ELF; none of these calls is tied to the rows by
// tools/leonida_calls.py: for pending 0x1287dc == 13 / 14 it finds only the medium-helper links PLAYER_PED_ID and
// ps5:0x6b5d2e0 in helper 0x5c598; the calls below are its high-path links of var 0x128764 / 0x128768, the teleport
// state that helper 0x5ed17 starts). So they are a description, not the source of the port's natives or values:
//  - action 0xd / 0xe (menu 0xab87d-0xab8d6) copies the record's x, y, z, f32_0c to var 0x1288c0 and sets pending
//    0x1287dc = 0xd / 0xe; the tick calls helper 0x5cd5a (menu 0x292d2-0x292e5). There, z > -99999.0 (menu 0x5cd74,
//    constant 0xd3878): probe from z + 2.0, hold at z + 1.0, fall-back position the record; else probe from 1000.0,
//    hold at 40.0, fall-back position the player's (helper 0x5c598). It jumps to helper 0x5ed17, which logs
//    "tp to %d %d probe %d hold %d", stores the state (var 0x128764 = 1) and calls ps5:0x6cd1af0 (argc 4: x, y, hold,
//    then zeros; the shape of SET_FOCUS_POS_AND_VEL) at menu 0x5edf4;
//  - each tick while var 0x128764 is set (menu 0x282fe-0x28c5a): a probe ps5:0x6d739e0 (argc 4: x, y, probe z, 1,
//    out height; helper 0x5e9d9) until it answers nonzero; on a miss ps5:0x6b73ed0 (argc 2, position; ticks with a
//    nonzero result counted in a row), ps5:0x6cd1280 (argc 2, position) and the hold through ps5:0x6b753e0 (argc 8,
//    helper 0x5e809); after 16 such ticks in a row it probes from 1000.0 when the probe height is below 999.0, else
//    gives up, as it does after 901 missed ticks: at the fall-back position (helper 0x5e904, message 6). On a hit: a
//    car, when the probe answered 1 and the car object's type bytes allow it (menu 0x2893f-0x28973), is moved to a
//    road node (ps5:0x6cdc760, argc 7, menu 0x289e0); then ps5:0x6bd8050 (argc 2, at the hit + 1.0, returns an id;
//    the shape of GET_INTERIOR_AT_COORDS) and, for a nonzero id, ps5:0x6bd81e0 (argc 1, that id); it waits for
//    ps5:0x6bd76d0 (argc 1, that id) for at most 151 ticks, then places the entity at the hit + 1.0 (helper 0x5e904:
//    ps5:0x6b753e0 with f32_0c as its fifth cell, a car ps5:0x6db2690 (argc 5), then ps5:0x6cd0b30, argc 0).
//
// The port (controller ruling R11: Worldsmith's teleports only, no native that is not tied to these rows):
//  - z at or below kGroundProbeZ (16 places): Teleporter::ToMapPoint, Worldsmith's map-point teleport, as Teleport
//    to waypoint (GET_GROUND_Z_AND_NORMAL from 1000 m, 2 m above the hit, frozen, re-probed after 2 s);
//  - every other place: GoTo, Worldsmith's saved-position return (positions.rs activate; the path the saved-location
//    files take, xml_community.cpp): SET_ENTITY_COORDS at the record's x, y, z exactly, SET_ENTITY_HEADING with the
//    carried entity's current heading (CarriedSpot), a car put on its wheels. Nothing moves without a player.
// PARTIAL PORT (the teleport): Leonida also requests collision and loads interiors before placing the player (the
// collision calls ps5:0x6b73ed0 / ps5:0x6cd1280 and the interior calls ps5:0x6bd8050 / ps5:0x6bd81e0 /
// ps5:0x6bd76d0 above), holding the player until they answer, and places them at the probed floor + 1.0; the port
// does not, because those natives are not tied to these rows on this build (no high Leonida link, and Worldsmith
// uses none of them). Also not ported: Leonida's focus (ps5:0x6cd1af0 / ps5:0x6cd0b30), its probe ps5:0x6d739e0 and
// hold / place call ps5:0x6b753e0 (not identified), f32_0c (role not proven, R1; the current heading is kept), the
// road-node step for a car, its limits and fall-backs, and its message. A place that does not land on solid ground
// in game gets its entries greyed (docs/in-game-checks.md, "Leonida's tables: Teleport").

namespace {

// A position a place row may go to: finite, and not 0, 0, 0 (an empty record).
bool Usable(const leonida_tables::Place& p) {
  return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z) && !(p.x == 0 && p.y == 0 && p.z == 0);
}

}  // namespace

bool GoToPlace(Teleporter& tp, const leonida_tables::Place& p) {
  if (!Usable(p)) return false;
  if (p.z <= kGroundProbeZ) return tp.ToMapPoint(p.x, p.y);
  const auto spot = CarriedSpot();
  if (!spot) return false;  // no player
  return GoTo(tp, Vector3{p.x, p.y, p.z}, spot->heading);
}

void AddPlacePage(FeatureRegistry& reg, Teleporter* tp_in, const leonida_tables::PlacePage& page) {
  Teleporter* tp = tp_in ? tp_in : &Teleports();
  const Path base{"Teleport Menu", page.title};
  auto add = [&](const Path& path, const leonida_tables::Category& cat) {
    for (uint32_t r = 0; r < cat.count && size_t(cat.first) + r < page.count; ++r) {
      const leonida_tables::Place& p = page.places[cat.first + r];
      RowSpec s = Row(path, p.label, ItemKind::Action);
      if (!Usable(p)) {
        reg.Add(Off(std::move(s), kNoPosition));
        continue;
      }
      s.apply = [tp, place = p](const RowValue&) { GoToPlace(*tp, place); };
      reg.Add(std::move(s));
    }
  };
  if (page.category_count == 1) {
    add(base, page.categories[0]);  // Strip clubs, Nightclubs: page 0xd with one category
    return;
  }
  for (size_t c = 0; c < page.category_count; ++c) {
    const leonida_tables::Category& cat = page.categories[c];
    Path sub = base;
    sub.push_back(std::string(cat.title) + " (" + std::to_string(cat.count) + ")");
    add(sub, cat);
  }
}

void AddPlacePages(FeatureRegistry& reg, Teleporter* tp) {
  // Leonida's order (page 0xb): Places, Strip clubs, Nightclubs, Map locations, Secrets.
  static_assert(leonida_tables::kPlacePagesCount == 4);
  static_assert(std::string_view(leonida_tables::kPlacePages[2].title) == "Nightclubs");
  for (size_t i = 0; i < leonida_tables::kPlacePagesCount; ++i) {
    if (i == 3)
      reg.Add(Off(Row({"Teleport Menu"}, "Map locations (clubs, stores ...)", ItemKind::Action), kMapLocations));
    AddPlacePage(reg, tp, leonida_tables::kPlacePages[i]);
  }
}

}  // namespace leonida::features
