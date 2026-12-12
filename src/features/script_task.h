// SPDX-License-Identifier: GPL-3.0-or-later
// Task 8s: game script tasks, ported from Worldsmith's scriptspawn.rs (worldsmith by worldsmithh,
// GPL-3.0-or-later; reference/worldsmith-src/core/src/scriptspawn.rs). Worldsmith creates peds and
// vehicles and gives weapons on this build by running a "create" command native as a game script
// task:
//   1. on a script thread whose program owns the task type (a type token is found in the program's
//      type table), call the command native with the token in its last cell; it returns the task;
//   2. hold the task with PIN (holder, task);
//   3. on every later tick of the SAME script thread, look the task up through the holder and read
//      its status; at status 5 release it with UNPIN and read the error and the result (an entity
//      handle).
// PIN and UNPIN are the only game functions called directly; they are found by signature
// (addresses.h task_pin / task_unpin), never by address. Everything else is the structure layout
// below, valid for build 1.0.2.1 only (the build gate keeps it there).
//
// Threads: everything here runs on the script thread, inside Pump. A task never blocks a tick: each
// step is a queued job that runs once per Pump and queues itself again until it is done.
#pragma once
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "natives.h"

namespace leonida::features {

// Structure layout from scriptspawn.rs (line numbers in brackets).
namespace task_layout {
inline constexpr int kTlsSlots = 64;                 // gs:[0x58] slots searched for the block [23]
inline constexpr uint64_t kBlockProgramCtx = 0x1478;  // block -> script context [25, 30]
inline constexpr uint64_t kCtxProgramFn = 0x20;       // context vtable slot: program() [31]
inline constexpr uint64_t kProgramTypeCount = 0x144;  // u32 [42]
inline constexpr uint64_t kProgramTypeTable = 0x148;  // u64 [42]
inline constexpr uint64_t kTypeRangeSize = 24;        // {module, _, first u32 @16, end u32 @20} [44]
inline constexpr uint64_t kTypeRangeFirst = 16;
inline constexpr uint64_t kTypeRangeEnd = 20;
inline constexpr uint32_t kMaxTypeRanges = 64;        // count.min(64) [43]
inline constexpr uint64_t kModuleRecords = 0x30;      // module -> records [45]
inline constexpr uint64_t kRecordSize = 136;          // [47]
inline constexpr uint64_t kRecordHash = 0x10;         // u64 type hash [48]
inline constexpr uint64_t kBlockTaskCtx = 0x1470;     // block -> task context [62]
inline constexpr uint64_t kTaskSlots = 0x1610;        // u64 slot table [63]
inline constexpr uint64_t kTaskSlotStride = 0x161c;   // u32 stride [63]
inline constexpr uint64_t kTaskPtrMask = 0x00ff'ffff'ffff'ffff;  // [64]
inline constexpr size_t kTaskBytes = 0x40;            // bytes read from the task [153]
inline constexpr size_t kTaskStatus = 0x12;           // u8; 5 = done [155]
inline constexpr uint8_t kTaskDone = 5;
inline constexpr size_t kTaskError = 0x20;            // u64; 0 = ok [161]
inline constexpr size_t kTaskResult = 0x28;           // 16-byte entity handle [162]
}  // namespace task_layout

// Native and type hashes (scriptspawn.rs, people.rs, scriptthread.rs; line numbers in brackets).
namespace task_hash {
inline constexpr uint64_t GET_ID_OF_THIS_THREAD = 0x9410969FAAADA3CB;  // () -> u32 [scriptthread.rs:23]
inline constexpr uint64_t VEHICLE_TASK = 0xB160382E3F59FF92;           // type [scriptspawn.rs:11]
inline constexpr uint64_t CREATE_VEHICLE = 0xE964952958DEF7B3;         // 14 cells [scriptspawn.rs:12, 107-122]
inline constexpr uint64_t PED_TASK = 0x50C400F33D4A0D55;               // type [people.rs:12]
inline constexpr uint64_t CREATE_PED = 0xC3A8018F37C83A00;             // 13 cells [people.rs:11, 206-208]
inline constexpr uint64_t INT_TASK = 0x8DD851918FCDCCA4;               // type [people.rs:13]
inline constexpr uint64_t GIVE_WEAPON = 0xF6B90B9A3B4F8493;            // 10 cells [people.rs:14, 663-667]
inline constexpr uint64_t FREEZE_WAITING_ON_COLLISION = 0x09FD360B8BF34B0C;  // (ped, 1) [people.rs:20, 216]
inline constexpr uint64_t OUTFIT_TASK = 0xFB5F29C7C0D2C90F;            // type [character.rs:247]
inline constexpr uint64_t REQUEST_OUTFIT_FROM_PED = 0x0D705C30D6E46F42;  // 5 cells [outfit.rs:15, 247; argc 5]
}  // namespace task_hash

// The game side: memory reads that cannot fault, and the two game functions. Set by the core at
// start (before the menu is built), cleared at stop; tests set a fake.
struct TaskEnv {
  std::function<bool(uint64_t addr, void* dst, size_t n)> read;  // false on an unreadable address
  std::function<uint64_t()> tls;                                // gs:[0x58] of this thread
  std::function<uint64_t(uint64_t fn, uint64_t arg)> call;      // calls the game function fn(arg)
  std::function<void(uint64_t* holder, uint64_t task)> pin;     // PIN
  std::function<void(uint64_t* holder)> unpin;                  // UNPIN
  uint64_t image_lo = 0, image_hi = 0;                          // the mapped game image [lo, hi)
  bool complete() const { return read && tls && call && pin && unpin && image_lo < image_hi; }
};

void SetTaskEnv(TaskEnv env);
// Moves on every SetTaskEnv: work started under an older environment (a core that stopped) can tell.
uint64_t TaskEnvGeneration();
// True when the core supplied a complete environment (both signatures resolved and sane): the rows
// that need script tasks are enabled only then. Read when the menus are built.
bool ScriptTasksAvailable();

// The reason a row that needs a script task is unavailable when the environment is missing.
inline constexpr std::string_view kNoScriptTask =
    "Worldsmith runs this as a game script task, held with the game's PIN / UNPIN functions; their signatures did "
    "not resolve (or failed the start check) on this game image";

// The first bytes both PIN and UNPIN start with (push r15, r14, r12, rsi, rdi, rbx; sub rsp): the
// cheap start-up check that a resolved entry is still an unpatched function entry.
bool LooksLikeTaskFunctionEntry(const uint8_t* bytes, size_t n);

// The start check on the resolved PIN and UNPIN (build 1.0.2.1, read from the code; see
// docs/worldsmith-architecture.md 7a). Both call the same helper with `mov edx, 2` just before the
// call (PIN +0x60 / +0x65, UNPIN +0x1e / +0x23), and UNPIN calls the native lock enter at +0x78.
namespace task_check {
inline constexpr size_t kBytes = 0x80;            // bytes read from each function's entry
inline constexpr size_t kPinHelperCall = 0x65;    // E8 rel32 after BA 02 00 00 00
inline constexpr size_t kUnpinHelperCall = 0x23;  // E8 rel32 after BA 02 00 00 00
inline constexpr size_t kUnpinLockCall = 0x78;    // E8 rel32 -> native_lock_enter
}  // namespace task_check

// The target RVA of the `call rel32` (E8) at `off` of a function whose first bytes are `fn` and
// whose RVA is `rva`; nullopt if there is no E8 there.
std::optional<uint64_t> CallTarget(const uint8_t* fn, size_t n, uint64_t rva, size_t off);

// "" when the PIN and UNPIN entries pass the whole start check: both look like the function entries
// the signatures matched, PIN's and UNPIN's helper calls (each right after `mov edx, 2`) land on the
// same function, and UNPIN's call at +0x78 lands on the already resolved native lock enter. Else the
// reason (script tasks then stay unavailable). `pin` / `unpin` are the first task_check::kBytes bytes.
std::string CheckTaskFunctions(const uint8_t* pin, size_t pin_n, uint64_t pin_rva, const uint8_t* unpin,
                               size_t unpin_n, uint64_t unpin_rva, std::optional<uint64_t> native_lock_enter_rva);

// Ports of scriptspawn.rs block / program / find / resolve over an environment. 0 / nullopt when
// anything on the way is unreadable or out of range.
uint64_t TaskBlock(const TaskEnv& env);
uint64_t TaskProgram(const TaskEnv& env);
uint32_t TaskTypeToken(const TaskEnv& env, uint64_t type_hash);  // 0: this thread does not own the type
uint64_t TaskTypeRecord(const TaskEnv& env, uint64_t type_hash);  // the record address TaskTypeToken finds; 0 none (scriptspawn.rs:57-60)
uint64_t TaskObject(const TaskEnv& env, uint32_t handle);
// Script thread: TaskTypeRecord over the process environment (SetTaskEnv); 0 when it is not complete.
uint64_t OwnedTypeRecord(uint64_t type_hash);
// The process environment's fault-safe read (TaskEnv::read); false without one or on an unreadable address.
bool OwnedRead(uint64_t addr, void* dst, size_t n);

// The outcome of one task.
struct TaskOutcome {
  bool ok = false;          // done with no error
  EntityHandle entity;      // the task's result (the new ped / car; for GIVE_WEAPON, its own result)
  uint32_t thread = 0;      // the script thread that ran it (later steps on the entity run there)
  std::string error;        // why it failed ("" when ok)
};

class ScriptTasks {
 public:
  using EnqueueFn = std::function<void(std::function<void()>)>;
  using ClockFn = std::function<uint64_t()>;              // milliseconds, monotonic
  using LogFn = std::function<void(std::string_view)>;
  using CellsFn = std::function<std::vector<uint64_t>(uint32_t token)>;
  using DoneFn = std::function<void(const TaskOutcome&)>;
  static constexpr uint32_t kStartWaitMs = 5000;  // call_in(0, want, 5 s) [scriptspawn.rs:127]
  // Worldsmith gives up on a held task after 300 polls (`for _ in 0..300`, a 16 ms nap between
  // them) [scriptspawn.rs:150-174]. Counted here as Pumps of the OWNING thread (where each poll
  // reads the task), not as wall-clock time. Each of Worldsmith's polls is a call_in with a 5 s wait;
  // here, if the owning thread does not tick for kStartWaitMs the wait ends at once (Worldsmith
  // would retry up to 300 such waits).
  static constexpr int kDonePolls = 300;
  // A held task that is not done when the wait ends (above) still fails for the caller as before, but it is not
  // leaked as in Worldsmith: it is kept, and on later Pumps of its own script thread it is checked again and
  // released with UNPIN once it is done (Task 10a I-2: every leaked pin uses up PIN's free list, and PIN on an
  // empty list runs into int3). At most this many held tasks are checked per Pump.
  static constexpr size_t kLateChecksPerPump = 4;

