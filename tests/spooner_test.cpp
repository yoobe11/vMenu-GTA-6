// SPDX-License-Identifier: GPL-3.0-or-later
// Task 8d: the Object Spooner Menu, the one-at-a-time ped spawn, the in-memory spawned list and
// spawn-journal.txt, over a fake queue, a fake invoker and the fake script-task game.
#include <gtest/gtest.h>

#include <bit>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "fake_task_env.h"
#include "features.h"
#include "hashes.h"
#include "invoke.h"
#include "leonida_tables/models.h"
#include "leonida_tables/vehicles.h"
#include "mod_shop.h"
#include "natives.h"
#include "registry.h"
#include "script_task.h"
#include "spawn.h"
#include "spooner.h"
#include "vehicle.h"
#include "vehicle_catalog.h"

using namespace leonida;
using namespace leonida::features;
using leonida::testing::FakeTaskGame;

namespace {

struct Recorded {
  uint64_t hash;
  std::vector<uint64_t> slots;
  EntityHandle pointee;  // DELETE_PED: the handle its pointer argument pointed at, at call time
};

struct Game {
  std::vector<Recorded> calls;
  uint32_t thread = 3;
  EntityHandle me{0x11, 0x22};
  Vector3 coords{100, 200, 30};
  std::map<uint64_t, bool> exists;  // by handle.lo; missing: does not exist
  std::map<uint64_t, bool> sticky;  // DELETE_PED leaves these in the world
  bool model_valid = true, model_ped = true;
  uint64_t task = FakeTaskGame::kTask;
};
Game* g = nullptr;

uint64_t F(float f) { return std::bit_cast<uint32_t>(f); }

bool Invoker(uint64_t hash, NativeArgs& args, uint64_t (&ret)[detail::kRetSlots]) noexcept {
  Recorded r{hash, std::vector<uint64_t>(args.slots(), args.slots() + args.count()), {}};
  if (hash == hash::DELETE_PED) {
    auto* h = reinterpret_cast<EntityHandle*>(args.slots()[0]);
    r.pointee = *h;
    if (!g->sticky[h->lo]) g->exists[h->lo] = false;
  }
  g->calls.push_back(r);
  if (hash == kPlayerPedId) {
    ret[0] = g->me.lo;
    ret[1] = g->me.hi;
  } else if (hash == kGetEntityCoords) {
    ret[0] = F(g->coords.x) | (F(g->coords.y) << 32);
    ret[1] = F(g->coords.z);
  } else if (hash == hash::DOES_ENTITY_EXIST) {
    ret[0] = g->exists[args.slots()[0]];
  } else if (hash == hash::IS_MODEL_VALID) {
    ret[0] = g->model_valid;
  } else if (hash == hash::IS_MODEL_A_PED) {
    ret[0] = g->model_ped;
  } else if (hash == task_hash::GET_ID_OF_THIS_THREAD) {
    ret[0] = g->thread;
  } else if (hash == task_hash::CREATE_PED) {
    ret[0] = g->task;
  }
  return true;
}

// A deferred fake create: the test answers it.
struct FakeCreate {
  int calls = 0;
  uint64_t model = 0;
  Vector3 at;
  float heading = 0;
  std::function<void(EntityHandle)> done;
};

struct Rig {
  FakeTaskGame task_game{task_hash::PED_TASK};
  Game game;
  std::vector<std::function<void()>> jobs;
  uint64_t now = 1000;
  std::vector<std::string> said, lines;
  ScriptTasks tasks{[this](std::function<void()> j) { jobs.push_back(std::move(j)); }, [this] { return now; },
                    [this](std::string_view s) { said.emplace_back(s); }};
  FakeCreate create;
  // Spawn vehicle plan, Task 9: the vehicle spawn the Spooner's car rows and its car delete use. Every model is a
  // vehicle and loaded; create records the request and answers `next_car` (made) in a later Pump; remove records the
  // car and answers in a later Pump, gone unless `car_stays`.
  std::vector<SpawnRequest> requests;
  std::vector<EntityHandle> removed;
  EntityHandle next_car{0x44, 0x45};
  bool car_stays = false;
  VehicleSpawner spawner{CarBackend(), [this](std::function<void()> j) { jobs.push_back(std::move(j)); },
                         [this] { return now; }, [this](std::string_view s) { said.emplace_back(s); }};
  ObjectSpooner sp{tasks, Backend(), [this] { return now; }, [this](std::string_view s) { said.emplace_back(s); },
                   [this](std::string_view s) { lines.emplace_back(s); }, &spawner};
  FeatureRegistry reg{[this](std::function<void()> j) { jobs.push_back(std::move(j)); }};

  PedBackend Backend() {
    PedBackend b;
    b.valid = [this](uint64_t) { return game.model_valid && game.model_ped; };
    b.create = [this](uint64_t model, Vector3 at, float heading, PedSetupFn, std::function<void(EntityHandle)> done) {
      ++create.calls;
      create.model = model;
      create.at = at;
      create.heading = heading;
      create.done = std::move(done);
    };
    return b;
  }
  SpawnBackend CarBackend() {
    SpawnBackend b;
    b.valid = [](uint64_t) { return true; };
    b.request = [](uint64_t) {};
    b.loaded = [](uint64_t) { return true; };
    b.create = [this](const SpawnRequest& req, CarFn fn) {
      requests.push_back(req);
      const EntityHandle car = next_car;
      jobs.push_back([this, car, fn = std::move(fn)] {
        game.exists[car.lo] = true;
        fn(car);
      });
    };
    b.release = [](uint64_t) {};
    b.remove = [this](EntityHandle car, std::function<void(bool)> done) {
      removed.push_back(car);
      jobs.push_back([this, car, done = std::move(done)] {
        if (!car_stays) game.exists[car.lo] = false;
        done(!car_stays);
      });
    };
    return b;
  }
  Rig() {
    g = &game;
    SetInvoker(&Invoker);
    SetTaskEnv(task_game.Env());
  }
  ~Rig() {
    SetTaskEnv({});
    SetInvoker(nullptr);
    g = nullptr;
  }
  void Pump() {
    auto run = std::move(jobs);
    jobs.clear();
    for (auto& j : run) j();
  }
  void Answer(EntityHandle e) {
    auto d = std::move(create.done);
    create.done = {};
    if (e.lo) game.exists[e.lo] = true;
    d(e);
  }
  int Count(uint64_t hash) const {
    int k = 0;
    for (const auto& c : game.calls) k += c.hash == hash;
    return k;
  }
  std::vector<Recorded> Of(uint64_t hash) const {
    std::vector<Recorded> out;
    for (const auto& c : game.calls)
      if (c.hash == hash) out.push_back(c);
    return out;
  }
  bool Said(std::string_view s) const {
    for (const auto& x : said)
      if (x.find(s) != std::string::npos) return true;
    return false;
  }
  void Add(bool approved = kSpawnVehicleApproved) { AddObjectSpoonerMenu(reg, &sp, &spawner, approved); }
  // Pumps until nothing is queued (a row's apply, the spawn's steps, the task's answer, a delete and its answer).
  void Drain() {
    for (int i = 0; i < 20 && !jobs.empty(); ++i) Pump();
    EXPECT_TRUE(jobs.empty());
  }
  void RunRow(std::string_view label, std::string_view page = {}, bool on = false) {
    Change c;
    c.id = reg.Find(label, page);
    ASSERT_NE(c.id, 0) << label;
    c.kind = reg.row(c.id).kind;
    c.on = on;
    reg.OnChange(c);
  }
};

constexpr EntityHandle kA{0xA1, 0xA2}, kB{0xB1, 0xB2}, kC{0xC1, 0xC2};

// A new, empty directory under %TEMP% for this run (unique: a virus scanner may still hold an old one).
std::filesystem::path FreshDir(const char* name) {
  const auto tick = std::chrono::steady_clock::now().time_since_epoch().count();
  const auto dir = std::filesystem::temp_directory_path() / (std::string(name) + "-" + std::to_string(tick));
  std::filesystem::create_directories(dir);
  return dir;
}

std::string Hex16(uint64_t v) {
  char b[24];
  std::snprintf(b, sizeof b, "%016llx", static_cast<unsigned long long>(v));
  return b;
}

}  // namespace

