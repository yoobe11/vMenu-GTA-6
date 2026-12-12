// SPDX-License-Identifier: GPL-3.0-or-later
// Task 8e: Leonida v0.6's Teleport Menu (docs/leonida-features.md Part C) and the teleport itself.
//
// Ported from Worldsmith (worldsmith by worldsmithh, GPL-3.0-or-later; reference/worldsmith-src/core/src):
//  - what moves (menu.rs:1090-1095 carried): the car when the player is in one, else the player;
//    Worldsmith asks GET_VEHICLE_PED_IS_USING (toggles.rs in_vehicle) and then finds the car in the
//    game's vehicle pool; here the handle GET_VEHICLE_PED_IS_USING returns is the car (no pool walk);
//  - a move is spawn.rs:545-549 teleport: SET_ENTITY_COORDS (ent, at, 0, 1, 1, 0, -1.0);
//  - to a map point (menu.rs:1070-1088 teleport_xy): ground z from 1000 m (spawn.rs:937 ground_z,
//    GET_GROUND_Z_AND_NORMAL; 100 when there is no hit), put 2 m above it, FREEZE_ENTITY_POSITION on,
//    wait 2 s (Worldsmith naps; here a ScriptTasks::After step), probe again from 50 m above the
//    first hit and put it 1.2 m above that, FREEZE off, a car SET_VEHICLE_ON_GROUND_PROPERLY;
//    Worldsmith's engine-probe fallback (fixed addresses) is not ported;
//  - the waypoint (spawn.rs:910-921): IS_WAYPOINT_ACTIVE, then GET_WAYPOINT_COORDS (x, y);
//  - forward / up (menu.rs:855-866, "50 m forward" / "20 m up"): the entity's forward axis times the
//    distance at the same height, or straight up; a car forward is put on its wheels;
//  - the saved position (positions.rs:48-70 activate): position, heading and whether it was a car;
//    going back sets the heading again (SET_ENTITY_HEADING) and puts a car on its wheels.
//
// Script thread, except where noted.
#pragma once
#include <cstdint>
#include <functional>
#include <optional>
#include <string_view>

#include "natives.h"
#include "noclip.h"
#include "registry.h"

namespace leonida::features {

namespace leonida_tables {
struct Place;
struct PlacePage;
}  // namespace leonida_tables

inline constexpr std::string_view kNoWaypoint = "no waypoint set on the map";
inline constexpr std::string_view kNoSavedPosition = "no position saved yet";

// Worldsmith's teleport_xy constants (menu.rs:1071-1079).
inline constexpr float kProbeFromZ = 1000.0f;   // first ground probe from this height
inline constexpr float kNoGroundZ = 100.0f;     // used when the first probe hits nothing
inline constexpr float kFirstLift = 2.0f;       // put this far above the first hit
inline constexpr uint32_t kSettleMs = 2000;     // held frozen this long for the area to load
inline constexpr float kSecondProbeUp = 50.0f;  // second probe from this far above the first hit
inline constexpr float kSecondLift = 1.2f;      // put this far above the second hit

// Leonida's place teleport (Task 3; see teleport.cpp before AddPlacePage). A place whose table z is at or below this
// has no height: Leonida probes the ground for it (menu 0x5cd74, constant menu 0xd3878; docs/leonida-tables.md
// section 2). 16 places store z = -100000.0.
inline constexpr float kGroundProbeZ = -99999.0f;

// What a teleport moves: the car when the player is in one, else the player's ped.
struct Carried {
  EntityHandle entity;
  bool car = false;
};
// Null entity when there is no player (loading screen).
Carried CarriedEntity();

// GET_GROUND_Z_AND_NORMAL straight down from (x, y, from_z); nullopt without a hit.
std::optional<float> GroundZ(float x, float y, float from_z);
// IS_WAYPOINT_ACTIVE / GET_WAYPOINT_COORDS: the waypoint's x, y.
std::optional<Vector3> WaypointXY();

// Worldsmith's go back / forward (menu.rs:1805-1863; from worldsmith by worldsmithh (menu.rs)): the spot a teleport
// left, and whether the last jump was a "back" (so the next one is the way forward).
struct BackSpot {
  std::optional<V3> spot;
  bool backed = false;
  // menu.rs:1811 left(): spot = from, backed = false.
  void Left(V3 from);
  // menu.rs:1855 go_back(): the target is the spot + 0.3 z; the spot becomes `here`; backed = !was.
  // nullopt (nothing changes) before the first teleport.
  std::optional<V3> GoBack(V3 here);
};

// Worldsmith's mission route end (spawn.rs:937-950 route_end; from worldsmith by worldsmithh (spawn.rs)): the end of
// the first GPS slot that has a route and a usable end (x, y, z finite and not all 0). The brief's rule: a routed slot
// whose end is refused is passed over for the next one (WS stops at the first routed slot).
std::optional<V3> RouteEnd(const std::function<bool(uint64_t)>& has_route,
                           const std::function<std::optional<V3>(uint64_t)>& end_of);

class Teleporter {
 public:
  using AfterFn = std::function<void(uint32_t ms, std::function<void()>)>;
  using NotifyFn = std::function<void(std::string_view)>;
  // after: runs a step in a later Pump at least ms later (default: Tasks().After).
  Teleporter(AfterFn after, NotifyFn notify);

