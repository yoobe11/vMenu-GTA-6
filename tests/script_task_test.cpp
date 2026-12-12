// SPDX-License-Identifier: GPL-3.0-or-later
// Task 8s: the script-task port (scriptspawn.rs) over a fake game.
#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <bit>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <optional>
#include <functional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "fake_task_env.h"
#include "features.h"
#include "invoke.h"
#include "joaat.h"
#include "hashes.h"
#include "registry.h"
#include "native_queue.h"
#include "script_task.h"
#include "spawn.h"
#include "weapon.h"

using namespace leonida;
using namespace leonida::features;
using leonida::testing::FakeTaskGame;

namespace {

struct Call {
  uint64_t hash;
  std::vector<uint64_t> slots;
  bool operator==(const Call&) const = default;
};

struct NativeFake {
  std::vector<Call> calls;
  uint32_t thread = 3;
  uint64_t task = FakeTaskGame::kTask;
  EntityHandle me{0x11, 0x22};
  std::vector<uint32_t> owned;   // HAS_PED_GOT_WEAPON says yes to these; GIVE_WEAPON adds to it
  const uint64_t* clock = nullptr;
  std::vector<uint64_t> at;      // the clock at each call
  // Spawn Vehicle (Task 6): what the spawn natives answer.
  Vector3 offset{10, 20, 30};    // GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS
  float heading = 1.0f;          // GET_ENTITY_HEADING
  bool exists = false;           // DOES_ENTITY_EXIST
  bool model_ok = true;          // IS_MODEL_VALID, IS_MODEL_A_VEHICLE, HAS_MODEL_LOADED
  std::vector<EntityHandle> deleted;  // what DELETE_VEHICLE's one slot pointed at, read during the call
  int outside_pump = 0;               // calls made outside a real Pump (off the script thread)
};
NativeFake* g_n = nullptr;

bool Invoker(uint64_t hash, NativeArgs& args, uint64_t (&ret)[detail::kRetSlots]) noexcept {
  g_n->calls.push_back({hash, std::vector<uint64_t>(args.slots(), args.slots() + args.count())});
  if (!InScriptPump()) ++g_n->outside_pump;
  g_n->at.push_back(g_n->clock ? *g_n->clock : 0);
  if (hash == task_hash::GIVE_WEAPON) g_n->owned.push_back(uint32_t(args.slots()[4]));
  if (hash == hash::HAS_PED_GOT_WEAPON) {
    const auto w = uint32_t(args.slots()[2]);
    ret[0] = std::find(g_n->owned.begin(), g_n->owned.end(), w) != g_n->owned.end();
  } else if (hash == hash::GET_PED_AMMO_TYPE_FROM_WEAPON) {
    ret[0] = 0xA770;
  } else if (hash == hash::GET_MAX_AMMO) {
    *reinterpret_cast<int32_t*>(args.slots()[2]) = 250;
  } else if (hash == task_hash::GET_ID_OF_THIS_THREAD) {
    ret[0] = g_n->thread;
  } else if (hash == task_hash::GIVE_WEAPON || hash == task_hash::CREATE_PED || hash == task_hash::CREATE_VEHICLE) {
    ret[0] = g_n->task;
  } else if (hash == kPlayerPedId) {
    ret[0] = g_n->me.lo;
    ret[1] = g_n->me.hi;
  } else if (hash == hash::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS) {
    ret[0] = uint64_t{std::bit_cast<uint32_t>(g_n->offset.x)} | uint64_t{std::bit_cast<uint32_t>(g_n->offset.y)} << 32;
    ret[1] = std::bit_cast<uint32_t>(g_n->offset.z);
  } else if (hash == hash::GET_ENTITY_HEADING) {
    ret[0] = std::bit_cast<uint32_t>(g_n->heading);
  } else if (hash == hash::DOES_ENTITY_EXIST) {
    ret[0] = g_n->exists;
  } else if (hash == hash::IS_MODEL_VALID || hash == hash::IS_MODEL_A_VEHICLE || hash == hash::HAS_MODEL_LOADED) {
    ret[0] = g_n->model_ok;
  } else if (hash == hash::DELETE_VEHICLE && args.count() == 1) {
    const auto* h = reinterpret_cast<const uint64_t*>(args.slots()[0]);
    g_n->deleted.push_back({h[0], h[1]});
  }
  return true;
}

struct Rig {
  FakeTaskGame game{task_hash::INT_TASK};
  NativeFake n;
  std::vector<std::function<void()>> jobs;
  uint64_t now = 1000;
  std::vector<std::string> log;
  ScriptTasks tasks{[this](std::function<void()> j) { jobs.push_back(std::move(j)); }, [this] { return now; },
                    [this](std::string_view s) { log.emplace_back(s); }};
  std::vector<TaskOutcome> done;
  Rig() {
    g_n = &n;
    SetInvoker(&Invoker);
    SetTaskEnv(game.Env());
  }
  ~Rig() {
    SetTaskEnv({});
    SetInvoker(nullptr);
    g_n = nullptr;
  }
  void Pump() {
    auto run = std::move(jobs);
    jobs.clear();
    for (auto& j : run) j();
  }
  void Give() {
    tasks.Run(task_hash::INT_TASK, task_hash::GIVE_WEAPON,
              [](uint32_t token) { return std::vector<uint64_t>{0xAA, 0xBB, uint64_t(token)}; },
              [this](const TaskOutcome& o) { done.push_back(o); });
  }
  int Count(uint64_t hash) const {
    int k = 0;
    for (const auto& c : n.calls) k += c.hash == hash;
    return k;
  }
};

}  // namespace

TEST(ScriptTask, FunctionEntryCheckAcceptsPinAndUnpinPrologues) {
  const uint8_t pin[] = {0x41, 0x57, 0x41, 0x56, 0x41, 0x54, 0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x38};
  const uint8_t unpin[] = {0x41, 0x57, 0x41, 0x56, 0x41, 0x54, 0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x28};
  const uint8_t jumped[] = {0xE9, 0x00, 0x10, 0x00, 0x00, 0x54, 0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x38};
  EXPECT_TRUE(LooksLikeTaskFunctionEntry(pin, sizeof pin));
  EXPECT_TRUE(LooksLikeTaskFunctionEntry(unpin, sizeof unpin));
  EXPECT_FALSE(LooksLikeTaskFunctionEntry(jumped, sizeof jumped));
  EXPECT_FALSE(LooksLikeTaskFunctionEntry(pin, 5));
}

TEST(ScriptTask, AvailableOnlyWithACompleteEnvironment) {
  SetTaskEnv({});
  EXPECT_FALSE(ScriptTasksAvailable());
  FakeTaskGame g(task_hash::INT_TASK);
  TaskEnv e = g.Env();
  e.unpin = {};
  SetTaskEnv(e);
  EXPECT_FALSE(ScriptTasksAvailable());
  SetTaskEnv(g.Env());
  EXPECT_TRUE(ScriptTasksAvailable());
  SetTaskEnv({});
}

TEST(ScriptTask, BlockIsTheTlsSlotWhoseContextVtableIsInTheImage) {
  FakeTaskGame g(task_hash::INT_TASK);
  const TaskEnv e = g.Env();
  EXPECT_EQ(TaskBlock(e), FakeTaskGame::kBlock);
  EXPECT_EQ(TaskProgram(e), FakeTaskGame::kProgram);
  g.P64(FakeTaskGame::kCtx, 0x1000);  // vtable outside the game image: not a script context
  EXPECT_EQ(TaskBlock(e), 0u);
  EXPECT_EQ(TaskProgram(e), 0u);
}

TEST(ScriptTask, ProgramFunctionOutsideTheImageIsNotCalled) {
  FakeTaskGame g(task_hash::INT_TASK);
  TaskEnv e = g.Env();
  int calls = 0;
  e.call = [&](uint64_t, uint64_t) -> uint64_t { ++calls; return 0; };
  g.P64(FakeTaskGame::kVtable + task_layout::kCtxProgramFn, 0x7000);
  EXPECT_EQ(TaskProgram(e), 0u);
  EXPECT_EQ(calls, 0);
}

TEST(ScriptTask, TypeTokenIsTheRecordIndexHoldingTheTypeHash) {
  FakeTaskGame g(task_hash::INT_TASK);
  const TaskEnv e = g.Env();
  EXPECT_EQ(TaskTypeToken(e, task_hash::INT_TASK), FakeTaskGame::kToken);
  EXPECT_EQ(TaskTypeToken(e, 0x1111), 10u);  // range 0, first record
  EXPECT_EQ(TaskTypeToken(e, task_hash::PED_TASK), 0u);
  g.mem.erase(FakeTaskGame::kTls + 16);  // the TLS slot is unreadable: nothing found, no fault
  EXPECT_EQ(TaskTypeToken(e, task_hash::INT_TASK), 0u);
}

// ws2 Task 7: the record address the token walk stops at (scriptspawn.rs:57-60 type_record).
TEST(ScriptTask, TypeRecordIsTheRecordHoldingTheTypeHash) {
  FakeTaskGame g{0xB73A81DDDB2C9477};
  const TaskEnv e = g.Env();
  EXPECT_EQ(TaskTypeRecord(e, 0xB73A81DDDB2C9477), FakeTaskGame::kRecords + 1 * task_layout::kRecordSize);
  EXPECT_EQ(TaskTypeRecord(e, 0xB73A81DDDB2C9477), 0x70088u);
  EXPECT_EQ(TaskTypeRecord(e, 0x1111), FakeTaskGame::kRecords + 0x8000);  // range 0, first record
  EXPECT_EQ(TaskTypeRecord(e, task_hash::PED_TASK), 0u);
  EXPECT_EQ(TaskTypeToken(e, 0xB73A81DDDB2C9477), FakeTaskGame::kToken);  // the token walk is unchanged
  SetTaskEnv(g.Env());
  EXPECT_EQ(OwnedTypeRecord(0xB73A81DDDB2C9477), 0x70088u);
  SetTaskEnv({});
  EXPECT_EQ(OwnedTypeRecord(0xB73A81DDDB2C9477), 0u);  // no environment: none
}