// ---- ScriptTasks::OnOwner (Worldsmith's call_in(0, has_ped_task)) ----

TEST(ScriptTaskOwner, RunsOnlyWhereTheTypeIsOwnedAndGivesUp) {
  Rig r;
  int ran = 0, missed = 0;
  r.task_game.SetOwned(0x9999);
  r.tasks.OnOwner(task_hash::PED_TASK, [&] { ++ran; }, [&] { ++missed; });
  r.Pump();
  EXPECT_EQ(ran, 0);
  r.task_game.SetOwned(task_hash::PED_TASK);
  r.Pump();
  EXPECT_EQ(ran, 1);
  EXPECT_TRUE(r.jobs.empty());
  r.task_game.SetOwned(0x9999);
  r.tasks.OnOwner(task_hash::PED_TASK, [&] { ++ran; }, [&] { ++missed; });
  r.now += ScriptTasks::kStartWaitMs;
  r.Pump();
  EXPECT_EQ(ran, 1);
  EXPECT_EQ(missed, 1);
  EXPECT_TRUE(r.jobs.empty());
}

// ---- spawn-journal.txt ----

TEST(SpawnJournalFile, AppendsTryAndOkLinesLikeWorldsmith) {
  const auto dir = FreshDir("leonida-8d-journal");
  SpawnJournalFile f(dir / "spawn-journal.txt");
  f.Try(kSoldierModel);
  f.Ok(kSoldierModel);
  std::ifstream in(dir / "spawn-journal.txt");
  std::stringstream ss;
  ss << in.rdbuf();
  EXPECT_EQ(ss.str(), "try 3fdca8bfd9f800ae\nok 3fdca8bfd9f800ae\n");
  std::error_code ec;
  std::filesystem::remove_all(dir, ec);  // best effort (a scanner may still hold the file)
}

TEST(SpawnJournalFile, IsBoundedByMovingTheFullFileAside) {
  const auto dir = FreshDir("leonida-8d-journal-bound");
  SpawnJournalFile f(dir / "spawn-journal.txt", 100);
  for (int i = 0; i < 20; ++i) f.Try(uint64_t(i));  // 21 bytes a line
  EXPECT_LE(std::filesystem::file_size(dir / "spawn-journal.txt"), 100u);
  EXPECT_TRUE(std::filesystem::exists(dir / "spawn-journal.old.txt"));
  EXPECT_LE(std::filesystem::file_size(dir / "spawn-journal.old.txt"), 100u);
  {
    std::ifstream in(dir / "spawn-journal.txt");
    std::string last, line;
    while (std::getline(in, line)) last = line;
    EXPECT_EQ(last, "try " + Hex16(19));  // the newest line is always kept
  }
  std::error_code ec;
  std::filesystem::remove_all(dir, ec);  // best effort (a scanner may still hold the file)
}

TEST(SpawnJournalFile, NoPathWritesNothing) {
  SpawnJournalFile f;
  f.Try(1);  // must not throw or create anything
  EXPECT_TRUE(f.path().empty());
}

// ---- the ped spawn state machine ----

TEST(PedSpawn, OneAtATimeTryOkAndRecord) {
  Rig r;
  EXPECT_EQ(r.sp.SpawnPed(kSoldierModel, SpawnKind::Ped, {1, 2, 3}, 90), PedSpawnResult::Started);
  EXPECT_TRUE(r.sp.busy());
  EXPECT_EQ(r.lines, std::vector<std::string>{"try 3fdca8bfd9f800ae"});
  EXPECT_EQ(r.create.calls, 1);
  EXPECT_EQ(r.create.model, kSoldierModel);
  EXPECT_EQ(r.sp.SpawnPed(kSoldierModel, SpawnKind::Ped, {}, 0), PedSpawnResult::Busy);
  EXPECT_TRUE(r.Said(kPedStillSpawning));
  EXPECT_EQ(r.create.calls, 1);
  r.Answer(kA);
  EXPECT_FALSE(r.sp.busy());
  EXPECT_EQ(r.lines, (std::vector<std::string>{"try 3fdca8bfd9f800ae", "ok 3fdca8bfd9f800ae"}));
  ASSERT_EQ(r.sp.entries().size(), 1u);
  EXPECT_EQ(r.sp.entries()[0].handle, kA);
  EXPECT_EQ(r.sp.entries()[0].model, kSoldierModel);
  EXPECT_EQ(r.sp.entries()[0].kind, SpawnKind::Ped);
  EXPECT_EQ(r.sp.SpawnPed(kSoldierModel, SpawnKind::Animal, {}, 0), PedSpawnResult::Started);
}

TEST(PedSpawn, InvalidModelIsRefusedBeforeAnyCreate) {
  Rig r;
  r.game.model_ped = false;
  EXPECT_EQ(r.sp.SpawnPed(1, SpawnKind::Ped, {}, 0), PedSpawnResult::Invalid);
  EXPECT_TRUE(r.Said(kPedNotValid));
  EXPECT_EQ(r.create.calls, 0);
  EXPECT_TRUE(r.lines.empty());
  EXPECT_FALSE(r.sp.busy());
}

TEST(PedSpawn, NoPedIsJournaledOkButNotRecorded) {
  Rig r;
  r.sp.SpawnPed(kSoldierModel, SpawnKind::Ped, {}, 0);
  r.Answer({});
  EXPECT_EQ(r.lines.size(), 2u);
  EXPECT_TRUE(r.sp.entries().empty());
  EXPECT_TRUE(r.Said(kPedNotMade));
  EXPECT_FALSE(r.sp.busy());
}

TEST(PedSpawn, TimeoutLetsTheNextSpawnGoAndALateAnswerIsStillRecorded) {
  Rig r;
  r.sp.SpawnPed(kSoldierModel, SpawnKind::Ped, {}, 0);
  auto first = std::move(r.create.done);
  r.now += ObjectSpooner::kTimeoutMs - 1;
  EXPECT_EQ(r.sp.SpawnPed(kSoldierModel, SpawnKind::Ped, {}, 0), PedSpawnResult::Busy);
  r.now += 1;
  EXPECT_FALSE(r.sp.busy());
  EXPECT_EQ(r.sp.SpawnPed(kSoldierModel, SpawnKind::Ped, {}, 0), PedSpawnResult::Started);
  r.game.exists[kB.lo] = true;
  first(kB);  // the first ped did come: it is the mod's, so it is listed; the second still spawns
  EXPECT_TRUE(r.sp.busy());
  ASSERT_EQ(r.sp.entries().size(), 1u);
  EXPECT_EQ(r.sp.entries()[0].handle, kB);
}

TEST(PedSpawn, TasksAbandonClearsBusy) {
  Rig r;
  r.sp.SpawnPed(kSoldierModel, SpawnKind::Ped, {}, 0);
  r.tasks.Abandon();
  EXPECT_FALSE(r.sp.busy());
  EXPECT_EQ(r.sp.SpawnPed(kSoldierModel, SpawnKind::Ped, {}, 0), PedSpawnResult::Started);
}

TEST(PedSpawn, AbandonForgetsWithoutDeletingAndDropsALateAnswer) {
  Rig r;
  r.sp.Record(kA, 7, SpawnKind::Ped);
  r.sp.SpawnPed(kSoldierModel, SpawnKind::Ped, {}, 0);
  auto late = std::move(r.create.done);
  r.game.calls.clear();
  r.sp.Abandon();
  EXPECT_TRUE(r.sp.entries().empty());
  EXPECT_FALSE(r.sp.busy());
  EXPECT_TRUE(r.game.calls.empty());  // no native: nothing deleted, nothing frozen
  late(kB);
  EXPECT_TRUE(r.sp.entries().empty());
}

