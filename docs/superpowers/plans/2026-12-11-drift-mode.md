# Drift mode Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** A tuned drift mode on a new Vehicle Menu > Drift page, linked with Extras > Drift mode.

**Architecture:**
- Pure drift maths in `src/features/drift_math.*`.
- Game glue and rows in `src/features/drift.*`.
- Driver input from the core input layer, through a logic-side mailbox in `src/core/drive_input.*`.
- The preset and slider coupling through `RowSpec::sets`, run by SettingsController.

**Tech Stack:** C++20, MSVC /W4, GoogleTest, CMake/Ninja through `build.cmd`.

**Spec:** `docs/superpowers/specs/2026-12-11-drift-mode-design.md` (map: `docs/drift-mode-map.md`)

## Global Constraints

- **Offline and single player only.**
- **No game-memory writes.** Only natives through the hash map, with no guessed hashes.
- **Inferred natives** (SET_VEHICLE_FRICTION_OVERRIDE 0x080B82B65DBB2DCF, IS_PED_ON_ANY_BIKE 0x94C74948338D2A83):
  - only from `src/features/drift_hashes.h`;
  - tested to be in the NativeDB with confidence `inferred-high` and the exact argc;
  - their handlers must be in the image map.
- **Missing native:** log `missed <name>` once. Only what depends on it switches off; nothing crashes.
- **Files:** never touch `src/menu/*`, `src/loader/main.cpp`, `tools/*.cmd` or the README name lines.
- **Build and tests:** /W4 clean, through `build.cmd`. All existing tests still pass.
- **Credits:** Worldsmith in comments and `CREDITS.md` for the SET_ENTITY_VELOCITY and force call shapes
  (`toggles.rs:964-988`).

## Review Focus

1. **Leaving the car or switching cars mid-drift:** the old car gets friction 1.0 back once, and the new car starts
   clean. (Test: `DriftGlue.CarChangeRestoresOldCar`.)
2. **Turning Drift off while sliding:** friction goes straight to 1.0 and no further forces are sent. (Test:
   `DriftGlue.OffRestoresAndStops`.)
3. **Low speed, reversing or a parked car spinning its wheels:** no engagement. A slip angle read at < 3 m/s is 0.
   (Test: `DriftMath.SlipZeroAtLowSpeed`, `DriftMath.ReverseIsNotADrift`.)
4. **Menu open while sliding:** the inputs read as neutral, so the model treats it as a lift, and the car straightens
   rather than spins. (Test: `DriveInput.NeutralWhenSuppressed`.)
5. **A NaN or huge dt at a load or pause** (GET_GAME_TIMER after the branch review; was GET_FRAME_TIME): dt is clamped to [0, 0.1] and no output is NaN.
   (Test: `DriftMath.BadDtIsClamped`.)

---

### Task 1: Driver input mailbox

**Files:** create `src/core/drive_input.{h,cpp}` (leonida-logic); modify `src/core/input.cpp` (Poll publishes);
test `tests/drive_input_test.cpp`.

**Produces:**
- `struct DriveInput { float throttle, brake, steer; bool handbrake; }`
  - throttle and brake are 0..1;
  - steer is -1..1, with + meaning right.
- `struct RawDrive { uint8_t lt, rt; int16_t lx; uint16_t buttons; bool w, s, a, d, space; }`
- `DriveInput MapDriveInput(const RawDrive&)`
  - Trigger dead zone 30/255; stick dead zone 7849, rescaled.
  - Handbrake is RB (0x0200) or Space. Pad and keyboard are combined by max.
- `void PublishDriveInput(DriveInput)`, `DriveInput LatestDriveInput()`.

Tests: the dead zones, the combining, `NeutralWhenSuppressed` (publishing `{}` while the menu is open), and stick
full left giving -1.

### Task 2: Drift maths

**Files:** create `src/features/drift_math.{h,cpp}`; test `tests/drift_math_test.cpp`.

**Produces:**
- `DriftSettings { double angle, assist, balance, power; bool handbrake_entry; }`, each slider 0..100.
- `enum class DriftPreset { Beginner, Street, Pro, Custom }`
- `DriftSettings PresetSettings(DriftPreset)`:
  - Beginner: 45/80/35/40/on;
  - Street: 60/50/50/55/on;
  - Pro: 75/15/65/70/on.
