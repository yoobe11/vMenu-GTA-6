// SPDX-License-Identifier: GPL-3.0-or-later
// Task 8f1: Leonida v0.6's Player Model Menu (docs/leonida-features.md Part C), in Leonida's order: play
// as another model, back to your own character, and outfit presets kept in memory. Task 9b: Leonida's file of the
// 20 slots, outfits.cfg, is not read or written on PC (its format is not mapped, Part E 6); the slots are exported
// as XML outfit files instead (XML_COMMUNITY.md "Export the 20 preset slots", features/xml_community.h).
//
// Ported from Worldsmith (worldsmith by worldsmithh, GPL-3.0-or-later; reference/worldsmith-src/core/src):
//  - the models (Task 4, Leonida's tables): Model Changer lists Leonida's 1,664 models (leonida_tables/models.h,
//    model_pages.h), each played as with play_as below (controller ruling R12: Worldsmith's action, Leonida's list).
//    The two Worldsmith plays as (menu.rs:324-326 QUICK_PICKS, :777-778), Mandy and Vicki, are Leonida's models 243
//    and 374 there (Story Characters); kPlayAsModels keeps their keys;
//  - busy (swap.rs:33-45): no swap during a switch (IS_PLAYER_SWITCH_IN_PROGRESS, CHARACTER_IS_SWITCHING),
//    a cutscene (IS_CUTSCENE_PLAYING, IS_SCREEN_FADED_OUT), a mission route (HAS_ROUTE_IN_GPS_SLOT 1-3)
//    or in a car (GET_VEHICLE_PED_IS_USING);
//  - play_as (swap.rs:109-141): the model is checked (people.rs valid_ped), made beside the player
//    (people.rs spawn_story: spot 3 m along +x, heading 90, z from the ground probe from 3 m up, +1 m,
//    else the player's z) with the CREATE_PED script task, then become_ped (swap.rs:51-59): moved 1.5 m
//    to the player's side (GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS, SET_ENTITY_COORDS), CHANGE_PLAYER_TO_PED
//    (GET_PLAYER_INDEX, ped, 0, 0, 0), and the swap counts only if PLAYER_PED_ID is then that ped. A ped
//    that did not become the player is deleted (people.rs delete). Not ported: the story-character count
//    (a walk of the game's ped pool) and dress_default (the model's outfit list, fixed addresses);
//  - back_to_me (swap.rs:147-177): become_ped back to the own ped, then the borrowed one is deleted;
//  - an outfit (outfit.rs wear_hash / put_on): REQUEST_OUTFIT_FROM_PED (ped, outfit, 0) as an OUTFIT_TASK
//    script task; with a result whose low 32 bits are not 0, on the same script thread
//    APPLY_INVENTORY_ITEM_TO_PED (ped, result, 0) and RELEASE_OUTFIT (result). The worn outfit is read
//    with GET_EQUIPPED_OUTFIT_FOR_PED (ped). Worldsmith changes outfits only on peds it made, never on
//    Lucia or Jason ("yours come from the wardrobe", outfit.rs:123), so the presets work while playing
//    as a Model Changer model.
//
// Soft swap (Player Model Menu > Soft swap, docs/soft-swap-map.md; the engine is features/soft_swap.h): the page
// drives one SoftSwap (by default the process-wide one, attached at load by core/main.cpp through
// AttachProcessSoftSwap). A Model Changer play-as is refused while that swap is on (kSoftSwapBodyOn).
//
// Threads: everything here runs on the script thread (inside Pump), except SlotText, the Soft swap Status row and the
// attach functions (thread-safe).
#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "invoke.h"
#include "natives.h"
#include "registry.h"
#include "script_task.h"
#include "mask_probe.h"
#include "soft_swap.h"

