// SPDX-License-Identifier: GPL-3.0-or-later
// Task 8f2: Leonida v0.6's Particles Menu (docs/leonida-features.md Part C). Labels and order from the
// v0.6 menu (Task 2's menu tree); ranges, defaults and list options from the menu's own records in the
// v0.6 menu image. No particle (PTFX) native is named in Worldsmith's source (worldsmith by worldsmithh,
// GPL-3.0-or-later), and Leonida's effect assets are not mapped on this build, so every row is
// registered unavailable, with the reason.
#pragma once
#include "registry.h"

namespace leonida::features {

// The Particles Menu rows, in Leonida's order.
void AddParticlesMenu(FeatureRegistry& reg);

}  // namespace leonida::features
