// SPDX-License-Identifier: GPL-3.0-or-later
// Task 8d: Leonida v0.6's Object Spooner Menu (docs/leonida-features.md Part C): spawn, remove and
// freeze what this mod spawned, with a spawn journal.
//
// Ported from Worldsmith (worldsmith by worldsmithh, GPL-3.0-or-later; reference/worldsmith-src/core/src):
//  - peds are made with SpawnPed (script_task.h, people.rs create: CREATE_PED as a PED_TASK script
//    task), after Worldsmith's validity check (people.rs:182-184 valid_ped: IS_MODEL_VALID and
//    IS_MODEL_A_PED);
//  - a ped is deleted as people.rs:598-605 delete does it: on a script thread that owns PED_TASK
//    (call_in(0, has_ped_task)), SET_ENTITY_AS_MISSION_ENTITY (ped, 1, 1), then DELETE_PED (&ped),
//    then DOES_ENTITY_EXIST tells whether it is gone;
//  - spawn-journal.txt is spawn.rs:365-384 journal: "try <model:016x>" before a create and
//    "ok <model:016x>" after it, appended beside the log. A crash-diagnosis log, not a save.
//    Leonida adds "abandoned <model:016x>" when the core unloads while a create is still under way,
//    so an ordinary unload never leaves a "try" that looks like a crash. A future reader (a
//    crash-models blacklist) must treat "abandoned" like "ok", and must read spawn-journal.old.txt
//    before spawn-journal.txt: the rotation can put a "try" in the old file and its answer in the new.
//
// Spawn vehicle plan, Task 9 (docs/spawn-vehicle-map.md section 5): the Spooner spawns cars too, through the shared
// VehicleSpawner (spawn.h), never seated, and lists them as SpawnKind::Vehicle. A listed car is deleted through
// VehicleSpawner::Delete (DELETE_VEHICLE on a thread that owns VEHICLE_TASK), every other kind with DELETE_PED on a
// PED_TASK owner as above.
//
// Threads: everything here runs on the script thread (inside Pump), except SetSpawnJournalPath and
// the journal file, which are thread-safe.
#pragma once
#include <cstdint>
#include <filesystem>
#include <functional>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

#include "leonida_tables/vehicles.h"
#include "natives.h"
#include "registry.h"
#include "script_task.h"
#include "spawn.h"
#include "vehicle_catalog.h"

namespace leonida::features {


inline constexpr std::string_view kPedStillSpawning = "a ped is still spawning";
inline constexpr std::string_view kPedNotValid = "that model is not a valid ped here";
inline constexpr std::string_view kPedNotMade = "the ped could not be made";
inline constexpr std::string_view kNothingSpawned = "nothing spawned by the menu is left";

// Worldsmith's default person (people.rs:37 SOLDIER), the only ped model its source names with a key
// for plain spawning; its full list (ped-models.tsv) is a data file that is not in its source. It is Leonida's model
// 672, "Navy Combat (M)" (Peds & animals > Police & Uniformed Services, Task 4), and the bodyguards' model until
// Bodyguard Menu > Pick model picks another.
inline constexpr uint64_t kSoldierModel = 0x3fdca8bfd9f800ae;

// Bodyguard (Task 8f2): a ped the Bodyguard Menu made; it is in the same list, so Remove Entities
// deletes it too, and an unload only lets it go.
enum class SpawnKind { Ped, Animal, Prop, Vehicle, Bodyguard };

// One entity this mod spawned.
struct SpawnedEntity {
  EntityHandle handle;
  uint64_t model = 0;
  SpawnKind kind = SpawnKind::Ped;
};

// spawn-journal.txt (spawn.rs journal): one line per append, the file opened and closed each time.
// Bounded: before an append that would take the file past max_bytes it is renamed to
// spawn-journal.old.txt (replacing an older one) and a new file is started. Thread-safe.
class SpawnJournalFile {
 public:
  static constexpr uintmax_t kMaxBytes = 64 * 1024;
  explicit SpawnJournalFile(std::filesystem::path path = {}, uintmax_t max_bytes = kMaxBytes);
  void SetPath(std::filesystem::path path);  // empty: appends do nothing
  std::filesystem::path path() const;
  void Append(std::string_view line);
  void Try(uint64_t model);  // "try <model:016x>"
  void Ok(uint64_t model);   // "ok <model:016x>"

