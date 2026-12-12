// SPDX-License-Identifier: GPL-3.0-or-later
// The one-at-a-time vehicle spawn that the Vehicle Menu, the Object Spooner, the XML Garage and the garage files share
// (docs/spawn-vehicle-map.md).
//
// A spawn runs over several script ticks:
//   Spawn: is the 64-bit model key a vehicle in this game (`valid`)? no -> kModelNotVehicle; yes -> request the model,
//   then return (no waiting on the script thread);
//   each later Pump: is the model loaded? not yet -> look again next Pump; past the timeout -> mark the model no
//   longer needed and give up (kModelDidNotLoad); yes -> start the create task (`create`) and stay busy;
//   the task's answer (CarFn, exactly once, in a later Pump): mark the model no longer needed, once; a null car says
//   kCarNotMade, a car becomes last() and goes to `done`.
// While one spawn is in progress (loading or waiting on its task) a second request is refused with kStillSpawning.
//
// The game side is a SpawnBackend; TaskSpawnBackend builds it on ScriptTasks (each create task is held with the game's
// PIN and released with UNPIN when it is done, W1). The spawner itself never touches the task or its handle:
// ScriptTasks runs `done` exactly once (within ScriptTasksWorstCaseMs) and releases a task only when the game is done
// with it, and TaskSpawnBackend answers CarFn on every path (a car, a failure, a missed task thread).
// Threads: everything here runs on the script thread (inside Pump).
#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>

#include "natives.h"
#include "vehicle_catalog.h"

namespace leonida::features {

// Phase gate (plan Global Constraints): the spawn rows wait behind kSpawnAwaitingApproval until the user OKs W1.
// The user approved W1 ("hold the car while it spawns") on 2026-12-12, so the gate is on. W3 (Random style) and W4
// (Spawn customized) were not approved: those two rows stay greyed behind kSpawnStyleApproved.
inline constexpr bool kSpawnVehicleApproved = true;   // W1 (docs/spawn-vehicle-map.md 6), approved by the user 2026-12-12
inline constexpr bool kSpawnStyleApproved = false;    // W3 / W4, not approved
inline constexpr std::string_view kSpawnAwaitingApproval =
    "the vehicle spawn holds each create task with the game's PIN / UNPIN (a strong handle in the script heap, "
    "released when the task ends); waiting for the user's OK for this phase (docs/spawn-vehicle-map.md W1)";

inline constexpr std::string_view kStillSpawning = "a car is still spawning";
inline constexpr std::string_view kModelDidNotLoad = "the car model did not load";
inline constexpr std::string_view kModelNotVehicle = "that model is not a vehicle in this game";
inline constexpr std::string_view kCarNotMade = "the car could not be made";  // existing text kept
inline constexpr std::string_view kSpawnUnavailable =
    "script tasks are not available on this game image (PIN / UNPIN)";

struct SpawnRequest {
  uint64_t model = 0;   // the 64-bit model key (vehicle_catalog.h ModelKey)
  Placement place{};    // vehicle_catalog.h
};
using CarFn = std::function<void(EntityHandle)>;  // null handle: none

// The game side of a spawn. Every function is called on the script thread.
struct SpawnBackend {
  std::function<bool(uint64_t)> valid;     // IS_MODEL_VALID && IS_MODEL_A_VEHICLE
  std::function<void(uint64_t)> request;   // REQUEST_MODEL (key, 0)
  std::function<bool(uint64_t)> loaded;    // HAS_MODEL_LOADED
  std::function<void(const SpawnRequest&, CarFn)> create;  // async: calls CarFn exactly once, in a later Pump
  std::function<void(uint64_t)> release;   // SET_MODEL_AS_NO_LONGER_NEEDED
  std::function<void(EntityHandle, std::function<void(bool gone)>)> remove;  // async delete
  bool complete() const { return valid && request && loaded && create && release && remove; }
};

class ScriptTasks;  // script_task.h

// from worldsmith by worldsmithh (scriptspawn.rs run_task, spawn.rs script_delete / seat_driver); docs/spawn-vehicle-map.md
// section 2. The natives of steps 1, 2 and 10 for valid / request / loaded / release, and:
//   create: CREATE_VEHICLE as a VEHICLE_TASK task with vicehook's model-mode cells; where and which way (PLAYER_PED_ID,
//     GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS (me, {0, forward_m, up_m}), GET_ENTITY_HEADING (me)) are read when the
//     cells are made, on the owning thread. A car is set up on the task's own thread (mission entity, on the ground,
//     the player inside, engine, forward speed, as the Placement says), then CarFn (car); if that thread does not tick
//     in time, CarFn (car) with no set-up. Any failure: CarFn ({}). CarFn runs exactly once (unless ScriptTasks is
//     abandoned, which goes with VehicleSpawner::Abandon).
//   remove: on a thread that owns VEHICLE_TASK, SET_ENTITY_AS_MISSION_ENTITY (car, 1, 1), DELETE_VEHICLE (&copy of the
//     handle) and DOES_ENTITY_EXIST (car); done (!exists). No owner in time: done (false), nothing sent.
// `tasks` must outlive the backend.
SpawnBackend TaskSpawnBackend(ScriptTasks& tasks);

enum class SpawnResult { Started, Busy, Unavailable, Invalid };

class VehicleSpawner {
 public:
  using EnqueueFn = std::function<void(std::function<void()>)>;
  using ClockFn = std::function<uint64_t()>;              // milliseconds, monotonic
  using NotifyFn = std::function<void(std::string_view)>;  // what the player is told / the log
  using DoneFn = std::function<void(EntityHandle)>;
  using GoneFn = std::function<void(bool gone)>;
  static constexpr uint32_t kTimeoutMs = 10000;  // for the model to load

