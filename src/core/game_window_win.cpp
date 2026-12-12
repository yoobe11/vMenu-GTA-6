// SPDX-License-Identifier: GPL-3.0-or-later
// from worldsmith by worldsmithh (menu.rs)
// The search over the real top-level windows for game_window.h's pick.
#include "game_window.h"

#define NOMINMAX
#include <windows.h>

#include <vector>

namespace leonida {

static_assert(kOverlayExStyles == (WS_EX_TOOLWINDOW | WS_EX_LAYERED | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT),
              "kOverlayExStyles must match <windows.h>");

namespace {

struct Search {
  DWORD pid = 0;
  std::vector<WindowFacts> windows;  // our process's top-level windows, in Z-order
};

BOOL CALLBACK Collect(HWND h, LPARAM lp) {
  auto* s = reinterpret_cast<Search*>(lp);
  DWORD pid = 0;
  GetWindowThreadProcessId(h, &pid);
  if (pid != s->pid) return TRUE;  // another process's window: not asked anything else
  WindowFacts f;
  f.handle = h;
  f.pid = pid;
  f.visible = IsWindowVisible(h) != FALSE;
  f.owned = GetWindow(h, GW_OWNER) != nullptr;
  f.ex_style = static_cast<uint32_t>(GetWindowLongPtrW(h, GWL_EXSTYLE));
  RECT rc;
  if (GetClientRect(h, &rc)) f.client_area = static_cast<long long>(rc.right) * rc.bottom;
  try {
    s->windows.push_back(f);
  } catch (...) {
    return FALSE;  // out of memory: pick from what was collected
  }
  return TRUE;
}

}  // namespace

void* FindGameWindow(const void* self) {
  Search s;
  s.pid = GetCurrentProcessId();
  EnumWindows(&Collect, reinterpret_cast<LPARAM>(&s));
  const std::optional<size_t> i = PickGameWindow(s.windows, s.pid, self);
  return i ? const_cast<void*>(s.windows[*i].handle) : nullptr;
}

std::optional<uint32_t> GameWindowThread() {
  const HWND w = static_cast<HWND>(FindGameWindow());
  if (!w) return std::nullopt;
  const DWORD tid = GetWindowThreadProcessId(w, nullptr);
  if (tid == 0) return std::nullopt;  // the window went away between the search and here
  return static_cast<uint32_t>(tid);
}

}  // namespace leonida
