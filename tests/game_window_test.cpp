// SPDX-License-Identifier: GPL-3.0-or-later
// from worldsmith by worldsmithh (menu.rs)
// The game window filter (core/game_window.h, final review I1): the pick on fake window lists, then the search over
// real windows of this process with a Worldsmith-style topmost overlay in front of a normal window.
#include <gtest/gtest.h>
#include <windows.h>

#include <atomic>
#include <thread>
#include <vector>

#include "game_window.h"

using namespace leonida;

namespace {
constexpr uint32_t kPid = 1234;
const void* H(uintptr_t n) { return reinterpret_cast<const void*>(n); }
WindowFacts Win(uintptr_t h, long long area, uint32_t ex = 0) {
  WindowFacts f;
  f.handle = H(h);
  f.pid = kPid;
  f.visible = true;
  f.ex_style = ex;
  f.client_area = area;
  return f;
}
}  // namespace

TEST(PickGameWindow, TopmostLayeredOverlayFirstIsNotPicked) {
  // Z-order: Worldsmith's overlay (topmost, layered, transparent, tool) is in front of the game window.
  const std::vector<WindowFacts> w = {Win(1, 1920 * 1080, 0x00080000u | 0x00000020u | 0x00000080u | 0x00000008u),
                                      Win(2, 1920 * 1080)};
  EXPECT_EQ(PickGameWindow(w, kPid), std::optional<size_t>(1));
}

TEST(PickGameWindow, EachOverlayStyleAloneIsSkipped) {
  for (const uint32_t ex : {0x00000080u, 0x00080000u, 0x08000000u, 0x00000020u}) {
    const std::vector<WindowFacts> w = {Win(1, 5000, ex), Win(2, 100)};
    EXPECT_EQ(PickGameWindow(w, kPid), std::optional<size_t>(1)) << std::hex << ex;
  }
}

TEST(PickGameWindow, BiggestClientAreaWinsFirstOfEquals) {
  const std::vector<WindowFacts> w = {Win(1, 100), Win(2, 900), Win(3, 900), Win(4, 50)};
  EXPECT_EQ(PickGameWindow(w, kPid), std::optional<size_t>(1));
}

TEST(PickGameWindow, HiddenOwnedSelfOtherProcessAndEmptyAreSkipped) {
  std::vector<WindowFacts> w = {Win(1, 9000), Win(2, 9000), Win(3, 9000), Win(4, 9000), Win(5, 0), Win(6, 10)};
  w[0].visible = false;
  w[1].owned = true;
  w[3].pid = kPid + 1;
  EXPECT_EQ(PickGameWindow(w, kPid, H(3)), std::optional<size_t>(5));
}

TEST(PickGameWindow, NoneYet) {
  EXPECT_EQ(PickGameWindow({}, kPid), std::nullopt);
  const std::vector<WindowFacts> overlays_only = {Win(1, 5000, 0x00080000u)};
  EXPECT_EQ(PickGameWindow(overlays_only, kPid), std::nullopt);
}

// Real windows: a topmost layered click-through tool window (as Worldsmith's and Yoobe's overlays are) created after,
// and so in front of, a plain window owned by another thread. The search must name the plain window and its thread.
TEST(GameWindow, RealSearchSkipsATopmostOverlayInFront) {
  WNDCLASSEXW wc{sizeof wc};
  wc.lpfnWndProc = &DefWindowProcW;
  wc.hInstance = GetModuleHandleW(nullptr);
  wc.lpszClassName = L"leonida_game_window_test";
  const ATOM cls = RegisterClassExW(&wc);
  ASSERT_NE(cls, 0);

  std::atomic<HWND> game{nullptr};
  std::atomic<DWORD> game_tid{0};
  HANDLE made = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  HANDLE done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  std::thread owner([&] {
    HWND h = CreateWindowExW(0, wc.lpszClassName, L"game", WS_POPUP, -4000, -4000, 640, 360, nullptr, nullptr,
                             wc.hInstance, nullptr);
    if (h) ShowWindow(h, SW_SHOWNOACTIVATE);
    game_tid = GetCurrentThreadId();
    game = h;
    SetEvent(made);
    WaitForSingleObject(done, 10000);
    if (h) DestroyWindow(h);
  });
  ASSERT_EQ(WaitForSingleObject(made, 5000), WAIT_OBJECT_0);
  ASSERT_NE(game.load(), nullptr);

  HWND overlay = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW,
                                 wc.lpszClassName, L"overlay", WS_POPUP, -4000, -4000, 1920, 1080, nullptr, nullptr,
                                 wc.hInstance, nullptr);
  ASSERT_NE(overlay, nullptr);
  ShowWindow(overlay, SW_SHOWNOACTIVATE);

  EXPECT_EQ(FindGameWindow(), static_cast<void*>(game.load()));
  EXPECT_EQ(GameWindowThread(), std::optional<uint32_t>(game_tid.load()));
  EXPECT_EQ(FindGameWindow(game.load()), nullptr);  // `self` skipped too; the overlay never qualifies

  DestroyWindow(overlay);
  SetEvent(done);
  owner.join();
  CloseHandle(made);
  CloseHandle(done);
  UnregisterClassW(wc.lpszClassName, wc.hInstance);
  EXPECT_EQ(GameWindowThread(), std::nullopt);  // no game window left
}
