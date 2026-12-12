// SPDX-License-Identifier: GPL-3.0-or-later
// from worldsmith by worldsmithh (toggles.rs, mission.rs)
// Worldsmith parity phase 2, Task 7: Misc Menu > Missions & cutscenes; see missions.h.
#include "missions.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <memory>
#include <string>
#include <utility>

#include "hashes.h"
#include "invoke.h"
#include "rows.h"
#include "script_task.h"

namespace leonida::features {

// from worldsmith by worldsmithh (toggles.rs): skip_cutscene :816-833.
bool CutsceneSkip::Press(bool playing, uint64_t now) {
  if (!playing) {
    at = 0;
    return false;
  }
  if (at == 0) at = now;
  return (now - at) % 2500 < 2000;
}

// from worldsmith by worldsmithh (mission.rs): fail_tick :66-90.
std::optional<FailPress> FailSkip::Step(bool failing, bool faded, uint64_t now) {
  uint64_t f = armed;
  if (f != 0 && now - (f & ~kFaded) > kWindowMs) f = 0;
  if (f == 0) {
    if (failing) f = std::max<uint64_t>(now, 1);  // Worldsmith's clock starts at 1 ms: 0 means "not armed"
  } else if ((f & kFaded) == 0 && faded) {
    f |= kFaded;
  }
  armed = f;
  if ((f & kFaded) == 0) return std::nullopt;
  const uint64_t t = (now - (f & ~kFaded)) % 1000;
  if (t % 500 < 200) return FailPress{t < 500 ? 0 : 2};
  return std::nullopt;
}

bool FailSkip::NeedsFade(uint64_t now) const {
  return armed != 0 && (armed & kFaded) == 0 && now - armed <= kWindowMs;
}

namespace {

using namespace rows;

struct MissionsState {
  CutsceneSkip scene;
  FailSkip fail;
};

uint64_t SteadyMs() {
  return uint64_t(
      std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch())
          .count());
}

std::string SavedProgressReason(const char* what) {
  return std::string("changes saved progress (") + what +
         "); waiting for the user's ruling (docs/worldsmith-parity.md Q4)";
}

// from worldsmith by worldsmithh (mission.rs): submit :30-46, on the script thread that owns the event type. The
// three buffers are Worldsmith's: the payload [u64; 0x1b0 / 8] with the stage in cell 0, the type object
// [0, 0, record] and the player bit set, each a whole u64 per cell (the game reads 8-byte cells).
void SubmitSkip(ScriptTasks& tasks) {
  const uint64_t rec = OwnedTypeRecord(hash::kMissionEventType);
  if (rec == 0) {
    tasks.Log("missions: skip not sent: the mission event's type record was not found");
    return;
  }
  uint64_t payload[hash::kEventPayloadBytes / 8] = {hash::kSkipStage};
  uint64_t tyo[3] = {0, 0, rec};
  uint64_t bits = 1ull << (PlayerIndex() & 63);
  const auto sent = CallCells(hash::SUBMIT_SCRIPT_EVENT, {reinterpret_cast<uintptr_t>(payload),
                                                          reinterpret_cast<uintptr_t>(tyo),
                                                          reinterpret_cast<uintptr_t>(&bits)});
  if (!sent) {
    tasks.Log("missions: skip not sent: the game refused SUBMIT_SCRIPT_EVENT");
    return;
  }
  // mission.rs:36-37, :45: logged as Worldsmith does (read, never written; 0 when unreadable).
  uint32_t id = 0;
  uint16_t size = 0;
  if (!OwnedRead(rec + hash::kEventRecordId, &id, sizeof id)) id = 0;
  if (!OwnedRead(rec + hash::kEventRecordSize, &size, sizeof size)) size = 0;
  char buf[128];
  std::snprintf(buf, sizeof buf, "missions: skip sent (record 0x%llx, id 0x%x, size %u)",
                static_cast<unsigned long long>(rec), static_cast<unsigned>(id), static_cast<unsigned>(size));
  tasks.Log(buf);
}

}  // namespace

