// SPDX-License-Identifier: GPL-3.0-or-later
// The feature framework (Task 8a; Tasks 8b-8g reuse it). Each feature is one menu row, named by
// its exact English Leonida label and placed by its page path. The registry is pure logic:
//  - overlay thread: the menu's change callback calls OnChange, which only Enqueues the row's
//    apply (natives may only run on the script thread, inside Pump);
//  - script thread: the queued apply runs, records the row's value and switches its per-tick work
//    on or off; Tick (inside Pump) runs that work while the row is on, at most every tick_ms.
// A row with no identified native is "unavailable": it is drawn disabled with
// kUnavailableSuffix (or its own RowSpec::disabled_suffix) and its changes enqueue nothing.
//
// Rows are added before the menu goes live and never change after that; the per-row state is
// touched only on the script thread.
#pragma once
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "model.h"

namespace leonida::features {

inline constexpr std::string_view kUnavailableSuffix = " (not available on PC yet)";
// RowSpec::disabled_suffix of Leonida's PS5-only patches (Misc Menu > VI-Patches Menu), which never apply on PC.
inline constexpr std::string_view kPs5OnlySuffix = " (PS5 only)";

struct RowValue {
  bool on = false;     // Toggle
  double value = 0;    // Slider
  size_t index = 0;    // List
  // Set for the apply of a value read from config.json (FeatureRegistry::ApplyFromFile), clear for a press. A row
  // may stay quiet about it (Lock outfit says nothing about needing a model); the value is applied the same way.
  bool from_file = false;
};

// RowSpec::sets: another row (registry id) and the value it takes.
struct RowSet {
  int id = 0;
  RowValue value;
};

struct RowSpec {
  std::vector<std::string> path;  // pages below the root, e.g. {"Self Menu", "Health & body"}
  std::string label;              // exact English Leonida label (language.json key)
  ItemKind kind = ItemKind::Action;
  std::string config_key;         // v0.6 config.json key (docs/leonida-features.md Part C), "" if none
  RowValue init;                  // starting value
  double min = 0, max = 0, step = 1;     // Slider
  std::vector<std::string> options;      // List
  // List only: Leonida's lists whose Cross runs an action (CONFIG.md: "Set wanted stars, Add cash,
  // Door, Trick..."; menu.elf: a list record whose t is not 0x4). The value is only the action's
  // argument: the menu reports the row on Cross with the current value, never on Left / Right
  // (Item::fires_on_activate), and the row is never "on", so it never ticks, ResetAll does not run its
  // apply (only its reset, below) and it has no config key.
  bool runs_on_cross = false;
  // Cross-action lists only, optional. Script thread, from ResetAll (reset / unload): undoes what an earlier Cross
  // left running in the game (Scenario stops a scenario it started) and says whether it sent anything; ResetAll
  // counts the row only then. Never run on a settings load (a Cross list is never applied from config.json).
  std::function<bool()> reset;
  // Non-empty: rows with the same key are one Leonida variable shown on two pages (Slow motion in the
  // Self and Fun menus, var 0x14ea68). A change on any of them is the value of all of them: the menu
  // items are linked (Item::link), only the changed row's apply runs, the others take its value and
  // stop ticking (so at most one of them ticks), and ResetAll switches the variable off once.
  std::string shared;
  // Script thread. Runs for every change (action run, toggle flip, slider / list move). Turning a
  // toggle off (or a list back to 0) must restore the game's normal state where a native allows.
  std::function<void(const RowValue&)> apply;
  // Script thread. Runs while the row is on (toggle on, list index != 0, a slider for which
  // slider_ticks holds), at most every tick_ms. A row whose starting value is on ticks from the start,
  // so its tick must do nothing until the user acts (CONFIG.md: nothing is applied by itself); e.g.
  // "Hold the picked weather" re-applies only a weather the user picked.
  std::function<void()> tick;
  uint32_t tick_ms = 0;
  // Ticks from the start whatever the row's kind and value (an Info row may own a tick that does nothing until the
  // user acts: Soft swap's Status owns the swap's main tick). ResetAll runs its `reset` (as a Cross-action list's)
  // and counts the row when that says it sent something; the tick itself goes on.
  bool always_ticks = false;
  // Slider only: the slider is "on" (ticks) while this holds for its value, e.g. a density below
  // 100 % that must be re-applied every frame. Empty: the slider never ticks.
  std::function<bool(double)> slider_ticks;
  // Optional, for a row on from the start: whether it has changed the game since (e.g. the hold froze
  // a weather). ResetAll switches the row off either way but counts it only when this holds. Empty:
  // a row that is on counts.
  std::function<bool()> engaged;
  // Non-empty: no native identified with confidence. The row is shown disabled; this is the reason.
  std::string unavailable;
  // Unavailable rows only: the text drawn after the label instead of kUnavailableSuffix (e.g. kPs5OnlySuffix).
  // Empty: kUnavailableSuffix. It changes only the label; the row is disabled as any unavailable row.
  std::string disabled_suffix;
  // Info rows only (Leonida's status rows): the text drawn as the row's value. Called on the
  // overlay thread while the menu is drawn, so it must be thread-safe and must not call natives.
  std::function<std::string()> info;
  // Action only: rows (registry ids, added before this one) the menu model puts back to their starting
  // values when the action runs (Menu::SetResets; Debug Menu > Preview > Reset preview values). It runs
  // on the overlay thread inside the menu; every row it changes reports as a normal change, so the
  // registry follows.
  std::vector<int> resets;
  // Optional. Overlay thread, on a press of this row (never for a value read from config.json): other rows that follow
  // it, e.g. Drift's Preset sets its sliders, and moving a slider sets the Preset to Custom. The settings controller
  // (settings.h) sets each target's menu value silently and reports it to the registry as a change, so its apply runs
  // on the script thread as for a press; a change made this way never runs the target's own `sets` (no cascade).
  // Must be thread-safe and must not call natives. Targets that do not exist, are unavailable or already hold the
  // value are skipped.
  std::function<std::vector<RowSet>(const RowValue&)> sets;
  // Toggle only: the row is the menu's own "Remember submenu rows" setting (Menu::BindRememberRows):
  // the menu model reads the toggle itself on the overlay thread.
  bool remember_rows = false;

