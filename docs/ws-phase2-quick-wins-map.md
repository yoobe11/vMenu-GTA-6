# Phase 2 "quick wins": research map (read-only)

Date 2026-12-12. Yoobe: `%USERPROFILE%\dev\leonida-pc-parity`, branch feat/ws-phase2 (from 139dfda). Game image:
`E:\Game\Grand Theft Auto VI\game\game_scarlett_master.exe` (build 1.0.2.1). Worldsmith (WS):
`reference\worldsmith-src-2026-12-11\core\src` (v2026.12.11); "(old)" = `reference\worldsmith-src` (ef4f3ca).
Nothing was built, installed or edited for this map. Scratch scripts live in `.superpowers/scratch/ws2/` (not committed).

**Licence.** Every method below is worldsmith's. Each ported file and block carries
`// from worldsmith by worldsmithh (<module>.rs)` (GPL-3.0-or-later, NOTICE.md 7(b) term).

## 1. How each native was checked

For every hash, four independent checks:

1. **Native map.** A replica of `src/core/native_map.cpp` `ParseNativeHandlers` run over the exe's `.pdata` / `.text`
   (`.superpowers/scratch/ws2/check_hashes.py`). It finds 6,820 handlers, the number `loader.log` prints
   (`native map: 6820 handlers`). The RVA column is the handler it finds. In the code this check is
   `tests/nativedb_test.cpp` `UsedHashesInRealImageMap`; phase 2 adds its own test with these exact RVAs.
2. **NativeDB** (`reference/scripthook-vi-nativedb/db_1794606036_natives.json`): name, `vi.confidence`, `vi.argc`.
3. **Trust (Part F of `docs/leonida-features.md`; `tools/nativedb.py`; `tests/nativedb_check.h`).** A row may use a
   native that is **NativeDB-trusted** (`verified-*` or `corroborated`) **or Worldsmith-named** ("Worldsmith first": a
   hash WS names keeps WS's name and call shape). Every phase-2 hash is WS-named in v2026.12.11 (`gd.rs`, generated
   from `core/data/1.0.2.1/public.tsv`, `hash` lines with the VISE profile as source). So every row below passes rule 1.
   The slot rule (docs/worldsmith-architecture.md section 4): the slots passed are WS's call shape and never fewer
   than the argc. For every hash below, WS's slots **equal** the NativeDB argc.
4. **Game scripts call it** (extra proof the handler is live). SixNG's index of the 746 compiled scripts
   (`E:\GTA Modding\work\out\script_code\index.jsonl`) lists the handler RVAs each script calls. "scripts" = how many
   call the handler.

### 1.1 The natives

All are in the native map. Every handler is called by at least one game script. "WS" = Worldsmith-named. Slots count
an entity handle as 2 cells and a vector as 2.

