// SPDX-License-Identifier: GPL-3.0-or-later
// Task 8b: Leonida v0.6's Weapon Menu (docs/leonida-features.md Part C), with its sub-pages
// Inventory, Aimbot, Bullets, Fun guns and Gun modes and aim, in Leonida's order.
#pragma once
#include "registry.h"

namespace leonida::features {

class ScriptTasks;

// `tasks`: the script tasks Give all weapons runs on (nullptr: the process-wide Tasks()). Give all
// weapons is enabled only if ScriptTasksAvailable() when this runs.
void AddWeaponMenu(FeatureRegistry& reg, ScriptTasks* tasks = nullptr);

}  // namespace leonida::features