 private:
  mutable std::mutex mutex_;
  std::filesystem::path path_;
  uintmax_t max_bytes_;
};

// The process-wide journal file. The core points it at <log dir>\spawn-journal.txt at start and
// clears it at stop.
SpawnJournalFile& SpawnJournal();
void SetSpawnJournalPath(std::filesystem::path path);

// The game side of a ped spawn. Script thread.
struct PedBackend {
  std::function<bool(uint64_t model)> valid;  // people.rs valid_ped
  // Makes the ped, then runs `setup` (ped, player ped) on its script thread (people.rs create's setup;
  // empty: none); `done` runs once (in a later Pump) with the ped, or a null handle.
  std::function<void(uint64_t model, Vector3 at, float heading, PedSetupFn setup, std::function<void(EntityHandle)> done)>
      create;
  bool complete() const { return valid && create; }
};

// The default backend: Worldsmith's natives and SpawnPed over `tasks`.
PedBackend WorldsmithPedBackend(ScriptTasks& tasks);

enum class PedSpawnResult { Started, Busy, Invalid, Unavailable };

// The spooner's state: the one-at-a-time ped spawn and the in-memory list ("journal") of every
// entity this mod spawned. Script thread.
class ObjectSpooner {
 public:
  using ClockFn = std::function<uint64_t()>;              // milliseconds, monotonic
  using NotifyFn = std::function<void(std::string_view)>;  // what the player is told / the log
  using LineFn = std::function<void(std::string_view)>;    // a spawn-journal.txt line
  // Safety net only. A spawn normally ends when its create answers (the script-task path always
  // calls `done`, within its own limits) or when the tasks generation moves (Abandon). This only
  // stops a backend that never answers from blocking spawning for good, so it lies above the
  // script-task worst case: up to kStartWaitMs to start, then up to kDonePolls owning-thread polls,
  // each of which may come up to kStartWaitMs after the one before, then a last kStartWaitMs.
  static constexpr uint32_t kTimeoutMs = ScriptTasksWorstCaseMs() + 60000;

  // `vehicles`: the spawner that deletes listed cars (null: none yet; SpawnVehicle sets the one it spawns with).
  ObjectSpooner(ScriptTasks& tasks, PedBackend backend, ClockFn now, NotifyFn notify, LineFn journal,
                VehicleSpawner* vehicles = nullptr);

  // Started: the model was valid, "try" was journaled and the create is under way; once it answers
  // "ok" is journaled and a made ped is recorded (and frozen while Freeze is on). Busy: another ped
  // is still spawning (kPedStillSpawning was sent). Invalid: kPedNotValid was sent. Unavailable: no
  // backend (kNoScriptTask was sent).
  // `setup` runs on the ped's script thread right after it is made (people.rs create's setup); `made`
  // runs once the create answered and a made ped was recorded, with the ped or a null handle (never
  // after Abandon).
  PedSpawnResult SpawnPed(uint64_t model, SpawnKind kind, Vector3 at, float heading, PedSetupFn setup = {},
                          std::function<void(EntityHandle)> made = {});
  bool busy() const;

  // Leonida: Spawn Entity Into World > Spawn Vehicle, Towing > Spawn a trailer (CHANGELOG v0.6).
  // A car for the Spooner (site Spooner or Trailer: PlaceSpawn never seats the player, whatever the Vehicle Menu's
  // Spawn Options say). No player ped: nothing is spawned (said). Otherwise `spawner` is asked for the car (one at a
  // time across the menus; it says why it refuses). Once it started, "try <key>" is journaled; when the car exists
  // "ok <key>" is journaled and {car, v.key, SpawnKind::Vehicle} is recorded (frozen while Freeze is on). A spawn the
  // spawner gives up (model timeout, no car) calls back nothing, so its "try" stays open until Abandon closes it.
  void SpawnVehicle(VehicleSpawner& spawner, const leonida_tables::VehicleModel& v, SpawnSite site);

