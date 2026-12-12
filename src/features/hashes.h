// SPDX-License-Identifier: GPL-3.0-or-later
// Native hashes used by the features, all named in Worldsmith (worldsmith by worldsmithh,
// GPL-3.0-or-later; reference/worldsmith-src/core/src, file in brackets) for this exact Xbox build,
// called with Worldsmith's argument order. Each is present in the Task 2 Xbox native map; the argc
// there (in brackets after the file) matches the slots passed (an entity handle is 2 slots).
#pragma once
#include <cstddef>
#include <cstdint>

namespace leonida::features::hash {

inline constexpr uint64_t SET_ENTITY_INVINCIBLE = 0x3BD903475A3C78C9;        // (ped, on) [player.rs; 3]
inline constexpr uint64_t SET_ENTITY_HEALTH = 0x742054EA53D89812;            // (ped, hp, 0, 0, 1, 1) [player.rs; 7]
inline constexpr uint64_t GET_PED_MAX_HEALTH = 0x17CDB10CB8FF5BE9;           // (ped) -> u32 [player.rs]
inline constexpr uint64_t GET_ENTITY_HEALTH = 0x158C3F087DC97878;            // (ped) -> u32 [people.rs; 2]
inline constexpr uint64_t SET_ARMOUR_PROFILE = 0x3A50383585BB93AA;           // (ped, joaat profile) [character.rs; 3]
inline constexpr uint64_t ARMOUR_ZONE_MAX = 0x9B2B5774602469A3;              // (ped, zone) -> float [character.rs; 3]
inline constexpr uint64_t SET_ARMOUR_ZONE_HEALTH = 0xC3357AF4A6E5DEC9;       // (ped, float, zone) [character.rs; 4]
inline constexpr uint64_t SET_PED_CAN_RAGDOLL = 0xA95AB1D54ED7C88F;          // (ped, can) [toggles.rs; 3]
inline constexpr uint64_t SET_PED_CONFIG_FLAG = 0x40BE3B9CE6EC01B3;          // (ped, flag, on) [player.rs; 4]
inline constexpr uint64_t SET_SPECIAL_ABILITY_METER = 0x74C5D2DAF356C98E;    // (ped, 0, 1.0f) [toggles.rs; 4]
inline constexpr uint64_t SET_TIME_SCALE = 0xAF7AB7A9697D509F;               // (float) [toggles.rs; 1]
inline constexpr uint64_t FREEZE_ENTITY_POSITION = 0x294E68AB82610485;       // (ent, on) [people.rs; 3]
inline constexpr uint64_t SET_EVERYONE_IGNORE_PLAYER = 0x76DA47ADCB9CF589;   // (ped, on) [toggles.rs; 3]
inline constexpr uint64_t SET_ENTITY_ALPHA = 0xE2618458F20896D4;             // (ped, alpha, 0) [toggles.rs; 4]
inline constexpr uint64_t RESET_ENTITY_ALPHA = 0xB88626548BB4610B;           // (ped) [toggles.rs; 2]
inline constexpr uint64_t SET_PED_INFINITE_AMMO_CLIP = 0x494358BE0455E1F9;   // (ped, on) [player.rs; 3]
inline constexpr uint64_t SET_PED_INFINITE_AMMO_ALL_WEAPONS = 0xB97496400434A90C;  // (ped, on) [player.rs; 3]
// Task 8b: Weapon Menu.
inline constexpr uint64_t GET_PLAYER_INDEX = 0x26A8372BB81C7A4F;             // () -> player [toggles.rs; 0]
inline constexpr uint64_t SET_FIRE_AMMO = 0x080FFE81EDA3499E;                // (player, on) [toggles.rs; 2]
inline constexpr uint64_t HAS_PED_GOT_WEAPON = 0x770BD74372134FD0;           // (ped, w, 0xffffffff, 0) -> bool [people.rs; 5]
inline constexpr uint64_t GET_PED_AMMO_TYPE_FROM_WEAPON = 0xCD94608B80152C74;  // (ped, w) -> u32 [people.rs; 3]
inline constexpr uint64_t GET_MAX_AMMO = 0x85DF36CC23E9EDD3;                 // (ped, &max, w) [people.rs; 4]
inline constexpr uint64_t SET_PED_AMMO_BY_TYPE = 0xEE189281A02E1E0F;         // (ped, type, n, 0x4EB1D11A) [people.rs; 5]
inline constexpr uint32_t kAmmoByTypeTag = 0x4EB1D11A;                       // people.rs give_weapons, verbatim
// Task 8s: Give all weapons (people.rs give_weapons / equip).
inline constexpr uint64_t SET_CURRENT_PED_WEAPON = 0xAB6883F352096D4D;       // (ped, w, 1, 0, 0, 0, 4) [people.rs:35, 690; 8]

// Task 8c: Vehicle Menu.
inline constexpr uint64_t GET_VEHICLE_PED_IS_USING = 0xE5D157829F6B52FE;    // (ped, 0) -> car [car.rs, toggles.rs; 3]
inline constexpr uint64_t DOES_ENTITY_EXIST = 0xD1F0E9882BD42914;           // (ent) -> bool [people.rs; 2]
inline constexpr uint64_t GET_ENTITY_MODEL = 0x6DEF2C9A2589560C;            // (ent) -> the 64-bit model key [toggles.rs, body.rs; 2]
inline constexpr uint64_t SET_VEHICLE_FIXED = 0x562E51A9867EED7D;           // (car) [player.rs fix_car; 2]
inline constexpr uint64_t SET_VEHICLE_DIRT_LEVEL = 0x116EA2F58A73CB9F;      // (car, float) [player.rs, toggles.rs; 3]
inline constexpr uint64_t SET_VEHICLE_MUD_LEVEL = 0x9B34CD75B2EA1B68;       // (car, float) [toggles.rs; 3]
inline constexpr uint64_t SET_INTERIOR_DIRT_LEVEL = 0x5575CDEB38C8B5A0;     // (car, float) [toggles.rs; 3]
inline constexpr uint64_t SET_VEHICLE_WET_LEVEL = 0x9042E078A5544F60;       // (car, float) [toggles.rs; 3]
inline constexpr uint64_t RESET_ALL_VEHICLE_DIRT = 0x64F3F1110638A77E;      // (car) [toggles.rs; 2]
inline constexpr uint64_t REMOVE_DECALS_FROM_VEHICLE = 0x28D1EA2EEAD34512;  // (car) [toggles.rs; 2]
inline constexpr uint64_t SET_PETROL_LEVEL_FRACTION = 0x27AF2B2CB362AC7B;   // (car, float) [toggles.rs; 3]
inline constexpr uint64_t GET_ENTITY_ROTATION = 0x3CD34B701F635079;         // (ent, 2) -> vector [toggles.rs; 3]
inline constexpr uint64_t SET_ENTITY_ROTATION = 0x0121BBE16337CEB2;         // (ent, vector, 2, 1) [toggles.rs; 6]
inline constexpr uint64_t SET_VEHICLE_ON_GROUND_PROPERLY = 0xFE1F80AD8D9CCCDA;  // (car, 0, 0, 0) [toggles.rs; 5]
inline constexpr uint64_t SET_VEHICLE_STRONG = 0x36077FC254CEAAEA;          // (car, on) [toggles.rs; 3]
inline constexpr uint64_t SET_VEHICLE_TYRES_CAN_BURST = 0xCAEF901A142F5B16;  // (car, can) [toggles.rs; 3]
inline constexpr uint64_t HAS_NITROUS = 0xCAC43A3DF62352DD;                 // (car) -> bool [toggles.rs; 2]
inline constexpr uint64_t FIT_NITROUS = 0xF8D9720AB9633C40;                 // (car, kit) [toggles.rs; 3]
inline constexpr uint64_t SET_NITROUS_LEVEL = 0xF8608BD96BB7A1E7;           // (car, float) [toggles.rs; 3]
inline constexpr uint32_t kNitrousKit = 0x587B20F4;                         // toggles.rs NITROUS_KIT, verbatim
// The game's own shop natives (docs/mod-shop-rims-map.md Q2), both (car, u32 item hash), no result, named by Worldsmith's
// core/data/1.0.2.1/public.tsv (worldsmith by worldsmithh; custom.rs `put`); the NativeDB has both unnamed. The free mod
// shop's Stock and Reset take a part off with REMOVE (mod_shop_win.cpp). ADD is FIT_NITROUS above (toggles.rs's name).
inline constexpr uint64_t ADD_VEHICLE_CUSTOM_ITEM = FIT_NITROUS;            // (car, item) [public.tsv, custom.rs; 3]
// Its handler 0x04A8CF40 stores this hash on its error path (confirmed in the disassembly, docs/mod-shop-rims-map.md).
inline constexpr uint64_t REMOVE_VEHICLE_CUSTOM_ITEM = 0xBAF45734DD937C4E;  // (car, item) [public.tsv, custom.rs; 3]
inline constexpr uint64_t SET_VEHICLE_FORWARD_SPEED = 0x60ED09180606D50B;   // (car, float, 0) [toggles.rs; 4]
inline constexpr uint64_t SET_VEHICLE_ENGINE_ON = 0x3465D18749B305EB;       // (car, on, 1, !on) [car.rs; 5]
inline constexpr uint64_t SET_VEHICLE_LIGHTS = 0x6AD351829D60F5F1;          // (car, 0 game / 1 off / 2 on) [car.rs; 3]
inline constexpr uint64_t SET_VEHICLE_DOOR_OPEN = 0x5B98DBEDAAF31C6D;       // (car, door, 0, 0) [car.rs; 5]
inline constexpr uint64_t SET_VEHICLE_DOORS_SHUT = 0xA4EE0DA55B00329B;      // (car, 0) [car.rs; 3]
inline constexpr uint64_t ADD_EXPLOSION = 0x6256DACF8290A709;               // (vector, type, float, 1, 0, float) [world.rs; 7]
inline constexpr uint32_t kExplosionType = 55;                              // world.rs NUKE_TYPE, verbatim
inline constexpr float kExplosionScale = 10.0f;                             // world.rs NUKE_SCALE, verbatim

// Task 8d: Object Spooner (people.rs valid_ped :182-184, delete :598-605).
inline constexpr uint64_t IS_MODEL_VALID = 0xF848F103C6D37271;               // (model) -> bool [people.rs:15; 1]
inline constexpr uint64_t IS_MODEL_A_PED = 0x292E82253C0F6216;               // (model) -> bool [people.rs:19; 1]
inline constexpr uint64_t SET_ENTITY_AS_MISSION_ENTITY = 0xF7D1A79123E63D77;  // (ped, 1, 1) [people.rs:26; 4]
inline constexpr uint64_t DELETE_PED = 0x066C9A3A33F10EBF;                   // (&ped) [people.rs:25; 1]

// Task 8e: World Menu (time, weather, densities).
inline constexpr uint64_t SET_CLOCK_TIME = 0x04D21127C5AD3A60;               // (h, m, s, 0) [player.rs:18, :104; 4]
inline constexpr uint64_t PAUSE_CLOCK = 0x6D40C881B2E5A6F3;                  // (on, 0) [toggles.rs:173, :439, :656; 2]
inline constexpr uint64_t SET_WEATHER_TYPE = 0x01F6A4A5A6E8B0E5;             // (hash, 1, 1, 0, 0.0f, 0, 1) [toggles.rs:182, :318; 7]
inline constexpr uint64_t SET_WEATHER_TYPE_FROZEN = 0x247EEB5028B53208;      // (on) [toggles.rs:183, :314, :319; 1]
inline constexpr uint64_t CLEAR_WEATHER_TYPE_PERSIST = 0xECE1B51627A201A3;   // () [toggles.rs:184, :315; 0]
inline constexpr uint64_t CLEAR_OVERRIDE_WEATHER = 0x9001C33C7F5C670E;       // () [toggles.rs:185, :316; 0]
// toggles.rs:151-152 PED_DENSITY / TRAFFIC_DENSITY: three per-frame multipliers each, (float) [1 each].
inline constexpr uint64_t PED_DENSITY[3] = {0x20E10293D13ADD21, 0x1DF591DA54F2AAC0, 0x5E3FC76785AA9EBC};
inline constexpr uint64_t TRAFFIC_DENSITY[3] = {0x03D84ECC9F9C8B14, 0x6F1E15F3E06E2BBB, 0x48E24B3273B0167D};
inline constexpr uint64_t SET_RANDOM_TRAINS = 0x817D5675EEA93911;            // (on) [toggles.rs:153, :409, :635; 1]

// Task 8e: Teleport Menu.
inline constexpr uint64_t SET_ENTITY_COORDS = 0xF9F5FD94F97BC258;            // (ent, vector, 0, 1, 1, 0, -1.0f) [scriptthread.rs:22, spawn.rs:547; 9]
inline constexpr uint64_t GET_GROUND_Z_AND_NORMAL = 0x9CE61954D5D63565;      // (vector, &z, &n) -> bool [toggles.rs:811, spawn.rs:941; 4]
inline constexpr uint64_t IS_WAYPOINT_ACTIVE = 0x3954A11BDFD4E440;           // () -> bool [scriptthread.rs:12, spawn.rs:913; 0]
inline constexpr uint64_t GET_WAYPOINT_COORDS = 0x3C0878C4D64CF2F8;          // () -> vector [scriptthread.rs:13, spawn.rs:916; 0]
inline constexpr uint64_t GET_ENTITY_HEADING = 0x91D0AAF83DCF226A;           // (ent) -> float [positions.rs:8, :65; 2, see below]
inline constexpr uint64_t SET_ENTITY_HEADING = 0xBA3B9AE430D463F9;           // (ent, float) [positions.rs:9, :57; 3]
inline constexpr uint64_t GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS = 0x4F1ED7B7E7660CD7;  // (ent, vector) -> vector [toggles.rs:733, swap.rs:23; 4]
// PAUSE_CLOCK: Worldsmith passes (on, 0) (toggles.rs [1, 0] / [0, 0]); the NativeDB argc is 2, so both slots
// are passed (the second is unused by the handler, which reads only [args+0], image+0x3cd53e1).
// GET_ENTITY_HEADING: the map's argc 1 is an undercount of its estimator; the handler reads [args+0]
// and [args+8] (image+0x3c09eed / +0x3c09ef0), the 16-byte handle Worldsmith passes.

inline constexpr uint64_t CLEAR_PLAYER_WANTED_LEVEL = 0x6D738559B1B46693;    // (ped) [wanted.rs]
inline constexpr uint64_t GET_PLAYER_WANTED_LEVEL = 0xF6740262543ACD06;      // (ped) -> i32 [wanted.rs]
inline constexpr uint64_t SET_WANTED_LEVEL_FOR_PED = 0x88C97E5E37D82C5F;     // (ped, n) [wanted.rs; 3]
// IS_PED_DEAD_OR_DYING: the map shows argc 2; Worldsmith passes (ped, 1), three slots, everywhere it
// calls it (swap.rs:93, people.rs:348, :652, :988, mission.rs:67, esp.rs:205). Worldsmith's three slots
// are passed: a slot past what the handler reads is not read.
// GET_PLAYER_WANTED_LEVEL / CLEAR_PLAYER_WANTED_LEVEL: the map shows argc 1 for both, an undercount of
// its estimator (as for GET_ENTITY_HEADING): Worldsmith passes the 16-byte handle (wanted.rs entity_cmd).

// Task 8f1: Wanted Level Menu (wanted.rs set_never :80-86, tick :88-92; toggles.rs WANTED :423-426, :640-643).
inline constexpr uint64_t SET_MAX_WANTED_LEVEL = 0x11DC91E6D75B42D3;         // (n) [wanted.rs:13, :70; 1]
inline constexpr uint64_t ABSOLVE_PED_BY_FACTION = 0xF617195306751EC8;       // (ped, joaat "law", on) [toggles.rs:158, :361, :424; 4]
inline constexpr uint64_t SET_WANTED_ACTION_INHIBITED = 0xC6E004E4798B2EC7;  // (ped, on) [toggles.rs:159, :425; 3]
inline constexpr int32_t kMaxWantedLevel = 6;                                // wanted.rs:8 MAX_LEVEL

// Task 8f1: Player Model Menu, the swap (swap.rs busy :33-45, become_ped :51-59, play_as :109-141,
// back_to_me :147-177) and outfits (outfit.rs put_on :107-116, wear_hash :246-248).
inline constexpr uint64_t CHANGE_PLAYER_TO_PED = 0x0AB768C90340657C;         // (player, ped, 0, 0, 0) [swap.rs:8, :57; 6]
inline constexpr uint64_t IS_PLAYER_SWITCH_IN_PROGRESS = 0xAD6886E212DF34E0;  // () -> bool [swap.rs:14, :34; 0]
inline constexpr uint64_t CHARACTER_IS_SWITCHING = 0xDDDB538E4C474272;       // () -> bool [swap.rs:15, :34; 0]
inline constexpr uint64_t IS_CUTSCENE_PLAYING = 0x5729033625EDA6F2;          // () -> bool [swap.rs:16, :36; 0]
inline constexpr uint64_t IS_SCREEN_FADED_OUT = 0x20D007B80AB8D37F;          // () -> bool [swap.rs:17, :36; 0]
inline constexpr uint64_t HAS_ROUTE_IN_GPS_SLOT = 0xA62271C0366ECBA9;        // (slot) -> bool [swap.rs:18, :38; 1]
inline constexpr uint64_t kMissionGpsSlots[] = {1, 2, 3};                    // spawn.rs:922 MISSION_GPS_SLOTS
inline constexpr uint64_t GET_EQUIPPED_OUTFIT_FOR_PED = 0xC876053467457493;  // (ped) -> u32 [outfit.rs:17, :243; 2]
inline constexpr uint64_t APPLY_INVENTORY_ITEM_TO_PED = 0x33E80177B03DA5B6;  // (ped, outfit, 0) -> bool [character.rs:248, outfit.rs:111; 5]
inline constexpr uint64_t IS_PED_DEAD_OR_DYING = 0x7736AFC7CCE82124;         // (ped, 1) -> bool [swap.rs:21, people.rs:348; 2, see below]
inline constexpr uint64_t RELEASE_OUTFIT = 0x73D9CF64D8561193;               // (outfit) [character.rs:249, outfit.rs:112; 2]

// Vehicle Menu > Extras > Auto-drive to waypoint (car.rs:107-131 autopilot).
inline constexpr uint64_t TASK_VEHICLE_DRIVE_TO_DESTINATION = 0xEBCABA7C80DBE5F2;  // (ped, car, vector, 30.0f, style, 1, 4.0f, 5.0f, 0, 0) [car.rs:107, :125; 13]
inline constexpr uint64_t CLEAR_PED_TASKS = 0xE9500D321E10C3ED;  // (ped, 1, 0) [car.rs:108, :115; 3, see below]
inline constexpr float kAutopilotSpeed = 30.0f;                  // car.rs:109 AUTOPILOT_SPEED
inline constexpr uint32_t kAutopilotStyle = 0x00104017;          // car.rs:110 AUTOPILOT_STYLE
// CLEAR_PED_TASKS: the map shows argc 3; Worldsmith passes (ped, 1, 0), four slots, at every call site
// (car.rs:115, people.rs:361, :772, :779, :981, world.rs:169). Project rule (docs/worldsmith-architecture.md
// section 4): more slots than the map's argc are passed when they are exactly Worldsmith's call shape.

// Task 8f2: Bodyguard Menu (people.rs guard() :277-312 named calls only, combat_tick :343-388, attack
// :497-501; world.rs kill_near :47).
inline constexpr uint64_t SET_PED_COMBAT_INFO = 0x65906998C42CE8FF;          // (ped, joaat) [people.rs:733, :288; 3]
inline constexpr uint64_t SET_PED_RELATIONSHIP_GROUP_HASH = 0x7D62226D37F58B53;  // (ped, joaat) [people.rs:731, :292; 3]
inline constexpr uint64_t SET_PED_COMBAT_ATTRIBUTES = 0xF86A1FE660886B8C;    // (ped, attr, on) [people.rs:314, :294; 4]
inline constexpr uint64_t SET_BLOCKING_OF_NON_TEMPORARY_EVENTS = 0x9268240B607556B2;  // (ped, on) [people.rs:730, :297; 3]
inline constexpr uint64_t SET_RELATIONSHIP_BETWEEN_GROUPS = 0xC8A5C85240DA1476;  // (rel, joaat, joaat) [people.rs:27, :309; 3]
inline constexpr uint64_t GET_ENTITY_PLAYER_IS_FREE_AIMING_AT = 0xF47CF152597E83EE;  // (player, &ent) -> bool [people.rs:319, :368; 2]
inline constexpr uint64_t GET_PLAYER_TARGET_ENTITY = 0x6637598F5199C222;     // (player, &ent) -> bool [people.rs:318, :372; 2]
inline constexpr uint64_t GET_MELEE_TARGET_FOR_PED = 0xED6802C6E75C1611;     // (ped) -> ent [people.rs:320, :373; 1, see below]
inline constexpr uint64_t IS_PED_SHOOTING = 0x32F80E5ECB9E97D7;              // (ped) -> bool [people.rs:321, :375; 1, see below]
inline constexpr uint64_t HAS_ENTITY_BEEN_DAMAGED_BY_ENTITY = 0xEEBC537984918413;  // (ent, by, 1, 1) -> bool [people.rs:322, :375; 6]
inline constexpr uint64_t IS_ENTITY_A_PED = 0xD225B15A307E896E;              // (ent) -> bool [people.rs:323, :374; 2]
inline constexpr uint64_t REGISTER_TARGET = 0x05CB045DD0DA2651;              // (ped, target, 1) [people.rs:857, :498; 5]
inline constexpr uint64_t TASK_COMBAT_PED = 0xF8453B7B0E991B7B;              // (ped, target, 0, 0, -1u32, 0) [people.rs:734, :499; 8]
inline constexpr uint32_t kCombatTimeAny = 0xffffffff;                        // people.rs:499 0xffff_ffff, verbatim
inline constexpr int32_t kRelHate = 5;                                        // people.rs:309 SET_RELATIONSHIP_BETWEEN_GROUPS 5
// GET_MELEE_TARGET_FOR_PED / IS_PED_SHOOTING: the map shows argc 1; Worldsmith passes the 16-byte handle
// (`&me`, two slots) at people.rs:373 / :375 (toggles.rs:961 too). Same estimator undercount as
// GET_PLAYER_WANTED_LEVEL; Worldsmith's two slots are passed (the trailing-slot rule above).

inline constexpr uint32_t kInfiniteStaminaFlag = 540;  // player.rs INFINITE_STAMINA_FLAG

// Task 4 (NativeDB rows): Vehicle Menu > Extras > Next seat, with Worldsmith's seat natives and seat numbers
// (people.rs escort :1022-1023, :1056, :1076). Their NativeDB argc (corroborated) equals Worldsmith's slots.
inline constexpr uint64_t GET_SEAT_PED_IS_USING = 0xDDD5FF1AB18934A8;   // (ped) -> i32, -1 = driver [people.rs:919, :1076; 2]
inline constexpr uint64_t GET_VEHICLE_MAX_NUMBER_OF_PASSENGERS = 0xEA19D1F9563AA0E3;  // (car) -> i32 [people.rs:920, :1022; 2]
inline constexpr uint64_t IS_VEHICLE_SEAT_FREE = 0x355B131B1FAD3E4E;    // (car, seat) -> bool [people.rs:918, :1023; 3]
inline constexpr uint32_t kDriverSeat = 0xffffffff;                      // people.rs:926 DRIVER, verbatim (seat -1)

// Yoobe Menu's live theme (docs/superpowers/specs/2026-12-11-yoobe-look-design.md Part 3; features/mood_read.h):
// read-only, about 4 times a second while the menu is shown. Both are in the native map (tests/nativedb_test.cpp
// UsedHashesInRealImageMap checks the handler RVAs). argc 0, from their code: neither handler reads an argument slot
// (image+0x3e86810 writes the weather call's int, sign-extended, to the return; image+0x3e87050 writes a float).
// - 0x09D5557CAEFDE2C9: Worldsmith's weather read on this build (toggles.rs:321), which Worldsmith names
//   GET_PREV_WEATHER_TYPE_HASH and NativeDB names GET_NEXT_WEATHER_TYPE_HASH_NAME (the one name conflict,
//   docs/leonida-features.md Part F). It is kept out of the NativeDB rows and used only as "the weather the game is
//   in or heading to": a weather class for the menu's colours, nothing the game acts on. Disclosed in the README.
// - GET_RAIN_LEVEL: the design records Worldsmith and NativeDB agreeing on the name; a float, 0..1. The NativeDB
//   confidence was not re-checked in this tree (reference/ is not part of it), so it is not a kNativeDbUsed row.
// The player's "in a car" read reuses GET_VEHICLE_PED_IS_USING above (Worldsmith's own test, r[0] != 0) in place of
// IS_PED_IN_ANY_VEHICLE, which no source in this tree names.
inline constexpr uint64_t WEATHER_TYPE_HASH_READ = 0x09D5557CAEFDE2C9;  // () -> u32 name hash [toggles.rs:321; 0, see above]
inline constexpr uint64_t GET_RAIN_LEVEL = 0x3ECFDDB46CE4A0B3;          // () -> float [design Part 3; 0, see above]
// Vehicle Menu > Drift (docs/drift-mode-map.md): the speed kept through a slide is a velocity nudge, Worldsmith's
// SET_ENTITY_VELOCITY call shape (toggles.rs:964, :987, the vector packed as scriptthread.rs v3).
inline constexpr uint64_t SET_ENTITY_VELOCITY = 0x91692E90E3664484;         // (ent, vector) [toggles.rs:964, :987; 4]

// Phase 2 (ws2): Self > Health & body > the damage proofs, Stagger-proof, No fall damage, Fast health regen.
// from worldsmith by worldsmithh (toggles.rs). The slots equal the argc of the real image's map for each.
inline constexpr uint64_t SET_ENTITY_PROOFS = 0x9076F4470511F663;                     // (ped, mask, 0) [toggles.rs:700; 4]
inline constexpr uint64_t SET_RAGDOLL_BLOCKING_FLAGS = 0x988D727BD996A138;            // (ped, flags) [toggles.rs:758; 3]
inline constexpr uint64_t CLEAR_RAGDOLL_BLOCKING_FLAGS = 0x302FF5B42792EFE0;          // (ped, flags) [toggles.rs:1145; 3]
inline constexpr uint64_t SET_PED_CAN_RAGDOLL_FROM_PLAYER_IMPACT = 0x16F545DA2066C11A;  // (ped, on) [toggles.rs:759; 3]
inline constexpr uint64_t SET_PLAYER_DEFENSE_TYPE_MODIFIER = 0x1AC032FA6C0B6635;      // (player, type, f) [toggles.rs:673; 3]
// NativeDB names this hash SET_PED_EMISSIVE_SCALE (inferred-medium, argc 3); Worldsmith's name is kept (map 1.2).
inline constexpr uint64_t SET_PED_FALL_DAMAGE_SCALE = 0x904A2993EA9F3327;             // (ped, f) [toggles.rs:674; 3]
inline constexpr uint64_t SET_PLAYER_HEALTH_RECHARGE_MULTIPLIER = 0x14308F2177663DBB; // (player, f) [toggles.rs:754; 2]
inline constexpr uint64_t kProofBullet = 1, kProofFire = 2, kProofExplosion = 4;      // toggles.rs:231-233
inline constexpr uint64_t kAllRagdollBlocks = 0x2F7F7;                                // toggles.rs:303
inline constexpr uint64_t kFallDamageType = 10;                                       // toggles.rs:307
inline constexpr float kFallScaleDefault = 15.0f, kRegenMult = 8.0f;                  // toggles.rs:308, :310
inline constexpr uint32_t kWsSlowTickMs = 1000;                                       // toggles.rs:482-489 slow_due
inline constexpr uint64_t SET_EXPLOSIVE_AMMO = 0xFC2FB742A0E6A6F3;                    // (player, on) [toggles.rs:740; 2]
// Vehicle Menu > Lock doors, Extras > Indicators (menu.rs, car.rs). from worldsmith by worldsmithh.
inline constexpr uint64_t GET_VEHICLE_DOOR_LOCK_STATUS = 0xB0DB962C379802EB;  // (car) -> u32 [menu.rs:1455; 2]
inline constexpr uint64_t SET_VEHICLE_DOORS_LOCKED = 0xF8A2AA2669087595;      // (car, 1 | 2) [menu.rs:1456 DOORS_LOCKED; 3]
inline constexpr uint64_t SET_VEHICLE_INDICATOR_LIGHTS = 0x1561A233A564614A;  // (car, side, on) [car.rs:79; 4]
// Self > Movement > No clip (toggles.rs fly / land). Angles are radians on this build (map 1.2).
inline constexpr uint64_t GET_GAMEPLAY_CAM_ROT = 0xA7D6A859FDAD2D4A;          // (2) -> vector [toggles.rs:1311; 1]
inline constexpr uint64_t SET_ENTITY_COLLISION = 0xF6BAC47309907DF6;          // (e, on, 0, 0) [toggles.rs:1295; 5]
inline constexpr uint64_t SET_ENTITY_COORDS_NO_OFFSET = 0x53E25C7ADC65CCAE;   // (e, vec, 0, 1, 1, -1.0f) [toggles.rs:1327; 8]
inline constexpr uint64_t GET_MODEL_DIMENSIONS = 0x2FAB58182347222A;          // (model, &lo, &hi) [toggles.rs dims; 3]
// Wanted Level Menu > Clear wanted level (clear heat), Suspect stars, Lock suspect stars (wanted.rs clear_all, crime
// tier; toggles.rs CRIME). Worldsmith names these with a leading underscore (a reserved C++ name), dropped here.
// from worldsmith by worldsmithh (wanted.rs).
inline constexpr uint64_t kLawFaction = 0x11CA4541;  // joaat("law") [wanted.rs:120]
inline constexpr uint64_t HAS_ENTITY_CRIMES_FOR_FACTION_TYPE = 0x15FA506FF1BA23FF;  // (ped, cat, 0, 0, 1) -> low byte [wanted.rs:123; 6]
inline constexpr uint64_t GET_FACTION_STANDING_FOR_ENTITY = 0x1DF6322485C715F2;     // (ped, LAW, ped, 1) -> u32 [wanted.rs:124, :178; 6]
inline constexpr uint64_t GET_WANTED_INCIDENT_FOR_PED = 0xC6083B9EAAA46238;         // (ped, 0, 0) -> i32, -1 none [wanted.rs:136; 4]
inline constexpr uint64_t IS_INCIDENT_VALID = 0x2BEDDB95C60D4E45;                   // (id, 0) [wanted.rs:138; 2]
inline constexpr uint64_t DELETE_INCIDENT = 0x9551F511A302F0F2;                     // (id) [wanted.rs:141; 1]
inline constexpr uint64_t CLEAR_PED_LAW_RECORDS_FOR_FACTION = 0xA69A47FF7FACE4E7;   // (ped, LAW, 0, 1) [wanted.rs:145; 5]
inline constexpr uint64_t DISCARD_CRIMES_OF_PED = 0x26C0FED09E467C98;               // (ped) [wanted.rs:146; 2]
inline constexpr uint64_t CLEAR_PED_CRIMES_FOR_FACTION = 0xD2E370F78B14A944;        // (ent, faction, 0, 0) [wanted.rs:147, :149, :158, :184; 5]
inline constexpr uint64_t GET_LAW_FACTION_OF_PED = 0x9AB9EA8A6F0865EC;              // (0, 0) -> u32 [wanted.rs:148; 2]
inline constexpr uint64_t ABSOLVE_PED_CRIMES = 0x86C2F731EA528E4D;                  // (ent, c, 0, 0), c = 0..4 [wanted.rs:154; 5]
inline constexpr uint64_t CLEAR_CRIME_RECORD_FOR_PED = 0xDE5E897C76041647;          // (ped, 1 / 0) [wanted.rs:160-161; 3]
inline constexpr uint64_t CLEAR_PED_LAW_JURISDICTION = 0x0E31A388B1913533;          // (ped, LAW) [wanted.rs:162; 3]
inline constexpr uint64_t ABSOLVE_PED_RECOGNITION = 0x765EEACC6CBCDD50;             // (ped, LAW, ped) [wanted.rs:163; 5]
inline constexpr uint64_t ABSOLVE_PED_FROM_WITNESSES = 0x18C604751D80CE34;          // (ped, 0, 0) [wanted.rs:164; 4]
inline constexpr uint64_t RESET_WANTED_LEVEL_DIFFICULTY = 0x7174F351F9D2EB0E;       // (ped) [wanted.rs:165; 2]
inline constexpr uint64_t CLEAR_ACTIVE_STUNT_JUMP = 0xF5035A70634ED585;             // () [wanted.rs:166; 0]
inline constexpr uint64_t CANCEL_ALL_POLICE_REPORTS = 0x898F4E904B06F050;           // () [wanted.rs:167; 0]
inline constexpr uint64_t SET_FACTION_STANDING_FOR_ENTITY = 0xBB220F6518A9D70E;     // (ped, LAW, ped, tier, 1, 1, -1.0f, 0) [wanted.rs:186; 10]

// Teleport Menu > Teleport to objective (spawn.rs route_end). The reader is `_GET_LAST_END_POINT_OF_ROUTE_IN_GPS_SLOT`
// in Worldsmith (leading underscore dropped). from worldsmith by worldsmithh (spawn.rs).
inline constexpr uint64_t GET_LAST_END_POINT_OF_ROUTE_IN_GPS_SLOT = 0x249A764B1F4692DB;  // (slot, &dist, &at[4], &dir[4], 1) [spawn.rs:944; 5]
inline constexpr float kRouteEndDistIn = -0.001f;                                         // spawn.rs:944

// Spawn Vehicle (docs/spawn-vehicle-map.md section 2): the delete native. Worldsmith's script_delete passes the
// 16-byte handle (&car). from worldsmith by worldsmithh (spawn.rs).
inline constexpr uint64_t DELETE_VEHICLE = 0x73B58F071DF56F62;  // (&car) [spawn.rs:1430; 1]

// Misc Menu > Missions & cutscenes: Skip cutscenes, Auto-skip checkpoint on fail, Skip checkpoint (toggles.rs
// skip_cutscene, mission.rs fail_tick / submit). NativeDB names SUBMIT_SCRIPT_EVENT _TRIGGER_NETWORK_SCRIPT_EVENT
// (scout-high); offline, the bit set holds only the local player (map 1.2). IS_PLAYER_BEING_ARRESTED is a NativeDB
// guide-order-conflict; Worldsmith's hash is kept (map 1.2). The event record offsets and the payload size are
// mission.rs (old):35-37's public values (withheld in v2026.12.11). from worldsmith by worldsmithh (mission.rs).
inline constexpr uint64_t SET_CONTROL_VALUE_NEXT_FRAME = 0x045C4FA1175DA798;  // (control, action, f) [toggles.rs:828, mission.rs:87; 3]
inline constexpr uint64_t IS_PLAYER_BEING_ARRESTED = 0x9C3A7C8B37E7C516;      // (ped, 1) [mission.rs:67; 3] NativeDB guide-order-conflict (map 1.2)
inline constexpr uint64_t SUBMIT_SCRIPT_EVENT = 0xE220C2324E227F3C;           // (&payload, &type, &bits) [mission.rs:44; 3]
inline constexpr uint32_t kInputSkipCutscene = 0xCDC4E4E9;                    // toggles.rs:217
inline constexpr uint32_t kInputGameMenuOption = 0xFBD7B3E6;                  // mission.rs:56
inline constexpr uint64_t kMissionEventType = 0xB73A81DDDB2C9477;             // mission.rs:10
inline constexpr uint64_t kSkipStage = 4;                                     // mission.rs:11
inline constexpr size_t kEventPayloadBytes = 0x1b0;                           // mission.rs (old):37
inline constexpr uint64_t kEventRecordId = 0x18, kEventRecordSize = 0x70;     // mission.rs (old):35-36 (log only; id u32, size u16)

// NativeDB (ScriptHook VI, CC BY 4.0): trusted entries only; see docs/leonida-features.md Part F.
// Each constant below carries `// (args) [nativedb <confidence>; argc N]` and a row in kNativeDbUsed, which
// tests/nativedb_test.cpp checks against the database (trusted level, exact argc, name) and the game image.

// Task 2 (NativeDB rows): Self Menu > Health & body > Clean player, Auto-clean.
inline constexpr uint64_t CLEAR_PED_BLOOD_DAMAGE = 0x5A5BA7E8701DD98A;  // (ped) [nativedb corroborated; argc 2]
inline constexpr uint64_t CLEAR_PED_ENV_DIRT = 0x597BAD5A9A7A26AA;      // (ped) [nativedb corroborated; argc 2]
inline constexpr uint64_t CLEAR_PED_WETNESS = 0x255BC181638DF889;       // (ped) [nativedb corroborated; argc 2]

// Task 2b (Leonida's call arguments, Part G): Self Menu > Health & body > Infinite breath, Wet clothes up to.
inline constexpr uint64_t SET_PED_MAX_TIME_UNDERWATER = 0xD7261ADD945BD73A;  // (ped, float value) [nativedb corroborated; argc 3]
inline constexpr uint64_t SET_PED_WETNESS_HEIGHT = 0x2DA8E55FBB349BB8;       // (ped, float height) [nativedb corroborated; argc 3]

// Task 4 (Leonida's call arguments, Part G): Vehicle Menu > Extras > Car on fire, Keep engine on, Next seat.
inline constexpr uint64_t IS_ENTITY_ON_FIRE = 0x31DA83C1E4283C8E;  // (entity) -> BOOL [nativedb corroborated; argc 2]
inline constexpr uint64_t START_ENTITY_FIRE = 0x5BB297DD3B238BE7;  // (entity, float intensity, int boneIndex, int fireFlags) [nativedb corroborated; argc 5]
inline constexpr uint64_t STOP_ENTITY_FIRE = 0x3BF3E1677C6F8AE2;   // (entity, BOOL p0, BOOL p1) [nativedb corroborated; argc 4]
inline constexpr uint64_t SET_VEHICLE_KEEP_ENGINE_ON_WHEN_ABANDONED = 0x17C5DC7CEAB64580;  // (vehicle, BOOL toggle) [nativedb corroborated; argc 3]
inline constexpr uint64_t SET_PED_INTO_VEHICLE = 0x61E3F9C208A4F29D;  // (ped, vehicle, int seatIndex) [nativedb corroborated; argc 5]

// Task 5 (Leonida's call arguments, Part G): World Menu > Time Menu > +1 hour, -1 hour; Teleport Menu > Teleport to
// vehicles > Last used vehicle.
inline constexpr uint64_t GET_CLOCK_HOURS = 0x3D4E6E6637D30DF7;    // () -> int [nativedb verified-high; argc 0]
inline constexpr uint64_t GET_CLOCK_MINUTES = 0x47DC2440B1E9DDCE;  // () -> int [nativedb verified-high; argc 0]
inline constexpr uint64_t GET_CLOCK_SECONDS = 0x9D4A0F7F49EFE541;  // () -> int [nativedb verified-high; argc 0]
inline constexpr uint64_t GET_PLAYERS_LAST_VEHICLE = 0xF4F4E615D069188D;  // () -> Vehicle [nativedb verified-medium; argc 0]

// Task 6 (Leonida's call arguments, Part G): Bodyguard Menu > Animations > Face, scenarios, voice > Scenario.
inline constexpr uint64_t TASK_START_SCENARIO_IN_PLACE_HASH = 0xEDD6EAB0ADB4ABC9;  // (ped, Hash scenarioHash, int duration, BOOL playEnterAnim, Hash conditionalHash, float heading, BOOL arg6) [nativedb corroborated; argc 8]

// Task 7 (Leonida's call arguments, Part G): Fun Menu > Light aura, Aura range m; Nearby peds & vehicles >
// Everyone flees. The aura's position comes from GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS (Task 8e, Worldsmith-named
// above; also [nativedb verified-high; argc 4]), standing in for Leonida's memory read of the player's matrix.
inline constexpr uint64_t DRAW_LIGHT_WITH_RANGE = 0xF206D80B2D261FB3;  // (Vector3 pos, int colorR, int colorG, int colorB, float range, float intensity) [nativedb corroborated; argc 7]
inline constexpr uint64_t SET_ALL_RANDOM_PEDS_FLEE_THIS_FRAME = 0xD0E214F52A3E6759;  // (Ped player) [nativedb corroborated; argc 2]

// Task 8 (Leonida's call arguments, Part G): Misc Menu > View & Camera > Camera > Camera shake, Shake amount.
inline constexpr uint64_t SHAKE_GAMEPLAY_CAM = 0xAFADFAD6264CE4B9;  // (int shakeName, float intensity) [nativedb corroborated; argc 2]
inline constexpr uint64_t STOP_GAMEPLAY_CAM_SHAKING = 0x6F049A061F21BC2D;  // (BOOL p0) [nativedb corroborated; argc 1]

// Soft swap (in-game fix 1): Leonida's main tick requests the body model (PS5 ps5:0x6cd1e10(key, 0), every 150 ticks)
// and the switch-off releases it (ps5:0x6cd6590(key, 0), "probably the release"). The PS5 handlers cannot be mapped
// to Xbox by code layout, so these two Xbox natives are chosen by purpose, not by identity: the PS5 identities are
// inferred. The PS5 release passes (key, 0); the PC native takes only the key.
inline constexpr uint64_t REQUEST_MODEL = 0x9DB903CF05D701C5;  // (Hash model, BOOL p1) [nativedb corroborated; argc 2]
inline constexpr uint64_t SET_MODEL_AS_NO_LONGER_NEEDED = 0xD742B065B5269106;  // (Hash model) [nativedb corroborated; argc 1]

// Mask checks (read-only; docs/character-mask-map.md section 4, P2): the state flags the rebuild watch prints with
// each line. All four only read. IS_CUTSCENE_PLAYING and GET_EQUIPPED_OUTFIT_FOR_PED are not used here: NativeDB
// has them as "unnamed", not corroborated. IS_PLAYER_SWITCH_IN_PROGRESS is above (swap.rs).
inline constexpr uint64_t IS_PLAYER_DEAD = 0x98670C68D163C034;  // (int player) [nativedb corroborated; argc 1]
inline constexpr uint64_t IS_PED_BEING_ARRESTED = 0xBA0129776F5F60C5;  // (ped) [nativedb corroborated; argc 2]
inline constexpr uint64_t GET_IS_LOADING_SCREEN_ACTIVE = 0x6F9A64F38E2B40A7;  // () [nativedb corroborated; argc 0]
// Vehicle Menu > Drift (docs/drift-mode-map.md section 1): the car's state, the yaw couple and the steer-bias check.
// The two inferred natives Drift also uses (grip, bike check) are in drift_hashes.h, not here.
inline constexpr uint64_t GET_ENTITY_SPEED_VECTOR = 0x95BE623A0D24F67E;  // (entity, BOOL relative) -> Vector3 [nativedb corroborated; argc 3]
inline constexpr uint64_t GET_GAME_TIMER = 0x582C0998B0981713;           // () -> int ms [nativedb verified-high; argc 0]
inline constexpr uint64_t GET_VEHICLE_ESTIMATED_MAX_SPEED = 0x6EAD60F401AD0CBB;  // (vehicle) -> float m/s [nativedb corroborated; argc 2]
inline constexpr uint64_t IS_VEHICLE_ON_ALL_WHEELS = 0xD69AB11FF2A2EE6A;  // (vehicle) -> BOOL [nativedb corroborated; argc 2]
inline constexpr uint64_t IS_ENTITY_IN_AIR = 0xB68DFF497791C813;         // (entity) -> BOOL [nativedb corroborated; argc 2]
inline constexpr uint64_t IS_THIS_MODEL_A_BOAT = 0xA48BC4EA86630383;     // (Hash model) -> BOOL [nativedb corroborated; argc 1]
inline constexpr uint64_t IS_THIS_MODEL_A_TRAIN = 0x3E120E8B03F73707;    // (Hash model) -> BOOL [nativedb corroborated; argc 1]
inline constexpr uint64_t APPLY_FORCE_TO_ENTITY = 0xCCC0F63B0EA170A2;    // (entity, int forceFlags, Vector3 force, Vector3 offset, int boneIndex, BOOL isDirectionRel, BOOL ignoreUpVec, BOOL isForceRel, BOOL p12, BOOL p13) [nativedb corroborated; argc 13]
inline constexpr uint64_t SET_VEHICLE_STEER_BIAS = 0x1611B03C7B2551EE;   // (vehicle, float value) [nativedb corroborated; argc 3]

// Spawn Vehicle: Kerosene's stream-first and model check. from Kerosene (MIT): the request / has-loaded / is-vehicle
// sequence before the create.
inline constexpr uint64_t HAS_MODEL_LOADED = 0x622A2E49ED7C4747;    // (Hash model) -> BOOL [nativedb corroborated; argc 1]
inline constexpr uint64_t IS_MODEL_A_VEHICLE = 0xD21824F5CAB09D98;  // (Hash model) -> BOOL [nativedb corroborated; argc 1]

struct NativeDbEntry {
  uint64_t hash;
  int argc;
  const char* name;
};
inline constexpr NativeDbEntry kNativeDbUsed[] = {
    {CLEAR_PED_BLOOD_DAMAGE, 2, "CLEAR_PED_BLOOD_DAMAGE"},
    {CLEAR_PED_ENV_DIRT, 2, "CLEAR_PED_ENV_DIRT"},
    {CLEAR_PED_WETNESS, 2, "CLEAR_PED_WETNESS"},
    {SET_PED_MAX_TIME_UNDERWATER, 3, "SET_PED_MAX_TIME_UNDERWATER"},
    {SET_PED_WETNESS_HEIGHT, 3, "SET_PED_WETNESS_HEIGHT"},
    {IS_ENTITY_ON_FIRE, 2, "IS_ENTITY_ON_FIRE"},
    {START_ENTITY_FIRE, 5, "START_ENTITY_FIRE"},
    {STOP_ENTITY_FIRE, 4, "STOP_ENTITY_FIRE"},
    {SET_VEHICLE_KEEP_ENGINE_ON_WHEN_ABANDONED, 3, "SET_VEHICLE_KEEP_ENGINE_ON_WHEN_ABANDONED"},
    {SET_PED_INTO_VEHICLE, 5, "SET_PED_INTO_VEHICLE"},
    {GET_CLOCK_HOURS, 0, "GET_CLOCK_HOURS"},
    {GET_CLOCK_MINUTES, 0, "GET_CLOCK_MINUTES"},
    {GET_CLOCK_SECONDS, 0, "GET_CLOCK_SECONDS"},
    {GET_PLAYERS_LAST_VEHICLE, 0, "GET_PLAYERS_LAST_VEHICLE"},
    {TASK_START_SCENARIO_IN_PLACE_HASH, 8, "TASK_START_SCENARIO_IN_PLACE_HASH"},
    {DRAW_LIGHT_WITH_RANGE, 7, "DRAW_LIGHT_WITH_RANGE"},
    {SET_ALL_RANDOM_PEDS_FLEE_THIS_FRAME, 2, "SET_ALL_RANDOM_PEDS_FLEE_THIS_FRAME"},
    {SHAKE_GAMEPLAY_CAM, 2, "SHAKE_GAMEPLAY_CAM"},
    {STOP_GAMEPLAY_CAM_SHAKING, 1, "STOP_GAMEPLAY_CAM_SHAKING"},
    {REQUEST_MODEL, 2, "REQUEST_MODEL"},
    {SET_MODEL_AS_NO_LONGER_NEEDED, 1, "SET_MODEL_AS_NO_LONGER_NEEDED"},
    {IS_PLAYER_DEAD, 1, "IS_PLAYER_DEAD"},
    {IS_PED_BEING_ARRESTED, 2, "IS_PED_BEING_ARRESTED"},
    {GET_IS_LOADING_SCREEN_ACTIVE, 0, "GET_IS_LOADING_SCREEN_ACTIVE"},
    {GET_ENTITY_SPEED_VECTOR, 3, "GET_ENTITY_SPEED_VECTOR"},
    {GET_GAME_TIMER, 0, "GET_GAME_TIMER"},
    {GET_VEHICLE_ESTIMATED_MAX_SPEED, 2, "GET_VEHICLE_ESTIMATED_MAX_SPEED"},
    {IS_VEHICLE_ON_ALL_WHEELS, 2, "IS_VEHICLE_ON_ALL_WHEELS"},
    {IS_ENTITY_IN_AIR, 2, "IS_ENTITY_IN_AIR"},
    {IS_THIS_MODEL_A_BOAT, 1, "IS_THIS_MODEL_A_BOAT"},
    {IS_THIS_MODEL_A_TRAIN, 1, "IS_THIS_MODEL_A_TRAIN"},
    {APPLY_FORCE_TO_ENTITY, 13, "APPLY_FORCE_TO_ENTITY"},
    {SET_VEHICLE_STEER_BIAS, 3, "SET_VEHICLE_STEER_BIAS"},
    {HAS_MODEL_LOADED, 1, "HAS_MODEL_LOADED"},
    {IS_MODEL_A_VEHICLE, 1, "IS_MODEL_A_VEHICLE"},
};

}  // namespace leonida::features::hash