namespace leonida::features {

struct PlayAsModel {
  const char* name;
  uint64_t key;
};
// menu.rs:324-326 QUICK_PICKS, the two Worldsmith plays as; on the PC Model Changer they are Leonida's models 243 and
// 374 (Story Characters), not rows of their own.
inline constexpr PlayAsModel kPlayAsModels[] = {{"Mandy", 0x95460bfdb3907738}, {"Vicki", 0x63073d1ee4a0783a}};

inline constexpr std::string_view kGoBackFirst = "go back to yourself first";        // swap.rs:111
inline constexpr std::string_view kYouAreYourself = "you are yourself";              // swap.rs:148
inline constexpr std::string_view kOwnPedGone = "your own ped is gone";              // swap.rs:152
inline constexpr std::string_view kDidNotSwitch = "the game did not switch";         // swap.rs:126
inline constexpr std::string_view kBackToYourself = "back to yourself";              // swap.rs:166
inline constexpr std::string_view kModelChanging = "a model change is still under way";
inline constexpr std::string_view kOutfitsOnModelsOnly =
    "outfits: play as a Model Changer model first (Lucia's and Jason's come from the wardrobe)";
inline constexpr std::string_view kOutfitBusy = "an outfit is still being put on";
// Leonida's refusal of a body change while a soft swap is on (menu 0x91a-0x97a; controller ruling for Task 4: the
// port refuses Model Changer's play-as while the page's swap is on).
inline constexpr std::string_view kSoftSwapBodyOn = "Soft swap body: switch the swap off first";

// swap.rs busy: why a swap cannot happen now (Worldsmith's text), or nullopt.
std::optional<std::string_view> SwapBusy(EntityHandle me);
// swap.rs become_ped: true when the player is `p` afterwards.
bool BecomePed(EntityHandle me, EntityHandle p);

// "Presets file" (Outfit presets): what the PC port does with Leonida's outfits.cfg. Thread-safe; set once at start
// by the XML pages (features/xml_community.h).
inline constexpr std::string_view kPresetsFileText = "in memory (outfits.cfg is not read on PC)";
std::string PresetsFileText();
void SetPresetsFileText(std::string text);

// An outfit preset slot as it is kept (Outfit presets): the Model Changer model and the outfit worn on it.
struct OutfitRecord {
  uint64_t model = 0;
  std::string name;  // the model's name in Model Changer
  uint32_t outfit = 0;
};

// The game side of a model change. Script thread.
struct ModelBackend {
  std::function<bool(uint64_t model)> valid;  // people.rs valid_ped
  // Makes the ped; `done` runs once (in a later Pump) with it, or a null handle.
  std::function<void(uint64_t model, Vector3 at, float heading, std::function<void(EntityHandle)> done)> create;
  std::function<void(EntityHandle ped)> remove;  // people.rs delete
  // outfit.rs wear_hash; `done` runs once (in a later Pump) with whether the outfit went on.
  std::function<void(EntityHandle ped, uint32_t outfit, std::function<void(bool)> done)> wear;
  bool complete() const { return valid && create && remove && wear; }
};

// The default backend: Worldsmith's natives and script tasks over `tasks`.
ModelBackend WorldsmithModelBackend(ScriptTasks& tasks);
// outfit.rs wear_hash over `tasks` (the backend's wear).
void WearOutfit(ScriptTasks& tasks, EntityHandle ped, uint32_t outfit, std::function<void(bool)> done);

// The swap and the outfit presets. Script thread, except SlotText.
class PlayerModels {
 public:
  static constexpr int kSlots = 20;  // Leonida's Slot row: 1..20 (menu.elf a = 0x14'00000001)
  using NotifyFn = std::function<void(std::string_view)>;

  PlayerModels(ScriptTasks& tasks, ModelBackend backend, NotifyFn notify);

