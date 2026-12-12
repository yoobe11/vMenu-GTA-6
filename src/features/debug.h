// SPDX-License-Identifier: GPL-3.0-or-later
// Task 8f3: Leonida v0.6's Debug Menu (docs/leonida-features.md Part C). Labels and order from the v0.6
// menu (Task 2's menu tree); values and defaults from the menu's own records in the v0.6 menu image.
//
// The rows that show menu internals are the menu model's own (no native):
//  - Preview: Leonida's widget preview (toggles, sliders, a list, a nested page, two fixed status texts).
//    Their apply does nothing in the game. Reset preview values puts the seven preview values back to their
//    starting values inside the menu model (RowSpec::resets; menu.elf 0xabc93 copies 7 ints from 0x116950 to
//    0x11a0c0).
//  - Navigation > Remember submenu rows: the menu model reads the toggle itself (RowSpec::remember_rows).
// Unavailable, with the reason: the game's HUD messages (Notification Menu), sounds, textures, the ESP page
// (Misc Menu's, see misc.h), the page search (text entry) and the button-hint strip.
#pragma once
#include "registry.h"

namespace leonida::features {

void AddDebugMenu(FeatureRegistry& reg);

}  // namespace leonida::features
