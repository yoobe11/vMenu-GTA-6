// SPDX-License-Identifier: GPL-3.0-or-later
// from worldsmith by worldsmithh (menu.rs)
#include "game_window.h"

namespace leonida {

std::optional<size_t> PickGameWindow(std::span<const WindowFacts> windows, uint32_t pid, const void* self) {
  std::optional<size_t> best;
  long long best_area = 0;
  for (size_t i = 0; i < windows.size(); ++i) {
    const WindowFacts& w = windows[i];
    if (w.handle == self || w.pid != pid || !w.visible || w.owned) continue;
    if (w.ex_style & kOverlayExStyles) continue;
    if (w.client_area > best_area) {
      best_area = w.client_area;
      best = i;
    }
  }
  return best;
}

}  // namespace leonida