TEST(PedSpawn, AbandonJournalsEveryCreateStillUnderWayAsAbandoned) {
  Rig r;
  r.sp.Abandon();  // nothing under way: nothing journaled
  EXPECT_TRUE(r.lines.empty());
  r.sp.SpawnPed(kSoldierModel, SpawnKind::Ped, {}, 0);
  auto first = std::move(r.create.done);
  r.now += ObjectSpooner::kTimeoutMs;  // the safety net lets a second spawn start; the first is still open
  r.sp.SpawnPed(7, SpawnKind::Animal, {}, 0);
  r.sp.Abandon();
  EXPECT_EQ(r.lines, (std::vector<std::string>{"try 3fdca8bfd9f800ae", "try 0000000000000007",
                                               "abandoned 3fdca8bfd9f800ae", "abandoned 0000000000000007"}));
  first(kA);  // a late answer after the unload: no "ok", nothing listed
  r.Answer(kB);
  EXPECT_EQ(r.lines.size(), 4u);
  EXPECT_TRUE(r.sp.entries().empty());
  r.sp.Abandon();  // already closed: not journaled twice
  EXPECT_EQ(r.lines.size(), 4u);
}

TEST(PedSpawn, AnAnsweredSpawnIsNotJournaledAsAbandoned) {
  Rig r;
  r.sp.SpawnPed(kSoldierModel, SpawnKind::Ped, {}, 0);
  r.Answer(kA);
  r.sp.Abandon();
  EXPECT_EQ(r.lines, (std::vector<std::string>{"try 3fdca8bfd9f800ae", "ok 3fdca8bfd9f800ae"}));
}

TEST(PedSpawn, TheTimeoutIsOnlyASafetyNetAboveTheScriptTaskWorstCase) {
  // 5 s to start + 300 owning-thread polls up to 5 s apart + 5 s.
  EXPECT_EQ(ScriptTasksWorstCaseMs(), 5000u * 302u);
  EXPECT_GT(ObjectSpooner::kTimeoutMs, ScriptTasksWorstCaseMs());
  Rig r;
  r.sp.SpawnPed(kSoldierModel, SpawnKind::Ped, {}, 0);
  r.now += ScriptTasksWorstCaseMs();
  EXPECT_TRUE(r.sp.busy());  // still waiting for the answer the script-task path always gives
  r.Answer(kA);
  EXPECT_FALSE(r.sp.busy());
}

TEST(PedSpawn, AFrozenSpoonerDoesNotFreezeANewPedThatIsAlreadyGone) {
  Rig r;
  r.sp.SetFreeze(true);
  r.sp.SpawnPed(kSoldierModel, SpawnKind::Ped, {}, 0);
  auto done = std::move(r.create.done);
  r.game.exists[kA.lo] = false;  // made, then gone before the answer was handled
  done(kA);
  EXPECT_EQ(r.Count(hash::FREEZE_ENTITY_POSITION), 0);
  ASSERT_EQ(r.Of(hash::DOES_ENTITY_EXIST).size(), 1u);
  EXPECT_EQ(r.Of(hash::DOES_ENTITY_EXIST)[0].slots, (std::vector<uint64_t>{kA.lo, kA.hi}));
}

TEST(PedSpawn, UnavailableWithoutABackend) {
  Rig r;
  ObjectSpooner none{r.tasks, PedBackend{}, [&] { return r.now; }, [&](std::string_view s) { r.said.emplace_back(s); },
                     {}};
  EXPECT_EQ(none.SpawnPed(1, SpawnKind::Ped, {}, 0), PedSpawnResult::Unavailable);
  EXPECT_TRUE(r.Said(kNoScriptTask));
}

TEST(PedSpawn, WorldsmithBackendChecksTheModelAndRunsCreatePed) {
  Rig r;
  const PedBackend b = WorldsmithPedBackend(r.tasks);
  ASSERT_TRUE(b.complete());
  EXPECT_TRUE(b.valid(kSoldierModel));
  ASSERT_EQ(r.Of(hash::IS_MODEL_VALID).size(), 1u);
  EXPECT_EQ(r.Of(hash::IS_MODEL_VALID)[0].slots, std::vector<uint64_t>{kSoldierModel});
  ASSERT_EQ(r.Of(hash::IS_MODEL_A_PED).size(), 1u);
  EXPECT_EQ(r.Of(hash::IS_MODEL_A_PED)[0].slots, std::vector<uint64_t>{kSoldierModel});
  r.game.model_valid = false;
  EXPECT_FALSE(b.valid(kSoldierModel));
  EntityHandle got{9, 9};
  b.create(kSoldierModel, {1, 2, 3}, 90.0f, {}, [&](EntityHandle e) { got = e; });
  r.Pump();
  const auto creates = r.Of(task_hash::CREATE_PED);
  ASSERT_EQ(creates.size(), 1u);
  EXPECT_EQ(creates[0].slots, PedCells(kSoldierModel, {1, 2, 3}, 90.0f, FakeTaskGame::kToken));
  r.task_game.Finish(0, kC);
  r.Pump();
  r.Pump();
  EXPECT_EQ(got, kC);
}

// ---- the spawned list: delete and freeze ----

TEST(SpawnedList, DeleteLastSkipsGoneEntitiesAndUsesWorldsmithsSequence) {
  Rig r;
  r.sp.Record(kA, 1, SpawnKind::Ped);
  r.sp.Record(kB, 2, SpawnKind::Ped);
  r.sp.Record(kC, 3, SpawnKind::Animal);
  r.game.exists = {{kA.lo, true}, {kB.lo, true}};  // kC is gone already
  r.sp.DeleteLast();
  EXPECT_EQ(r.Count(hash::DELETE_PED), 0);  // nothing before a Pump
  r.Pump();
  // people.rs delete: SET_ENTITY_AS_MISSION_ENTITY (ped, 1, 1), DELETE_PED (&ped), DOES_ENTITY_EXIST.
  const auto mission = r.Of(hash::SET_ENTITY_AS_MISSION_ENTITY);
  ASSERT_EQ(mission.size(), 1u);
  EXPECT_EQ(mission[0].slots, (std::vector<uint64_t>{kB.lo, kB.hi, 1, 1}));
  const auto del = r.Of(hash::DELETE_PED);
  ASSERT_EQ(del.size(), 1u);
  EXPECT_EQ(del[0].slots.size(), 1u);
  EXPECT_EQ(del[0].pointee, kB);
  ASSERT_EQ(r.sp.entries().size(), 1u);
  EXPECT_EQ(r.sp.entries()[0].handle, kA);
  EXPECT_TRUE(r.jobs.empty());
}

TEST(SpawnedList, DeleteRunsOnlyOnAThreadThatOwnsThePedTask) {
  Rig r;
  r.sp.Record(kA, 1, SpawnKind::Ped);
  r.game.exists[kA.lo] = true;
  r.task_game.SetOwned(0x9999);
  r.sp.DeleteAll();
  r.Pump();
  r.Pump();
  EXPECT_EQ(r.Count(hash::DELETE_PED), 0);
  r.task_game.SetOwned(task_hash::PED_TASK);
  r.Pump();
  EXPECT_EQ(r.Count(hash::DELETE_PED), 1);
  EXPECT_TRUE(r.sp.entries().empty());
}

TEST(SpawnedList, DeleteAllKeepsAPedThatIsStillThere) {
  Rig r;
  r.sp.Record(kA, 1, SpawnKind::Ped);
  r.sp.Record(kB, 2, SpawnKind::Animal);
  r.sp.Record(kC, 3, SpawnKind::Ped);
  r.game.exists = {{kA.lo, true}, {kB.lo, true}, {kC.lo, false}};
  r.game.sticky[kA.lo] = true;
  r.sp.DeleteAll();
  r.Pump();
  EXPECT_EQ(r.Count(hash::DELETE_PED), 2);  // kC was gone: no delete
  ASSERT_EQ(r.sp.entries().size(), 1u);
  EXPECT_EQ(r.sp.entries()[0].handle, kA);
  EXPECT_TRUE(r.Said("still there"));
}

