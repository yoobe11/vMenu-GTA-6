// SPDX-License-Identifier: GPL-3.0-or-later
// from worldsmith by worldsmithh (gamethread.rs, vmhook.rs)
// The game-thread hook (docs/ws-phase1-plumbing-map.md section 1): the closed game queue, the blocking call over it,
// the probe's counters and summary line, the planning of the three call sites, and (on a fake page) the log-only
// probe hook itself: install, detours, remove.
#include <gtest/gtest.h>
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "addresses.h"
#include "callsite_hook.h"
#include "game_thread.h"
#include "game_window.h"
#include "hooks.h"
#include "log.h"
#include "native_queue.h"

using namespace leonida;
using namespace leonida::game_thread;
using namespace std::chrono_literals;

// --- GameQueue ---

TEST(GameQueue, ClosedQueueRefusesJobs) {
  GameQueue q(false);
  bool ran = false;
  EXPECT_FALSE(q.Enqueue([&] { ran = true; }));
  EXPECT_EQ(q.Size(), 0u);
  EXPECT_FALSE(q.open());
  q.Drain();
  EXPECT_FALSE(ran);
}

TEST(GameQueue, ProcessQueueIsClosedInPhase1) {
  EXPECT_FALSE(kQueueEnabled);
  EXPECT_FALSE(ProcessQueue().open());
  EXPECT_FALSE(ProcessQueue().Enqueue([] {}));
  EXPECT_EQ(ProcessQueue().Size(), 0u);
}

TEST(GameQueue, DrainRunsQueuedJobsFifoOnce) {
  GameQueue q(true);
  EXPECT_TRUE(q.open());
  std::vector<int> ran;
  EXPECT_TRUE(q.Enqueue([&] { ran.push_back(1); }));
  EXPECT_TRUE(q.Enqueue([&] { ran.push_back(2); }));
  EXPECT_TRUE(q.Enqueue([&] { ran.push_back(3); }));
  EXPECT_TRUE(ran.empty());
  EXPECT_EQ(q.Size(), 3u);
  q.Drain();
  EXPECT_EQ(ran, (std::vector<int>{1, 2, 3}));
  q.Drain();
  EXPECT_EQ(ran, (std::vector<int>{1, 2, 3}));
  EXPECT_EQ(q.Size(), 0u);
}

TEST(GameQueue, JobQueuedDuringDrainWaitsForNextDrain) {
  GameQueue q(true);
  std::vector<int> ran;
  q.Enqueue([&] {
    ran.push_back(1);
    q.Enqueue([&] { ran.push_back(2); });
  });
  q.Drain();
  EXPECT_EQ(ran, (std::vector<int>{1}));
  EXPECT_EQ(q.Size(), 1u);
  q.Drain();
  EXPECT_EQ(ran, (std::vector<int>{1, 2}));
}

TEST(GameQueue, ThrowingJobDoesNotStopOthers) {
  GameQueue q(true);
  std::vector<std::string> log;
  SetNativeLogSink([&](std::string_view s) { log.emplace_back(s); });
  std::vector<int> ran;
  q.Enqueue([&] { ran.push_back(1); });
  q.Enqueue([] { throw std::runtime_error("boom"); });
  q.Enqueue([&] { ran.push_back(3); });
  q.Drain();
  SetNativeLogSink({});
  EXPECT_EQ(ran, (std::vector<int>{1, 3}));
  ASSERT_EQ(log.size(), 1u);
  EXPECT_EQ(log[0].rfind("game job threw", 0), 0u) << log[0];
}

TEST(GameQueue, InGameThreadOnlyInsideDrain) {
  GameQueue q(true);
  bool inside = false;
  bool other_thread = true;
  q.Enqueue([&] {
    inside = InGameThread();
    std::thread t([&] { other_thread = InGameThread(); });
    t.join();
  });
  EXPECT_FALSE(InGameThread());
  q.Drain();
  EXPECT_TRUE(inside);
  EXPECT_FALSE(other_thread);  // only on the draining thread
  EXPECT_FALSE(InGameThread());
}

TEST(GameQueue, CloseDropsQueuedJobs) {
  GameQueue q(true);
  bool ran = false;
  q.Enqueue([&] { ran = true; });
  q.Close();
  EXPECT_FALSE(q.open());
  EXPECT_EQ(q.Size(), 0u);
  EXPECT_FALSE(q.Enqueue([&] { ran = true; }));
  q.Drain();
  EXPECT_FALSE(ran);
}

// --- RunOnGameThread ---

TEST(RunOnGameThread, ReturnsValueFromTheDrainingThread) {
  GameQueue q(true);
  std::atomic<bool> stop{false};
  std::thread::id drainer_id;
  std::thread drainer([&] {
    while (!stop.load()) {
      q.Drain();
      std::this_thread::sleep_for(1ms);
    }
  });
  drainer_id = drainer.get_id();
  std::thread::id ran_on;
  const std::optional<int> r = RunOnGameThread<int>(q, [&] {
    ran_on = std::this_thread::get_id();
    return 42;
  });
  stop = true;
  drainer.join();
  ASSERT_TRUE(r.has_value());
  EXPECT_EQ(*r, 42);
  EXPECT_EQ(ran_on, drainer_id);
}

TEST(RunOnGameThread, ClosedQueueReturnsNulloptAtOnce) {
  GameQueue q(false);
  const auto t0 = std::chrono::steady_clock::now();
  const std::optional<int> r = RunOnGameThread<int>(q, [] { return 1; });
  const auto elapsed = std::chrono::steady_clock::now() - t0;
  EXPECT_FALSE(r.has_value());
  EXPECT_LT(elapsed, 100ms);
}

TEST(RunOnGameThread, TimesOutAndTheLateJobNeverRuns) {
  GameQueue q(true);
  bool ran = false;
  const std::optional<int> r = RunOnGameThread<int>(
      q,
      [&] {
        ran = true;
        return 1;
      },
      50ms);
  EXPECT_FALSE(r.has_value());
  q.Drain();  // the job is drained after its caller gave up: it does nothing
  EXPECT_FALSE(ran);
}

