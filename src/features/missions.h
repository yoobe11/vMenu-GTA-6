// SPDX-License-Identifier: GPL-3.0-or-later
// from worldsmith by worldsmithh (toggles.rs, mission.rs)
// Worldsmith parity phase 2, Task 7: Misc Menu > Missions & cutscenes (a port-only page; docs/ws-phase2-quick-wins-map.md
// rows 14, 15, 17):
//  - Skip cutscenes (toggles.rs:816-833 skip_cutscene): while IS_CUTSCENE_PLAYING, the game's own skip input is pressed
//    (SET_CONTROL_VALUE_NEXT_FRAME (0, INPUT_SKIP_CUTSCENE, 1.0f)) for 2 s of every 2.5 s, counted from the first tick
//    that saw the cutscene;
//  - Auto-skip checkpoint on fail (mission.rs:57-90 fail_tick): a death or an arrest arms a 30 s window; once the
//    screen has faded out, the game's own "game menu option" input is pressed for 200 ms of every 500 ms (control 0 in
//    the first half of each second, 2 in the second);
//  - Skip checkpoint (mission.rs:19-50 send / submit): on the script thread that owns the mission event type, the
//    event (stage 4) is submitted with SUBMIT_SCRIPT_EVENT over the type record that thread's program holds
//    (OwnedTypeRecord); game memory is only read (TaskEnv::read), never written.
// Skip checkpoint and Auto-skip change saved progress (the mission stage); both sit behind
// missions::kWs2SavedProgressApproved. Script thread.
#pragma once
#include <cstdint>
#include <functional>
#include <optional>

#include "registry.h"

namespace leonida::features {

class ScriptTasks;

namespace missions {
// The saved-progress gate (plan Global Constraints). The user approved all four saved-progress rows in chat on
// 2026-12-12: "Clear heat,Suspect stars (+ lock),Skip checkpoint,Auto-skip on fail".
inline constexpr bool kWs2SavedProgressApproved = true;
}  // namespace missions

// toggles.rs:816-833. `playing`: IS_CUTSCENE_PLAYING; `now`: ms, monotonic. True: press skip this tick.
struct CutsceneSkip {
  uint64_t at = 0;  // when the cutscene was first seen; 0: none playing
  bool Press(bool playing, uint64_t now);
};

struct FailPress {
  int control;  // 0 (first half of each second) or 2 (second half)
};

// mission.rs:57-90. `failing`: dead or dying, or being arrested; `faded`: IS_SCREEN_FADED_OUT (read only when
// NeedsFade says Worldsmith reads it); `now`: ms, monotonic.
struct FailSkip {
  static constexpr uint64_t kWindowMs = 30000, kFaded = 1ull << 63;
  uint64_t armed = 0;  // ms | kFaded; 0: not armed
  std::optional<FailPress> Step(bool failing, bool faded, uint64_t now);
  // Whether Step at `now` looks at `faded` (armed before this step, inside the window, not faded yet).
  bool NeedsFade(uint64_t now) const;
};

// `saved_progress_approved`: whether Skip checkpoint and Auto-skip checkpoint on fail work or are greyed with the
// saved-progress reason. `tasks` (default: Tasks()) and `now` (ms, monotonic; default: the steady clock) are for tests.
void AddMissionsMenu(FeatureRegistry& reg, bool saved_progress_approved = missions::kWs2SavedProgressApproved,
                     ScriptTasks* tasks = nullptr, std::function<uint64_t()> now = {});

}  // namespace leonida::features