TEST(SpawnedList, DeleteKindTouchesOnlyThatKind) {
  Rig r;
  r.sp.Record(kA, 1, SpawnKind::Ped);
  r.sp.Record(kB, 2, SpawnKind::Animal);
  r.game.exists = {{kA.lo, true}, {kB.lo, true}};
  r.sp.DeleteKind(SpawnKind::Animal);
  r.Pump();
  const auto del = r.Of(hash::DELETE_PED);
  ASSERT_EQ(del.size(), 1u);
  EXPECT_EQ(del[0].pointee, kB);
  ASSERT_EQ(r.sp.entries().size(), 1u);
  EXPECT_EQ(r.sp.entries()[0].handle, kA);
}

TEST(SpawnedList, NothingListedNothingQueued) {
  Rig r;
  r.sp.DeleteLast();
  r.sp.DeleteAll();
  r.sp.DeleteKind(SpawnKind::Animal);
  EXPECT_TRUE(r.jobs.empty());
  EXPECT_TRUE(r.Said(kNothingSpawned));
}

TEST(SpawnedList, FreezeExistingOnesAndNewOnesAndLetThemGo) {
  Rig r;
  r.sp.Record(kA, 1, SpawnKind::Ped);
  r.sp.Record(kB, 2, SpawnKind::Ped);
  r.game.exists = {{kA.lo, true}, {kB.lo, false}};
  r.sp.SetFreeze(true);
  auto fr = r.Of(hash::FREEZE_ENTITY_POSITION);
  ASSERT_EQ(fr.size(), 1u);  // kB is gone: skipped (and dropped)
  EXPECT_EQ(fr[0].slots, (std::vector<uint64_t>{kA.lo, kA.hi, 1}));
  EXPECT_EQ(r.sp.entries().size(), 1u);
  r.sp.SpawnPed(kSoldierModel, SpawnKind::Ped, {}, 0);
  r.Answer(kC);  // made while Freeze is on: frozen
  fr = r.Of(hash::FREEZE_ENTITY_POSITION);
  ASSERT_EQ(fr.size(), 2u);
  EXPECT_EQ(fr[1].slots, (std::vector<uint64_t>{kC.lo, kC.hi, 1}));
  r.sp.SetFreeze(false);
  fr = r.Of(hash::FREEZE_ENTITY_POSITION);
  ASSERT_EQ(fr.size(), 4u);
  EXPECT_EQ(fr[2].slots, (std::vector<uint64_t>{kA.lo, kA.hi, 0}));
  EXPECT_EQ(fr[3].slots, (std::vector<uint64_t>{kC.lo, kC.hi, 0}));
}

// ---- the menu ----

namespace {
std::vector<std::string> Labels(const Page& p) {
  std::vector<std::string> out;
  for (const Item& it : p.items) out.push_back(it.label);
  return out;
}
const Page& SubPage(const Menu& m, const Page& parent, std::string_view label) {
  for (const Item& it : parent.items)
    if (it.label == label) return m.GetPage(it.target);
  ADD_FAILURE() << "no submenu " << label;
  return m.GetPage(0);
}
std::string Na(std::string s) { return s + std::string(kUnavailableSuffix); }
// Task 4: a model category's submenu label, "<name> (<count>)" (menu 0xa2962-0xa297f).
std::string CategoryLabel(const leonida_tables::Category& c) {
  return std::string(c.title) + " (" + std::to_string(c.count) + ")";
}
}  // namespace

TEST(ObjectSpoonerMenu, RowsAreLeonidasInLeonidasOrder) {
  Rig r;
  r.Add(false);  // the gate shut: the rows as they were before the user's OK (kSpawnVehicleApproved)
  // Part C's 31 rows, of which Peds & animals is a real page here (Task 4): Leonida's 1,664 models in place of the one
  // Peds & animals row's former content, Worldsmith's soldier. Spawn vehicle plan, Task 9: Spawn Vehicle's placeholder
  // became Leonida's 327 vehicle rows (24 class pages), and Spawn a trailer's its 28 Trailers rows.
  ASSERT_EQ(r.reg.size(), 31u - 1u + 1664u - 1u + 327u - 1u + 28u);
  for (size_t id = 1; id <= r.reg.size(); ++id) {
    const RowSpec& s = r.reg.row(int(id));
    EXPECT_EQ(s.path.front(), "Object Spooner Menu") << s.label;
    EXPECT_TRUE(s.available() == bool(s.apply)) << s.label;
  }
  Menu m = BuildMenu(r.reg);
  const Page& os = SubPage(m, m.GetPage(0), "Object Spooner Menu");
  EXPECT_EQ(Labels(os), (std::vector<std::string>{"Spawn Entity Into World", Na("Manage Entity Database"),
                                                  "Remove Entities", "Extras", "Settings", Na("Saved maps (XML)"),
                                                  Na("Saved vehicles (XML)"), "Towing"}));
  const Page& spawn = SubPage(m, os, "Spawn Entity Into World");
  EXPECT_EQ(Labels(spawn), (std::vector<std::string>{Na("Favourite objects"), Na("All objects"),
                                                     Na("Type object name"), "Peds & animals",
                                                     Na("Type ped / animal name"), "Spawn Vehicle"}));
  EXPECT_EQ(Labels(SubPage(m, spawn, "Peds & animals")).size(), 17u);  // the model categories (below)
  std::vector<std::string> classes;
  for (const auto& c : leonida_tables::kVehicleClasses) classes.push_back(VehicleClassLabel(c));
  ASSERT_EQ(classes.size(), 24u);
  EXPECT_EQ(Labels(SubPage(m, spawn, "Spawn Vehicle")), classes);
  EXPECT_EQ(Labels(SubPage(m, os, "Remove Entities")),
            (std::vector<std::string>{"Delete last object", "Delete all objects", "Delete spawned animals",
                                      Na("Remove leftover map icons (50 m)"), "Delete everything spawned"}));
  EXPECT_EQ(Labels(SubPage(m, os, "Extras")),
            (std::vector<std::string>{Na("Cash in bag"), Na("Drop stash bag"), Na("Animal"), Na("Spawn animal"),
                                      Na("Raining animals"), Na("Rain max count")}));
  EXPECT_EQ(Labels(SubPage(m, os, "Settings")),
            (std::vector<std::string>{"Freeze spawned objects", Na("Show spawned on map")}));
  EXPECT_EQ(Labels(SubPage(m, os, "Towing")),
            (std::vector<std::string>{Na("Attach nearest trailer"), Na("Detach trailer"), "Spawn a trailer",
                                      Na("Tow hook"), Na("Tow hook (large)"), Na("Tow hook (small)"),
                                      Na("Tow hook (extra small)"), Na("Airport tow bar 1"),
                                      Na("Airport tow bar 2")}));
  const auto trailers = Labels(SubPage(m, SubPage(m, os, "Towing"), "Spawn a trailer"));
  ASSERT_EQ(trailers.size(), 28u);
  EXPECT_EQ(trailers.front(), Na("Advert Trailer"));  // greyed with the gate shut
}

// Task 4 (Leonida's tables): Peds & animals is Leonida's page 0x4a: the 17 model categories (menu table 0xfb5e0) as
// submenus "<name> (<count>)", each listing its models (page 0x4b) in Leonida's order, labelled with LDT1 string 0.
TEST(ObjectSpoonerMenu, PedsPageListsLeonidasPeds) {
  Rig r;
  r.Add();
  Menu m = BuildMenu(r.reg);
  const Page& os = SubPage(m, m.GetPage(0), "Object Spooner Menu");
  const Page& peds = SubPage(m, SubPage(m, os, "Spawn Entity Into World"), "Peds & animals");
  std::vector<std::string> want;
  for (const leonida_tables::Category& c : leonida_tables::kModelCategories) want.push_back(CategoryLabel(c));
  EXPECT_EQ(Labels(peds), want);  // no Favorites row on this page (Leonida's page 0x4a has 17 rows)
  EXPECT_EQ(want.front(), "Main Characters (2)");
  EXPECT_EQ(want.back(), "Pedestrians: Women (119)");
  size_t rows = 0;
  for (const leonida_tables::Category& c : leonida_tables::kModelCategories) {
    const Page& page = SubPage(m, peds, CategoryLabel(c));
    std::vector<std::string> labels;
    for (uint32_t i = 0; i < c.count; ++i) labels.push_back(leonida_tables::kModels[c.first + i].label);
    EXPECT_EQ(Labels(page), labels) << c.title;  // every row works (no "not available" suffix)
    rows += page.items.size();
  }
  EXPECT_EQ(rows, 1664u);
  // Worldsmith's soldier (people.rs SOLDIER) is Leonida's model 672, "Navy Combat (M)".
  EXPECT_EQ(leonida_tables::kModels[672].model, kSoldierModel);
  EXPECT_NE(r.reg.Find("Navy Combat (M)", "Police & Uniformed Services (151)"), 0);
  EXPECT_EQ(r.reg.Find("soldier"), 0);
}