TEST(RunOnGameThread, StartedJobIsWaitedForPastTheTimeout) {
  GameQueue q(true);
  std::atomic<bool> stop{false};
  std::thread drainer([&] {
    while (!stop.load()) {
      q.Drain();
      std::this_thread::sleep_for(1ms);
    }
  });
  int touched = 0;  // captured by reference: must still be the caller's live local when the job writes it
  std::atomic<bool> finished{false};
  const auto t0 = std::chrono::steady_clock::now();
  // The drainer starts the job within a few ms, well before the 200 ms timeout; the job ends after it.
  const std::optional<int> r = RunOnGameThread<int>(
      q,
      [&] {
        std::this_thread::sleep_for(400ms);
        touched = 1;
        finished = true;
        return 9;
      },
      200ms);
  const auto elapsed = std::chrono::steady_clock::now() - t0;
  const bool finished_at_return = finished.load();
  stop = true;
  drainer.join();
  EXPECT_TRUE(finished_at_return);  // the caller did not return while the job could still use its locals
  EXPECT_GE(elapsed, 400ms);
  ASSERT_TRUE(r.has_value());
  EXPECT_EQ(*r, 9);
  EXPECT_EQ(touched, 1);
}

TEST(RunOnGameThread, CloseWakesAWaitingCallerAtOnce) {
  GameQueue q(true);
  bool ran = false;
  std::optional<int> r = 1;
  std::chrono::steady_clock::duration elapsed{};
  std::thread caller([&] {
    const auto t0 = std::chrono::steady_clock::now();
    r = RunOnGameThread<int>(
        q,
        [&] {
          ran = true;
          return 2;
        },
        3s);
    elapsed = std::chrono::steady_clock::now() - t0;
  });
  while (q.Size() == 0) std::this_thread::sleep_for(1ms);  // the caller's job is queued and it is waiting
  const auto closed_at = std::chrono::steady_clock::now();
  q.Close();  // drops the job: its caller must not wait out the 3 s
  caller.join();
  const auto after_close = std::chrono::steady_clock::now() - closed_at;
  EXPECT_FALSE(r.has_value());
  EXPECT_FALSE(ran);
  EXPECT_LT(after_close, 1s);
  EXPECT_LT(elapsed, 2s);
  q.Drain();
  EXPECT_FALSE(ran);
}

TEST(RunOnGameThread, FromTheGameThreadRunsInline) {
  GameQueue q(true);
  std::optional<int> nested;
  q.Enqueue([&] { nested = RunOnGameThread<int>(q, [] { return 7; }); });
  q.Drain();  // would deadlock (or time out) if the nested call queued and waited
  ASSERT_TRUE(nested.has_value());
  EXPECT_EQ(*nested, 7);
  EXPECT_EQ(q.Size(), 0u);
}

TEST(RunOnGameThread, ThrowingFnReturnsNulloptWithoutWaitingForTheTimeout) {
  GameQueue q(true);
  std::atomic<bool> stop{false};
  std::thread drainer([&] {
    while (!stop.load()) {
      q.Drain();
      std::this_thread::sleep_for(1ms);
    }
  });
  const auto t0 = std::chrono::steady_clock::now();
  const std::optional<int> r = RunOnGameThread<int>(q, []() -> int { throw std::runtime_error("x"); });
  const auto elapsed = std::chrono::steady_clock::now() - t0;
  stop = true;
  drainer.join();
  EXPECT_FALSE(r.has_value());
  EXPECT_LT(elapsed, 2s);
}

// --- ProbeStats ---

TEST(ProbeStats, NoSummaryBeforeTenSeconds) {
  ProbeStats p;
  EXPECT_FALSE(p.TakeSummary(20000, 1).has_value());  // nothing recorded: no window
  p.Record(1, 7, 0);
  EXPECT_FALSE(p.TakeSummary(9999, 7).has_value());
}

TEST(ProbeStats, SummaryLine) {
  ProbeStats p;
  for (int i = 0; i < 600; ++i) p.Record(3, 42, static_cast<uint64_t>(i) * 9000 / 599);
  const std::optional<std::string> s = p.TakeSummary(10000, 42);
  ASSERT_TRUE(s.has_value());
  EXPECT_EQ(*s, "game thread probe: 600 calls in 10.0 s (60.0/s); tids 42; window thread 42; callers 1:0 2:0 3:600");
}

TEST(ProbeStats, SummaryResetsTheWindow) {
  ProbeStats p;
  for (int i = 0; i < 10; ++i) p.Record(1, 5, 0);
  ASSERT_TRUE(p.TakeSummary(10000, 5).has_value());
  EXPECT_FALSE(p.TakeSummary(30000, 5).has_value());  // no record since: no window
  p.Record(2, 6, 20000);
  p.Record(2, 6, 25000);
  EXPECT_FALSE(p.TakeSummary(29999, 6).has_value());
  const std::optional<std::string> s = p.TakeSummary(30000, 6);
  ASSERT_TRUE(s.has_value());
  EXPECT_EQ(*s, "game thread probe: 2 calls in 10.0 s (0.2/s); tids 6; window thread 6; callers 1:0 2:2 3:0");
  const ProbeCounts c = p.Counts();
  EXPECT_EQ(c.calls, 12u);
  EXPECT_EQ(c.per_caller, (std::array<uint64_t, kSites>{10, 2, 0}));
}

TEST(ProbeStats, FiveThreadsShowsMore) {
  ProbeStats p;
  for (uint32_t tid = 1; tid <= 5; ++tid) p.Record(1, tid, 0);
  p.Record(1, 2, 1);  // a known tid again: still four shown
  const std::optional<std::string> s = p.TakeSummary(10000, std::nullopt);
  ASSERT_TRUE(s.has_value());
  EXPECT_NE(s->find("tids 1, 2, 3, 4 (+more); "), std::string::npos) << *s;
  EXPECT_NE(s->find("window thread unknown"), std::string::npos) << *s;
  EXPECT_NE(s->find("6 calls"), std::string::npos) << *s;
}

