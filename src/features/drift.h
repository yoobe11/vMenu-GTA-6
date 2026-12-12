// SPDX-License-Identifier: GPL-3.0-or-later
// Vehicle Menu > Drift, and Leonida's Extras > Drift mode (low tyre grip) linked with its toggle. Design:
// docs/superpowers/specs/2026-12-11-drift-mode-design.md; natives: docs/drift-mode-map.md. The maths is pure
// (drift_math.h); this is the per-tick glue on the script thread and the page's rows.
#pragma once
#include <memory>
#include <string>
#include <vector>

#include "registry.h"

namespace leonida::features {

struct DriftState;  // the page's shared script-thread state (drift.cpp)

// Registers the Drift page's rows (Vehicle Menu > Drift, and its Checks (testing) page) and returns their shared
// state, which DriftExtrasRow links the Extras toggle to. Call it where the page's entry belongs on the Vehicle Menu.
std::shared_ptr<DriftState> AddDriftPage(FeatureRegistry& reg);

// Leonida's Extras > Drift mode (low tyre grip): its label and config key (extrasDriftMode), one value with the
// Drift page's toggle (RowSpec::shared).
RowSpec DriftExtrasRow(std::shared_ptr<DriftState> st, std::vector<std::string> extras);

// The page's labels (tests and docs).
inline constexpr const char* kDriftPage = "Drift";
inline constexpr const char* kDriftChecksPage = "Checks (testing)";
inline constexpr const char* kDriftExtrasLabel = "Drift mode (low tyre grip)";
inline constexpr const char* kSteeringLockReason =
    "no native or game function sets the steering lock on this build (handling data is not mapped; "
    "docs/drift-mode-map.md)";

}  // namespace leonida::features
