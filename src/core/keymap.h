// SPDX-License-Identifier: GPL-3.0-or-later
// Pure input logic: settings.txt parsing, edge/repeat detection and the pad chord. Design follows
// Worldsmith (worldsmith by worldsmithh, GPL-3.0-or-later; docs/worldsmith-architecture.md §5, §7):
// hex VK codes in key=value lines, polled edges with a 300 ms delay and 100 ms repeat.
#pragma once
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace leonida {

enum class Action { Open, Up, Down, Left, Right, Select, Back, QuickCombo };
inline constexpr size_t kActionCount = 8;
inline constexpr size_t kKeyActionCount = 7;  // Open..Back are keyboard-bindable; QuickCombo is the pad chord

// XInput button bits (XINPUT_GAMEPAD_*).
inline constexpr uint16_t kPadDpadUp = 0x0001, kPadDpadDown = 0x0002, kPadDpadLeft = 0x0004, kPadDpadRight = 0x0008;
inline constexpr uint16_t kPadR3 = 0x0080, kPadA = 0x1000, kPadB = 0x2000;

struct KeyMap {
  std::array<uint16_t, kKeyActionCount> vk{};  // indexed by Action (Open..Back)
  uint16_t pad_hold = kPadR3;                  // all of these held ...
  uint16_t pad_press = kPadDpadRight;          // ... plus a fresh press of this = QuickCombo
  static KeyMap Defaults();
};

struct ParseResult {
  KeyMap map;
  std::vector<std::string> problems;  // one line per rejected line / conflict; defaults were kept
};

// settings.txt: `key_open|key_up|key_down|key_left|key_right|key_select|key_back` = hex VK (1..FE),
// `pad_hold` / `pad_press` = hex XInput mask. Anything else is reported and the default kept.
ParseResult ParseKeyMap(std::string_view text);

inline constexpr size_t kSettingsFileMax = 64 * 1024;  // a bigger settings.txt is not read (it is a few lines)

// Reads and parses settings.txt (at most kSettingsFileMax bytes). Missing, unreadable or too big: the default keys,
// with one line in `problems` saying why.
ParseResult LoadKeyMap(const std::filesystem::path& settings_txt);

// One digital input: true on the press edge, then (if `repeat`) after 300 ms and every 100 ms.
class Repeater {
 public:
  static constexpr uint64_t kDelayMs = 300, kRepeatMs = 100;
  bool Update(bool down, uint64_t now_ms, bool repeat);

 private:
  bool held_ = false;
  uint64_t next_ = 0;
};

// Edges latched by the script thread and consumed by any thread: a Take returns every edge since
// the previous Take, so a slower consumer never misses one. Bit i is Action i.
class EdgeLatch {
 public:
  void Add(uint32_t mask) { bits_.fetch_or(mask); }
  uint32_t Take() { return bits_.exchange(0); }

 private:
  std::atomic<uint32_t> bits_{0};
};

struct RawInput {
  std::array<bool, kKeyActionCount> keys{};  // keyboard key for each Action is down
  uint16_t pad = 0;                          // XInput buttons
};

class InputMachine {
 public:
  explicit InputMachine(const KeyMap& map) : map_(map) {}
  void Update(const RawInput& in, uint64_t now_ms);
  bool Pressed(Action a) const { return pressed_[static_cast<size_t>(a)]; }

 private:
  KeyMap map_;
  std::array<Repeater, kActionCount> rep_{};
  std::array<bool, kActionCount> pressed_{};
};

}  // namespace leonida