| Native | Hash | Handler RVA | NativeDB name / confidence / argc | Trusted | Scripts | WS call shape (slots) |
|---|---|---|---|---|---|---|
| SET_ENTITY_PROOFS | 0x9076F4470511F663 | 0x3c14ac0 | same / corroborated / 4 | yes + WS | 122 | (ped, mask, 0) = 4 |
| SET_RAGDOLL_BLOCKING_FLAGS | 0x988D727BD996A138 | 0x4bdb3b0 | same / corroborated / 3 | yes + WS | 65 | (ped, 0x2F7F7) = 3 |
| CLEAR_RAGDOLL_BLOCKING_FLAGS | 0x302FF5B42792EFE0 | 0x4bc8860 | same / corroborated / 3 | yes + WS | 37 | (ped, 0x2F7F7) = 3 |
| SET_PED_CAN_RAGDOLL_FROM_PLAYER_IMPACT | 0x16F545DA2066C11A | 0x4bd8330 | same / corroborated / 3 | yes + WS | 72 | (ped, 0 / 1) = 3 |
| SET_PLAYER_DEFENSE_TYPE_MODIFIER | 0x1AC032FA6C0B6635 | 0x4507db0 | _SET_PLAYER_DEFENSE_TYPE_MODIFIER / guide / 3 | WS | 2 | (player, 10, float) = 3 |
| SET_PED_FALL_DAMAGE_SCALE | 0x904A2993EA9F3327 | 0x4bd8cd0 | **SET_PED_EMISSIVE_SCALE** / inferred-medium / 3 (name conflict, see 1.2) | WS | 7 | (ped, float) = 3 |
| SET_PLAYER_HEALTH_RECHARGE_MULTIPLIER | 0x14308F2177663DBB | 0x4507fd0 | same / corroborated / 2 | yes + WS | 1 | (player, float) = 2 |
| SET_EXPLOSIVE_AMMO | 0xFC2FB742A0E6A6F3 | 0x3e90510 | unnamed / 2 | WS | 1 | (player, 0 / 1) = 2 |
| _HAS_ENTITY_CRIMES_FOR_FACTION_TYPE | 0x15FA506FF1BA23FF | 0x3c1b020 | unnamed / 6 | WS | 17 | (ped, cat, 0, 0, 1) = 6, returns low byte |
| _GET_FACTION_STANDING_FOR_ENTITY | 0x1DF6322485C715F2 | 0x3c0acb0 | unnamed / 6 | WS | 4 | (ped, LAW, ped, 1) = 6, returns u32 |
| _GET_WANTED_INCIDENT_FOR_PED | 0xC6083B9EAAA46238 | 0x3e88160 | unnamed / 4 | WS | 110 | (ped, 0, 0) = 4, returns i32 (-1 none) |
| IS_INCIDENT_VALID | 0x2BEDDB95C60D4E45 | 0x3e8bd90 | same / corroborated / 2 | yes + WS | 5 | (id, 0) = 2 |
| DELETE_INCIDENT | 0x9551F511A302F0F2 | 0x3e83ab0 | same / corroborated / 1 | yes + WS | 8 | (id) = 1 |
| _CLEAR_PED_LAW_RECORDS_FOR_FACTION | 0xA69A47FF7FACE4E7 | 0x3c06570 | same / vi-natives / 5 | WS | 25 | (ped, LAW, 0, 1) = 5 |
| _DISCARD_CRIMES_OF_PED | 0x26C0FED09E467C98 | 0x3e83c20 | unnamed / 2 | WS | 33 | (ped) = 2 |
| _CLEAR_PED_CRIMES_FOR_FACTION | 0xD2E370F78B14A944 | 0x3c06460 | unnamed / 5 | WS | 35 | (ent, faction, 0, 0) = 5 |
| _GET_LAW_FACTION_OF_PED | 0x9AB9EA8A6F0865EC | 0x3c1ac50 | unnamed / 2 | WS | 17 | (0, 0) = 2, returns u32 |
| _ABSOLVE_PED_CRIMES | 0x86C2F731EA528E4D | 0x3c040e0 | unnamed / 5 | WS | 43 | (ent, c, 0, 0) = 5, c = 0..4 |
| _CLEAR_CRIME_RECORD_FOR_PED | 0xDE5E897C76041647 | 0x3e82fa0 | unnamed / 3 | WS | 11 | (ped, 1) then (ped, 0) = 3 |
| _CLEAR_PED_LAW_JURISDICTION | 0x0E31A388B1913533 | 0x3e831f0 | unnamed / 3 | WS | 4 | (ped, LAW) = 3 |
| _ABSOLVE_PED_RECOGNITION | 0x765EEACC6CBCDD50 | 0x3c041b0 | unnamed / 5 | WS | 2 | (ped, LAW, ped) = 5 |
| _ABSOLVE_PED_FROM_WITNESSES | 0x18C604751D80CE34 | 0x3c04150 | same / vi-natives / 4 | WS | 14 | (ped, 0, 0) = 4 |
| RESET_WANTED_LEVEL_DIFFICULTY | 0x7174F351F9D2EB0E | 0x3e8fbd0 | same / corroborated / 2 | yes + WS | 3 | (ped) = 2 |
| _CLEAR_ACTIVE_STUNT_JUMP | 0xF5035A70634ED585 | 0x3e82ec0 | unnamed / 0 | WS | 2 | () = 0 |
| CANCEL_ALL_POLICE_REPORTS | 0x898F4E904B06F050 | 0x4bf26c0 | same / corroborated / 0 | yes + WS | 5 | () = 0 |
| CLEAR_PLAYER_WANTED_LEVEL (have) | 0x6D738559B1B46693 | 0x3e83400 | same / verified-medium / 2 | yes + WS | 137 | (ped) = 2 |
| _SET_FACTION_STANDING_FOR_ENTITY | 0xBB220F6518A9D70E | 0x3c15210 | unnamed / 10 | WS | 14 | (ped, LAW, ped, tier, 1, 1, -1.0f, 0) = 10 |
| GET_VEHICLE_DOOR_LOCK_STATUS | 0xB0DB962C379802EB | 0x4a86480 | same / corroborated / 2 | yes + WS | 17 | (car) = 2, returns u32 |
| SET_VEHICLE_DOORS_LOCKED (WS `DOORS_LOCKED`) | 0xF8A2AA2669087595 | 0x4a92fe0 | same / corroborated / 3 | yes + WS | 208 | (car, 1 unlock / 2 lock) = 3 |
| SET_VEHICLE_INDICATOR_LIGHTS | 0x1561A233A564614A | 0x4a938a0 | same / inferred-medium / 4 | WS | 3 | (car, side 0 / 1, on) = 4 |
| SET_VEHICLE_FIXED (have) | 0x562E51A9867EED7D | 0x4a93300 | same / corroborated / 2 | yes + WS | 18 | (car) = 2 |
| HAS_ROUTE_IN_GPS_SLOT (have) | 0xA62271C0366ECBA9 | 0x3c0d490 | unnamed / 1 | WS | 7 | (slot) = 1 |
| _GET_LAST_END_POINT_OF_ROUTE_IN_GPS_SLOT | 0x249A764B1F4692DB | 0x3c0b660 | unnamed / 5 | WS | 2 | (slot, &dist, &at[4], &dir[4], 1) = 5 |
| IS_CUTSCENE_PLAYING (have) | 0x5729033625EDA6F2 | 0x4bf56c0 | unnamed / 0 | WS | 12 | () = 0 |
| SET_CONTROL_VALUE_NEXT_FRAME | 0x045C4FA1175DA798 | 0x4bd5e70 | same / corroborated / 3 | yes + WS | 15 | (control, action, 1.0f) = 3 |
| IS_PED_DEAD_OR_DYING (have) | 0x7736AFC7CCE82124 | 0x4bd0030 | same / corroborated / 3 | yes + WS | 328 | (ped, 1) = 3 |
| IS_PLAYER_BEING_ARRESTED | 0x9C3A7C8B37E7C516 | 0x3e8bb00 | same / **guide-order-conflict** / 3 | WS | 44 | (ped, 1) = 3 |
| IS_SCREEN_FADED_OUT (have) | 0x20D007B80AB8D37F | 0x3cd4910 | same / corroborated / 0 | yes + WS | 115 | () = 0 |
| SUBMIT_SCRIPT_EVENT | 0xE220C2324E227F3C | 0x4465310 | **_TRIGGER_NETWORK_SCRIPT_EVENT** / scout-high / 3 | WS | 86 | (&payload, &type, &bits) = 3 |
| GET_PLAYER_INDEX (have) | 0x26A8372BB81C7A4F | 0x4501320 | same / corroborated / 0 | yes + WS | 524 | () = 0 |
| GET_GAMEPLAY_CAM_ROT | 0xA7D6A859FDAD2D4A | 0x3cd1fc0 | same / corroborated / 1 | yes + WS | 28 | (2) = 1, returns vector |
| SET_ENTITY_COLLISION | 0xF6BAC47309907DF6 | 0x3c134d0 | same / corroborated / 5 | yes + WS | 203 | (ent, on, 0, 0) = 5 |
| SET_ENTITY_COORDS_NO_OFFSET | 0x53E25C7ADC65CCAE | 0x3c136d0 | same / corroborated / 8 | yes + WS | 46 | (ent, vec, 0, 1, 1, -1.0f) = 8 |
| GET_MODEL_DIMENSIONS | 0x2FAB58182347222A | 0x3e867b0 | same / corroborated / 3 | yes + WS | 149 | (model, &lo, &hi) = 3 |
| SET_ENTITY_HEADING, FREEZE_ENTITY_POSITION, GET_ENTITY_COORDS, GET_GROUND_Z_AND_NORMAL, GET_ENTITY_MODEL, SET_VEHICLE_ON_GROUND_PROPERLY, GET_VEHICLE_PED_IS_USING, SET_ENTITY_COORDS (all have) | in `hashes.h` / `natives.h` | 0x3c13b80, 0x3c08a00, 0x3c09d00, 0x3e85910, 0x3c0a460, 0x4a94020, 0x4bf5050, 0x3c13760 | corroborated or verified-medium | yes + WS | 46-662 | as today |

