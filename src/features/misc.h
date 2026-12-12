// SPDX-License-Identifier: GPL-3.0-or-later
// Task 8f3: Leonida v0.6's Misc Menu (docs/leonida-features.md Part C); Task 8g added its VI-Patches page.
// Labels and order from the v0.6 menu (Task 2's menu tree); ranges, defaults and list options from the menu's
// own records in the v0.6 menu image (menu.elf).
//
// One row is ported: Time while menu is open (Off / Slow motion), with Worldsmith's SET_TIME_SCALE (worldsmith
// by worldsmithh, GPL-3.0-or-later; toggles.rs:172), the Slow motion rows' native (self.h). Every other row is
// registered unavailable, with the reason:
//  - camera, screen and photo-mode effects: Leonida's camera / effect natives are not mapped to hashes
//    Worldsmith names, and Worldsmith's own vignette and first-person controls patch or call the game at
//    fixed addresses (not done by the port); the free cam's natives are named but its controls are not ported;
//  - ESP: needs the entity pools and the game camera, which Worldsmith reads from memory at fixed offsets;
//  - Overlay Menu: the PS5's frame counter and hardware sensors;
//  - ViceOnline: online features are out of the first release (project ruling);
//  - Mission Replay: a page Leonida builds at run time, and it changes story progress;
//  - VI-Patches (Task 8g): Leonida's game-code and graphics patches. Project ruling: no game-code patching in
//    the first PC release, and no Worldsmith-named native gives any of these effects; the PS5-only ones (FPS,
//    resolution, PS5 Pro preset, ultrawide, intro logos, close game fix) do not apply on PC at all.
// Nothing here draws: no row of this menu puts anything on the overlay.
#pragma once
#include <string>
#include <vector>

#include "registry.h"

namespace leonida::features {

void AddMiscMenu(FeatureRegistry& reg);

// Task 8g: Leonida's VI-Patches page (Misc Menu > VI-Patches Menu, 18 rows), all unavailable.
void AddViPatchesRows(FeatureRegistry& reg, const std::vector<std::string>& path);

// Leonida's ESP page (page 0x1c), 27 rows, all unavailable. Leonida opens the same page from the Misc Menu
// and from the Debug Menu, so both register it under their own path.
void AddEspRows(FeatureRegistry& reg, const std::vector<std::string>& path);

}  // namespace leonida::features