TEST(ProbeStats, CallerOutOfRangeIgnored) {
  ProbeStats p;
  p.Record(0, 1, 0);
  p.Record(4, 1, 0);
  p.Record(-1, 1, 0);
  EXPECT_EQ(p.Counts().calls, 0u);
  EXPECT_FALSE(p.TakeSummary(20000, 1).has_value());  // ignored records start no window
  p.Record(2, 1, 0);
  const ProbeCounts c = p.Counts();
  EXPECT_EQ(c.calls, 1u);
  EXPECT_EQ(c.per_caller, (std::array<uint64_t, kSites>{0, 1, 0}));
}

TEST(ProbeStats, ConcurrentRecordsAllCounted) {
  ProbeStats p;
  std::vector<std::thread> threads;
  for (uint32_t t = 0; t < 4; ++t) {
    threads.emplace_back([&p, t] {
      for (int i = 0; i < 10000; ++i) p.Record(static_cast<int>(t % 3) + 1, t + 100, 0);
    });
  }
  for (auto& t : threads) t.join();
  const ProbeCounts c = p.Counts();
  EXPECT_EQ(c.calls, 40000u);
  EXPECT_EQ(c.per_caller[0] + c.per_caller[1] + c.per_caller[2], 40000u);
  const std::optional<std::string> s = p.TakeSummary(10000, 100);
  ASSERT_TRUE(s.has_value());
  EXPECT_NE(s->find("40000 calls"), std::string::npos) << *s;
}

TEST(ProbeStats, SummaryDueOnlyOnceAWindowIsTenSecondsOld) {
  ProbeStats p;
  EXPECT_FALSE(p.SummaryDue(50000));  // no record: no window
  p.Record(1, 7, 1000);
  EXPECT_FALSE(p.SummaryDue(10999));
  EXPECT_FALSE(p.SummaryDue(500));    // a clock before the window: never due
  EXPECT_TRUE(p.SummaryDue(11000));
  EXPECT_TRUE(p.SummaryDue(11000));   // a read only
  ASSERT_TRUE(p.TakeSummary(11000, 7).has_value());
  EXPECT_FALSE(p.SummaryDue(99999));  // taken: no window until the next record
}

// --- ProbeReporter (final review I1, I2): the tick records, the reporter writes ---

namespace {
struct ReporterRig {
  ProbeStats stats;
  ProbeReporter reporter;
  std::optional<uint32_t> window;  // what the fake window search answers
  int finds = 0;
  std::vector<std::string> lines;
  std::vector<std::thread::id> writers;
  bool Report(uint64_t now) {
    return reporter.Report(
        stats, now,
        [this] {
          ++finds;
          return window;
        },
        [this](const std::string& line) {
          lines.push_back(line);
          writers.push_back(std::this_thread::get_id());
        });
  }
};
}  // namespace

TEST(ProbeReporter, RecordsAloneWriteNothingTheReporterWritesOnceDue) {
  ReporterRig r;
  for (int i = 0; i < 50; ++i) r.stats.Record(1, 9, static_cast<uint64_t>(i) * 100);
  EXPECT_TRUE(r.lines.empty());          // recording never writes
  EXPECT_FALSE(r.Report(9999));          // not due yet
  EXPECT_EQ(r.finds, 0);                 // and no window search for a summary that is not due
  EXPECT_TRUE(r.lines.empty());
  EXPECT_TRUE(r.Report(10000));
  ASSERT_EQ(r.lines.size(), 1u);
  EXPECT_EQ(r.lines[0], "game thread probe: 50 calls in 10.0 s (5.0/s); tids 9; window thread unknown; callers 1:50 2:0 3:0");
  EXPECT_FALSE(r.Report(20000));         // taken: nothing until the next record
  EXPECT_EQ(r.lines.size(), 1u);
}

TEST(ProbeReporter, LateWindowIsNamedFromTheNextSummaryAndThenKept) {
  ReporterRig r;
  r.stats.Record(2, 9, 0);
  ASSERT_TRUE(r.Report(10000));
  EXPECT_NE(r.lines.back().find("; window thread unknown;"), std::string::npos) << r.lines.back();
  EXPECT_EQ(r.finds, 1);
  r.window = 4242;  // the game window appears
  r.stats.Record(2, 9, 10000);
  ASSERT_TRUE(r.Report(20000));
  EXPECT_NE(r.lines.back().find("; window thread 4242;"), std::string::npos) << r.lines.back();
  EXPECT_EQ(r.finds, 2);
  EXPECT_EQ(r.reporter.window_thread(), std::optional<uint32_t>(4242));
  r.window = 7;  // found once: not asked again
  r.stats.Record(2, 9, 20000);
  ASSERT_TRUE(r.Report(30000));
  EXPECT_NE(r.lines.back().find("; window thread 4242;"), std::string::npos) << r.lines.back();
  EXPECT_EQ(r.finds, 2);
  r.reporter.Forget();  // a new install: unknown again, asked again
  r.stats.Record(2, 9, 30000);
  ASSERT_TRUE(r.Report(40000));
  EXPECT_NE(r.lines.back().find("; window thread 7;"), std::string::npos) << r.lines.back();
  EXPECT_EQ(r.finds, 3);
}

TEST(ProbeReporter, SummaryIsWrittenByTheReportingThreadNotTheRecordingOne) {
  ReporterRig r;
  std::atomic<uint32_t> game_tid{0};
  std::thread game([&] {  // stands for the game thread: it only records
    game_tid = GetCurrentThreadId();
    for (int i = 0; i < 600; ++i) r.stats.Record(3, game_tid, static_cast<uint64_t>(i) * 10);
  });
  game.join();
  EXPECT_TRUE(r.lines.empty());
  r.window = 77;
  ASSERT_TRUE(r.Report(10000));
  ASSERT_EQ(r.lines.size(), 1u);
  EXPECT_EQ(r.writers[0], std::this_thread::get_id());  // written here, off the recording thread
  EXPECT_EQ(r.lines[0], "game thread probe: 600 calls in 10.0 s (60.0/s); tids " + std::to_string(game_tid.load()) +
                            "; window thread 77; callers 1:0 2:0 3:600");
}

