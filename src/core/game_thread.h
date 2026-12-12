// SPDX-License-Identifier: GPL-3.0-or-later
// from worldsmith by worldsmithh (gamethread.rs, vmhook.rs)
// The game thread (docs/ws-phase1-plumbing-map.md section 1): the thread that runs the function Worldsmith hooks for
// its engine calls. Yoobe reaches the same context by re-pointing the three calls INTO that function (CallSiteHook),
// never touching Worldsmith's own bytes at its entry. This file is the pure part: the work queue, the blocking call
// over it, the log-only probe's counters and the planning of the three sites; the Windows hook builds on them.
//
// Phase 1: the probe only counts (which thread, how often, which caller). The queue is CLOSED: kQueueEnabled is a
// compile-time false, ProcessQueue() is built with it and nothing can open it, so no job ever runs on the game thread.
#pragma once
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <exception>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "addresses.h"

namespace leonida::game_thread {

inline constexpr bool kProbeEnabled = true;    // phase 1: the log-only probe is installed
inline constexpr bool kQueueEnabled = false;   // phase 1: CLOSED until docs/in-game-checks.md "Worldsmith phase 1" passes
inline constexpr std::chrono::milliseconds kCallTimeout{5000};  // Worldsmith's call() waits 5 s
inline constexpr uint64_t kSummaryEveryMs = 10000;              // one probe summary line per 10 s window
inline constexpr int kSites = 3;                                // the function's three direct callers

// Work for the game thread. Any thread may Enqueue while the queue is open; only the game-thread detour calls Drain,
// which runs the jobs queued before it started, once, in FIFO order, and never waits (if another thread holds the
// queue's lock it drains nothing this time). A job queued during a Drain waits for the next one. A job that throws
// is reported through NativeLog ("game job threw ...") and does not stop the others. Once closed (by construction,
// or Close) it stays closed: there is no Open.
class GameQueue {
 public:
  explicit GameQueue(bool open);
  bool Enqueue(std::function<void()> job);  // false (job dropped) when closed, or for an empty job
  void Drain();
  void Close();  // refuses from now on; drops what is queued (a RunOnGameThread caller waiting on it returns nullopt)
  bool open() const;
  size_t Size() const;