Constants, each from WS:
- `LAW` = 0x11CA4541 = joaat("law") (wanted.rs:120). NativeDB's own evidence for `_SET_FACTION_STANDING_FOR_ENTITY`
  shows game scripts pass 0x11CA4541 ("LAW") in 14 of 15 uses.
- Crime tiers 0, 0xDCE6E966, 0xB846A9F9, 0x79899614, 0x622EEB4E, 0x5D81EFFB, 0x9326A70C (wanted.rs:174). The NativeDB
  evidence for the same native lists 0x79899614 and 0x622EEB4E as game-script values.
- Proof bits: bullet 1, fire 2, explosion 4 (toggles.rs:231-233).
- Ragdoll blocks 0x2F7F7 (toggles.rs:303); fall damage type 10, default scale 15.0 (toggles.rs:307-308); regen 8.0
  (toggles.rs:310).
- Input actions: INPUT_SKIP_CUTSCENE 0xCDC4E4E9 (toggles.rs:217), found as a constant in 5 game scripts (SixNG
  `--find`: 21193d88, 9e3660fc, bab1b2fb, de343eee, f024c932); INPUT_GAME_MENU_OPTION 0xFBD7B3E6 (mission.rs:56),
  found in 3 (17ca1d94 twice, da8b7054).
- Mission event type 0xB73A81DDDB2C9477, SKIP_STAGE = 4 (mission.rs:10-11). Event-record size at +0x70, id at +0x18,
  payload buffer 0x1b0 bytes (mission.rs (old):35-37; withheld in v2026.12.11 as EVENT_RECORD_SIZE / _ID /
  EVENT_PAYLOAD_MAX, the old public values are what WS shipped with).
