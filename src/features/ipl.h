// SPDX-License-Identifier: GPL-3.0-or-later
// Task 8g: Leonida v0.6's IPL Menu (docs/leonida-features.md Part C, 14 rows). Labels and order from the v0.6
// menu (Task 2's menu tree, menu.elf records 0xcf2c0-0xcf6c0).
//
// Every row is registered unavailable, with the reason. Leonida loads each place's map data by hash through
// game functions, and the port only loads map data through IPL natives that Worldsmith (by worldsmithh,
// GPL-3.0-or-later) names; Worldsmith's source names none (no REQUEST_IPL / REMOVE_IPL or equivalent). The
// place table Leonida uses (menu.elf 0xf8f10: 12 records of 32 bytes, row i = record i) holds a position, a
// kind and map-data hashes, not IPL names, so there is no trustworthy name list either, and "All IPLs" (a
// page Leonida builds at run time from the game's map data) stays a disabled placeholder. Teleporting to a
// place without its map data would drop the player into an empty spot, so no row moves the player.
// Nothing here calls a native, keeps state or changes the game, so unloading the core has nothing to undo.
#pragma once
#include "registry.h"

namespace leonida::features {

void AddIplMenu(FeatureRegistry& reg);

}  // namespace leonida::features
