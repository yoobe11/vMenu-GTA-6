// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <deque>
#include <functional>
#include <mutex>
#include <string_view>

namespace leonida {

// Work for the game's script thread. Any thread may Enqueue; only the script-tick hook calls
// Pump, which runs everything queued before it started, once, in FIFO order. Work queued while a
// Pump runs waits for the next Pump. A job that throws is reported through the error sink and
// does not stop the others (nothing may unwind into game code).
class NativeQueue {
 public:
  void Enqueue(std::function<void()> job);
  void Pump();
  void Clear();
  size_t Size() const;

 private:
  mutable std::mutex mutex_;
  std::deque<std::function<void()>> jobs_;
};

// The process-wide queue the core uses.
void Enqueue(std::function<void()> job);
void Pump();
void ClearQueue();

// True only on the thread that is inside Pump (of any queue), i.e. on the script thread. Invoke
// refuses to run anywhere else.
bool InScriptPump();

// Where the native layer reports problems (job exceptions, refused Invoke calls). Empty: dropped.
void SetNativeLogSink(std::function<void(std::string_view)> sink);
void NativeLog(std::string_view text) noexcept;

}  // namespace leonida