  ScriptTasks(EnqueueFn enqueue, ClockFn now, LogFn log);

  // Script thread. Runs scriptspawn.rs run_task: `done` runs exactly once (inside a later Pump),
  // unless Abandon comes first. The environment is read when each step runs.
  void Run(uint64_t type, uint64_t command, CellsFn cells, DoneFn done);
  // Script thread. Runs fn on the given script thread (call_in(thread, ...)): the first Pump on
  // that thread within kStartWaitMs; otherwise fn is dropped, the miss is logged and `missed` runs.
  void OnThread(uint32_t thread, std::function<void()> fn, std::function<void()> missed = {});
  // Script thread. Runs fn on the first Pump whose script thread owns the task type `type`
  // (call_in(0, has_..._task, 5 s)); after kStartWaitMs, or with no environment, fn is dropped, the
  // miss is logged and `missed` runs.
  void OnOwner(uint64_t type, std::function<void()> fn, std::function<void()> missed = {});
  // Before the core unloads (no Pump can run): every step still queued does nothing, and every task still held
  // (in flight or kept for a late release) is dropped without UNPIN (UNPIN may only run on the task's own script
  // thread); how many is logged. Makes no game call. At unload, Drain runs first (ResetJob) so this drops nothing.
  void Abandon();
  // Script thread, at unload (features.cpp ResetJob), before Abandon (final review I1): every step still queued does
  // nothing (no new PIN, no `done`; a Run while draining is dropped), and every task still held with PIN, in flight or
  // kept late, is checked on later Pumps of its OWN script thread and released there with UNPIN once the game is done
  // with it, as a normal finish does. `finish(left)` runs once, on a script thread: at once when nothing is held
  // (left 0), on the Pump that releases the last one (left 0), or on the first Pump at or after `deadline_ms` (this
  // clock), with left = the handles still held, which is logged. Never calls the game off a script thread.
  void Drain(uint64_t deadline_ms, std::function<void(size_t left)> finish);
  // Tasks holding a PIN: in flight (started, not yet released) plus kept for a late release.
  size_t Held() const { return held_.size() + late_.size(); }
  // Moves on every Abandon and Drain: a caller that keeps its own state across tasks (Give all weapons, the ped
  // spawner) compares it to know its queued steps were dropped.
  uint64_t Generation() const { return gen_; }
  // Script thread. Runs fn in the first Pump at least `ms` after now (Worldsmith's nap between steps).
  void After(uint32_t ms, std::function<void()> fn);
  void Log(std::string_view text) const;
  // Held tasks kept for a late release (see kLateChecksPerPump).
  size_t LateHeld() const { return late_.size(); }

