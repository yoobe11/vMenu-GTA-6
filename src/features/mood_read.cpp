// SPDX-License-Identifier: GPL-3.0-or-later
#include "mood_read.h"

#include <algorithm>
#include <cmath>

#include "hashes.h"
#include "invoke.h"

namespace leonida::features {

MoodInputs ReadMoodInputs(bool read_vehicle) {
  MoodInputs in;
  if (const auto w = TryCall<uint32_t>(hash::WEATHER_TYPE_HASH_READ)) {
    in.weather_ok = true;
    in.weather = *w;
  }
  if (const auto r = TryCall<float>(hash::GET_RAIN_LEVEL); r && std::isfinite(*r)) {
    in.rain_ok = true;
    in.rain = std::clamp(*r, 0.0f, 1.0f);
  }
  if (const auto h = TryCall<int32_t>(hash::GET_CLOCK_HOURS); h && *h >= 0 && *h <= 23) in.hour = *h;
  const EntityHandle ped = PlayerPed();
  if (IsNull(ped)) return in;
  if (const auto n = TryCall<int32_t>(hash::GET_PLAYER_WANTED_LEVEL, ped)) in.wanted = std::clamp(*n, 0, 6);
  const auto hp = TryCall<uint32_t>(hash::GET_ENTITY_HEALTH, ped);
  const auto max = TryCall<uint32_t>(hash::GET_PED_MAX_HEALTH, ped);
  if (hp && max && *max > 0 && *max < 100000) {
    in.health = int(std::min(*hp, *max));
    in.max_health = int(*max);
  }
  // Not null in a vehicle, and also while getting in or out of one.
  if (read_vehicle)
    if (const auto v = TryCall<EntityHandle>(hash::GET_VEHICLE_PED_IS_USING, ped, 0)) in.in_vehicle = !IsNull(*v);
  return in;
}

}  // namespace leonida::features