  void Record(EntityHandle handle, uint64_t model, SpawnKind kind);
  const std::vector<SpawnedEntity>& entries() const { return list_; }

  // Remove Entities. Each runs on the next Pump of a script thread that owns PED_TASK (Worldsmith's
  // delete); entities that no longer exist are dropped from the list without a delete. A ped that
  // is still there after DELETE_PED stays listed (logged). With nothing to delete, kNothingSpawned
  // is said and nothing is queued.
  // Cars (SpawnKind::Vehicle) are kind-aware: each listed car that still exists is handed to VehicleSpawner::Delete
  // (its own VEHICLE_TASK owner) and forgotten once that says it is gone; a car that is gone already is only
  // forgotten. Delete last object takes the newest listed object, car or ped.
  // Bodyguards (Task 8f2 fix 1) belong to the Bodyguard Menu: Delete last object / Delete all objects
  // (DeleteLast / DeleteAll) and Freeze leave them alone; only Delete everything spawned
  // (DeleteEverything, Leonida's catch-all) and the Bodyguard Menu (DeleteKind / DeleteEntities) take them.
  void DeleteLast();
  void DeleteAll();
  void DeleteEverything();
  void DeleteKind(SpawnKind kind);
  // Exactly these listed entities (Bodyguards' dismiss): one listed later is not taken.
  void DeleteEntities(std::vector<EntityHandle> handles);

  // Freeze spawned objects: FREEZE_ENTITY_POSITION on every listed entity that exists, and on every
  // ped made while it is on, bodyguards excepted (they must move and fight). Off lets them go.
  void SetFreeze(bool on);
  bool freeze() const { return freeze_; }

  // Before the core unloads: nothing is deleted, the references are only let go (the list is
  // emptied) and a spawn in progress no longer counts: each create still under way is journaled
  // "abandoned <model>" (its answer, if it ever comes, is ignored). No natives: safe off the script
  // thread once the hooks are out.
  void Abandon();

 private:
  template <class Pred>
  void DeleteWhere(Pred pred, bool last_only);
  void Say(std::string_view text) const;

  void DeleteCar(EntityHandle car);

  ScriptTasks& tasks_;
  PedBackend backend_;
  ClockFn now_;
  NotifyFn notify_;
  LineFn journal_;
  VehicleSpawner* vehicles_;  // deletes listed cars
  std::vector<SpawnedEntity> list_;
  bool freeze_ = false;
  bool busy_ = false;
  uint64_t deadline_ = 0;
  uint64_t gen_ = 0;        // bumped by Abandon: a late answer from before it is not recorded
  uint64_t tasks_gen_ = 0;  // the tasks generation the spawn started under
  uint64_t spawn_id_ = 0;   // which ped spawn `busy_` belongs to
  uint64_t car_id_ = 0;     // numbers the car spawns (their own count: a car never touches `busy_`)
  struct InFlight {
    uint64_t id, model;
    bool car = false;  // SpawnVehicle's (id from car_id_), else SpawnPed's (id from spawn_id_)
  };
  std::vector<InFlight> in_flight_;  // creates journaled "try" that have not answered yet
};

// The process-wide spooner: Tasks(), Worldsmith's backend, the steady clock, the native log,
// the process-wide spawn-journal.txt and the process-wide vehicle spawner (Spawner()).
ObjectSpooner& Spooner();

// The Object Spooner Menu rows, in Leonida's order. `sp` defaults to Spooner(), `spawner` to Spawner().
// The car rows (Spawn Vehicle's 327, Spawn a trailer's 28) work only when `approved` (the user's OK for W1) and the
// script tasks are available (ScriptTasksAvailable(), read here); else each is greyed with kSpawnAwaitingApproval or
// kNoScriptTask.
void AddObjectSpoonerMenu(FeatureRegistry& reg, ObjectSpooner* sp = nullptr, VehicleSpawner* spawner = nullptr,
                          bool approved = kSpawnVehicleApproved);

}  // namespace leonida::features
