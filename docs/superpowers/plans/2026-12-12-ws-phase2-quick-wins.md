# Worldsmith phase 2 quick wins Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Port the 17 phase-2 rows of `docs/worldsmith-parity.md` section 7 item 2 (15 S rows, plus Noclip and Skip checkpoint). Each is worldsmith's method, made only of natives on the script thread. Each fills Leonida's greyed row where one exists, with its exact label and key; otherwise it is a new port-only row.

**Architecture:**
- Every row is a `RowSpec` in its feature file. `apply` and `tick` run on the script thread through `Call<R>(hash, ...)`, as the existing rows do.
- The logic that is not a game call goes into small pure functions or structs, tested without the game. This is the drift-style rule: proof masks, tier lookup, the noclip step, the lock value, the back spot, the cutscene and fail-screen press timers.
- No new core hook, no memory write, no code patch. Noclip adds one input record to the core's existing input layer (the Drift pattern, `drive_input.h`). Skip checkpoint adds `TaskTypeRecord` next to `TaskTypeToken` and uses the existing `ScriptTasks::OnOwner`.

**Tech Stack:** C++20 (MSVC /W4, CMake, Ninja, GoogleTest via `build.cmd`).

**Spec:** `docs/ws-phase2-quick-wins-map.md` (natives, RVAs, WS file:line, rows, restore, approvals).

## Global Constraints

- **Never guess a hash.** Use only the hashes in map section 1.1. Each new hash goes in the Worldsmith section of `src/features/hashes.h`, with a comment `// (<args>) [<module>.rs:<line>; <argc>]` in the file's existing style. Keep WS's slot shape: the slots equal the argc for every phase-2 hash.
- **No game memory write and no code patch.** The only memory touched is read: the type-record walk, through `TaskEnv::read`. A native's pointer arguments point only to our own buffers.
- **Saved-progress gate.** These rows ship greyed until the user approves them in chat:
  - the extended Clear wanted level;
  - Suspect stars and Lock suspect stars;
  - Skip checkpoint;
  - Auto-skip checkpoint on fail.

  Each sits behind one constant in its file, `kWs2SavedProgressApproved = false`. Greyed, the reason is `"changes saved progress (<what>); waiting for the user's ruling (docs/worldsmith-parity.md Q4)"`, and Clear wanted level keeps today's single call. The implementer flips a constant only when the controller passes on the user's yes. Tests cover both states through a file-local `bool` parameter of the `Add*` function (default: the constant).
- **Restore.** Every toggle gives back its normal state when switched off and through `FeatureRegistry::ResetAll` (unload or hot reload), but only if this session sent the on value: the `breath_set` / `wet_set` rule of `self.cpp`.
- **Credit.** Every ported block carries `// from worldsmith by worldsmithh (<module>.rs)`. Every new file carries it under its SPDX line.
- /W4 clean. All existing tests pass: 1042 at the start. Every new pure function has tests with the exact values below.
- **Build and test** from Git Bash in the repo root. Set the NativeDB path too, so the NativeDB tests run instead of skipping:
  `LEONIDA_GAME_IMAGE="E:\Game\Grand Theft Auto VI\game\game_scarlett_master.exe" LEONIDA_NATIVEDB="%USERPROFILE%\dev\leonida-pc\reference\scripthook-vi-nativedb\db_1794606036_natives.json" cmd //c ".\build.cmd"`
  - Expected: `100% tests passed`, and no `warning C` line.
- Commits end with `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`. No push, merge or install. Never commit `reference/` or `.superpowers/`.
- Labels are plain English in Leonida's style. The config key is camelCase page + label (`healthBodyBulletproof`). Filled Leonida rows keep their label and key exactly.

## Review Focus

1. **Restore is sent only after an on, and never to a ped or car we did not change.** A row loaded off from settings sends nothing. Off after on sends the normal value once. ResetAll gives back only what this session set. Tests:
   - `SelfMenu.Ws2OffValuesOnlyAfterThisSessionsOn` (Task 1);
   - `VehicleMenu.IndicatorsOffGoesToTheCarItLit` (Task 5);
   - `VehicleMenu.LockDoorsOffUnlocksTheCarItLockedOnce` (Task 5).
2. **The proof mask.** One proof switched off keeps the others: the off path sends the remaining mask, not 0. Test: `SelfMenu.ProofRowsShareOneMask` (Task 1).
3. **Noclip lands on unload.** ResetAll lands the held entity: unfreeze, collision on, put on the ground. A car changes hands mid-flight: the old entity is let go first. Tests: `SelfMenu.NoClipResetAllLands`, `SelfMenu.NoClipLetsTheOldEntityGoWhenTheCarChanges` (Task 3).
4. **Clear heat keeps WS's order and its saved-progress gate.** The exact call sequence, and the single call while unapproved. Tests:
   - `WantedLevelMenu.ClearWantedLevelRunsWorldsmithsClearAllInOrder`;
   - `WantedLevelMenu.ClearWantedLevelUnapprovedIsTheSingleCall` (Task 4).
5. **The press timers.** Skip cutscenes presses only inside its 2 s of each 2.5 s. Auto-skip presses only after a death or arrest **and** a faded screen, within 30 s. Tests: `CutsceneSkip.*`, `FailSkip.*` (Task 7).
6. **Skip checkpoint runs on the owner thread only.** It sends nothing when no thread owns the event type within 5 s, and it is greyed without script tasks. Tests: `MissionsMenu.SkipCheckpointSubmitsOnTheOwnerThread`, `MissionsMenu.SkipCheckpointMissedSendsNothing` (Task 7).
7. **Every new hash is in the real image's native map at the map's RVA.** Test: `NativeDb.Ws2HashesInRealImageMap` (Task 1, extended by each task).

## File Structure

| File | Responsibility |
|---|---|
| `src/features/hashes.h` | new Worldsmith-named hashes and constants (map 1.1) |
| `src/features/self.cpp` | Bulletproof, Fireproof, Explosion-proof, Stagger-proof, No fall damage, Fast health regen; No clip, No clip speed |
| `src/features/self_logic.h` (new, header-only) | `ProofMask` |
| `src/features/noclip.{h,cpp}` (new) | pure `NoclipStep`, `NoclipLandZ`, `kNoclipSpeedMps` |
| `src/core/drive_input.{h,cpp}`, `src/core/input.cpp` | `FlyInput`, `RawFly`, `MapFlyInput`, `PublishFlyInput`, `LatestFlyInput` |
| `src/features/weapon.cpp` | Explosive ammo; Explosive bullets' reason |
| `src/features/wanted.cpp`, `src/features/wanted_logic.h` (new) | clear heat, Suspect stars, Lock suspect stars; `kCrimeTiers`, `TierOf` |
| `src/features/vehicle.cpp`, `src/features/vehicle_logic.h` (new) | Lock doors, Indicators, Auto-repair; `LockValue` |
| `src/features/teleport.{h,cpp}` | Teleport to objective, Go back; `BackSpot`; `Teleporter::PutHeld` |
| `src/features/script_task.{h,cpp}` | `TaskTypeRecord`, `OwnedTypeRecord` |
| `src/features/missions.{h,cpp}` (new) | Misc Menu > Missions & cutscenes: `CutsceneSkip`, `FailSkip`, Skip checkpoint |
| `src/features/features.cpp`, `CMakeLists.txt`, `tests/CMakeLists.txt` | register `AddMissionsMenu`; new sources and tests |
| `tests/features_test.cpp`, `character_test.cpp`, `vehicle_test.cpp`, `teleport_test.cpp`, `drive_input_test.cpp`, `script_task_test.cpp`, `nativedb_test.cpp`, `row_counts_test.cpp`; new `noclip_test.cpp`, `missions_test.cpp` | tests |

