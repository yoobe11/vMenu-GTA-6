// SPDX-License-Identifier: GPL-3.0-or-later
// Task 8f1: Leonida v0.6's Consumables Menu (docs/leonida-features.md Part C), in Leonida's order: the
// three settings and the 75 items of Food, Drinks, Medical & armor and Other. No item can be given on
// this build through a native Worldsmith names or the 8s script-task path, so every row is shown
// disabled with its reason.
#pragma once
#include "registry.h"

namespace leonida::features {

void AddConsumablesMenu(FeatureRegistry& reg);

}  // namespace leonida::features
