// SPDX-License-Identifier: GPL-3.0-or-later
#include "reload.h"

namespace leonida {

std::string LiveCopyName(uint32_t pid, unsigned generation) {
  return "core-" + std::to_string(pid) + "-" + std::to_string(generation) + ".dll";
}

bool StampChanged(const FileStamp& a, const FileStamp& b) {
  return a.write_time != b.write_time || a.size != b.size;
}

ReloadManager::Result ReloadManager::Poll(const FileStamp& now) {
  if (busy_) return Result::Busy;
  if (!NeedsReload(now)) return Result::Unchanged;
  busy_ = true;
  struct Unbusy {
    bool& b;
    ~Unbusy() { b = false; }
  } unbusy{busy_};  // also on exceptions
  last_ = now;  // a bad build is not retried until the file changes again
  ++generation_;
  Result r;
  if (!ops_.Prepare(generation_)) {
    r = running_ ? Result::KeptOld : Result::Failed;
  } else {
    if (running_) {
      ops_.StopCurrent();
      ops_.UnloadCurrent();
      running_ = false;
    }
    running_ = ops_.StartPrepared();
    r = running_ ? Result::Started : Result::Failed;
  }
  return r;
}

void ReloadManager::Shutdown() {
  if (busy_ || !running_) return;
  ops_.StopCurrent();
  ops_.UnloadCurrent();
  running_ = false;
}

}  // namespace leonida
