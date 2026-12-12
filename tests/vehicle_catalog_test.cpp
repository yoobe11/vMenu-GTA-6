// SPDX-License-Identifier: GPL-3.0-or-later
// The vehicle catalog (Spawn Vehicle): model keys, labels, Leonida's class walk and spawn placement.
#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "vehicle_catalog.h"

namespace lt = leonida::features::leonida_tables;
using namespace leonida::features;

namespace {

size_t IndexOfModel(const char* model) {
  for (size_t i = 0; i < lt::kVehiclesCount; ++i)
    if (std::string(lt::kVehicles[i].model) == model) return i;
  return lt::kVehiclesCount;
}

size_t FirstOfClass(uint8_t cls) {
  for (size_t i = 0; i < lt::kVehiclesCount; ++i)
    if (lt::kVehicles[i].cls == cls) return i;
  return lt::kVehiclesCount;
}

}  // namespace

TEST(VehicleCatalog, ModelKeyVectors) {
  EXPECT_EQ(ModelKey("player_story000_00"), 0x6B13B6B43F959856ull);
  EXPECT_EQ(ModelKey("prop_am_gurney_01a"), 0x69A90EE1885248A2ull);
  EXPECT_EQ(ModelKey("emerus"), 0x9132B1FA6B156C7Cull);
  EXPECT_EQ(ModelKey("journey"), 0x21D5061307A28EDCull);
  EXPECT_EQ(ModelKey("a"), 0x85555565F6597889ull);
  EXPECT_EQ(ModelKey("abcdefghijklmnopq"), 0x7564747F88BDA657ull);
  EXPECT_EQ(ModelKey("EMERUS"), ModelKey("emerus"));
}

TEST(VehicleCatalog, EveryNameHashesToItsKey) {
  std::set<uint64_t> keys;
  for (size_t i = 0; i < lt::kVehiclesCount; ++i) {
    const auto& v = lt::kVehicles[i];
    EXPECT_EQ(ModelKey(v.model), v.key) << v.model;
    keys.insert(v.key);
  }
  EXPECT_EQ(keys.size(), lt::kVehiclesCount);
}

TEST(VehicleCatalog, ClassesTileTheTable) {
  ASSERT_EQ(lt::kVehicleClassesCount, 24u);
  size_t running = 0;
  for (size_t c = 0; c < lt::kVehicleClassesCount; ++c) {
    const auto& cl = lt::kVehicleClasses[c];
    EXPECT_EQ(cl.first, running) << c;
    for (size_t i = cl.first; i < size_t(cl.first) + cl.count; ++i) EXPECT_EQ(lt::kVehicles[i].cls, c) << i;
    running += cl.count;
  }
  EXPECT_EQ(running, lt::kVehiclesCount);
  EXPECT_STREQ(lt::kVehicleClasses[0].title, "Super");
  EXPECT_STREQ(lt::kVehicleClasses[22].title, "Trailers");
  EXPECT_STREQ(lt::kVehicleClasses[23].title, "Trains");
}

TEST(VehicleCatalog, RowLabelPrefersLeonidasName) {
  EXPECT_EQ(VehicleRowLabel(lt::kVehicles[88]), "Transgressor");
  EXPECT_EQ(VehicleRowLabel(lt::kVehicles[0]), "Emerus");
  const size_t b = IndexOfModel("buffalo6");
  ASSERT_LT(b, lt::kVehiclesCount);
  EXPECT_EQ(VehicleRowLabel(lt::kVehicles[b]), "Buffalo6");
}

TEST(VehicleCatalog, RowLabelsAreUniquePerClass) {
  for (size_t c = 0; c < lt::kVehicleClassesCount; ++c) {
    std::set<std::string> seen;
    const auto& cl = lt::kVehicleClasses[c];
    for (size_t i = cl.first; i < size_t(cl.first) + cl.count; ++i)
      EXPECT_TRUE(seen.insert(VehicleRowLabel(lt::kVehicles[i])).second) << cl.title << " " << lt::kVehicles[i].model;
  }
}

TEST(VehicleCatalog, ClassLabelHasTheCount) {
  EXPECT_EQ(VehicleClassLabel(lt::kVehicleClasses[0]), "Super (7)");
  EXPECT_EQ(VehicleClassLabel(lt::kVehicleClasses[5]), "Sedans (34)");
  EXPECT_EQ(VehicleClassLabel(lt::kVehicleClasses[22]), "Trailers (28)");
}

