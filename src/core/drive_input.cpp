// SPDX-License-Identifier: GPL-3.0-or-later
#include "drive_input.h"

#include <algorithm>
#include <mutex>

namespace leonida {
namespace {

float Trigger(uint8_t v) {
  if (v <= kTriggerDeadZone) return 0.0f;
  return float(v - kTriggerDeadZone) / float(255 - kTriggerDeadZone);
}

float Stick(int16_t v) {
  const int mag = v < 0 ? -int(v) : int(v);
  if (mag <= kStickDeadZone) return 0.0f;
  const float t = std::min(1.0f, float(mag - kStickDeadZone) / float(32767 - kStickDeadZone));
  return v < 0 ? -t : t;
}

float Keys(bool plus, bool minus) { return (plus ? 1.0f : 0.0f) - (minus ? 1.0f : 0.0f); }

std::mutex g_mutex;
DriveInput g_latest;
FlyInput g_fly;

}  // namespace

DriveInput MapDriveInput(const RawDrive& raw) {
  DriveInput in;
  in.throttle = std::max(Trigger(raw.rt), raw.w ? 1.0f : 0.0f);
  in.brake = std::max(Trigger(raw.lt), raw.s ? 1.0f : 0.0f);
  const float keys = (raw.d ? 1.0f : 0.0f) - (raw.a ? 1.0f : 0.0f);
  in.steer = (raw.a || raw.d) ? keys : Stick(raw.lx);
  in.handbrake = (raw.buttons & kPadHandbrake) != 0 || raw.space;
  return in;
}

void PublishDriveInput(const DriveInput& in) {
  std::lock_guard lock(g_mutex);
  g_latest = in;
}

DriveInput LatestDriveInput() {
  std::lock_guard lock(g_mutex);
  return g_latest;
}

FlyInput MapFlyInput(const RawFly& raw) {
  FlyInput in;
  in.fwd = (raw.w || raw.s) ? Keys(raw.w, raw.s) : Stick(raw.ly);
  in.side = (raw.a || raw.d) ? Keys(raw.d, raw.a) : Stick(raw.lx);
  in.up = (raw.space || raw.ctrl) ? Keys(raw.space, raw.ctrl)
                                  : Keys((raw.buttons & kPadFlyUp) != 0, (raw.buttons & kPadFlyDown) != 0);
  in.fast = raw.shift || (raw.buttons & kPadFlyFast) != 0;
  return in;
}

void PublishFlyInput(const FlyInput& in) {
  std::lock_guard lock(g_mutex);
  g_fly = in;
}

FlyInput LatestFlyInput() {
  std::lock_guard lock(g_mutex);
  return g_fly;
}

}  // namespace leonida