TEST(ScriptTask, TaskObjectMasksTheTagByte) {
  FakeTaskGame g(task_hash::INT_TASK);
  EXPECT_EQ(TaskObject(g.Env(), FakeTaskGame::kHandle), FakeTaskGame::kTaskObj);
}

TEST(ScriptTask, RunCallsTheCommandPinsPollsAndUnpinsOnTheSameThread) {
  Rig r;
  r.Give();
  EXPECT_EQ(r.Count(task_hash::GIVE_WEAPON), 0);  // nothing runs before a Pump
  r.Pump();
  ASSERT_EQ(r.Count(task_hash::GIVE_WEAPON), 1);
  for (const auto& c : r.n.calls)
    if (c.hash == task_hash::GIVE_WEAPON) EXPECT_EQ(c.slots, (std::vector<uint64_t>{0xAA, 0xBB, FakeTaskGame::kToken}));
  EXPECT_EQ(r.game.pinned, std::vector<uint64_t>{FakeTaskGame::kTask});
  r.Pump();  // not done yet (status 0)
  r.Pump();
  EXPECT_TRUE(r.done.empty());
  EXPECT_EQ(r.game.unpins, 0);
  r.game.Finish(0, {0x77, 0x88});
  r.n.thread = 4;  // another script thread pumps: it does not look at our task
  r.Pump();
  EXPECT_TRUE(r.done.empty());
  EXPECT_EQ(r.game.unpins, 0);
  r.n.thread = 3;
  r.Pump();
  ASSERT_EQ(r.done.size(), 1u);
  EXPECT_TRUE(r.done[0].ok);
  EXPECT_EQ(r.done[0].entity, (EntityHandle{0x77, 0x88}));
  EXPECT_EQ(r.done[0].thread, 3u);
  EXPECT_EQ(r.game.unpins, 1);
  EXPECT_TRUE(r.jobs.empty());
}

TEST(ScriptTask, WaitsForAThreadThatOwnsTheType) {
  Rig r;
  r.game.SetOwned(0x9999);  // this script program has no INT_TASK
  r.Give();
  r.Pump();
  r.Pump();
  EXPECT_EQ(r.Count(task_hash::GIVE_WEAPON), 0);
  EXPECT_TRUE(r.game.pinned.empty());
  r.game.SetOwned(task_hash::INT_TASK);
  r.Pump();
  EXPECT_EQ(r.Count(task_hash::GIVE_WEAPON), 1);
}

TEST(ScriptTask, NoOwningThreadInTimeFailsOnce) {
  Rig r;
  r.game.SetOwned(0x9999);
  r.Give();
  r.Pump();
  r.now += ScriptTasks::kStartWaitMs;
  r.Pump();
  ASSERT_EQ(r.done.size(), 1u);
  EXPECT_FALSE(r.done[0].ok);
  EXPECT_FALSE(r.done[0].error.empty());
  EXPECT_TRUE(r.jobs.empty());
}

TEST(ScriptTask, NotDoneAfter300PollsOnTheOwningThreadFailsWithoutUnpinning) {
  Rig r;
  r.Give();
  r.Pump();  // started and held on thread 3
  for (int i = 0; i < 10; ++i) {  // wall-clock time alone does not end the wait (Worldsmith counts polls)
    r.now += 1000;
    r.Pump();
  }
  EXPECT_TRUE(r.done.empty());
  r.n.thread = 4;  // polls on other script threads do not count
  for (int i = 0; i < 400; ++i) r.Pump();
  EXPECT_TRUE(r.done.empty());
  r.n.thread = 3;
  for (int i = 10; i < ScriptTasks::kDonePolls - 1; ++i) r.Pump();
  EXPECT_TRUE(r.done.empty());
  r.Pump();  // poll 300
  ASSERT_EQ(r.done.size(), 1u);
  EXPECT_FALSE(r.done[0].ok);
  EXPECT_EQ(r.game.unpins, 0);  // the task is not done: it cannot be released yet
  EXPECT_FALSE(r.log.empty());
  EXPECT_EQ(r.tasks.LateHeld(), 1u);  // kept, not leaked (Task 10a I-2)
}

namespace {
// The script thread each UNPIN ran on.
struct UnpinThreads {
  std::vector<uint32_t> on;
  explicit UnpinThreads(Rig& r) {
    TaskEnv e = r.game.Env();
    e.unpin = [this, &r](uint64_t*) {
      on.push_back(r.n.thread);
      ++r.game.unpins;
    };
    SetTaskEnv(std::move(e));
  }
};

void TimeOut(Rig& r) {
  r.Give();
  r.Pump();  // started and held on thread 3
  for (int i = 0; i < ScriptTasks::kDonePolls; ++i) r.Pump();
}
}  // namespace

// Task 10a I-2: a task that finishes after the wait is still released, once, on its own thread, so a slow
// task never leaks a pin (leaked pins end in PIN's int3, docs/worldsmith-architecture.md 7a).
TEST(ScriptTask, ATaskThatFinishesAfterTheWaitIsReleasedOnceOnItsThread) {
  Rig r;
  UnpinThreads u(r);
  TimeOut(r);
  ASSERT_EQ(r.done.size(), 1u);
  EXPECT_FALSE(r.done[0].ok);  // what the caller sees is unchanged: the request failed
  for (int i = 0; i < 50; ++i) r.Pump();  // still not done: nothing released
  EXPECT_EQ(r.game.unpins, 0);
  r.game.Finish(0, {0x77, 0x88});
  r.n.thread = 4;  // another script thread pumps: it must not release our task
  r.Pump();
  EXPECT_EQ(r.game.unpins, 0);
  r.n.thread = 3;
  r.Pump();
  EXPECT_EQ(u.on, std::vector<uint32_t>{3});
  EXPECT_EQ(r.done.size(), 1u);  // done ran once, at the timeout
  EXPECT_EQ(r.tasks.LateHeld(), 0u);
  EXPECT_TRUE(r.jobs.empty());  // nothing left polling
  for (int i = 0; i < 5; ++i) r.Pump();
  EXPECT_EQ(r.game.unpins, 1);
}

TEST(ScriptTask, OwningThreadSilentForTheCallWaitFailsAndReleasesTheTaskWhenItReturns) {
  Rig r;
  UnpinThreads u(r);
  r.Give();
  r.Pump();
  r.n.thread = 4;
  r.Pump();
  EXPECT_TRUE(r.done.empty());
  r.now += ScriptTasks::kStartWaitMs;  // Worldsmith's call_in wait: the thread did not tick in 5 s
  r.Pump();
  ASSERT_EQ(r.done.size(), 1u);
  EXPECT_FALSE(r.done[0].ok);
  EXPECT_EQ(r.game.unpins, 0);
  r.game.Finish(0, {1, 2});
  r.Pump();  // still thread 4
  EXPECT_EQ(r.game.unpins, 0);
  r.n.thread = 3;
  r.Pump();
  EXPECT_EQ(u.on, std::vector<uint32_t>{3});
  EXPECT_TRUE(r.jobs.empty());
}

TEST(ScriptTask, AHeldTaskStillPendingAtUnloadIsDroppedWithoutUnpin) {
  Rig r;
  TimeOut(r);
  ASSERT_EQ(r.tasks.LateHeld(), 1u);
  r.tasks.Abandon();  // ForgetScriptWork at CoreStop: no Pump can run, nothing may call the game
  EXPECT_EQ(r.tasks.LateHeld(), 0u);
  r.game.Finish(0, {1, 2});
  r.Pump();  // a step queued before the unload does nothing
  EXPECT_EQ(r.game.unpins, 0);
  EXPECT_TRUE(r.jobs.empty());
}

TEST(ScriptTask, HeldTasksAreDroppedWhenScriptTasksGoAway) {
  Rig r;
  TimeOut(r);
  SetTaskEnv({});
  r.game.Finish(0, {1, 2});
  r.Pump();
  EXPECT_EQ(r.game.unpins, 0);
  EXPECT_EQ(r.tasks.LateHeld(), 0u);
  EXPECT_TRUE(r.jobs.empty());
}

TEST(ScriptTask, ManyHeldTasksAreCheckedABoundedNumberPerPump) {
  Rig r;
  constexpr int kTasks = 10;
  for (int i = 0; i < kTasks; ++i) TimeOut(r);
  ASSERT_EQ(r.tasks.LateHeld(), size_t(kTasks));
  int status_reads = 0;
  TaskEnv e = r.game.Env();
  e.read = [&](uint64_t a, void* d, size_t n) {
    if (a == FakeTaskGame::kTaskObj && n == task_layout::kTaskBytes) ++status_reads;
    return r.game.Read(a, d, n);
  };
  SetTaskEnv(std::move(e));
  r.Pump();
  EXPECT_EQ(status_reads, int(ScriptTasks::kLateChecksPerPump));
  r.game.Finish(0, {1, 2});
  int pumps = 0;
  while (r.tasks.LateHeld() > 0 && pumps < 100) {
    status_reads = 0;
    r.Pump();
    ++pumps;
    EXPECT_LE(status_reads, int(ScriptTasks::kLateChecksPerPump));
  }
  EXPECT_EQ(r.game.unpins, kTasks);
  EXPECT_EQ(pumps, (kTasks + int(ScriptTasks::kLateChecksPerPump) - 1) / int(ScriptTasks::kLateChecksPerPump));
  EXPECT_TRUE(r.jobs.empty());
}

// ---- Final review I1: at unload every held task is released with UNPIN on its own thread (Drain) ----

