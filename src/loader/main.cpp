// SPDX-License-Identifier: GPL-3.0-or-later
// darner only calls LoadLibrary on this DLL, so DllMain is the only entry point. It records the
// DLL's own path and starts a thread; everything else happens on that thread, never under the
// loader lock.
#include <windows.h>

#include <filesystem>
#include <string>

#include "runtime.h"
#include "yoobe_rename.h"

namespace {

std::wstring g_self;
std::wstring g_data_dir;  // set as soon as it is known, so even early failures can reach the log

// Best-effort trace: the debugger channel always, loader.log when its folder is known (and can be written). Never
// throws.
void Trace(const wchar_t* what) noexcept {
  try {
    OutputDebugStringW((std::wstring(L"yoobe loader: ") + what + L"\n").c_str());
    if (!g_data_dir.empty()) {
      const std::wstring w = what;
      std::string narrow(w.size() * 3 + 1, '\0');
      const int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), narrow.data(),
                                        static_cast<int>(narrow.size()), nullptr, nullptr);
      narrow.resize(n > 0 ? n : 0);
      leonida::LogFile(g_data_dir, "loader: ").Write(narrow);
    }
  } catch (...) {
  }
}

// Creates (or opens) a named mutex for the life of the process. The handle is kept while it is ours.
leonida::MutexClaim Claim(const std::wstring& name, HANDLE& out) {
  out = CreateMutexW(nullptr, FALSE, name.c_str());
  if (!out) return leonida::MutexClaim::Failed;
  if (GetLastError() == ERROR_ALREADY_EXISTS) {
    CloseHandle(out);
    out = nullptr;
    return leonida::MutexClaim::AlreadyHeld;
  }
  return leonida::MutexClaim::Created;
}

DWORD WINAPI Run(LPVOID) {
  try {
    namespace fs = std::filesystem;
    const fs::path mods = fs::path(g_self).parent_path();
    const fs::path data_dir = mods / leonida::kDataDirName;  // mods\yoobe
    g_data_dir = data_dir.wstring();

    // Pin this module: the thread runs code in it, and process exit is the only teardown.
    HMODULE self = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_PIN | GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
                            reinterpret_cast<LPCWSTR>(&Run), &self)) {
      Trace((L"could not pin the loader module (error " + std::to_wstring(GetLastError()) + L")").c_str());
    }

    // One menu per process. A second copy of this loader stays idle; so does this one when the old loader
    // (mods\leonida.dll, from before the rename) already runs. Taking the old loader's name as well makes the old
    // loader stay idle when this one is first.
    const std::wstring pid = std::to_wstring(GetCurrentProcessId());
    HANDLE own = nullptr, old = nullptr;
    const leonida::MutexClaim own_claim = Claim(leonida::kLoaderMutexPrefix + pid, own);
    const leonida::MutexClaim old_claim =
        own_claim == leonida::MutexClaim::Created ? Claim(leonida::kOldLoaderMutexPrefix + pid, old)
                                                  : leonida::MutexClaim::Failed;
    std::error_code ec;
    // Without its core the old loader shows no menu: then this one runs even while the old one holds its name.
    // When that cannot be told, the old core counts as there: stay idle rather than risk two menus.
    bool old_core = true;
    try {
      old_core = fs::exists(mods / leonida::kOldDataDirName / leonida::kOldCoreFileName, ec);
      if (ec) {
        old_core = true;
        Trace((L"could not check for mods\\leonida\\leonida-core.dll (error " + std::to_wstring(ec.value()) +
               L"); taken as there").c_str());
      }
    } catch (...) {
      old_core = true;
      Trace(L"could not check for mods\\leonida\\leonida-core.dll; taken as there");
    }
    switch (leonida::DecideLoaderRole(own_claim, old_claim, old_core)) {
      case leonida::LoaderRole::Run:
        break;
      case leonida::LoaderRole::IdleOldLoaderRunning:
        Trace(L"the old Leonida loader (mods\\leonida.dll) is already running the menu, so Yoobe Menu stays idle. "
              L"Close the game and remove mods\\leonida.dll: mods\\yoobe.dll replaces it");
        if (own) CloseHandle(own);
        return 0;
      case leonida::LoaderRole::IdleSecondCopy:
      case leonida::LoaderRole::IdleNoMutex:
        return 0;
    }
    if (old_claim == leonida::MutexClaim::AlreadyHeld)
      Trace(L"the old Leonida loader (mods\\leonida.dll) holds its name but has no mods\\leonida\\leonida-core.dll, so it "
            L"cannot show a menu: Yoobe Menu runs. Remove mods\\leonida.dll");
    else if (old_claim == leonida::MutexClaim::Created && fs::exists(mods / leonida::kOldLoaderFileName, ec))
      Trace(L"mods\\leonida.dll (the old loader) is still installed; it stays idle while Yoobe Menu runs. Remove it");

    // Before the core starts: carry the old data folder's settings, config, translations and XML files over.
    {
      const leonida::LogFile log(data_dir, "loader: ");
      leonida::MigrateDataFolder(mods / leonida::kOldDataDirName, data_dir, log);
    }

    std::wstring tmp(MAX_PATH, L'\0');
    DWORD n = GetTempPathW(static_cast<DWORD>(tmp.size()), tmp.data());
    if (n >= tmp.size()) {
      tmp.resize(n + 1);
      n = GetTempPathW(static_cast<DWORD>(tmp.size()), tmp.data());
    }
    if (n == 0 || n >= tmp.size()) {
      Trace(L"GetTempPathW failed; loader idle");
      return 0;
    }
    tmp.resize(n);

    leonida::HostConfig cfg;
    cfg.data_dir = data_dir;
    cfg.log_dir = data_dir;
    cfg.src = data_dir / leonida::kCoreFileName;
    cfg.live_dir = fs::path(tmp) / leonida::kLiveDirName;
    cfg.game_wait_ms = 120000;  // mods load before the game image is mapped

    leonida::LoaderRuntime rt(cfg);
    for (;;) {
      rt.Tick();  // never throws
      Sleep(1000);
    }
  } catch (...) {
    Trace(L"loader thread stopped by an exception");
    return 0;  // never let an exception take the game down
  }
}

}  // namespace

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
  if (reason == DLL_PROCESS_ATTACH) {
    DisableThreadLibraryCalls(module);
    std::wstring path(MAX_PATH, L'\0');
    for (;;) {
      const DWORD n = GetModuleFileNameW(module, path.data(), static_cast<DWORD>(path.size()));
      if (n == 0) break;
      if (n < path.size()) {
        path.resize(n);
        g_self = path;
        break;
      }
      path.resize(path.size() * 2);
    }
    if (g_self.empty()) {
      OutputDebugStringW(L"yoobe loader: could not read its own path; idle\n");
      return TRUE;
    }
    HANDLE t = CreateThread(nullptr, 0, Run, nullptr, 0, nullptr);
    if (t) CloseHandle(t);
  }
  return TRUE;
}
