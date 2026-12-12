// SPDX-License-Identifier: GPL-3.0-or-later
#include "spawn.h"

#include <chrono>
#include <cstdio>
#include <memory>
#include <string>
#include <utility>

#include "hashes.h"
#include "invoke.h"
#include "native_queue.h"
#include "script_task.h"

namespace leonida::features {

namespace {
bool IsNullCar(EntityHandle h) { return h.lo == 0 && h.hi == 0; }

std::string HexKey(uint64_t v) {
  char buf[24];
  std::snprintf(buf, sizeof buf, "0x%016llx", static_cast<unsigned long long>(v));
  return buf;
}

// Each answer is held once and given once, whichever path (task thread or its miss) gets there.
template <class Fn, class... A>
void AnswerOnce(const std::shared_ptr<Fn>& fn, A... args) {
  if (!fn || !*fn) return;
  Fn f = std::move(*fn);
  *fn = {};
  f(args...);
}

// from Kerosene (MIT): mission entity; seat before the old car goes
// The set-up on the create task's own script thread (docs/spawn-vehicle-map.md section 2 steps 11-13).
void SetUpCar(EntityHandle car, const Placement& place) {
  Call(hash::SET_ENTITY_AS_MISSION_ENTITY, car, 1, 1);
  if (place.on_ground) Call(hash::SET_VEHICLE_ON_GROUND_PROPERLY, car, 0, 0, 0);
  if (place.seat) {
    // spawn.rs seat_driver shape: (ped, car, seat -1 as u32)
    const EntityHandle me = PlayerPed();
    if (!IsNull(me)) Call(hash::SET_PED_INTO_VEHICLE, me, car, 0xFFFFFFFFu);
  }
  if (place.engine_on) Call(hash::SET_VEHICLE_ENGINE_ON, car, 1, 1, 0);
  if (place.forward_speed > 0) Call(hash::SET_VEHICLE_FORWARD_SPEED, car, place.forward_speed, 0);
}

void CreateOnTask(ScriptTasks& tasks, const SpawnRequest& req, CarFn done) {
  const uint64_t model = req.model;
  const Placement place = req.place;
  auto answer = std::make_shared<CarFn>(std::move(done));
  tasks.Run(
      task_hash::VEHICLE_TASK, task_hash::CREATE_VEHICLE,
      // from vicehook (MIT, Ethan Aldrich): model-mode cells
      // Made when the command runs, on the thread that owns VEHICLE_TASK: the player's place is read there.
      [model, place](uint32_t token) {
        const EntityHandle me = PlayerPed();
        const Vector3 at =
            Call<Vector3>(hash::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS, me, Vector3{0, place.forward_m, place.up_m});
        const float heading = Call<float>(hash::GET_ENTITY_HEADING, me);
        return ModelVehicleCells(model, at, heading, token);
      },
      [&tasks, model, place, answer](const TaskOutcome& o) {
        if (!o.ok || IsNullCar(o.entity)) {
          if (o.ok) tasks.Log("vehicle spawn: the create task gave no car for model " + HexKey(model));
          AnswerOnce(answer, EntityHandle{});
          return;
        }
        const EntityHandle car = o.entity;
        // As SpawnPed: the car is set up on the task's thread; if that thread misses, the car is still given.
        tasks.OnThread(
            o.thread,
            [car, place, answer] {
              SetUpCar(car, place);
              AnswerOnce(answer, car);
            },
            [car, answer] { AnswerOnce(answer, car); });
      });
}

// from worldsmith by worldsmithh (spawn.rs script_delete, without its inventory unlink; people.rs owner-thread pattern)
void RemoveOnOwner(ScriptTasks& tasks, EntityHandle car, std::function<void(bool)> done) {
  auto answer = std::make_shared<std::function<void(bool)>>(std::move(done));
  tasks.OnOwner(
      task_hash::VEHICLE_TASK,
      [&tasks, car, answer] {
        // from Kerosene (MIT): mission entity before the delete
        Call(hash::SET_ENTITY_AS_MISSION_ENTITY, car, 1, 1);
        // DELETE_VEHICLE (&car): a pointer to our own two-cell copy of the handle (16 bytes, never less than the
        // game's u64 slot), which the game may clear; the caller's handle is never written.
        EntityHandle copy = car;
        static_assert(sizeof(copy) == 2 * sizeof(uint64_t));
        Call(hash::DELETE_VEHICLE, &copy);
        // The delete may only let the car go (map section 8): ask whether it is still there.
        const bool exists = Call<bool>(hash::DOES_ENTITY_EXIST, car);
        if (exists) tasks.Log("vehicle spawn: delete left the car");
        AnswerOnce(answer, !exists);
      },
      [answer] { AnswerOnce(answer, false); });
}
}  // namespace

SpawnBackend TaskSpawnBackend(ScriptTasks& tasks) {
  SpawnBackend b;
  // docs/spawn-vehicle-map.md section 2 step 1 (Kerosene spawnNow; the full 64-bit key, gta6master).
  b.valid = [](uint64_t key) {
    return Call<bool>(hash::IS_MODEL_VALID, key) && Call<bool>(hash::IS_MODEL_A_VEHICLE, key);
  };
  // Step 2 (Kerosene loadModel before the create).
  b.request = [](uint64_t key) { Call(hash::REQUEST_MODEL, key, 0); };
  b.loaded = [](uint64_t key) { return Call<bool>(hash::HAS_MODEL_LOADED, key); };
  // Step 10 (Kerosene releaseModel after the create).
  b.release = [](uint64_t key) { Call(hash::SET_MODEL_AS_NO_LONGER_NEEDED, key); };
  b.create = [&tasks](const SpawnRequest& req, CarFn done) { CreateOnTask(tasks, req, std::move(done)); };
  b.remove = [&tasks](EntityHandle car, std::function<void(bool)> done) { RemoveOnOwner(tasks, car, std::move(done)); };
  return b;
}

VehicleSpawner::VehicleSpawner(SpawnBackend backend, EnqueueFn enqueue, ClockFn now, NotifyFn notify,
                               uint32_t timeout_ms)
    : backend_(std::move(backend)),
      enqueue_(std::move(enqueue)),
      now_(std::move(now)),
      notify_(std::move(notify)),
      timeout_ms_(timeout_ms) {}

void VehicleSpawner::SetBackend(SpawnBackend b) { backend_ = std::move(b); }

SpawnResult VehicleSpawner::Spawn(const SpawnRequest& req, DoneFn done) {
  if (!backend_.complete()) {
    if (notify_) notify_(kSpawnUnavailable);
    return SpawnResult::Unavailable;
  }
  if (busy_) {
    if (notify_) notify_(kStillSpawning);
    return SpawnResult::Busy;
  }
  if (!backend_.valid(req.model)) {
    if (notify_) notify_(kModelNotVehicle);
    return SpawnResult::Invalid;
  }
  busy_ = true;
  creating_ = false;
  req_ = req;
  done_ = std::move(done);
  deadline_ = now_() + timeout_ms_;
  const uint64_t gen = ++gen_;
  // from Kerosene (MIT): stream the model first, release after the create
  backend_.request(req_.model);
  enqueue_([this, gen] { Step(gen); });
  return SpawnResult::Started;
}

void VehicleSpawner::Step(uint64_t gen) {
  if (gen != gen_ || !busy_ || creating_) return;  // abandoned, or a newer spawn owns the state
  if (!backend_.loaded(req_.model)) {
    if (now_() >= deadline_) {
      backend_.release(req_.model);
      busy_ = false;
      done_ = {};
      if (notify_) notify_(kModelDidNotLoad);
      return;
    }
    enqueue_([this, gen] { Step(gen); });  // look again on the next Pump
    return;
  }
  // from vicehook (MIT, Ethan Aldrich): never release a task before it is done (ScriptTasks)
  // The model stays held (and the spawner busy) until the task answers; the answer releases it once.
  creating_ = true;
  backend_.create(req_, [this, gen](EntityHandle car) { Answer(gen, car); });
}

void VehicleSpawner::Answer(uint64_t gen, EntityHandle car) {
  // A second answer, or one after Abandon (the car, if any, is left in the world), does nothing.
  if (gen != gen_ || !busy_ || !creating_) return;
  backend_.release(req_.model);
  busy_ = false;
  creating_ = false;
  DoneFn done = std::move(done_);
  done_ = {};
  if (IsNullCar(car)) {
    if (notify_) notify_(kCarNotMade);
    return;
  }
  last_ = car;
  if (done) done(car);
}

void VehicleSpawner::Delete(EntityHandle car, GoneFn done) {
  if (!backend_.complete() || IsNullCar(car)) {
    if (done) done(false);
    return;
  }
  backend_.remove(car, [this, car, done = std::move(done)](bool gone) {
    if (gone) Forget(car);
    if (done) done(gone);
  });
}

void VehicleSpawner::Forget(EntityHandle car) {
  if (last_ == car) last_ = {};
}

void VehicleSpawner::Abandon(bool release_model) {
  ++gen_;
  if (busy_) {
    if (release_model) backend_.release(req_.model);  // held while loading and while the create task runs
    busy_ = false;
    creating_ = false;
  }
  done_ = {};
  last_ = {};
}

VehicleSpawner& Spawner() {
  static VehicleSpawner s(
      SpawnBackend{}, [](std::function<void()> job) { leonida::Enqueue(std::move(job)); },
      [] {
        return uint64_t(std::chrono::duration_cast<std::chrono::milliseconds>(
                            std::chrono::steady_clock::now().time_since_epoch())
                            .count());
      },
      [](std::string_view text) { NativeLog(std::string("vehicle spawn: ") + std::string(text)); });
  return s;
}

}  // namespace leonida::features