  bool available() const { return unavailable.empty(); }
};

class FeatureRegistry {
 public:
  using EnqueueFn = std::function<void(std::function<void()>)>;
  // Empty enqueue: the process-wide native queue (leonida::Enqueue).
  explicit FeatureRegistry(EnqueueFn enqueue = {});

  // Setup only (before the menu is live). Returns the row's id: the menu item id, 1-based.
  int Add(RowSpec spec);
  size_t size() const { return rows_.size(); }
  const RowSpec& row(int id) const { return rows_.at(size_t(id - 1)); }
  // The first row with this label (and, if given, this last path element); 0 if none.
  int Find(std::string_view label, std::string_view page = {}) const;

  // Overlay thread: the menu's change callback. Unknown ids and unavailable rows are ignored.
  void OnChange(const Change& c);
  // Overlay thread: a value read from config.json (features/settings.h), sent exactly as a press of the row would
  // be (the same queue, so natives run only on the script thread), with RowValue::from_file set. Unknown ids,
  // unavailable rows and lists whose Cross runs an action (never run from the file, CONFIG.md) are ignored.
  void ApplyFromFile(const Change& c);

  // Script thread (inside Pump).
  void Tick(uint64_t now_ms);
  // Switches every row that is on back off (toggle off, list to its first option) through its
  // apply, so the game is left as it would be with the menu untouched; stops their ticks. Sliders
  // are settings and are kept: a ticking slider only stops ticking (its per-frame work ends, which
  // hands the game its own value back). Returns how many rows were reset: a row whose `engaged`
  // says it changed nothing is switched off but not counted. Used before the core unloads.
  size_t ResetAll();
  bool AnyTicking() const { return ticking_ > 0; }
  bool IsTicking(int id) const { return state_.at(size_t(id - 1)).ticking; }
  // The queue the registry sends its jobs to. An info row (overlay thread) may copy it to ask for a
  // script-thread read (e.g. the live wanted level); the job must call natives only through Call.
  const EnqueueFn& Enqueuer() const { return enqueue_; }
  const RowValue& Value(int id) const { return state_.at(size_t(id - 1)).value; }

 private:
  struct State {
    RowValue value;
    bool ticking = false;
    uint64_t due = 0;  // next tick at or after this time
  };
  void Run(int id, const RowValue& v);
  void Submit(const Change& c, bool from_file);

  EnqueueFn enqueue_;
  std::vector<RowSpec> rows_;
  std::vector<State> state_;
  size_t ticking_ = 0;
};

// Builds the menu: the root "Leonida", Leonida's 20 top-level menus in Leonida's order, then every row of
// `reg` in registry order. A page is created (with its submenu row on the parent) the first time a
// row's path names it, so registering rows in Leonida's order gives Leonida's page order. Item ids
// are the registry ids; unavailable rows get the suffix and are disabled.
Menu BuildMenu(const FeatureRegistry& reg);

}  // namespace leonida::features
