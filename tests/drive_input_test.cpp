// SPDX-License-Identifier: GPL-3.0-or-later
// Drift mode's driver inputs (src/core/drive_input.h): XInput triggers / stick and W, S, A, D, Space.
#include <gtest/gtest.h>

#include "drive_input.h"

using namespace leonida;

TEST(DriveInput, DeadZonesReadAsZero) {
  RawDrive r;
  r.rt = kTriggerDeadZone;
  r.lt = kTriggerDeadZone;
  r.lx = int16_t(kStickDeadZone);
  const DriveInput in = MapDriveInput(r);
  EXPECT_EQ(in.throttle, 0.0f);
  EXPECT_EQ(in.brake, 0.0f);
  EXPECT_EQ(in.steer, 0.0f);
  EXPECT_FALSE(in.handbrake);
}

TEST(DriveInput, FullTravelIsOne) {
  RawDrive r;
  r.rt = 255;
  r.lt = 255;
  r.lx = -32768;
  const DriveInput in = MapDriveInput(r);
  EXPECT_FLOAT_EQ(in.throttle, 1.0f);
  EXPECT_FLOAT_EQ(in.brake, 1.0f);
  EXPECT_FLOAT_EQ(in.steer, -1.0f);  // full left
  r.lx = 32767;
  EXPECT_FLOAT_EQ(MapDriveInput(r).steer, 1.0f);
}

TEST(DriveInput, HalfTriggerIsAboutHalf) {
  RawDrive r;
  r.rt = uint8_t(kTriggerDeadZone + (255 - kTriggerDeadZone) / 2);
  EXPECT_NEAR(MapDriveInput(r).throttle, 0.5f, 0.01f);
}

TEST(DriveInput, KeyboardAndPadCombine) {
  RawDrive r;
  r.rt = 128;
  r.w = true;
  r.lx = 20000;
  r.a = true;
  r.space = true;
  const DriveInput in = MapDriveInput(r);
  EXPECT_FLOAT_EQ(in.throttle, 1.0f);  // the key wins over a half trigger
  EXPECT_FLOAT_EQ(in.steer, -1.0f);    // a held steering key wins over the stick
  EXPECT_TRUE(in.handbrake);
  r = {};
  r.a = true;
  r.d = true;
  EXPECT_EQ(MapDriveInput(r).steer, 0.0f);  // both keys cancel
}

TEST(DriveInput, RbIsHandbrake) {
  RawDrive r;
  r.buttons = kPadHandbrake;
  EXPECT_TRUE(MapDriveInput(r).handbrake);
  r.buttons = 0x1000;  // A
  EXPECT_FALSE(MapDriveInput(r).handbrake);
}

TEST(DriveInput, NeutralWhenSuppressed) {
  DriveInput held;
  held.throttle = 1;
  held.steer = -1;
  held.handbrake = true;
  PublishDriveInput(held);
  EXPECT_TRUE(LatestDriveInput().handbrake);
  PublishDriveInput({});  // what the input layer publishes while the menu is open
  const DriveInput in = LatestDriveInput();
  EXPECT_EQ(in.throttle, 0.0f);
  EXPECT_EQ(in.steer, 0.0f);
  EXPECT_FALSE(in.handbrake);
}

// Phase 2 (ws2) No clip's fly input: the left stick, LB down, RB up, L3 fast; W A S D, Space up, Ctrl down, Shift fast.
TEST(FlyInput, KeysGiveFullAxes) {
  auto map = [](void (*set)(RawFly&)) {
    RawFly r;
    set(r);
    return MapFlyInput(r);
  };
  EXPECT_EQ(map([](RawFly& r) { r.w = true; }).fwd, 1.0f);
  EXPECT_EQ(map([](RawFly& r) { r.s = true; }).fwd, -1.0f);
  EXPECT_EQ(map([](RawFly& r) { r.d = true; }).side, 1.0f);
  EXPECT_EQ(map([](RawFly& r) { r.a = true; }).side, -1.0f);
  EXPECT_EQ(map([](RawFly& r) { r.space = true; }).up, 1.0f);
  EXPECT_EQ(map([](RawFly& r) { r.ctrl = true; }).up, -1.0f);
  EXPECT_TRUE(map([](RawFly& r) { r.shift = true; }).fast);
  const FlyInput none = MapFlyInput(RawFly{});
  EXPECT_EQ(none.fwd, 0.0f);
  EXPECT_EQ(none.side, 0.0f);
  EXPECT_EQ(none.up, 0.0f);
  EXPECT_FALSE(none.fast);
}

TEST(FlyInput, PadStickPastTheDeadZoneAndShoulders) {
  RawFly r;
  r.ly = 32767;
  EXPECT_EQ(MapFlyInput(r).fwd, 1.0f);
  r.ly = 7000;  // inside kStickDeadZone
  EXPECT_EQ(MapFlyInput(r).fwd, 0.0f);
  r = {};
  r.buttons = kPadFlyDown;  // LB
  EXPECT_EQ(MapFlyInput(r).up, -1.0f);
  r.buttons = kPadFlyUp;  // RB
  EXPECT_EQ(MapFlyInput(r).up, 1.0f);
  r.buttons = kPadFlyDown | kPadFlyUp;
  EXPECT_EQ(MapFlyInput(r).up, 0.0f);
  r.buttons = 0x0040;  // L3
  EXPECT_TRUE(MapFlyInput(r).fast);
}

TEST(FlyInput, PublishedIsReadBack) {
  FlyInput held;
  held.fwd = 1;
  held.side = -0.5f;
  held.up = 1;
  held.fast = true;
  PublishFlyInput(held);
  const FlyInput in = LatestFlyInput();
  EXPECT_EQ(in.fwd, 1.0f);
  EXPECT_EQ(in.side, -0.5f);
  EXPECT_EQ(in.up, 1.0f);
  EXPECT_TRUE(in.fast);
  PublishFlyInput({});  // what the input layer publishes while the menu is open
  const FlyInput out = LatestFlyInput();
  EXPECT_EQ(out.fwd, 0.0f);
  EXPECT_FALSE(out.fast);
}
