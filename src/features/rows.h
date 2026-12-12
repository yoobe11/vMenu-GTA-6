// SPDX-License-Identifier: GPL-3.0-or-later
// Row-building helpers shared by the menus of Tasks 8a-8g (setup only, before the menu is live).
#pragma once
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "registry.h"

namespace leonida::features::rows {

using Path = std::vector<std::string>;

// Worldsmith re-asserts its per-ped toggles (god, ammo, stamina) every 2 s.
inline constexpr uint32_t kReapplyMs = 2000;

inline RowSpec Row(Path path, std::string label, ItemKind kind, std::string key = {}) {
  RowSpec s;
  s.path = std::move(path);
  s.label = std::move(label);
  s.kind = kind;
  s.config_key = std::move(key);
  return s;
}

// The row with no native identified with confidence: shown disabled, `why` is the reason.
inline RowSpec Off(RowSpec s, std::string why) {
  s.unavailable = std::move(why);
  return s;
}

inline RowSpec Slider(Path path, std::string label, double min, double max, double step, double init,
                      std::string key = {}) {
  RowSpec s = Row(std::move(path), std::move(label), ItemKind::Slider, std::move(key));
  s.min = min;
  s.max = max;
  s.step = step;
  s.init.value = init;
  return s;
}

inline RowSpec List(Path path, std::string label, std::vector<std::string> options, size_t init, std::string key = {}) {
  RowSpec s = Row(std::move(path), std::move(label), ItemKind::List, std::move(key));
  s.options = std::move(options);
  s.init.index = init;
  return s;
}

// Marks a list whose Cross runs an action (RowSpec::runs_on_cross).
inline RowSpec CrossAction(RowSpec s) {
  s.runs_on_cross = true;
  return s;
}

}  // namespace leonida::features::rows