  // An incomplete backend makes every spawn Unavailable (the notice is kSpawnUnavailable).
  VehicleSpawner(SpawnBackend backend, EnqueueFn enqueue, ClockFn now, NotifyFn notify,
                 uint32_t timeout_ms = kTimeoutMs);

  // Script thread. Started: the model is requested; `done` runs with the car once it exists (not on a timeout, a
  // failed create or after Abandon). Busy: another spawn is in progress; kStillSpawning was sent and nothing else
  // happened. Unavailable: no backend; kSpawnUnavailable was sent. Invalid: `valid` said no; kModelNotVehicle was
  // sent and nothing was requested.
  SpawnResult Spawn(const SpawnRequest& req, DoneFn done = {});
  // Script thread. Deletes the car through the backend (async); `done(gone)` runs once with the answer. A car that is
  // gone is forgotten (last()). No backend, or a null car: done(false) at once.
  void Delete(EntityHandle car, GoneFn done = {});
  bool busy() const { return busy_; }
  uint64_t pending_model() const { return busy_ ? req_.model : 0; }  // 0 when idle
  EntityHandle last() const { return last_; }  // the last car this spawner made (null if none)
  void Forget(EntityHandle car);               // last() cleared if it is this car
  void SetBackend(SpawnBackend b);             // features.cpp, at start (before any spawn)

  // Script thread, before the core unloads: gives up a spawn in progress (its model is released) and forgets the
  // last car. The car itself is never deleted (the player may be in it); a task answer that comes later does nothing.
  // release_model = false (ForgetScriptWork at CoreStop, any thread, no Pump can run): the same, but no backend call
  // is made, so no native runs; a model still requested stays requested.
  void Abandon(bool release_model = true);

 private:
  void Step(uint64_t gen);
  void Answer(uint64_t gen, EntityHandle car);

  SpawnBackend backend_;
  EnqueueFn enqueue_;
  ClockFn now_;
  NotifyFn notify_;
  uint32_t timeout_ms_;
  bool busy_ = false;
  bool creating_ = false;  // the create task is running; its CarFn has not answered
  uint64_t gen_ = 0;       // bumped per spawn and by Abandon, so a stale step or answer does nothing
  SpawnRequest req_;
  uint64_t deadline_ = 0;
  DoneFn done_;
  EntityHandle last_;
};

// The process-wide spawner: the native queue, the steady clock, the native log. It starts with no backend
// (Unavailable); features.cpp sets one (Task 6).
VehicleSpawner& Spawner();

}  // namespace leonida::features