---

### Task 1: Self: damage proofs, Stagger-proof, No fall damage, Fast health regen

**Files:**
- Modify: `src/features/hashes.h`, `src/features/self.cpp`.
- Create: `src/features/self_logic.h`.
- Test: `tests/features_test.cpp`, `tests/nativedb_test.cpp`.

**Interfaces:**
```cpp
// hashes.h, Worldsmith section ("Phase 2 (ws2): Self", toggles.rs)
inline constexpr uint64_t SET_ENTITY_PROOFS = 0x9076F4470511F663;                     // (ped, mask, 0) [toggles.rs:700; 4]
inline constexpr uint64_t SET_RAGDOLL_BLOCKING_FLAGS = 0x988D727BD996A138;            // (ped, flags) [toggles.rs:758; 3]
inline constexpr uint64_t CLEAR_RAGDOLL_BLOCKING_FLAGS = 0x302FF5B42792EFE0;          // (ped, flags) [toggles.rs:1145; 3]
inline constexpr uint64_t SET_PED_CAN_RAGDOLL_FROM_PLAYER_IMPACT = 0x16F545DA2066C11A;  // (ped, on) [toggles.rs:759; 3]
inline constexpr uint64_t SET_PLAYER_DEFENSE_TYPE_MODIFIER = 0x1AC032FA6C0B6635;      // (player, type, f) [toggles.rs:673; 3]
inline constexpr uint64_t SET_PED_FALL_DAMAGE_SCALE = 0x904A2993EA9F3327;             // (ped, f) [toggles.rs:674; 3] NativeDB: SET_PED_EMISSIVE_SCALE (map 1.2)
inline constexpr uint64_t SET_PLAYER_HEALTH_RECHARGE_MULTIPLIER = 0x14308F2177663DBB; // (player, f) [toggles.rs:754; 2]
inline constexpr uint64_t kProofBullet = 1, kProofFire = 2, kProofExplosion = 4;      // toggles.rs:231-233
inline constexpr uint64_t kAllRagdollBlocks = 0x2F7F7;                                // toggles.rs:303
inline constexpr uint64_t kFallDamageType = 10;                                       // toggles.rs:307
inline constexpr float kFallScaleDefault = 15.0f, kRegenMult = 8.0f;                  // toggles.rs:308, :310
inline constexpr uint32_t kWsSlowTickMs = 1000;                                       // toggles.rs:482-489 slow_due
// self_logic.h
constexpr uint64_t ProofMask(bool bullet, bool fire, bool explosion);
```
Rows: append to Self Menu > Health & body, after the existing rows, in this order: "Bulletproof", "Fireproof", "Explosion-proof", "Stagger-proof", "No fall damage", "Fast health regen". Keys `healthBodyBulletproof`, `healthBodyFireproof`, `healthBodyExplosionProof`, `healthBodyStaggerProof`, `healthBodyNoFallDamage`, `healthBodyFastHealthRegen`. Each has `tick_ms = kWsSlowTickMs` and re-sends its on call.

- [ ] **Step 0: Record the baseline.** Run the build command. Expected: `100% tests passed` with 1042 tests.
- [ ] **Step 1: Write the failing tests** (fake game: ped {0x11, 0x22}, player 0x7; a float slot is its bits).
  - `SelfLogic.ProofMaskBits`: `ProofMask(1,0,0) == 1`, `(0,1,0) == 2`, `(0,0,1) == 4`, `(1,1,1) == 7`, `(0,0,0) == 0`.
  - `SelfMenu.ProofRowsShareOneMask`:
    - Bulletproof on: one SET_ENTITY_PROOFS `{0x11, 0x22, 1, 0}`;
    - Fireproof on: `{0x11, 0x22, 3, 0}`;
    - Bulletproof off: `{0x11, 0x22, 2, 0}`;
    - Fireproof off: `{0x11, 0x22, 0, 0}`.
  - `SelfMenu.ProofsReassertEverySecond`: with Explosion-proof on, `Tick(1000)` re-sends `{0x11, 0x22, 4, 0}`, and `Tick(1500)` sends nothing.
  - `SelfMenu.StaggerProofBlocksAndGivesBack`:
    - on: SET_RAGDOLL_BLOCKING_FLAGS `{0x11, 0x22, 0x2F7F7}`, then SET_PED_CAN_RAGDOLL_FROM_PLAYER_IMPACT `{0x11, 0x22, 0}`;
    - off: CLEAR_RAGDOLL_BLOCKING_FLAGS `{0x11, 0x22, 0x2F7F7}`, then impact `{0x11, 0x22, 1}`.
  - `SelfMenu.NoFallDamageZeroesTheModifierAndScale`:
    - on: GET_PLAYER_INDEX, SET_PLAYER_DEFENSE_TYPE_MODIFIER `{0x7, 10, 0x00000000}`, SET_PED_FALL_DAMAGE_SCALE `{0x11, 0x22, 0xBF800000}`;
    - off: SET_PED_FALL_DAMAGE_SCALE `{0x11, 0x22, 0x41700000}`, then the modifier `{0x7, 10, 0x3F800000}`.
  - `SelfMenu.FastHealthRegenSetsEightAndGivesBackOne`: on `{0x7, 0x41000000}`; off `{0x7, 0x3F800000}`.
  - `SelfMenu.Ws2OffValuesOnlyAfterThisSessionsOn`:
    - each of the 6 rows loaded off from settings (`Toggle(id, false)` first): `r.Calls()` is empty;
    - each switched on, then `ResetAll`: exactly one off call set per row;
    - a second `ResetAll` sends nothing.
  - `SelfMenu.Ws2RowsWithNoPlayerMakeNoCall`: ped {0, 0} sends nothing but PLAYER_PED_ID.
  - Update `SelfMenu.RowsAreLeonidasInLeonidasOrder`: size **68**; `row(68).label == "Delete clones"`. The Health & body page ends with the 6 labels above.
  - `NativeDb.Ws2HashesInRealImageMap` (`tests/nativedb_test.cpp`, the PE loading of `UsedHashesInRealImageMap`; skips without the image): `map.at(h)` for each, `{SET_ENTITY_PROOFS, 0x3c14ac0}`, `{SET_RAGDOLL_BLOCKING_FLAGS, 0x4bdb3b0}`, `{CLEAR_RAGDOLL_BLOCKING_FLAGS, 0x4bc8860}`, `{SET_PED_CAN_RAGDOLL_FROM_PLAYER_IMPACT, 0x4bd8330}`, `{SET_PLAYER_DEFENSE_TYPE_MODIFIER, 0x4507db0}`, `{SET_PED_FALL_DAMAGE_SCALE, 0x4bd8cd0}`, `{SET_PLAYER_HEALTH_RECHARGE_MULTIPLIER, 0x4507fd0}`. Factor the loader into a file-local `std::optional<NativeMap> RealImageMap()`; each later task adds its pairs here.
  - `NativeDb.Ws2FallDamageScaleEntryIsTheKnownConflict` (skips without the DB): the entry for 0x904A2993EA9F3327 has name `SET_PED_EMISSIVE_SCALE`, confidence `inferred-medium`, argc 3. A NativeDB update that changes it is caught (map 1.2).
- [ ] **Step 2: Run the build.** Expected: FAIL (`self_logic.h` not found, unknown hashes).
- [ ] **Step 3: Implement.**
  - `SelfState` gets `proofs_sent`, `stagger_set`, `fall_set` and `regen_set`, plus the three proof flags.
  - The proof rows' apply sets their flag. It sends `ProofMask(...)` when the mask is not 0, or when `proofs_sent` holds; `proofs_sent` becomes `mask != 0`.
  - The tick re-sends the current mask.
  - Header comment `// from worldsmith by worldsmithh (toggles.rs)`.
