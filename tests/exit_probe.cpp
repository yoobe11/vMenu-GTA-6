// SPDX-License-Identifier: GPL-3.0-or-later
// Final review C1: a stand-in for the core at process exit. It starts the real keyboard hook thread and the real
// overlay thread (as CoreStart does with the bridge live) and has the core's DllMain body, then the child process
// in process_exit_test.cpp quits without any CoreStop, as the game does.
#include <windows.h>

#include <filesystem>
#include <mutex>

#include "dll_exit.h"
#include "hooks.h"
#include "input.h"
#include "log.h"
#include "overlay.h"

namespace {
leonida::HookRegistry g_hooks;
std::mutex g_mutex;
}  // namespace

BOOL APIENTRY DllMain(HMODULE, DWORD reason, LPVOID reserved) {
  leonida::CoreDllMain(reason, reserved);
  return TRUE;
}

// True if both threads are running.
extern "C" __declspec(dllexport) bool ProbeStart(const wchar_t* dir) noexcept {
  try {
    const std::filesystem::path d(dir);
    const leonida::LogFile log(d);
    return leonida::InstallInput(log, d, g_hooks, g_mutex) && leonida::InstallMenuOverlay(log, d, g_hooks, g_mutex);
  } catch (...) {
    return false;
  }
}
