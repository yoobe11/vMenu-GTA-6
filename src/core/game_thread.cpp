// SPDX-License-Identifier: GPL-3.0-or-later
// from worldsmith by worldsmithh (gamethread.rs, vmhook.rs)
#include "game_thread.h"

#include <cstdio>
#include <cstring>
#include <exception>
#include <string>
#include <utility>

#include "code_patch.h"
#include "native_queue.h"

namespace leonida::game_thread {

static_assert(std::atomic<uint64_t>::is_always_lock_free, "the probe's Record must be lock-free");

namespace {
thread_local int t_drain_depth = 0;

struct DrainScope {
  DrainScope() { ++t_drain_depth; }
  ~DrainScope() { --t_drain_depth; }
  DrainScope(const DrainScope&) = delete;
  DrainScope& operator=(const DrainScope&) = delete;
};
}  // namespace

// --- GameQueue ---

GameQueue::GameQueue(bool open) : open_(open) {}

bool GameQueue::Enqueue(std::function<void()> job) {
  if (!job) return false;
  std::lock_guard lock(mutex_);
  if (!open_) return false;  // closed: `job` is dropped
  jobs_.push_back(std::move(job));
  return true;
}

void GameQueue::Drain() {
  std::deque<std::function<void()>> batch;
  {
    std::unique_lock lock(mutex_, std::try_to_lock);  // never wait on the game thread (gamethread.rs try_lock)
    if (!lock.owns_lock() || jobs_.empty()) return;
    batch.swap(jobs_);
  }
  DrainScope scope;
  for (auto& job : batch) {
    try {
      job();
    } catch (const std::exception& e) {
      NativeLog(std::string("game job threw: ") + e.what());
    } catch (...) {
      NativeLog("game job threw a non-standard exception");
    }
  }
}

void GameQueue::Close() {
  std::deque<std::function<void()>> drop;  // destroyed after the lock is released
  std::lock_guard lock(mutex_);
  open_ = false;
  drop.swap(jobs_);
}

bool GameQueue::open() const {
  std::lock_guard lock(mutex_);
  return open_;
}

size_t GameQueue::Size() const {
  std::lock_guard lock(mutex_);
  return jobs_.size();
}

GameQueue& ProcessQueue() {
  static GameQueue q(kQueueEnabled);
  return q;
}

bool InGameThread() { return t_drain_depth > 0; }

// --- ProbeStats ---

void ProbeStats::Record(int caller, uint32_t tid, uint64_t now_ms) {
  if (caller < 1 || caller > kSites) return;
  const size_t i = static_cast<size_t>(caller - 1);
  total_.fetch_add(1, std::memory_order_relaxed);
  total_per_caller_[i].fetch_add(1, std::memory_order_relaxed);
  uint64_t none = kNoWindow;
  window_start_.compare_exchange_strong(none, now_ms);  // the first record after a summary starts the window
  window_calls_.fetch_add(1, std::memory_order_relaxed);
  window_per_caller_[i].fetch_add(1, std::memory_order_relaxed);
  const uint64_t key = uint64_t{tid} + 1;
  for (auto& slot : tids_) {
    uint64_t seen = slot.load(std::memory_order_relaxed);
    if (seen == 0 && slot.compare_exchange_strong(seen, key)) return;
    if (seen == key) return;  // already kept (or another thread just stored the same tid)
  }
  more_tids_.store(true, std::memory_order_relaxed);
}

bool ProbeStats::SummaryDue(uint64_t now_ms) const {
  const uint64_t start = window_start_.load();
  return start != kNoWindow && now_ms >= start && now_ms - start >= kSummaryEveryMs;
}

std::optional<std::string> ProbeStats::TakeSummary(uint64_t now_ms, std::optional<uint32_t> window_tid) {
  uint64_t start = window_start_.load();
  if (start == kNoWindow || now_ms < start || now_ms - start < kSummaryEveryMs) return std::nullopt;
  if (!window_start_.compare_exchange_strong(start, kNoWindow)) return std::nullopt;  // another thread formats it
  const uint64_t calls = window_calls_.exchange(0);
  std::array<uint64_t, kSites> per{};
  for (size_t i = 0; i < per.size(); ++i) per[i] = window_per_caller_[i].exchange(0);
  std::string tids;
  for (auto& slot : tids_) {
    const uint64_t key = slot.exchange(0);
    if (key == 0) continue;
    if (!tids.empty()) tids += ", ";
    tids += std::to_string(key - 1);
  }
  if (more_tids_.exchange(false)) tids += " (+more)";
  const double seconds = static_cast<double>(now_ms - start) / 1000.0;
  char head[96];
  std::snprintf(head, sizeof head, "game thread probe: %llu calls in %.1f s (%.1f/s); tids ",
                static_cast<unsigned long long>(calls), seconds, static_cast<double>(calls) / seconds);
  std::string line = head;
  line += tids;
  line += "; window thread ";
  line += window_tid ? std::to_string(*window_tid) : std::string("unknown");
  line += "; callers";
  for (size_t i = 0; i < per.size(); ++i) line += " " + std::to_string(i + 1) + ":" + std::to_string(per[i]);
  return line;
}

ProbeCounts ProbeStats::Counts() const {
  ProbeCounts c;
  c.calls = total_.load();
  for (size_t i = 0; i < c.per_caller.size(); ++i) c.per_caller[i] = total_per_caller_[i].load();
  return c;
}

ProbeStats& ProcessProbe() {
  constinit static ProbeStats p;  // no guard, so no lock even on the game thread's first call
  return p;
}

// --- ProbeReporter ---

bool ProbeReporter::Report(ProbeStats& stats, uint64_t now_ms, const FindWindowThread& find, const WriteLine& write) {
  if (!stats.SummaryDue(now_ms)) return false;  // most calls: nothing due, so no window search
  if (!window_ && find) window_ = find();       // asked while unknown; kept once found
  const std::optional<std::string> line = stats.TakeSummary(now_ms, window_);
  if (!line) return false;
  if (write) write(*line);
  return true;
}

// --- Site planning ---

std::vector<Range> WorldsmithRanges(const Addresses& a, uintptr_t base) {
  std::vector<Range> out;
  // Worldsmith's 8-byte entry patches (vmhook.rs patch: E9 rel32 + 3x 90): the game-thread function, PLAYER_PED_ID and
  // INV_SUBMIT_TXN (its InventoryChanged hook, events.rs; Yoobe only calls that function, never patches it).
  for (const auto& f : {a.game_thread_fn, a.script_tick, a.inv_submit_txn}) {
    if (f) out.push_back({base + *f, 8});
  }
  return out;
}

namespace {
bool Overlaps(const CodeBlock& b, const Range& r) { return b.at < r.at + r.size && r.at < b.at + b.size; }
}  // namespace

std::array<SitePlan, kSites> PlanSites(const Addresses& a, uintptr_t base, const ReadFn& read,
                                       std::span<const Range> protect) {
  const std::optional<uintptr_t> sites[kSites] = {a.game_thread_site1, a.game_thread_site2, a.game_thread_site3};
  std::array<SitePlan, kSites> plan;
  for (int k = 0; k < kSites; ++k) {
    SitePlan& p = plan[static_cast<size_t>(k)];
    p.n = k + 1;
    const auto missed = [&p](const char* reason) { p.missed = reason; };
    if (!a.game_thread_fn) {
      missed("the game-thread function signature was not found or not unique");
      continue;
    }
    const std::optional<uintptr_t>& offset = sites[k];
    if (!offset) {
      missed("its caller signature was not found or not unique");
      continue;
    }
    const uintptr_t site = base + *offset;
    uint8_t code[5] = {};
    if (!read || !read(site, code, sizeof code)) {
      missed("its bytes cannot be read");
      continue;
    }
    if (code[0] != 0xE8) {
      missed("it is not an E8 call");
      continue;
    }
    int32_t rel = 0;
    std::memcpy(&rel, code + 1, sizeof rel);
    const uintptr_t target = site + 5 + static_cast<uintptr_t>(static_cast<intptr_t>(rel));
    if (target != base + *a.game_thread_fn) {
      missed("its call does not target the game-thread function (another hook, or an earlier core)");
      continue;
    }
    const std::optional<CodeBlock> block = Rel32Block(site);
    if (!block) {
      missed("its rel32 does not fit one aligned 8- or 16-byte block");
      continue;
    }
    bool overlap = false;
    for (const Range& r : protect) overlap = overlap || Overlaps(*block, r);
    if (overlap) {
      missed("its patch block would overlap bytes Worldsmith patches");
      continue;
    }
    p.site = site;
  }
  return plan;
}

}  // namespace leonida::game_thread