- [ ] **Step 4: Run the build.** Expected: all pass. `Ws2HashesInRealImageMap` runs, and does not skip.
- [ ] **Step 5: Commit.**
  ```bash
  git add src/features/hashes.h src/features/self.cpp src/features/self_logic.h tests/features_test.cpp tests/nativedb_test.cpp
  git commit -m "feat(self): proofs, stagger-proof, no fall damage, fast regen (worldsmith toggles)"
  ```

### Task 2: Weapon: Explosive ammo

**Files:** Modify `src/features/hashes.h`, `src/features/weapon.cpp`. Test: `tests/features_test.cpp`, `tests/nativedb_test.cpp`.

**Interfaces:**
```cpp
inline constexpr uint64_t SET_EXPLOSIVE_AMMO = 0xFC2FB742A0E6A6F3;  // (player, on) [toggles.rs:740; 2]
```
Row: a new toggle "Explosive ammo", key `bulletsExplosiveAmmo`, in Weapon Menu > Bullets right after "Explosive bullets". It copies the "Fire ammo (hit point burns)" pattern: apply `(player, on)`, re-sent every `kWsSlowTickMs`. "Explosive bullets" stays greyed, with a new reason: `"its 29 explosion types need explosion ids that have no source on this build; Bullets > Explosive ammo is worldsmith's on / off version"`.

- [ ] **Step 1: Write the failing tests.**
  - `WeaponMenu.ExplosiveAmmoIsWorldsmithsToggle`:
    - on: GET_PLAYER_INDEX, then SET_EXPLOSIVE_AMMO `{0x7, 1}`;
    - `Tick(1000)` re-sends `{0x7, 1}`;
    - off: `{0x7, 0}`;
    - loaded off, it sends nothing.
  - Update `WeaponMenu.RowsAreLeonidasInLeonidasOrder`:
    - size `64u + 111u`;
    - the Bullets page starts `Na("Explosive bullets"), "Explosive ammo", Na("One shot kill")`.
  - Update `WeaponMenu.ConfigKeys...` (the test at features_test.cpp:1064): add `"Explosive ammo" -> "bulletsExplosiveAmmo"`.
  - `NativeDb.Ws2HashesInRealImageMap`: add `{SET_EXPLOSIVE_AMMO, 0x3e90510}`.
- [ ] **Step 2: Run the build.** Expected: FAIL.
- [ ] **Step 3: Implement**, with the comment `// from worldsmith by worldsmithh (toggles.rs)`.
- [ ] **Step 4: Run the build.** Expected: all pass.
- [ ] **Step 5: Commit.**
  ```bash
  git add src/features/hashes.h src/features/weapon.cpp tests/features_test.cpp tests/nativedb_test.cpp
  git commit -m "feat(weapon): explosive ammo (worldsmith toggles)"
  ```

### Task 3: Noclip (+ speed) with the fly input

**Files:**
- Create: `src/features/noclip.h`, `src/features/noclip.cpp`, `tests/noclip_test.cpp`.
- Modify: `src/core/drive_input.h`, `src/core/drive_input.cpp`, `src/core/input.cpp`, `src/features/hashes.h`, `src/features/self.cpp`, `CMakeLists.txt`, `tests/CMakeLists.txt`.
- Test: `tests/drive_input_test.cpp`, `tests/features_test.cpp`, `tests/nativedb_test.cpp`.

**Interfaces:**
```cpp
// drive_input.h
struct FlyInput { float fwd = 0, side = 0, up = 0; bool fast = false; };   // each axis -1..1
struct RawFly {
  int16_t lx = 0, ly = 0; uint16_t buttons = 0;                          // XINPUT left stick, buttons
  bool w = false, s = false, a = false, d = false, space = false, ctrl = false, shift = false;
};
inline constexpr uint16_t kPadFlyDown = 0x0100;  // LB  (Leonida's label: L1 down)
inline constexpr uint16_t kPadFlyUp = 0x0200;    // RB  (R1 up)
inline constexpr uint16_t kPadFlyFast = 0x0040;  // L3  (L3 fast)
FlyInput MapFlyInput(const RawFly& raw);         // stick past kStickDeadZone, rescaled; a held key wins its axis
void PublishFlyInput(const FlyInput& in);        // input.cpp publishes {} while the menu is open or unfocused
FlyInput LatestFlyInput();
// noclip.h  (from worldsmith by worldsmithh (toggles.rs))
struct V3 { float x = 0, y = 0, z = 0; };
inline constexpr float kNoclipSpeedMps[] = {4.0f, 12.0f, 24.0f, 48.0f, 90.0f};  // Slow..Max; 12 = FLY_MPS :1290, 90 = values.rs:145
inline constexpr float kNoclipMaxDt = 0.1f, kNoclipFastMult = 3.0f;              // toggles.rs:1301, :1322
std::optional<V3> NoclipStep(V3 p, float pitch, float yaw, const FlyInput& in, float mps, float dt);  // nullopt: no input
float NoclipLandZ(float ground_z, std::optional<float> model_min_z);              // ground - min_z + 0.1; 1.1 above when unknown
// hashes.h
inline constexpr uint64_t GET_GAMEPLAY_CAM_ROT = 0xA7D6A859FDAD2D4A;          // (2) -> vector [toggles.rs:1311; 1]
inline constexpr uint64_t SET_ENTITY_COLLISION = 0xF6BAC47309907DF6;          // (e, on, 0, 0) [toggles.rs:1295; 5]
inline constexpr uint64_t SET_ENTITY_COORDS_NO_OFFSET = 0x53E25C7ADC65CCAE;   // (e, vec, 0, 1, 1, -1.0f) [toggles.rs:1327; 8]
inline constexpr uint64_t GET_MODEL_DIMENSIONS = 0x2FAB58182347222A;          // (model, &lo, &hi) [toggles.rs dims; 3]
```
Rows: fill the existing "No clip (L1/R1 down/up, L3 fast)" (no key) and "No clip speed" (`movementNoClipSpeed`, options unchanged, default 1 = Normal). The toggle has `tick_ms = 0`. Each tick:
- `e` = GET_VEHICLE_PED_IS_USING when not null, else the ped;
- if `e` differs from the held entity, the held one is let go first;
- hold `e`: FREEZE (e, 1), then SET_ENTITY_COLLISION (e, 0, 0, 0);
- read the camera rotation, then SET_ENTITY_HEADING (e, yaw);
- dt comes from GET_GAME_TIMER (the Drift pattern);
- `NoclipStep`, then SET_ENTITY_COORDS_NO_OFFSET.

Off and ResetAll land the entity, using `toggles.rs:1331-1350` land.

