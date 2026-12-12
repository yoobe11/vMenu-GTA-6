# Drift mode: map (GTA VI Xbox 1.0.2.1 under darner)

Research of 2026-12-11. The user approved using SET_VEHICLE_FRICTION_OVERRIDE and IS_PED_ON_ANY_BIKE (both inferred-high) on 2026-12-11, behind the in-game checks in docs/in-game-checks.md.

Sources:
- NativeDB from ScriptHook VI (`tools/nativedb.py`, CC BY 4.0).
- Worldsmith source (`reference/worldsmith-src`, GPL-3.0-or-later): `core/src/toggles.rs:964-1009` has the call shapes
  for SET_ENTITY_VELOCITY and APPLY_FORCE_TO_ENTITY_CENTER_OF_MASS.
- Read-only disassembly of `game_scarlett_master.exe` with capstone. No PS5 image was used.

Trust rule (unchanged): a NativeDB entry may be used only if its confidence is verified-* or corroborated.
"inferred-*" means the handler and its hash are real (they are in the native map), but its **name** was worked out from
its position in the code. Using one needs your OK.

## 1. What exists on this build

### Reads (all trusted)

| Need | Native | Hash | Confidence | Note |
|---|---|---|---|---|
| Car in use | GET_VEHICLE_PED_IS_USING | 0xE5D157829F6B52FE | corroborated | already used |
| I am the driver | GET_PED_IN_VEHICLE_SEAT | 0x8F49AC9944BF22DD | corroborated | seat -1 |
| Velocity in the car's own frame (gives the slip angle and the forward speed) | GET_ENTITY_SPEED_VECTOR (relative = 1) | 0x95BE623A0D24F67E | corroborated | x = sideways, y = forward |
| Speed | GET_ENTITY_SPEED | 0x5ACC207E04945AEF | corroborated | |
| Heading (yaw rate = change per tick) | GET_ENTITY_HEADING | 0x91D0AAF83DCF226A | corroborated, WS | |
| Time between samples | GET_GAME_TIMER | 0x582C0998B0981713 | verified-high | used instead of GET_FRAME_TIME (0xEB31C3C7A18DFDD6, verified-high) after the branch review: a script tick with no game time passed is skipped |
| Top speed (caps the speed push) | GET_VEHICLE_ESTIMATED_MAX_SPEED | 0x6EAD60F401AD0CBB | corroborated | added after the branch review |
| On the ground | IS_VEHICLE_ON_ALL_WHEELS | 0xD69AB11FF2A2EE6A | corroborated | |
| In the air | IS_ENTITY_IN_AIR | 0xB68DFF497791C813 | corroborated | |
| Upright | GET_ENTITY_UPRIGHT_VALUE | 0xAE9F3C41A9C67419 | verified-medium | |
| Boat | IS_THIS_MODEL_A_BOAT + GET_ENTITY_MODEL | 0xA48BC4EA86630383 | corroborated | |
| Train | IS_THIS_MODEL_A_TRAIN | 0x3E120E8B03F73707 | corroborated | |

### Writes and forces

| Need | Native | Hash | Confidence | What the handler does on this build |
|---|---|---|---|---|
| Push the car (drive while sideways, rear push-out, yaw damping) | APPLY_FORCE_TO_ENTITY (at an offset, so it also turns the car) | 0xCCC0F63B0EA170A2 | corroborated | 13 slots. The force-type values on VI are not mapped. |
| Push at the centre of mass | APPLY_FORCE_TO_ENTITY_CENTER_OF_MASS | 0xACCB24C8CE258313 | corroborated | Worldsmith calls it with type 1 |
| Set velocity | SET_ENTITY_VELOCITY | 0x91692E90E3664484 | corroborated | Worldsmith uses it |
| Handbrake | SET_VEHICLE_HANDBRAKE | 0x3B1668EF6E41AE51 | corroborated | not needed: the player's own handbrake is used |
| Steering bias | SET_VEHICLE_STEER_BIAS | 0x1611B03C7B2551EE | corroborated | Posts a float through the game's message system (handler 0x4A94900, then 0x4A9C210, then 0x5299A50 with key 0x74D5E091). It is not known whether the bias is added to the player's steering or replaces it. |
| **Tyre grip, whole car** | SET_VEHICLE_FRICTION_OVERRIDE | 0x080B82B65DBB2DCF | **inferred-high (not trusted)** | Handler 0x4A93420, then 0x4A9D6C0: writes one float to `[component + 0x444]` of the component returned by 0x4DB7A10(handle). The handler next to it, 0x4A934E0 (named SET_VEHICLE_GRAVITY, inferred-medium), writes a float constant into the same component, so this is a physics setting of the car. The handlers are in name order. This one comes right after SET_VEHICLE_FORWARD_SPEED and is the only one in that range that takes a float, which fits FRICTION_OVERRIDE. What is not proven: whether it acts on tyre grip or on body friction. **First in-game test (2026-12-11): turning the grip down changed nothing the player could feel**, and in GTA V the native of this name acts on body-against-wall friction, not on the tyres. Of the getter's 653 callers only this setter touches +0x444, and about 40 unrelated structures use that offset, so the static view proves nothing either way. Drift mode no longer depends on it: it is used only if Checks > Drift uses grip from picks it. |
| Engine power | SET_VEHICLE_CHEAT_POWER_INCREASE | 0xAD41E5E73182066B | inferred-medium (not trusted) | not needed: a force does it |
| Bike check | IS_PED_ON_ANY_BIKE | 0x94C74948338D2A83 | inferred-high (not trusted) | |