// The first and last rows of the page and an animal: SpawnPed with the row's exact key, as the soldier row did.
TEST(ObjectSpoonerMenu, PedRowSpawnsThatModel) {
  const std::pair<size_t, const char*> cases[] = {
      {0, "Main Characters (2)"}, {391, "Animals: Dogs (43)"}, {1663, "Pedestrians: Women (119)"}};
  for (const auto& [i, page] : cases) {
    Rig r;
    r.Add();
    const leonida_tables::PedModel& want = leonida_tables::kModels[i];
    r.RunRow(want.label, page);
    r.Pump();
    ASSERT_EQ(r.create.calls, 1) << i;
    EXPECT_EQ(r.create.model, want.model) << i;
    EXPECT_FLOAT_EQ(r.create.at.x, 103);
    EXPECT_FLOAT_EQ(r.create.at.y, 200);
    EXPECT_FLOAT_EQ(r.create.at.z, 30);
    EXPECT_FLOAT_EQ(r.create.heading, 90);
    r.Answer(kA);
    ASSERT_EQ(r.sp.entries().size(), 1u) << i;
    EXPECT_EQ(r.sp.entries()[0].model, want.model) << i;
    EXPECT_EQ(r.sp.entries()[0].kind, SpawnKind::Ped) << i;  // the soldier row's kind; Remove Entities deletes it
  }
  EXPECT_EQ(leonida_tables::kModels[0].model, 0x6B13B6B43F959856ull);
  EXPECT_EQ(leonida_tables::kModels[391].model, 0xF214BEDDCCA5D317ull);
  EXPECT_EQ(leonida_tables::kModels[1663].model, 0x201823EAD37CAABAull);
}

TEST(ObjectSpoonerMenu, GreyedReasonsNameLeonidasCalls) {  // Task 7 (Part G)
  Rig r;
  r.Add();
  auto why = [&](std::string_view l) { return r.reg.row(r.reg.Find(l)).unavailable; };
  EXPECT_NE(why("Show spawned on map").find("ps5:0x6d13090"), std::string::npos);
  EXPECT_NE(why("Show spawned on map").find("REMOVE_BLIP"), std::string::npos);
  EXPECT_NE(why("Remove leftover map icons (50 m)").find("no Leonida call site"), std::string::npos);
  EXPECT_NE(why("Drop stash bag").find("CREATE_PICKUP"), std::string::npos);
  // Fix round 1: the blocker is Leonida's own spawn natives, not the key table (Worldsmith's soldier key is record
  // 672 of menu 0xea750, at 0xec6d0).
  EXPECT_NE(why("Spawn animal").find("ps5:0x6cd1e10"), std::string::npos);
  EXPECT_NE(why("Spawn animal").find("not identified"), std::string::npos);
  EXPECT_NE(why("Spawn animal").find("record 672"), std::string::npos);
}

TEST(ObjectSpoonerMenu, ShapesAreTheMenuImages) {
  Rig r;
  r.Add();
  // menu.elf records (8b method): int a = min | max << 32, b = step, default = the variable's
  // initial value; list count = (a >> 32) + 1, strings through the pointer array at c.
  const RowSpec& cash = r.reg.row(r.reg.Find("Cash in bag"));  // var 0x11902c = 10000
  EXPECT_EQ(cash.kind, ItemKind::Slider);
  EXPECT_EQ(cash.min, 1000);
  EXPECT_EQ(cash.max, 1000000);
  EXPECT_EQ(cash.step, 1000);
  EXPECT_EQ(cash.init.value, 10000);
  const RowSpec& rain = r.reg.row(r.reg.Find("Rain max count"));  // var 0x119030 = 16
  EXPECT_EQ(rain.kind, ItemKind::Slider);
  EXPECT_EQ(rain.min, 4);
  EXPECT_EQ(rain.max, 30);
  EXPECT_EQ(rain.step, 2);
  EXPECT_EQ(rain.init.value, 16);
  const RowSpec& animal = r.reg.row(r.reg.Find("Animal"));  // c = 0xc9df0, a >> 32 = 6
  EXPECT_EQ(animal.kind, ItemKind::List);
  EXPECT_EQ(animal.options,
            (std::vector<std::string>{"Dogs", "Cats", "Birds", "Sea life", "Reptiles", "Farm", "Wild"}));
  EXPECT_EQ(animal.init.index, 0u);
  const RowSpec& raining = r.reg.row(r.reg.Find("Raining animals"));
  EXPECT_EQ(raining.kind, ItemKind::Toggle);
  EXPECT_FALSE(raining.init.on);  // bss
  const RowSpec& freeze = r.reg.row(r.reg.Find("Freeze spawned objects"));
  EXPECT_EQ(freeze.kind, ItemKind::Toggle);
  EXPECT_EQ(freeze.config_key, "settingsFreezeSpawnedObjects");
  EXPECT_FALSE(freeze.init.on);  // bss
  const RowSpec& map = r.reg.row(r.reg.Find("Show spawned on map"));
  EXPECT_EQ(map.config_key, "settingsShowSpawnedOnMap");
  EXPECT_TRUE(map.init.on);  // var 0x119034 = 1
}

TEST(ObjectSpoonerMenu, DisabledRowsEnqueueNothingAndCarryReasons) {
  Rig r;
  r.Add(false);  // the gate shut: the rows as they were before the user's OK (kSpawnVehicleApproved)
  for (size_t id = 1; id <= r.reg.size(); ++id) {
    const RowSpec& s = r.reg.row(int(id));
    if (s.available()) continue;
    EXPECT_FALSE(s.unavailable.empty());
    Change c;
    c.id = int(id);
    c.kind = s.kind;
    c.on = true;
    c.index = 1;
    r.reg.OnChange(c);
  }
  EXPECT_TRUE(r.jobs.empty());
  EXPECT_EQ(r.reg.row(r.reg.Find("Tow hook")).unavailable, std::string(kPropSpawnUnavailable));
  EXPECT_NE(r.reg.row(r.reg.Find("Favourite objects")).unavailable.find(std::string(kPropSpawnUnavailable)),
            std::string::npos);
  EXPECT_NE(r.reg.row(r.reg.Find("Type ped / animal name")).unavailable.find("text entry"), std::string::npos);
  EXPECT_EQ(r.reg.row(r.reg.Find("Emerus", "Super (7)")).unavailable, std::string(kSpawnAwaitingApproval));
}

TEST(ObjectSpoonerMenu, SoldierSpawnsBesideThePlayerAsWorldsmithPlacesIt) {
  Rig r;
  r.Add();
  r.RunRow("Navy Combat (M)", "Police & Uniformed Services (151)");  // Worldsmith's soldier, Leonida's model 672
  r.Pump();
  ASSERT_EQ(r.create.calls, 1);
  EXPECT_EQ(r.create.model, kSoldierModel);
  // people.rs spot(p, 0): 3 m along +x, heading 90; the ground probe is not ported, so z is the
  // player's (Worldsmith's fallback).
  EXPECT_FLOAT_EQ(r.create.at.x, 103);
  EXPECT_FLOAT_EQ(r.create.at.y, 200);
  EXPECT_FLOAT_EQ(r.create.at.z, 30);
  EXPECT_FLOAT_EQ(r.create.heading, 90);
  const auto coords = r.Of(kGetEntityCoords);
  ASSERT_EQ(coords.size(), 1u);
  EXPECT_EQ(coords[0].slots, (std::vector<uint64_t>{r.game.me.lo, r.game.me.hi, 0}));
  r.RunRow("Lucia Caminos", "Main Characters (2)");  // another model while one is spawning: refused
  r.Pump();
  EXPECT_EQ(r.create.calls, 1);
  EXPECT_TRUE(r.Said(kPedStillSpawning));
}

