// SPDX-License-Identifier: GPL-3.0-or-later
#include "native_queue.h"

#include <exception>
#include <string>
#include <utility>

namespace leonida {

namespace {
thread_local int t_pump_depth = 0;

std::mutex g_sink_mutex;
std::function<void(std::string_view)> g_sink;

struct PumpScope {
  PumpScope() { ++t_pump_depth; }
  ~PumpScope() { --t_pump_depth; }
};

NativeQueue& Global() {
  static NativeQueue q;
  return q;
}
}  // namespace

void NativeQueue::Enqueue(std::function<void()> job) {
  if (!job) return;
  std::lock_guard lock(mutex_);
  jobs_.push_back(std::move(job));
}

void NativeQueue::Pump() {
  std::deque<std::function<void()>> batch;
  {
    std::lock_guard lock(mutex_);
    batch.swap(jobs_);
  }
  PumpScope scope;
  for (auto& job : batch) {
    try {
      job();
    } catch (const std::exception& e) {
      NativeLog(std::string("native job threw: ") + e.what());
    } catch (...) {
      NativeLog("native job threw a non-standard exception");
    }
  }
}

void NativeQueue::Clear() {
  std::deque<std::function<void()>> drop;
  std::lock_guard lock(mutex_);
  drop.swap(jobs_);
}

size_t NativeQueue::Size() const {
  std::lock_guard lock(mutex_);
  return jobs_.size();
}

void Enqueue(std::function<void()> job) { Global().Enqueue(std::move(job)); }
void Pump() { Global().Pump(); }
void ClearQueue() { Global().Clear(); }

bool InScriptPump() { return t_pump_depth > 0; }

void SetNativeLogSink(std::function<void(std::string_view)> sink) {
  std::lock_guard lock(g_sink_mutex);
  g_sink = std::move(sink);
}

void NativeLog(std::string_view text) noexcept {
  try {
    std::lock_guard lock(g_sink_mutex);
    if (g_sink) g_sink(text);
  } catch (...) {
  }
}

}  // namespace leonida