TEST(ProbeReporter, EmptyCallbacksAreSafe) {
  ProbeStats stats;
  ProbeReporter reporter;
  stats.Record(1, 1, 0);
  EXPECT_TRUE(reporter.Report(stats, 10000, nullptr, nullptr));  // taken, nowhere to write
  EXPECT_FALSE(stats.SummaryDue(20000));
}

// --- WorldsmithRanges / PlanSites ---

namespace {
constexpr uintptr_t kBase = 0x140000000;
constexpr uintptr_t kFn = 0x1000;
// Site offsets: site 1's rel32 fits the qword at +0 (as the map's C1), sites 2 and 3 only the 16-byte block (C2, C3).
constexpr uintptr_t kSite1 = 0x2008, kSite2 = 0x3005, kSite3 = 0x4004;

// A sparse fake of the game's memory (absolute addresses).
struct FakeMemory {
  std::map<uintptr_t, uint8_t> bytes;

  void Call(uintptr_t at, uintptr_t target) {
    bytes[at] = 0xE8;
    const int32_t rel = static_cast<int32_t>(static_cast<int64_t>(target) - static_cast<int64_t>(at + 5));
    uint8_t b[4];
    std::memcpy(b, &rel, 4);
    for (int i = 0; i < 4; ++i) bytes[at + 1 + i] = b[i];
  }
  ReadFn Reader() const {
    return [this](uintptr_t at, void* out, size_t n) {
      auto* o = static_cast<uint8_t*>(out);
      for (size_t i = 0; i < n; ++i) {
        const auto it = bytes.find(at + i);
        if (it == bytes.end()) return false;
        o[i] = it->second;
      }
      return true;
    };
  }
};

Addresses GameThreadAddresses() {
  Addresses a;
  a.game_thread_fn = kFn;
  a.game_thread_site1 = kSite1;
  a.game_thread_site2 = kSite2;
  a.game_thread_site3 = kSite3;
  return a;
}

FakeMemory AllCallingTheFunction() {
  FakeMemory m;
  for (const uintptr_t s : {kSite1, kSite2, kSite3}) m.Call(kBase + s, kBase + kFn);
  return m;
}

const char* const kMissedFn = "the game-thread function signature was not found or not unique";
const char* const kMissedCaller = "its caller signature was not found or not unique";
const char* const kMissedRead = "its bytes cannot be read";
const char* const kMissedE8 = "it is not an E8 call";
const char* const kMissedTarget = "its call does not target the game-thread function (another hook, or an earlier core)";
const char* const kMissedBlock = "its rel32 does not fit one aligned 8- or 16-byte block";
const char* const kMissedOverlap = "its patch block would overlap bytes Worldsmith patches";

void ExpectPlanned(const SitePlan& p, int n, uintptr_t site) {
  EXPECT_EQ(p.n, n);
  EXPECT_EQ(p.site, site) << "site " << n << ": " << p.missed;
  EXPECT_EQ(p.missed, "") << "site " << n;
}
void ExpectMissed(const SitePlan& p, int n, const char* reason) {
  EXPECT_EQ(p.n, n);
  EXPECT_EQ(p.site, 0u) << "site " << n;
  EXPECT_EQ(p.missed, reason) << "site " << n;
}
}  // namespace

TEST(WorldsmithRanges, FunctionEntryAndScriptTickEmptyFieldsSkipped) {
  Addresses a;
  EXPECT_TRUE(WorldsmithRanges(a, kBase).empty());
  a.game_thread_fn = kFn;
  a.script_tick = 0x5000;
  const std::vector<Range> r = WorldsmithRanges(a, kBase);
  ASSERT_EQ(r.size(), 2u);
  EXPECT_EQ(r[0].at, kBase + kFn);
  EXPECT_EQ(r[0].size, 8u);
  EXPECT_EQ(r[1].at, kBase + 0x5000);
  EXPECT_EQ(r[1].size, 8u);
  a.game_thread_fn.reset();
  const std::vector<Range> only_tick = WorldsmithRanges(a, kBase);
  ASSERT_EQ(only_tick.size(), 1u);
  EXPECT_EQ(only_tick[0].at, kBase + 0x5000);
}

TEST(PlanSites, WorldsmithRangesCoverInvSubmitTxn) {
  Addresses a;
  a.inv_submit_txn = 0x5000;  // Worldsmith hooks INV_SUBMIT_TXN's entry (events.rs); Yoobe only calls it
  const std::vector<Range> r = WorldsmithRanges(a, kBase);
  ASSERT_EQ(r.size(), 1u);
  EXPECT_EQ(r[0].at, kBase + 0x5000);
  EXPECT_EQ(r[0].size, 8u);
  a.game_thread_fn = kFn;
  a.script_tick = 0x6000;
  const std::vector<Range> all = WorldsmithRanges(a, kBase);
  ASSERT_EQ(all.size(), 3u);
  EXPECT_TRUE(std::any_of(all.begin(), all.end(), [](const Range& x) { return x.at == kBase + 0x5000 && x.size == 8; }));
}

TEST(PlanSites, AllThreeWhenEachCallTargetsTheFunction) {
  const FakeMemory m = AllCallingTheFunction();
  const Addresses a = GameThreadAddresses();
  const auto plan = PlanSites(a, kBase, m.Reader(), WorldsmithRanges(a, kBase));
  ExpectPlanned(plan[0], 1, kBase + kSite1);
  ExpectPlanned(plan[1], 2, kBase + kSite2);
  ExpectPlanned(plan[2], 3, kBase + kSite3);
}