- [ ] **Step 1: Write the failing tests.**
  - `FlyInput.KeysGiveFullAxes`:
    - `w` gives fwd 1, `s` fwd -1, `d` side 1, `a` side -1;
    - `space` gives up 1, `ctrl` up -1;
    - `shift` gives fast.
  - `FlyInput.PadStickPastTheDeadZoneAndShoulders`:
    - `ly` 32767 gives fwd 1.0f, and `ly` 7000 gives 0;
    - LB gives up -1, RB up 1, both 0;
    - buttons 0x0040 give fast.
  - `FlyInput.PublishedIsReadBack`.
  - `Noclip.ForwardAtYawZeroIsPlusY`: p {0, 0, 0}, pitch 0, yaw 0, fwd 1, mps 12, dt 0.1 gives {0, 1.2, 0} (`EXPECT_NEAR` 1e-5).
  - `Noclip.QuarterTurnForwardIsMinusX`: yaw pi/2 gives {-1.2, 0, 0}.
  - `Noclip.PitchUpClimbs`: pitch pi/2, fwd 1 gives z 1.2, and x and y 0.
  - `Noclip.FastTriplesAndDtIsCapped`: fast, dt 0.5 gives y 3.6.
  - `Noclip.SideAndUp`: side 1 at yaw 0 gives x 1.2; up 1 gives z 1.2.
  - `Noclip.NoInputNoMove`: an all-zero input gives `nullopt`.
  - `Noclip.LandZ`: `NoclipLandZ(10, -0.9f) == 11.0f`; `NoclipLandZ(10, nullopt) == 11.1f` (NEAR 1e-5).
  - `Noclip.SpeedsAreTheListOrder`: `kNoclipSpeedMps == {4, 12, 24, 48, 90}`.
  - `SelfMenu.NoClipHoldsTurnsAndFlies`. FakeGame gets `cam_rot`, `coords`, `timer` and `vehicle`. With cam rot {0, 0, 0}, coords {1, 2, 3}, timer 1000 then 1100, and `PublishFlyInput({.fwd = 1})`, the first tick sends:
    - FREEZE `{0x11, 0x22, 1}`;
    - SET_ENTITY_COLLISION `{0x11, 0x22, 0, 0, 0}`;
    - GET_GAMEPLAY_CAM_ROT `{2}`;
    - SET_ENTITY_HEADING `{0x11, 0x22, 0}`;
    - no move (dt 0 on the first sample).

    The second tick sends SET_ENTITY_COORDS_NO_OFFSET with slots `{0x11, 0x22, <x=1, y=3.2 packed>, <z=3 packed>, 0, 1, 1, 0xBF800000}`.
  - `SelfMenu.NoClipSpeedListPicksTheMps`: "No clip speed" at index 4, with the same samples, moves y by 9.0.
  - `SelfMenu.NoClipMenuOpenOnlyHolds`: with `PublishFlyInput({})`, there is no SET_ENTITY_COORDS_NO_OFFSET.
  - `SelfMenu.NoClipResetAllLands`. Ground z 10 comes from GET_GROUND_Z_AND_NORMAL; GET_MODEL_DIMENSIONS writes a min z of -1.0. Calls:
    - FREEZE `{.., 0}`;
    - collision `{.., 1, 0, 0}`;
    - SET_ENTITY_COORDS_NO_OFFSET at z 11.1;
    - no SET_VEHICLE_ON_GROUND_PROPERLY for a ped.
  - `SelfMenu.NoClipLetsTheOldEntityGoWhenTheCarChanges`: after the vehicle becomes {0x33, 0x44}:
    - FREEZE `{0x11, 0x22, 0}` and collision `{0x11, 0x22, 1, 0, 0}`;
    - then FREEZE `{0x33, 0x44, 1}`.

    On landing the car gets SET_VEHICLE_ON_GROUND_PROPERLY `{0x33, 0x44, 0, 0, 0}`.
  - Update `SelfMenu.UnavailableRowsCarryTheirReason`: drop both noclip rows. Update `SelfMenu.SliderAndListShapesFollowLeonida` if it asserts availability.
  - `NativeDb.Ws2HashesInRealImageMap`: add `{GET_GAMEPLAY_CAM_ROT, 0x3cd1fc0}`, `{SET_ENTITY_COLLISION, 0x3c134d0}`, `{SET_ENTITY_COORDS_NO_OFFSET, 0x3c136d0}` and `{GET_MODEL_DIMENSIONS, 0x3e867b0}`.
- [ ] **Step 2: Run the build.** Expected: FAIL.
- [ ] **Step 3: Implement.**
  - `input.cpp`: add `PublishFly(focused)` next to `PublishDrive`, with the same neutral rule. It reads `g_pad_state.sThumbLX` / `sThumbLY` / `wButtons` and `GetAsyncKeyState` for W, A, S, D, VK_SPACE, VK_CONTROL and VK_SHIFT.
  - `noclip.cpp`: WS's vectors, `f3 = {-sin(yaw)cos(pitch), cos(yaw)cos(pitch), sin(pitch)}` and `r3 = {cos(yaw), sin(yaw), 0}`.
  - The noclip state (the held entity, the last timer) lives in `SelfState`.
- [ ] **Step 4: Run the build.** Expected: all pass, including `DriveInput.*` unchanged.
- [ ] **Step 5: Commit.**
  ```bash
  git add src/core/drive_input.h src/core/drive_input.cpp src/core/input.cpp src/features/noclip.h src/features/noclip.cpp src/features/hashes.h src/features/self.cpp CMakeLists.txt tests/CMakeLists.txt tests/noclip_test.cpp tests/drive_input_test.cpp tests/features_test.cpp tests/nativedb_test.cpp
  git commit -m "feat(self): no clip and no clip speed (worldsmith fly / land)"
  ```

### Task 4: Wanted: clear heat, Suspect stars, Lock suspect stars

**Files:**
- Modify: `src/features/hashes.h`, `src/features/wanted.cpp`.
- Create: `src/features/wanted_logic.h`.
- Test: `tests/character_test.cpp` (the `WantedLevelMenu.*` tests), `tests/nativedb_test.cpp`.