- `DriftSample { double dt; Vec2 vel_local /* x right, y fwd, m/s */; double yaw_rate /* rad/s, + left */; bool on_ground; DriveInput in; }`
- `DriftOutput { double friction; double yaw_push; double drive_accel; double engagement; double slip_deg; }`
- `double SlipAngle(Vec2 vel_local)`, in rad: + means the velocity is to the right of the nose. It is 0 below 3 m/s
  and 0 when reversing.
- `class DriftModel { DriftOutput Step(const DriftSample&, const DriftSettings&); void Reset(); }`

Tests:
- `SlipZeroAtLowSpeed`, `ReverseIsNotADrift`, `StraightDrivingNeverEngages`;
- `HandbrakeFlickEngages`, `HandbrakeEntryOffIgnoresHandbrake`, `LiftOffEngages`, `FlickEngages`;
- `MoreThrottleLessGrip`, `GripFallsWithSlipAndHasFloor`;
- `AssistOffNoYawDamping`, `AssistCatchesOverRotation`;
- `PushFadesNearTargetAngle`, `DriveAccelScalesWithThrottleAndSlip`;
- `ExitRampsGripBackWithin400ms` (no step above 0.25 per 16 ms tick);
- `BadDtIsClamped`, `PresetsOrdered` (Beginner assist > Street > Pro).

### Task 3: Hashes

**Files:** modify `src/features/hashes.h`:
- Worldsmith section: SET_ENTITY_VELOCITY.
- NativeDB section, with rows: GET_ENTITY_SPEED_VECTOR 3, GET_FRAME_TIME 0, IS_VEHICLE_ON_ALL_WHEELS 2,
  IS_ENTITY_IN_AIR 2, IS_THIS_MODEL_A_BOAT 1, IS_THIS_MODEL_A_TRAIN 1, APPLY_FORCE_TO_ENTITY 13,
  SET_VEHICLE_STEER_BIAS 3.

Create `src/features/drift_hashes.h` with `kInferredUsed`. Extend `tests/nativedb_test.cpp` with
`InferredEntriesAreExactlyTheApprovedOnes` and `InferredHashesInRealImageMap`.

### Task 4: RowSpec::sets

**Files:** modify `src/features/registry.h` (field `std::function<std::vector<RowSet>(const RowValue&)> sets`,
`struct RowSet { int id; RowValue value; }`) and `src/features/settings.cpp` (in `OnChange`: for a row with `sets`,
set each target silently in the menu, then report it to the registry, with no cascade).

Test in `tests/features_test.cpp`: `RowSetsFollowWithoutCascade`.

### Task 5: Drift page and glue

**Files:**
- Create `src/features/drift.{h,cpp}`: `void AddDriftPage(FeatureRegistry&, const Path& veh, const Path& extras)`
  returns the Extras toggle spec through `RowSpec DriftExtrasRow(const Path& extras)`.
- Modify `src/features/vehicle.cpp`:
  - call `AddDriftPage` after the Handling row;
  - the Extras row becomes `DriftExtrasRow`.
- Test: `tests/drift_test.cpp`, with a fake invoker as `vehicle_test.cpp` uses.

Tests:
- `PageRowsInOrder`, `ExtrasRowKeepsLabelAndKey`, `ExtrasAndPageToggleShared`;
- `PresetSetsSliders`, `SliderSetsCustom`, `SteeringLockDisabledWithReason`;
- `OffRestoresAndStops`, `CarChangeRestoresOldCar`;
- `BoatBikeTrainIdleWithStatus`, `NotDriverIdle`, `MissingFrictionNativeKeepsForces`;
- `GripTestSetsAndRestores`.

Update `row_counts_test.cpp`.

### Task 6: Docs and credits

`docs/in-game-checks.md` (pending checks plus the feel checklist), `docs/leonida-features.md` (the Drift and
Handling rows), `CREDITS.md`.

### Task 7: Build, test, package

`build.cmd` with LEONIDA_GAME_IMAGE and LEONIDA_NATIVEDB set; all tests pass with /W4 clean;
`tools/package-release.cmd` into dist/; no install.
