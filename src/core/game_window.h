// SPDX-License-Identifier: GPL-3.0-or-later
// from worldsmith by worldsmithh (menu.rs)
// The game window: our process's biggest visible, unowned top-level window that is not an overlay. An overlay (Yoobe's
// menu, Worldsmith's menu) is a layered / tool / no-activate / click-through window, and a topmost one comes first in
// Z-order, so "the first visible window of the process" can be an overlay instead of the game (final review I1).
// One filter, moved here from menu/overlay.cpp, for the three that need the game window: the menu overlay (where to
// draw), the game-thread probe (the window thread in its summary) and the mod shop's thread note. The pick is pure
// (game_window.cpp, leonida-logic); the search over the real windows is game_window_win.cpp (leonida-win).
#pragma once
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace leonida {

// The extended styles that mark an overlay: WS_EX_TOOLWINDOW | WS_EX_LAYERED | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT
// (game_window_win.cpp checks the values against <windows.h>).
inline constexpr uint32_t kOverlayExStyles = 0x00000080u | 0x00080000u | 0x08000000u | 0x00000020u;

// What the search knows of one top-level window.
struct WindowFacts {
  const void* handle = nullptr;
  uint32_t pid = 0;           // the process that owns it
  bool visible = false;
  bool owned = false;         // it has an owner window
  uint32_t ex_style = 0;
  long long client_area = 0;  // client width * height; 0 if unknown
};

// Of `windows` (in Z-order), the one that is the game window of process `pid`: visible, unowned, not `self`, none of
// kOverlayExStyles, and the biggest client area (the first of equals); a window with no client area never wins.
// nullopt if there is none. Pure.
std::optional<size_t> PickGameWindow(std::span<const WindowFacts> windows, uint32_t pid, const void* self = nullptr);

// --- Windows (game_window_win.cpp) ---

// The game window (an HWND), or nullptr if there is none yet. `self`: a window to skip as well (the menu overlay's
// own, which the styles already skip). Any thread; it sends no window message.
void* FindGameWindow(const void* self = nullptr);

// The thread that owns the game window, or nullopt while there is no game window. Any thread.
std::optional<uint32_t> GameWindowThread();

}  // namespace leonida