TEST(ObjectSpoonerMenu, NoPlayerNoSpawn) {
  Rig r;
  r.game.me = {};
  r.Add();
  r.RunRow("Navy Combat (M)", "Police & Uniformed Services (151)");
  r.Pump();
  EXPECT_EQ(r.create.calls, 0);
}

TEST(ObjectSpoonerMenu, RemoveRowsUseTheList) {
  Rig r;
  r.Add();
  r.sp.Record(kA, 1, SpawnKind::Ped);
  r.sp.Record(kB, 2, SpawnKind::Animal);
  r.sp.Record(kC, 3, SpawnKind::Ped);
  r.game.exists = {{kA.lo, true}, {kB.lo, true}, {kC.lo, true}};
  r.RunRow("Delete last object");
  r.Pump();  // the row's apply
  r.Pump();  // the delete, on a PED_TASK thread
  ASSERT_EQ(r.Of(hash::DELETE_PED).size(), 1u);
  EXPECT_EQ(r.Of(hash::DELETE_PED)[0].pointee, kC);
  r.RunRow("Delete spawned animals");
  r.Pump();
  r.Pump();
  ASSERT_EQ(r.Of(hash::DELETE_PED).size(), 2u);
  EXPECT_EQ(r.Of(hash::DELETE_PED)[1].pointee, kB);
  r.RunRow("Delete everything spawned");
  r.Pump();
  r.Pump();
  EXPECT_EQ(r.Of(hash::DELETE_PED).size(), 3u);
  EXPECT_TRUE(r.sp.entries().empty());
  r.sp.Record(kA, 1, SpawnKind::Ped);
  r.game.exists[kA.lo] = true;
  r.RunRow("Delete all objects");
  r.Pump();
  r.Pump();
  EXPECT_EQ(r.Of(hash::DELETE_PED).size(), 4u);
  EXPECT_TRUE(r.sp.entries().empty());
}

// Task 8f2 fix 1: bodyguards share the spawned list, but only Delete everything spawned (Leonida's
// catch-all, XML_COMMUNITY.md:118-119) and the Bodyguard Menu touch them.
TEST(ObjectSpoonerMenu, ObjectRowsSpareBodyguardsAndDeleteEverythingTakesThem) {
  Rig r;
  r.Add();
  constexpr EntityHandle kG{0xD1, 0xD2};
  r.sp.Record(kA, 1, SpawnKind::Ped);
  r.sp.Record(kG, 2, SpawnKind::Bodyguard);
  r.game.exists = {{kA.lo, true}, {kG.lo, true}};
  r.RunRow("Delete last object");  // the newest entry is the guard: the newest object (kA) goes
  r.Pump();
  r.Pump();
  ASSERT_EQ(r.Of(hash::DELETE_PED).size(), 1u);
  EXPECT_EQ(r.Of(hash::DELETE_PED)[0].pointee, kA);
  r.said.clear();
  r.RunRow("Delete all objects");  // only the guard is left: nothing for this row
  r.Pump();
  EXPECT_TRUE(r.jobs.empty());
  EXPECT_TRUE(r.Said(kNothingSpawned));
  r.RunRow("Delete last object");
  r.Pump();
  EXPECT_TRUE(r.jobs.empty());
  ASSERT_EQ(r.sp.entries().size(), 1u);
  r.RunRow("Delete everything spawned");
  r.Pump();
  r.Pump();
  ASSERT_EQ(r.Of(hash::DELETE_PED).size(), 2u);
  EXPECT_EQ(r.Of(hash::DELETE_PED)[1].pointee, kG);
  EXPECT_TRUE(r.sp.entries().empty());
}

TEST(ObjectSpoonerMenu, FreezeSparesBodyguardsOldAndNew) {
  Rig r;
  constexpr EntityHandle kG{0xD1, 0xD2};
  r.sp.Record(kA, 1, SpawnKind::Ped);
  r.sp.Record(kG, 2, SpawnKind::Bodyguard);
  r.game.exists = {{kA.lo, true}, {kG.lo, true}};
  r.sp.SetFreeze(true);
  auto fr = r.Of(hash::FREEZE_ENTITY_POSITION);
  ASSERT_EQ(fr.size(), 1u);
  EXPECT_EQ(fr[0].slots, (std::vector<uint64_t>{kA.lo, kA.hi, 1}));
  r.sp.SpawnPed(kSoldierModel, SpawnKind::Bodyguard, {}, 0);
  r.Answer(kC);  // a guard made while Freeze is on: not frozen (it must move and fight)
  EXPECT_EQ(r.Of(hash::FREEZE_ENTITY_POSITION).size(), 1u);
  r.sp.SetFreeze(false);
  fr = r.Of(hash::FREEZE_ENTITY_POSITION);
  ASSERT_EQ(fr.size(), 2u);
  EXPECT_EQ(fr[1].slots, (std::vector<uint64_t>{kA.lo, kA.hi, 0}));
}

TEST(SpawnedList, DeleteEntitiesTakesExactlyThoseHandles) {
  Rig r;
  r.sp.Record(kA, 1, SpawnKind::Bodyguard);
  r.sp.Record(kB, 2, SpawnKind::Bodyguard);
  r.game.exists = {{kA.lo, true}, {kB.lo, true}};
  r.sp.DeleteEntities({kA});
  r.sp.Record(kC, 3, SpawnKind::Bodyguard);  // recorded before the delete runs: not taken
  r.game.exists[kC.lo] = true;
  r.Pump();
  ASSERT_EQ(r.Of(hash::DELETE_PED).size(), 1u);
  EXPECT_EQ(r.Of(hash::DELETE_PED)[0].pointee, kA);
  ASSERT_EQ(r.sp.entries().size(), 2u);
}

TEST(ObjectSpoonerMenu, FreezeToggleRestoresAndResetAllCoversIt) {
  Rig r;
  r.Add();
  r.sp.Record(kA, 1, SpawnKind::Ped);
  r.game.exists[kA.lo] = true;
  r.RunRow("Freeze spawned objects", "Settings", true);
  r.Pump();
  EXPECT_TRUE(r.sp.freeze());
  EXPECT_EQ(r.reg.ResetAll(), 1u);
  EXPECT_FALSE(r.sp.freeze());
  const auto fr = r.Of(hash::FREEZE_ENTITY_POSITION);
  ASSERT_EQ(fr.size(), 2u);
  EXPECT_EQ(fr[1].slots, (std::vector<uint64_t>{kA.lo, kA.hi, 0}));
}

TEST(ObjectSpoonerMenu, WithoutScriptTasksTheSpawnAndListRowsAreGreyed) {
  SetTaskEnv({});
  std::vector<std::function<void()>> jobs;
  FeatureRegistry reg{[&](std::function<void()> j) { jobs.push_back(std::move(j)); }};
  AddObjectSpoonerMenu(reg);
  for (const char* label : {"Navy Combat (M)", "Lucia Caminos", "Yoga Sport (F)", "Delete last object",
                            "Delete all objects", "Delete spawned animals",
                            "Delete everything spawned", "Freeze spawned objects"}) {
    const RowSpec& s = reg.row(reg.Find(label));
    EXPECT_FALSE(s.available()) << label;
    EXPECT_EQ(s.unavailable, std::string(kNoScriptTask)) << label;
  }
  // Spawn vehicle plan, Task 9: approved, the car rows still need the script tasks.
  FeatureRegistry approved{[&](std::function<void()> j) { jobs.push_back(std::move(j)); }};
  AddObjectSpoonerMenu(approved, nullptr, nullptr, /*approved=*/true);
  for (const auto& [label, page] : {std::pair{"Emerus", "Super (7)"}, std::pair{"Advert Trailer", "Spawn a trailer"}}) {
    const RowSpec& s = approved.row(approved.Find(label, page));
    EXPECT_FALSE(s.available()) << label;
    EXPECT_FALSE(bool(s.apply)) << label;
    EXPECT_EQ(s.unavailable, std::string(kNoScriptTask)) << label;
  }
}

