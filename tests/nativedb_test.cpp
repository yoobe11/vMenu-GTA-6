// SPDX-License-Identifier: GPL-3.0-or-later
// Pins every NativeDB-sourced hash the features use (hashes.h kNativeDbUsed) to a trusted NativeDB entry
// with the exact argc, and to a handler in the real game image.
#include <gtest/gtest.h>

#include <algorithm>
#include <cctype>
#include <cstring>
#include <fstream>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <sstream>
#include <unordered_map>
#include <vector>

#include "drift_hashes.h"
#include "hashes.h"
#include "native_map.h"
#include "nativedb_check.h"
#include "script_task.h"
#include "game_image.h"

using namespace leonida;

namespace {
std::string Entry(const char* hash, const char* conf) {
  return std::string("\"") + hash + "\": {\"name\": \"N\", \"params\": [], \"return_type\": \"void\", \"vi\": {\"argc\": 1, \"confidence\": \"" +
         conf + "\"}}";
}

// hashes.h split at the NativeDB section header: the Worldsmith-named part above, the NativeDB part below.
struct HashesH {
  std::string worldsmith, nativedb;
};
std::optional<HashesH> ReadHashesH() {
  std::ifstream f(std::filesystem::path(LEONIDA_REPO_ROOT) / "src" / "features" / "hashes.h", std::ios::binary);
  if (!f) return std::nullopt;
  std::ostringstream ss;
  ss << f.rdbuf();
  const std::string text = ss.str();
  const size_t cut = text.find("// NativeDB (ScriptHook VI");
  if (cut == std::string::npos) return std::nullopt;
  return HashesH{text.substr(0, cut), text.substr(cut)};
}

bool IsHex(char c) { return std::isxdigit(static_cast<unsigned char>(c)) != 0; }

// Every 16-digit hex literal (a native hash) in `text`.
std::set<uint64_t> HashLiterals(const std::string& text) {
  std::set<uint64_t> out;
  for (size_t i = text.find("0x"); i != std::string::npos; i = text.find("0x", i + 2)) {
    size_t n = 0;
    while (i + 2 + n < text.size() && IsHex(text[i + 2 + n])) ++n;
    const bool word_start = i == 0 || !std::isalnum(static_cast<unsigned char>(text[i - 1]));
    if (n == 16 && word_start) out.insert(std::strtoull(text.c_str() + i + 2, nullptr, 16));
  }
  return out;
}

// Every `inline constexpr uint64_t NAME = 0x...;` in `text`: NAME -> hash.
std::map<std::string, uint64_t> HashConstants(const std::string& text) {
  std::map<std::string, uint64_t> out;
  const std::string decl = "inline constexpr uint64_t ";
  for (size_t i = text.find(decl); i != std::string::npos; i = text.find(decl, i + 1)) {
    size_t p = i + decl.size(), q = p;
    while (q < text.size() && (std::isalnum(static_cast<unsigned char>(text[q])) || text[q] == '_')) ++q;
    const std::string name = text.substr(p, q - p);
    const size_t eq = text.find("= 0x", q);
    const size_t semi = text.find(';', q);
    if (eq == std::string::npos || semi == std::string::npos || eq > semi) {
      out[name] = 0;  // not a plain hash constant: reported by the test
      continue;
    }
    out[name] = std::strtoull(text.c_str() + eq + 4, nullptr, 16);
  }
  return out;
}

// The real database, parsed once for all the tests of this file (nullptr if it is not present).
const nativedb::DbIndex* RealDb() {
  static const std::optional<nativedb::DbIndex> index = []() -> std::optional<nativedb::DbIndex> {
    const auto path = nativedb::DefaultDbPath();
    std::error_code ec;
    if (!std::filesystem::exists(path, ec)) return std::nullopt;
    const auto db = nativedb::LoadDb(path);
    if (!db) return nativedb::DbIndex{};  // present but unreadable: an empty index fails the lookups
    return nativedb::BuildIndex(*db);
  }();
  return index ? &*index : nullptr;
}
using NativeMap = std::unordered_map<uint64_t, uint32_t>;

// The native map parsed from the real game image (hash -> handler RVA); nullopt if the image cannot be read.
// Each task's hashes are pinned against it by a test below; the caller skips first when there is no image.
std::optional<NativeMap> RealImageMap() {
  const auto image = leonida::test::GameImagePath();
  if (!image) return std::nullopt;
  const std::filesystem::path p = *image;
  std::ifstream f(p, std::ios::binary);
  if (!f) return std::nullopt;
  std::vector<uint8_t> file((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
  auto rd32 = [&](size_t o) { uint32_t v = 0; std::memcpy(&v, file.data() + o, 4); return v; };
  auto rd16 = [&](size_t o) { uint16_t v = 0; std::memcpy(&v, file.data() + o, 2); return v; };
  if (file.size() <= 0x400u) return std::nullopt;
  const size_t pe = rd32(0x3C);
  if (rd32(pe) != 0x00004550u) return std::nullopt;
  const size_t nsec = rd16(pe + 6), opt = pe + 24, sec = opt + rd16(pe + 20);
  const uint32_t pdata_rva = rd32(opt + 112 + 3 * 8), pdata_size = rd32(opt + 112 + 3 * 8 + 4);
  std::span<const uint8_t> pdata, text;
  uint32_t text_rva = 0;
  for (size_t i = 0; i < nsec; ++i) {
    const size_t h = sec + i * 40;
    const uint32_t vsize = rd32(h + 8), va = rd32(h + 12), rawsize = rd32(h + 16), raw = rd32(h + 20);
    const uint32_t len = std::min(rawsize, vsize);
    if (std::memcmp(file.data() + h, ".text", 6) == 0) {
      text = std::span<const uint8_t>(file).subspan(raw, len);
      text_rva = va;
    }
    if (pdata_rva >= va && pdata_rva + pdata_size <= va + len)
      pdata = std::span<const uint8_t>(file).subspan(raw + (pdata_rva - va), pdata_size);
  }
  if (text.empty()) return std::nullopt;
  if (pdata.empty()) return std::nullopt;
  ScanRegion regions[] = {{text, text_rva}};
  return ParseNativeHandlers(pdata, regions);
}
}  // namespace

TEST(NativeDb, UsedEntriesAreTrustedWithExactArgc) {
  const nativedb::DbIndex* db = RealDb();
  if (!db) GTEST_SKIP() << "NativeDB not present: " << nativedb::DefaultDbPath();
  ASSERT_FALSE(db->empty());
  // The loader works on the real file: PAUSE_CLOCK is Worldsmith-named, NativeDB argc 2 (hashes.h passes both slots).
  const auto pc = nativedb::Lookup(*db, features::hash::PAUSE_CLOCK);
  ASSERT_TRUE(pc.has_value());
  EXPECT_EQ(pc->argc, 2);
  // Task 4: the Worldsmith-named seat natives Next seat uses (people.rs) are trusted with Worldsmith's slot counts.
  for (const auto& [h, argc] : {std::pair{features::hash::GET_SEAT_PED_IS_USING, 2},
                                std::pair{features::hash::GET_VEHICLE_MAX_NUMBER_OF_PASSENGERS, 2},
                                std::pair{features::hash::IS_VEHICLE_SEAT_FREE, 3}}) {
    const auto e = nativedb::Lookup(*db, h);
    ASSERT_TRUE(e.has_value()) << std::hex << h;
    EXPECT_TRUE(nativedb::IsTrusted(*e)) << e->name;
    EXPECT_EQ(e->argc, argc) << e->name;
  }
  for (const features::hash::NativeDbEntry& u : features::hash::kNativeDbUsed) {
    if (u.hash == 0) continue;  // the placeholder row of an empty table
    SCOPED_TRACE(u.name);
    const auto e = nativedb::Lookup(*db, u.hash);
    ASSERT_TRUE(e.has_value()) << "hash not in the NativeDB";
    EXPECT_TRUE(nativedb::IsTrusted(*e)) << "confidence " << e->confidence;
    EXPECT_EQ(e->argc, u.argc);
    EXPECT_EQ(e->name, u.name);
  }
}

TEST(NativeDb, RejectsUntrustedAndExcluded) {
  const std::string text = "{\"NS\": {" + Entry("0x0000000000000001", "guide") + "," +
                           Entry("0x0000000000000002", "inferred-medium") + "," +
                           Entry("0x0000000000000003", "corroborated") + "," +
                           Entry("0x09D5557CAEFDE2C9", "corroborated") + "," +
                           Entry("0x0000000000000005", "verified-deny") + "," +
                           Entry("0x0000000000000006", "verified-high") + "}}";
  const auto db = json::ParseObject(text);
  ASSERT_TRUE(db.has_value());
  const nativedb::DbIndex index = nativedb::BuildIndex(*db);
  auto trusted = [&](uint64_t h) {
    const auto e = nativedb::Lookup(index, h);
    return e && nativedb::IsTrusted(*e);
  };
  EXPECT_FALSE(trusted(1));
  EXPECT_FALSE(trusted(2));
  EXPECT_TRUE(trusted(3));
  EXPECT_FALSE(trusted(0x09D5557CAEFDE2C9));
  EXPECT_FALSE(trusted(5));
  EXPECT_TRUE(trusted(6));
  EXPECT_FALSE(trusted(99));  // absent
}

// A malformed key is skipped, never read as hash 0 (or as the hex prefix it starts with).
TEST(NativeDb, MalformedKeysAreSkipped) {
  const std::string text = "{\"NS\": {" + Entry("0xZZ", "corroborated") + "," + Entry("bogus", "corroborated") + "," +
                           Entry("0x12G4", "corroborated") + "," + Entry("0x", "corroborated") + "," +
                           Entry("0x00000000000000001", "corroborated") + "," + Entry("0x0000000000000007", "corroborated") +
                           "}, \"BAD\": 3}";
  const auto db = json::ParseObject(text);
  ASSERT_TRUE(db.has_value());
  const nativedb::DbIndex index = nativedb::BuildIndex(*db);
  EXPECT_EQ(index.size(), 1u);
  EXPECT_FALSE(nativedb::Lookup(index, 0).has_value());
  EXPECT_FALSE(nativedb::Lookup(index, 0x12).has_value());
  EXPECT_FALSE(nativedb::Lookup(index, 1).has_value());
  ASSERT_TRUE(nativedb::Lookup(index, 7).has_value());
  EXPECT_EQ(nativedb::Lookup(index, 7)->argc, 1);
}

// hashes.h is read as text (LEONIDA_REPO_ROOT): every hash constant of the NativeDB section has a kNativeDbUsed row
// with the same hash and name, every row has a constant, and no row uses a hash Worldsmith names above the section.
TEST(NativeDb, SectionConstantsMatchTableAndAvoidWorldsmithHashes) {
  const auto h = ReadHashesH();
  ASSERT_TRUE(h.has_value()) << "hashes.h or its NativeDB section header not found";
  const std::set<uint64_t> worldsmith = HashLiterals(h->worldsmith);
  ASSERT_GT(worldsmith.size(), 80u);  // the Worldsmith part was found (90 hashes when this test was written)
  ASSERT_TRUE(worldsmith.contains(features::hash::PAUSE_CLOCK));
  const auto constants = HashConstants(h->nativedb);
  std::map<uint64_t, std::string> rows;
  for (const features::hash::NativeDbEntry& u : features::hash::kNativeDbUsed) {
    if (u.hash == 0) continue;  // the placeholder row of an empty table
    EXPECT_TRUE(rows.emplace(u.hash, u.name).second) << "duplicate kNativeDbUsed row " << u.name;
    EXPECT_FALSE(worldsmith.contains(u.hash)) << u.name << ": Worldsmith names this hash; keep Worldsmith's name";
  }
  for (const auto& [name, hash] : constants) {
    SCOPED_TRACE(name);
    ASSERT_NE(hash, 0u) << "not a plain `= 0x...;` hash constant";
    const auto it = rows.find(hash);
    ASSERT_NE(it, rows.end()) << "no kNativeDbUsed row";
    EXPECT_EQ(it->second, name);
  }
  EXPECT_EQ(rows.size(), constants.size()) << "a kNativeDbUsed row has no constant in the NativeDB section";
}

TEST(NativeDb, UsedHashesInRealImageMap) {
  const auto image = leonida::test::GameImagePath();
  if (!image) GTEST_SKIP() << leonida::test::kNoGameImage;
  const auto parsed = RealImageMap();
  ASSERT_TRUE(parsed.has_value()) << "the game image could not be parsed";
  const NativeMap& map = *parsed;
  for (const features::hash::NativeDbEntry& u : features::hash::kNativeDbUsed)
    if (u.hash != 0) EXPECT_TRUE(map.contains(u.hash)) << u.name;
  // Task 4: the Worldsmith-named seat natives added for Next seat.
  for (const uint64_t h : {features::hash::GET_SEAT_PED_IS_USING, features::hash::GET_VEHICLE_MAX_NUMBER_OF_PASSENGERS,
                           features::hash::IS_VEHICLE_SEAT_FREE})
    EXPECT_TRUE(map.contains(h)) << std::hex << h;
  // The live theme's reads (hashes.h), at the handlers whose code was read for their argc.
  EXPECT_EQ(map.contains(features::hash::WEATHER_TYPE_HASH_READ) ? map.at(features::hash::WEATHER_TYPE_HASH_READ) : 0u,
            0x3e86810u);
  EXPECT_EQ(map.contains(features::hash::GET_RAIN_LEVEL) ? map.at(features::hash::GET_RAIN_LEVEL) : 0u, 0x3e87050u);
  // Drift mode: Worldsmith's SET_ENTITY_VELOCITY, and the two inferred natives the user approved (drift_hashes.h).
  EXPECT_TRUE(map.contains(features::hash::SET_ENTITY_VELOCITY));
  for (const features::hash::NativeDbEntry& u : features::hash::kInferredUsed) EXPECT_TRUE(map.contains(u.hash)) << u.name;
  for (const features::hash::NativeDbEntry& u : features::hash::kUnnamedUsed) EXPECT_TRUE(map.contains(u.hash)) << u.name;
}

// Phase 2 (ws2) Task 1: the Self proofs, Stagger-proof, No fall damage and Fast health regen natives, at the map's RVAs.
// Each later ws2 task adds its pairs here.
TEST(NativeDb, Ws2HashesInRealImageMap) {
  if (!leonida::test::GameImagePath()) GTEST_SKIP() << leonida::test::kNoGameImage;
  const auto map = RealImageMap();
  ASSERT_TRUE(map.has_value());
  namespace h = features::hash;
  for (const auto& [hash, rva] : {std::pair<uint64_t, uint32_t>{h::SET_ENTITY_PROOFS, 0x3c14ac0},
                                  {h::SET_RAGDOLL_BLOCKING_FLAGS, 0x4bdb3b0},
                                  {h::CLEAR_RAGDOLL_BLOCKING_FLAGS, 0x4bc8860},
                                  {h::SET_PED_CAN_RAGDOLL_FROM_PLAYER_IMPACT, 0x4bd8330},
                                  {h::SET_PLAYER_DEFENSE_TYPE_MODIFIER, 0x4507db0},
                                  {h::SET_PED_FALL_DAMAGE_SCALE, 0x4bd8cd0},
                                  {h::SET_PLAYER_HEALTH_RECHARGE_MULTIPLIER, 0x4507fd0},
                                  {h::SET_EXPLOSIVE_AMMO, 0x3e90510},
                                  {h::GET_GAMEPLAY_CAM_ROT, 0x3cd1fc0},
                                  {h::SET_ENTITY_COLLISION, 0x3c134d0},
                                  {h::SET_ENTITY_COORDS_NO_OFFSET, 0x3c136d0},
                                  {h::GET_MODEL_DIMENSIONS, 0x3e867b0},
                                  {h::HAS_ENTITY_CRIMES_FOR_FACTION_TYPE, 0x3c1b020},
                                  {h::GET_FACTION_STANDING_FOR_ENTITY, 0x3c0acb0},
                                  {h::GET_WANTED_INCIDENT_FOR_PED, 0x3e88160},
                                  {h::IS_INCIDENT_VALID, 0x3e8bd90},
                                  {h::DELETE_INCIDENT, 0x3e83ab0},
                                  {h::CLEAR_PED_LAW_RECORDS_FOR_FACTION, 0x3c06570},
                                  {h::DISCARD_CRIMES_OF_PED, 0x3e83c20},
                                  {h::CLEAR_PED_CRIMES_FOR_FACTION, 0x3c06460},
                                  {h::GET_LAW_FACTION_OF_PED, 0x3c1ac50},
                                  {h::ABSOLVE_PED_CRIMES, 0x3c040e0},
                                  {h::CLEAR_CRIME_RECORD_FOR_PED, 0x3e82fa0},
                                  {h::CLEAR_PED_LAW_JURISDICTION, 0x3e831f0},
                                  {h::ABSOLVE_PED_RECOGNITION, 0x3c041b0},
                                  {h::ABSOLVE_PED_FROM_WITNESSES, 0x3c04150},
                                  {h::RESET_WANTED_LEVEL_DIFFICULTY, 0x3e8fbd0},
                                  {h::CLEAR_ACTIVE_STUNT_JUMP, 0x3e82ec0},
                                  {h::CANCEL_ALL_POLICE_REPORTS, 0x4bf26c0},
                                  {h::SET_FACTION_STANDING_FOR_ENTITY, 0x3c15210},
                                  {h::GET_VEHICLE_DOOR_LOCK_STATUS, 0x4a86480},
                                  {h::SET_VEHICLE_DOORS_LOCKED, 0x4a92fe0},
                                  {h::SET_VEHICLE_INDICATOR_LIGHTS, 0x4a938a0},
                                  {h::GET_LAST_END_POINT_OF_ROUTE_IN_GPS_SLOT, 0x3c0b660},
                                  {h::HAS_ROUTE_IN_GPS_SLOT, 0x3c0d490},
                                  {h::SET_CONTROL_VALUE_NEXT_FRAME, 0x4bd5e70},
                                  {h::IS_PLAYER_BEING_ARRESTED, 0x3e8bb00},
                                  {h::SUBMIT_SCRIPT_EVENT, 0x4465310},
                                  {h::IS_CUTSCENE_PLAYING, 0x4bf56c0}}) {
    ASSERT_TRUE(map->contains(hash)) << std::hex << hash;
    EXPECT_EQ(map->at(hash), rva) << std::hex << hash;
  }
}

// Spawn Vehicle (docs/spawn-vehicle-map.md section 2): every native the spawn block and the vehicle rows use, at the
// map's RVAs. A NativeDB or image update that moves one is caught here.
TEST(NativeDb, SpawnVehicleHashesInRealImageMap) {
  if (!leonida::test::GameImagePath()) GTEST_SKIP() << leonida::test::kNoGameImage;
  const auto map = RealImageMap();
  ASSERT_TRUE(map.has_value());
  namespace h = features::hash;
  for (const auto& [hash, rva] : {std::pair<uint64_t, uint32_t>{features::task_hash::CREATE_VEHICLE, 0x4a80260},
                                  {h::DELETE_VEHICLE, 0x4a80530},
                                  {h::HAS_MODEL_LOADED, 0x44695e0},
                                  {h::IS_MODEL_A_VEHICLE, 0x4460540},
                                  {h::IS_MODEL_VALID, 0x445f9b0},
                                  {h::REQUEST_MODEL, 0x4461060},
                                  {h::SET_MODEL_AS_NO_LONGER_NEEDED, 0x4460770},
                                  {h::SET_PED_INTO_VEHICLE, 0x4bf8ea0},
                                  {h::SET_ENTITY_AS_MISSION_ENTITY, 0x3c12f00},
                                  {h::DOES_ENTITY_EXIST, 0x3c07510},
                                  {h::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS, 0x3c0bd10},
                                  {h::GET_ENTITY_HEADING, 0x3c09ed0},
                                  {h::SET_VEHICLE_ON_GROUND_PROPERLY, 0x4a94020},
                                  {h::SET_VEHICLE_ENGINE_ON, 0x4a93160},
                                  {h::SET_VEHICLE_FORWARD_SPEED, 0x4a933c0},
                                  {h::GET_ENTITY_MODEL, 0x3c0a460}}) {
    ASSERT_TRUE(map->contains(hash)) << std::hex << hash;
    EXPECT_EQ(map->at(hash), rva) << std::hex << hash;
  }
}

// The free mod shop's Stock and Reset (Ruling R17): the game's own REMOVE_VEHICLE_CUSTOM_ITEM and ADD_VEHICLE_CUSTOM_ITEM
// (= FIT_NITROUS), Worldsmith-named (public.tsv), at the handlers docs/mod-shop-rims-map.md read (each stores its hash).
TEST(NativeDb, ModShopCustomItemHashesInRealImageMap) {
  if (!leonida::test::GameImagePath()) GTEST_SKIP() << leonida::test::kNoGameImage;
  const auto map = RealImageMap();
  ASSERT_TRUE(map.has_value());
  namespace h = features::hash;
  static_assert(h::ADD_VEHICLE_CUSTOM_ITEM == h::FIT_NITROUS);
  for (const auto& [hash, rva] : {std::pair<uint64_t, uint32_t>{h::REMOVE_VEHICLE_CUSTOM_ITEM, 0x4a8cf40},
                                  {h::ADD_VEHICLE_CUSTOM_ITEM, 0x4a7e390}}) {
    ASSERT_TRUE(map->contains(hash)) << std::hex << hash;
    EXPECT_EQ(map->at(hash), rva) << std::hex << hash;
  }
}

// SET_PED_FALL_DAMAGE_SCALE is the one phase-2 hash whose NativeDB name differs from Worldsmith's (map 1.2).
// A NativeDB update that changes the entry is caught here.
TEST(NativeDb, Ws2FallDamageScaleEntryIsTheKnownConflict) {
  const nativedb::DbIndex* db = RealDb();
  if (!db) GTEST_SKIP() << "NativeDB not present: " << nativedb::DefaultDbPath();
  const auto e = nativedb::Lookup(*db, features::hash::SET_PED_FALL_DAMAGE_SCALE);
  ASSERT_TRUE(e.has_value());
  EXPECT_EQ(e->name, "SET_PED_EMISSIVE_SCALE");
  EXPECT_EQ(e->confidence, "inferred-medium");
  EXPECT_EQ(e->argc, 3);
}

// Drift mode (docs/drift-mode-map.md): the only untrusted entries any feature uses are the two the user approved on
// 2026-12-11, each still "inferred-high" with this argc and name. A NativeDB update that changes either is caught here.
TEST(NativeDb, InferredEntriesAreExactlyTheApprovedOnes) {
  const nativedb::DbIndex* db = RealDb();
  if (!db) GTEST_SKIP() << "NativeDB not present: " << nativedb::DefaultDbPath();
  ASSERT_EQ(std::size(features::hash::kInferredUsed), 2u);
  EXPECT_EQ(features::hash::kInferredUsed[0].hash, 0x080B82B65DBB2DCFull);
  EXPECT_EQ(features::hash::kInferredUsed[1].hash, 0x94C74948338D2A83ull);
  for (const features::hash::NativeDbEntry& u : features::hash::kInferredUsed) {
    SCOPED_TRACE(u.name);
    const auto e = nativedb::Lookup(*db, u.hash);
    ASSERT_TRUE(e.has_value());
    EXPECT_EQ(e->confidence, "inferred-high");
    EXPECT_FALSE(nativedb::IsTrusted(*e));  // so it can never slip into kNativeDbUsed unnoticed
    EXPECT_EQ(e->argc, u.argc);
    EXPECT_EQ(e->name, u.name);
  }
}

// Drift mode's Checks page: the two unnamed entries the user approved for testing on 2026-12-11, still unnamed in
// the NativeDB with this argc. If a NativeDB update names them, this fails so the name (and trust) can be reviewed.
TEST(NativeDb, UnnamedEntriesAreExactlyTheApprovedOnes) {
  const nativedb::DbIndex* db = RealDb();
  if (!db) GTEST_SKIP() << "NativeDB not present: " << nativedb::DefaultDbPath();
  ASSERT_EQ(std::size(features::hash::kUnnamedUsed), 2u);
  EXPECT_EQ(features::hash::kUnnamedUsed[0].hash, 0x119635536CC86D8Eull);
  EXPECT_EQ(features::hash::kUnnamedUsed[1].hash, 0x67096786675FFCB9ull);
  for (const features::hash::NativeDbEntry& u : features::hash::kUnnamedUsed) {
    SCOPED_TRACE(u.name);
    const auto e = nativedb::Lookup(*db, u.hash);
    ASSERT_TRUE(e.has_value());
    EXPECT_EQ(e->confidence, "unnamed");
    EXPECT_FALSE(nativedb::IsTrusted(*e));
    EXPECT_EQ(e->argc, u.argc);
    EXPECT_EQ(e->name, u.name);
  }
}
