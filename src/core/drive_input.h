// SPDX-License-Identifier: GPL-3.0-or-later
// The driver's inputs for Drift mode (Vehicle Menu > Drift): throttle, brake, steering and handbrake, read from the
// controller (XInput) and the keyboard by the core's input layer (src/core/input.cpp), in the game's default bindings
// (GTA VI's input-action hashes for GET_CONTROL_NORMAL are not known on this build: docs/drift-mode-map.md). The
// input layer publishes the latest reading every poll; the features read it on the script thread. Pure logic, no
// Windows types: MapDriveInput is unit-tested.
#pragma once
#include <cstdint>

namespace leonida {

struct DriveInput {
  float throttle = 0;  // 0..1
  float brake = 0;     // 0..1
  float steer = 0;     // -1 (full left) .. +1 (full right)
  bool handbrake = false;
};

// One poll's raw state. The pad fields are XINPUT_GAMEPAD's; all zero when no controller is connected.
struct RawDrive {
  uint8_t lt = 0, rt = 0;  // left / right trigger, 0..255
  int16_t lx = 0;          // left stick X, -32768..32767
  uint16_t buttons = 0;    // XINPUT_GAMEPAD_* bits
  bool w = false, s = false, a = false, d = false, space = false;
};

inline constexpr uint8_t kTriggerDeadZone = 30;    // XINPUT_GAMEPAD_TRIGGER_THRESHOLD
inline constexpr int kStickDeadZone = 7849;        // XINPUT_GAMEPAD_LEFT_THUMB_DEADZONE
inline constexpr uint16_t kPadHandbrake = 0x0200;  // XINPUT_GAMEPAD_RIGHT_SHOULDER (RB): GTA's default handbrake

// Triggers and stick past their dead zones, rescaled to the full range; keys count as full. Pad and keyboard are
// combined (the larger throttle / brake; the stick unless a steering key is held; handbrake from either).
DriveInput MapDriveInput(const RawDrive& raw);

// Any thread. The input layer publishes {} while the menu is open or the game window is not in focus: the game gets
// no driving input then either, so Drift mode sees a lift.
void PublishDriveInput(const DriveInput& in);
DriveInput LatestDriveInput();

// Self Menu > Movement > No clip's fly input (from worldsmith by worldsmithh (toggles.rs) fly: W A S D, Space up,
// Ctrl down, Shift fast), plus the pad in Leonida's label "L1/R1 down/up, L3 fast": the left stick, LB down, RB up,
// L3 fast. Each axis is -1..1: fwd + is forward, side + is right, up + is up.
struct FlyInput {
  float fwd = 0, side = 0, up = 0;
  bool fast = false;
};

// One poll's raw state: XINPUT_GAMEPAD's left stick and buttons (all zero with no controller), and the keys.
struct RawFly {
  int16_t lx = 0, ly = 0;  // left stick, -32768..32767 (ly + is up on the stick: forward)
  uint16_t buttons = 0;    // XINPUT_GAMEPAD_* bits
  bool w = false, s = false, a = false, d = false, space = false, ctrl = false, shift = false;
};

inline constexpr uint16_t kPadFlyDown = 0x0100;  // XINPUT_GAMEPAD_LEFT_SHOULDER (LB), Leonida's "L1 down"
inline constexpr uint16_t kPadFlyUp = 0x0200;    // XINPUT_GAMEPAD_RIGHT_SHOULDER (RB), "R1 up"
inline constexpr uint16_t kPadFlyFast = 0x0040;  // XINPUT_GAMEPAD_LEFT_THUMB (L3), "L3 fast"

// The stick past kStickDeadZone, rescaled to the full range; LB / RB count as full (both held cancel). A held key wins
// its axis over the pad (both keys of an axis cancel); fast from Shift or L3.
FlyInput MapFlyInput(const RawFly& raw);

// Any thread. The input layer publishes {} while the menu is open (its keys and buttons drive the menu) or the game
// window is not in focus, so No clip only holds the player then.
void PublishFlyInput(const FlyInput& in);
FlyInput LatestFlyInput();

}  // namespace leonida
