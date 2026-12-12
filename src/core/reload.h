// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <optional>
#include <string>

namespace leonida {

// "core-<pid>-<n>.dll", the file the loader actually loads from %TEMP%\yoobe-live.
std::string LiveCopyName(uint32_t pid, unsigned generation);

// What the loader compares on each poll: last write time (FILETIME ticks) and file size.
struct FileStamp {
  uint64_t write_time = 0;
  uint64_t size = 0;
};
bool StampChanged(const FileStamp& before, const FileStamp& now);

// The platform side of a reload. Prepare copies, loads and resolves the exports of the new core
// without starting it, so a bad build is rejected while the old core still runs.
struct CoreOps {
  virtual ~CoreOps() = default;
  virtual bool Prepare(unsigned generation) = 0;
  virtual void StopCurrent() = 0;    // CoreStop of the running core
  virtual void UnloadCurrent() = 0;  // FreeLibrary + delete its live copy
  virtual bool StartPrepared() = 0;  // CoreStart of the prepared core; false unloads it
};

class ReloadManager {
 public:
  enum class Result { Unchanged, Busy, Started, KeptOld, Failed };

  explicit ReloadManager(CoreOps& ops) : ops_(ops) {}

  bool NeedsReload(const FileStamp& now) const { return !last_ || StampChanged(*last_, now); }
  // First call loads generation 1. A stamp equal to the last seen one does nothing, and a call made
  // while a reload is running (from inside an op) is refused.
  Result Poll(const FileStamp& now);
  void Shutdown();  // Stop then unload, if a core is running

  unsigned generation() const { return generation_; }
  bool running() const { return running_; }

 private:
  CoreOps& ops_;
  std::optional<FileStamp> last_;
  unsigned generation_ = 0;
  bool running_ = false;
  bool busy_ = false;
};

}  // namespace leonida