TEST(PlanSites, CallToAnotherTargetIsMissedOthersKept) {
  FakeMemory m = AllCallingTheFunction();
  m.Call(kBase + kSite2, kBase + 0x9000);  // already re-pointed (another hook, or an earlier core)
  const Addresses a = GameThreadAddresses();
  const auto plan = PlanSites(a, kBase, m.Reader(), {});
  ExpectPlanned(plan[0], 1, kBase + kSite1);
  ExpectMissed(plan[1], 2, kMissedTarget);
  ExpectPlanned(plan[2], 3, kBase + kSite3);
}

TEST(PlanSites, MissingBodyMissesAllThree) {
  const FakeMemory m = AllCallingTheFunction();
  Addresses a = GameThreadAddresses();
  a.game_thread_fn.reset();
  const auto plan = PlanSites(a, kBase, m.Reader(), {});
  for (int i = 0; i < kSites; ++i) ExpectMissed(plan[i], i + 1, kMissedFn);
}

TEST(PlanSites, MissingCallerMissesOnlyThatSite) {
  const FakeMemory m = AllCallingTheFunction();
  Addresses a = GameThreadAddresses();
  a.game_thread_site3.reset();
  const auto plan = PlanSites(a, kBase, m.Reader(), {});
  ExpectPlanned(plan[0], 1, kBase + kSite1);
  ExpectPlanned(plan[1], 2, kBase + kSite2);
  ExpectMissed(plan[2], 3, kMissedCaller);
}

TEST(PlanSites, UnreadableSiteIsMissed) {
  FakeMemory m = AllCallingTheFunction();
  m.bytes.erase(kBase + kSite1 + 4);  // the rel32's last byte cannot be read
  const Addresses a = GameThreadAddresses();
  const auto plan = PlanSites(a, kBase, m.Reader(), {});
  ExpectMissed(plan[0], 1, kMissedRead);
  ExpectPlanned(plan[1], 2, kBase + kSite2);
  ExpectPlanned(plan[2], 3, kBase + kSite3);
}

TEST(PlanSites, NotAnE8CallIsMissed) {
  FakeMemory m = AllCallingTheFunction();
  m.bytes[kBase + kSite2] = 0xE9;  // a jmp now (someone else's patch)
  const Addresses a = GameThreadAddresses();
  const auto plan = PlanSites(a, kBase, m.Reader(), {});
  ExpectMissed(plan[1], 2, kMissedE8);
  ExpectPlanned(plan[0], 1, kBase + kSite1);
}

TEST(PlanSites, Rel32OutsideOneBlockIsMissed) {
  FakeMemory m = AllCallingTheFunction();
  Addresses a = GameThreadAddresses();
  a.game_thread_site3 = 0x500D;  // its rel32 (+0x500E..0x5011) crosses a 16-byte boundary
  m.Call(kBase + 0x500D, kBase + kFn);
  const auto plan = PlanSites(a, kBase, m.Reader(), {});
  ExpectMissed(plan[2], 3, kMissedBlock);
  ExpectPlanned(plan[0], 1, kBase + kSite1);
}

TEST(PlanSites, OverlapWithProtectedRangeIsMissed) {
  const FakeMemory m = AllCallingTheFunction();
  const Addresses a = GameThreadAddresses();
  // Site 2's block is the 16 bytes at +0x3000. A range over its last byte overlaps it.
  const Range over_end[] = {{kBase + 0x300F, 8}};
  auto plan = PlanSites(a, kBase, m.Reader(), over_end);
  ExpectMissed(plan[1], 2, kMissedOverlap);
  ExpectPlanned(plan[0], 1, kBase + kSite1);
  ExpectPlanned(plan[2], 3, kBase + kSite3);
  // Site 1's block is the qword at +0x2008: a range covering it whole is an overlap too.
  const Range covering[] = {{kBase + 0x2000, 0x20}};
  plan = PlanSites(a, kBase, m.Reader(), covering);
  ExpectMissed(plan[0], 1, kMissedOverlap);
  // Ranges that only touch a block (end at its start, start at its end) do not overlap.
  const Range touching[] = {{kBase + 0x3010, 8}, {kBase + 0x2FF8, 8}, {kBase + 0x2010, 8}, {kBase + 0x2000, 8}};
  plan = PlanSites(a, kBase, m.Reader(), touching);
  ExpectPlanned(plan[0], 1, kBase + kSite1);
  ExpectPlanned(plan[1], 2, kBase + kSite2);
  ExpectPlanned(plan[2], 3, kBase + kSite3);
}

TEST(PlanSites, PhaseOneConstants) {
  EXPECT_TRUE(kProbeEnabled);
  EXPECT_FALSE(kQueueEnabled);
  EXPECT_EQ(kCallTimeout, 5000ms);
  EXPECT_EQ(kSummaryEveryMs, 10000u);
  EXPECT_EQ(kSites, 3);
}

// --- The probe hook on a fake page (game_thread_win.cpp) ---
//
// One RWX page stands for the game image (base = page, the Addresses fields are page offsets):
//   +0x100 the function: `jmp [rip+2]; int3 int3; dq FakeFlush` (its first 8 bytes are one whole thunk, so a
//          Worldsmith-style 8-byte entry jump can replace them without touching the target qword at +0x108);
//   +0x213 caller 1, its E8 at +0x217 (rel32 +0x218..0x21b: in the qword at +0x218);
//   +0x300 caller 2, C3-shaped, its E8 at +0x304 (rel32 +0x305..0x308: in the 16-byte block at +0x300);
//   +0x381 caller 3, its E8 at +0x385 (rel32 +0x386..0x389: in the 16-byte block at +0x380);
//   +0x400 a Worldsmith-style thunk: appends "ws", then jumps to FakeFlush;
//   +0x480 another function (`jmp [rip+2]` to FakeOther), for a call re-pointed by someone else.
// Each caller is `sub rsp,0x28; call; [mov al,1;] add rsp,0x28; ret`.

