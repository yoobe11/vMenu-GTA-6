// SPDX-License-Identifier: GPL-3.0-or-later
// Ported from Worldsmith's scriptspawn.rs and people.rs (worldsmith by worldsmithh,
// GPL-3.0-or-later); see script_task.h and docs/worldsmith-architecture.md "Spawn and give".
#include "script_task.h"

#include <algorithm>
#include <atomic>
#include <bit>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <utility>

#include "invoke.h"
#include "joaat.h"
#include "native_queue.h"

namespace leonida::features {

namespace {

TaskEnv g_env;
std::atomic<uint64_t> g_env_gen{0};

// A record range longer than this is garbage (Worldsmith walks it unbounded; a bad read would only
// make it slow). The real ranges are a few dozen records.
constexpr uint32_t kMaxRecordsPerRange = 4096;

std::optional<uint64_t> U64(const TaskEnv& env, uint64_t at) {
  uint64_t v = 0;
  if (!env.read(at, &v, sizeof v)) return std::nullopt;
  return v;
}

std::optional<uint32_t> U32(const TaskEnv& env, uint64_t at) {
  uint32_t v = 0;
  if (!env.read(at, &v, sizeof v)) return std::nullopt;
  return v;
}

// scriptspawn.rs:22 game(p): a pointer into the game image.
bool InImage(const TaskEnv& env, uint64_t p) { return p > env.image_lo && p < env.image_hi; }

std::string Hex(uint64_t v) {
  char buf[24];
  std::snprintf(buf, sizeof buf, "%llx", static_cast<unsigned long long>(v));
  return buf;
}

uint64_t Pack(float a, float b) {
  return uint64_t{std::bit_cast<uint32_t>(a)} | (uint64_t{std::bit_cast<uint32_t>(b)} << 32);
}
uint64_t Bits(float a) { return uint64_t{std::bit_cast<uint32_t>(a)}; }

uint32_t ThisThread() { return Call<uint32_t>(task_hash::GET_ID_OF_THIS_THREAD); }

}  // namespace

void SetTaskEnv(TaskEnv env) {
  g_env = std::move(env);
  ++g_env_gen;
}
uint64_t TaskEnvGeneration() { return g_env_gen.load(); }
bool ScriptTasksAvailable() { return g_env.complete(); }

bool LooksLikeTaskFunctionEntry(const uint8_t* bytes, size_t n) {
  static constexpr uint8_t kEntry[] = {0x41, 0x57, 0x41, 0x56, 0x41, 0x54, 0x56, 0x57, 0x53, 0x48, 0x83, 0xEC};
  return bytes && n >= sizeof kEntry && std::memcmp(bytes, kEntry, sizeof kEntry) == 0;
}

std::optional<uint64_t> CallTarget(const uint8_t* fn, size_t n, uint64_t rva, size_t off) {
  if (!fn || off + 5 > n || fn[off] != 0xE8) return std::nullopt;
  int32_t rel = 0;
  std::memcpy(&rel, fn + off + 1, 4);
  return static_cast<uint64_t>(static_cast<int64_t>(rva + off + 5) + rel);
}

std::string CheckTaskFunctions(const uint8_t* pin, size_t pin_n, uint64_t pin_rva, const uint8_t* unpin,
                               size_t unpin_n, uint64_t unpin_rva, std::optional<uint64_t> native_lock_enter_rva) {
  using namespace task_check;
  static constexpr uint8_t kMovEdx2[] = {0xBA, 0x02, 0x00, 0x00, 0x00};
  if (pin_n < kBytes || unpin_n < kBytes) return "could not read PIN / UNPIN";
  if (!LooksLikeTaskFunctionEntry(pin, pin_n)) return "PIN does not start as expected (patched by another mod?)";
  if (!LooksLikeTaskFunctionEntry(unpin, unpin_n)) return "UNPIN does not start as expected (patched by another mod?)";
  auto helper = [&](const uint8_t* fn, size_t n, uint64_t rva, size_t off) -> std::optional<uint64_t> {
    if (std::memcmp(fn + off - sizeof kMovEdx2, kMovEdx2, sizeof kMovEdx2) != 0) return std::nullopt;
    return CallTarget(fn, n, rva, off);
  };
  const auto a = helper(pin, pin_n, pin_rva, kPinHelperCall);
  const auto b = helper(unpin, unpin_n, unpin_rva, kUnpinHelperCall);
  if (!a || !b) return "PIN / UNPIN have no `mov edx, 2; call` where build 1.0.2.1 has it";
  if (*a != *b) {
    return "PIN's and UNPIN's helper calls land on different functions (image+" + Hex(*a) + ", image+" + Hex(*b) + ")";
  }
  if (!native_lock_enter_rva) return "the native lock enter did not resolve, so UNPIN's lock call cannot be checked";
  const auto lock = CallTarget(unpin, unpin_n, unpin_rva, kUnpinLockCall);
  if (!lock || *lock != *native_lock_enter_rva) {
    return "UNPIN's call at +0x78 does not land on the native lock enter (image+" + Hex(*native_lock_enter_rva) + ")";
  }
  return {};
}

// scriptspawn.rs:18-27 block()
uint64_t TaskBlock(const TaskEnv& env) {
  using namespace task_layout;
  const uint64_t t = env.tls();
  for (int i = 0; i < kTlsSlots; ++i) {
    const auto b = U64(env, t + 8 * uint64_t(i));
    if (!b || *b == 0) continue;
    const auto c = U64(env, *b + kBlockProgramCtx);
    if (!c || *c == 0) continue;
    const auto vt = U64(env, *c);
    if (vt && InImage(env, *vt)) return *b;
  }
  return 0;
}

// scriptspawn.rs:29-34 program(). The function pointer must lie in the game image (an extra check:
// Worldsmith calls whatever is there).
uint64_t TaskProgram(const TaskEnv& env) {
  using namespace task_layout;
  const uint64_t block = TaskBlock(env);
  if (block == 0) return 0;
  const auto ctx = U64(env, block + kBlockProgramCtx);
  if (!ctx || *ctx == 0) return 0;
  const auto vt = U64(env, *ctx);
  if (!vt) return 0;
  const auto fn = U64(env, *vt + kCtxProgramFn);
  if (!fn || !InImage(env, *fn)) return 0;
  return env.call(*fn, *ctx);
}

// scriptspawn.rs:36-54 token_for / find()
namespace {
// scriptspawn.rs:40-55 find(): the token (record index) and the record address holding the type hash; {0, 0} none.
struct TypeFound {
  uint32_t token = 0;
  uint64_t record = 0;
};
TypeFound FindType(const TaskEnv& env, uint64_t type_hash) {
  using namespace task_layout;
  const uint64_t prog = TaskProgram(env);
  if (prog == 0) return {};
  const auto tab = U64(env, prog + kProgramTypeTable);
  const auto count = U32(env, prog + kProgramTypeCount);
  if (!tab || !count) return {};
  for (uint32_t i = 0; i < std::min(*count, kMaxTypeRanges); ++i) {
    const uint64_t e = *tab + uint64_t(i) * kTypeRangeSize;
    const auto m = U64(env, e);
    const auto first = U32(env, e + kTypeRangeFirst);
    const auto end = U32(env, e + kTypeRangeEnd);
    if (!m || !first || !end) continue;
    const auto recs = U64(env, *m + kModuleRecords);
    if (!recs || *end < *first || *end - *first > kMaxRecordsPerRange) continue;
    for (uint32_t k = *first; k < *end; ++k) {
      const uint64_t rec = *recs + uint64_t(k - *first) * kRecordSize;
      if (U64(env, rec + kRecordHash) == type_hash) return {k, rec};
    }
  }
  return {};
}
}  // namespace

uint32_t TaskTypeToken(const TaskEnv& env, uint64_t type_hash) { return FindType(env, type_hash).token; }

// scriptspawn.rs:57-60 type_record()
uint64_t TaskTypeRecord(const TaskEnv& env, uint64_t type_hash) { return FindType(env, type_hash).record; }

uint64_t OwnedTypeRecord(uint64_t type_hash) {
  const TaskEnv& env = g_env;
  return env.complete() ? TaskTypeRecord(env, type_hash) : 0;
}

bool OwnedRead(uint64_t addr, void* dst, size_t n) {
  const TaskEnv& env = g_env;
  return env.read && env.read(addr, dst, n);
}

// scriptspawn.rs:61-65 resolve()
uint64_t TaskObject(const TaskEnv& env, uint32_t handle) {
  using namespace task_layout;
  const uint64_t block = TaskBlock(env);
  if (block == 0) return 0;
  const auto ctx = U64(env, block + kBlockTaskCtx);
  if (!ctx) return 0;
  const auto slots = U64(env, *ctx + kTaskSlots);
  const auto stride = U32(env, *ctx + kTaskSlotStride);
  if (!slots || !stride) return 0;
  return U64(env, *slots + uint64_t((handle >> 4) & 0xff'ffff) * *stride).value_or(0) & kTaskPtrMask;
}

std::optional<uint64_t> CallCells(uint64_t hash, const std::vector<uint64_t>& cells) {
  NativeArgs args;
  for (const uint64_t c : cells) args.Push(c);
  if (args.overflow()) return std::nullopt;
  uint64_t ret[detail::kRetSlots] = {};
  if (!CurrentInvoker()(hash, args, ret)) return std::nullopt;
  return ret[0];
}

// scriptspawn.rs:107-122 create()
std::vector<uint64_t> VehicleCells(uint64_t key, Vector3 at, float heading, uint32_t token) {
  std::vector<uint64_t> c(14, 0);
  c[0] = key;
  c[3] = 0xffff'ffff'0000'0000;
  c[4] = Pack(at.x, at.y);
  c[5] = Bits(at.z);
  c[6] = Bits(heading);
  c[7] = 0xffff'ffff'0001'0100;
  c[8] = 0x0001'0100'0000'0000;
  c[9] = 1;
  c[10] = 0xbf80'0000'0000'0000;
  c[13] = token;
  return c;
}

// from vicehook (MIT, Ethan Aldrich): spawn.cpp:236-241
std::vector<uint64_t> ModelVehicleCells(uint64_t model, Vector3 at, float heading, uint32_t token) {
  VehicleCreateBlock b;
  b.model = model;
  b.pos[0] = at.x, b.pos[1] = at.y, b.pos[2] = at.z;
  b.heading = heading;
  std::vector<uint64_t> c(14, 0);
  std::memcpy(c.data(), &b, sizeof(b));
  c[13] = token;
  return c;
}

// people.rs:205-208 create()
std::vector<uint64_t> PedCells(uint64_t model, Vector3 at, float heading, uint32_t token) {
  return {model, Pack(at.x, at.y), Bits(at.z), Bits(heading), 0, 1, 0, 0, 0, 1, 0, 0, token};
}

// people.rs:663-667 give_one()
std::vector<uint64_t> GiveWeaponCells(EntityHandle ped, uint32_t weapon, uint32_t preset, uint64_t last,
                                      uint32_t token) {
  return {ped.lo,
          ped.hi,
          0,
          0,
          uint64_t{weapon} | (uint64_t{preset} << 32),
          0xffff'ffff'0000'0002,
          uint64_t{Joaat("default")} << 32,
          last,
          0,
          token};
}

struct ScriptTasks::Job {
  uint64_t gen = 0;
  uint64_t type = 0, command = 0;
  CellsFn cells;
  DoneFn done;
  uint64_t deadline = 0;
  uint64_t holder[4] = {};
  uint32_t thread = 0;
  int last_status = -1;
  uint64_t last_at = 0;
  int polls = 0;  // polls on the owning thread
};

ScriptTasks::ScriptTasks(EnqueueFn enqueue, ClockFn now, LogFn log)
    : enqueue_(std::move(enqueue)), now_(std::move(now)), log_(std::move(log)) {}

void ScriptTasks::Log(std::string_view text) const {
  if (log_) log_(text);
}

void ScriptTasks::Abandon() {
  // No game call here: this also runs off the script thread (ForgetScriptWork at CoreStop). NativeLog is our file.
  if (const size_t n = Held(); n > 0)
    Log("script task: " + std::to_string(n) + " held task(s) dropped without UNPIN (no Pump left on their own script "
        "thread to release them)");
  ++gen_;
  held_.clear();
  late_.clear();
  sweeping_ = false;
  draining_ = false;
}

// Final review I1. The held tasks become late ones (Keep), so the same check as Sweep releases each on its own thread
// once it is done; the drain step does that check on every Pump until none is held or the deadline comes.
void ScriptTasks::Drain(uint64_t deadline_ms, std::function<void(size_t left)> finish) {
  ++gen_;  // every queued step does nothing: no Start (no new PIN), no Poll answer, no follow-up, no running Sweep
  draining_ = true;
  sweeping_ = false;
  for (const auto& job : held_) {
    Late l;
    std::memcpy(l.holder, job->holder, sizeof l.holder);
    l.thread = job->thread;
    l.command = job->command;
    late_.push_back(l);
  }
  held_.clear();
  struct Step {
    uint64_t gen, deadline;
    std::function<void(size_t)> finish;
  };
  auto s = std::make_shared<Step>(Step{gen_, deadline_ms, std::move(finish)});
  auto run = std::make_shared<std::function<void()>>();
  std::weak_ptr<std::function<void()>> weak = run;
  *run = [this, s, weak] {
    if (s->gen != gen_) return;  // Abandon came first (the reset was given up): nothing more may run
    auto end = [&](size_t left) {
      auto fn = std::move(s->finish);
      s->finish = {};
      if (fn) fn(left);
    };
    if (late_.empty()) return end(0);
    if (!g_env.complete()) {
      Log("script task: unload: " + std::to_string(late_.size()) +
          " held task(s) not released: script tasks are no longer available");
      return end(late_.size());
    }
    CheckLate();  // this Pump's thread releases what it owns and the game is done with
    if (late_.empty()) return end(0);
    if (now_() >= s->deadline) {
      Log("script task: unload: " + std::to_string(late_.size()) +
          " held task(s) not released within the unload budget (their script thread did not release them in time); "
          "UNPIN runs only on a task's own script thread, so they are left held");
      return end(late_.size());
    }
    if (auto self = weak.lock()) enqueue_([self] { (*self)(); });
  };
  (*run)();  // nothing held: the end comes at once, as before the drain existed
}

void ScriptTasks::Unhold(const Job& job) {
  std::erase_if(held_, [&](const std::shared_ptr<Job>& j) { return j.get() == &job; });
}

void ScriptTasks::Run(uint64_t type, uint64_t command, CellsFn cells, DoneFn done) {
  if (draining_) {
    Log("script task: unloading, " + Hex(command) + " is not started");
    return;
  }
  auto job = std::make_shared<Job>();
  job->gen = gen_;
  job->type = type;
  job->command = command;
  job->cells = std::move(cells);
  job->done = std::move(done);
  job->deadline = now_() + kStartWaitMs;
  enqueue_([this, job] { Start(job); });
}

// scriptspawn.rs:127-149: on a thread that owns the type, run the command and hold its task.
void ScriptTasks::Start(std::shared_ptr<Job> job) {
  if (job->gen != gen_) return;
  auto fail = [&](const std::string& why) {
    Log("script task: " + why);
    if (job->done) {
      TaskOutcome o;
      o.error = why;
      job->done(o);
    }
  };
  const TaskEnv& env = g_env;
  if (!env.complete()) return fail("script tasks are not available (PIN / UNPIN not resolved)");
  const uint32_t token = TaskTypeToken(env, job->type);
  if (token == 0) {
    if (now_() >= job->deadline) return fail("no script thread with task type " + Hex(job->type) + " ran the call");
    enqueue_([this, job] { Start(job); });
    return;
  }
  const auto task = CallCells(job->command, job->cells(token));
  if (!task) return fail("command not bound (" + Hex(job->command) + ")");
  uint64_t probe = 0;
  if (!env.read(*task, &probe, sizeof probe)) return fail("the create command gave no task (" + Hex(job->command) + ")");
  env.pin(job->holder, *task);
  if (static_cast<uint32_t>(job->holder[0]) == 0) return fail("could not hold the task (" + Hex(job->command) + ")");
  job->thread = ThisThread();
  held_.push_back(job);  // until Poll releases it or keeps it late (Drain finds it here at unload)
  job->deadline = now_() + kStartWaitMs;  // the owning thread must tick again within this
  enqueue_([this, job] { Poll(job); });
}

// scriptspawn.rs:150-178: on the same thread, wait for status 5, release, read the result.
void ScriptTasks::Poll(std::shared_ptr<Job> job) {
  using namespace task_layout;
  if (job->gen != gen_) return;
  const TaskEnv& env = g_env;
  auto fail = [&](const std::string& why) {
    Log("script task: " + why);
    if (job->done) {
      TaskOutcome o;
      o.error = why;
      o.thread = job->thread;
      job->done(o);
    }
  };
  if (!env.complete()) {
    Unhold(*job);  // no UNPIN without the environment: it cannot be released any more
    return fail("script tasks are no longer available");
  }
  bool polled = false;
  if (ThisThread() == job->thread) {
    polled = true;
    ++job->polls;
    job->deadline = now_() + kStartWaitMs;
    const uint64_t at = TaskObject(env, static_cast<uint32_t>(job->holder[0]));
    uint8_t q[kTaskBytes] = {};
    if (at != 0 && env.read(at, q, sizeof q)) {
      job->last_status = q[kTaskStatus];
      job->last_at = at;
      if (q[kTaskStatus] == kTaskDone) {
        uint64_t h[4];
        std::memcpy(h, job->holder, sizeof h);
        env.unpin(h);
        Unhold(*job);
        uint64_t err = 0;
        TaskOutcome o;
        std::memcpy(&err, q + kTaskError, 8);
        std::memcpy(&o.entity.lo, q + kTaskResult, 8);
        std::memcpy(&o.entity.hi, q + kTaskResult + 8, 8);
        o.thread = job->thread;
        o.ok = err == 0;
        if (!o.ok) {
          o.entity = {};
          o.error = "the game refused the task (" + Hex(job->command) + ")";
          Log("script task: " + o.error);
        }
        if (job->done) job->done(o);
        return;
      }
    }
  }
  if ((polled && job->polls >= kDonePolls) || (!polled && now_() >= job->deadline)) {
    Keep(*job);  // not released yet, not leaked: released on its thread once it is done
    Unhold(*job);
    if (!polled) return fail("script thread " + std::to_string(job->thread) + " did not tick in time for " + Hex(job->command));
    return fail(Hex(job->command) + " not done in time (task " + Hex(job->last_at) + " status " +
                std::to_string(job->last_status) + ")");
  }
  enqueue_([this, job] { Poll(job); });
}

void ScriptTasks::Keep(const Job& job) {
  Late l;
  std::memcpy(l.holder, job.holder, sizeof l.holder);
  l.thread = job.thread;
  l.command = job.command;
  late_.push_back(l);
  Log("script task: " + Hex(job.command) + " is still held; it is released on script thread " +
      std::to_string(job.thread) + " once the game finishes it");
  if (sweeping_) return;
  sweeping_ = true;
  enqueue_([this, gen = gen_] { Sweep(gen); });
}

// Once per Pump while tasks are kept: CheckLate.
void ScriptTasks::Sweep(uint64_t gen) {
  if (gen != gen_) return;  // Abandon dropped the list
  const TaskEnv& env = g_env;
  if (!env.complete()) {
    if (!late_.empty())
      Log("script task: " + std::to_string(late_.size()) + " held task(s) dropped: script tasks are no longer available");
    late_.clear();
    sweeping_ = false;
    return;
  }
  CheckLate();
  if (late_.empty()) {
    sweeping_ = false;
    return;
  }
  enqueue_([this, gen] { Sweep(gen); });
}

// At most kLateChecksPerPump of the kept tasks held by this Pump's script thread are read, in turn; a done one is
// released (UNPIN, as in Poll) and forgotten. Tasks of other threads are only moved round: never released here.
void ScriptTasks::CheckLate() {
  using namespace task_layout;
  const TaskEnv& env = g_env;
  const uint32_t me = ThisThread();
  size_t checks = 0;
  for (size_t left = late_.size(); left > 0 && checks < kLateChecksPerPump; --left) {
    Late l = late_.front();
    late_.pop_front();
    if (l.thread == me) {
      ++checks;
      const uint64_t at = TaskObject(env, static_cast<uint32_t>(l.holder[0]));
      uint8_t q[kTaskBytes] = {};
      if (at != 0 && env.read(at, q, sizeof q) && q[kTaskStatus] == kTaskDone) {
        env.unpin(l.holder);
        Log("script task: released " + Hex(l.command) + " (it finished after the wait)");
        continue;
      }
    }
    late_.push_back(l);
  }
}

void ScriptTasks::OnThread(uint32_t thread, std::function<void()> fn, std::function<void()> missed) {
  struct Step {
    uint64_t gen, deadline;
    uint32_t thread;
    std::function<void()> fn, missed;
  };
  auto s = std::make_shared<Step>(Step{gen_, now_() + kStartWaitMs, thread, std::move(fn), std::move(missed)});
  auto run = std::make_shared<std::function<void()>>();
  std::weak_ptr<std::function<void()>> weak = run;
  *run = [this, s, weak] {
    if (s->gen != gen_) return;
    if (ThisThread() == s->thread) {
      if (s->fn) s->fn();
      return;
    }
    if (now_() >= s->deadline) {
      Log("script task: script thread " + std::to_string(s->thread) + " did not tick in time");
      if (s->missed) s->missed();
      return;
    }
    if (auto self = weak.lock()) enqueue_([self] { (*self)(); });
  };
  enqueue_([run] { (*run)(); });
}

void ScriptTasks::OnOwner(uint64_t type, std::function<void()> fn, std::function<void()> missed) {
  struct Step {
    uint64_t gen, deadline, type;
    std::function<void()> fn, missed;
  };
  auto s = std::make_shared<Step>(Step{gen_, now_() + kStartWaitMs, type, std::move(fn), std::move(missed)});
  auto run = std::make_shared<std::function<void()>>();
  std::weak_ptr<std::function<void()>> weak = run;
  *run = [this, s, weak] {
    if (s->gen != gen_) return;
    const TaskEnv& env = g_env;
    if (env.complete() && TaskTypeToken(env, s->type) != 0) {
      if (s->fn) s->fn();
      return;
    }
    if (!env.complete() || now_() >= s->deadline) {
      Log("script task: no script thread with task type " + Hex(s->type) + " ticked in time");
      if (s->missed) s->missed();
      return;
    }
    if (auto self = weak.lock()) enqueue_([self] { (*self)(); });
  };
  enqueue_([run] { (*run)(); });
}

void ScriptTasks::After(uint32_t ms, std::function<void()> fn) {
  struct Wait {
    uint64_t gen, due;
    std::function<void()> fn;
  };
  auto w = std::make_shared<Wait>(Wait{gen_, now_() + ms, std::move(fn)});
  auto run = std::make_shared<std::function<void()>>();
  std::weak_ptr<std::function<void()>> weak = run;
  *run = [this, w, weak] {
    if (w->gen != gen_) return;
    if (now_() >= w->due) {
      if (w->fn) w->fn();
      return;
    }
    if (auto self = weak.lock()) enqueue_([self] { (*self)(); });
  };
  enqueue_([run] { (*run)(); });
}

ScriptTasks& Tasks() {
  static ScriptTasks t(
      [](std::function<void()> job) { leonida::Enqueue(std::move(job)); },
      [] {
        return uint64_t(std::chrono::duration_cast<std::chrono::milliseconds>(
                            std::chrono::steady_clock::now().time_since_epoch())
                            .count());
      },
      [](std::string_view text) { NativeLog(text); });
  return t;
}

// people.rs:204-219 create(): the ped task, then on its thread freeze-on-collision and the setup.
void SpawnPed(ScriptTasks& tasks, uint64_t model, Vector3 at, float heading, PedSetupFn setup,
              std::function<void(EntityHandle)> done) {
  tasks.Run(
      task_hash::PED_TASK, task_hash::CREATE_PED,
      [model, at, heading](uint32_t token) { return PedCells(model, at, heading, token); },
      [&tasks, model, setup = std::move(setup), done = std::move(done)](const TaskOutcome& o) {
        if (!o.ok || o.entity.lo == 0) {
          if (o.ok) tasks.Log("script task: no ped from model " + Hex(model));
          if (done) done({});
          return;
        }
        const EntityHandle ped = o.entity;
        tasks.OnThread(
            o.thread,
            [ped, setup, done] {
              const EntityHandle me = Call<EntityHandle>(kPlayerPedId);
              Call(task_hash::FREEZE_WAITING_ON_COLLISION, ped, 1);
              if (setup) setup(ped, me);
              if (done) done(ped);
            },
            [ped, done] {
              if (done) done(ped);
            });
      });
}

// scriptspawn.rs:67-69 vehicle() -> create() -> run_task(VEHICLE_TASK, CREATE_VEHICLE).
void SpawnVehicleByKey(ScriptTasks& tasks, uint64_t key, Vector3 at, float heading,
                       std::function<void(EntityHandle)> done) {
  tasks.Run(
      task_hash::VEHICLE_TASK, task_hash::CREATE_VEHICLE,
      [key, at, heading](uint32_t token) { return VehicleCells(key, at, heading, token); },
      [done = std::move(done)](const TaskOutcome& o) {
        if (done) done(o.ok ? o.entity : EntityHandle{});
      });
}

}  // namespace leonida::features
