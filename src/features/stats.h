// SPDX-License-Identifier: GPL-3.0-or-later
// Task 8f1: Leonida v0.6's Stats Menu (docs/leonida-features.md Part C), in Leonida's order. Every row
// changes saved progress (relationship, criminal profile, skills, money). The 8f1 ruling ports such a
// row only if Leonida does exactly that through a native Worldsmith names; none qualifies on this build,
// so all 20 rows are shown disabled with their reason, and nothing here writes to a save.
#pragma once
#include "registry.h"

namespace leonida::features {

void AddStatsMenu(FeatureRegistry& reg);

}  // namespace leonida::features
