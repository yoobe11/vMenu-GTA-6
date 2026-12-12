// SPDX-License-Identifier: GPL-3.0-or-later
#include "keymap.h"

#include <cctype>

#include "config.h"

namespace leonida {

namespace {

constexpr std::array<uint16_t, kKeyActionCount> kDefaults = {0x76 /*F7*/, 0x26 /*Up*/,    0x28 /*Down*/, 0x25 /*Left*/,
                                                             0x27 /*Right*/, 0x0D /*Enter*/, 0x08 /*Backspace*/};
constexpr const char* kNames[kKeyActionCount] = {"key_open", "key_up",   "key_down", "key_left",
                                                 "key_right", "key_select", "key_back"};

std::string_view Trim(std::string_view s) {
  while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.remove_prefix(1);
  while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.remove_suffix(1);
  return s;
}

// Hex digits, optional 0x, at most 4 digits.
bool ParseHex(std::string_view v, uint32_t* out) {
  if (v.size() > 2 && v[0] == '0' && (v[1] == 'x' || v[1] == 'X')) v.remove_prefix(2);
  if (v.empty() || v.size() > 4) return false;
  uint32_t n = 0;
  for (const char c : v) {
    if (!std::isxdigit(static_cast<unsigned char>(c))) return false;
    n = n * 16 + static_cast<uint32_t>(std::isdigit(static_cast<unsigned char>(c)) ? c - '0' : (std::tolower(c) - 'a' + 10));
  }
  *out = n;
  return true;
}

// Keys Worldsmith owns (F5 first person, F6 act, F8 menu) and its dev keys (F5, F11, F12).
bool Reserved(uint32_t vk) { return vk == 0x74 || vk == 0x75 || vk == 0x77 || vk == 0x7A || vk == 0x7B; }

}  // namespace

KeyMap KeyMap::Defaults() {
  KeyMap m;
  m.vk = kDefaults;
  return m;
}

ParseResult ParseKeyMap(std::string_view text) {
  ParseResult r;
  r.map = KeyMap::Defaults();
  auto problem = [&r](size_t line, const std::string& why) {
    r.problems.push_back("settings.txt line " + std::to_string(line) + ": " + why);
  };
  size_t line_no = 0;
  while (!text.empty()) {
    const size_t nl = text.find('\n');
    std::string_view line = Trim(text.substr(0, nl));
    text = nl == std::string_view::npos ? std::string_view{} : text.substr(nl + 1);
    ++line_no;
    if (line.empty() || line[0] == '#') continue;
    const size_t eq = line.find('=');
    if (eq == std::string_view::npos) {
      problem(line_no, "no '=' (ignored)");
      continue;
    }
    const std::string_view key = Trim(line.substr(0, eq)), val = Trim(line.substr(eq + 1));
    uint32_t n = 0;
    size_t idx = kKeyActionCount;
    for (size_t i = 0; i < kKeyActionCount; ++i) {
      if (key == kNames[i]) idx = i;
    }
    if (idx < kKeyActionCount) {
      if (!ParseHex(val, &n) || n == 0 || n > 0xFE) {
        problem(line_no, std::string(key) + ": not a hex VK code 1..FE (default kept)");
      } else if (Reserved(n)) {
        problem(line_no, std::string(key) + ": F5/F6/F8/F11/F12 belong to Worldsmith (default kept)");
      } else {
        r.map.vk[idx] = static_cast<uint16_t>(n);
      }
    } else if (key == "pad_hold" || key == "pad_press") {
      if (!ParseHex(val, &n) || n == 0 || n > 0xFFFF) {
        problem(line_no, std::string(key) + ": not a nonzero hex XInput mask up to FFFF (default kept)");
      } else {
        (key == "pad_hold" ? r.map.pad_hold : r.map.pad_press) = static_cast<uint16_t>(n);
      }
    } else {
      problem(line_no, "unknown key '" + std::string(key) + "' (ignored)");
    }
  }
  // Two actions on one key would fire together: the one that was rebound goes back to its default.
  for (size_t i = 1; i < kKeyActionCount; ++i) {
    for (size_t j = 0; j < i; ++j) {
      if (r.map.vk[i] != r.map.vk[j]) continue;
      const size_t fix = r.map.vk[i] != kDefaults[i] ? i : j;
      r.problems.push_back(std::string("settings.txt: ") + kNames[i] + " shares a key with " + kNames[j] + "; " +
                           kNames[fix] + " goes back to its default");
      r.map.vk[fix] = kDefaults[fix];
    }
  }
  return r;
}

ParseResult LoadKeyMap(const std::filesystem::path& settings_txt) {
  bool missing = false;
  std::string why;
  const auto text = ReadSmallFile(settings_txt, kSettingsFileMax, &missing, &why);
  if (text) return ParseKeyMap(*text);
  ParseResult r;
  r.map = KeyMap::Defaults();
  r.problems.push_back(missing ? std::string("no settings.txt, using the default keys")
                               : "settings.txt " + why + ", using the default keys");
  return r;
}

bool Repeater::Update(bool down, uint64_t now_ms, bool repeat) {
  if (!down) {
    held_ = false;
    return false;
  }
  if (!held_) {
    held_ = true;
    next_ = now_ms + kDelayMs;
    return true;
  }
  if (repeat && now_ms >= next_) {
    next_ = now_ms + kRepeatMs;
    return true;
  }
  return false;
}

void InputMachine::Update(const RawInput& in, uint64_t now_ms) {
  // While the chord's hold buttons are down, the D-pad belongs to the chord, not to navigation.
  const bool holding = (in.pad & map_.pad_hold) == map_.pad_hold;
  const uint16_t nav = holding ? static_cast<uint16_t>(in.pad & ~map_.pad_press & ~map_.pad_hold) : in.pad;
  const bool dpad_masked = holding;
  auto pad = [&](uint16_t bit) { return (dpad_masked ? nav : in.pad) & bit; };
  std::array<bool, kActionCount> down{};
  for (size_t i = 0; i < kKeyActionCount; ++i) down[i] = in.keys[i];
  down[size_t(Action::Up)] |= pad(kPadDpadUp) != 0;
  down[size_t(Action::Down)] |= pad(kPadDpadDown) != 0;
  down[size_t(Action::Left)] |= pad(kPadDpadLeft) != 0;
  down[size_t(Action::Right)] |= pad(kPadDpadRight) != 0;
  down[size_t(Action::Select)] |= (in.pad & kPadA) != 0;
  down[size_t(Action::Back)] |= (in.pad & kPadB) != 0;
  down[size_t(Action::QuickCombo)] = holding && (in.pad & map_.pad_press) != 0;
  for (size_t i = 0; i < kActionCount; ++i) {
    const bool navigates = i >= size_t(Action::Up) && i <= size_t(Action::Right);
    pressed_[i] = rep_[i].Update(down[i], now_ms, navigates);
  }
}

}  // namespace leonida
