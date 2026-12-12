// SPDX-License-Identifier: GPL-3.0-or-later
// Final review C1: quitting the game with the menu installed must not crash. A child copy of this test program
// loads tests/exit_probe.cpp's DLL (the real overlay and keyboard hook threads, the core's DllMain body) and quits
// with ExitProcess, as the game does, without CoreStop. Before the fix the static CRT destroyed a joinable
// std::thread at DLL_PROCESS_DETACH: std::terminate, exit code 0xC0000409 (fast fail).
#include <gtest/gtest.h>
#include <windows.h>
#include <werapi.h>

#include <filesystem>
#include <mutex>
#include <optional>
#include <string>

#include "child_process.h"
#include "dll_exit.h"
#include "hooks.h"
#include "log.h"
#include "overlay.h"

namespace {
constexpr wchar_t kDirVar[] = L"LEONIDA_EXIT_PROBE_DIR";
constexpr DWORD kProbeFailed = 3;  // the child could not start both threads
}  // namespace

// Runs only as the child (the parent sets kDirVar); never on its own.
TEST(ProcessExitChild, DISABLED_LoadTheProbeAndQuit) {
  const std::wstring dir = leonida::test::ChildVar(kDirVar);
  if (dir.empty()) GTEST_SKIP() << "only run by ProcessExit tests";
  // A crash must end the child at once, never wait on a dialog.
  SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
  WerSetFlags(WER_FAULT_REPORTING_NO_UI);
  HMODULE probe = LoadLibraryW(std::filesystem::path(LEONIDA_EXIT_PROBE_DLL).c_str());
  if (!probe) ExitProcess(kProbeFailed);
  using StartFn = bool (*)(const wchar_t*) noexcept;
  const auto start = reinterpret_cast<StartFn>(reinterpret_cast<void*>(GetProcAddress(probe, "ProbeStart")));
  if (!start || !start(dir.c_str())) ExitProcess(kProbeFailed);
  Sleep(200);  // a few overlay ticks
  ExitProcess(0);  // the game quitting: no CoreStop, no FreeLibrary
}

TEST(ProcessExit, QuittingWithTheMenuInstalledDoesNotCrash) {
  const auto dir = std::filesystem::temp_directory_path() / ("leonida-exit-test-" + std::to_string(GetCurrentProcessId()));
  std::filesystem::create_directories(dir);
  const HANDLE child = leonida::test::StartChildTest(L"ProcessExitChild.DISABLED_LoadTheProbeAndQuit", kDirVar, dir.wstring());
  ASSERT_NE(child, nullptr) << GetLastError();
  const std::optional<DWORD> code = leonida::test::WaitChild(child, 60000);
  CloseHandle(child);
  ASSERT_TRUE(code.has_value()) << "the child hung on exit";
  ASSERT_NE(*code, kProbeFailed) << "the child could not start the overlay and input threads";
  EXPECT_EQ(*code, 0u) << std::hex << "child exit code 0x" << *code << " (0xc0000409 is the std::terminate fast fail)";
  std::error_code ec;
  std::filesystem::remove_all(dir, ec);
}

// Every other DllMain call, a FreeLibrary (hot reload, lpReserved == nullptr) included, leaves the threads to
// CoreStop: the overlay is still joined, and its window gone, when the hooks are removed.
TEST(ProcessExit, AnUnloadOrOtherDllMainCallLeavesTheThreadsToCoreStop) {
  const auto dir = std::filesystem::temp_directory_path() / "leonida-overlay-test";
  std::filesystem::create_directories(dir);
  leonida::HookRegistry hooks;
  std::mutex m;
  ASSERT_TRUE(leonida::InstallMenuOverlay(leonida::LogFile(dir), dir, hooks, m));
  const HWND h = static_cast<HWND>(leonida::MenuOverlayWindow());
  ASSERT_NE(h, nullptr);
  int marker = 0;
  leonida::CoreDllMain(DLL_PROCESS_DETACH, nullptr);  // FreeLibrary
  leonida::CoreDllMain(DLL_THREAD_DETACH, &marker);
  leonida::CoreDllMain(DLL_PROCESS_ATTACH, &marker);
  EXPECT_TRUE(hooks.RemoveAll());
  EXPECT_FALSE(IsWindow(h));  // RemoveOverlay still found the thread joinable, posted WM_QUIT and joined it
}