void AddMissionsMenu(FeatureRegistry& reg, bool saved_progress_approved, ScriptTasks* tasks,
                     std::function<uint64_t()> now) {
  if (!tasks) tasks = &Tasks();
  if (!now) now = &SteadyMs;
  const Path page{"Misc Menu", "Missions & cutscenes"};
  auto st = std::make_shared<MissionsState>();

  {
    // from worldsmith by worldsmithh (toggles.rs): SKIP (:690) every script tick. Off stops pressing (the press is
    // for the next frame only: nothing to give back).
    RowSpec s = Row(page, "Skip cutscenes", ItemKind::Toggle, "missionsCutscenesSkipCutscenes");
    s.apply = [st](const RowValue& v) {
      if (!v.on) st->scene = {};
    };
    s.tick = [st, tasks, now] {
      const bool playing = Call<bool>(hash::IS_CUTSCENE_PLAYING);
      const bool seen = st->scene.at != 0;
      const bool press = st->scene.Press(playing, now());
      if (playing && !seen) tasks->Log("missions: cutscene playing, holding skip");
      if (press) Call(hash::SET_CONTROL_VALUE_NEXT_FRAME, 0, hash::kInputSkipCutscene, 1.0f);
    };
    s.tick_ms = 0;
    reg.Add(std::move(s));
  }
  {
    // from worldsmith by worldsmithh (mission.rs): fail_tick (via toggles.rs:691 FAIL_SKIP) every script tick. Off
    // clears the window (the press is for the next frame only: nothing to give back).
    RowSpec s = Row(page, "Auto-skip checkpoint on fail", ItemKind::Toggle, "missionsCutscenesAutoSkipCheckpointOnFail");
    if (!saved_progress_approved) {
      s = Off(std::move(s), SavedProgressReason("the mission stage, through the game's own skip offer on the fail screen"));
    }
    s.apply = [st](const RowValue& v) {
      if (!v.on) st->fail = {};
    };
    s.tick = [st, tasks, now] {
      const EntityHandle ped = PlayerPed();
      const bool failing = !IsNull(ped) && (Call<bool>(hash::IS_PED_DEAD_OR_DYING, ped, 1) ||
                                            Call<bool>(hash::IS_PLAYER_BEING_ARRESTED, ped, 1));
      const uint64_t t = now();
      const bool faded = st->fail.NeedsFade(t) && Call<bool>(hash::IS_SCREEN_FADED_OUT);
      const bool was_armed = st->fail.armed != 0;
      const auto press = st->fail.Step(failing, faded, t);
      if (!was_armed && st->fail.armed != 0) tasks->Log("missions: player down, auto-skip armed");
      if (press) Call(hash::SET_CONTROL_VALUE_NEXT_FRAME, press->control, hash::kInputGameMenuOption, 1.0f);
    };
    s.tick_ms = 0;
    reg.Add(std::move(s));
  }
  {
    // from worldsmith by worldsmithh (mission.rs): skip / send / submit, call_in(0, owns_event, 5 s) = OnOwner. A
    // step still queued at unload is dropped by Tasks().Abandon().
    RowSpec s = Row(page, "Skip checkpoint", ItemKind::Action);
    if (!saved_progress_approved) {
      s = Off(std::move(s), SavedProgressReason("the mission stage: the save after it records a later stage"));
    } else if (!ScriptTasksAvailable()) {
      s = Off(std::move(s), std::string(kNoScriptTask));
    }
    s.apply = [tasks](const RowValue&) {
      tasks->OnOwner(
          hash::kMissionEventType, [tasks] { SubmitSkip(*tasks); },
          [tasks] { tasks->Log("missions: no mission script owns the event (no mission running?)"); });
    };
    reg.Add(std::move(s));
  }
}

}  // namespace leonida::features
