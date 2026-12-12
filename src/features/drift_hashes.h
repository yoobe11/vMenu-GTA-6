// SPDX-License-Identifier: GPL-3.0-or-later
// The two NativeDB entries Drift mode uses that are NOT trusted by the project rule (docs/leonida-features.md
// Part F): their handlers and hashes are real (in the Xbox native map), but their NAMES are inferred from the code
// layout ("inferred-high"). The user approved both on 2026-12-11, behind the in-game checks (docs/in-game-checks.md,
// Drift mode). Evidence: docs/drift-mode-map.md section 1. Nothing else may use them; tests/nativedb_test.cpp pins
// this table to exactly these entries, their confidence and argc.
#pragma once
#include <cstdint>

#include "hashes.h"

namespace leonida::features::hash {

// Handler 0x4A93420 -> 0x4A9D6C0: one float into the car's physics component (+0x444), the component the
// gravity toggle next to it also writes. 1.0 is taken as the game's own value (in-game check).
inline constexpr uint64_t SET_VEHICLE_FRICTION_OVERRIDE = 0x080B82B65DBB2DCF;  // (vehicle, float friction) [nativedb inferred-high; argc 3]
// Drift does nothing on a bike: no trusted native tells a bike from a car on this build.
inline constexpr uint64_t IS_PED_ON_ANY_BIKE = 0x94C74948338D2A83;  // (ped) -> BOOL [nativedb inferred-high; argc 2]

inline constexpr NativeDbEntry kInferredUsed[] = {
    {SET_VEHICLE_FRICTION_OVERRIDE, 3, "SET_VEHICLE_FRICTION_OVERRIDE"},
    {IS_PED_ON_ANY_BIKE, 2, "IS_PED_ON_ANY_BIKE"},
};

// Two UNNAMED entries ("unnamed" in the NativeDB), approved by the user on 2026-12-11 for the Checks (testing) page
// only, after the first in-game test showed no grip change: the friction native above may not act on the tyres.
// They sit where GTA's reduce-grip pair would be in the name-ordered handler table, and both act on the same
// vehicle component (getter 0x4EC2D10). Which (if either) changes tyre grip is for the in-game check to show; Drift
// mode uses one only when the Checks page's "Drift uses grip from" picks it. docs/drift-mode-map.md section 1.
// Handler 0x4A94350 -> 0x4A9C890: bit 5 of [component + 0xFC] from the bool (off = the game's own, presumed).
inline constexpr uint64_t UNNAMED_GRIP_SWITCH = 0x119635536CC86D8E;  // (vehicle, BOOL) [nativedb unnamed; argc 3]
// Handler 0x4A94480 -> 0x4A9C7B0: one float at [same component + 0x100]; its default is not known, so it is only
// sent together with the switch above, which is put back to off.
inline constexpr uint64_t UNNAMED_GRIP_LEVEL = 0x67096786675FFCB9;  // (vehicle, float) [nativedb unnamed; argc 3]

inline constexpr NativeDbEntry kUnnamedUsed[] = {
    {UNNAMED_GRIP_SWITCH, 3, "_0x119635536CC86D8E"},
    {UNNAMED_GRIP_LEVEL, 3, "_0x67096786675FFCB9"},
};

}  // namespace leonida::features::hash
