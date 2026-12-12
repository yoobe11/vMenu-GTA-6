// SPDX-License-Identifier: GPL-3.0-or-later
// Task 8f1: Leonida v0.6's Player Model Menu (labels, order, ranges, options, defaults and static texts
// from the v0.6 menu, menu.elf), the swap and the outfit presets. Ported from Worldsmith (worldsmith by
// worldsmithh, GPL-3.0-or-later; swap.rs, people.rs, outfit.rs, character.rs; see player_model.h).
#include "player_model.h"

#include <chrono>
#include <cstdio>
#include <memory>
#include <string>
#include <utility>

#include "hashes.h"
#include "invoke.h"
#include "leonida_tables/models.h"
#include "model_pages.h"
#include "xml_community.h"
#include "native_queue.h"
#include "rows.h"
#include "spooner.h"
#include "teleport.h"

namespace leonida::features {

namespace {
bool Yes(uint64_t native) { return Call<bool>(native); }  // swap.rs yes: the low byte only (Call<bool>)
bool Exists(EntityHandle h) { return !IsNull(h) && Call<bool>(hash::DOES_ENTITY_EXIST, h); }
uint32_t Equipped(EntityHandle ped) { return Call<uint32_t>(hash::GET_EQUIPPED_OUTFIT_FOR_PED, ped); }  // r[0] as u32

std::string Hex8(uint32_t v) {
  char b[16];
  std::snprintf(b, sizeof b, "%08x", v);
  return b;
}
}  // namespace

std::optional<std::string_view> SwapBusy(EntityHandle me) {
  // swap.rs:33-45, in Worldsmith's order and with its texts.
  if (Yes(hash::IS_PLAYER_SWITCH_IN_PROGRESS) || Yes(hash::CHARACTER_IS_SWITCHING))
    return std::string_view("a switch is already going on");
  if (Yes(hash::IS_CUTSCENE_PLAYING) || Yes(hash::IS_SCREEN_FADED_OUT)) return std::string_view("not during a cutscene");
  for (const uint64_t slot : hash::kMissionGpsSlots)
    if (Call<bool>(hash::HAS_ROUTE_IN_GPS_SLOT, slot)) return std::string_view("not during a mission");
  if (Call<EntityHandle>(hash::GET_VEHICLE_PED_IS_USING, me, 0).lo != 0) return std::string_view("get out of the car first");
  return std::nullopt;
}

bool BecomePed(EntityHandle me, EntityHandle p) {
  // swap.rs:51-59: 1.5 m to the player's side, then CHANGE_PLAYER_TO_PED (player, ped, 0, 0, 0).
  const Vector3 w = Call<Vector3>(hash::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS, me, Vector3{1.5f, 0, 0});
  Call(hash::SET_ENTITY_COORDS, p, w, 0, 1, 1, 0, -1.0f);
  const uint64_t player = PlayerIndex();
  Call(hash::CHANGE_PLAYER_TO_PED, player, p, 0, 0, 0);
  return PlayerPed() == p;
}

void WearOutfit(ScriptTasks& tasks, EntityHandle ped, uint32_t outfit, std::function<void(bool)> done) {
  // outfit.rs:246-248 wear_hash (o != 0), :107-116 put_on.
  if (outfit == 0) {
    if (done) done(false);
    return;
  }
  tasks.Run(
      task_hash::OUTFIT_TASK, task_hash::REQUEST_OUTFIT_FROM_PED,
      [ped, outfit](uint32_t token) {
        return std::vector<uint64_t>{ped.lo, ped.hi, uint64_t{outfit}, 0, uint64_t{token}};
      },
      [&tasks, ped, done](const TaskOutcome& o) {
        if (!o.ok || uint32_t(o.entity.lo) == 0) {  // outfit.rs:109: o[0] as u32 != 0
          if (done) done(false);
          return;
        }
        const EntityHandle held = o.entity;
        tasks.OnThread(
            o.thread,
            [ped, held, done] {
              const bool ok = Call<bool>(hash::APPLY_INVENTORY_ITEM_TO_PED, ped, held, 0);
              Call(hash::RELEASE_OUTFIT, held);
              if (done) done(ok);
            },
            [done] {
              if (done) done(false);
            });
      });
}

ModelBackend WorldsmithModelBackend(ScriptTasks& tasks) {
  const PedBackend peds = WorldsmithPedBackend(tasks);  // people.rs valid_ped and create (spawn_story)
  ModelBackend b;
  b.valid = peds.valid;
  b.create = [create = peds.create](uint64_t model, Vector3 at, float heading, std::function<void(EntityHandle)> done) {
    create(model, at, heading, {}, std::move(done));  // spawn_story: no setup
  };
  // people.rs:598-605 delete: on a script thread that owns PED_TASK.
  b.remove = [&tasks](EntityHandle ped) {
    tasks.OnOwner(
        task_hash::PED_TASK,
        [ped] {
          EntityHandle e = ped;
          Call(hash::SET_ENTITY_AS_MISSION_ENTITY, e, 1, 1);
          Call(hash::DELETE_PED, &e);
        },
        [&tasks] { tasks.Log("player model: no script that owns the ped task ticked; the borrowed ped is kept"); });
  };
  b.wear = [&tasks](EntityHandle ped, uint32_t outfit, std::function<void(bool)> done) {
    WearOutfit(tasks, ped, outfit, std::move(done));
  };
  return b;
}

// ---- the swap ----

PlayerModels::PlayerModels(ScriptTasks& tasks, ModelBackend backend, NotifyFn notify)
    : tasks_(tasks), backend_(std::move(backend)), notify_(std::move(notify)) {}

void PlayerModels::Say(std::string_view text) const {
  if (notify_) notify_(text);
}

bool PlayerModels::changing() const { return changing_ && change_tasks_gen_ == tasks_.Generation(); }
bool PlayerModels::wearing() const { return wearing_ && wear_tasks_gen_ == tasks_.Generation(); }

std::optional<uint64_t> PlayerModels::PlayingAs() const {
  if (!borrowed()) return std::nullopt;
  const EntityHandle me = PlayerPed();
  if (IsNull(me) || me != borrowed_) return std::nullopt;
  return borrowed_key_;
}

bool PlayerModels::SoftSwapRefuses() const {
  if (!soft_swap_ || !(soft_swap_->active(soft_swap::kLucia) || soft_swap_->active(soft_swap::kJason))) return false;
  Say(kSoftSwapBodyOn);
  return true;
}

void PlayerModels::PlayAs(uint64_t key, std::string name, std::function<void(EntityHandle)> then,
                           std::function<void(std::string_view)> failed) {
  // Every refusal and failure is said as before, and also handed to `failed` (the Soft swap page's Status).
  auto fail = [this, failed](std::string_view text) {
    Say(text);
    if (failed) failed(text);
  };
  // Soft swap: no body change while a swap is on (the swap's body info is the player's body at switch-on).
  if (SoftSwapRefuses()) {
    if (failed) failed(kSoftSwapBodyOn);
    return;
  }
  // swap.rs:109-141 play_as.
  if (borrowed()) {
    fail(kGoBackFirst);
    return;
  }
  if (changing()) {
    fail(kModelChanging);
    return;
  }
  const EntityHandle me = PlayerPed();
  if (IsNull(me)) {
    fail("no player");
    return;
  }
  if (const auto why = SwapBusy(me)) {
    fail(*why);
    return;
  }
  // people.rs:186-202 spawn_story (the story-character count is not ported: it walks the ped pool).
  if (!backend_.complete() || !backend_.valid(key)) {
    fail(name + ": not a valid person here");
    return;
  }
  const Vector3 p = Call<Vector3>(kGetEntityCoords, me, 0);
  const float x = p.x + 3.0f, y = p.y;  // people.rs:147-150 spot(p, 0): 3 m along +x, heading 90
  const std::optional<float> ground = GroundZ(x, y, p.z + 3.0f);
  const float z = ground ? *ground + 1.0f : p.z;
  changing_ = true;
  change_tasks_gen_ = tasks_.Generation();
  const uint64_t gen = gen_, tasks_gen = change_tasks_gen_;
  backend_.create(key, {x, y, z}, 90.0f, [this, gen, tasks_gen, key, name, then, fail](EntityHandle ped) {
    if (gen != gen_ || tasks_gen != tasks_.Generation()) return;  // abandoned meanwhile
    changing_ = false;
    if (IsNull(ped)) {
      fail(name + ": could not make her here");
      return;
    }
    const EntityHandle me = PlayerPed();
    std::optional<std::string_view> why;
    if (IsNull(me)) why = "no player";
    if (!why) why = SwapBusy(me);
    if (why) {
      backend_.remove(ped);
      fail(*why);
      return;
    }
    if (!BecomePed(me, ped)) {
      backend_.remove(ped);
      fail(kDidNotSwitch);
      return;
    }
    original_ = me;
    borrowed_ = ped;
    borrowed_key_ = key;
    borrowed_name_ = name;
    Say("you are " + name + " now (Back to my character to return)");
    if (then) then(ped);
  });
}

bool PlayerModels::BackToMe() {
  // swap.rs:147-177 back_to_me.
  if (!borrowed()) {
    Say(kYouAreYourself);
    return false;
  }
  const EntityHandle me = PlayerPed();
  if (IsNull(me)) return false;
  if (!Exists(original_)) {
    original_ = borrowed_ = {};
    borrowed_key_ = 0;
    Say(kOwnPedGone);
    return false;
  }
  if (const auto why = SwapBusy(me)) {
    Say(*why);
    return false;
  }
  if (!BecomePed(me, original_)) {
    Say(kDidNotSwitch);
    return false;
  }
  const EntityHandle b = borrowed_;
  original_ = borrowed_ = {};
  borrowed_key_ = 0;
  if (!IsNull(b)) backend_.remove(b);
  Say(kBackToYourself);
  return true;
}

bool PlayerModels::Restore() {
  if (!borrowed()) return false;
  // Only from a living borrowed player (the swap's own state); otherwise only the handles are let go.
  const EntityHandle me = PlayerPed();
  std::string why;
  bool back = false;
  if (IsNull(me) || me != borrowed_) {
    why = "the player is not the borrowed ped any more";
  } else if (Call<bool>(hash::IS_PED_DEAD_OR_DYING, me, 1)) {  // Worldsmith's (ped, 1), swap.rs:93
    why = "the borrowed ped is dead or dying";
  } else if (!Exists(original_)) {
    why = std::string(kOwnPedGone);
  } else if (const auto busy = SwapBusy(me)) {
    why = std::string(*busy);
  } else if (!(back = BecomePed(me, original_))) {
    why = std::string(kDidNotSwitch);
  }
  Say(back ? std::string("back to yourself before the unload (the borrowed ped is left where it is)")
           : "unload: not switched back (" + why + "); the swap's handles are let go");
  original_ = borrowed_ = {};
  borrowed_key_ = 0;
  return back;
}

void PlayerModels::Abandon() {
  ++gen_;
  changing_ = false;
  wearing_ = false;
  lock_ = false;
  lock_ped_ = {};
  lock_outfit_ = 0;
  undo_ped_ = {};
  undo_outfit_ = 0;
  original_ = borrowed_ = {};  // references only: nothing is deleted or switched here
  borrowed_key_ = 0;
}

// ---- outfit presets ----

std::optional<EntityHandle> PlayerModels::ModelPed(bool say) {
  const EntityHandle me = PlayerPed();
  if (!IsNull(me) && borrowed() && me == borrowed_) return me;
  if (say) Say(kOutfitsOnModelsOnly);
  return std::nullopt;
}

void PlayerModels::SelectSlot(int slot) {
  std::lock_guard lock(slots_mutex_);
  if (slot >= 1 && slot <= kSlots) slot_ = slot;
}

std::string PlayerModels::SlotText() const {
  std::lock_guard lock(slots_mutex_);
  const Slot& s = slots_[size_t(slot_ - 1)];
  if (s.model == 0) return "";
  return s.name + " outfit " + Hex8(s.outfit);
}

void PlayerModels::Save() {
  const auto ped = ModelPed(true);
  if (!ped) return;
  const uint32_t outfit = Equipped(*ped);
  if (outfit == 0) {
    Say("outfits: no outfit to save on this model");
    return;
  }
  int n;
  {
    std::lock_guard lock(slots_mutex_);
    slots_[size_t(slot_ - 1)] = {borrowed_key_, borrowed_name_, outfit};
    n = slot_;
  }
  Say("outfits: saved in slot " + std::to_string(n));
}

std::optional<OutfitRecord> PlayerModels::SlotAt(int slot) const {
  std::lock_guard lock(slots_mutex_);
  if (slot < 1 || slot > kSlots) return std::nullopt;
  const Slot& s = slots_[size_t(slot - 1)];
  if (s.model == 0) return std::nullopt;
  return OutfitRecord{s.model, s.name, s.outfit};
}

void PlayerModels::Load() {
  Slot s;
  int n;
  {
    std::lock_guard lock(slots_mutex_);
    s = slots_[size_t(slot_ - 1)];
    n = slot_;
  }
  if (s.model == 0) {
    Say("outfits: slot " + std::to_string(n) + " is empty");
    return;
  }
  LoadOutfit(s.model, s.name, s.outfit);
}

std::optional<uint32_t> PlayerModels::PlayerOutfit() const {
  const EntityHandle me = PlayerPed();
  if (IsNull(me)) return std::nullopt;
  return Equipped(me);
}

std::string PlayerModels::PlayAsRefusal(uint64_t key) const {
  // The checks PlayAs makes first that do not depend on the soft swap or on a borrowed ped (those go back first).
  if (changing()) return std::string(kModelChanging);
  const EntityHandle me = PlayerPed();
  if (IsNull(me)) return "no player";
  if (const auto why = SwapBusy(me)) return std::string(*why);
  if (!backend_.complete() || !backend_.valid(key)) return "not a valid person here";
  return {};
}

bool PlayerModels::KeepLook(uint32_t outfit) {
  const EntityHandle me = PlayerPed();
  if (IsNull(me) || busy() || !ScriptTasksAvailable()) return false;
  Wear(me, outfit, /*record_undo=*/false);
  return true;
}

void PlayerModels::LoadOutfit(uint64_t model, std::string name, uint32_t outfit) {
  const EntityHandle me = PlayerPed();
  if (IsNull(me)) return;
  if (borrowed() && me == borrowed_ && borrowed_key_ == model) {  // the model first, then the outfit
    Wear(me, outfit, true);
    return;
  }
  if (SoftSwapRefuses()) return;  // before Back to my character: no half-done change
  if (borrowed() && !BackToMe()) return;
  PlayAs(model, std::move(name), [this, outfit](EntityHandle ped) { Wear(ped, outfit, true); });
}

void PlayerModels::PlayModel(uint64_t key, std::string name) {
  const EntityHandle me = PlayerPed();
  if (IsNull(me)) return;
  if (borrowed() && me == borrowed_ && borrowed_key_ == key) {
    Say("you are " + name + " already");
    return;
  }
  if (SoftSwapRefuses()) return;  // before Back to my character: no half-done change
  if (borrowed() && !BackToMe()) return;
  PlayAs(key, std::move(name));
}

void PlayerModels::Clear() {
  std::lock_guard lock(slots_mutex_);
  slots_[size_t(slot_ - 1)] = {};
}

void PlayerModels::Undo() {
  const auto ped = ModelPed(false);
  if (!ped || IsNull(undo_ped_) || *ped != undo_ped_ || undo_outfit_ == 0) {
    Say("outfits: nothing to undo");
    return;
  }
  const uint32_t outfit = undo_outfit_;
  undo_ped_ = {};
  undo_outfit_ = 0;
  Wear(*ped, outfit, false);
}

void PlayerModels::Wear(EntityHandle ped, uint32_t outfit, bool record_undo) {
  if (wearing()) {
    Say(kOutfitBusy);
    return;
  }
  const uint32_t before = Equipped(ped);
  wearing_ = true;
  wear_tasks_gen_ = tasks_.Generation();
  const uint64_t gen = gen_;
  backend_.wear(ped, outfit, [this, gen, ped, outfit, before, record_undo](bool ok) {
    if (gen != gen_) return;
    wearing_ = false;
    if (!ok) {
      Say("outfits: outfit " + Hex8(outfit) + " not applied");
      return;
    }
    if (record_undo && before != 0 && before != outfit) {
      undo_ped_ = ped;
      undo_outfit_ = before;
    }
    if (lock_ && lock_ped_ == ped) lock_outfit_ = outfit;  // the menu's own change is the locked look
    Say("outfits: outfit " + Hex8(outfit) + " on");
  });
}

void PlayerModels::SetLock(bool on, bool quiet) {
  lock_ = on;
  lock_ped_ = {};
  lock_outfit_ = 0;
  if (!on) return;
  if (!ModelPed(!quiet)) return;  // said once; the lock engages when a Model Changer model is played
  LockTick();
}

void PlayerModels::LockTick() {
  if (!lock_) return;
  const auto ped = ModelPed(false);
  if (!ped) {
    lock_ped_ = {};
    return;
  }
  const uint32_t now = Equipped(*ped);
  if (lock_ped_ != *ped) {  // a new model: its look now is the locked one
    lock_ped_ = *ped;
    lock_outfit_ = now;
    return;
  }
  if (lock_outfit_ == 0 || now == lock_outfit_ || wearing()) return;
  Say("lock outfit: the game changed the look");  // Leonida's log line (menu.elf 0xd6c85)
  Wear(*ped, lock_outfit_, false);
}

namespace {
std::mutex g_presets_mutex;
std::string g_presets_text(kPresetsFileText);
}  // namespace

std::string PresetsFileText() {
  std::lock_guard lock(g_presets_mutex);
  return g_presets_text;
}

void SetPresetsFileText(std::string text) {
  std::lock_guard lock(g_presets_mutex);
  g_presets_text = std::move(text);
}

PlayerModels& Models() {
  static PlayerModels m(Tasks(), WorldsmithModelBackend(Tasks()), [](std::string_view text) {
    const std::string t(text);
    NativeLog("player model: " + t);
  });
  return m;
}

// ---- the menu ----

namespace {

using namespace rows;

const char* const kTextEntry = "needs on-screen text entry (not ported yet)";
const char* const kFavorites =
    "Leonida stars the model in its Model Changer Favorites (kept in a file); the PC Model Changer has no Favorites "
    "list (Leonida's Favorites page is not ported), so there is nothing to star";
const char* const kNoModelTable =
    "Leonida builds this page at run time from the model's outfit list, read through game functions at fixed "
    "addresses (Worldsmith's outfit list is the same kind: outfit.rs outfits); no native for it is identified";
const char* const kNearest =
    "needs the nearest-ped search over the game's ped pool and the model's outfit list (fixed addresses, not ported)";
const char* const kNoLookNative =
    "Leonida changes the look piece by piece through game functions (Part C); Worldsmith does it through the "
    "model's outfit list and kit tables at fixed addresses (outfit.rs); no native for it is identified on this build";
const char* const kProtagonist =
    "Worldsmith never changes Lucia's or Jason's outfits (they come from the wardrobe, outfit.rs:123), and Leonida's "
    "ready-outfit list is built at run time (not extracted)";
const char* const kTodoMap =
    "Leonida does it without a native call the extraction could find (memory write or detour hook, Part C TODO-map)";
const char* const kNoNative =
    "no native for it is identified on this build (Leonida's PS5 handlers are not mapped to hashes)";
// Soft swap page (docs/soft-swap-map.md).
const char* const kWalkVoice =
    "on PC the swapped body always keeps the picked model's walk & voice: Leonida picks Lucia's voice fields (map T3) "
    "by a rule tied to PS5 data addresses (0xb400000-0xb43ffff), which are not found on Xbox, so the port never "
    "writes them";
// Soft swap page, in-game fix 3.
const std::string_view kSoftNoneYet = "none yet: pick one in Change into";
const std::string_view kSoftJasonLater = "Jason: not on PC yet (Lucia only for now)";
const std::string_view kSoftCannotGoBack = "could not go back to your own character";
const std::string_view kSoftCannotUndo = "could not undo the earlier swap: restart the game";
// How long the switch-on waits for the game to build the new body (ticks, about 5 s at 60 fps).
constexpr uint32_t kSoftSwitchOnTicks = 300;
const char* const kRandomEvery =
    "a timer for Random outfit, which is not available; Leonida saves the choice (\"saved!\")";

// A disabled info row with Leonida's static text.
RowSpec Note(Path path, std::string label, std::string text, std::string why) {
  RowSpec s = Off(Row(std::move(path), std::move(label), ItemKind::Info), std::move(why));
  s.info = [text = std::move(text)] { return text; };
  return s;
}

// The page's own refusals before the engine runs (R0, no choice, Jason, a failed play-as), for Status. Overlay thread reads it.
struct PageRefusal {
  mutable std::mutex mu;
  std::string text;
  void Set(std::string_view t) {
    std::lock_guard lock(mu);
    text = std::string(t);
  }
  std::string Get() const {
    std::lock_guard lock(mu);
    return text;
  }
};

}  // namespace

// ---- Soft swap: attach ----

namespace {
std::mutex g_soft_mutex;
std::string g_soft_unavailable(kSoftSwapNotAttached);
}  // namespace

std::string AttachSoftSwap(soft_swap::SoftSwap& swap, std::shared_ptr<soft_swap::GameMemory> mem,
                           const soft_swap::SwapTargets& t) {
  // The targets by their Addresses names (docs/soft-swap-map.md "On Xbox 1.0.2.1"), every one that is missing.
  const std::pair<const std::optional<uintptr_t>*, const char*> targets[] = {
      {&t.model_map, "model_map"},           {&t.model_map_count, "model_map_count"},
      {&t.model_info_table, "model_info_table"}, {&t.model_info_bits, "model_info_bits"},
      {&t.model_info_stride, "model_info_stride"}, {&t.local_player, "local_player"}};
  std::string missing;
  for (const auto& [target, name] : targets)
    if (!*target) missing += (missing.empty() ? "" : ", ") + std::string(name);
  const bool has_mem = bool(mem);
  if (!swap.Attach(std::move(mem), t))
    return "a soft swap is on: it stays attached to the memory it was applied through";
  if (!missing.empty())
    return "the soft swap's game data was not found on this build: " + missing +
           " not found (its signature did not match; docs/soft-swap-map.md \"On Xbox 1.0.2.1\")";
  if (!has_mem) return "the game's memory is not attached";
  return {};
}

std::string AttachProcessSoftSwap(std::shared_ptr<soft_swap::GameMemory> mem, const soft_swap::SwapTargets& t) {
  std::string why = AttachSoftSwap(soft_swap::ProcessSwap(), std::move(mem), t);
  std::lock_guard lock(g_soft_mutex);
  g_soft_unavailable = why;
  return why;
}

SoftSwapPage ProcessSoftSwapPage() {
  SoftSwapPage p;
  p.swap = &soft_swap::ProcessSwap();
  std::lock_guard lock(g_soft_mutex);
  p.unavailable = g_soft_unavailable;
  p.looks_off = mask_probe::ProcessProbe().UnavailableLooks();
  p.watch_off = mask_probe::ProcessProbe().UnavailableWatch();
  p.infos_off = mask_probe::ProcessProbe().UnavailableInfos();
  return p;
}

bool IsAnimalModel(uint64_t key) {
  for (const leonida_tables::Category& c : leonida_tables::kModelCategories) {
    if (std::string_view(c.title).rfind("Animals: ", 0) != 0) continue;
    for (uint32_t i = 0; i < c.count; ++i)
      if (leonida_tables::kModels[c.first + i].model == key) return true;
  }
  return false;
}

// Worldsmith's two play-as models are rows of Leonida's list (docs/leonida-tables.md, "Model keys proven").
static_assert(leonida_tables::kModels[243].model == kPlayAsModels[0].key);  // Mandy
static_assert(leonida_tables::kModels[374].model == kPlayAsModels[1].key);  // Vicki

void AddPlayerModelMenu(FeatureRegistry& reg, PlayerModels* pm_in, const SoftSwapPage* soft_in) {
  PlayerModels* pm = pm_in ? pm_in : &Models();
  const SoftSwapPage soft_page = soft_in ? *soft_in : ProcessSoftSwapPage();
  const bool tasks = ScriptTasksAvailable();
  const std::string no_tasks(kNoScriptTask);
  const Path root{"Player Model Menu"};
  const Path changer{"Player Model Menu", "Model Changer"};
  const Path presets{"Player Model Menu", "Outfit presets"};
  const Path jason{"Player Model Menu", "Outfit presets", "Jason"};
  const Path lucia{"Player Model Menu", "Outfit presets", "Lucia"};
  const Path soft{"Player Model Menu", "Soft swap (the story keeps working)"};

  // A row that needs script tasks (the model is made, an outfit put on or a ped deleted with them).
  auto Action = [&](const Path& path, std::string label, std::function<void()> fn) {
    RowSpec s = Row(path, std::move(label), ItemKind::Action);
    if (!tasks) return Off(std::move(s), no_tasks);
    s.apply = [fn = std::move(fn)](const RowValue&) { fn(); };
    return s;
  };

  // ---- Model ----
  // Task 4 (Leonida's tables): Model Changer is Leonida's page 0x11 (model_pages.h): its Favorites row (greyed: the
  // list is not ported), then the 17 model categories, each listing its models, 1,664 rows. Leonida's list replaces
  // the two rows Worldsmith plays as (menu.rs:777-778): Mandy is Leonida's model 243 and Vicki model 374, both in
  // Story Characters (389) (static_asserts above AddPlayerModelMenu).
  // What Leonida does with a row (docs/leonida-tables.md section 4): action 0x10 with the model index (menu
  // 0xa401e-0xa4046); with page 0x42 not on the menu stack it sets the pending play-as var 0x12897c = index and var
  // 0x128978 = 2 (menu 0xabb4e-0xabb83); the tick takes the key at menu 0xea750 + 12 * index (menu 0x27eb0-0x27ec2),
  // checks it with ps5:0x6cd1c90 and ps5:0x6cd2250 (menu 0x2824a, 0x2825b, through wrapper menu 0x5d01a) and
  // requests it with ps5:0x6cd1e10 (key, 0), argc 2 (menu 0x2828d). None of those handlers is identified on PC.
  // PARTIAL PORT (controller ruling R12: Worldsmith's action with Leonida's list): a row is Task 8f1's play-as,
  // PlayerModels::PlayAs (Worldsmith's swap.rs play_as) with the row's key and label, as the two Worldsmith rows were:
  // IS_MODEL_VALID / IS_MODEL_A_PED first, the swap busy checks, a ped that did not become the player deleted, and a
  // row picked while a change is under way refused (kModelChanging). No native is added. Labels: model_pages.h.
  reg.Add(Off(Row(changer, "Favorites", ItemKind::Action), std::string(kModelFavorites)));
  ForEachModelRow(changer, [&](const Path& path, size_t i) {
    const uint64_t key = leonida_tables::kModels[i].model;
    const std::string name = leonida_tables::kModels[i].label;
    reg.Add(Action(path, name, [pm, key, name] { pm->PlayAs(key, name); }));
  });
  reg.Add(Off(Row(root, "Type model name", ItemKind::Action), std::string(kTextEntry) +
                                                                  "; and no model name list is known on this build "
                                                                  "beyond Model Changer's"));
  reg.Add(Action(root, "Back to my character", [pm] { pm->BackToMe(); }));
  // ---- Favorites ----
  reg.Add(Off(Row(root, "Favorite current model", ItemKind::Action), kFavorites));
  // The XML file pages (Task 9b): the overlay points these rows at its pages (features/xml_community.h).
  reg.Add(Off(Row(root, "Model favorites (XML)", ItemKind::Action), std::string(kXmlPageReason)));
  // ---- Outfits ----
  reg.Add(Off(Row(root, "Outfit Changer", ItemKind::Action), kNoModelTable));

  // Outfit presets: in memory here; outfits.cfg is not read or written on PC (Task 9b, see the header).
  {
    RowSpec s = Slider(presets, "Slot", 1, PlayerModels::kSlots, 1, 1);  // var 0x1186a8 = 1
    s.apply = [pm](const RowValue& v) { pm->SelectSlot(int(v.value)); };
    reg.Add(std::move(s));
  }
  {
    RowSpec s = Row(presets, "In this slot", ItemKind::Info);
    s.info = [pm] { return pm->SlotText(); };
    reg.Add(std::move(s));
  }
  reg.Add(Action(presets, "Save current outfit here", [pm] { pm->Save(); }));
  reg.Add(Action(presets, "Load (model, then outfit)", [pm] { pm->Load(); }));
  {
    RowSpec s = Row(presets, "Clear this slot", ItemKind::Action);
    s.apply = [pm](const RowValue&) { pm->Clear(); };
    reg.Add(std::move(s));
  }
  reg.Add(Off(Row(presets, "Saved outfits (XML)", ItemKind::Action), std::string(kXmlPageReason)));
  reg.Add(Off(Row(presets, "Naked (take off all clothes)", ItemKind::Action), kNoLookNative));
  reg.Add(Off(Row(presets, "Random outfit", ItemKind::Action), kNoModelTable));
  reg.Add(Off(Row(presets, "Remove tattoos", ItemKind::Action), kNoLookNative));
  reg.Add(Action(presets, "Undo last change", [pm] { pm->Undo(); }));
  reg.Add(Off(Row(presets, "Random outfit for nearest ped", ItemKind::Action), kNearest));
  reg.Add(Off(Row(presets, "Remove tattoos of nearest ped", ItemKind::Action), kNearest));
  reg.Add(Off(Row(jason, "Ready outfits", ItemKind::Action), kProtagonist));
  reg.Add(Off(Row(jason, "Load this slot on Jason", ItemKind::Action), kProtagonist));
  reg.Add(Off(Row(lucia, "Ready outfits", ItemKind::Action), kProtagonist));
  reg.Add(Off(Row(lucia, "Load this slot on Lucia", ItemKind::Action), kProtagonist));
  {
    // menu.elf 0x139720: Leonida's status of outfits.cfg; on PC what is done with it (set at start, Task 9b).
    RowSpec s = Row(presets, "Presets file", ItemKind::Info);
    s.info = &PresetsFileText;
    reg.Add(std::move(s));
  }

  reg.Add(Off(Row(root, "Nearby peds' outfits", ItemKind::Action), kNearest));
  // ---- Outfit options ----
  {
    RowSpec s = Row(root, "Lock outfit", ItemKind::Toggle);
    if (!tasks) {
      reg.Add(Off(std::move(s), no_tasks));
    } else {
      s.apply = [pm](const RowValue& v) { pm->SetLock(v.on, v.from_file); };
      s.tick = [pm] { pm->LockTick(); };
      s.tick_ms = kReapplyMs;
      reg.Add(std::move(s));
    }
  }
  reg.Add(Off(Row(root, "Keep look, allow accessories", ItemKind::Toggle), kNoLookNative));
  reg.Add(Off(List(root, "Random outfit every (saved!)", {"Off", "5 s", "10 s", "30 s"}, 0), kRandomEvery));
  // ---- Model options ----
  reg.Add(Off(Row(root, "Keep weapons on model change", ItemKind::Toggle), kTodoMap));
  {
    RowSpec s = Off(Row(root, "Animal attack (R2)", ItemKind::Toggle), kNoNative);
    s.init.on = true;  // var 0x11928c = 1
    reg.Add(std::move(s));
  }
  reg.Add(Note(root, "Fight & grab on a model", "try rows below", kNoNative));
  reg.Add(Off(Row(root, "Use Lucia's animations", ItemKind::Toggle), kNoNative));
  reg.Add(Off(Row(root, "Use Jason's animations", ItemKind::Toggle), kTodoMap));
  // ---- Story ----
  // Leonida's info rows about the soft swap (its steps, and the Shops note pointing at the page: the game knows its
  // protagonist by model info +0x60, which the swap keeps on the body; docs/soft-swap-map.md): available with the
  // swap, like Status; greyed with the swap's reason when its targets were not found. No apply.
  auto SwapNote = [&soft_page](Path path, std::string label, std::string text) {
    RowSpec s = Row(std::move(path), std::move(label), ItemKind::Info);
    s.info = [text = std::move(text)] { return text; };
    if (!soft_page.unavailable.empty()) s = Off(std::move(s), soft_page.unavailable);
    return s;
  };
  reg.Add(SwapNote(root, "Shops & items on a model", "need Soft swap"));
  // Soft swap (docs/soft-swap-map.md, the authority for Leonida's own page; engine: soft_swap.h).
  // In-game fix 3 (the user's request, 2026-12-10): the page is the port's own design, three simple choices:
  // Character to change (Lucia / Jason), Change into (a model picker), and Swap now, which plays as the chosen
  // model and switches the swap on in one step. It replaces Leonida's two toggles ("Lucia / Jason plays as this
  // model") and its info rows "1.", "2.", "3." and "Both"; Leonida's map stays as it is. No animal is offered; Jason
  // is not on PC yet (the list allows him, Swap now says so). Status shows the page's own refusal if the last
  // Swap now stopped there, else the swap's Status text, else "off".
  // The swap's main tick (re-assertion, model request, watch, keep look) must run whenever the swap is on, with no
  // toggle row to switch on: it is owned by the Status row (RowSpec::always_ticks), whose reset also undoes the swap
  // on ResetAll (before an unload), as the old toggle's off did.
  // PARTIAL PORT (each disclosed; Task 5 writes the docs):
  //  - the body is the player's body after the page's own play-as (ruling R9), read as data by the engine;
  //  - switch-on writes at once (ruling R19); Leonida writes on its next tick. The effect shows after a save load;
  //  - R0 (menu 0x1aba-0x1ae1, 0x6665) runs here before anything else: a model or outfit change under way
  //    (PlayerModels::busy) or no player ped (PLAYER_PED_ID), logged in Leonida's "outfits req 9 refused" shape.
  //    Undo swap is never refused: the undo needs no ped;
  //  - no voice fields (T3, ruling R7), no VI-Patch refusals (R5's VI-Patch text, R6: that row is
  //    disabled on PC);
  //  - in-game fix 1: the body model's request (main tick step 4, every 150 ticks, the first on the first tick after
  //    a switch-on) and release (undo step 4) ARE ported, with the Xbox natives REQUEST_MODEL and
  //    SET_MODEL_AS_NO_LONGER_NEEDED chosen by purpose: the PS5 identities (ps5:0x6cd1e10 / 0x6cd6590) are inferred,
  //    not mapped. The release happens on a switch-off only (Undo swap, or Swap now over a swap that is on); after a
  //    menu reload or unload (CoreStop, UndoAll: no natives there) the body model stays requested until the game
  //    drops it. Every 150 ticks the page also logs "soft swap watch: ..." (what the game built the player from)
  //    when it changes;
  //  - in-game fix 2: keep-look (main tick step 5) is ported through the outfit path (PlayerModels::Equipped / Wear),
  //    not Leonida's head read (PS5 game function 0x985520, not on PC): the body's face may stay the protagonist's.
  //    It needs the script-task functions. It acts once per new body ped (a new player handle whose info is the body)
  //    and does not fight later outfit changes the game makes on the same ped. The worn outfit is game state the
  //    game may save: keep-look now does this on PC too. The undo paths (CoreStop, UndoAll) do no keep-look;
  //  - no copy on the loader's control page: the undo on unload and hot reload is CoreStop's (UndoSoftSwapOnStop);
  //  - one Status for Lucia (Leonida's one buffer serves both; Jason is not on PC yet);
  //  - port only (ruling R23): Model Changer, XML favorite and XML outfit picks are refused while a swap is on
  //    (kSoftSwapBodyOn, PlayerModels::PlayAs / PlayModel / LoadOutfit); Leonida refuses none of them. Swap now
  //    switches the swap off first, so its own play-as is not refused;
  //  - memory writes (user's permission 2026-12-09): the only feature that writes game memory. Two DATA fields, never
  //    code, never the save: Lucia's model-map slot (u32) and the body's model info +0x60 (u64), both targets found by
  //    signature per load. Each write is a CAS from the original value, journaled and undone (off, reload, unload);
  //  - re-assertion (R8) as Leonida: each tick, only from the original value; a third value is left alone and shown in
  //    Status;
  //  - port only, refuse or skip but never write: the pending-list check (R12), the three extra checks (R20) and the
  //    real infos resolved through the map instead of info +0x68 (R10 / R13);
  //  - Leonida's risk (R15) stays: if the game unregisters the body's info while the swap is on, Lucia's map entry is
  //    lost until a restart (game data, not the save).
  // Memory writes need no script-task functions; Swap now does (its play-as makes the model with them).
  soft_swap::SoftSwap* swap = soft_page.swap ? soft_page.swap : &soft_swap::ProcessSwap();
  pm->UseSoftSwap(swap);
  const auto refusal = std::make_shared<PageRefusal>();
  const soft_swap::LogFn log =
      soft_page.log ? soft_page.log : soft_swap::LogFn([](std::string_view t) { NativeLog(t); });
  // The page's state. The choice is read by the overlay thread (Chosen); the rest is the script thread's.
  struct SoftPageState {
    std::mutex mu;
    uint64_t chosen_key = 0;
    std::string chosen_label;  // "" = none yet
    size_t character = 0;      // 0 Lucia, 1 Jason
    uint32_t ticks = 0;        // since the last successful switch-on (the request's 150-tick period)
    // Keep look (in-game fix 2): the body's outfit at switch-on, the last player ped handled, failed tries.
    uint32_t keep_outfit = 0;
    EntityHandle keep_handle{};
    uint32_t keep_tries = 0;
    // The switch-on waits for the game: the play-as's native has made the player the new ped, but the raw
    // [[local_player]+0x20] the engine reads may follow a frame later. `then` records the ped and a deadline; the tick
    // tries SwitchOn (quietly) until it works or the deadline passes.
    bool pending = false;
    uint64_t gen = 0;  // bumped by every turn_off / reset: a play-as that was in flight then does nothing when it ends
    uint64_t pending_key = 0;  // the chosen model: the body must be it (SoftSwap::SwitchOn's expect_body)
    EntityHandle pending_ped{};
    uint32_t pending_left = 0;   // ticks left
    uint32_t pending_wait = 0;   // ticks until the next try
    std::string pending_reason;  // the last refusal
    std::string Chosen() {
      std::lock_guard lock(mu);
      return chosen_label;
    }
  };
  const auto st = std::make_shared<SoftPageState>();
  // Switches Lucia's swap off: clears keep look, undoes, and releases the body model. Release rule: whenever the swap
  // was on, even if SwitchOff left some fields (restart the game): the request is ours either way, and the release
  // only drops our hold, it writes no game memory.
  // Returns the SwitchOff's status text.
  auto turn_off = [swap, log, st] {
    st->keep_outfit = 0;
    st->keep_handle = {};
    st->keep_tries = 0;
    st->pending = false;
    ++st->gen;
    const auto key = swap->body_key(soft_swap::kLucia);
    const std::string status = swap->SwitchOff(soft_swap::kLucia, log);
    if (key) Call<void>(hash::SET_MODEL_AS_NO_LONGER_NEEDED, *key);
    return status;
  };
  // The switch-on path, once the chosen model is the player (the body is Model Changer's ped, ruling R9). Returns
  // true when the swap is on. The engine's lines are logged only on success (a retry that is refused is quiet); the
  // last refusal is `why`.
  auto try_switch_on = [swap, pm, log, st](std::string* why) {
    std::vector<std::string> lines;
    const std::string text = swap->SwitchOn(
        soft_swap::kLucia, [&lines](std::string_view t) { lines.emplace_back(t); }, st->pending_key);
    if (!swap->active(soft_swap::kLucia)) {
      *why = text;
      return false;
    }
    for (const std::string& l : lines) log(l);
    st->ticks = 0;  // the first request is the first tick after a successful switch-on
    st->keep_outfit = pm->PlayerOutfit().value_or(0);
    st->keep_handle = PlayerPed();
    st->keep_tries = 0;
    log(st->keep_outfit ? "soft swap keep look: body outfit " + Hex8(st->keep_outfit) + " saved"
                        : std::string("soft swap keep look: the body wears no outfit; its look cannot be put back"));
    return true;
  };
  reg.Add([&] {
    RowSpec s = List(soft, "Character to change", {"Lucia", "Jason"}, 0);
    s.apply = [st](const RowValue& v) {
      std::lock_guard lock(st->mu);
      st->character = v.index;
    };
    s.engaged = [] { return false; };  // a choice, not a change of the game: ResetAll does not count it
    return s;
  }());
  // Change into: the picker. Leonida's model categories without the animals; picking stores the choice only. The
  // menu has no "back after an action", so the page stays open; Chosen shows the pick. Its paths sit under this
  // page, so they never collide with Model Changer's.
  const Path picker = [&] {
    Path p = soft;
    p.push_back("Change into");
    return p;
  }();
  for (size_t c = 0; c < leonida_tables::kModelCategoriesCount; ++c) {
    const leonida_tables::Category& cat = leonida_tables::kModelCategories[c];
    std::vector<size_t> humans;
    for (uint32_t r = 0; r < cat.count && size_t(cat.first) + r < leonida_tables::kModelsCount; ++r)
      if (!IsAnimalModel(leonida_tables::kModels[size_t(cat.first) + r].model)) humans.push_back(size_t(cat.first) + r);
    if (humans.empty()) continue;  // a category left empty is not offered
    Path path = picker;
    path.push_back(std::string(cat.title) + " (" + std::to_string(humans.size()) + ")");
    for (const size_t i : humans) {
      const uint64_t key = leonida_tables::kModels[i].model;
      const std::string name = leonida_tables::kModels[i].label;
      RowSpec s = Row(path, name, ItemKind::Action);
      s.apply = [st, refusal, log, key, name](const RowValue&) {
        {
          std::lock_guard lock(st->mu);
          st->chosen_key = key;
          st->chosen_label = name;
        }
        refusal->Set("");
        log("Soft swap: " + name + " chosen");
      };
      reg.Add(std::move(s));
    }
  }
  {
    RowSpec s = Row(soft, "Chosen", ItemKind::Info);
    s.info = [st] {
      const std::string c = st->Chosen();
      return c.empty() ? std::string(kSoftNoneYet) : c;
    };
    reg.Add(std::move(s));
  }
  {
    // Swap now: refuse (Status says why), switch a swap that is on off, go back to your own character, play as the
    // chosen model and, once the player is it, switch the swap on. Needs the script-task functions (the play-as).
    RowSpec s = Row(soft, "Swap now (then load a save)", ItemKind::Action);
    if (!tasks) {
      reg.Add(Off(std::move(s), no_tasks));
    } else {
      s.apply = [swap, pm, log, st, refusal, turn_off, unavailable = soft_page.unavailable](const RowValue&) {
        auto refuse = [&](std::string_view why) {
          refusal->Set(why);
          log(std::string(soft_swap::kRefusedPrefix) + std::string(why));
        };
        refusal->Set("");
        uint64_t key = 0;
        std::string label;
        size_t character = 0;
        {
          std::lock_guard lock(st->mu);
          key = st->chosen_key;
          label = st->chosen_label;
          character = st->character;
        }
        if (!unavailable.empty()) return refuse(unavailable);
        if (label.empty()) return refuse(kSoftNoneYet);
        if (character != 0) return refuse(kSoftJasonLater);
        if (pm->busy() || IsNull(PlayerPed())) {  // R0
          log(kSoftSwapR0Log);
          refusal->Set(soft_swap::kBusy);
          return;
        }
        // Before a working swap is torn down: what PlayAs would refuse first anyway (a cutscene, a mission, a car, a
        // model the game will not make). Then the old swap stays on.
        if (const std::string why = pm->PlayAsRefusal(key); !why.empty()) return refuse(why);
        if (swap->active(soft_swap::kLucia) || st->pending) {
          const std::string off = turn_off();
          if (off.find("restart the game") != std::string::npos) return refuse(kSoftCannotUndo);
        }
        if (pm->borrowed() && !pm->BackToMe()) return refuse(kSoftCannotGoBack);
        pm->PlayAs(
            key, label,
            [st, refusal, gen = st->gen, key](EntityHandle ped) {
              if (st->gen != gen) return;  // Undo swap (or a reset) came meanwhile: that play-as is not ours any more
              st->pending_key = key;
              refusal->Set("switching on: waiting for the game to build the new body");
              // Not SwitchOn here: the tick does it once the game has built the new body (see SoftPageState).
              st->pending = true;
              st->pending_ped = ped;
              st->pending_left = kSoftSwitchOnTicks;
              st->pending_wait = 0;
              st->pending_reason = "the game did not make you the new character";
            },
            [refusal, log](std::string_view why) {
              refusal->Set(why);
              log(std::string(soft_swap::kRefusedPrefix) + std::string(why));
            });
      };
      reg.Add(std::move(s));
    }
  }
  {
    // Undo swap: never refused. Off (undo and release, keep look cleared), then back to your own character.
    RowSpec s = Row(soft, "Undo swap", ItemKind::Action);
    s.apply = [swap, pm, log, refusal, turn_off](const RowValue&) {
      refusal->Set("");
      turn_off();  // also drops a switch-on still waiting for the game
      if (pm->borrowed()) pm->BackToMe();
    };
    reg.Add(std::move(s));
  }
  reg.Add(Off(Row(soft, "Keep the model's walk & voice", ItemKind::Toggle), kWalkVoice));
  {
    // The save warning (Leonida's step 3 text, with the port's addition): a save made while swapped may keep state.
    RowSpec s = Row(soft, "Tip", ItemKind::Info);
    s.info = [] { return std::string("keep a save from before the swap; load from the pause menu"); };
    reg.Add(std::move(s));
  }
  // Mask checks (read-only): the Character mask research's probes P1, P2 and P3 (docs/character-mask-map.md section 4;
  // src/features/mask_probe.h). They only READ: no memory is written and no native that changes the game is called
  // (the watch reads four state flags). Each row logs lines that start with "mask check:" and is greyed with the
  // reason when its game data was not found. Left out, each for want of a safe way: Lucia's own ped while the player
  // plays a borrowed ped (a script handle is not proven to be the ped's +0x9c handle, so no pointer or look can be
  // taken from it), her persistent-character ped (the perschar natives are not in NativeDB as corroborated), and two
  // watch inputs, IS_CUTSCENE_PLAYING and GET_EQUIPPED_OUTFIT_FOR_PED (NativeDB: "unnamed"). The kit hashes and the item
  // count stand in for the equipped outfit.
  {
    mask_probe::MaskProbe* probe = soft_page.mask ? soft_page.mask : &mask_probe::ProcessProbe();
    const Path mask{"Player Model Menu", "Soft swap (the story keeps working)", "Mask checks (read-only)"};
    {
      RowSpec s = Row(mask, "Dump looks (P1)", ItemKind::Action);
      if (!soft_page.looks_off.empty()) {  // a greyed row has no apply
        reg.Add(Off(std::move(s), soft_page.looks_off));
      } else {
      s.apply = [probe, pm, log](const RowValue&) {
        log("mask check: look dump (read-only). Suggested: run it once as Lucia, then play as Mandy (Player Model Menu > "
            "Model Changer) and run it again; send the lines that start with 'mask check:' from the loader log");
        const EntityHandle me = PlayerPed();  // PLAYER_PED_ID, logged next to the ped's +0x9c handle
        for (const std::string& l : probe->DumpLooks({{"player", 0, probe->PlayerPed(), true, me.lo, me.hi}})) log(l);
        if (pm->borrowed())
          log("mask check: Lucia's own ped: not dumped (no pointer can be taken from a script handle)");
        log("mask check: Lucia's persistent-character ped: not dumped (the perschar natives are not corroborated)");
      };
      reg.Add(std::move(s));
      }
    }
    {
      RowSpec s = Row(mask, "Watch rebuilds (P2)", ItemKind::Toggle);  // off at the start; no config key: not saved
      if (!soft_page.watch_off.empty()) {
        reg.Add(Off(std::move(s), soft_page.watch_off));
      } else {
      s.apply = [probe, log](const RowValue& v) {
        if (v.on) {
          probe->WatchStart();
          log("mask check: watch on (the state is logged on the next tick; then one line per change)");
        } else {
          for (const std::string& l : probe->WatchStop()) log(l);
        }
      };
      s.tick_ms = 250;
      s.tick = [probe, log] {
        mask_probe::Flags f;
        f.dead = Call<bool>(hash::IS_PLAYER_DEAD, PlayerIndex());
        f.arrested = Call<bool>(hash::IS_PED_BEING_ARRESTED, PlayerPed());
        f.loading = Call<bool>(hash::GET_IS_LOADING_SCREEN_ACTIVE);
        f.switching = Call<bool>(hash::IS_PLAYER_SWITCH_IN_PROGRESS);
        const uint64_t now = static_cast<uint64_t>(
            std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch())
                .count());
        for (const std::string& l : probe->WatchPoll(f, now)) log(l);
      };
      s.engaged = [] { return false; };  // it reads only: ResetAll switches it off without counting it as undone
      reg.Add(std::move(s));
      }
    }
    {
      RowSpec s = Row(mask, "Dump model infos (P3)", ItemKind::Action);
      if (!soft_page.infos_off.empty()) {
        reg.Add(Off(std::move(s), soft_page.infos_off));
      } else {
      s.apply = [probe, log](const RowValue&) {
        log("mask check: model info dump (read-only): Lucia, Mandy (cs_mandy) and Jason, 0x300 bytes each");
        for (const std::string& l : probe->DumpModelInfos()) log(l);
      };
      reg.Add(std::move(s));
      }
    }
  }
  {
    RowSpec s = Row(soft, "Status", ItemKind::Info);
    s.info = [swap, refusal, unavailable = soft_page.unavailable] {
      if (std::string r = refusal->Get(); !r.empty()) return r;
      const std::string status = swap->status(soft_swap::kLucia);
      if (!status.empty()) return status;
      return unavailable.empty() ? std::string("off") : unavailable;
    };
    // The swap's main tick (see above), every tick, as Leonida's: re-asserts the swap and does keep look, the model
    // request and the watch line while the swap is on, and nothing otherwise.
    s.always_ticks = true;
    s.tick_ms = 0;
    s.tick = [swap, pm, log, st, refusal, try_switch_on] {
      if (st->pending) {
        // The switch-on waits until the player is the new ped and the engine accepts the body (a stale info pointer
        // gives its R3 "change model first" or R5 refusal, which the retry rides out). It tries every 5 ticks.
        if (st->pending_left > 0) --st->pending_left;
        if (PlayerPed() == st->pending_ped && st->pending_wait == 0) {
          std::string why;
          if (try_switch_on(&why)) {
            st->pending = false;
            refusal->Set("");
            return;
          }
          st->pending_reason = why;
          st->pending_wait = 5;
        } else if (st->pending_wait > 0) {
          --st->pending_wait;
        }
        if (st->pending_left == 0) {
          st->pending = false;
          const std::string msg = "could not switch on: " + st->pending_reason;
          refusal->Set(msg);
          log(std::string(soft_swap::kRefusedPrefix) + msg);
        }
        return;
      }
      if (!swap->active(soft_swap::kLucia)) return;
      swap->Tick(log);
      // Keep look (main tick step 5), every tick, cheap checks first: a new player ped built from the body gets the
      // body's own outfit back, once per ped.
      if (st->keep_outfit != 0) {
        const EntityHandle ped = PlayerPed();
        if (!IsNull(ped) && ped != st->keep_handle &&
            swap->PlayerIsBody(soft_swap::kLucia) == std::optional<bool>(true)) {
          if (pm->PlayerOutfit() == std::optional<uint32_t>(st->keep_outfit)) {
            st->keep_handle = ped;
          } else if (pm->KeepLook(st->keep_outfit)) {
            log("soft swap keep look: new body ped, putting its own outfit back (" + Hex8(st->keep_outfit) + ")");
            st->keep_handle = ped;
            st->keep_tries = 0;
          } else if (++st->keep_tries >= 600) {
            log("soft swap keep look: could not put the body's outfit back");
            st->keep_handle = ped;
            st->keep_tries = 0;
          }
        }
      }
      // Main tick step 4: every 150 ticks keep the body model requested and log what the game built.
      if (st->ticks++ % 150 != 0) return;
      if (const auto key = swap->body_key(soft_swap::kLucia)) Call<void>(hash::REQUEST_MODEL, *key, false);
      if (const std::string w = swap->Watch(soft_swap::kLucia); !w.empty()) log(w);
    };
    // ResetAll (before an unload): a swap that is on is switched off, with its release, as the old toggle's off was.
    s.reset = [swap, st, turn_off] {
      ++st->gen;
      if (st->pending) {
        st->pending = false;  // an unload while waiting: nothing was written yet
        return false;
      }
      if (!swap->active(soft_swap::kLucia)) return false;
      turn_off();
      return true;
    };
    reg.Add(std::move(s));
  }
}

}  // namespace leonida::features