namespace {
constexpr uintptr_t kPageFn = 0x100, kPageWs = 0x400, kPageOther = 0x480;
constexpr uintptr_t kCaller[kSites] = {0x213, 0x300, 0x381};
constexpr uintptr_t kE8[kSites] = {0x217, 0x304, 0x385};

// Each event is a name and how many probe calls had been counted (since the test began) when it happened.
std::mutex g_events_mutex;
std::vector<std::pair<std::string, uint64_t>> g_events;
uint64_t g_calls_before = 0;
HANDLE g_entered = nullptr;  // set: FakeFlush blocks on g_release, after signalling g_entered
HANDLE g_release = nullptr;

void Event(const char* name) {
  const uint64_t calls = ProcessProbe().Counts().calls - g_calls_before;
  std::lock_guard lock(g_events_mutex);
  g_events.emplace_back(name, calls);
}
void FakeFlush() {
  Event("fn");
  if (g_entered) {
    SetEvent(g_entered);
    WaitForSingleObject(g_release, INFINITE);
  }
}
void FakeWs() { Event("ws"); }
void FakeOther() { Event("other"); }

using VoidFn = void (*)();
VoidFn g_second_prev = nullptr;
void SecondDetour() {
  Event("second");
  g_second_prev();
}

void PutBytes(uint8_t* p, std::initializer_list<uint8_t> b) { std::memcpy(p, b.begin(), b.size()); }
void PutQword(uint8_t* p, uint64_t v) { std::memcpy(p, &v, 8); }
void PutCall(uint8_t* page, uintptr_t e8, uintptr_t target) {
  page[e8] = 0xE8;
  const int32_t rel = static_cast<int32_t>(static_cast<int64_t>(target) - static_cast<int64_t>(e8 + 5));
  std::memcpy(page + e8 + 1, &rel, 4);
}
void PutJmpThunk(uint8_t* page, uintptr_t at, const void* to) {  // jmp [rip+2]; int3 int3; dq to
  PutBytes(page + at, {0xFF, 0x25, 0x02, 0x00, 0x00, 0x00, 0xCC, 0xCC});
  PutQword(page + at + 8, reinterpret_cast<uint64_t>(to));
}

std::filesystem::path FreshGameThreadLogDir() {
  static std::atomic<int> n{0};
  const auto tick = std::chrono::steady_clock::now().time_since_epoch().count();
  auto dir = std::filesystem::temp_directory_path() /
             ("leonida-game-thread-" + std::to_string(tick) + "-" + std::to_string(++n));
  std::filesystem::create_directories(dir);
  return dir;
}

struct FakeGameThread {
  uint8_t* page = nullptr;
  std::filesystem::path dir = FreshGameThreadLogDir();
  LogFile log{dir};
  HookRegistry hooks;
  std::mutex mutex;

