// SPDX-License-Identifier: GPL-3.0-or-later
// from worldsmith by worldsmithh (toggles.rs)
// Self Menu > Movement > No clip: the fly step and the landing height, pure maths (tests/noclip_test.cpp). The glue
// in self.cpp holds the entity (frozen, no collision), turns it to the camera's yaw and moves it by NoclipStep each
// script tick; off and unload land it at NoclipLandZ. Angles are radians on this build (WS feeds GET_GAMEPLAY_CAM_ROT
// straight into sin / cos, toggles.rs:1311-1313, 1323; docs/ws-phase2-quick-wins-map.md 1.2).
#pragma once
#include <optional>

#include "drive_input.h"

namespace leonida::features {

struct V3 {
  float x = 0, y = 0, z = 0;
};

// "No clip speed" Slow..Max in m/s: 12 is WS's FLY_MPS default (toggles.rs:1290), 90 the top of its tested range
// (values.rs:145); the rest are the port's steps.
inline constexpr float kNoclipSpeedMps[] = {4.0f, 12.0f, 24.0f, 48.0f, 90.0f};
inline constexpr float kNoclipMaxDt = 0.1f;     // a tick's step is capped at 0.1 s of travel (toggles.rs:1301)
inline constexpr float kNoclipFastMult = 3.0f;  // fast (Shift / L3) is three times the speed (toggles.rs:1322)
inline constexpr float kNoclipGroundFromZ = 1000.0f;  // land's second ground probe, from this height (toggles.rs:1341)

// The next place from p, along the camera (WS's vectors: forward {-sin yaw cos pitch, cos yaw cos pitch, sin pitch},
// right {cos yaw, sin yaw, 0}, up the world's z), at mps for dt seconds (capped at kNoclipMaxDt; x3 when fast).
// nullopt with no input on any axis: the entity is not moved.
std::optional<V3> NoclipStep(V3 p, float pitch, float yaw, const FlyInput& in, float mps, float dt);

// The z to land at: the ground plus the model's depth below its origin (-min z) plus 0.1 m; 1.1 m above the ground
// when the model's dimensions are not known (toggles.rs land).
float NoclipLandZ(float ground_z, std::optional<float> model_min_z);

}  // namespace leonida::features
