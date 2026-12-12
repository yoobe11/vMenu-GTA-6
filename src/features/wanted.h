// SPDX-License-Identifier: GPL-3.0-or-later
// Task 8f1: Leonida v0.6's Wanted Level Menu (docs/leonida-features.md Part C), in Leonida's order. The
// 8a stop-gap rows (Clear wanted level, Freeze wanted level) live here now.
//
// Ported from Worldsmith (worldsmith by worldsmithh, GPL-3.0-or-later; reference/worldsmith-src/core/src):
//  - the level: wanted.rs level / set_level / clear (GET_PLAYER_WANTED_LEVEL, SET_WANTED_LEVEL_FOR_PED
//    clamped to 0..6, CLEAR_PLAYER_WANTED_LEVEL, each on the player's ped);
//  - Never wanted: wanted.rs set_never (:80-86): SET_MAX_WANTED_LEVEL (0) and a clear; off sets the cap
//    back (Worldsmith: MAX_LEVEL 6); while on it is re-asserted (wanted.rs tick :88-92 re-asserts it when
//    a memory global says the cap moved; the global is not read here, so it is re-asserted every 2 s);
//  - Max wanted level: SET_MAX_WANTED_LEVEL (n); "Game" gives the cap back as Worldsmith does (6);
//  - Police ignore me: Worldsmith's toggle of the same name (toggles.rs WANTED :423-426, off :640-643):
//    ABSOLVE_PED_BY_FACTION (ped, joaat("law"), on) and SET_WANTED_ACTION_INHIBITED (ped, on).
//
// Script thread, except the status row's text (overlay thread, no natives).
#pragma once
#include <cstdint>
#include <functional>
#include <optional>
#include <string>

#include "registry.h"

namespace leonida::features {

// The live "Wanted level" row asks for a fresh read at most this often, and only while it is drawn.
inline constexpr uint32_t kWantedReadMs = 250;

// The status row's text: "-" before the first read (Leonida's starting text), else "N star(s)".
std::string WantedText(int32_t level);

// `now`: milliseconds, monotonic (default: the steady clock), for the status row's read limit.
// `saved_progress_approved`: whether the rows that change saved progress (the extended Clear wanted level, Suspect
// stars, Lock suspect stars) work or are greyed; empty: wanted.cpp's kWs2SavedProgressApproved.
void AddWantedLevelMenu(FeatureRegistry& reg, std::function<uint64_t()> now = {},
                        std::optional<bool> saved_progress_approved = {});

}  // namespace leonida::features