 private:
  mutable std::mutex mutex_;
  std::deque<std::function<void()>> jobs_;
  bool open_;
};

// The process-wide queue: GameQueue(kQueueEnabled). There is no way to open it.
GameQueue& ProcessQueue();

// True only inside Drain (of any GameQueue), on the draining thread.
bool InGameThread();

namespace detail {
template <class R>
struct CallState {
  std::mutex mutex;
  std::condition_variable done_cv;
  std::optional<R> result;
  bool started = false;    // the job began running `fn` (set only if not abandoned)
  bool done = false;
  bool abandoned = false;  // the caller gave up before the job started (set only if not started)
};

// Owned (through a shared_ptr) by the queued job and its copies only. When the last copy goes without the job having
// finished, i.e. the queue dropped it (Close) or was destroyed with it, this settles the call with no result and wakes
// the caller at once instead of leaving it to wait out its timeout. After a job that ran it does nothing.
template <class R>
struct WakeOnDrop {
  explicit WakeOnDrop(std::shared_ptr<CallState<R>> s) : state(std::move(s)) {}
  WakeOnDrop(const WakeOnDrop&) = delete;
  WakeOnDrop& operator=(const WakeOnDrop&) = delete;
  ~WakeOnDrop() {
    {
      std::lock_guard lock(state->mutex);
      if (state->done) return;
      state->done = true;  // `result` stays empty: the caller gets nullopt
    }
    state->done_cv.notify_all();
  }
  std::shared_ptr<CallState<R>> state;
};
}  // namespace detail

// Runs `fn` on the game thread and returns its result. On the game thread it runs inline. If the queue refuses the
// job (closed) it returns nullopt at once. Otherwise it waits up to `timeout` for a Drain to START the job: if none
// has by then, it gives up (nullopt) and the job, if drained later, does nothing. Once the job has started, the
// caller waits for it to finish, past the timeout, so `fn` may safely capture the caller's locals by reference (game
// jobs must be short). A queued `fn` that throws gives nullopt as soon as it throws (the drain logs it); inline, the
// exception reaches the enclosing job. If the queue drops the job unrun (Close), the caller gets nullopt at once.
// The caller must not hold anything the game thread needs.
template <class R>
std::optional<R> RunOnGameThread(GameQueue& q, std::function<R()> fn, std::chrono::milliseconds timeout = kCallTimeout) {
  if (!fn) return std::nullopt;
  if (InGameThread()) return fn();
  auto state = std::make_shared<detail::CallState<R>>();
  auto wake = std::make_shared<detail::WakeOnDrop<R>>(state);
  const bool queued = q.Enqueue([state, wake, fn = std::move(fn)] {
    {
      std::lock_guard lock(state->mutex);
      if (state->abandoned) return;  // its caller has given up: do nothing
      state->started = true;         // from now on the caller waits for the end
    }
    std::optional<R> result;
    std::exception_ptr error;
    try {
      result.emplace(fn());
    } catch (...) {
      error = std::current_exception();
    }
    {
      std::lock_guard lock(state->mutex);
      state->result = std::move(result);
      state->done = true;
    }
    state->done_cv.notify_all();
    if (error) std::rethrow_exception(error);  // Drain logs it
  });
  wake.reset();  // from here only the queued job owns it
  if (!queued) return std::nullopt;
  std::unique_lock lock(state->mutex);
  if (!state->done_cv.wait_for(lock, timeout, [&] { return state->done; })) {
    if (!state->started) {
      state->abandoned = true;  // not started: the job will do nothing
      return std::nullopt;
    }
    state->done_cv.wait(lock, [&] { return state->done; });  // started: `fn` may use our locals until it ends
  }
  return std::move(state->result);
}

// The probe's counts since the start (not just the current window).
struct ProbeCounts {
  uint64_t calls = 0;
  std::array<uint64_t, kSites> per_caller{};  // [0] is caller 1
};

// Counters for the log-only probe. Record is lock-free (atomics only: no lock, no allocation, no I/O) and safe from any
// thread, so the detour can call it on every pass. A window starts at the first Record after the previous summary;
// TakeSummary gives one line once the window is kSummaryEveryMs old, and resets it:
//   game thread probe: <calls> calls in <s.s> s (<r.r>/s); tids <t1>[, <t2>...][ (+more)]; window thread <tid|unknown>;
//   callers 1:<a> 2:<b> 3:<c>
// At most 4 distinct thread ids are kept per window; a fifth sets "(+more)". Of several threads calling TakeSummary
// at once, the one that wins the CAS on the window start formats the line; the others get nullopt. Records racing
// with a summary may land in either window (the totals stay exact).
class ProbeStats {
 public:
  void Record(int caller, uint32_t tid, uint64_t now_ms);  // caller 1..3, else ignored
  // True once a window is kSummaryEveryMs old at `now_ms` (TakeSummary would give a line, unless another thread takes
  // it first). A read only.
  bool SummaryDue(uint64_t now_ms) const;
  std::optional<std::string> TakeSummary(uint64_t now_ms, std::optional<uint32_t> window_tid);
  ProbeCounts Counts() const;

 private:
  static constexpr uint64_t kNoWindow = ~uint64_t{0};
  static constexpr size_t kTids = 4;
  std::atomic<uint64_t> total_{0};
  std::array<std::atomic<uint64_t>, kSites> total_per_caller_{};
  std::atomic<uint64_t> window_start_{kNoWindow};
  std::atomic<uint64_t> window_calls_{0};
  std::array<std::atomic<uint64_t>, kSites> window_per_caller_{};
  std::array<std::atomic<uint64_t>, kTids> tids_{};  // tid + 1; 0 = free
  std::atomic<bool> more_tids_{false};
};

// The process-wide probe counters (constant-initialized: the first call, even from the game thread, takes no lock).
ProbeStats& ProcessProbe();

// The probe's report half (final review I1, I2). The detour's tick only Records, so nothing on the game's frame path
// does I/O while the game holds its locks. A thread we already have, which holds no game lock, calls Report often
// (the menu overlay thread, ~20 times a second): while no window is due it returns at once; once one is, it asks
// `find` for the game window's thread, takes the summary and passes the line to `write`. `find` is asked only while
// the window thread is still unknown and its first answer is kept, so a game window that appears after the install
// (darner starts the core before the game window exists) is named from the next summary on. One thread at a time.
class ProbeReporter {
 public:
  using FindWindowThread = std::function<std::optional<uint32_t>()>;
  using WriteLine = std::function<void(const std::string&)>;
  bool Report(ProbeStats& stats, uint64_t now_ms, const FindWindowThread& find, const WriteLine& write);  // true: wrote
  std::optional<uint32_t> window_thread() const { return window_; }
  void Forget() { window_.reset(); }  // unknown again (a new install)