**Interfaces:**
```cpp
// hashes.h: the 16 natives of map 1.1 rows "Clear heat" (CLEAR_PLAYER_WANTED_LEVEL exists) and _SET_FACTION_STANDING_FOR_ENTITY,
// each `// (<args>) [wanted.rs:<line>; <argc>]`, plus:
inline constexpr uint64_t kLawFaction = 0x11CA4541;  // joaat("law") [wanted.rs:120]
// wanted_logic.h  (from worldsmith by worldsmithh (wanted.rs))
inline constexpr uint32_t kCrimeTiers[7] = {0, 0xDCE6E966, 0xB846A9F9, 0x79899614, 0x622EEB4E, 0x5D81EFFB, 0x9326A70C};  // :174
constexpr int TierOf(uint32_t standing);  // index in kCrimeTiers; 0 for an unknown value (wanted.rs:177-180)
// wanted.cpp (file-local, testable through AddWantedLevelMenu(reg, bool saved_progress_approved))
inline constexpr bool kWs2SavedProgressApproved = false;
```
Rows:
- **"Clear wanted level"** (existing): approved, it runs `wanted.rs:132-172` `clear_all`, then logs the remaining heat. Unapproved, it stays as today.
- **"Suspect stars"** (new): a Cross-action list `{"0" … "6"}`, right after "Set wanted stars", no key. It runs `set_crime_tier` (`:182-188`), and sets the lock target if Lock is on.
- **"Lock suspect stars"** (new): a toggle, key `wantedLevelLockSuspectStars`, right after "Suspect stars", `tick_ms = kWsSlowTickMs`. The first tick reads the tier; each later tick re-sets it when `TierOf(read)` differs (`toggles.rs:683-689`). Off stops it.

Unapproved, both new rows are added greyed, with the reason `"changes saved progress (law standing); …"`.

- [ ] **Step 1: Write the failing tests.**
  - `WantedLogic.TierOfKnownAndUnknown`: `TierOf(0) == 0`, `TierOf(0x79899614) == 3`, `TierOf(0x9326A70C) == 6`, `TierOf(0x12345678) == 0`.
  - `WantedLevelMenu.ClearWantedLevelRunsWorldsmithsClearAllInOrder` (approved). The fake gives incident id 5, IS_INCIDENT_VALID true, law faction 0x22222222 and vehicle {0x33, 0x44}. The hashes and slots in order:
    0. `records()` before (wanted.rs:121-126): `_HAS_ENTITY_CRIMES_FOR_FACTION_TYPE {0x11,0x22,0,0,0,1}`, then `{0x11,0x22,4,0,0,1}`, then `_GET_FACTION_STANDING_FOR_ENTITY {0x11,0x22,0x11CA4541,0x11,0x22,1}`;
    1. `_GET_WANTED_INCIDENT_FOR_PED {0x11,0x22,0,0}`;
    2. `IS_INCIDENT_VALID {5,0}`;
    3. `DELETE_INCIDENT {5}`;
    4. `CLEAR_PLAYER_WANTED_LEVEL {0x11,0x22}`;
    5. `_CLEAR_PED_LAW_RECORDS_FOR_FACTION {0x11,0x22,0x11CA4541,0,1}`;
    6. `_DISCARD_CRIMES_OF_PED {0x11,0x22}`;
    7. `_CLEAR_PED_CRIMES_FOR_FACTION {0x11,0x22,0x11CA4541,0,0}`;
    8. `_GET_LAW_FACTION_OF_PED {0,0}`;
    9. `_CLEAR_PED_CRIMES_FOR_FACTION {0x11,0x22,0x22222222,0,0}`;
    10. `GET_VEHICLE_PED_IS_USING {0x11,0x22,0}`;
    11. `_ABSOLVE_PED_CRIMES {0x11,0x22,c,0,0}` for c = 0..4;
    12. the same `{0x33,0x44,c,0,0}` for c = 0..4;
    13. `_CLEAR_PED_CRIMES_FOR_FACTION {0x33,0x44,0x11CA4541,0,0}`;
    14. `_CLEAR_CRIME_RECORD_FOR_PED {0x11,0x22,1}`, then `{0x11,0x22,0}`;
    15. `_CLEAR_PED_LAW_JURISDICTION {0x11,0x22,0x11CA4541}`;
    16. `_ABSOLVE_PED_RECOGNITION {0x11,0x22,0x11CA4541,0x11,0x22}`;
    17. `_ABSOLVE_PED_FROM_WITNESSES {0x11,0x22,0,0}`;
    18. `RESET_WANTED_LEVEL_DIFFICULTY {0x11,0x22}`;
    19. `_CLEAR_ACTIVE_STUNT_JUMP {}`;
    20. `CANCEL_ALL_POLICE_REPORTS {}`;
    21. `records()` after: the same three reads as step 0.

    An incident id of -1, or IS_INCIDENT_VALID false, sends no DELETE_INCIDENT.

    This list was checked against `wanted.rs:132-172`; re-check it before writing the test. Where the source and this list differ, the source wins.
  - `WantedLevelMenu.ClearWantedLevelSkipsTheSameLawFactionAndNoCar`: with law faction 0x11CA4541 and no vehicle, there is no second faction clear and no vehicle absolve.
  - `WantedLevelMenu.ClearWantedLevelUnapprovedIsTheSingleCall`: the existing `ClearWantedLevelClearsThePlayersPed` expectations, unchanged.
  - `WantedLevelMenu.SuspectStarsSetsTheTier` (approved):
    - pick 3: `_CLEAR_PED_CRIMES_FOR_FACTION {0x11,0x22,0x11CA4541,0,0}`, then `_SET_FACTION_STANDING_FOR_ENTITY {0x11,0x22,0x11CA4541,0x11,0x22,0x79899614,1,1,0xBF800000,0}` (the float is -1.0f);
    - pick 0: only the clear.
  - `WantedLevelMenu.LockSuspectStarsHoldsTheTierItFound` (approved). The fake's standing reads 0xB846A9F9 (tier 2):
    - the first tick only reads;
    - then the standing reads 0 and `Tick(1000)` re-sets tier 2 (`0xB846A9F9`);
    - `Tick(1500)` sends nothing;
    - off: no call.
  - `WantedLevelMenu.SuspectRowsUnapprovedAreGreyedWithTheSavedProgressReason`.
  - Update `WantedLevelMenu.RowsAreLeonidasInLeonidasOrder` / `ShapesAreTheMenuImages`: size 12, with the two rows after "Set wanted stars". Update `ResetAllSwitchesEveryRowOffAndLeavesTheGamesCap`: Lock suspect stars sends nothing on reset.
  - Fix the `kNoCrimeNative` text: Lock suspect stars is a native row now.
  - `NativeDb.Ws2HashesInRealImageMap`: add the 17 pairs of map 1.1, from `_HAS_ENTITY_CRIMES_FOR_FACTION_TYPE` 0x3c1b020 to `_SET_FACTION_STANDING_FOR_ENTITY` 0x3c15210. `_HAS_ENTITY_CRIMES_FOR_FACTION_TYPE` and `_GET_FACTION_STANDING_FOR_ENTITY` only read (`records()`, `crime_tier`).
- [ ] **Step 2: Run the build.** Expected: FAIL.
- [ ] **Step 3: Implement**, with the comment `// from worldsmith by worldsmithh (wanted.rs, toggles.rs)`. The log line follows WS's result text (wanted.rs:168): `wanted: cleared (records <hex> -> <hex>, law standing <hex> -> <hex>)`.
- [ ] **Step 4: Run the build.** Expected: all pass.
- [ ] **Step 5: Commit.**
  ```bash
  git add src/features/hashes.h src/features/wanted.cpp src/features/wanted_logic.h tests/character_test.cpp tests/nativedb_test.cpp
  git commit -m "feat(wanted): worldsmith clear heat and suspect stars, behind the saved-progress gate"
  ```

### Task 5: Vehicle: Lock doors, Indicators (hazards), Auto-repair

**Files:**
- Modify: `src/features/hashes.h`, `src/features/vehicle.cpp`.
- Create: `src/features/vehicle_logic.h`.
- Test: `tests/vehicle_test.cpp`, `tests/nativedb_test.cpp`.

**Interfaces:**
```cpp
inline constexpr uint64_t GET_VEHICLE_DOOR_LOCK_STATUS = 0xB0DB962C379802EB;  // (car) -> u32 [menu.rs:1455; 2]
inline constexpr uint64_t SET_VEHICLE_DOORS_LOCKED = 0xF8A2AA2669087595;      // (car, 1 | 2) [menu.rs:1456 DOORS_LOCKED; 3]
inline constexpr uint64_t SET_VEHICLE_INDICATOR_LIGHTS = 0x1561A233A564614A;  // (car, side, on) [car.rs:79; 4]
// vehicle_logic.h  (from worldsmith by worldsmithh (menu.rs))
inline constexpr float kLockReachM = 3.0f;               // menu.rs:1449 nearest_vehicle(g, 3.0)
constexpr int LockValue(bool in_car, float dist_m);      // in car: 2; on foot: dist <= 3 -> 1, else 2
```
Rows:
- **"Lock doors"** (`vehicleLockDoors`), filled as a partial port. Every 500 ms it takes `CurrentOrLast(st)`. It reads GET_VEHICLE_DOOR_LOCK_STATUS and sends `LockValue` only when the status differs (`status > 1` means locked). Off sends `(car, 1)` once, to the car it locked, if it still exists.
- **"Indicators"** {Off, Hazards, Left, Right} (`extrasIndicators`):
  - Hazards: both sides on (`car.rs:75-88`), re-sent every `kReapplyMs` to `MyCar`;
  - Off, or a switch away from Hazards: both sides 0, to the car it lit;
  - Left / Right log `indicators: which side index is left is not identified on this build` and send nothing.
- **"Auto-repair"** (`vehicleAutoRepair`, new, right after "Repair vehicle"): `tick_ms = kWsSlowTickMs`, SET_VEHICLE_FIXED on `MyCar(st)`. Off sends nothing.

