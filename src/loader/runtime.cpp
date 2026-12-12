// SPDX-License-Identifier: GPL-3.0-or-later
#include "runtime.h"

#include <windows.h>

#include "yoobe_rename.h"

namespace leonida {

namespace {

namespace fs = std::filesystem;

// The files the migration looks at: those at the folder's root and every file under config\, lang\ and xml\ (not
// through linked folders: directory_options::none).
FolderState ListFolder(const fs::path& dir) {
  FolderState f;
  std::error_code ec;
  f.exists = fs::is_directory(dir, ec);
  if (!f.exists) return f;
  for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
    std::error_code fec;
    if (it->is_regular_file(fec)) f.files.push_back(Utf8(it->path().filename()));
  }
  for (const std::string_view top : {"config", "lang", "xml"}) {
    const fs::path sub = dir / fs::path(std::wstring(top.begin(), top.end()));
    std::error_code sec;
    if (!fs::is_directory(sub, sec)) continue;
    for (fs::recursive_directory_iterator it(sub, sec), end; !sec && it != end; it.increment(sec)) {
      std::error_code fec;
      if (!it->is_regular_file(fec)) continue;
      fs::path rel = fs::relative(it->path(), dir, fec);
      if (!fec && !rel.empty()) f.files.push_back(Utf8(rel.make_preferred()));
    }
  }
  return f;
}

fs::path FromUtf8(const std::string& s) {
  const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
  std::wstring w(size_t(n > 0 ? n : 0), L'\0');
  if (n > 0) MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), n);
  return fs::path(w);
}

// A leftover of a copy cut short at an earlier start: removed (the plan copies the file again).
void RemoveStaleTemps(const fs::path& new_dir, const FolderState& listed, const LogFile& log) {
  for (const std::string& f : listed.files) {
    if (!IsMigrationTemp(f)) continue;
    std::error_code ec;
    fs::remove(new_dir / FromUtf8(f), ec);
    log.Write(ec ? "migration: could not remove the leftover " + f + " (" + ec.message() + ")"
                 : "migration: removed the leftover " + f + " (a copy cut short at an earlier start)");
  }
}

// One file: copied under a temp name beside its place, then renamed into place, never over an existing file. True
// if it was copied.
bool CopyOne(const fs::path& from, const fs::path& to, const std::string& shown, const LogFile& log) {
  std::error_code ec;
  fs::create_directories(to.parent_path(), ec);
  fs::path temp = to;
  temp += fs::path(std::wstring(kMigrationTempTag.begin(), kMigrationTempTag.end()));
  if (!fs::copy_file(from, temp, fs::copy_options::overwrite_existing, ec) || ec) {
    log.Write("migration: could not copy " + shown + " (" + (ec ? ec.message() : std::string("not copied")) + ")");
    fs::remove(temp, ec);
    return false;
  }
  // On the disk before it gets its real name: opened again and flushed.
  const HANDLE h = CreateFileW(temp.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
  const bool flushed = h != INVALID_HANDLE_VALUE && FlushFileBuffers(h);
  const DWORD flush_err = flushed ? 0 : GetLastError();
  if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
  if (!flushed) {
    fs::remove(temp, ec);
    log.Write("migration: could not flush " + shown + " (error " + std::to_string(flush_err) + ")");
    return false;
  }
  // No MOVEFILE_REPLACE_EXISTING: a file that appeared meanwhile is never replaced.
  if (!MoveFileExW(temp.c_str(), to.c_str(), MOVEFILE_WRITE_THROUGH)) {
    const DWORD err = GetLastError();
    fs::remove(temp, ec);
    log.Write("migration: could not put " + shown + " in place (error " + std::to_string(err) + ")");
    return false;
  }
  log.Write("migration: copied " + shown);
  return true;
}
bool Stat(const std::filesystem::path& p, FileStamp& out) {
  WIN32_FILE_ATTRIBUTE_DATA d;
  if (!GetFileAttributesExW(p.c_str(), GetFileExInfoStandard, &d)) return false;
  out.write_time = (uint64_t(d.ftLastWriteTime.dwHighDateTime) << 32) | d.ftLastWriteTime.dwLowDateTime;
  out.size = (uint64_t(d.nFileSizeHigh) << 32) | d.nFileSizeLow;
  return true;
}
}  // namespace

size_t MigrateDataFolder(const fs::path& old_dir, const fs::path& new_dir, const LogFile& log) noexcept {
  try {
    FolderState now = ListFolder(new_dir);
    RemoveStaleTemps(new_dir, now, log);
    const std::vector<CopyStep> plan = PlanMigration(ListFolder(old_dir), now);
    if (plan.empty()) return 0;
    log.Write("migration: carrying over " + std::to_string(plan.size()) + " file(s) missing from " + Utf8(new_dir) +
              " (settings.txt, config, lang, xml) from " + Utf8(old_dir));
    size_t copied = 0;
    for (const CopyStep& step : plan)
      if (CopyOne(old_dir / FromUtf8(step.from), new_dir / FromUtf8(step.to), step.to, log)) ++copied;
    log.Write("migration: " + std::to_string(copied) + " file(s) copied; " + Utf8(old_dir) +
              " is left as it is (remove it yourself once Yoobe Menu has your settings)");
    return copied;
  } catch (...) {
    try {
      log.Write("migration: stopped by an internal error; the old folder is unchanged");
    } catch (...) {
    }
    return 0;
  }
}