  // Worldsmith's teleport_xy. False when there is no player. A teleport still settling is ended
  // first (its entity let go), so the newest one wins.
  bool ToMapPoint(float x, float y);
  // Worldsmith's plain teleport (no ground probe, no hold). Ends a teleport still settling.
  void Place(EntityHandle e, Vector3 at);
  // menu.rs:1840 put(): place the carried entity, freeze it, 2 s, place it again, unfreeze (the settle machinery:
  // Release unfreezes on a newer teleport or an unload). False when there is no player.
  bool PutHeld(Vector3 at);
  BackSpot& Back() { return back_; }
  bool settling() const { return pending_.has_value(); }
  // Before the core unloads (ResetJob, script thread): a teleport still settling is ended at once:
  // its entity is unfrozen where it is. Nothing is moved back.
  void Release();

 private:
  struct Pending {
    uint64_t id;
    EntityHandle entity;
    bool car;
    float x, y, z;
    bool held = false;  // PutHeld: settle puts it at x, y, z again, no ground probe
  };
  void Left(EntityHandle e);
  void Settle(uint64_t id);
  void Say(std::string_view text) const;

  AfterFn after_;
  NotifyFn notify_;
  std::optional<Pending> pending_;
  uint64_t id_ = 0;
  BackSpot back_;
};

// The process-wide teleporter: Tasks().After and the native log.
Teleporter& Teleports();

// Worldsmith's saved-position return (positions.rs:48-70 activate): the carried entity (car or player) is put at
// `at` (no ground probe), its heading set, a car put on its wheels. False when there is no player, or when the
// position or heading is not a finite number (nothing is done). Used by
// Teleport to saved position and by the saved-location files (Task 9b, features/xml_community.h).
bool GoTo(Teleporter& tp, Vector3 at, float heading);
// Where the carried entity is and its heading; nullopt when there is no player.
struct Spot {
  Vector3 at;
  float heading = 0;
  bool car = false;
};
std::optional<Spot> CarriedSpot();

// The Teleport Menu rows, in Leonida's order. `tp` defaults to Teleports().
void AddTeleportMenu(FeatureRegistry& reg, Teleporter* tp = nullptr);

// Task 3: Leonida's place pages (features/leonida_tables/places.h kPlacePages), under Teleport Menu: "Places",
// "Strip clubs", "Nightclubs", the greyed "Map locations (clubs, stores ...)", "Secrets". Called by
// AddTeleportMenu. `tp` defaults to Teleports().
void AddPlacePages(FeatureRegistry& reg, Teleporter* tp = nullptr);
// One page, Teleport Menu > page.title: with one category its places are the page's rows (Strip clubs, Nightclubs);
// with more, each category is a submenu "<title> (<count>)" of its places (Places, Secrets). One Action row per
// place, in table order, labelled with its label; a place whose position is not finite, or is 0, 0, 0, is greyed.
void AddPlacePage(FeatureRegistry& reg, Teleporter* tp, const leonida_tables::PlacePage& page);
// What a place row runs: z at or below kGroundProbeZ: Teleporter::ToMapPoint (as Teleport to waypoint); otherwise
// GoTo (Worldsmith's saved-position return) at the place, with the carried entity's current heading. False when
// nothing moves (no player, or a greyed place).
bool GoToPlace(Teleporter& tp, const leonida_tables::Place& p);

}  // namespace leonida::features