- [ ] **Step 1: Write the failing tests.**
  - `VehicleLogic.LockValue`: `LockValue(true, 50) == 2`, `(false, 2.9f) == 1`, `(false, 3.0f) == 1`, `(false, 3.1f) == 2`.
  - `VehicleMenu.LockDoorsLocksInTheCarAndUnlocksNearOnFoot`:
    - in car {0x33, 0x44} with status 1, a tick sends `{0x33,0x44,2}`;
    - on foot at 2 m with status 2, it sends `{0x33,0x44,1}`;
    - at 10 m with status 1, it sends `{0x33,0x44,2}`;
    - with status already 2 at 10 m, it sends no SET.
  - `VehicleMenu.LockDoorsOffUnlocksTheCarItLockedOnce`: off sends `{0x33,0x44,1}` once; a second ResetAll sends nothing; with no car locked, off sends nothing.
  - `VehicleMenu.IndicatorsHazardsLightsBothSides`: pick 1 sends `{0x33,0x44,0,1}` and `{0x33,0x44,1,1}`.
  - `VehicleMenu.IndicatorsOffGoesToTheCarItLit`:
    - lit on {0x33, 0x44}; the player then drives {0x55, 0x66};
    - pick 0 sends `{0x33,0x44,0,0}` and `{0x33,0x44,1,0}` only.
  - `VehicleMenu.IndicatorsLeftRightSendNothing`.
  - `VehicleMenu.AutoRepairFixesTheCarEverySecond`:
    - on sends SET_VEHICLE_FIXED `{0x33,0x44}`;
    - `Tick(1000)` repeats it, `Tick(1500)` sends nothing;
    - with no car, nothing.
  - Update `VehicleMenu.RowsAreLeonidasInLeonidasOrder`:
    - size 134;
    - the top page has `"Repair vehicle", "Auto-repair", …` and `"Lock doors"` without `Na`;
    - Extras has `"Indicators"` without `Na`.
  - Update `row_counts` in Task 8.
  - `NativeDb.Ws2HashesInRealImageMap`: add `{GET_VEHICLE_DOOR_LOCK_STATUS, 0x4a86480}`, `{SET_VEHICLE_DOORS_LOCKED, 0x4a92fe0}` and `{SET_VEHICLE_INDICATOR_LIGHTS, 0x4a938a0}`.
- [ ] **Step 2: Run the build.** Expected: FAIL.
- [ ] **Step 3: Implement.** `VehicleState` gets `locked_car`, `lit_car` and `lock_due`. The comment is `// from worldsmith by worldsmithh (menu.rs, car.rs, toggles.rs)`. Each row's comment names what is partial: Leonida's grace period and distance table are not ported.
- [ ] **Step 4: Run the build.** Expected: all pass.
- [ ] **Step 5: Commit.**
  ```bash
  git add src/features/hashes.h src/features/vehicle.cpp src/features/vehicle_logic.h tests/vehicle_test.cpp tests/nativedb_test.cpp
  git commit -m "feat(vehicle): lock doors, hazard lights, auto-repair (worldsmith menu / car / toggles)"
  ```

### Task 6: Teleport: Teleport to objective, Go back / forward

**Files:** Modify `src/features/hashes.h`, `src/features/teleport.h`, `src/features/teleport.cpp`. Test: `tests/teleport_test.cpp`, `tests/nativedb_test.cpp`.

**Interfaces:**
```cpp
inline constexpr uint64_t GET_LAST_END_POINT_OF_ROUTE_IN_GPS_SLOT = 0x249A764B1F4692DB;  // (slot, &dist, &at[4], &dir[4], 1) [spawn.rs:944; 5]
inline constexpr float kRouteEndDistIn = -0.001f;                                         // spawn.rs:944
// teleport.h  (from worldsmith by worldsmithh (menu.rs, spawn.rs))
struct BackSpot {
  std::optional<V3> spot; bool backed = false;
  void Left(V3 from);                         // menu.rs:1811 left(): spot = from, backed = false
  std::optional<V3> GoBack(V3 here);          // menu.rs:1855: target spot + 0.3 z; Left(here); backed = !was
};
std::optional<V3> RouteEnd(const std::function<bool(uint64_t)>& has_route,
                           const std::function<std::optional<V3>(uint64_t)>& end_of);   // spawn.rs:937-950
class Teleporter { … void PutHeld(V3 at); BackSpot& Back(); };  // menu.rs:1840 put: place, freeze, 2 s, place, unfreeze
```
- **"Teleport to objective"** (filled): `RouteEnd` over `kMissionGpsSlots`. `end_of` calls the native with our own buffers (`float dist = -0.001f; float at[4]; float dir[4]`). The result is refused unless x, y and z are finite and not all 0. It then goes through `ToMapPoint(x, y)`. With no route it logs `teleport: no mission route on the GPS`.
- **"Go back to where I was (again: forward)"** (new, right after "Teleport to objective", no key): `GoBack(carried position)`, then `PutHeld`. With no spot it logs `teleport: no teleport to go back from yet`.
- `ToMapPoint`, `Place` and `PutHeld` call `Back().Left(carried position)` before moving.

- [ ] **Step 1: Write the failing tests.**
  - `BackSpot.GoBackThenForward`:
    - `Left({1,2,3})`;
    - `GoBack({100,200,30})` gives `{1,2,3.3}`, then `spot == {100,200,30}` and `backed`;
    - `GoBack({1,2,3.3})` gives `{100,200,30.3}`, then `spot == {1,2,3.3}` and `!backed`.
  - `BackSpot.NothingBeforeTheFirstTeleport`: `GoBack(any)` gives `nullopt`.
  - `BackSpot.ANewTeleportClearsBacked`: after a GoBack, `Left(x)` sets `backed == false`.
  - `RouteEnd.FirstSlotWithARouteAndAFiniteNonZeroEnd`:
    - slots 1 and 3 have routes; the end of 1 is {0,0,0} (refused), the end of 3 is {5,6,7}: gives {5,6,7};
    - a NaN x is refused;
    - with no routes: `nullopt`.
  - `TeleportMenu.TeleportToObjectiveGoesToTheRouteEnd`: the fake has slot 2 routed, at {500, 600, 20}. The sequence is HAS_ROUTE_IN_GPS_SLOT `{1}`, `{2}`, then GET_LAST_END_POINT_OF_ROUTE_IN_GPS_SLOT slots `{2, &dist, &at, &dir, 1}`, where `*(float*)slot1 == -0.001f` at call time. After it come the existing waypoint-teleport calls with x 500 and y 600.
  - `TeleportMenu.GoBackUsesTheSpotBeforeTheLastTeleport`: a waypoint teleport from {1,2,3}, then Go back:
    - SET_ENTITY_COORDS to {1,2,3.3}, then FREEZE 1;
    - after `After(2000)`: SET_ENTITY_COORDS again, then FREEZE 0.
  - Replace `TeleportMenu.TeleportToObjectiveNamesTheGpsSlotNativeAndOnlyTheRouteEndReaderIsUnnamed` with the above. Update `RowsAreLeonidasInLeonidasOrder`:
    - size + 1;
    - the page is `"Teleport to waypoint", "Auto teleport to waypoint", "Teleport to objective", "Go back to where I was (again: forward)", …`.
  - `NativeDb.Ws2HashesInRealImageMap`: add `{GET_LAST_END_POINT_OF_ROUTE_IN_GPS_SLOT, 0x3c0b660}` and `{HAS_ROUTE_IN_GPS_SLOT, 0x3c0d490}`.