LoaderRuntime::LoaderRuntime(HostConfig cfg)
    : cfg_(std::move(cfg)),
      log_(cfg_.log_dir, "loader: "),
      data_dir_(cfg_.data_dir.wstring()),
      log_dir_(cfg_.log_dir.wstring()),
      live_dir_(cfg_.live_dir.wstring()),
      mgr_(*this) {
  std::error_code ec;
  std::filesystem::create_directories(cfg_.live_dir, ec);
  // Leftovers from earlier runs; a copy still loaded by another process refuses to go, which is fine.
  std::filesystem::directory_iterator it(cfg_.live_dir, ec), end;
  while (!ec && it != end) {
    const auto name = it->path().filename().wstring();
    if (name.rfind(L"core-", 0) == 0 && it->path().extension() == L".dll") {
      std::error_code rec;
      std::filesystem::remove(it->path(), rec);  // a copy another process still has loaded stays
    }
    it.increment(ec);
  }
  log_.Write("watching " + Utf8(cfg_.src));
}

LoaderRuntime::~LoaderRuntime() { Shutdown(); }

ReloadManager::Result LoaderRuntime::Tick() {
  try {
    return TickImpl();
  } catch (...) {
    try {
      log_.Write("internal error while polling the core; will retry on the next change");
    } catch (...) {
    }
    return ReloadManager::Result::Failed;
  }
}

ReloadManager::Result LoaderRuntime::TickImpl() {
  FileStamp s;
  if (!Stat(cfg_.src, s)) {
    if (!missing_logged_) log_.Write("core source missing: " + Utf8(cfg_.src));
    missing_logged_ = true;
    return ReloadManager::Result::Unchanged;
  }
  missing_logged_ = false;
  if (mgr_.NeedsReload(s)) {
    // Wait for a half-written file to settle (the build may still be writing the DLL).
    for (int i = 0; i < 40 && cfg_.settle_ms; ++i) {
      Sleep(cfg_.settle_ms);
      FileStamp again;
      if (!Stat(cfg_.src, again)) return ReloadManager::Result::Unchanged;
      const bool same = !StampChanged(s, again);
      s = again;
      if (same) break;
    }
  }
  return mgr_.Poll(s);
}

void LoaderRuntime::Shutdown() { mgr_.Shutdown(); }

void LoaderRuntime::Discard(Loaded& l) {
  if (l.module) FreeLibrary(static_cast<HMODULE>(l.module));
  if (!l.path.empty()) {
    std::error_code ec;
    std::filesystem::remove(l.path, ec);
    if (ec) log_.Write("could not delete live copy " + Utf8(l.path) + " (" + std::to_string(ec.value()) + ")");
  }
  l = Loaded{};
}

bool LoaderRuntime::Prepare(unsigned gen) {
  const std::string tag = "core #" + std::to_string(gen) + " not started: ";
  Loaded l;
  l.generation = gen;
  l.path = cfg_.live_dir / LiveCopyName(GetCurrentProcessId(), gen);
  if (!CopyFileW(cfg_.src.c_str(), l.path.c_str(), FALSE)) {
    log_.Write(tag + "copy failed (error " + std::to_string(GetLastError()) + ")");
    l.path.clear();
    return false;
  }
  HMODULE m = LoadLibraryW(l.path.c_str());
  if (!m) {
    log_.Write(tag + "LoadLibrary failed (error " + std::to_string(GetLastError()) + ")");
    Discard(l);
    return false;
  }
  l.module = m;
  l.start = reinterpret_cast<CoreStartFn>(GetProcAddress(m, "CoreStart"));
  l.stop = reinterpret_cast<CoreStopFn>(GetProcAddress(m, "CoreStop"));
  if (!l.start || !l.stop) {
    log_.Write(tag + "missing CoreStart/CoreStop export");
    Discard(l);
    return false;
  }
  pending_ = l;
  return true;
}

void LoaderRuntime::StopCurrent() {
  log_.Write("core #" + std::to_string(current_.generation) + " stopping");
  stop_ok_ = current_.stop ? current_.stop() : true;
}

void LoaderRuntime::UnloadCurrent() {
  if (!stop_ok_) {
    // Hooks may still point into this module: leak it instead of FreeLibrary.
    log_.Write("core #" + std::to_string(current_.generation) + " kept loaded: hook removal failed");
    current_ = Loaded{};
    stop_ok_ = true;
    return;
  }
  Discard(current_);
}

bool LoaderRuntime::StartPrepared() {
  const unsigned gen = pending_.generation;
  CoreHost host{};
  host.size = sizeof host;
  host.generation = gen;
  host.game_wait_ms = cfg_.game_wait_ms;
  host.data_dir = data_dir_.c_str();
  host.log_dir = log_dir_.c_str();
  host.live_dir = live_dir_.c_str();
  if (!pending_.start(&host)) {
    log_.Write("core #" + std::to_string(gen) + " not started: CoreStart returned false");
    // Safety net: the core already cleaned up, so this should be a no-op. If it reports a failure,
    // the module is leaked rather than freed.
    if (pending_.stop && !pending_.stop()) {
      log_.Write("core #" + std::to_string(gen) + " kept loaded: hook removal failed");
      pending_ = Loaded{};
      return false;
    }
    Discard(pending_);
    return false;
  }
  current_ = pending_;
  pending_ = Loaded{};
  log_.Write("core #" + std::to_string(gen) + " started");
  return true;
}

}  // namespace leonida
