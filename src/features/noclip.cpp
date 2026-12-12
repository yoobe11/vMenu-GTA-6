// SPDX-License-Identifier: GPL-3.0-or-later
// from worldsmith by worldsmithh (toggles.rs)
#include "noclip.h"

#include <algorithm>
#include <cmath>

namespace leonida::features {

// from worldsmith by worldsmithh (toggles.rs): fly :1316-1327.
std::optional<V3> NoclipStep(V3 p, float pitch, float yaw, const FlyInput& in, float mps, float dt) {
  if (in.fwd == 0.0f && in.side == 0.0f && in.up == 0.0f) return std::nullopt;
  const float step = mps * std::clamp(dt, 0.0f, kNoclipMaxDt) * (in.fast ? kNoclipFastMult : 1.0f);
  const float fx = -std::sin(yaw) * std::cos(pitch), fy = std::cos(yaw) * std::cos(pitch), fz = std::sin(pitch);
  const float rx = std::cos(yaw), ry = std::sin(yaw);
  return V3{p.x + step * (fx * in.fwd + rx * in.side), p.y + step * (fy * in.fwd + ry * in.side),
            p.z + step * (fz * in.fwd + in.up)};
}

// from worldsmith by worldsmithh (toggles.rs): land :1342-1343.
float NoclipLandZ(float ground_z, std::optional<float> model_min_z) {
  return ground_z + (model_min_z ? -*model_min_z : 1.0f) + 0.1f;
}

}  // namespace leonida::features