- [ ] **Step 2: Run the build.** Expected: FAIL.
- [ ] **Step 3: Implement.** `PutHeld` reuses the settle machinery: `After(2000)`, and `Release` unfreezes on a newer teleport or on ResetAll.
- [ ] **Step 4: Run the build.** Expected: all pass, including every existing `Teleport.*` test.
- [ ] **Step 5: Commit.**
  ```bash
  git add src/features/hashes.h src/features/teleport.h src/features/teleport.cpp tests/teleport_test.cpp tests/nativedb_test.cpp
  git commit -m "feat(teleport): teleport to objective and go back / forward (worldsmith menu / spawn)"
  ```

### Task 7: Misc Menu > Missions & cutscenes: Skip cutscenes, Auto-skip on fail, Skip checkpoint

**Files:**
- Create: `src/features/missions.h`, `src/features/missions.cpp`, `tests/missions_test.cpp`.
- Modify: `src/features/hashes.h`, `src/features/script_task.h`, `src/features/script_task.cpp`, `src/features/features.cpp`, `src/features/features.h`, `CMakeLists.txt`, `tests/CMakeLists.txt`.
- Test: `tests/script_task_test.cpp`, `tests/nativedb_test.cpp`.

**Interfaces:**
```cpp
// hashes.h
inline constexpr uint64_t SET_CONTROL_VALUE_NEXT_FRAME = 0x045C4FA1175DA798;  // (control, action, f) [toggles.rs:828, mission.rs:87; 3]
inline constexpr uint64_t IS_PLAYER_BEING_ARRESTED = 0x9C3A7C8B37E7C516;      // (ped, 1) [mission.rs:67; 3] NativeDB guide-order-conflict (map 1.2)
inline constexpr uint64_t SUBMIT_SCRIPT_EVENT = 0xE220C2324E227F3C;           // (&payload, &type, &bits) [mission.rs:44; 3]
inline constexpr uint32_t kInputSkipCutscene = 0xCDC4E4E9;                    // toggles.rs:217
inline constexpr uint32_t kInputGameMenuOption = 0xFBD7B3E6;                  // mission.rs:56
inline constexpr uint64_t kMissionEventType = 0xB73A81DDDB2C9477;             // mission.rs:10
inline constexpr uint64_t kSkipStage = 4;                                     // mission.rs:11
inline constexpr size_t kEventPayloadBytes = 0x1b0;                           // mission.rs (old):37
inline constexpr uint64_t kEventRecordId = 0x18, kEventRecordSize = 0x70;     // mission.rs (old):35-36 (log only; id u32, size u16)
// script_task.h
uint64_t TaskTypeRecord(const TaskEnv& env, uint64_t type_hash);  // the record address TaskTypeToken finds; 0 none (scriptspawn.rs:57-60)
uint64_t OwnedTypeRecord(uint64_t type_hash);                     // the same over the process env (script thread)
// missions.h  (from worldsmith by worldsmithh (toggles.rs, mission.rs))
struct CutsceneSkip {                        // toggles.rs:816-833
  uint64_t at = 0;
  bool Press(bool playing, uint64_t now);    // playing: at = at ? at : now; press while (now - at) % 2500 < 2000; not playing: at = 0
};
struct FailPress { int control; };
struct FailSkip {                            // mission.rs:57-90
  static constexpr uint64_t kWindowMs = 30000, kFaded = 1ull << 63;
  uint64_t armed = 0;                         // ms | kFaded
  std::optional<FailPress> Step(bool failing, bool faded, uint64_t now);
};
void AddMissionsMenu(FeatureRegistry& reg, bool saved_progress_approved = kWs2SavedProgressApproved);
```
`FailSkip::Step` follows `mission.rs:66-90` exactly:
- `failing` and not armed: arm at `now`;
- armed past the window: disarm;
- `faded`: set kFaded;
- with kFaded, `t = (now - armed_ms) % 1000`: press when `t % 500 < 200`, with control `t < 500 ? 0 : 2`.

Rows, on page `{"Misc Menu", "Missions & cutscenes"}`:
- **"Skip cutscenes"** (`missionsCutscenesSkipCutscenes`): `tick_ms = 0`. Each tick runs IS_CUTSCENE_PLAYING, then `Press(…, NowMs())`, then `(0, kInputSkipCutscene, 1.0f)`.
- **"Auto-skip checkpoint on fail"** (`missionsCutscenesAutoSkipCheckpointOnFail`): `tick_ms = 0`. `failing` = IS_PED_DEAD_OR_DYING (ped, 1) or IS_PLAYER_BEING_ARRESTED (ped, 1). It presses `(control, kInputGameMenuOption, 1.0f)`. Off clears `armed`.
- **"Skip checkpoint"** (action, no key):
  - `Tasks().OnOwner(kMissionEventType, fn, missed)`;
  - `fn` does `rec = OwnedTypeRecord(kMissionEventType)`; with `rec == 0` it logs and returns;
  - it builds `uint64_t payload[0x1b0/8] = {4}`, `uint64_t tyo[3] = {0, 0, rec}`, `uint64_t bits = 1ull << (PlayerIndex() & 63)`;
  - it calls `CallCells(SUBMIT_SCRIPT_EVENT, {&payload, &tyo, &bits})`;
  - it logs `missions: skip sent (record <hex>, id <u32 at rec+0x18>, size <u16 at rec+0x70>)`, reading through the env;
  - `missed` logs `missions: no mission script owns the event (no mission running?)`.

  Greyed with `kNoScriptTask` when `!ScriptTasksAvailable()`.

Unapproved, Skip checkpoint and Auto-skip are greyed with the saved-progress reason.

- [ ] **Step 1: Write the failing tests.**
  - `ScriptTask.TypeRecordIsTheRecordHoldingTheTypeHash`:
    - `FakeTaskGame g{0xB73A81DDDB2C9477}`;
    - `TaskTypeRecord(g.Env(), 0xB73A81DDDB2C9477) == FakeTaskGame::kRecords + 1 * task_layout::kRecordSize` (= 0x70088);
    - an unknown type gives 0.
  - `CutsceneSkip.PressesTwoOfEveryTwoAndAHalfSeconds`:
    - `Press(true, 10000)` is true (at = 10000);
    - `Press(true, 11999)` is true, `Press(true, 12000)` false, `Press(true, 12499)` false, `Press(true, 12500)` true;
    - `Press(false, 13000)` is false and resets `at`;
    - `Press(true, 20000)` is true (at = 20000).
  - `FailSkip.ArmsOnFailPressesOnlyWhenFaded`:
    - `Step(true, false, 1000)` gives nullopt (armed 1000);
    - `Step(false, true, 1100)` sets faded: `t = 100`, so a press with control 0;
    - `Step(false, true, 1300)`: t 300, `300 % 500 = 300`, so nullopt;
    - `Step(false, true, 1600)`: t 600, `600 % 500 = 100 < 200`, so control 2;
    - `Step(false, true, 1800)`: t 800, so nullopt.
  - `FailSkip.WindowEndsAfterThirtySeconds`: arm at 1000; `Step(false, true, 31001)` gives nullopt, and armed is 0.
  - `FailSkip.NeverPressesWithoutAFail`: `Step(false, true, 5000)` gives nullopt.
  - `MissionsMenu.SkipCutscenesPressesWhilePlaying`: with the fake cutscene playing, a tick sends IS_CUTSCENE_PLAYING `{}`, then SET_CONTROL_VALUE_NEXT_FRAME `{0, 0xCDC4E4E9, 0x3F800000}`. Not playing, no SET call.
  - `MissionsMenu.AutoSkipPressesTheMenuOptionAfterADeathAndFade` (approved): dead, then faded, gives `{0, 0xFBD7B3E6, 0x3F800000}`.
  - `MissionsMenu.SkipCheckpointSubmitsOnTheOwnerThread` (approved; FakeTaskGame owning 0xB73A81DDDB2C9477; `SetTaskEnv(g.Env())`). Run, then Pump: one SUBMIT_SCRIPT_EVENT with 3 slots.
    - `*(uint64_t*)slot0 == 4`, and the next 0x1a8 bytes are 0;
    - `((uint64_t*)slot1)[2] == 0x70088`;
    - `*(uint64_t*)slot2 == 1ull << 7`.

    The pointed-to buffers are copied out inside the FakeInvoker.
  - `MissionsMenu.SkipCheckpointMissedSendsNothing`: with no owner, after 5001 ms there is no SUBMIT, and the miss is logged.
  - `MissionsMenu.RowsAndGates`:
    - the page labels are `{"Skip cutscenes", "Auto-skip checkpoint on fail", "Skip checkpoint"}`;
    - unapproved: the last two are greyed with the saved-progress reason;
    - without script tasks: Skip checkpoint is greyed with `kNoScriptTask`.
  - `MissionsMenu.ResetAllStopsPressing`: after ResetAll, a tick sends no SET_CONTROL_VALUE_NEXT_FRAME.
  - `NativeDb.Ws2HashesInRealImageMap`: add `{SET_CONTROL_VALUE_NEXT_FRAME, 0x4bd5e70}`, `{IS_PLAYER_BEING_ARRESTED, 0x3e8bb00}`, `{SUBMIT_SCRIPT_EVENT, 0x4465310}` and `{IS_CUTSCENE_PLAYING, 0x4bf56c0}`.
