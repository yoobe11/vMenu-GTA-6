// SPDX-License-Identifier: GPL-3.0-or-later
// Task 8f2: Leonida v0.6's Fun Menu (docs/leonida-features.md Part C). Labels and order from the v0.6
// menu (Task 2's menu tree); ranges, defaults and list options from the menu's own records in the v0.6
// menu image. Only two rows have natives Worldsmith (worldsmith by worldsmithh, GPL-3.0-or-later) names:
// Slow motion (the Self Menu's row: one shared time scale, SET_TIME_SCALE, toggles.rs:172) and Back to my
// character (the Player Model Menu's swap.rs back_to_me). Every other row is registered unavailable,
// with the reason: they act on nearby peds and vehicles (Worldsmith finds those by reading the game's
// entity pools at fixed offsets, not ported) or need natives its source does not name. Task 7 adds three
// rows from the ScriptHook VI NativeDB with Leonida's call arguments (Part F / Part G): Light aura, Aura
// range m and Everyone flees.
#pragma once
#include "player_model.h"
#include "registry.h"

namespace leonida::features {

// The Fun Menu rows, in Leonida's order. `pm` defaults to Models().
void AddFunMenu(FeatureRegistry& reg, PlayerModels* pm = nullptr);

}  // namespace leonida::features
