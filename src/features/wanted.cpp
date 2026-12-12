// SPDX-License-Identifier: GPL-3.0-or-later
// Task 8f1: Leonida v0.6's Wanted Level Menu (labels, order, options and defaults from the v0.6 menu,
// menu.elf; config keys from CONFIG.md, docs/leonida-features.md Part C). Natives and their argument
// order follow Worldsmith (worldsmith by worldsmithh, GPL-3.0-or-later; see wanted.h and hashes.h).
#include "wanted.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "hashes.h"
#include "invoke.h"
#include "joaat.h"
#include "native_queue.h"
#include "rows.h"
#include "wanted_logic.h"

namespace leonida::features {

std::string WantedText(int32_t level) { return level < 0 ? std::string("-") : std::to_string(level) + " star(s)"; }

namespace {

using namespace rows;

// Script-thread state shared by the rows that feed each other.
struct WantedState {
  bool never = false;      // Never wanted is on
  size_t max_index = 0;    // Max wanted level: 0 = Game, i = cap i - 1
  bool frozen = false;     // Freeze wanted level is on
  int32_t frozen_level = 0;
  bool lock_on = false;    // Lock suspect stars is on
  bool lock_first = true;  // its next tick only reads the tier (toggles.rs CRIME first)
  int lock_tier = 0;       // the tier it holds
};

// The live status row's state: written by the script-thread read, read by the overlay thread.
struct StatusState {
  std::atomic<int32_t> level{-1};
  std::atomic<bool> pending{false};
  std::atomic<uint64_t> asked{0};
  bool asked_once = false;  // overlay thread only
};

// The cap to give back: the picked Max wanted level, else Worldsmith's MAX_LEVEL (wanted.rs set_never).
int32_t Cap(const WantedState& st) {
  return st.max_index > 0 ? int32_t(st.max_index - 1) : hash::kMaxWantedLevel;
}

void SetMax(int32_t n) { Call(hash::SET_MAX_WANTED_LEVEL, n); }

// toggles.rs WANTED: (ped, joaat("law"), on) and (ped, on).
void PoliceIgnore(EntityHandle ped, bool on) {
  Call(hash::ABSOLVE_PED_BY_FACTION, ped, Joaat("law"), on ? 1 : 0);
  Call(hash::SET_WANTED_ACTION_INHIBITED, ped, on ? 1 : 0);
}

const char* const kNoPoliceState =
    "Leonida reads the police response (chasing, searching, lost) from the game's wanted state in memory; no native "
    "for it is identified on this build";
// Task 5 (NativeDB rows): Part G finds Leonida's native calls for these two rows; neither has a trusted native.
const char* const kNoCrimeNative =
    "Leonida's call for it, ps5:0x6bbf3e0 (argc 3: a stored handle and a flag; menu 0xdf30, 0xdfc1, 0xe468, Part G "
    "high path), is not identified on this build: no trusted NativeDB entry of that shape stops crimes from adding "
    "stars (SET_POLICE_IGNORE_PLAYER is inferred-high, not trusted; SUPPRESS_CRIME_THIS_FRAME has argc 6 and needs "
    "crime types that have no source); Worldsmith's nearest toggle, Lock suspect stars, keeps the suspect tier "
    "(law standing), which is not the same as stopping crimes from adding stars";
const char* const kNoDifficultyNative =
    "Leonida sets it with ps5:0x6bbee40 (argc 3: a handle and the value from its table at menu 0xfb8d0 for the "
    "picked option; menu 0xe15e, Part G high data) and ps5:0x6bbf2c0 (argc 2, menu 0xe1b8); the NativeDB entry of "
    "that shape, SET_WANTED_LEVEL_DIFFICULTY 0x6A7ECA88BD1256CE, is inferred-medium (not trusted), and the trusted "
    "RESET_WANTED_LEVEL_DIFFICULTY (corroborated, argc 2) covers only Game; Worldsmith has no police-difficulty native";

// ---- Clear heat, Suspect stars (from worldsmith by worldsmithh (wanted.rs, toggles.rs)) ----
// Changes saved progress (crime and law records, the player's standing with the law faction): gated until the
// user approves it. The user approved all four saved-progress rows in chat on 2026-12-12 ("Clear heat, Suspect
// stars (+ lock), Skip checkpoint, Auto-skip on fail").
inline constexpr bool kWs2SavedProgressApproved = true;

std::string SavedProgressReason(const char* what) {
  return std::string("changes saved progress (") + what +
         "); waiting for the user's ruling (docs/worldsmith-parity.md Q4)";
}

struct Records {
  uint32_t cats = 0, standing = 0;
  bool operator==(const Records&) const = default;
};

// wanted.rs records (:121-126): the crime categories 0 and 4 (low byte each, ORed) and the law standing.
Records ReadRecords(EntityHandle ped) {
  const auto cat = [ped](int32_t c) {
    return uint32_t(Call<uint8_t>(hash::HAS_ENTITY_CRIMES_FOR_FACTION_TYPE, ped, c, 0, 0, 1));
  };
  Records r;
  r.cats = cat(0) | cat(4);
  r.standing = Call<uint32_t>(hash::GET_FACTION_STANDING_FOR_ENTITY, ped, hash::kLawFaction, ped, 1);
  return r;
}

// wanted.rs clear_all (:132-172), in WS's order. Returns the log line.
std::string ClearAll(EntityHandle ped) {
  const uint64_t law = hash::kLawFaction;
  const Records before = ReadRecords(ped);
  const int32_t id = Call<int32_t>(hash::GET_WANTED_INCIDENT_FOR_PED, ped, 0, 0);
  if (id != -1 && Call<bool>(hash::IS_INCIDENT_VALID, id, 0)) Call(hash::DELETE_INCIDENT, id);
  Call(hash::CLEAR_PLAYER_WANTED_LEVEL, ped);
  Call(hash::CLEAR_PED_LAW_RECORDS_FOR_FACTION, ped, law, 0, 1);
  Call(hash::DISCARD_CRIMES_OF_PED, ped);
  Call(hash::CLEAR_PED_CRIMES_FOR_FACTION, ped, law, 0, 0);
  const uint32_t own = Call<uint32_t>(hash::GET_LAW_FACTION_OF_PED, 0, 0);
  if (own != 0 && own != law) Call(hash::CLEAR_PED_CRIMES_FOR_FACTION, ped, uint64_t(own), 0, 0);
  const EntityHandle car = Call<EntityHandle>(hash::GET_VEHICLE_PED_IS_USING, ped, 0);
  const bool in_car = car.lo != 0;
  for (int32_t c = 0; c < 5; ++c) Call(hash::ABSOLVE_PED_CRIMES, ped, c, 0, 0);
  if (in_car) {
    for (int32_t c = 0; c < 5; ++c) Call(hash::ABSOLVE_PED_CRIMES, car, c, 0, 0);
    Call(hash::CLEAR_PED_CRIMES_FOR_FACTION, car, law, 0, 0);
  }
  Call(hash::CLEAR_CRIME_RECORD_FOR_PED, ped, 1);
  Call(hash::CLEAR_CRIME_RECORD_FOR_PED, ped, 0);
  Call(hash::CLEAR_PED_LAW_JURISDICTION, ped, law);
  Call(hash::ABSOLVE_PED_RECOGNITION, ped, law, ped);
  Call(hash::ABSOLVE_PED_FROM_WITNESSES, ped, 0, 0);
  Call(hash::RESET_WANTED_LEVEL_DIFFICULTY, ped);
  Call(hash::CLEAR_ACTIVE_STUNT_JUMP);
  Call(hash::CANCEL_ALL_POLICE_REPORTS);
  const Records after = ReadRecords(ped);
  return ClearedText(before.cats, after.cats, before.standing, after.standing);
}

// wanted.rs crime_tier (:177-180).
int CrimeTier(EntityHandle ped) {
  return TierOf(Call<uint32_t>(hash::GET_FACTION_STANDING_FOR_ENTITY, ped, hash::kLawFaction, ped, 1));
}

// wanted.rs set_crime_tier (:182-188): clear the law crimes, then a standing for tiers above 0.
void SetCrimeTier(EntityHandle ped, int n) {
  n = std::clamp(n, 0, 6);
  Call(hash::CLEAR_PED_CRIMES_FOR_FACTION, ped, hash::kLawFaction, 0, 0);
  if (n > 0)
    Call(hash::SET_FACTION_STANDING_FOR_ENTITY, ped, hash::kLawFaction, ped, uint64_t(kCrimeTiers[n]), 1, 1, -1.0f, 0);
}

uint64_t SteadyMs() {
  return uint64_t(
      std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch())
          .count());
}

}  // namespace