  // swap.rs play_as. `then` runs (in a later Pump) only once the player is the new ped.
  // `failed` (optional) gets the reason of a refusal or failure, as well as the notification.
  void PlayAs(uint64_t key, std::string name, std::function<void(EntityHandle)> then = {},
              std::function<void(std::string_view)> failed = {});
  // swap.rs back_to_me. True when the player is back on the own ped.
  bool BackToMe();
  bool borrowed() const { return !IsNull(original_); }
  bool changing() const;  // a PlayAs waits for its ped
  // Leonida's R0 "a model or outfit change is running" (vars 0x1288e8, 0x128918, 0x128978, 0x128d60): a PlayAs
  // waits for its ped, or an outfit is being put on.
  bool busy() const { return changing() || wearing(); }
  // The Model Changer key the player plays as now (the borrowed ped is the player, PLAYER_PED_ID); nullopt when the
  // player is not a Model Changer model.
  std::optional<uint64_t> PlayingAs() const;
  // The soft swap whose being on refuses a body change (kSoftSwapBodyOn). Default: soft_swap::ProcessSwap();
  // nullptr: never refused. Set by AddPlayerModelMenu to the page's swap.
  void UseSoftSwap(const soft_swap::SoftSwap* swap) { soft_swap_ = swap; }

  // Soft swap keep look (in-game fix 2). The player's worn outfit (0 = none); nullopt with no player ped.
  std::optional<uint32_t> PlayerOutfit() const;
  // Soft swap's Swap now, before it tears a working swap down: "" if PlayAs would not refuse `key` for a reason
  // that does not depend on the swap or on a borrowed ped (a model change under way, no player, a cutscene, a
  // mission, a car, a model the game will not make); else the reason. Reads the game; no change.
  std::string PlayAsRefusal(uint64_t key) const;
  // Puts `outfit` on the player ped (Wear, no undo record). False, and nothing done, with no ped, busy(), or no
  // script-task functions. Not refused by SoftSwapRefuses (the swap owns this wear). Logs nothing: the caller does.
  bool KeepLook(uint32_t outfit);

  // Outfit presets (in memory). Slot is 1-based.
  void SelectSlot(int slot);
  std::string SlotText() const;  // "" for an empty slot, else "<model> outfit <hash>"; thread-safe
  std::optional<OutfitRecord> SlotAt(int slot) const;  // nullopt for an empty or bad slot; thread-safe
  void Save();
  void Load();
  // Load (model, then outfit) of an outfit from elsewhere (an XML outfit file): the model first unless the player is
  // already that Model Changer model, then the outfit on it.
  void LoadOutfit(uint64_t model, std::string name, uint32_t outfit);
  // Become this Model Changer model (an XML favorites list): back to your own character first if you are another.
  void PlayModel(uint64_t key, std::string name);
  void Clear();
  void Undo();
  // Lock outfit: while on, a look the game changes is put back (checked by LockTick). `quiet`: a value set from
  // config.json, which does not say that the lock needs a Model Changer model (Task 9a).
  void SetLock(bool on, bool quiet = false);
  void LockTick();
  bool locked() const { return lock_; }

  // Before the core unloads (ResetJob, script thread): a borrowed model goes back to the own ped (as
  // Back to my character, but the borrowed ped is only let go, since queued steps are dropped next).
  // Only while the player is still the borrowed ped and it is not dead or dying (IS_PED_DEAD_OR_DYING);
  // otherwise the handles are only let go (logged). True when the switch back happened.
  bool Restore();
  // Before the core unloads: work still waiting is forgotten, the lock is off. No natives.
  void Abandon();

 private:
  struct Slot {
    uint64_t model = 0;
    std::string name;
    uint32_t outfit = 0;
  };
  void Say(std::string_view text) const;
  void Wear(EntityHandle ped, uint32_t outfit, bool record_undo);
  bool wearing() const;
  // The player's ped if it is the borrowed Model Changer ped, else nullopt (and the reason said).
  std::optional<EntityHandle> ModelPed(bool say);
  // True (and kSoftSwapBodyOn said) while the soft swap is on: no body change then.
  bool SoftSwapRefuses() const;

