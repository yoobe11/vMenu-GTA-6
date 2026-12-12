// SPDX-License-Identifier: GPL-3.0-or-later
// from worldsmith by worldsmithh (toggles.rs)
// Pure logic of the Self Menu's phase-2 rows.
#pragma once
#include <cstdint>

#include "hashes.h"

namespace leonida::features {

// The SET_ENTITY_PROOFS mask of the three proof rows (toggles.rs:231-233: bullet 1, fire 2, explosion 4).
constexpr uint64_t ProofMask(bool bullet, bool fire, bool explosion) {
  return (bullet ? hash::kProofBullet : 0) | (fire ? hash::kProofFire : 0) | (explosion ? hash::kProofExplosion : 0);
}

}  // namespace leonida::features