TEST(ObjectSpoonerMenu, TheProcessRegistryHasTheObjectSpoonerMenu) {
  const FeatureRegistry& reg = Features();
  const int id = reg.Find("Delete last object");
  ASSERT_NE(id, 0);
  EXPECT_EQ(reg.row(id).path, (std::vector<std::string>{"Object Spooner Menu", "Remove Entities"}));
  EXPECT_NE(reg.Find("Freeze spawned objects", "Settings"), 0);
}

// ---- Spawn vehicle plan, Task 9: Spawn Vehicle, Spawn a trailer, cars in the spawned list ----

namespace {
// The Spooner's car rows: Spawn Entity Into World > Spawn Vehicle > <class>, and Towing > Spawn a trailer.
bool SpoonerCarRow(const RowSpec& s) {
  return (s.path.size() == 4 && s.path[1] == "Spawn Entity Into World" && s.path[2] == "Spawn Vehicle") ||
         (s.path.size() == 3 && s.path[1] == "Towing" && s.path[2] == "Spawn a trailer");
}
void ExpectPlace(const Placement& got, const Placement& want, const char* what) {
  EXPECT_EQ(got.forward_m, want.forward_m) << what;
  EXPECT_EQ(got.up_m, want.up_m) << what;
  EXPECT_EQ(got.seat, want.seat) << what;
  EXPECT_EQ(got.on_ground, want.on_ground) << what;
  EXPECT_EQ(got.engine_on, want.engine_on) << what;
  EXPECT_EQ(got.forward_speed, want.forward_speed) << what;
}
constexpr uint64_t kEmerus = 0x9132B1FA6B156C7Cull;
constexpr EntityHandle kCar{0x44, 0x45};

// The Vehicle Menu over the rig's spawner (the one the process shares between the two menus), approved.
struct VehicleMenuOn {
  FeatureRegistry reg;
  GarageSlots garage;
  mod_shop::Shop shop;
  explicit VehicleMenuOn(Rig& r) : reg([&r](std::function<void()> j) { r.jobs.push_back(std::move(j)); }) {
    AddVehicleMenu(reg, garage, &shop, &r.spawner, /*approved=*/true);
  }
  void Run(std::string_view label, bool on = false) {
    Change c;
    c.id = reg.Find(label);
    ASSERT_NE(c.id, 0) << label;
    c.kind = reg.row(c.id).kind;
    c.on = on;
    reg.OnChange(c);
  }
};

const leonida_tables::VehicleModel& Emerus() {
  for (const auto& v : leonida_tables::kVehicles)
    if (v.key == kEmerus) return v;
  ADD_FAILURE() << "no Emerus";
  return leonida_tables::kVehicles[0];
}
}  // namespace

TEST(ObjectSpoonerMenu, VehicleRowSpawnsInFrontWithoutSeating) {
  Rig r;
  r.Add(/*approved=*/true);
  VehicleMenuOn vm(r);
  vm.Run("Spawn inside", true);  // the Vehicle Menu's option: the Spooner never seats the player
  r.Drain();
  const RowSpec& row = r.reg.row(r.reg.Find("Emerus", "Super (7)"));
  EXPECT_TRUE(row.available());
  EXPECT_EQ(row.path, (std::vector<std::string>{"Object Spooner Menu", "Spawn Entity Into World", "Spawn Vehicle",
                                                "Super (7)"}));
  r.RunRow("Emerus", "Super (7)");
  r.Drain();
  ASSERT_EQ(r.requests.size(), 1u);
  EXPECT_EQ(r.requests[0].model, kEmerus);
  ExpectPlace(r.requests[0].place, {5, 0, false, true, false, 0}, "Emerus");
  ASSERT_EQ(r.sp.entries().size(), 1u);
  EXPECT_EQ(r.sp.entries()[0].handle, kCar);
  EXPECT_EQ(r.sp.entries()[0].model, kEmerus);
  EXPECT_EQ(r.sp.entries()[0].kind, SpawnKind::Vehicle);
  EXPECT_EQ(r.lines, (std::vector<std::string>{"try 9132b1fa6b156c7c", "ok 9132b1fa6b156c7c"}));
}

TEST(ObjectSpoonerMenu, TrailerRowSpawnsBehind) {
  Rig r;
  r.Add(/*approved=*/true);
  const RowSpec& row = r.reg.row(r.reg.Find("Advert Trailer", "Spawn a trailer"));
  EXPECT_TRUE(row.available());
  EXPECT_EQ(row.path, (std::vector<std::string>{"Object Spooner Menu", "Towing", "Spawn a trailer"}));
  r.RunRow("Advert Trailer", "Spawn a trailer");
  r.Drain();
  ASSERT_EQ(r.requests.size(), 1u);
  EXPECT_EQ(r.requests[0].model, 0x812159B63354BDF5ull);  // traileradvert
  ExpectPlace(r.requests[0].place, {-10, 0, false, true, false, 0}, "Advert Trailer");
  ASSERT_EQ(r.sp.entries().size(), 1u);
  EXPECT_EQ(r.sp.entries()[0].kind, SpawnKind::Vehicle);
  EXPECT_EQ(r.lines, (std::vector<std::string>{"try 812159b63354bdf5", "ok 812159b63354bdf5"}));
}

TEST(ObjectSpoonerMenu, CarRowsNeedAPlayer) {
  Rig r;
  r.game.me = {};
  r.Add(/*approved=*/true);
  r.RunRow("Emerus", "Super (7)");
  r.RunRow("Advert Trailer", "Spawn a trailer");
  r.Drain();
  EXPECT_TRUE(r.requests.empty());
  EXPECT_FALSE(r.spawner.busy());
  EXPECT_TRUE(r.lines.empty());  // nothing tried, nothing journaled
  EXPECT_TRUE(r.Said("no player ped, so no car is spawned"));
}

TEST(ObjectSpoonerMenu, VehiclePagesWaitForApproval) {
  Rig r;
  r.Add(/*approved=*/false);
  size_t cars = 0;
  for (size_t id = 1; id <= r.reg.size(); ++id) {
    const RowSpec& s = r.reg.row(int(id));
    if (!SpoonerCarRow(s)) continue;
    ++cars;
    EXPECT_EQ(s.kind, ItemKind::Action) << s.label;
    EXPECT_FALSE(s.available()) << s.label;
    EXPECT_FALSE(bool(s.apply)) << s.label;
    EXPECT_EQ(s.unavailable, std::string(kSpawnAwaitingApproval)) << s.label;
  }
  EXPECT_EQ(cars, 355u);
  r.RunRow("Emerus", "Super (7)");
  r.Pump();
  EXPECT_TRUE(r.jobs.empty());
  EXPECT_TRUE(r.requests.empty());
  // Approved, every one of the 355 works.
  Rig ok;
  ok.Add(/*approved=*/true);
  size_t live = 0;
  for (size_t id = 1; id <= ok.reg.size(); ++id) {
    const RowSpec& s = ok.reg.row(int(id));
    if (SpoonerCarRow(s) && s.available() && s.apply) ++live;
  }
  EXPECT_EQ(live, 355u);
}

TEST(ObjectSpoonerMenu, DeleteEverythingDeletesCarsAsVehicles) {
  Rig r;
  r.Add(/*approved=*/true);
  r.sp.Record(kA, 1, SpawnKind::Ped);
  r.game.exists[kA.lo] = true;
  r.RunRow("Emerus", "Super (7)");
  r.Drain();
  ASSERT_EQ(r.sp.entries().size(), 2u);
  r.RunRow("Delete everything spawned");
  r.Drain();
  const auto del = r.Of(hash::DELETE_PED);
  ASSERT_EQ(del.size(), 1u);  // DELETE_PED: the ped only
  EXPECT_EQ(del[0].pointee, kA);
  EXPECT_EQ(r.removed, (std::vector<EntityHandle>{kCar}));  // VehicleSpawner::Delete: the car only
  EXPECT_TRUE(r.sp.entries().empty());                      // both forgotten once gone
}

