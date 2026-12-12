// SPDX-License-Identifier: GPL-3.0-or-later
// The live theme's snapshot (docs/superpowers/specs/2026-12-11-yoobe-look-design.md Part 3): what the menu's mood
// needs from the game, read on the script thread (menu/overlay.cpp queues it about 4 times a second, only while the
// menu is shown). Read-only natives (hashes.h): the weather read 0x09D5557CAEFDE2C9, GET_RAIN_LEVEL,
// GET_CLOCK_HOURS, GET_PLAYER_WANTED_LEVEL, GET_ENTITY_HEALTH / GET_PED_MAX_HEALTH and GET_VEHICLE_PED_IS_USING.
#pragma once
#include "mood.h"

namespace leonida::features {

// Script thread only. A read the core refuses leaves its field unknown (weather_ok / rain_ok false, hour -1,
// max_health 0); with no player ped (a loading screen) only the world reads are made.
// `read_vehicle`: also read in_vehicle (GET_VEHICLE_PED_IS_USING; non-zero in a vehicle and also while getting in
// or out of one). The overlay asks for it about once a second and keeps the last answer between.
MoodInputs ReadMoodInputs(bool read_vehicle = true);

}  // namespace leonida::features
