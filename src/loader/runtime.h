// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <filesystem>
#include <string>

#include "host.h"
#include "log.h"
#include "reload.h"

namespace leonida {

struct HostConfig {
  std::filesystem::path src;       // mods\yoobe\yoobe-core.dll (never loaded directly)
  std::filesystem::path data_dir;  // mods\yoobe
  std::filesystem::path log_dir;   // loader.log directory
  std::filesystem::path live_dir;  // %TEMP%\yoobe-live
  uint32_t game_wait_ms = 0;       // passed to CoreStart
  unsigned settle_ms = 500;        // wait for the file to stop changing before reloading
};

// The rename's migration (yoobe_rename.h): copies what PlanMigration lists from the old data folder (mods\leonida)
// to the new one (mods\yoobe), folders with everything in them. Never over a file that exists, and never changing,
// moving or deleting anything in the old folder. Logs each file copied (and each that could not be) and the total.
// Returns the number of files copied. Never throws.
size_t MigrateDataFolder(const std::filesystem::path& old_dir, const std::filesystem::path& new_dir,
                         const LogFile& log) noexcept;

// Copies the core to a live path, loads the copy, drives CoreStart/CoreStop and hot reload.
class LoaderRuntime : public CoreOps {
 public:
  explicit LoaderRuntime(HostConfig cfg);
  ~LoaderRuntime() override;

  ReloadManager::Result Tick();  // never throws; one poll of the source file; call about once a second
  void Shutdown();               // CoreStop + unload

  unsigned generation() const { return mgr_.generation(); }
  bool running() const { return mgr_.running(); }

  // CoreOps
  bool Prepare(unsigned generation) override;
  void StopCurrent() override;
  void UnloadCurrent() override;
  bool StartPrepared() override;

 private:
  struct Loaded {
    void* module = nullptr;
    CoreStartFn start = nullptr;
    CoreStopFn stop = nullptr;
    std::filesystem::path path;
    unsigned generation = 0;
  };
  ReloadManager::Result TickImpl();
  void Discard(Loaded& l);

  HostConfig cfg_;
  LogFile log_;
  std::wstring data_dir_, log_dir_, live_dir_;
  ReloadManager mgr_;
  Loaded current_, pending_;
  bool missing_logged_ = false;
  bool stop_ok_ = true;  // result of the last CoreStop
};

}  // namespace leonida