TEST(ObjectSpoonerMenu, DeleteSpawnedAnimalsLeavesCars) {
  Rig r;
  r.Add(/*approved=*/true);
  r.RunRow("Emerus", "Super (7)");
  r.Drain();
  r.sp.Record(kB, 2, SpawnKind::Animal);
  r.game.exists[kB.lo] = true;
  r.RunRow("Delete spawned animals");
  r.Drain();
  ASSERT_EQ(r.Of(hash::DELETE_PED).size(), 1u);
  EXPECT_EQ(r.Of(hash::DELETE_PED)[0].pointee, kB);
  EXPECT_TRUE(r.removed.empty());
  ASSERT_EQ(r.sp.entries().size(), 1u);
  EXPECT_EQ(r.sp.entries()[0].handle, kCar);
}

TEST(ObjectSpoonerMenu, DeleteLastAndDeleteAllCoverCars) {
  Rig r;
  r.Add(/*approved=*/true);
  r.sp.Record(kA, 1, SpawnKind::Ped);
  r.game.exists[kA.lo] = true;
  r.RunRow("Emerus", "Super (7)");
  r.Drain();
  r.RunRow("Delete last object");  // the newest is the car: no ped task needed, no DELETE_PED
  r.Drain();
  EXPECT_EQ(r.removed, (std::vector<EntityHandle>{kCar}));
  EXPECT_EQ(r.Count(hash::DELETE_PED), 0);
  ASSERT_EQ(r.sp.entries().size(), 1u);
  EXPECT_EQ(r.sp.entries()[0].handle, kA);
  r.RunRow("Emerus", "Super (7)");  // car, then a ped spawned before it is the older one
  r.Drain();
  r.RunRow("Delete all objects");
  r.Drain();
  EXPECT_EQ(r.removed, (std::vector<EntityHandle>{kCar, kCar}));
  ASSERT_EQ(r.Of(hash::DELETE_PED).size(), 1u);
  EXPECT_EQ(r.Of(hash::DELETE_PED)[0].pointee, kA);
  EXPECT_TRUE(r.sp.entries().empty());
}

TEST(SpawnedList, DeleteLastSkipsAGoneCarAndForgetsIt) {
  Rig r;
  r.sp.Record(kA, 1, SpawnKind::Ped);
  r.sp.Record(kCar, kEmerus, SpawnKind::Vehicle);
  r.game.exists = {{kA.lo, true}, {kCar.lo, false}};  // the car is gone already
  r.sp.DeleteLast();
  r.Drain();
  EXPECT_TRUE(r.removed.empty());  // no delete for a car that is not there
  ASSERT_EQ(r.Of(hash::DELETE_PED).size(), 1u);
  EXPECT_EQ(r.Of(hash::DELETE_PED)[0].pointee, kA);
  EXPECT_TRUE(r.sp.entries().empty());
}

TEST(SpawnedList, ACarThatStaysIsKeptListed) {
  Rig r;
  r.sp.Record(kCar, kEmerus, SpawnKind::Vehicle);
  r.game.exists[kCar.lo] = true;
  r.car_stays = true;
  r.sp.DeleteAll();
  r.Drain();
  EXPECT_EQ(r.removed, (std::vector<EntityHandle>{kCar}));
  ASSERT_EQ(r.sp.entries().size(), 1u);
  EXPECT_TRUE(r.Said("still there"));
}

TEST(SpawnedList, ACarMadeWhileFreezeIsOnIsFrozen) {
  Rig r;
  r.sp.SetFreeze(true);
  r.sp.SpawnVehicle(r.spawner, Emerus(), SpawnSite::Spooner);
  r.Drain();
  const auto fr = r.Of(hash::FREEZE_ENTITY_POSITION);
  ASSERT_EQ(fr.size(), 1u);
  EXPECT_EQ(fr[0].slots, (std::vector<uint64_t>{kCar.lo, kCar.hi, 1}));
}

TEST(SpawnedList, AbandonJournalsACarStillSpawningAndDropsItsAnswer) {
  Rig r;
  r.sp.SpawnVehicle(r.spawner, Emerus(), SpawnSite::Spooner);
  r.Pump();  // the model is loaded: the create task is under way
  ASSERT_EQ(r.requests.size(), 1u);
  r.sp.Abandon();
  r.Drain();  // the create answers after the unload
  EXPECT_TRUE(r.sp.entries().empty());
  EXPECT_EQ(r.lines, (std::vector<std::string>{"try 9132b1fa6b156c7c", "abandoned 9132b1fa6b156c7c"}));
}

TEST(SpawnedList, ACarSpawnDoesNotKeepAPedSpawnBusy) {
  Rig r;
  r.sp.SpawnPed(kSoldierModel, SpawnKind::Ped, {}, 0);
  ASSERT_TRUE(r.sp.busy());
  r.sp.SpawnVehicle(r.spawner, Emerus(), SpawnSite::Spooner);  // a car while the ped is still being made
  r.Drain();                                                   // the car answers first
  r.Answer(kA);                                                // then the ped
  EXPECT_FALSE(r.sp.busy());
  EXPECT_EQ(r.sp.entries().size(), 2u);
  r.sp.Abandon();  // both answered: nothing is left open
  EXPECT_EQ(r.lines, (std::vector<std::string>{"try 3fdca8bfd9f800ae", "try 9132b1fa6b156c7c", "ok 9132b1fa6b156c7c",
                                               "ok 3fdca8bfd9f800ae"}));
}

// Task 7 review: the two menus share the spawner, but each deletes only the cars it spawned itself.
TEST(ObjectSpoonerMenu, VehicleMenuDeleteLastSpawnedLeavesSpoonerCars) {
  Rig r;
  r.Add(/*approved=*/true);
  VehicleMenuOn vm(r);
  r.RunRow("Emerus", "Super (7)");
  r.Drain();
  ASSERT_EQ(r.spawner.last(), kCar);  // the shared spawner made it
  vm.Run("Delete last spawned");
  r.Drain();
  EXPECT_TRUE(r.removed.empty());  // the Spooner car stays
  ASSERT_EQ(r.sp.entries().size(), 1u);
  EXPECT_EQ(r.sp.entries()[0].handle, kCar);
  // The other way: a Vehicle Menu car is not in the Spooner's list.
  r.sp.DeleteAll();
  r.Drain();
  EXPECT_EQ(r.removed, (std::vector<EntityHandle>{kCar}));
  r.next_car = kC;
  vm.Run("Emerus");  // ambiguous label: the Vehicle Menu's own row
  r.Drain();
  ASSERT_EQ(r.requests.size(), 2u);
  r.said.clear();
  r.RunRow("Delete everything spawned");
  r.Drain();
  EXPECT_EQ(r.removed.size(), 1u);
  EXPECT_TRUE(r.Said(kNothingSpawned));
  vm.Run("Delete last spawned");  // its own car goes
  r.Drain();
  EXPECT_EQ(r.removed, (std::vector<EntityHandle>{kCar, kC}));
}

// ---- CoreStop ----

TEST(ForgetScriptWork, LetsTheProcessSpoonerGoAndDropsQueuedStepsWithoutNatives) {
  std::vector<uint64_t> calls;
  static std::vector<uint64_t>* seen = nullptr;
  seen = &calls;
  SetInvoker([](uint64_t hash, NativeArgs&, uint64_t (&)[detail::kRetSlots]) noexcept {
    seen->push_back(hash);
    return true;
  });
  Spooner().Record(kA, 1, SpawnKind::Ped);
  const uint64_t gen = Tasks().Generation();
  ForgetScriptWork();
  EXPECT_TRUE(Spooner().entries().empty());
  EXPECT_FALSE(Spooner().busy());
  EXPECT_EQ(Tasks().Generation(), gen + 1);
  EXPECT_TRUE(calls.empty());
  SetInvoker(nullptr);
  seen = nullptr;
}