- Mission GPS slots 1, 2, 3 (spawn.rs:937); route-end distance in = -0.001f (spawn.rs:944).
- Noclip speed 12 m/s default, Shift x3, frame step capped at 0.1 s (toggles.rs:1290, 1301, 1322); WS's tested range
  2-90 m/s (values.rs:145).

### 1.2 Name conflicts and weak names (risk notes, not blockers)

- **SET_PED_FALL_DAMAGE_SCALE 0x904A2993EA9F3327.** NativeDB guesses SET_PED_EMISSIVE_SCALE (inferred-medium, a
  layout guess). The game scripts settle it in WS's favour: script de343eee (disassembled with SixNG) calls this
  handler three times with 15.0f (0x41700000, at 0x016e31 and 0x02ba27) and 1.0f (0x02b4be). 15.0 is WS's
  FALL_SCALE_DEFAULT (toggles.rs:308), not an emissive intensity. Worldsmith first: WS's name is kept. The pin test
  (plan Task 1) catches a NativeDB update that changes the entry.
- **IS_PLAYER_BEING_ARRESTED 0x9C3A7C8B37E7C516**: guide-order-conflict. WS's hash is kept. It only arms the
  auto-skip window (the press also needs a faded-out screen). The trusted IS_PED_BEING_ARRESTED 0xBA0129776F5F60C5,
  already in `hashes.h`, is the fallback if the in-game check shows false arming.
- **SUBMIT_SCRIPT_EVENT 0xE220C2324E227F3C**: NativeDB's scout name is _TRIGGER_NETWORK_SCRIPT_EVENT. It is the
  script-event submit that 86 story scripts call. The bit set holds only the local player (`1 << player`), and the
  game runs offline under darner. The NativeDB says arg 3 is "unused-by-handler".