void AddWantedLevelMenu(FeatureRegistry& reg, std::function<uint64_t()> now, std::optional<bool> saved_progress) {
  if (!now) now = &SteadyMs;
  const bool approved = saved_progress.value_or(kWs2SavedProgressApproved);
  const Path root{"Wanted Level Menu"};
  auto st = std::make_shared<WantedState>();

  // ---- Status ----
  {
    // Leonida's live status row ("-" until read). Overlay thread: it only asks for a read on the
    // script thread (GET_PLAYER_WANTED_LEVEL, wanted.rs level), at most every kWantedReadMs, one at a time.
    auto status = std::make_shared<StatusState>();
    RowSpec s = Row(root, "Wanted level", ItemKind::Info);
    s.info = [status, enqueue = reg.Enqueuer(), now] {
      const uint64_t t = now();
      if (!status->pending.load() &&
          (!status->asked_once || t - status->asked.load() >= kWantedReadMs)) {
        status->asked_once = true;
        status->asked.store(t);
        status->pending.store(true);
        enqueue([status] {
          const EntityHandle ped = PlayerPed();
          status->level.store(IsNull(ped) ? -1 : Call<int32_t>(hash::GET_PLAYER_WANTED_LEVEL, ped));
          status->pending.store(false);
        });
      }
      return WantedText(status->level.load());
    };
    reg.Add(std::move(s));
  }
  {
    RowSpec s = Off(Row(root, "Police", ItemKind::Info), kNoPoliceState);
    s.info = [] { return std::string("-"); };  // Leonida's starting text (menu.elf 0x1190e0)
    reg.Add(std::move(s));
  }

  // ---- Wanted level ----
  {
    // wanted.rs set_level: SET_WANTED_LEVEL_FOR_PED (ped, n), n clamped to 0..6. A list whose Cross runs
    // the action (menu.elf t = 0x1002e0004): Left / Right pick n, Cross sets it; never "on", never reset.
    RowSpec s = List(root, "Set wanted stars", {"0", "1", "2", "3", "4", "5", "6"}, 0);
    s.runs_on_cross = true;
    s.apply = [st](const RowValue& v) {
      const EntityHandle ped = PlayerPed();
      if (IsNull(ped)) return;
      const int32_t n = std::clamp(int32_t(v.index), 0, hash::kMaxWantedLevel);
      Call(hash::SET_WANTED_LEVEL_FOR_PED, ped, n);
      if (st->frozen) st->frozen_level = n;  // Freeze keeps what the menu set
    };
    reg.Add(std::move(s));
  }
  {
    // wanted.rs set_crime_tier (:182-188); a Lock that is on holds the picked tier.
    RowSpec s = List(root, "Suspect stars", {"0", "1", "2", "3", "4", "5", "6"}, 0);
    s.runs_on_cross = true;
    if (!approved) s.unavailable = SavedProgressReason("law standing");
    else s.apply = [st](const RowValue& v) {
      const EntityHandle ped = PlayerPed();
      if (IsNull(ped)) return;
      const int n = std::clamp(int(v.index), 0, 6);
      SetCrimeTier(ped, n);
      if (st->lock_on) st->lock_tier = n;
      NativeLog("wanted: suspect stars " + std::to_string(n) + " (law standing " +
                std::to_string(CrimeTier(ped)) + ")");
    };
    reg.Add(std::move(s));
  }
  {
    // toggles.rs CRIME (:683-689): the first tick remembers the tier, each later one re-sets it when it moved.
    // Nothing to give back when it goes off.
    RowSpec s = Row(root, "Lock suspect stars", ItemKind::Toggle, "wantedLevelLockSuspectStars");
    if (!approved) s.unavailable = SavedProgressReason("law standing");
    else {
      s.apply = [st](const RowValue& v) {
        st->lock_on = v.on;
        st->lock_first = true;
      };
      s.tick = [st] {
        const EntityHandle ped = PlayerPed();
        if (IsNull(ped)) return;
        if (st->lock_first) {
          st->lock_tier = CrimeTier(ped);
          st->lock_first = false;
        } else if (CrimeTier(ped) != st->lock_tier) {
          SetCrimeTier(ped, st->lock_tier);
        }
      };
      s.tick_ms = hash::kWsSlowTickMs;
    }
    reg.Add(std::move(s));
  }
  {
    // Approved: wanted.rs clear_all (:132-172), then the remaining heat is logged. Else today's single call.
    RowSpec s = Row(root, "Clear wanted level", ItemKind::Action);
    s.apply = [st, approved](const RowValue&) {
      const EntityHandle ped = PlayerPed();
      if (IsNull(ped)) return;
      if (approved)
        NativeLog(ClearAll(ped));
      else
        Call(hash::CLEAR_PLAYER_WANTED_LEVEL, ped);
      if (st->frozen) st->frozen_level = 0;
    };
    reg.Add(std::move(s));
  }
  {
    // wanted.rs set_never (:80-86) and tick (:88-92).
    RowSpec s = Row(root, "Never wanted", ItemKind::Toggle, "neverWanted");
    s.apply = [st](const RowValue& v) {
      st->never = v.on;
      SetMax(v.on ? 0 : Cap(*st));
      if (!v.on) return;
      const EntityHandle ped = PlayerPed();
      if (!IsNull(ped)) Call(hash::CLEAR_PLAYER_WANTED_LEVEL, ped);
    };
    s.tick = [] { SetMax(0); };
    s.tick_ms = kReapplyMs;
    reg.Add(std::move(s));
  }
  {
    // Keeps the level it had when switched on (GET_PLAYER_WANTED_LEVEL / SET_WANTED_LEVEL_FOR_PED, wanted.rs).
    RowSpec s = Row(root, "Freeze wanted level", ItemKind::Toggle, "wantedLevelFreezeWantedLevel");
    s.apply = [st](const RowValue& v) {
      st->frozen = v.on;
      if (!v.on) return;
      const EntityHandle ped = PlayerPed();
      st->frozen_level = IsNull(ped) ? 0 : Call<int32_t>(hash::GET_PLAYER_WANTED_LEVEL, ped);
    };
    s.tick = [st] {
      if (st->never) return;  // Never wanted owns the level while it is on
      const EntityHandle ped = PlayerPed();
      if (IsNull(ped)) return;
      if (Call<int32_t>(hash::GET_PLAYER_WANTED_LEVEL, ped) != st->frozen_level)
        Call(hash::SET_WANTED_LEVEL_FOR_PED, ped, st->frozen_level);
    };
    s.tick_ms = 250;
    reg.Add(std::move(s));
  }
  {
    // SET_MAX_WANTED_LEVEL (n) (wanted.rs set_max); "Game" gives the cap back (Worldsmith's MAX_LEVEL).
    // Never wanted, while on, owns the cap: the pick is kept and applied when it goes off.
    RowSpec s = List(root, "Max wanted level", {"Game", "0", "1", "2", "3", "4", "5", "6"}, 0,
                     "wantedLevelMaxWantedLevel");
    s.apply = [st](const RowValue& v) {
      st->max_index = v.index;
      if (!st->never) SetMax(Cap(*st));
    };
    s.tick = [st] {
      if (!st->never) SetMax(Cap(*st));
    };
    s.tick_ms = kReapplyMs;
    reg.Add(std::move(s));
  }

  // ---- Police ----
  {
    RowSpec s = Row(root, "Police ignore me", ItemKind::Toggle, "policeIgnoreMe");
    s.apply = [](const RowValue& v) {
      const EntityHandle ped = PlayerPed();
      if (!IsNull(ped)) PoliceIgnore(ped, v.on);
    };
    s.tick = [] {
      const EntityHandle ped = PlayerPed();
      if (!IsNull(ped)) PoliceIgnore(ped, true);
    };
    s.tick_ms = kReapplyMs;
    reg.Add(std::move(s));
  }
  reg.Add(Off(Row(root, "Crimes add no stars", ItemKind::Toggle, "crimesAddNoStars"), kNoCrimeNative));
  reg.Add(Off(List(root, "Police difficulty", {"Game", "Very easy", "Easy", "Normal", "Hard", "Very hard"}, 0,
                   "wantedLevelPoliceDifficulty"),
              kNoDifficultyNative));
}

}  // namespace leonida::features