 private:
  struct Job;
  struct Late {
    uint64_t holder[4] = {};
    uint32_t thread = 0;
    uint64_t command = 0;
  };
  void Start(std::shared_ptr<Job> job);
  void Poll(std::shared_ptr<Job> job);
  void Keep(const Job& job);
  void Sweep(uint64_t gen);
  void CheckLate();              // one bounded pass over late_ on this Pump's thread (Sweep, Drain)
  void Unhold(const Job& job);   // job leaves held_

  EnqueueFn enqueue_;
  ClockFn now_;
  LogFn log_;
  uint64_t gen_ = 0;
  std::deque<Late> late_;  // script thread only (and Abandon, when no Pump runs)
  bool sweeping_ = false;  // a Sweep is queued
  std::vector<std::shared_ptr<Job>> held_;  // PINned by Start, not yet released by Poll nor moved to late_
  bool draining_ = false;  // Drain ran and Abandon has not: Run starts nothing
};

// The longest a Run can take before its `done` runs (wall clock): up to kStartWaitMs to start, then
// up to kDonePolls owning-thread polls each up to kStartWaitMs after the one before, then a last
// kStartWaitMs of silence. About 25 minutes; in practice a task answers within a few frames.
constexpr uint32_t ScriptTasksWorstCaseMs() {
  return ScriptTasks::kStartWaitMs * (uint32_t(ScriptTasks::kDonePolls) + 2);
}

// The process-wide tasks: the native queue, the steady clock, the native log.
ScriptTasks& Tasks();

// Calls a native with raw 8-byte cells through the features invoker. nullopt if refused.
std::optional<uint64_t> CallCells(uint64_t hash, const std::vector<uint64_t>& cells);

// scriptspawn.rs vehicle(key, pos, heading): CREATE_VEHICLE's 14 cells. `key` is cell 0 exactly as
// Worldsmith passes it; with cell 8 as Worldsmith sets it the game looks `key` up as a vehicle
// definition hash (not a model hash), see docs/worldsmith-architecture.md "Spawn and give".
// Definition-key mode (+0x46 == 1), kept for garage records; model spawns use ModelVehicleCells.
std::vector<uint64_t> VehicleCells(uint64_t key, Vector3 at, float heading, uint32_t token);
// from vicehook (MIT, Ethan Aldrich): spawn.cpp spawnVehicle, docs/SPAWNING.md 1 and test 6 (the game's own
// initializer, after ScriptHook VI's notes). Model mode: +0x46 and +0x47 both 0, so cell 0 is a 64-bit model key.
// Our own memory, passed by value as cells; no game memory is written.
struct VehicleCreateBlock {
  uint64_t model = 0;               // +0x00
  uint64_t per_model = 0;           // +0x08 (0 works; a kit hash never finishes, Kerosene NOTES 2026-12-06)
  uint64_t zero10 = 0;              // +0x10
  int32_t zero18 = 0;               // +0x18
  int32_t minus1 = -1;              // +0x1C
  float pos[4] = {};                // +0x20 x, y, z, pad
  float heading = 0;                // +0x30 radians
  uint32_t zero34 = 0;              // +0x34
  uint8_t flags[0x18] = {0, 1, 1};  // +0x38..+0x4F: +0x39 = 1, +0x3A = 1; +0x46 / +0x47 = 0 (model mode)
  float zero50 = 0;                 // +0x50
  float minus1f = -1.0f;            // +0x54
  uint64_t zero58 = 0;              // +0x58
};
static_assert(sizeof(VehicleCreateBlock) == 96);
// CREATE_VEHICLE's 14 cells in model mode: the block (12 cells), cancel 0, the type token.
std::vector<uint64_t> ModelVehicleCells(uint64_t model, Vector3 at, float heading, uint32_t token);
// people.rs create: CREATE_PED's 13 cells.
std::vector<uint64_t> PedCells(uint64_t model, Vector3 at, float heading, uint32_t token);
// people.rs give_one: GIVE_WEAPON's 10 cells.
std::vector<uint64_t> GiveWeaponCells(EntityHandle ped, uint32_t weapon, uint32_t preset, uint64_t last,
                                      uint32_t token);

// people.rs create (Task 8d's ped spawn): CREATE_PED as a PED_TASK task, then on the same script
// thread FREEZE_WAITING_ON_COLLISION (ped, 1) and `setup` (ped, player ped); `done` gets the ped (a
// null handle if none was made). Script thread.
using PedSetupFn = std::function<void(EntityHandle ped, EntityHandle me)>;
void SpawnPed(ScriptTasks& tasks, uint64_t model, Vector3 at, float heading, PedSetupFn setup,
              std::function<void(EntityHandle)> done);

// scriptspawn.rs vehicle(key, pos, heading): CREATE_VEHICLE as a VEHICLE_TASK task; `done` gets the
// car (a null handle if none). `key` is a vehicle definition key (see VehicleCells), which no menu
// row has yet: no row calls this. Script thread.
void SpawnVehicleByKey(ScriptTasks& tasks, uint64_t key, Vector3 at, float heading,
                       std::function<void(EntityHandle)> done);

// The props reason for Task 8d: Worldsmith places props only through its direct object factory
// (spawn.rs spawn_model: model-info tables, streaming store addresses, the object constructor,
// world and physics add, all at fixed offsets, run on the game thread), not through a script task.
inline constexpr std::string_view kPropSpawnUnavailable =
    "Worldsmith creates props only through the game's object factory and model streaming at fixed addresses (about "
    "ten functions and globals, run on the game thread, not the script thread); no script task or native for it is "
    "identified on this build";

}  // namespace leonida::features