namespace {
// Drain's finish, as ResetJob uses it: count the calls, keep `left`, then Abandon.
struct DrainEnd {
  int calls = 0;
  size_t left = 99;
  std::function<void(size_t)> Fn(ScriptTasks& t) {
    return [this, &t](size_t n) {
      ++calls;
      left = n;
      t.Abandon();
    };
  }
};
bool Logged(const std::vector<std::string>& log, std::string_view part) {
  return std::any_of(log.begin(), log.end(), [&](const std::string& l) { return l.find(part) != std::string::npos; });
}
}  // namespace

TEST(ScriptTaskDrain, AnInFlightTaskGetsExactlyOneUnpinOnItsThreadBeforeTheEnd) {
  Rig r;
  UnpinThreads u(r);
  r.Give();
  r.Pump();  // started and held on thread 3, not done
  ASSERT_EQ(r.game.pinned.size(), 1u);
  ASSERT_EQ(r.tasks.Held(), 1u);
  DrainEnd end;
  r.tasks.Drain(r.now + 250, end.Fn(r.tasks));
  EXPECT_EQ(end.calls, 0);  // still held: the drain waits for it
  r.Give();                 // nothing new is started while draining
  r.Pump();                 // thread 3: not done yet
  EXPECT_EQ(r.game.unpins, 0);
  EXPECT_EQ(end.calls, 0);
  r.game.Finish(0, {0x77, 0x88});
  r.n.thread = 4;  // another script thread: not ours to release
  r.Pump();
  EXPECT_EQ(r.game.unpins, 0);
  EXPECT_EQ(end.calls, 0);
  r.n.thread = 3;
  r.Pump();
  EXPECT_EQ(u.on, std::vector<uint32_t>{3});
  EXPECT_EQ(end.calls, 1);
  EXPECT_EQ(end.left, 0u);
  EXPECT_TRUE(r.done.empty());                // nobody is answered during an unload
  EXPECT_EQ(r.game.pinned.size(), 1u);        // no new PIN
  EXPECT_EQ(r.Count(task_hash::GIVE_WEAPON), 1);
  EXPECT_EQ(r.tasks.Held(), 0u);
  EXPECT_TRUE(r.jobs.empty());
  for (int i = 0; i < 5; ++i) r.Pump();
  EXPECT_EQ(r.game.unpins, 1);
}

TEST(ScriptTaskDrain, ATaskKeptLateIsReleasedOnItsThreadToo) {
  Rig r;
  UnpinThreads u(r);
  TimeOut(r);
  ASSERT_EQ(r.tasks.LateHeld(), 1u);
  DrainEnd end;
  r.tasks.Drain(r.now + 250, end.Fn(r.tasks));
  EXPECT_EQ(end.calls, 0);
  r.game.Finish(0, {1, 2});
  r.n.thread = 4;
  r.Pump();
  EXPECT_EQ(r.game.unpins, 0);
  r.n.thread = 3;
  r.Pump();
  EXPECT_EQ(u.on, std::vector<uint32_t>{3});
  EXPECT_EQ(end.calls, 1);
  EXPECT_EQ(end.left, 0u);
  EXPECT_TRUE(r.jobs.empty());
}

TEST(ScriptTaskDrain, RespectsTheBudget) {
  Rig r;
  UnpinThreads u(r);
  r.Give();
  r.Give();
  r.Pump();  // two tasks started and held on thread 3; the game never finishes them
  ASSERT_EQ(r.tasks.Held(), 2u);
  DrainEnd end;
  const uint64_t until = r.now + 250;
  r.tasks.Drain(until, end.Fn(r.tasks));
  int pumps = 0;
  for (; r.now < until; r.now += 50, ++pumps) {
    r.Pump();
    EXPECT_EQ(end.calls, 0) << r.now;  // before the deadline the drain keeps waiting
  }
  EXPECT_EQ(pumps, 5);
  r.Pump();  // the first Pump at the deadline ends it
  EXPECT_EQ(end.calls, 1);
  EXPECT_EQ(end.left, 2u);
  EXPECT_EQ(r.game.unpins, 0);  // never released before the game is done with it
  EXPECT_TRUE(Logged(r.log, "2 held task(s) not released")) << ::testing::PrintToString(r.log);
  EXPECT_TRUE(r.jobs.empty());  // nothing left to run
  EXPECT_TRUE(r.done.empty());
}

TEST(ScriptTaskDrain, ATaskThatAlreadyFinishedGetsNoSecondUnpin) {
  Rig r;
  r.Give();
  r.Pump();
  r.game.Finish(0, {1, 2});
  r.Pump();  // its normal finish: one UNPIN, answered
  ASSERT_EQ(r.game.unpins, 1);
  ASSERT_EQ(r.done.size(), 1u);
  ASSERT_EQ(r.tasks.Held(), 0u);
  DrainEnd end;
  r.tasks.Drain(r.now + 250, end.Fn(r.tasks));
  EXPECT_EQ(end.calls, 1);  // nothing held: the end comes at once
  EXPECT_EQ(end.left, 0u);
  for (int i = 0; i < 5; ++i) r.Pump();
  EXPECT_EQ(r.game.unpins, 1);
  EXPECT_TRUE(r.jobs.empty());
}

TEST(ScriptTaskDrain, BudgetExceededLogsTheCountAndCallsNoGameFunctionOffItsThread) {
  Rig r;
  UnpinThreads u(r);
  r.Give();
  r.Pump();  // held on thread 3
  r.game.Finish(0, {1, 2});
  r.n.thread = 4;  // only other script threads tick from now on: the owner never comes back
  DrainEnd end;
  const uint64_t until = r.now + 250;
  r.tasks.Drain(until, end.Fn(r.tasks));
  for (; r.now <= until; r.now += 50) r.Pump();
  EXPECT_EQ(end.calls, 1);
  EXPECT_EQ(end.left, 1u);
  EXPECT_TRUE(u.on.empty());  // done, but thread 4 may not release thread 3's task
  EXPECT_TRUE(Logged(r.log, "1 held task(s) not released")) << ::testing::PrintToString(r.log);
  EXPECT_TRUE(r.jobs.empty());
  // Off the script thread (ForgetScriptWork at CoreStop): no game call at all.
  const size_t calls = r.n.calls.size();
  r.tasks.Abandon();
  ForgetScriptWork();
  EXPECT_EQ(r.n.calls.size(), calls);
  EXPECT_EQ(r.game.unpins, 0);
  ClearQueue();
}

