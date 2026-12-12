// SPDX-License-Identifier: GPL-3.0-or-later
// Task 9a: Leonida v0.6's Settings Menu rows for its saved settings (reference/leonida-v0.6/CONFIG.md, "Settings
// rows"): Load on start, Save settings, Load saved settings, Delete saved settings, Saved settings; plus the
// Language status row (TRANSLATING.md: "Settings -> Language shows texts loaded: N").
//
// Threads. The rows are registry rows (so the menu builds them), but their presses never reach the script thread:
// the overlay's change callback gives them to SettingsController first, which does the file I/O on the overlay
// thread (a few KB, never on the script thread, never inside Pump). Loading sets each row's menu item silently and
// then sends the row exactly as a press would (FeatureRegistry::ApplyFromFile: the same queue, so natives run only
// on the script thread).
//
// Nothing is saved or applied by itself (CONFIG.md): the file is written only by Save settings, Delete saved
// settings and the crash guard; it is applied only by Load saved settings and, when Load on start is on, ~10 s of
// game after the menu starts.
#pragma once
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include "config.h"
#include "json.h"
#include "model.h"
#include "mood.h"
#include "registry.h"

namespace leonida::features {

inline constexpr std::string_view kGuardMessage =
    "Saved settings not loaded: the game closed last time right after loading them";
inline constexpr uint64_t kLoadOnStartDelayMs = 10000;  // "applied ~10 s after the menu starts"
inline constexpr uint64_t kSecondPassMs = 250;          // "twice a quarter second apart"
inline constexpr uint64_t kGuardClearMs = 60000;        // "once the game has run 60 s after that"

// The Settings Menu rows above, in this order, then the port's menu-look rows (Yoobe Menu): Menu theme (Live / Sunset
// / Classic), Theme effects (Full / Subtle / Off) and Flashing effects (off by default). Their config.json keys start
// with "menu", like the theme keys: read at every start, kept by Delete saved settings, written by Save settings.
void AddSettingsMenu(FeatureRegistry& reg);
inline constexpr std::string_view kMenuThemeKey = "menuTheme";              // 0 Live, 1 Sunset, 2 Classic
inline constexpr std::string_view kThemeEffectsKey = "menuThemeEffects";    // 0 Full, 1 Subtle, 2 Off
inline constexpr std::string_view kFlashingEffectsKey = "menuFlashingEffects";  // true / false

// What the menu-look rows show now.
struct ThemeSettings {
  ThemeMode mode = ThemeMode::Live;
  EffectsLevel effects = EffectsLevel::Full;
  bool flashing = false;
};

// The info rows' text. Thread-safe (the menu draws on the overlay thread).
std::string SavedSettingsStatus();
void SetSavedSettingsStatus(std::string text);
std::string LanguageStatus();
void SetLanguageStatus(std::string text);

// Game time for the crash guard and the start delay: wall time that passes while the script thread ticks
// (features::ScriptTicks), so a loading screen or a hung game does not count. A step is the wall time from the
// last poll that saw the tick count change to the next one that does, so polling faster than the game ticks drops
// nothing. One step counts at most 1 s.
class RunningClock {
 public:
  uint64_t Advance(uint64_t wall_ms, uint64_t script_ticks);
  uint64_t ms() const { return ms_; }

 private:
  bool primed_ = false;
  uint64_t last_wall_ = 0, last_ticks_ = 0, ms_ = 0;
};

// Overlay thread only (it owns the menu).
class SettingsController {
 public:
  using LogFn = std::function<void(std::string_view)>;
  // `menu` is BuildMenu(reg) (item ids are registry ids). Finds the Settings rows by label.
  SettingsController(FeatureRegistry& reg, Menu& menu, ConfigFiles files, LogFn log);

  // The menu's change callback calls this first: true if it was a Settings row (handled here, not sent on). For every
  // row it first runs the row's RowSpec::sets (Follow; rows the controller keeps are never targets); a row that is not
  // a Settings row then returns false, so the change goes on as usual.
  bool OnChange(const Change& c);
  // At menu start, with the file as read then: the crash guard, then Load on start (the toggle shows the file's
  // choice; the apply waits kLoadOnStartDelayMs of game).
  void Start(const ConfigRead& at_start, uint64_t running_ms);
  // Every overlay tick (also while the menu is closed), with RunningClock's time.
  void Tick(uint64_t running_ms);
  // The menu's clean shutdown (the overlay thread leaving on CoreStop: a hot reload). The crash guard's marker that
  // this menu wrote at its load at start, if still pending, is removed: a reload is not a crash (final review M3).
  // A marker this menu did not write is left alone. At a crash or a process exit this never runs.
  void Stop();

  void Save();
  void Load();
  void Delete();
  // The menu-look rows' values (the overlay reads them every frame; cheap).
  ThemeSettings Look() const;

 private:
  struct Spot {
    int id = 0;
    int page = 0;
    size_t item = 0;
  };
  size_t Apply(const json::Object& obj, bool note_problems);
  // RowSpec::sets of the changed row: the rows that follow it take their values (menu, then registry).
  void Follow(const Change& c);
  void ApplyNow(const json::Object& obj, const char* how);
  bool LoadOnStartShown() const;
  void ShowLoadOnStart(bool on);
  void ShowTheme(const json::Object& obj);
  bool MenuOnly(int id) const;  // a row the controller keeps: never sent to the script thread
  void Log(const std::string& line) const;
  void Status(std::string text) const;

  FeatureRegistry& reg_;
  Menu& menu_;
  ConfigFiles files_;
  LogFn log_;
  int load_on_start_ = 0, save_ = 0, load_ = 0, delete_ = 0, theme_ = 0, effects_ = 0, flashing_ = 0;
  std::vector<Spot> keyed_;  // rows with a config key that have a menu item, in registry order
  std::optional<Spot> los_spot_, theme_spot_, effects_spot_, flashing_spot_;
  uint64_t now_ = 0, started_at_ = 0;
  bool start_pending_ = false;
  bool marker_pending_ = false;
  uint64_t marker_at_ = 0;
  std::optional<json::Object> second_;
  uint64_t second_at_ = 0;
};

}  // namespace leonida::features