- **Angles are radians on this build.** WS converts GET_ENTITY_HEADING to degrees only for display
  (toggles.rs:620), and feeds GET_GAMEPLAY_CAM_ROT's pitch / yaw straight into sin / cos (toggles.rs:1311-1313, 1323).
  The noclip math follows WS. The in-game check confirms that forward is where the camera looks.

## 2. Per row

Path = where the row lives; "(fills)" = an existing greyed Leonida row keeps its exact label and key; "(new)" =
port-only row. Restore columns: **off** = toggle-off / list back to its first option; **unload** = `ResetAll` before
the core stops or hot-reloads (it runs every row's off path), unless noted.

| # | Row | Leonida row / new row | WS method (file:line) | Natives (section 1.1) | Off | Unload / hot reload | Verdict |
|---|---|---|---|---|---|---|---|
| 1a | Damage proofs: bullet | (new) Self Menu > Health & body > **Bulletproof**, key `healthBodyBulletproof` | toggles.rs:700 apply, :1083 restore, :1166 mask | SET_ENTITY_PROOFS (ped, mask, 0), re-sent every 1 s (WS slow tick, toggles.rs:482-489) | the mask of the proofs still on; 0 when none, sent only if this session sent a mask | as off | OK |
| 1b | fire | (new) **Fireproof**, `healthBodyFireproof` | same | same, bit 2 | same | same | OK |
| 1c | explosion | (new) **Explosion-proof**, `healthBodyExplosionProof` | same | same, bit 4 | same | same | OK |
| 2 | Stagger-proof | (new) Self Menu > Health & body > **Stagger-proof**, `healthBodyStaggerProof` | toggles.rs:757-760, restore :1144-1147 | SET_RAGDOLL_BLOCKING_FLAGS (ped, 0x2F7F7), SET_PED_CAN_RAGDOLL_FROM_PLAYER_IMPACT (ped, 0), every 1 s | CLEAR_RAGDOLL_BLOCKING_FLAGS (ped, 0x2F7F7), SET_PED_CAN_RAGDOLL_FROM_PLAYER_IMPACT (ped, 1), only after an on | as off | OK |
| 3 | No fall damage | (new) Self Menu > Health & body > **No fall damage**, `healthBodyNoFallDamage` | toggles.rs:672-675, restore :1079-1082 | SET_PLAYER_DEFENSE_TYPE_MODIFIER (player, 10, 0.0f), SET_PED_FALL_DAMAGE_SCALE (ped, -1.0f), every 1 s | SET_PED_FALL_DAMAGE_SCALE (ped, 15.0f), SET_PLAYER_DEFENSE_TYPE_MODIFIER (player, 10, 1.0f), only after an on | as off | OK (name conflict resolved, 1.2) |
| 4 | Fast health regen | (new) Self Menu > Health & body > **Fast health regen**, `healthBodyFastHealthRegen` | toggles.rs:753-755, restore :1120-1122 | SET_PLAYER_HEALTH_RECHARGE_MULTIPLIER (player, 8.0f), every 1 s | (player, 1.0f), only after an on | as off | OK |
| 5 | Explosive ammo | (new) Weapon Menu > Bullets > **Explosive ammo**, `bulletsExplosiveAmmo`. Leonida's **Explosive bullets** (list of 29 explosion types, `bulletsExplosiveBullets`) stays greyed: the native is on / off only and the per-option explosion ids have no source | toggles.rs:739-741, restore :1106-1108 | SET_EXPLOSIVE_AMMO (player, 1), every 1 s | (player, 0), only after an on | as off | OK |
| 6 | Clear heat (all kinds) | (fills, extends) Wanted Level Menu > **Clear wanted level** (no key): today CLEAR_PLAYER_WANTED_LEVEL only | wanted.rs:132-172 clear_all (records :121-126) | the 17-call sequence of wanted.rs:136-167, in WS's order: incident -> IS_INCIDENT_VALID -> DELETE_INCIDENT; CLEAR_PLAYER_WANTED_LEVEL; law records; discard crimes; crimes for LAW and the ped's own law faction; absolve crimes 0-4 on the ped and its car; car crimes; crime record (1) and (0); jurisdiction; recognition; witnesses; RESET_WANTED_LEVEL_DIFFICULTY; _CLEAR_ACTIVE_STUNT_JUMP; CANCEL_ALL_POLICE_REPORTS. Logs records / standing before -> after | action | - | **OK, needs the user's approval (section 4)** |
| 7 | Suspect stars | (new) Wanted Level Menu > **Suspect stars**, list 0-6, runs on Cross (as Set wanted stars), no key | wanted.rs:177-209 (tier read :177-180, set :182-188) | _CLEAR_PED_CRIMES_FOR_FACTION (ped, LAW, 0, 0), then for n > 0 _SET_FACTION_STANDING_FOR_ENTITY (ped, LAW, ped, tier[n], 1, 1, -1.0f, 0); read back with _GET_FACTION_STANDING_FOR_ENTITY and logged | action | - | **OK, needs approval (4)** |
| 8 | Lock suspect stars | (new) Wanted Level Menu > **Lock suspect stars**, `wantedLevelLockSuspectStars` | toggles.rs:683-689 (CRIME: first = remember the tier, then re-set it when it changes) | as 7; every 1 s | stops re-setting (nothing to give back) | as off | **OK, needs approval (4)** |
| 9 | Lock car | (fills) Vehicle Menu > **Lock doors**, `vehicleLockDoors` (partial port) | menu.rs:1449-1469 (status > 1 = locked; lock 2, unlock 1); reach 3 m (menu.rs:1449 `nearest_vehicle(g, 3.0)`) | every 500 ms (Leonida: every 30 frames) on the car in use, else the last one: in it -> SET_VEHICLE_DOORS_LOCKED (car, 2); on foot within 3 m -> 1; farther -> 2. Read GET_VEHICLE_DOOR_LOCK_STATUS first; send only on a change | (car, 1) once, to the car it locked, if it still exists (Leonida sends 1 once) | as off | OK (partial: WS's 3 m reach replaces Leonida's own distance; Leonida's grace period and table are not ported) |
| 10 | Hazard lights | (fills) Vehicle Menu > Extras > **Indicators** {Off, Hazards, Left, Right}, `extrasIndicators` (partial port) | car.rs:75-88 hazards | Hazards: SET_VEHICLE_INDICATOR_LIGHTS (car, 0, 1) and (car, 1, 1); Off: both (…, 0) to the car it lit; re-sent every 2 s to the car in use | both sides 0 to the car it lit | as off | OK for Off / Hazards. **Left / Right stay inert**: they log "which side index is left is not identified on this build" and leave the lights alone. WS only ever sets both sides |
| 11 | Auto-repair | (new) Vehicle Menu > **Auto-repair** (after Repair vehicle), `vehicleAutoRepair` | toggles.rs:804 (CAR_FIX on the slow 1 s tick) | SET_VEHICLE_FIXED (car in use) every 1 s | nothing (repairs are not undone) | nothing | OK |
| 12 | To mission objective | (fills) Teleport Menu > **Teleport to objective** (no key) | spawn.rs:937-950 route_end; menu.rs:1524-1527 | first slot of 1, 2, 3 with HAS_ROUTE_IN_GPS_SLOT; _GET_LAST_END_POINT_OF_ROUTE_IN_GPS_SLOT (slot, &dist = -0.001f, &at, &dir, 1); refused unless x, y, z are finite and not all 0; then `Teleporter::ToMapPoint(x, y)` (the waypoint teleport) | action | a settle in progress is released (existing `Teleporter::Release`) | OK |
| 13 | Go back / Go forward | (new) Teleport Menu > **Go back to where I was (again: forward)** (after Teleport to objective), no key | menu.rs:1808-1863 (BACK / BACKED, left, put, go_back) | the spot before every teleport is kept (`Teleporter::ToMapPoint` and `Place`); go back = put at that spot + 0.3 m, held 2 s (FREEZE, SET_ENTITY_COORDS again, unfreeze), and the spot you left becomes the new one | action | the held entity is unfrozen (Release); the spot is memory only | OK |
| 14 | Skip cutscenes | (new) Misc Menu > **Missions & cutscenes** > **Skip cutscenes**, `missionsCutscenesSkipCutscenes` | toggles.rs:690, :816-833 | each frame while IS_CUTSCENE_PLAYING: SET_CONTROL_VALUE_NEXT_FRAME (0, 0xCDC4E4E9, 1.0f) for 2 s of every 2.5 s, counted from when the cutscene was first seen | stops pressing | stops | OK |
| 15 | Auto-skip on fail | (new) Misc Menu > Missions & cutscenes > **Auto-skip checkpoint on fail**, `missionsCutscenesAutoSkipCheckpointOnFail` | mission.rs:66-90 fail_tick (via toggles.rs:691) | each frame: armed by IS_PED_DEAD_OR_DYING (ped, 1) or IS_PLAYER_BEING_ARRESTED (ped, 1); then waits for IS_SCREEN_FADED_OUT; then presses SET_CONTROL_VALUE_NEXT_FRAME (0 or 2, 0xFBD7B3E6, 1.0f) for 200 ms of every 500 ms (control 0 in the first half second of each second, 2 in the second); the window ends 30 s after arming | stops; the window is cleared | as off | OK (risk notes, section 5) |
| 16 | Noclip (+ speed) | (fills) Self Menu > Movement > **No clip (L1/R1 down/up, L3 fast)** (no key) and **No clip speed** {Slow, Normal, Fast, Very fast, Max}, `movementNoClipSpeed` | toggles.rs:1290-1350 (hold :1293, fly :1298, land :1331), :1192-1196 | each frame: the car in use, else the player; FREEZE_ENTITY_POSITION (e, 1) + SET_ENTITY_COLLISION (e, 0, 0, 0); heading = camera yaw (GET_GAMEPLAY_CAM_ROT (2)); with input, SET_ENTITY_COORDS_NO_OFFSET (e, p + step, 0, 1, 1, -1.0f), step = speed x dt (capped 0.1 s) x 3 when fast, along the camera (WS's vectors). Speeds (port choice, WS's default as Normal, WS's tested top as Max): 4, 12, 24, 48, 90 m/s. Input: pad left stick, LB down, RB up, L3 fast (Leonida's label); keys W A S D, Space up, Ctrl down, Shift fast (WS). Nothing moves while the menu is open (the input layer publishes neutral) | land: unfreeze, collision on, ground from z + 1 (else from 1000 m) with GET_GROUND_Z_AND_NORMAL, put at ground + (-model min z) + 0.1 (GET_MODEL_DIMENSIONS; 1.1 when unknown), a car SET_VEHICLE_ON_GROUND_PROPERLY | as off (lands the held entity) | OK (M: needs a small input addition in the core, plan Task 3) |
| 17 | Skip checkpoint | (new) Misc Menu > Missions & cutscenes > **Skip checkpoint** (action, no key) | mission.rs:19-50 send / submit (call_in on the owner of EVENT_TYPE); scriptspawn.rs:41-60 type_record | `Tasks().OnOwner(0xB73A81DDDB2C9477, ...)` = WS's `call_in(0, owns_event, 5 s)`. On that thread: the type record (new `TaskTypeRecord`, the same walk as `TaskTypeToken`), payload[0x1b0 / 8] with payload[0] = 4, type object {0, 0, record}, bits = 1 << player; SUBMIT_SCRIPT_EVENT (&payload, &type, &bits). Log record, id (u32 at +0x18), size (u16 at +0x70), as WS (mission.rs:36-37, 45) | action | a queued step is dropped by `Tasks().Abandon()` | **OK, needs approval (4)**; greyed with `kNoScriptTask` when PIN / UNPIN did not resolve (OnOwner needs the complete task environment) |

**Is ScriptTasks enough for Skip checkpoint?** Yes. `ScriptTasks::OnOwner(type, fn, missed)` (script_task.h:163-167) is
WS's `call_in(0, want, 5 s)`: it runs `fn` on the first Pump whose script program owns the type, and runs `missed`
after 5 s. The only addition is `TaskTypeRecord`, which returns the record `TaskTypeToken` already walks to
(`kModuleRecords` 0x30, `kRecordSize` 136, `kRecordHash` 0x10 equal WS (old) scriptspawn.rs:45-48). No elected
thread and no game-thread queue are needed.

**Also unblocked (not in this phase).** Self Menu > Abilities > Burn mode (fire-proof) is greyed only because its
fire-proofing call (ps5:0x6c554a0, argc 4) was not identified. SET_ENTITY_PROOFS has argc 4 and the fire bit 2, and
START_ENTITY_FIRE / STOP_ENTITY_FIRE are already trusted. A later phase can enable it.

## 3. Memory writes and code patches

**None.** No row writes game memory or patches code. Everything is a native call on the script thread.
- Skip checkpoint **reads** game memory: the running script program's type table, through the existing fault-safe
  `TaskEnv::read`. It passes pointers to three buffers of its own to SUBMIT_SCRIPT_EVENT.
- Teleport to objective passes pointers to its own out-buffers, as GET_GROUND_Z_AND_NORMAL does today.
- Natives that change game state (proofs, wanted level, crime records, door locks, entity position) are allowed.

## 4. Saved progress: rows for the user to approve

The 2026-12-07 ruling keeps rows that change saved progress greyed ("Stats, relationships, criminal profile").
Open question 4 of `docs/worldsmith-parity.md` is still open. These rows may touch what a save keeps:

| Row | What may persist | Proposal |
|---|---|---|
| Clear wanted level (extended to heat) | crime records, law records and jurisdiction, recognition, witnesses, incidents, police reports for the player (and the car), the law faction standing. This is the "criminal profile" | port with WS's method, after approval; without approval Clear wanted level stays as it is (CLEAR_PLAYER_WANTED_LEVEL only) |
| Suspect stars, Lock suspect stars | the player's standing with the law faction (one of 6 tiers) | port after approval; otherwise both rows are added greyed with the reason "changes saved progress (law standing)" |
| Skip checkpoint | skips the current mission stage; the save after it records a later stage | port after approval; otherwise added greyed with that reason |
| Auto-skip checkpoint on fail | presses the game's own "skip" offer on the mission-failed screen (WS help text: offered from the third fail). The game itself records the skip | lower concern (the game's own option); approve with Skip checkpoint |
| Skip cutscenes | presses the game's own skip button | no saved-progress change beyond what the game's skip does |

No other row changes saved progress.

## 5. Risk notes

- **SET_CONTROL_VALUE_NEXT_FRAME during fail screens and cutscenes.** It injects a control value for one frame.
  - While Yoobe's menu is shown, the input layer disables the game's menu controls each frame. That may cancel the
    fail-screen press, so the in-game check runs with the menu closed.
  - Control 2 is pressed as WS does (frontend), alternating with 0. If the fail screen shows a different option set,
    "game menu option" may choose something else. WS ships this as is.
  - Holding skip may also skip a cutscene that a mission needs to set state. WS holds 2 of every 2.5 s. Skipping
    through the game's own control lets the script run its skip path.
- **Proof restore can clear proofs a mission set.** The off path sends the remaining mask (0 at the end), as WS does.
  To limit this, the port sends it only after this session sent a mask (the `breath_set` rule).
- **Per-ped flags after a character switch or death.** The 1 s re-send follows the new ped. Off and unload restore
  only the current ped. An old ped keeps its flags, as with the existing rows.
- **Lock doors while on foot far away**: the car is locked. Within 3 m it unlocks, so the player can get in.
- **Noclip with a car**: the held entity changes when the player gets in or out; the old one is let go first (WS
  `fly` :1304-1309). Unload lands it.
- **Teleport to objective** uses the existing waypoint teleport (ground probe, 2 s hold), not WS's newer `travel::land`
  (water and interior rescue). This is the same partial port as Teleport to waypoint.
- **Clear heat** runs 17+ calls in one job. All are single natives; WS runs them in one script-thread call too.
- **Indicators Left / Right** do nothing until the side index is identified. An in-game probe could settle it later.