### Not on this build, or not named

- **SET_VEHICLE_REDUCE_GRIP and SET_VEHICLE_REDUCE_GRIP_LEVEL are not in the NativeDB.**
  - In the matching name range there are two unnamed handlers:
    - 0x4A94350 (hash 0x119635536CC86D8E) sets bit 5 of `[vehicle component + 0xFC]` from a bool;
    - 0x4A94480 (hash 0x67096786675FFCB9) writes a float to `[same component + 0x100]`.
  - They look like reduce-grip plus its level, but naming them would be guessing.
  - **Approved by the user on 2026-12-11 for the Checks page only** (`kUnnamedUsed` in `src/features/drift_hashes.h`,
    pinned by a test that they are still unnamed with argc 3): Grip test (unnamed) turns the switch on with a level
    of 0 to 3; Off turns it back off. No reader of either field was found statically, so the in-game check decides.
    Drift mode uses them only if Checks > Drift uses grip from picks "Unnamed pair".
- **Handling data**, the per-vehicle fields (traction curve, traction bias, steering lock, drive force and its split,
  centre of mass), has **no native**.
  - VI's handling schema is not GTA V's: the field-name hashes for fTractionCurveMax, fTractionCurveMin,
    fTractionBiasFront, fInitialDriveForce and vecCentreOfMassOffset do not occur in the executable.
  - fSteeringLock, fDriveBiasFront, fBrakeForce, fHandBrakeForce, fLowSpeedTractionLossMult, fAntiRollBarForce and
    fMass do occur, as packed reflection records in .data (RVA about 0x6C399E3 to 0x6C40121). They carry no member
    offsets that can be read directly.
  - Mapping the struct, the car's pointer to it, the cached values derived from it, and whether physics reads them
    live would be a project of its own. It would also mean **writing game memory**.
- **Throttle, brake, steering and handbrake as the game sees them.** GET_CONTROL_NORMAL is trusted, but on VI it
  takes an input-action **hash**, and none is known. Guessing one is not allowed.
  - Instead, the plan reads the controller (XInput: RT, LT, left stick, RB/A) and the keyboard
    (W, S, A, D, Space) through the menu's own input layer (`src/core/input.cpp`).
  - This uses the default bindings. A player who rebinds the controls is not followed.
- **Aircraft check.** No trusted or inferred native says that a model is a plane or helicopter, and none gives the
  wheel count.
- **Yaw rate and angular velocity.** GET_ENTITY_ROTATION_VELOCITY and SET_ENTITY_ANGULAR_VELOCITY are inferred-medium
  only. The yaw rate is taken from the heading change instead.

## 2. The seven feel principles

| # | Principle | With trusted natives only (forces) | With FRICTION_OVERRIDE as well (needs your OK and one in-game check) |
|---|---|---|---|
| 1 | Throttle sets the angle | Partly: a sideways force at the rear axle, scaled by throttle. It fights full-grip tyres, so it risks feeling floaty. | **Yes**: grip drops with throttle × slip, plus the rear-axle push |
| 2 | Bigger steering lock | **No real lock change**: no native exists. Only a fake, a yaw torque scaled by the player's steering. | Same. SET_VEHICLE_STEER_BIAS might give real extra lock if it adds to the player's steering; a probe would tell. |
| 3 | Easy entry (handbrake flick, lift-off, sharp turn-in) | Yes (pure logic on the inputs and the slip) | Yes |
| 4 | Rear grip falls as the slip angle grows, front keeps grip | Rear: imitated with forces. Front: untouched. | Grip that falls with slip angle: **yes, whole car**. Rear bias: from the rear-axle force. A true front/rear split needs handling data (§1). |
| 5 | Counter-steer assist, Off to Strong | Yes: a yaw-damping torque that is 0 at Off. It never turns the wheels. | Yes |
| 6 | Speed kept through the drift | Yes: a forward force × throttle × sin(slip) | Yes |
| 7 | Stable exit | Yes: the forces fade out | Yes: grip ramps back to 1.0 over about 0.3 s |

Restore: forces need nothing restored. Friction goes back to 1.0, assuming the default is 1.0; the in-game check
confirms that. It is reset when Drift is turned off, when you leave the car, when the car changes, and on unload
(ResetAll).

## 3. Signatures

Every native goes through the hash → handler map (the `.pdata` scan already in the core). Nothing else needs a new
signature.

If a native is missing from the map, the log says `missed <name>` and only what depends on it is switched off. For
example, without FRICTION_OVERRIDE the grip part is off and the force part goes on. That is a native-map check, not a
new byte signature. A byte signature, using tools/soft_swap_sigs.py's method, is needed only if handling data is
ever mapped (§1). That is not part of this plan.