TEST(VehicleCatalog, ForEachVehicleRowWalksLeonidasOrder) {
  const rows::Path base{"Vehicle Menu", "Spawn Vehicle"};
  std::vector<std::pair<rows::Path, size_t>> calls;
  ForEachVehicleRow(base, [&](const rows::Path& p, size_t i) { calls.emplace_back(p, i); });
  ASSERT_EQ(calls.size(), 327u);
  EXPECT_EQ(calls.front().first, (rows::Path{"Vehicle Menu", "Spawn Vehicle", "Super (7)"}));
  EXPECT_EQ(calls.front().second, 0u);
  EXPECT_EQ(calls.back().first, (rows::Path{"Vehicle Menu", "Spawn Vehicle", "Trains (9)"}));
  EXPECT_EQ(calls.back().second, 326u);
  for (size_t i = 0; i < calls.size(); ++i) EXPECT_EQ(calls[i].second, i);
}

TEST(VehicleCatalog, ForEachVehicleInClassListsTrailersFlat) {
  const rows::Path base{"Vehicle Menu", "Spawn Vehicle", "Spawn a trailer"};
  std::vector<std::pair<rows::Path, size_t>> calls;
  ForEachVehicleInClass(base, 22, [&](const rows::Path& p, size_t i) { calls.emplace_back(p, i); });
  ASSERT_EQ(calls.size(), 28u);
  for (size_t k = 0; k < calls.size(); ++k) {
    EXPECT_EQ(calls[k].first, base);
    EXPECT_EQ(calls[k].second, 290 + k);
  }
}

TEST(VehicleCatalog, ClassPredicates) {
  EXPECT_TRUE(IsAircraft(lt::kVehicles[FirstOfClass(14)]));
  EXPECT_TRUE(IsAircraft(lt::kVehicles[FirstOfClass(15)]));
  EXPECT_FALSE(IsAircraft(lt::kVehicles[0]));
  EXPECT_TRUE(IsPlane(lt::kVehicles[FirstOfClass(15)]));
  EXPECT_FALSE(IsPlane(lt::kVehicles[FirstOfClass(14)]));
  EXPECT_TRUE(IsTrailer(lt::kVehicles[FirstOfClass(22)]));
  EXPECT_FALSE(IsTrailer(lt::kVehicles[0]));
}

TEST(VehicleCatalog, PlaceSpawn) {
  const auto& car = lt::kVehicles[FirstOfClass(5)];
  const auto& heli = lt::kVehicles[FirstOfClass(14)];
  const auto& plane = lt::kVehicles[FirstOfClass(15)];
  const auto& trailer = lt::kVehicles[FirstOfClass(22)];
  size_t big = lt::kVehiclesCount;
  for (size_t i = 0; i < lt::kVehiclesCount; ++i)
    if (lt::kVehicles[i].flags == 0x10) { big = i; break; }
  ASSERT_LT(big, lt::kVehiclesCount);

  auto eq = [](const Placement& p, float fwd, float up, bool seat, bool ground, bool eng, float spd) {
    return p.forward_m == fwd && p.up_m == up && p.seat == seat && p.on_ground == ground && p.engine_on == eng &&
           p.forward_speed == spd;
  };
  SpawnPrefs inside;
  inside.inside = true;
  EXPECT_TRUE(eq(PlaceSpawn(car, inside, SpawnSite::Menu), 5, 0, true, true, false, 0));
  EXPECT_EQ(PlaceSpawn(lt::kVehicles[big], inside, SpawnSite::Menu).forward_m, 9.0f);

  SpawnPrefs air;
  air.aircraft_in_air = true;
  EXPECT_TRUE(eq(PlaceSpawn(heli, air, SpawnSite::Menu), 5, 400, true, false, true, 0));
  EXPECT_EQ(PlaceSpawn(plane, air, SpawnSite::Menu).forward_speed, 50.0f);
  EXPECT_TRUE(eq(PlaceSpawn(heli, inside, SpawnSite::Menu), 5, 0, true, true, false, 0));
  SpawnPrefs none;
  EXPECT_TRUE(eq(PlaceSpawn(heli, none, SpawnSite::Menu), 5, 0, false, true, false, 0));
  EXPECT_FALSE(PlaceSpawn(car, inside, SpawnSite::Spooner).seat);
  EXPECT_TRUE(eq(PlaceSpawn(trailer, inside, SpawnSite::Trailer), -10, 0, false, true, false, 0));
}