// ResetJob itself (features.cpp): the process tasks, a real Pump on this test thread, and the unload waiting on
// another thread with the real 500 ms budget.
namespace {
struct ProcessDrainRig {
  Rig r;
  std::vector<std::thread::id> unpin_on;
  std::vector<std::string> log;
  int unpin_outside_pump = 0;
  ProcessDrainRig() {
    Features();  // the registry exists before the reset runs
    ClearQueue();
    Tasks().Abandon();
    TaskEnv e = r.game.Env();
    e.unpin = [this](uint64_t*) {
      unpin_on.push_back(std::this_thread::get_id());
      unpin_outside_pump += !InScriptPump();
      ++r.game.unpins;
    };
    SetTaskEnv(std::move(e));
    SetNativeLogSink([this](std::string_view s) { log.emplace_back(s); });
  }
  ~ProcessDrainRig() {
    SetNativeLogSink({});
    Tasks().Abandon();
    ClearQueue();
  }
  void Start() {
    Tasks().Run(task_hash::INT_TASK, task_hash::GIVE_WEAPON,
                [](uint32_t token) { return std::vector<uint64_t>{0xAA, 0xBB, uint64_t(token)}; },
                [this](const TaskOutcome& o) { r.done.push_back(o); });
    leonida::Pump();  // started and held on thread 3
  }
  // Runs the unload's reset on another thread while this one pumps as script thread 3. `at_reset` runs on this
  // thread right after ResetJob ran (the tasks' generation moved). Returns what the reset returned and its time.
  std::pair<bool, uint64_t> Unload(std::function<void()> at_reset) {
    const uint64_t g0 = Tasks().Generation();
    std::atomic<bool> finished{false};
    bool reset = false;
    uint64_t ms = 0;
    std::thread loader([&] {
      const auto t0 = std::chrono::steady_clock::now();
      reset = ResetFeaturesBeforeUnload(500);
      ms = uint64_t(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count());
      finished.store(true);
    });
    bool seen = false;
    while (!finished.load()) {
      leonida::Pump();
      if (!seen && Tasks().Generation() != g0) {
        seen = true;
        if (at_reset) at_reset();
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    loader.join();
    return {reset, ms};
  }
};
}  // namespace

TEST(ResetJobDrain, AnInFlightTaskAtTheResetGetsExactlyOneUnpinOnTheScriptThread) {
  ProcessDrainRig d;
  d.Start();
  ASSERT_EQ(d.r.game.pinned.size(), 1u);
  ASSERT_EQ(Tasks().Held(), 1u);
  const auto [reset, ms] = d.Unload([&] { d.r.game.Finish(0, {0x77, 0x88}); });  // done only after the reset began
  EXPECT_TRUE(reset);
  EXPECT_LT(ms, 500u);
  EXPECT_EQ(d.r.game.unpins, 1);
  ASSERT_EQ(d.unpin_on.size(), 1u);
  EXPECT_EQ(d.unpin_on[0], std::this_thread::get_id());  // the pumping script thread, not the unloading one
  EXPECT_EQ(d.unpin_outside_pump, 0);
  EXPECT_EQ(d.r.n.outside_pump, 0);
  EXPECT_TRUE(d.r.done.empty());
  EXPECT_EQ(Tasks().Held(), 0u);
  EXPECT_EQ(d.r.game.pinned.size(), 1u);
}

TEST(ResetJobDrain, ATaskNeverDoneEndsTheResetInsideTheBudgetWithTheCountLogged) {
  ProcessDrainRig d;
  d.Start();
  ASSERT_EQ(Tasks().Held(), 1u);
  const auto [reset, ms] = d.Unload({});
  EXPECT_TRUE(reset);  // the reset still finished inside the 500 ms wait
  EXPECT_GE(ms, 250u);  // it waited for the task for half of it
  EXPECT_LT(ms, 500u);
  EXPECT_EQ(d.r.game.unpins, 0);
  EXPECT_EQ(d.r.n.outside_pump, 0);
  EXPECT_TRUE(Logged(d.log, "1 held task(s) not released")) << ::testing::PrintToString(d.log);
  EXPECT_EQ(Tasks().Held(), 0u);  // Abandon after the drain let it go
}

TEST(ScriptTask, GenerationMovesOnAbandonAndEnvironmentReset) {
  Rig r;
  const uint64_t g0 = r.tasks.Generation(), e0 = TaskEnvGeneration();
  r.tasks.Abandon();
  EXPECT_NE(r.tasks.Generation(), g0);
  SetTaskEnv(r.game.Env());
  EXPECT_NE(TaskEnvGeneration(), e0);
}

TEST(ScriptTask, GameErrorUnpinsAndFails) {
  Rig r;
  r.Give();
  r.Pump();
  r.game.Finish(1, {0x77, 0x88});
  r.Pump();
  ASSERT_EQ(r.done.size(), 1u);
  EXPECT_FALSE(r.done[0].ok);
  EXPECT_EQ(r.game.unpins, 1);
}

TEST(ScriptTask, UnheldTaskFailsWithoutPolling) {
  Rig r;
  r.game.pin_handle = 0;
  r.Give();
  r.Pump();
  ASSERT_EQ(r.done.size(), 1u);
  EXPECT_FALSE(r.done[0].ok);
  EXPECT_TRUE(r.jobs.empty());
}

TEST(ScriptTask, UnreadableTaskFailsBeforePinning) {
  Rig r;
  r.n.task = 0xDEAD0000;
  r.Give();
  r.Pump();
  ASSERT_EQ(r.done.size(), 1u);
  EXPECT_FALSE(r.done[0].ok);
  EXPECT_TRUE(r.game.pinned.empty());
}

TEST(ScriptTask, AbandonMakesQueuedStepsDoNothing) {
  Rig r;
  r.Give();
  r.Pump();
  r.tasks.Abandon();
  r.game.Finish(0, {1, 2});
  r.Pump();
  EXPECT_TRUE(r.done.empty());
  EXPECT_EQ(r.game.unpins, 0);
  EXPECT_TRUE(r.jobs.empty());
}

TEST(ScriptTask, NoEnvironmentFailsInTheNextPump) {
  Rig r;
  SetTaskEnv({});
  r.Give();
  r.Pump();
  ASSERT_EQ(r.done.size(), 1u);
  EXPECT_FALSE(r.done[0].ok);
  EXPECT_EQ(r.Count(task_hash::GIVE_WEAPON), 0);
}

TEST(ScriptTask, OnThreadRunsOnlyOnThatThreadAndGivesUp) {
  Rig r;
  int ran = 0;
  r.n.thread = 4;
  r.tasks.OnThread(3, [&] { ++ran; });
  r.Pump();
  EXPECT_EQ(ran, 0);
  r.n.thread = 3;
  r.Pump();
  EXPECT_EQ(ran, 1);
  r.Pump();
  EXPECT_EQ(ran, 1);
  r.n.thread = 4;
  r.tasks.OnThread(3, [&] { ++ran; });
  r.now += ScriptTasks::kStartWaitMs;
  r.Pump();
  r.n.thread = 3;
  r.Pump();
  EXPECT_EQ(ran, 1);
  EXPECT_TRUE(r.jobs.empty());
}

TEST(ScriptTask, CellsAreWorldsmiths) {
  const Vector3 at{1.5f, -2.0f, 30.25f};
  const uint64_t x = std::bit_cast<uint32_t>(at.x), y = std::bit_cast<uint32_t>(at.y), z = std::bit_cast<uint32_t>(at.z);
  const uint64_t h = std::bit_cast<uint32_t>(90.0f);
  // scriptspawn.rs:109-120
  EXPECT_EQ(VehicleCells(0xCAFE, at, 90.0f, 7),
            (std::vector<uint64_t>{0xCAFE, 0, 0, 0xffffffff00000000, x | y << 32, z, h, 0xffffffff00010100,
                                   0x0001010000000000, 1, 0xbf80000000000000, 0, 0, 7}));
  // people.rs:206-208
  EXPECT_EQ(PedCells(0x3fdca8bfd9f800ae, at, 90.0f, 7),
            (std::vector<uint64_t>{0x3fdca8bfd9f800ae, x | y << 32, z, h, 0, 1, 0, 0, 0, 1, 0, 0, 7}));
  // people.rs:665-666
  EXPECT_EQ(GiveWeaponCells({0x11, 0x22}, 0x63900E61, 0, 2ull << 32, 7),
            (std::vector<uint64_t>{0x11, 0x22, 0, 0, 0x63900E61, 0xffffffff00000002, uint64_t(Joaat("default")) << 32,
                                   2ull << 32, 0, 7}));
}

TEST(ScriptTask, SpawnPedFreezesAndSetsUpOnTheTaskThread) {
  Rig r;
  r.game.SetOwned(task_hash::PED_TASK);
  EntityHandle got{9, 9}, set_ped, set_me;
  SpawnPed(r.tasks, 0x3fdca8bfd9f800ae, {1, 2, 3}, 45.0f,
           [&](EntityHandle ped, EntityHandle me) { set_ped = ped, set_me = me; }, [&](EntityHandle p) { got = p; });
  r.Pump();
  ASSERT_EQ(r.Count(task_hash::CREATE_PED), 1);
  r.game.Finish(0, {0x55, 0x66});
  r.Pump();  // done: the follow-up is queued for thread 3
  r.Pump();
  EXPECT_EQ(got, (EntityHandle{0x55, 0x66}));
  EXPECT_EQ(set_ped, (EntityHandle{0x55, 0x66}));
  EXPECT_EQ(set_me, r.n.me);
  bool froze = false;
  for (const auto& c : r.n.calls)
    if (c.hash == task_hash::FREEZE_WAITING_ON_COLLISION) {
      froze = true;
      EXPECT_EQ(c.slots, (std::vector<uint64_t>{0x55, 0x66, 1}));
    }
  EXPECT_TRUE(froze);
}

TEST(ScriptTask, SpawnPedWithNoPedReportsNull) {
  Rig r;
  r.game.SetOwned(task_hash::PED_TASK);
  EntityHandle got{9, 9};
  bool setup = false;
  SpawnPed(r.tasks, 1, {}, 0, [&](EntityHandle, EntityHandle) { setup = true; }, [&](EntityHandle p) { got = p; });
  r.Pump();
  r.game.Finish(0, {0, 0});
  r.Pump();
  r.Pump();
  EXPECT_EQ(got, EntityHandle{});
  EXPECT_FALSE(setup);
  EXPECT_EQ(r.Count(task_hash::FREEZE_WAITING_ON_COLLISION), 0);
}

TEST(VehicleCreate, BlockOffsetsMatchTheHandler) {
  EXPECT_EQ(offsetof(VehicleCreateBlock, model), 0x00u);
  EXPECT_EQ(offsetof(VehicleCreateBlock, per_model), 0x08u);
  EXPECT_EQ(offsetof(VehicleCreateBlock, minus1), 0x1Cu);
  EXPECT_EQ(offsetof(VehicleCreateBlock, pos), 0x20u);
  EXPECT_EQ(offsetof(VehicleCreateBlock, heading), 0x30u);
  EXPECT_EQ(offsetof(VehicleCreateBlock, flags), 0x38u);
  EXPECT_EQ(offsetof(VehicleCreateBlock, minus1f), 0x54u);
  EXPECT_EQ(offsetof(VehicleCreateBlock, zero58), 0x58u);
  EXPECT_EQ(sizeof(VehicleCreateBlock), 96u);
}

TEST(VehicleCreate, ModelCellsAreViceHooks) {
  const Vector3 at{1.5f, -2.0f, 30.25f};
  const uint64_t x = std::bit_cast<uint32_t>(at.x), y = std::bit_cast<uint32_t>(at.y), z = std::bit_cast<uint32_t>(at.z);
  const uint64_t h = std::bit_cast<uint32_t>(1.25f);
  // vicehook spawn.cpp:236-241
  EXPECT_EQ(ModelVehicleCells(0xCAFE, at, 1.25f, 7),
            (std::vector<uint64_t>{0xCAFE, 0, 0, 0xFFFFFFFF00000000, x | y << 32, z, h, 0x10100, 0, 0,
                                   0xBF80000000000000, 0, 0, 7}));
}

TEST(VehicleCreate, ModelModeBytesAreZero) {
  const auto cells = ModelVehicleCells(0xCAFE, {1, 2, 3}, 0.5f, 7);
  ASSERT_EQ(cells.size(), 14u);
  uint8_t bytes[96];
  std::memcpy(bytes, cells.data(), sizeof(bytes));
  EXPECT_EQ(bytes[0x46], 0);
  EXPECT_EQ(bytes[0x47], 0);
  // Regression note: Worldsmith's definition-key block has +0x46 == 1.
  std::memcpy(bytes, VehicleCells(0xCAFE, {1, 2, 3}, 0.5f, 7).data(), sizeof(bytes));
  EXPECT_EQ(bytes[0x46], 1);
}

TEST(ScriptTask, SpawnVehicleByKeyRunsWorldsmithsCreate) {
  Rig r;
  r.game.SetOwned(task_hash::VEHICLE_TASK);
  EntityHandle got{9, 9};
  SpawnVehicleByKey(r.tasks, 0xCAFE, {1, 2, 3}, 90.0f, [&](EntityHandle c) { got = c; });
  r.Pump();
  for (const auto& c : r.n.calls)
    if (c.hash == task_hash::CREATE_VEHICLE)
      EXPECT_EQ(c.slots, VehicleCells(0xCAFE, {1, 2, 3}, 90.0f, FakeTaskGame::kToken));
  r.game.Finish(0, {0x44, 0x45});
  r.Pump();
  EXPECT_EQ(got, (EntityHandle{0x44, 0x45}));
}

// ---- Spawn Vehicle Task 6: the script-task backend (create on an owner, follow-ups on its thread, delete) ----

namespace {
uint64_t F(float f) { return std::bit_cast<uint32_t>(f); }
constexpr uint64_t kCarModel = 0x9132B1FA6B156C7C;
constexpr EntityHandle kCar{0x44, 0x45};
constexpr Placement kInFront{5, 0, false, true, false, 0};
using Sent = Call;  // a native the fake saw (the name Call alone also means features::Call here)

struct SpawnTaskRig : Rig {
  SpawnBackend b = TaskSpawnBackend(tasks);
  std::vector<EntityHandle> cars;  // what CarFn got, in order
  SpawnTaskRig() { game.SetOwned(task_hash::VEHICLE_TASK); }
  void Create(Placement p) {
    b.create({kCarModel, p}, [this](EntityHandle c) { cars.push_back(c); });
  }
  std::vector<Sent> Only(std::initializer_list<uint64_t> hashes) const {
    std::vector<Sent> out;
    for (const Sent& c : n.calls)
      if (std::find(hashes.begin(), hashes.end(), c.hash) != hashes.end()) out.push_back(c);
    return out;
  }
  std::vector<Sent> FollowUps() const {
    return Only({hash::SET_ENTITY_AS_MISSION_ENTITY, hash::SET_VEHICLE_ON_GROUND_PROPERLY, hash::SET_PED_INTO_VEHICLE,
                 hash::SET_VEHICLE_ENGINE_ON, hash::SET_VEHICLE_FORWARD_SPEED});
  }
  bool Logged(std::string_view line) const { return std::find(log.begin(), log.end(), line) != log.end(); }
};
}  // namespace

TEST(SpawnTask, CreatesWithViceHooksCellsOnAnOwningThread) {
  SpawnTaskRig r;
  r.game.SetOwned(task_hash::INT_TASK);  // no owner yet: nothing is read or created
  r.Create(kInFront);
  r.Pump();
  EXPECT_EQ(r.Count(task_hash::CREATE_VEHICLE), 0);
  EXPECT_EQ(r.Count(hash::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS), 0);
  EXPECT_EQ(r.Count(hash::GET_ENTITY_HEADING), 0);
  r.game.SetOwned(task_hash::VEHICLE_TASK);
  r.Pump();
  ASSERT_EQ(r.Count(task_hash::CREATE_VEHICLE), 1);
  for (const auto& c : r.n.calls)
    if (c.hash == task_hash::CREATE_VEHICLE)
      EXPECT_EQ(c.slots, ModelVehicleCells(0x9132B1FA6B156C7C, {10, 20, 30}, 1.0f, FakeTaskGame::kToken));
  EXPECT_EQ(r.Only({hash::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS}),
            (std::vector<Sent>{{hash::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS,
                                {0x11, 0x22, F(0.0f) | uint64_t(F(5.0f)) << 32, F(0.0f)}}}));
  EXPECT_EQ(r.Only({hash::GET_ENTITY_HEADING}), (std::vector<Sent>{{hash::GET_ENTITY_HEADING, {0x11, 0x22}}}));
  EXPECT_TRUE(r.cars.empty());  // the task is held, not done
}

TEST(SpawnTask, FollowUpsRunOnTheTaskThread) {
  SpawnTaskRig r;
  r.Create({5, 0, true, true, false, 0});
  r.Pump();  // created and held on thread 3
  r.game.Finish(0, {0x44, 0x45});
  r.Pump();  // done: the follow-ups are queued for thread 3
  r.n.thread = 4;
  r.Pump();
  EXPECT_TRUE(r.FollowUps().empty());
  EXPECT_TRUE(r.cars.empty());
  r.n.thread = 3;
  r.Pump();
  EXPECT_EQ(r.FollowUps(), (std::vector<Sent>{{hash::SET_ENTITY_AS_MISSION_ENTITY, {0x44, 0x45, 1, 1}},
                                              {hash::SET_VEHICLE_ON_GROUND_PROPERLY, {0x44, 0x45, 0, 0, 0}},
                                              {hash::SET_PED_INTO_VEHICLE, {0x11, 0x22, 0x44, 0x45, 0xFFFFFFFF}}}));
  EXPECT_EQ(r.cars, (std::vector<EntityHandle>{{0x44, 0x45}}));
  EXPECT_EQ(r.game.unpins, 1);
}

TEST(SpawnTask, AircraftInTheAirStartsTheEngineAndThePlaneMoves) {
  SpawnTaskRig r;
  r.Create({5, 400, true, false, true, 50});
  r.Pump();
  EXPECT_EQ(r.Only({hash::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS}),
            (std::vector<Sent>{{hash::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS,
                                {0x11, 0x22, F(0.0f) | uint64_t(F(5.0f)) << 32, F(400.0f)}}}));
  r.game.Finish(0, kCar);
  r.Pump();
  r.Pump();
  EXPECT_EQ(r.Count(hash::SET_VEHICLE_ON_GROUND_PROPERLY), 0);
  EXPECT_EQ(r.FollowUps(), (std::vector<Sent>{{hash::SET_ENTITY_AS_MISSION_ENTITY, {0x44, 0x45, 1, 1}},
                                              {hash::SET_PED_INTO_VEHICLE, {0x11, 0x22, 0x44, 0x45, 0xFFFFFFFF}},
                                              {hash::SET_VEHICLE_ENGINE_ON, {0x44, 0x45, 1, 1, 0}},
                                              {hash::SET_VEHICLE_FORWARD_SPEED, {0x44, 0x45, F(50.0f), 0}}}));
  EXPECT_EQ(r.cars, (std::vector<EntityHandle>{kCar}));
}

TEST(SpawnTask, AGameErrorGivesNoCar) {
  SpawnTaskRig r;
  r.Create({5, 0, true, true, true, 50});
  r.Pump();
  r.game.Finish(1, {});
  for (int i = 0; i < 5; ++i) r.Pump();
  EXPECT_EQ(r.cars, (std::vector<EntityHandle>{EntityHandle{}}));
  EXPECT_TRUE(r.FollowUps().empty());
  EXPECT_TRUE(r.jobs.empty());
}

TEST(SpawnTask, NoCarFromADoneTaskGivesNoCar) {
  SpawnTaskRig r;
  r.Create({5, 0, true, true, true, 50});
  r.Pump();
  r.game.Finish(0, {});
  for (int i = 0; i < 5; ++i) r.Pump();
  EXPECT_EQ(r.cars, (std::vector<EntityHandle>{EntityHandle{}}));
  EXPECT_TRUE(r.FollowUps().empty());
}

TEST(SpawnTask, NoOwnerInTimeGivesNoCar) {
  SpawnTaskRig r;
  r.game.SetOwned(task_hash::INT_TASK);
  r.Create(kInFront);
  r.Pump();
  EXPECT_TRUE(r.cars.empty());
  r.now += ScriptTasks::kStartWaitMs;
  r.Pump();
  EXPECT_EQ(r.cars, (std::vector<EntityHandle>{EntityHandle{}}));
  EXPECT_EQ(r.Count(task_hash::CREATE_VEHICLE), 0);
}

TEST(SpawnTask, AMissedTaskThreadStillGivesTheCar) {
  SpawnTaskRig r;
  r.Create({5, 0, true, true, false, 0});
  r.Pump();
  r.game.Finish(0, kCar);
  r.Pump();  // done: the follow-ups wait for thread 3
  r.n.thread = 4;
  r.now += ScriptTasks::kStartWaitMs;
  r.Pump();  // thread 3 did not tick in time
  EXPECT_EQ(r.cars, (std::vector<EntityHandle>{kCar}));
  EXPECT_TRUE(r.FollowUps().empty());
  r.n.thread = 3;
  r.Pump();
  EXPECT_EQ(r.cars.size(), 1u);  // exactly once
}

TEST(SpawnTask, DeleteRunsOnAnOwnerAndChecksExistence) {
  SpawnTaskRig r;
  std::vector<bool> gone;
  r.b.remove({0x44, 0x45}, [&](bool g) { gone.push_back(g); });
  EXPECT_TRUE(r.n.calls.empty());  // nothing before a Pump
  r.Pump();
  ASSERT_EQ(r.n.calls.size(), 3u);
  EXPECT_EQ(r.n.calls[0], (Sent{hash::SET_ENTITY_AS_MISSION_ENTITY, {0x44, 0x45, 1, 1}}));
  EXPECT_EQ(r.n.calls[1].hash, hash::DELETE_VEHICLE);
  EXPECT_EQ(r.n.calls[1].slots.size(), 1u);
  EXPECT_EQ(r.n.deleted, (std::vector<EntityHandle>{{0x44, 0x45}}));
  EXPECT_EQ(r.n.calls[2], (Sent{hash::DOES_ENTITY_EXIST, {0x44, 0x45}}));
  EXPECT_EQ(gone, (std::vector<bool>{true}));
  EXPECT_FALSE(r.Logged("vehicle spawn: delete left the car"));

  r.n.exists = true;  // the delete only let the car go
  r.b.remove({0x44, 0x45}, [&](bool g) { gone.push_back(g); });
  r.Pump();
  EXPECT_EQ(gone, (std::vector<bool>{true, false}));
  EXPECT_TRUE(r.Logged("vehicle spawn: delete left the car"));
}

TEST(SpawnTask, DeleteWithNoOwnerInTimeSendsNothing) {
  SpawnTaskRig r;
  r.game.SetOwned(task_hash::INT_TASK);
  std::vector<bool> gone;
  r.b.remove(kCar, [&](bool g) { gone.push_back(g); });
  r.Pump();
  EXPECT_TRUE(gone.empty());
  r.now += ScriptTasks::kStartWaitMs;
  r.Pump();
  EXPECT_EQ(gone, (std::vector<bool>{false}));
  EXPECT_EQ(r.Count(hash::DELETE_VEHICLE), 0);
  EXPECT_EQ(r.Count(hash::SET_ENTITY_AS_MISSION_ENTITY), 0);
  EXPECT_TRUE(r.jobs.empty());
}

TEST(SpawnTask, ModelNativesAreTheMapsSectionTwo) {
  SpawnTaskRig r;
  EXPECT_TRUE(r.b.complete());
  EXPECT_TRUE(r.b.valid(kCarModel));
  r.b.request(kCarModel);
  EXPECT_TRUE(r.b.loaded(kCarModel));
  r.b.release(kCarModel);
  EXPECT_EQ(r.n.calls, (std::vector<Sent>{{hash::IS_MODEL_VALID, {kCarModel}},
                                          {hash::IS_MODEL_A_VEHICLE, {kCarModel}},
                                          {hash::REQUEST_MODEL, {kCarModel, 0}},
                                          {hash::HAS_MODEL_LOADED, {kCarModel}},
                                          {hash::SET_MODEL_AS_NO_LONGER_NEEDED, {kCarModel}}}));
  r.n.calls.clear();
  r.n.model_ok = false;
  EXPECT_FALSE(r.b.valid(kCarModel));
  EXPECT_FALSE(r.b.loaded(kCarModel));
  EXPECT_EQ(r.n.calls, (std::vector<Sent>{{hash::IS_MODEL_VALID, {kCarModel}}, {hash::HAS_MODEL_LOADED, {kCarModel}}}));
}

// The Task 5 carry-over: the task answers the spawner on every path, so it is never left waiting and the model is
// released exactly once.
TEST(SpawnTask, TheSpawnerOverTheTaskBackendReleasesTheModelOnceOnEveryPath) {
  enum class End { Car, GameError, MissedThread, NoOwner };
  for (const End end : {End::Car, End::GameError, End::MissedThread, End::NoOwner}) {
    SpawnTaskRig r;
    std::vector<std::string> said;
    VehicleSpawner spawner(TaskSpawnBackend(r.tasks), [&](std::function<void()> j) { r.jobs.push_back(std::move(j)); },
                           [&] { return r.now; }, [&](std::string_view s) { said.emplace_back(s); });
    if (end == End::NoOwner) r.game.SetOwned(task_hash::INT_TASK);
    EntityHandle made;
    ASSERT_EQ(spawner.Spawn({kCarModel, kInFront}, [&](EntityHandle c) { made = c; }), SpawnResult::Started);
    r.Pump();  // loaded: the create task is started
    r.Pump();  // the task runs (or waits for an owner)
    if (end == End::NoOwner) r.now += ScriptTasks::kStartWaitMs;
    r.game.Finish(end == End::GameError ? 1 : 0, kCar);
    r.Pump();  // done (or no owner in time)
    if (end == End::MissedThread) {
      r.n.thread = 4;
      r.now += ScriptTasks::kStartWaitMs;
    }
    for (int i = 0; i < 5; ++i) r.Pump();
    EXPECT_FALSE(spawner.busy()) << int(end);
    EXPECT_EQ(r.Count(hash::SET_MODEL_AS_NO_LONGER_NEEDED), 1) << int(end);
    const bool car = end == End::Car || end == End::MissedThread;
    EXPECT_EQ(made, car ? kCar : EntityHandle{}) << int(end);
    EXPECT_EQ(spawner.last(), car ? kCar : EntityHandle{}) << int(end);
    if (!car) EXPECT_EQ(said, (std::vector<std::string>{std::string(kCarNotMade)})) << int(end);
  }
}

// CoreStop (no Pump can run, nothing may call the game): the process spawner gives up its spawn without a native.
TEST(SpawnTask, ForgetScriptWorkAbandonsTheProcessSpawnerWithoutNatives) {
  std::vector<uint64_t> released;
  SpawnBackend b;
  b.valid = [](uint64_t) { return true; };
  b.request = [](uint64_t) {};
  b.loaded = [](uint64_t) { return false; };
  b.create = [](const SpawnRequest&, CarFn) {};
  b.release = [&](uint64_t m) { released.push_back(m); };
  b.remove = [](EntityHandle, std::function<void(bool)>) {};
  Spawner().SetBackend(b);
  ASSERT_EQ(Spawner().Spawn({kCarModel, kInFront}), SpawnResult::Started);
  ASSERT_TRUE(Spawner().busy());
  ForgetScriptWork();
  EXPECT_FALSE(Spawner().busy());
  EXPECT_TRUE(released.empty());
  Spawner().SetBackend({});
  ClearQueue();  // the abandoned spawn's step (it would do nothing)
}

namespace {
// A weapon registry whose rows enqueue on the rig's queue and whose give uses the rig's tasks.
struct WeaponRig : Rig {
  FeatureRegistry reg{[this](std::function<void()> j) { jobs.push_back(std::move(j)); }};
  WeaponRig() {
    n.clock = &now;
    AddWeaponMenu(reg, &tasks);
  }
  void RunRow(std::string_view label, std::string_view page = {}) {
    Change c;
    c.id = reg.Find(label, page);
    c.kind = ItemKind::Action;
    reg.OnChange(c);
  }
  // Pumps until nothing is queued, 100 ms per tick; every task finishes on its first look.
  void Drain() {
    game.Finish(0, {0x1, 0x0});
    for (int i = 0; i < 1000 && !jobs.empty(); ++i) {
      Pump();
      now += 100;
    }
  }
};
}  // namespace

TEST(GiveAllWeapons, GreyedWithoutScriptTasks) {
  SetTaskEnv({});
  std::vector<std::function<void()>> jobs;
  FeatureRegistry reg{[&](std::function<void()> j) { jobs.push_back(std::move(j)); }};
  AddWeaponMenu(reg);
  const RowSpec& s = reg.row(reg.Find("Give all weapons"));
  EXPECT_FALSE(s.available());
  EXPECT_EQ(s.unavailable, std::string(kNoScriptTask));
}

TEST(GiveAllWeapons, GivesWorldsmithsSetAsScriptTasksInOrder) {
  WeaponRig r;
  ASSERT_TRUE(r.reg.row(r.reg.Find("Give all weapons")).available());
  // Owns the first of the set and a long gun that is not in the set.
  r.n.owned = {0x63900E61, 0x42A2194A};
  r.RunRow("Give all weapons");
  r.Drain();
  // people.rs give_weapons: every weapon of WEAPONS not owned, in order; before a long gun, the
  // owned long gun outside the set is drawn and 800 ms pass.
  std::vector<std::string> seq;
  std::vector<uint64_t> when;
  for (size_t i = 0; i < r.n.calls.size(); ++i) {
    const auto& c = r.n.calls[i];
    char buf[32];
    if (c.hash == task_hash::GIVE_WEAPON) {
      std::snprintf(buf, sizeof buf, "give %08X", unsigned(c.slots[4]));
      EXPECT_EQ(c.slots, GiveWeaponCells(r.n.me, uint32_t(c.slots[4]), 0, 2ull << 32, FakeTaskGame::kToken));
    } else if (c.hash == hash::SET_CURRENT_PED_WEAPON) {
      std::snprintf(buf, sizeof buf, "draw %08X", unsigned(c.slots[2]));
      EXPECT_EQ(c.slots, (std::vector<uint64_t>{0x11, 0x22, 0x42A2194A, 1, 0, 0, 0, 4}));
    } else {
      continue;
    }
    seq.emplace_back(buf);
    when.push_back(r.n.at[i]);
  }
  EXPECT_EQ(seq, (std::vector<std::string>{"give 3B209582", "draw 42A2194A", "give B371B958", "draw 42A2194A",
                                           "give 1FEF3CBD", "give C24E18BF", "give 517AB3F0", "give 6B992EEE",
                                           "give A856495A"}));
  ASSERT_EQ(when.size(), seq.size());
  EXPECT_GE(when[2] - when[1], 800u);
  EXPECT_GE(when[4] - when[3], 800u);
  EXPECT_EQ(r.game.unpins, 7);
  // Then the ammo of every owned weapon of the set is filled.
  int fills = 0;
  for (const auto& c : r.n.calls) fills += c.hash == hash::SET_PED_AMMO_BY_TYPE;
  EXPECT_EQ(fills, 8);
  EXPECT_TRUE(r.jobs.empty());
}

TEST(GiveAllWeapons, OwningEverythingOnlyFillsAmmo) {
  WeaponRig r;
  r.n.owned = {0x63900E61, 0x3B209582, 0xB371B958, 0x1FEF3CBD, 0xC24E18BF, 0x517AB3F0, 0x6B992EEE, 0xA856495A};
  r.RunRow("Give all weapons");
  r.Drain();
  EXPECT_EQ(r.Count(task_hash::GIVE_WEAPON), 0);
  EXPECT_EQ(r.Count(hash::SET_PED_AMMO_BY_TYPE), 8);
}

TEST(GiveAllWeapons, ASecondPressWhileGivingDoesNothing) {
  WeaponRig r;
  r.RunRow("Give all weapons");
  r.Pump();  // the row's apply: the first give is queued
  r.RunRow("Give all weapons");
  r.Drain();
  EXPECT_EQ(r.Count(task_hash::GIVE_WEAPON), 8);
}

TEST(GiveAllWeapons, AbandonClearsTheRunSoTheNextPressGives) {
  WeaponRig r;
  r.RunRow("Give all weapons");
  r.Pump();  // the row's apply: the first give is queued
  r.tasks.Abandon();  // core unload / reset: the queued steps do nothing
  r.RunRow("Give all weapons");
  r.Drain();
  EXPECT_EQ(r.Count(task_hash::GIVE_WEAPON), 8);
}

TEST(GiveAllWeapons, EnvironmentResetClearsTheRunAndStopsTheOldOne) {
  WeaponRig r;
  r.RunRow("Give all weapons");
  r.Pump();
  r.Pump();  // the first GIVE_WEAPON is held
  ASSERT_EQ(r.Count(task_hash::GIVE_WEAPON), 1);
  SetTaskEnv({});
  SetTaskEnv(r.game.Env());  // a new environment (core restart)
  r.RunRow("Give all weapons");
  r.Drain();
  // The second press starts a new run (not refused as "still giving"); the old run stops at its
  // next step, so exactly one run finishes. The new run skips the weapon the old one gave.
  int refused = 0, finished = 0;
  for (const auto& l : r.log) {
    refused += l.find("still giving") != std::string::npos;
    finished += l.find("weapons: given") != std::string::npos;
  }
  EXPECT_EQ(refused, 0);
  EXPECT_EQ(finished, 1);
  EXPECT_EQ(r.Count(task_hash::GIVE_WEAPON), 8);
  EXPECT_EQ(r.Count(hash::SET_PED_AMMO_BY_TYPE), 8);
}

TEST(GiveAllWeapons, NoPlayerNoCall) {
  WeaponRig r;
  r.n.me = {};
  r.RunRow("Give all weapons");
  r.Drain();
  EXPECT_EQ(r.Count(task_hash::GIVE_WEAPON), 0);
  EXPECT_EQ(r.Count(hash::SET_PED_AMMO_BY_TYPE), 0);
}

// ---- Task 3: Give weapon (Leonida's weapon table, Worldsmith's GIVE_WEAPON task) ----

TEST(GiveWeapon, GreyedWithoutScriptTasks) {
  SetTaskEnv({});
  std::vector<std::function<void()>> jobs;
  FeatureRegistry reg{[&](std::function<void()> j) { jobs.push_back(std::move(j)); }};
  AddWeaponMenu(reg);
  const RowSpec& s = reg.row(reg.Find("Duke Mustang .357", "Revolvers"));
  EXPECT_FALSE(s.available());
  EXPECT_EQ(s.unavailable, std::string(kNoScriptTask));
}

namespace {
// Every weapon call the give makes, in order, with every slot. GET_MAX_AMMO's slot 2 is the address of the cell the
// max is written to: it is checked to be non-null and recorded as kOutCell.
constexpr uint64_t kOutCell = ~uint64_t{0};
using WeaponCall = Call;
std::vector<Call> WeaponCalls(const NativeFake& n) {
  std::vector<Call> out;
  for (Call c : n.calls) {
    if (c.hash == hash::GET_MAX_AMMO) {
      EXPECT_EQ(c.slots.size(), 4u);
      if (c.slots.size() == 4) {
        EXPECT_NE(c.slots[2], 0u);
        c.slots[2] = kOutCell;
      }
    }
    if (c.hash == hash::HAS_PED_GOT_WEAPON || c.hash == hash::SET_CURRENT_PED_WEAPON || c.hash == task_hash::GIVE_WEAPON ||
        c.hash == hash::GET_PED_AMMO_TYPE_FROM_WEAPON || c.hash == hash::GET_MAX_AMMO || c.hash == hash::SET_PED_AMMO_BY_TYPE)
      out.push_back(std::move(c));
  }
  return out;
}
std::string Show(const std::vector<Call>& calls) {
  std::string s;
  char buf[32];
  for (const Call& c : calls) {
    std::snprintf(buf, sizeof buf, "%016llX(", static_cast<unsigned long long>(c.hash));
    s += buf;
    for (uint64_t v : c.slots) {
      std::snprintf(buf, sizeof buf, "%llX,", static_cast<unsigned long long>(v));
      s += buf;
    }
    s += ")\n";
  }
  return s;
}
// The weapon calls Worldsmith makes for a weapon (people.rs), on the rig's ped {0x11, 0x22}.
Call Has(uint32_t w) { return {hash::HAS_PED_GOT_WEAPON, {0x11, 0x22, w, 0xFFFFFFFF, 0}}; }
Call Draw(uint32_t w) { return {hash::SET_CURRENT_PED_WEAPON, {0x11, 0x22, w, 1, 0, 0, 0, 4}}; }
Call Give(uint32_t w) { return {task_hash::GIVE_WEAPON, GiveWeaponCells({0x11, 0x22}, w, 0, 2ull << 32, FakeTaskGame::kToken)}; }
std::vector<Call> DrawAndFill(uint32_t w) {
  return {Has(w),
          Draw(w),
          {hash::GET_PED_AMMO_TYPE_FROM_WEAPON, {0x11, 0x22, w}},
          {hash::GET_MAX_AMMO, {0x11, 0x22, kOutCell, w}},
          {hash::SET_PED_AMMO_BY_TYPE, {0x11, 0x22, 0xA770, 250, hash::kAmmoByTypeTag}}};
}
std::vector<Call> Cat(std::vector<Call> a, const std::vector<Call>& b) {
  a.insert(a.end(), b.begin(), b.end());
  return a;
}
// Worldsmith's LONG (people.rs:58-61), and its WEAPONS set (people.rs:48-57).
constexpr uint32_t kLong[] = {0x42A2194A, 0x5EA6E528, 0x5DD5E66D, 0x1CDD313E, 0xB371B958, 0xACBF3E81, 0xF238661C,
                              0xA4C51AAE, 0x62315124, 0xF6F083A9, 0x3DB03763, 0xF2FB85F4, 0x1FEF3CBD, 0x7115D13A};
constexpr uint32_t kWorldsmithSet[] = {0x63900E61, 0x3B209582, 0xB371B958, 0x1FEF3CBD,
                                       0xC24E18BF, 0x517AB3F0, 0x6B992EEE, 0xA856495A};
size_t IndexOf(const std::vector<Call>& calls, uint64_t hash, uint32_t w) {
  for (size_t i = 0; i < calls.size(); ++i)
    if (calls[i].hash == hash && calls[i].slots.size() > 4 && uint32_t(calls[i].slots[hash == task_hash::GIVE_WEAPON ? 4 : 2]) == w)
      return i;
  return calls.size();
}
}  // namespace

TEST(GiveWeapon, GivesTheRowsWeaponThenDrawsItAndFillsItsAmmo) {
  WeaponRig r;
  ASSERT_TRUE(r.reg.row(r.reg.Find("Duke 1922", "Pistols")).available());
  r.n.owned = {0x42A2194A};  // a long gun outside Worldsmith's set: no long-gun step for a pistol
  r.RunRow("Duke 1922", "Pistols");
  r.Drain();
  // Leonida's record at menu 0xef550: Duke 1922 = 0x63701876, given as Worldsmith's give_one(w, 0, 2 << 32), then
  // drawn with Worldsmith's equip and its ammo filled (people.rs:707-712).
  const auto want = Cat({Has(0x63701876), Give(0x63701876)}, DrawAndFill(0x63701876));
  const auto got = WeaponCalls(r.n);
  EXPECT_EQ(Show(got), Show(want));
  EXPECT_EQ(r.game.unpins, 1);
  EXPECT_TRUE(r.jobs.empty());
}

TEST(GiveWeapon, AnOwnedWeaponIsOnlyDrawnAndFilled) {
  WeaponRig r;
  r.n.owned = {0xA856495A};  // Aluminum Bat (menu 0xefc50)
  r.RunRow("Aluminum Bat", "Melee");
  r.Drain();
  EXPECT_EQ(Show(WeaponCalls(r.n)), Show(Cat({Has(0xA856495A)}, DrawAndFill(0xA856495A))));
}

// people.rs:690-696: before a long gun of LONG is given, the first owned long gun of LONG outside WEAPONS is drawn and
// 800 ms pass; then the give.
TEST(GiveWeapon, ALongGunIsGivenAfterWorldsmithsLongGunStep) {
  WeaponRig r;
  r.n.owned = {0x42A2194A};  // Schlamm DW-9 (menu 0xef710): in LONG, not in WEAPONS
  ASSERT_TRUE(r.reg.row(r.reg.Find("BZI Vatra", "Submachine Guns")).available());
  r.RunRow("BZI Vatra", "Submachine Guns");  // 0x5EA6E528 (menu 0xef6d8), in LONG
  r.Drain();
  const auto want = Cat({Has(0x5EA6E528), Has(0x42A2194A), Draw(0x42A2194A), Give(0x5EA6E528)}, DrawAndFill(0x5EA6E528));
  const auto got = WeaponCalls(r.n);
  EXPECT_EQ(Show(got), Show(want));
  // The give comes 800 ms (people.rs:695) after the draw.
  std::vector<uint64_t> at;
  for (size_t i = 0; i < r.n.calls.size(); ++i)
    if (r.n.calls[i].hash == hash::SET_CURRENT_PED_WEAPON || r.n.calls[i].hash == task_hash::GIVE_WEAPON) at.push_back(r.n.at[i]);
  ASSERT_EQ(at.size(), 3u);
  EXPECT_GE(at[1] - at[0], 800u);
  EXPECT_TRUE(r.jobs.empty());
}

TEST(GiveWeapon, NoLongGunStepWithoutAnOwnedLongGunOutsideWorldsmithsSet) {
  WeaponRig r;
  r.n.owned = {0xB371B958, 0x1FEF3CBD};  // the two long guns that are also in WEAPONS: Worldsmith does not draw them
  r.RunRow("BZI Vatra", "Submachine Guns");
  r.Drain();
  std::vector<WeaponCall> want{Has(0x5EA6E528)};
  for (const uint32_t k : kLong) {
    bool in_set = false;
    for (const uint32_t x : kWorldsmithSet) in_set |= x == k;
    if (!in_set) want.push_back(Has(k));
  }
  want.push_back(Give(0x5EA6E528));
  want = Cat(std::move(want), DrawAndFill(0x5EA6E528));
  EXPECT_EQ(Show(WeaponCalls(r.n)), Show(want));
}

TEST(GiveWeapon, ASecondPressDuringTheLongGunWaitDoesNothing) {
  WeaponRig r;
  r.n.owned = {0x42A2194A};
  r.RunRow("BZI Vatra", "Submachine Guns");
  r.Pump();  // the row's apply: draw, then the 800 ms wait
  ASSERT_EQ(r.Count(hash::SET_CURRENT_PED_WEAPON), 1);
  r.RunRow("Duke 1922", "Pistols");
  r.Drain();
  const auto got = WeaponCalls(r.n);
  EXPECT_EQ(r.Count(task_hash::GIVE_WEAPON), 1);
  EXPECT_LT(IndexOf(got, hash::SET_CURRENT_PED_WEAPON, 0x42A2194A), IndexOf(got, task_hash::GIVE_WEAPON, 0x5EA6E528));
  bool said = false;
  for (const auto& l : r.log) said |= l.find("still giving BZI Vatra") != std::string::npos;
  EXPECT_TRUE(said);
}

TEST(GiveWeapon, ARefusedWeaponIsReportedAndNotDrawn) {
  WeaponRig r;
  r.RunRow("Metal Detector", "Equipment");
  r.Pump();  // the row's apply
  r.Pump();  // the task starts
  ASSERT_EQ(r.Count(task_hash::GIVE_WEAPON), 1);
  r.n.owned.clear();  // the game did not add it
  r.Drain();
  EXPECT_EQ(r.Count(hash::SET_CURRENT_PED_WEAPON), 0);
  EXPECT_EQ(r.Count(hash::SET_PED_AMMO_BY_TYPE), 0);
  bool said = false;
  for (const auto& l : r.log)
    said |= l == "weapons: the game refused Metal Detector (the give task finished, the weapon is not owned)";
  EXPECT_TRUE(said);
}

TEST(GiveWeapon, ATaskErrorIsReportedWithItsReason) {
  WeaponRig r;
  r.RunRow("Metal Detector", "Equipment");
  r.Pump();
  r.Pump();
  ASSERT_EQ(r.Count(task_hash::GIVE_WEAPON), 1);
  r.n.owned.clear();
  r.game.Finish(1, {0, 0});  // the task ends with an error
  for (int i = 0; i < 10; ++i) r.Pump();
  EXPECT_EQ(r.Count(hash::SET_CURRENT_PED_WEAPON), 0);
  std::string said;
  for (const auto& l : r.log)
    if (l.rfind("weapons:", 0) == 0) said = l;
  EXPECT_EQ(said.rfind("weapons: Metal Detector not given: the game refused the task (", 0), 0u) << said;
}

TEST(GiveWeapon, ATimedOutTaskIsReportedWithItsReason) {
  WeaponRig r;
  r.RunRow("Metal Detector", "Equipment");
  r.Pump();
  r.Pump();
  ASSERT_EQ(r.Count(task_hash::GIVE_WEAPON), 1);
  r.n.owned.clear();
  for (int i = 0; i < ScriptTasks::kDonePolls + 5; ++i) r.Pump();  // never done
  EXPECT_EQ(r.Count(hash::SET_CURRENT_PED_WEAPON), 0);
  std::string said;
  for (const auto& l : r.log)
    if (l.rfind("weapons:", 0) == 0) said = l;
  EXPECT_EQ(said.rfind("weapons: Metal Detector not given: ", 0), 0u) << said;
  EXPECT_NE(said.find("not done in time"), std::string::npos) << said;
}

TEST(GiveWeapon, ASecondPressWhileGivingDoesNothing) {
  WeaponRig r;
  r.RunRow("Duke 1922", "Pistols");
  r.Pump();
  r.RunRow("Klose K17", "Pistols");
  r.Drain();
  EXPECT_EQ(r.Count(task_hash::GIVE_WEAPON), 1);
  bool said = false;
  for (const auto& l : r.log) said |= l.find("still giving") != std::string::npos;
  EXPECT_TRUE(said);
}

TEST(GiveWeapon, AbandonClearsTheGiveSoTheNextPressGives) {
  WeaponRig r;
  r.RunRow("Duke 1922", "Pistols");
  r.Pump();
  r.tasks.Abandon();
  r.RunRow("Klose K17", "Pistols");
  r.Drain();
  ASSERT_EQ(r.Count(task_hash::GIVE_WEAPON), 1);
  for (const auto& c : r.n.calls)
    if (c.hash == task_hash::GIVE_WEAPON) EXPECT_EQ(uint32_t(c.slots[4]), 0x5875B5DCu);  // Klose K17
}

TEST(GiveWeapon, NoPlayerNoCall) {
  WeaponRig r;
  r.n.me = {};
  r.RunRow("Duke 1922", "Pistols");
  r.Drain();
  EXPECT_EQ(r.Count(task_hash::GIVE_WEAPON), 0);
  EXPECT_EQ(r.Count(hash::SET_CURRENT_PED_WEAPON), 0);
  EXPECT_EQ(r.Count(hash::SET_PED_AMMO_BY_TYPE), 0);
}

// ---- Task 8d hardening: the start check decodes PIN's and UNPIN's calls ----
namespace {
// A function image of task_check::kBytes bytes that starts like PIN / UNPIN and has `mov edx, 2;
// call rel32` at `helper` and (optionally) a call at `lock`, with the calls landing on the given RVAs.
std::vector<uint8_t> FakeFn(uint64_t rva, uint8_t frame, size_t helper, uint64_t helper_to, size_t lock = 0,
                            uint64_t lock_to = 0) {
  std::vector<uint8_t> b(task_check::kBytes, 0x90);
  const uint8_t entry[] = {0x41, 0x57, 0x41, 0x56, 0x41, 0x54, 0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, frame};
  std::memcpy(b.data(), entry, sizeof entry);
  auto call = [&](size_t off, uint64_t to) {
    b[off] = 0xE8;
    const auto rel = static_cast<int32_t>(static_cast<int64_t>(to) - static_cast<int64_t>(rva + off + 5));
    std::memcpy(b.data() + off + 1, &rel, 4);
  };
  const uint8_t mov[] = {0xBA, 0x02, 0x00, 0x00, 0x00};
  std::memcpy(b.data() + helper - 5, mov, 5);
  call(helper, helper_to);
  if (lock) call(lock, lock_to);
  return b;
}
constexpr uint64_t kPinRva = 0x381a110, kUnpinRva = 0x205d410, kHelper = 0x644b10, kLock = 0x4b40;
std::vector<uint8_t> GoodPin() { return FakeFn(kPinRva, 0x38, task_check::kPinHelperCall, kHelper); }
std::vector<uint8_t> GoodUnpin() {
  return FakeFn(kUnpinRva, 0x28, task_check::kUnpinHelperCall, kHelper, task_check::kUnpinLockCall, kLock);
}
std::string Check(const std::vector<uint8_t>& pin, const std::vector<uint8_t>& unpin,
                  std::optional<uint64_t> lock = kLock) {
  return CheckTaskFunctions(pin.data(), pin.size(), kPinRva, unpin.data(), unpin.size(), kUnpinRva, lock);
}
}  // namespace

TEST(ScriptTaskCheck, CallTargetDecodesRel32BothWays) {
  const auto b = GoodUnpin();
  EXPECT_EQ(CallTarget(b.data(), b.size(), kUnpinRva, task_check::kUnpinHelperCall), kHelper);  // backwards
  EXPECT_EQ(CallTarget(b.data(), b.size(), kUnpinRva, task_check::kUnpinLockCall), kLock);
  const auto p = FakeFn(0x1000, 0x38, task_check::kPinHelperCall, 0x9000);  // forwards
  EXPECT_EQ(CallTarget(p.data(), p.size(), 0x1000, task_check::kPinHelperCall), 0x9000u);
  EXPECT_FALSE(CallTarget(b.data(), b.size(), kUnpinRva, 0x10));                 // not an E8
  EXPECT_FALSE(CallTarget(b.data(), task_check::kUnpinLockCall + 3, kUnpinRva, task_check::kUnpinLockCall));
}

TEST(ScriptTaskCheck, RealLayoutPasses) { EXPECT_EQ(Check(GoodPin(), GoodUnpin()), ""); }

TEST(ScriptTaskCheck, UnpinLockCallMustLandOnNativeLockEnter) {
  auto u = FakeFn(kUnpinRva, 0x28, task_check::kUnpinHelperCall, kHelper, task_check::kUnpinLockCall, kLock + 0x10);
  EXPECT_NE(Check(GoodPin(), u), "");
  EXPECT_NE(Check(GoodPin(), GoodUnpin(), std::nullopt), "");  // the lock enter did not resolve
  auto nocall = GoodUnpin();
  nocall[task_check::kUnpinLockCall] = 0x90;
  EXPECT_NE(Check(GoodPin(), nocall), "");
}

TEST(ScriptTaskCheck, HelperCallsMustLandOnTheSameFunction) {
  EXPECT_NE(Check(FakeFn(kPinRva, 0x38, task_check::kPinHelperCall, kHelper + 0x40), GoodUnpin()), "");
  auto nomov = GoodPin();
  nomov[task_check::kPinHelperCall - 4] = 0x03;  // mov edx, 3
  EXPECT_NE(Check(nomov, GoodUnpin()), "");
  auto u = GoodUnpin();
  u[task_check::kUnpinHelperCall - 5] = 0x90;
  EXPECT_NE(Check(GoodPin(), u), "");
}

TEST(ScriptTaskCheck, EntriesAndLengthAreChecked) {
  auto p = GoodPin();
  p[0] = 0xE9;  // a detour jump
  EXPECT_NE(Check(p, GoodUnpin()), "");
  auto shortp = GoodPin();
  shortp.resize(0x40);
  EXPECT_NE(Check(shortp, GoodUnpin()), "");
}
