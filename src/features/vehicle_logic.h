// SPDX-License-Identifier: GPL-3.0-or-later
// from worldsmith by worldsmithh (menu.rs)
// Vehicle Menu > Lock doors: the lock value Worldsmith's lock step picks. Pure, no natives.
#pragma once

namespace leonida::features {

inline constexpr float kLockReachM = 3.0f;  // menu.rs:1449 nearest_vehicle(g, 3.0)

// SET_VEHICLE_DOORS_LOCKED's value: 2 (locked) in the car; on foot 1 (unlocked) within kLockReachM of it, else 2.
constexpr int LockValue(bool in_car, float dist_m) { return in_car || dist_m > kLockReachM ? 2 : 1; }

}  // namespace leonida::features