- [ ] **Step 2: Run the build.** Expected: FAIL.
- [ ] **Step 3: Implement.**
  - `TaskTypeRecord`: factor the record walk of `TaskTypeToken` into one file-local function returning `{token, record}`; `TaskTypeToken` keeps its behaviour.
  - Register `AddMissionsMenu(r)` right after `AddMiscMenu(r)` in `features.cpp`.
- [ ] **Step 4: Run the build.** Expected: all pass, including every `ScriptTask.*` test unchanged.
- [ ] **Step 5: Commit.**
  ```bash
  git add src/features/hashes.h src/features/script_task.h src/features/script_task.cpp src/features/missions.h src/features/missions.cpp src/features/features.cpp src/features/features.h CMakeLists.txt tests/CMakeLists.txt tests/missions_test.cpp tests/script_task_test.cpp tests/nativedb_test.cpp
  git commit -m "feat(missions): skip cutscenes, auto-skip on fail, skip checkpoint (worldsmith toggles / mission)"
  ```

### Task 8: Docs, counts and in-game checks

**Files:** `tests/row_counts_test.cpp`, `README.md`, `docs/leonida-features.md`, `docs/worldsmith-parity.md`, `docs/in-game-checks.md`, `CREDITS.md`.

- [ ] **Step 1: Row counts.** Add `AddMissionsMenu` to `Build()` in `tests/row_counts_test.cpp`. The totals below assume **all approvals given**; the variant with none given is in brackets.
  - Total rows: 9,532 becomes **9,546**.
    - Self +6;
    - Weapon +1;
    - Wanted +2;
    - Vehicle +1;
    - Teleport +1;
    - Misc +3.
  - Working, with script tasks: 8,829 becomes **8,848** (8,844).
  - Working, without script tasks: 3,708 becomes **3,726** (3,723).
  - Mod-shop variant: 8,834 becomes **8,853** (8,849).
  - Per menu (with tasks / without):
    - Self 28 / 68;
    - Weapon 117 / 175, and 5 / 175 without tasks;
    - Wanted 9 / 12 (7 / 12);
    - Vehicle 47 / 134, 52 with the mod shop;
    - Teleport 2,154 / 2,162;
    - Misc 6 / 124, 5 without tasks (4 / 124).

  Recount from the built registry before writing any number. Where the registry disagrees, it wins, and the numbers here are fixed.
- [ ] **Step 2: README.md.** Update the line 180 paragraph: add "and from 9,532 to 9,546 because of the phase-2 Worldsmith rows". Update the by-area table rows for Self, Wanted, Weapon, Vehicle, Teleport and Misc.
- [ ] **Step 3: docs/leonida-features.md.**
  - The filled rows' Notes read `**PC (ws2): ported** with worldsmith's <method> (<module>.rs:<line>); <partial note>`:
    - No clip;
    - No clip speed;
    - Lock doors (partial: WS's 3 m reach);
    - Indicators (partial: Left / Right inert);
    - Teleport to objective;
    - Explosive bullets (stays greyed, with the new reason).
  - Add the port-only rows under their pages, each marked `(port-only, ws2)`.
  - Add `SET_PED_FALL_DAMAGE_SCALE`'s name conflict to Part F's notes.
- [ ] **Step 4: docs/worldsmith-parity.md.** The 17 P1 rows (lines 64, 65, 66, 69, 75, 99, 132, 140, 141, 152, 153, 191, 258, 265, 272, 273, 274) move to `ported (ws2)`, or to `ported, greyed until Q4` for the gated ones. Update the section 2 count table, and record that section 7 item 2 is done.
- [ ] **Step 5: docs/in-game-checks.md.** Add a section `## Worldsmith phase 2: quick wins`, with every item `- [ ]` PENDING, written in the existing style. MUST PASS:
  - **Bulletproof:** a pistol shot from a cop does no damage. Off: it does again.
  - **Fireproof:** walk through fire.
  - **Explosion-proof:** a grenade at your feet does no damage.
  - **Stagger-proof:** a car bump at walking speed does not knock you down.
  - **No fall damage:** a 20 m drop. The player must **not glow or change brightness** (the SET_PED_EMISSIVE_SCALE name conflict).
  - **Fast health regen:** visibly faster refill after taking damage.
  - **Explosive ammo:** pistol hits explode.
  - **No clip:**
    - W flies where the camera looks, Space up, Ctrl down, Shift faster;
    - the pad stick, LB and RB work;
    - nothing moves while the menu is open;
    - off lands on the ground, and a car lands on its wheels;
    - a hot reload while flying lands the player.
  - **Lock doors:** on foot 10 m away, the car is locked (a try to enter fails); within 3 m it opens.
  - **Indicators:** Hazards flashes both sides; Off stops them.
  - **Auto-repair:** shoot the car; it is repaired within 1 s.
  - **Teleport to objective:** during a mission with a GPS route, lands at the route end.
  - **Go back:** returns to the spot before the last teleport; again goes forward.
  - **Skip cutscenes:** a mission cutscene ends within about 2 s.
  - If approved:
    - **Clear wanted level:** after a 3-star chase, the stars reach 0 and the log shows `records 0` after, and police stop searching;
    - **Suspect stars:** 3 shows the tier in the log;
    - **Lock suspect stars:** holds the tier after a new crime;
    - **Auto-skip on fail:** on the third fail the skip option is taken, with the menu **closed**;
    - **Skip checkpoint:** in a mission, the stage advances, `missions: skip sent` with a non-zero record. Outside a mission, the miss is logged and nothing happens.

  The "If a MUST PASS fails" lines are the row to grey again and the log line to send.
- [ ] **Step 6: CREDITS.md.** Add a paragraph: "The phase 2 rows (docs/ws-phase2-quick-wins-map.md) port worldsmith's methods from `toggles.rs`, `wanted.rs`, `mission.rs`, `menu.rs`, `car.rs`, `spawn.rs` and `scriptspawn.rs`."
- [ ] **Step 7: Run the build.** Expected: all pass, `RowCounts.*` with the new totals.
- [ ] **Step 8: Commit.**
  ```bash
  git add tests/row_counts_test.cpp README.md docs/leonida-features.md docs/worldsmith-parity.md docs/in-game-checks.md CREDITS.md
  git commit -m "docs(ws2): phase 2 rows, counts, in-game checks (pending), credits"
  ```