 private:
  std::optional<uint32_t> window_;
};

// Reads `n` bytes of the game's memory at absolute address `at` into `out`; false if they cannot be read.
using ReadFn = std::function<bool(uintptr_t at, void* out, size_t n)>;

// Absolute byte range [at, at + size).
struct Range {
  uintptr_t at = 0;
  size_t size = 0;
};

// One call site's plan: `n` is 1..3; `site` the absolute address of its E8 (0 if missed, and then `missed` holds the
// reason, logged as "missed game_thread_site <n>: <reason>").
struct SitePlan {
  int n = 0;
  uintptr_t site = 0;
  std::string missed;
};

// The bytes Worldsmith patches near what Yoobe patches, as absolute ranges: its 8-byte jump at the game-thread
// function's entry, at the PLAYER_PED_ID entry and at the INV_SUBMIT_TXN entry. Fields that are empty are skipped.
std::vector<Range> WorldsmithRanges(const Addresses& a, uintptr_t base);

// For each of the three sites: installable only if both signatures were found, its 5 bytes can be read, it is an
// `E8 rel32` whose target is the game-thread function, its rel32 fits one aligned 8- or 16-byte block (Rel32Block),
// and that block overlaps none of `protect`. Pure: reads go through `read`.
std::array<SitePlan, kSites> PlanSites(const Addresses& a, uintptr_t base, const ReadFn& read,
                                       std::span<const Range> protect);

}  // namespace leonida::game_thread

// --- Windows (game_thread_win.cpp) ---

namespace leonida {
class LogFile;
class HookRegistry;
}  // namespace leonida

// The detours the three call-site stubs jump to (one per site, so each knows its caller and its own previous). Reached
// from the caller's `call` with no argument (the function reads none, and its callers use neither rax nor the flags
// after it), so a plain C++ function works, as gate::Detour does for the script bridge.
//
// Detour<N>: in-flight + 1; if the gate is open and this thread is not already inside the tick, tick(N); then
// previous[N-1]() (the function, or a hook chained before us, such as Worldsmith's entry jump); in-flight - 1. The
// tick runs BEFORE the function, as Worldsmith's on_tick runs before the function body. Several threads may tick at
// once (the tick is the probe's lock-free Record and nothing else: site 1's caller holds the game's global locks).
namespace leonida::game_thread::gate {

using TickFn = void (*)(int caller) noexcept;

// What each site's call pointed at before us; CallSiteHook::Install publishes site n's into [n-1].
extern std::atomic<uintptr_t> previous[kSites];

void SetTick(TickFn tick);  // set before the hook goes live
void SetOpen(bool open);    // false: every pass goes straight to previous
int InFlight();             // threads inside a detour right now
const void* DetourFor(int n);  // n = 1..3: Detour<n>; nullptr otherwise

}  // namespace leonida::game_thread::gate

namespace leonida::game_thread {

// The log-only probe (phase 1): plans the three sites (PlanSites, protecting WorldsmithRanges), logs each one missed
// as "missed game_thread_site <n>: <reason>" and skips only that one, then re-points each planned call at its
// detour, whose tick only counts the call (ProcessProbe); ReportProbe writes the summary lines. The queue stays
// closed. Registers its remover "game thread" in `hooks` (under `mutex`) before patching; the remover closes the gate,
// restores each site (or leaves its stub a pass-through when a later hook owns it), waits for in-flight 0 (throws
// after 5 s, so the core stays loaded), closes ProcessQueue(), logs the total and ends the reporting (ReportProbe is a
// no-op from then on). Returns true if at least one site is hooked. With kProbeEnabled false it logs
// "game thread probe: off in this build" and patches nothing.
bool InstallGameThread(const LogFile& log, uintptr_t base, const Addresses& a, HookRegistry& hooks, std::mutex& mutex);

// The probe's summary, written off the game thread: from InstallGameThread until its remover, ProbeReporter::Report
// over ProcessProbe() with the game window's thread (game_window.h, resolved lazily) and the probe's log. Called by the
// menu overlay thread on its ~50 ms tick, menu open or not, so a line comes about every 10 s. Before the install and
// after the remover it does nothing; the remover and ReportProbe share one mutex, so it never writes after the log is
// gone. Any thread that holds no game lock (it may write the log file); never throws.
void ReportProbe() noexcept;
// ReportProbe at `now_ms` (a GetTickCount64 value) instead of now; for tests. True if a line was written.
bool ReportProbeAt(uint64_t now_ms) noexcept;

}  // namespace leonida::game_thread
