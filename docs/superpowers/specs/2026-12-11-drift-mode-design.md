# Drift mode: design (2026-12-11)

Approved by the user on 2026-12-11 ("Yes, as proposed"). The research behind it is in `docs/drift-mode-map.md`.

## Intent

The best drift mode a GTA mod menu has had: fun and semi-realistic, never clumsy, floaty or arcadey (Assetto Corsa or
CarX feel). You switch it on in any car and it just feels right. The goal is feel, not feature count.

## Approaches considered

1. **Forces only (all trusted natives).** Push the rear out and keep speed with forces. This fights full-grip tyres
   every tick, so it is likely to feel floaty. Rejected as the only mechanism.
2. **Friction plus forces. Chosen.**
   - SET_VEHICLE_FRICTION_OVERRIDE (inferred-high; the user approved it) sets the whole car's grip each tick.
   - A yaw couple from APPLY_FORCE_TO_ENTITY gives the throttle push and the assist.
   - A velocity nudge from SET_ENTITY_VELOCITY keeps the speed up.
3. **Handling-data writes.** VI's handling layout is unmapped, and this would write game memory. Rejected: it is its
   own project.

## Decided

- **Branch:** `feat/drift-mode`, cut from `feat/leonida-pc-port` at 9fe04c0, in its own worktree.
  - It does not touch `src/menu/*` (the Yoobe session owns it).
  - In `vehicle.cpp` it changes only the Extras row and adds one call.
- **Inputs:** the controller through XInput (RT, LT, left stick X, RB = handbrake) and the keyboard (W, S, A, D,
  Space), read by the core's input layer. Default bindings only. They read as neutral while the menu is open or the
  game is not in focus.
- **Pure model** in `drift_math` (unit-tested):
  - slip angle;
  - engagement: entry by handbrake, lift-off, flick or power-over, and exit with a ~0.3 s fade;
  - grip from slip, throttle and balance, with a floor of 0.45;
  - assist: grip catch plus yaw damping, both 0 at Off;
  - throttle yaw push, which fades as the angle nears the target;
  - drive acceleration from throttle × |sin slip|;
  - presets.
- **Glue** in `drift.cpp`:
  - It reads the car state, runs the model and sends the outputs.
  - It restores friction to 1.0 on Off, when you leave the car, when the car changes, and on unload.
  - It does nothing on boats, trains or bikes, when you are not the driver, or in the air.
- **Menu:** Vehicle Menu > Drift, after Handling. The rows, in order:
  - Status (info: why it is idle, or the live angle);
  - Drift mode;
  - Preset (Beginner, Street, Pro, Custom);
  - Angle;
  - Counter-steer assist;
  - Grip balance;
  - Power in drift;
  - Handbrake entry;
  - Steering lock (disabled: no native on this build);
  - Checks (testing) > Grip test, Steer bias test, Rear push test, Readout.
- **Extras > Drift mode (low tyre grip)** keeps its label and the `extrasDriftMode` key, and is linked (`shared`) with
  the Drift page toggle.
- **Preset and sliders:**
  - Choosing a preset sets the four sliders.
  - Moving a slider sets the preset to Custom.
  - This works through a new `RowSpec::sets`, which SettingsController runs on the overlay thread. A change that
    `sets` makes does not trigger further `sets`.
- **Config keys:** `vehicleDriftPreset`, `vehicleDriftAngle`, `vehicleDriftAssist`, `vehicleDriftBalance`,
  `vehicleDriftPower`, `vehicleDriftHandbrake`.
- **Rows cannot be greyed out while the game runs.** That would need menu-model changes in `src/menu`. The Status row
  says why Drift is idle instead (not in a car, bike, boat, in the air, not the driver).

## Rework after the first in-game test (2026-12-11)

The user's report: the grip rows changed nothing, the car "just slides sometimes randomly, and I just smash", and
there was no control. Causes found:

1. The grip was only lowered during a slide the mod had started, and SET_VEHICLE_FRICTION_OVERRIDE may not act on
   the tyres at all (in GTA V it is body friction). Nothing showed in normal driving.
2. Three automatic entries (lift-off, flick, power-over) fired in ordinary hard driving, and the yaw couple then
   turned a car whose tyres still gripped fully: a snap.
3. The push followed the slide's own direction, not the driver's stick.

The user approved this rework ("Yes, go ahead"):

- **The driver starts every slide.** A handbrake tap (press edge) with at least a quarter of steering at 30+ km/h,
  toward the steered side. With Handbrake entry off: a throttle stab (lift, then full throttle within 0.25 s, steering
  hard, 43+ km/h (12 m/s), the car already turning). No other entry.
- **The driver drives the slide.** Target angle = (15 + 0.5 x Angle) degrees x (0.15 + 0.85 x throttle); the stick
  sets the turn rate (into the slide tightens, counter-steer widens). Each tick SET_ENTITY_VELOCITY turns the car's
  direction of travel toward the target angle at a limited rate (40 to 200 deg/s with Grip balance), keeping the speed
  and the vertical part, so the slide holds with the tyres at full grip. The yaw couple, scaled by Counter-steer
  assist, turns the nose toward the turn rate asked for; at assist 0 it never turns the car.
- **Exits:** straightened (under 7 degrees) with the throttle lifted and no handbrake for 0.3 s; braking for 0.15 s;
  under 5 m/s; rolling backwards; a second in the air.
- **Grip natives only on proof.** Checks has Grip test (friction) and Grip test (unnamed) (the two unnamed handlers,
  approved for testing). Drift uses grip from (Nothing / Friction native / Unnamed pair, not saved, default Nothing)
  lets a proven one cut the grip during a slide.
- **A log line for every slide start and end, with its cause.**

## Left to tuning (first drive)

- The force scale of the yaw couple: the VI units for APPLY_FORCE_TO_ENTITY type 1 are unknown.
- Which grip native, if any, acts on the tyres (the two grip tests).
- Whether 1.0 is the game's own friction value, and what the unnamed level means.

## Non-goals

- Drift score: you asked to be consulted first.
- A real steering-lock change.
- The Handling page.
- Any online use.