  FakeGameThread() {
    page = static_cast<uint8_t*>(VirtualAlloc(nullptr, 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
    std::memset(page, 0xCC, 0x1000);
    PutJmpThunk(page, kPageFn, reinterpret_cast<const void*>(&FakeFlush));
    for (int k = 0; k < kSites; ++k) {
      uint8_t* c = page + kCaller[k];
      PutBytes(c, {0x48, 0x83, 0xEC, 0x28});  // sub rsp,0x28
      PutCall(page, kE8[k], kPageFn);
      if (k == 1)
        PutBytes(c + 9, {0xB0, 0x01, 0x48, 0x83, 0xC4, 0x28, 0xC3});  // mov al,1; add rsp,0x28; ret (C3-shaped)
      else
        PutBytes(c + 9, {0x48, 0x83, 0xC4, 0x28, 0xC3});  // add rsp,0x28; ret
    }
    // Worldsmith-style thunk: sub rsp,0x28; mov rax, FakeWs; call rax; add rsp,0x28; jmp [rip] -> FakeFlush.
    uint8_t* t = page + kPageWs;
    PutBytes(t, {0x48, 0x83, 0xEC, 0x28, 0x48, 0xB8});
    PutQword(t + 6, reinterpret_cast<uint64_t>(&FakeWs));
    PutBytes(t + 14, {0xFF, 0xD0, 0x48, 0x83, 0xC4, 0x28, 0xFF, 0x25, 0, 0, 0, 0});
    PutQword(t + 26, reinterpret_cast<uint64_t>(&FakeFlush));
    PutJmpThunk(page, kPageOther, reinterpret_cast<const void*>(&FakeOther));
    FlushInstructionCache(GetCurrentProcess(), page, 0x1000);
    g_calls_before = ProcessProbe().Counts().calls;
    std::lock_guard lock(g_events_mutex);
    g_events.clear();
  }
  ~FakeGameThread() {
    hooks.RemoveAll();  // a test that failed half-way leaves nothing patched
    VirtualFree(page, 0, MEM_RELEASE);
  }
  FakeGameThread(const FakeGameThread&) = delete;
  FakeGameThread& operator=(const FakeGameThread&) = delete;

  uintptr_t base() const { return reinterpret_cast<uintptr_t>(page); }
  static Addresses Offsets() {
    Addresses a;
    a.game_thread_fn = kPageFn;
    a.game_thread_site1 = kE8[0];
    a.game_thread_site2 = kE8[1];
    a.game_thread_site3 = kE8[2];
    return a;
  }
  bool Install() { return InstallGameThread(log, base(), Offsets(), hooks, mutex); }
  void Call(int n) { reinterpret_cast<VoidFn>(page + kCaller[n - 1])(); }
  std::string Log() const {
    std::ifstream f(log.path(), std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
  }
  bool Logged(const std::string& text) const { return Log().find(text) != std::string::npos; }
  // Worldsmith's vmhook::patch on the function: one 8-byte store of E9 rel32 + 3x 90 over its entry.
  void WsPatchEntry() {
    uint8_t b[8] = {0xE9, 0, 0, 0, 0, 0x90, 0x90, 0x90};
    const int32_t rel = static_cast<int32_t>(kPageWs - (kPageFn + 5));
    std::memcpy(b + 1, &rel, 4);
    uint64_t v;
    std::memcpy(&v, b, 8);
    reinterpret_cast<std::atomic<uint64_t>*>(page + kPageFn)->store(v);
    FlushInstructionCache(GetCurrentProcess(), page + kPageFn, 8);
  }
};

// What the summary's "window thread" field reads in this process right now.
std::string GameWindowThreadText() {
  const std::optional<uint32_t> tid = GameWindowThread();
  return tid ? std::to_string(*tid) : std::string("unknown");
}

std::vector<std::pair<std::string, uint64_t>> TakeEvents() {
  std::lock_guard lock(g_events_mutex);
  return std::exchange(g_events, {});
}
using Events = std::vector<std::pair<std::string, uint64_t>>;
}  // namespace

TEST(GameThreadHook, CountsEachCallerTickBeforeFunction) {
  FakeGameThread g;
  const ProbeCounts before = ProcessProbe().Counts();
  ASSERT_TRUE(g.Install()) << g.Log();
  for (int n = 1; n <= kSites; ++n) {
    EXPECT_TRUE(g.Logged("game thread: hooked site " + std::to_string(n) + " at 0x")) << g.Log();
  }
  EXPECT_TRUE(g.Logged("game thread probe: 3 of 3 sites hooked; log only, the game-thread queue is closed")) << g.Log();
  EXPECT_TRUE(g.Logged("(image+0x217), previous target 0x")) << g.Log();
  g.Call(2);
  g.Call(2);
  g.Call(3);
  const ProbeCounts after = ProcessProbe().Counts();
  EXPECT_EQ(after.calls - before.calls, 3u);
  const std::array<uint64_t, kSites> per = {after.per_caller[0] - before.per_caller[0],
                                            after.per_caller[1] - before.per_caller[1],
                                            after.per_caller[2] - before.per_caller[2]};
  EXPECT_EQ(per, (std::array<uint64_t, kSites>{0, 2, 1}));
  // Each pass counted (the tick) before the function ran.
  EXPECT_EQ(TakeEvents(), (Events{{"fn", 1}, {"fn", 2}, {"fn", 3}}));
  EXPECT_TRUE(g.hooks.RemoveAll());
  for (int n = 1; n <= kSites; ++n) {
    EXPECT_TRUE(g.Logged("game thread: site " + std::to_string(n) + " restored")) << g.Log();
  }
  EXPECT_TRUE(g.Logged(" calls in total")) << g.Log();
  g.Call(1);  // restored: no tick any more
  EXPECT_EQ(TakeEvents(), (Events{{"fn", 3}}));
}

TEST(GameThreadHook, RemoveRestoresEveryByteAndWaitsForInFlight) {
  FakeGameThread g;
  std::vector<uint8_t> snapshot(g.page, g.page + 0x1000);
  ASSERT_TRUE(g.Install()) << g.Log();
  EXPECT_NE(std::memcmp(g.page, snapshot.data(), snapshot.size()), 0);  // the three rel32s were re-pointed
  g.Call(1);
  EXPECT_EQ(g.hooks.Count(), 1u);
  EXPECT_TRUE(g.hooks.RemoveAll());
  EXPECT_EQ(g.hooks.Count(), 0u);
  EXPECT_EQ(std::memcmp(g.page, snapshot.data(), snapshot.size()), 0);  // the stubs live on their own pages
  EXPECT_EQ(gate::InFlight(), 0);
}

TEST(GameThreadHook, RemoveWaitsForAThreadInsideTheDetour) {
  FakeGameThread g;
  ASSERT_TRUE(g.Install()) << g.Log();
  g_entered = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  g_release = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  std::thread game([&] { g.Call(1); });
  EXPECT_EQ(WaitForSingleObject(g_entered, 5000), WAIT_OBJECT_0);  // the game thread is inside FakeFlush
  EXPECT_EQ(gate::InFlight(), 1);
  std::atomic<bool> returned{false};
  bool removed = false;
  std::thread remover([&] {
    removed = g.hooks.RemoveAll();
    returned = true;
  });
  std::this_thread::sleep_for(300ms);
  EXPECT_FALSE(returned.load());  // still waiting for the thread inside the detour
  SetEvent(g_release);
  game.join();
  remover.join();
  EXPECT_TRUE(removed);
  EXPECT_EQ(gate::InFlight(), 0);
  CloseHandle(g_entered);
  CloseHandle(g_release);
  g_entered = g_release = nullptr;
}

TEST(GameThreadHook, SiteChangedBeforeInstallIsSkipped) {
  FakeGameThread g;
  PutCall(g.page, kE8[2], kPageOther);  // someone re-pointed caller 3's call first
  const std::vector<uint8_t> caller3(g.page + 0x380, g.page + 0x390);
  ASSERT_TRUE(g.Install()) << g.Log();
  EXPECT_TRUE(g.Logged("missed game_thread_site 3: ")) << g.Log();
  EXPECT_TRUE(g.Logged("game thread: hooked site 1 at 0x")) << g.Log();
  EXPECT_TRUE(g.Logged("game thread: hooked site 2 at 0x")) << g.Log();
  EXPECT_FALSE(g.Logged("game thread: hooked site 3")) << g.Log();
  EXPECT_TRUE(g.Logged("game thread probe: 2 of 3 sites hooked; log only, the game-thread queue is closed")) << g.Log();
  EXPECT_EQ(std::memcmp(g.page + 0x380, caller3.data(), caller3.size()), 0);  // left alone
  g.Call(3);
  g.Call(1);
  EXPECT_EQ(TakeEvents(), (Events{{"other", 0}, {"fn", 1}}));
  EXPECT_TRUE(g.hooks.RemoveAll());
}

TEST(GameThreadHook, LaterHookOwnsSiteLeavesStubPassThrough) {
  FakeGameThread g;
  ASSERT_TRUE(g.Install()) << g.Log();
  CallSiteHook second;
  std::string err;
  ASSERT_TRUE(second.Install(g.base() + kE8[0], reinterpret_cast<const void*>(&SecondDetour), &err)) << err;
  g_second_prev = reinterpret_cast<VoidFn>(second.previous());
  g.Call(1);
  EXPECT_EQ(TakeEvents(), (Events{{"second", 0}, {"fn", 1}}));
  EXPECT_TRUE(g.hooks.RemoveAll());
  EXPECT_TRUE(g.Logged("game thread: site 1 left as a pass-through (a later hook owns it)")) << g.Log();
  EXPECT_TRUE(g.Logged("game thread: site 2 restored")) << g.Log();
  g.Call(1);  // through the later hook, then our stub, now a pass-through: no tick
  EXPECT_EQ(TakeEvents(), (Events{{"second", 1}, {"fn", 1}}));
  EXPECT_EQ(second.Remove(), CallSiteHook::Removed::Restored);
  g.Call(1);
  EXPECT_EQ(TakeEvents(), (Events{{"fn", 1}}));
}

TEST(GameThreadHook, ChainsIntoAPrePatchedFunctionEntry) {
  FakeGameThread g;
  g.WsPatchEntry();  // Worldsmith loaded first
  uint8_t entry[8];
  std::memcpy(entry, g.page + kPageFn, sizeof entry);
  ASSERT_TRUE(g.Install()) << g.Log();
  EXPECT_EQ(std::memcmp(g.page + kPageFn, entry, sizeof entry), 0);  // install never touches its 8 bytes
  g.Call(1);
  EXPECT_EQ(TakeEvents(), (Events{{"ws", 1}, {"fn", 1}}));  // our tick, then Worldsmith's, then the function
  EXPECT_TRUE(g.hooks.RemoveAll());
  EXPECT_EQ(std::memcmp(g.page + kPageFn, entry, sizeof entry), 0);  // nor does removal
  g.Call(1);
  EXPECT_EQ(TakeEvents(), (Events{{"ws", 1}, {"fn", 1}}));
}

TEST(GameThreadHook, QueueStaysClosedWhileHooked) {
  FakeGameThread g;
  ASSERT_TRUE(g.Install()) << g.Log();
  bool ran = false;
  EXPECT_FALSE(ProcessQueue().open());
  EXPECT_FALSE(ProcessQueue().Enqueue([&] { ran = true; }));
  g.Call(1);
  EXPECT_FALSE(ran);
  EXPECT_TRUE(g.hooks.RemoveAll());
  EXPECT_FALSE(ProcessQueue().Enqueue([&] { ran = true; }));
  EXPECT_FALSE(ran);
}

// Final review I2: the tick on the (fake) game thread only counts; ReportProbeAt, on this thread, writes the summary
// line, which names the game thread's id. Before the install and after the remover ReportProbe writes nothing.
TEST(GameThreadHook, TickOnlyRecordsReportProbeWritesTheSummaryOffTheGameThread) {
  FakeGameThread g;
  const uint64_t later = GetTickCount64() + 10 * kSummaryEveryMs;
  ProcessProbe().TakeSummary(later, std::nullopt);  // drop a window an earlier test may have left
  EXPECT_FALSE(ReportProbeAt(later));               // not installed: nothing to report to
  ASSERT_TRUE(g.Install()) << g.Log();
  std::atomic<uint32_t> game_tid{0};
  std::thread game([&] {
    game_tid = GetCurrentThreadId();
    for (int i = 0; i < 5; ++i) g.Call(1);
    g.Call(2);
  });
  game.join();
  EXPECT_FALSE(g.Logged(" calls in ")) << g.Log();  // the tick wrote nothing
  const uint64_t due = GetTickCount64() + kSummaryEveryMs;
  EXPECT_TRUE(ProcessProbe().SummaryDue(due));      // the window is still there for the reporter
  EXPECT_FALSE(ReportProbeAt(due - kSummaryEveryMs));  // not due yet
  ASSERT_TRUE(ReportProbeAt(due));
  const std::string window = GameWindowThreadText();
  EXPECT_TRUE(g.Logged("game thread probe: 6 calls in ")) << g.Log();
  EXPECT_TRUE(g.Logged("; tids " + std::to_string(game_tid.load()) + "; window thread " + window +
                       "; callers 1:5 2:1 3:0"))
      << g.Log();
  EXPECT_FALSE(ReportProbeAt(due + kSummaryEveryMs));  // taken
  EXPECT_TRUE(g.hooks.RemoveAll());
  g.Call(1);  // restored: not counted
  ProcessProbe().Record(1, 1, due);  // even with a window due, the removed probe reports nothing
  EXPECT_FALSE(ReportProbeAt(due + 2 * kSummaryEveryMs));
  ProcessProbe().TakeSummary(due + 2 * kSummaryEveryMs, std::nullopt);
  const std::string log = g.Log();
  EXPECT_EQ(log.find("game thread probe: 1 calls in "), std::string::npos) << log;
}

// ReportProbe may run on the overlay thread while the remover runs on another: it never writes after the remover.
TEST(GameThreadHook, ReportProbeRacingTheRemoverIsSafe) {
  for (int round = 0; round < 10; ++round) {
    FakeGameThread g;
    ASSERT_TRUE(g.Install()) << g.Log();
    std::atomic<bool> stop{false};
    std::thread reporter([&] {
      uint64_t t = GetTickCount64();
      while (!stop.load()) {
        ProcessProbe().Record(1, 1, t);
        t += kSummaryEveryMs;
        ReportProbeAt(t);
        std::this_thread::sleep_for(1ms);  // the overlay calls it every ~50 ms; a tight loop would starve the remover
      }
    });
    std::this_thread::sleep_for(1ms);
    EXPECT_TRUE(g.hooks.RemoveAll());
    const size_t size_after_remove = g.Log().size();
    std::this_thread::sleep_for(5ms);
    stop = true;
    reporter.join();
    EXPECT_EQ(g.Log().size(), size_after_remove) << "a line was written after the remover";
  }
}
