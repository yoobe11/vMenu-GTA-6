// SPDX-License-Identifier: GPL-3.0-or-later
// CoreStop's order (final review M1 / M9), apart from core/main.cpp so it can be tested.
#pragma once
#include <functional>

#include "hooks.h"

namespace leonida {

// The names the overlay (menu/overlay.cpp) and the input (core/input.cpp) register their removers under. The overlay
// thread is the only caller of FeatureRegistry::OnChange / ApplyFromFile and of the XML pages' sends; the input feeds
// it key edges.
inline constexpr const char* kOverlayHook = "menu-overlay";
inline constexpr const char* kInputHook = "input";

struct StopSteps {
  // Puts the game back as the menu found it, through a Pump (the bridge is still in). Empty: no reset (a core that
  // never started).
  std::function<void()> reset;
  // After every hook is out (no Pump can run any more). Not run when a hook is left in.
  std::function<void()> forget;
};

// 1. the overlay, then the input (both threads joined: from here on nothing can queue a change, so a key press or a
//    settings load cannot switch a row back on behind the reset); 2. reset; 3. every hook left, newest first (the
//    script bridge: no Pump after this, and an overlay or input that could not be removed in 1 is tried again);
//    4. forget. True if every hook is out; false if one is still in (the core must stay loaded).
bool StopInOrder(HookRegistry& hooks, const StopSteps& steps);

}  // namespace leonida
