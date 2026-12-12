// SPDX-License-Identifier: GPL-3.0-or-later
// The free mod shop's real game (leonida-win; mod_shop.h is the logic).
#pragma once
#include <memory>

#include "addresses.h"
#include "game.h"
#include "mod_shop.h"

namespace leonida::features::mod_shop {

// The game functions at their signatures' addresses (missing ones report failure), fault-safe reads, the soft
// swap's guarded compare-and-swap for the paint entry, and Worldsmith's read-only scan.
std::shared_ptr<Game> ProcessGame(const GameImage& game, const Addresses& a);

}  // namespace leonida::features::mod_shop