  ScriptTasks& tasks_;
  ModelBackend backend_;
  NotifyFn notify_;
  EntityHandle original_{}, borrowed_{};
  uint64_t borrowed_key_ = 0;
  std::string borrowed_name_;
  bool changing_ = false;
  uint64_t change_tasks_gen_ = 0;
  bool wearing_ = false;
  uint64_t wear_tasks_gen_ = 0;
  uint64_t gen_ = 0;  // bumped by Abandon: a late answer from before it is ignored
  // Slots: read by SlotText on the overlay thread.
  mutable std::mutex slots_mutex_;
  std::vector<Slot> slots_ = std::vector<Slot>(kSlots);
  int slot_ = 1;
  // Undo: the outfit a ped wore before our last wear on it.
  EntityHandle undo_ped_{};
  uint32_t undo_outfit_ = 0;
  // Lock outfit.
  bool lock_ = false;
  EntityHandle lock_ped_{};
  uint32_t lock_outfit_ = 0;
  const soft_swap::SoftSwap* soft_swap_ = &soft_swap::ProcessSwap();
};

// The process-wide models: Tasks(), Worldsmith's backend and the native log.
PlayerModels& Models();

// ---- Soft swap page ----

// What the Soft swap page drives. `swap` nullptr: soft_swap::ProcessSwap(). `unavailable` "": the swap is attached to
// the game's memory with every target found, so Lucia's toggle and Status work; else why they stay greyed (it names
// the target not found). `log`: where the swap's lines go; empty: NativeLog (the loader log once the bridge is in).
struct SoftSwapPage {
  soft_swap::SoftSwap* swap = nullptr;
  std::string unavailable;
  soft_swap::LogFn log;
  // The read-only mask checks (mask_probe.h) under "Mask checks (read-only)". `mask` nullptr: ProcessProbe(). Each
  // `*_off` is why that row is greyed ("" = it works); ProcessSoftSwapPage() fills them from the process probe.
  mask_probe::MaskProbe* mask = nullptr;
  std::string looks_off, watch_off, infos_off;
};
// Before the game image is looked at (and in a process with no game): the page's rows stay greyed with this.
inline constexpr std::string_view kSoftSwapNotAttached =
    "the soft swap's game data is looked for when the core starts on the game (not done in this process)";
// Leonida's R0 log line (menu 0x1ae7; menu string 0xe7dfe) for request 9 (switch on), and its Status text.
inline constexpr std::string_view kSoftSwapR0Log =
    "outfits req 9 refused: busy (a model / outfit change is running) or no player ped";

// Attaches `mem` and `t` to `swap` (SoftSwap::Attach). Returns "" when every target is found and the memory is
// there, else the page's reason ("<target> not found ..."). Any thread; nothing is read or written.
std::string AttachSoftSwap(soft_swap::SoftSwap& swap, std::shared_ptr<soft_swap::GameMemory> mem,
                           const soft_swap::SwapTargets& t);
// core/main.cpp, at load, after the addresses are resolved and before the menus are built: AttachSoftSwap on
// soft_swap::ProcessSwap(), kept for ProcessSoftSwapPage. Returns the reason ("" = live). Thread-safe.
std::string AttachProcessSoftSwap(std::shared_ptr<soft_swap::GameMemory> mem, const soft_swap::SwapTargets& t);
// The process-wide page: ProcessSwap() and the last AttachProcessSoftSwap's reason (kSoftSwapNotAttached before).
SoftSwapPage ProcessSoftSwapPage();
// True for a key of Leonida's "Animals: ..." Model Changer categories (leonida_tables/models.h).
bool IsAnimalModel(uint64_t key);

// The Player Model Menu rows, in Leonida's order. `pm` defaults to Models(), `soft` to ProcessSoftSwapPage(); `pm`
// is pointed at the page's swap (PlayerModels::UseSoftSwap).
void AddPlayerModelMenu(FeatureRegistry& reg, PlayerModels* pm = nullptr, const SoftSwapPage* soft = nullptr);

}  // namespace leonida::features
