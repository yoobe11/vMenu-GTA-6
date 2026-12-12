// SPDX-License-Identifier: GPL-3.0-or-later
#include <gtest/gtest.h>

#include <windows.h>

#include <filesystem>
#include <mutex>
#include <optional>
#include <string>

#include "child_process.h"
#include "overlay.h"

using namespace leonida;

namespace {
// Final review M7: the tests use the overlay's own window (MenuOverlayWindow), never a class-name search, which
// can find a window of the same class in another process (a game running Leonida, a parallel test run).
HWND OwnWindow() { return static_cast<HWND>(MenuOverlayWindow()); }

constexpr wchar_t kDecoyVar[] = L"LEONIDA_DECOY_EVENTS";  // "<ready event>|<done event>"
}  // namespace

TEST(MenuOverlay, WindowIsClickThroughTopmostAndNeverActivates) {
  const auto dir = std::filesystem::temp_directory_path() / "leonida-overlay-test";
  std::filesystem::create_directories(dir);
  HookRegistry hooks;
  std::mutex m;
  ASSERT_TRUE(InstallMenuOverlay(LogFile(dir), dir, hooks, m));
  EXPECT_FALSE(InstallMenuOverlay(LogFile(dir), dir, hooks, m));  // a second install is refused
  HWND h = OwnWindow();
  ASSERT_NE(h, nullptr);
  DWORD pid = 0;
  GetWindowThreadProcessId(h, &pid);
  EXPECT_EQ(pid, GetCurrentProcessId());
  const LONG_PTR ex = GetWindowLongPtrW(h, GWL_EXSTYLE);
  for (LONG_PTR flag : {LONG_PTR(WS_EX_LAYERED), LONG_PTR(WS_EX_TRANSPARENT), LONG_PTR(WS_EX_TOPMOST),
                        LONG_PTR(WS_EX_NOACTIVATE), LONG_PTR(WS_EX_TOOLWINDOW)})
    EXPECT_TRUE(ex & flag) << std::hex << flag;
  EXPECT_FALSE(IsWindowVisible(h));  // the menu is closed
  EXPECT_TRUE(hooks.RemoveAll());
  EXPECT_EQ(OwnWindow(), nullptr);
  EXPECT_FALSE(IsWindow(h));
}

TEST(MenuOverlay, InstallRemoveRepeatedlyDoesNotHangOrLeak) {
  const auto dir = std::filesystem::temp_directory_path() / "leonida-overlay-test";
  std::filesystem::create_directories(dir);
  const DWORD gdi_before = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);
  for (int i = 0; i < 25; ++i) {
    HookRegistry hooks;
    std::mutex m;
    ASSERT_TRUE(InstallMenuOverlay(LogFile(dir), dir, hooks, m));
    EXPECT_TRUE(hooks.RemoveAll());
    EXPECT_TRUE(hooks.RemoveAll());  // idempotent
  }
  EXPECT_LE(GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS), gdi_before + 2);
}

TEST(MenuOverlay, NotVisibleWhileClosedOrNotInstalled) {
  EXPECT_FALSE(MenuVisible());
  const auto dir = std::filesystem::temp_directory_path() / "leonida-overlay-test";
  std::filesystem::create_directories(dir);
  HookRegistry hooks;
  std::mutex m;
  ASSERT_TRUE(InstallMenuOverlay(LogFile(dir), dir, hooks, m));
  Sleep(120);  // a few overlay ticks with the menu closed
  EXPECT_FALSE(MenuVisible());
  EXPECT_TRUE(hooks.RemoveAll());
  EXPECT_FALSE(MenuVisible());
}

// Runs only as the child of the test below: holds a window of the overlay's class in another process.
TEST(MenuOverlayChild, DISABLED_HoldADecoyWindow) {
  const std::wstring names = test::ChildVar(kDecoyVar);
  const size_t bar = names.find(L'|');
  if (bar == std::wstring::npos) GTEST_SKIP() << "only run by MenuOverlay tests";
  HANDLE ready = OpenEventW(EVENT_MODIFY_STATE, FALSE, names.substr(0, bar).c_str());
  HANDLE done = OpenEventW(SYNCHRONIZE, FALSE, names.substr(bar + 1).c_str());
  ASSERT_NE(ready, nullptr);
  ASSERT_NE(done, nullptr);
  WNDCLASSEXW wc{sizeof wc};
  wc.lpfnWndProc = &DefWindowProcW;
  wc.hInstance = GetModuleHandleW(nullptr);
  wc.lpszClassName = L"leonida_menu";
  ASSERT_NE(RegisterClassExW(&wc), 0);
  HWND h = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"leonida_menu", L"decoy", WS_POPUP, 0,
                           0, 1, 1, nullptr, nullptr, wc.hInstance, nullptr);
  ASSERT_NE(h, nullptr);
  SetEvent(ready);
  const ULONGLONG until = GetTickCount64() + 30000;
  while (GetTickCount64() < until) {
    if (MsgWaitForMultipleObjects(1, &done, FALSE, 100, QS_ALLINPUT) == WAIT_OBJECT_0) break;
    MSG msg;
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
  }
  DestroyWindow(h);
  CloseHandle(ready);
  CloseHandle(done);
}

// The flaky-test cause (M7): another process's window of the same class. The tests see only their own window.
TEST(MenuOverlay, AWindowOfTheSameClassInAnotherProcessIsNotOurs) {
  const std::wstring tag = std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64());
  const std::wstring ready_name = L"Local\\leonida-decoy-ready-" + tag;
  const std::wstring done_name = L"Local\\leonida-decoy-done-" + tag;
  HANDLE ready = CreateEventW(nullptr, TRUE, FALSE, ready_name.c_str());
  HANDLE done = CreateEventW(nullptr, TRUE, FALSE, done_name.c_str());
  ASSERT_NE(ready, nullptr);
  ASSERT_NE(done, nullptr);
  const HANDLE child = test::StartChildTest(L"MenuOverlayChild.DISABLED_HoldADecoyWindow", kDecoyVar,
                                            ready_name + L"|" + done_name);
  ASSERT_NE(child, nullptr);
  const HANDLE both[2] = {ready, child};
  ASSERT_EQ(WaitForMultipleObjects(2, both, FALSE, 30000), WAIT_OBJECT_0) << "the decoy did not start";

  const auto dir = std::filesystem::temp_directory_path() / "leonida-overlay-test";
  std::filesystem::create_directories(dir);
  HookRegistry hooks;
  std::mutex m;
  ASSERT_TRUE(InstallMenuOverlay(LogFile(dir), dir, hooks, m));
  const HWND own = OwnWindow();
  ASSERT_NE(own, nullptr);
  DWORD pid = 0;
  GetWindowThreadProcessId(own, &pid);
  EXPECT_EQ(pid, GetCurrentProcessId());
  EXPECT_TRUE(hooks.RemoveAll());
  EXPECT_EQ(OwnWindow(), nullptr);
  EXPECT_FALSE(IsWindow(own));
  // What the old class-name search would still have found: the decoy, after our window is gone.
  EXPECT_NE(FindWindowW(L"leonida_menu", nullptr), nullptr);

  SetEvent(done);
  const std::optional<DWORD> code = test::WaitChild(child, 30000);
  CloseHandle(child);
  CloseHandle(ready);
  CloseHandle(done);
  EXPECT_EQ(code, std::optional<DWORD>(0));
}
