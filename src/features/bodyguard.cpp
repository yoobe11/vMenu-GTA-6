// SPDX-License-Identifier: GPL-3.0-or-later
// Task 8f2: the Bodyguard Menu. Labels and order from the v0.6 menu (Task 2's menu tree); ranges,
// defaults and list options from the menu's own records and option arrays in the v0.6 menu image;
// config keys from CONFIG.md (docs/leonida-features.md Part C). The guards follow Worldsmith (worldsmith
// by worldsmithh, GPL-3.0-or-later; people.rs bodyguards / guard / combat_tick / attack, world.rs
// kill_near); see bodyguard.h. Task 6 (NativeDB rows): Scenario calls a trusted NativeDB native with Leonida's call
// arguments (docs/leonida-features.md Part F, Part G) over Leonida's scenario table (animation_table.h). Rows whose
// native is neither named in Worldsmith's source nor a trusted NativeDB entry are registered unavailable, with the
// reason.
#include "bodyguard.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <iterator>
#include <memory>
#include <optional>
#include <string>
#include <utility>

#include "hashes.h"
#include "invoke.h"
#include "joaat.h"
#include "animation_table.h"
#include "leonida_tables/models.h"
#include "model_pages.h"
#include "native_queue.h"
#include "rows.h"
#include "spawn.h"
#include "teleport.h"

namespace leonida::features {

namespace {

bool Exists(EntityHandle h) { return !IsNull(h) && Call<bool>(hash::DOES_ENTITY_EXIST, h); }

// people.rs:348 alive: exists and not dead or dying (IS_PED_DEAD_OR_DYING (ped, 1), Worldsmith's 3 slots).
bool Alive(EntityHandle h) { return Exists(h) && !Call<bool>(hash::IS_PED_DEAD_OR_DYING, h, 1); }

// people.rs:277-312 guard(), its named calls only, in Worldsmith's order (line numbers in brackets).
void GuardSetup(EntityHandle ped, EntityHandle /*me*/) {
  Call(hash::SET_ENTITY_AS_MISSION_ENTITY, ped, 1, 1);                       // [283]
  Call(hash::SET_PED_COMBAT_INFO, ped, Joaat("aggressive"));                 // [288]
  Call(hash::SET_PED_RELATIONSHIP_GROUP_HASH, ped, Joaat("rel_player_ally"));  // [292]
  Call(hash::SET_PED_COMBAT_ATTRIBUTES, ped, 7, 1);                          // [294] (BISECT bit 1 is on)
  Call(hash::SET_PED_COMBAT_ATTRIBUTES, ped, 8, 0);                          // [295]
  Call(hash::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS, ped, 0);                  // [297]
  for (const char* enemy : {"rel_player_enemy", "hates_player"}) {           // [308-311]
    Call(hash::SET_RELATIONSHIP_BETWEEN_GROUPS, hash::kRelHate, Joaat("rel_player_ally"), Joaat(enemy));
    Call(hash::SET_RELATIONSHIP_BETWEEN_GROUPS, hash::kRelHate, Joaat(enemy), Joaat("rel_player_ally"));
  }
}

}  // namespace

GuardSpot GuardSpotAt(Vector3 p, int i) {
  const float a = float(i) * 2.399963f;
  const float r = 3.0f + std::sqrt(float(i));
  return {p.x + r * std::cos(a), p.y + r * std::sin(a), a * 180.0f / 3.14159265358979f + 90.0f};
}

Bodyguards::Bodyguards(ScriptTasks& tasks, ObjectSpooner& spooner, NotifyFn notify)
    : tasks_(tasks), spooner_(spooner), notify_(std::move(notify)) {}

void Bodyguards::Say(std::string_view text) const {
  if (notify_) notify_(text);
}

std::vector<EntityHandle> Bodyguards::List() const {
  std::vector<EntityHandle> out;
  for (const SpawnedEntity& e : spooner_.entries())
    if (e.kind == SpawnKind::Bodyguard) out.push_back(e.handle);
  return out;
}

bool Bodyguards::spawning() const { return chain_ && chain_gen_ == gen_ && spooner_.busy(); }

void Bodyguards::Spawn(int count) {
  if (spooner_.busy()) {  // refused before anything is dismissed
    Say(kPedStillSpawning);
    return;
  }
  const EntityHandle me = PlayerPed();
  if (IsNull(me)) return;
  // people.rs:448-450: guards already there are dismissed first (Worldsmith's dismiss deletes them; its
  // unnamed calls before the delete are not made). Exactly these guards: a new one is never taken.
  if (const std::vector<EntityHandle> old = List(); !old.empty()) {
    target_.reset();  // dismiss: combat_end
    spooner_.DeleteEntities(old);
  }
  const Vector3 p = Call<Vector3>(kGetEntityCoords, me, 0);
  SpawnOne(p, 0, std::clamp(count, 1, kMaxGuards), gen_, model_);
}

void Bodyguards::PickModel(uint64_t key, std::string name) {
  model_ = key;
  Say("bodyguards: next guards are " + name);
}

void Bodyguards::SpawnOne(Vector3 p, int i, int n, uint64_t gen, uint64_t model) {
  const GuardSpot s = GuardSpotAt(p, i);
  // people.rs:466: ground z from 3 m above the player, 1 m above the hit; the player's z without one.
  const std::optional<float> ground = GroundZ(s.x, s.y, p.z + 3.0f);
  const float z = ground ? *ground + 1.0f : p.z;
  const PedSpawnResult r = spooner_.SpawnPed(
      model, SpawnKind::Bodyguard, {s.x, s.y, z}, s.heading, &GuardSetup,
      [this, p, i, n, gen, model](EntityHandle ped) {
        if (gen != gen_) return;
        chain_ = false;
        if (IsNull(ped)) return;  // the spooner said why; the rest of the chain is not made
        if (invincible_ && Exists(ped)) {
          Call(hash::SET_ENTITY_INVINCIBLE, ped, true);
          invincible_engaged_ = true;
        }
        if (i + 1 < n) {
          SpawnOne(p, i + 1, n, gen, model);
          return;
        }
        Say("bodyguards: " + std::to_string(n) + " made");
      });
  if (r == PedSpawnResult::Started) {
    chain_ = true;
    chain_gen_ = gen;
  }
}

void Bodyguards::DeleteAll() {
  if (List().empty()) {
    Say(kNoGuards);
    return;
  }
  spooner_.DeleteKind(SpawnKind::Bodyguard);
}

void Bodyguards::KillAll() {
  if (List().empty()) {
    Say(kNoGuards);
    return;
  }
  int n = 0;
  for (const EntityHandle g : List()) {
    if (!Alive(g)) continue;
    Call(hash::SET_ENTITY_HEALTH, g, 0, 0, 0, 1, 1);  // world.rs:47 kill_near
    ++n;
  }
  Say("bodyguards: " + std::to_string(n) + " killed");
}

void Bodyguards::SetInvincible(bool on) {
  invincible_ = on;
  bool touched = false;
  for (const EntityHandle g : List()) {
    if (!Exists(g)) continue;
    Call(hash::SET_ENTITY_INVINCIBLE, g, on);
    touched = true;
  }
  invincible_engaged_ = on && touched;
}

bool Bodyguards::invincible_engaged() const {
  // Only while a guard it changed may still be there: with none left, switching it off changes nothing.
  return invincible_engaged_ && !List().empty();
}

void Bodyguards::SetAttack(bool on) {
  attack_ = on;
  if (!on) {
    target_.reset();
    attack_engaged_ = false;
  }
}

void Bodyguards::AttackTick() {
  if (!attack_) return;
  if (List().empty()) {  // people.rs:966-969: no guards, no target
    target_.reset();
    return;
  }
  if (attack_queued_ && attack_tasks_gen_ == tasks_.Generation()) return;  // the last check has not run yet
  attack_queued_ = true;
  attack_tasks_gen_ = tasks_.Generation();
  const uint64_t gen = gen_;
  tasks_.OnOwner(
      task_hash::PED_TASK,
      [this, gen] {
        if (gen != gen_) return;
        attack_queued_ = false;
        if (attack_) Combat();
      },
      [this, gen] {
        if (gen == gen_) attack_queued_ = false;
      });
}

void Bodyguards::Combat() {
  const EntityHandle me = PlayerPed();
  if (IsNull(me)) return;
  const std::vector<EntityHandle> guards = List();
  // people.rs:349-352: the guards alive and on foot.
  std::vector<EntityHandle> ready;
  for (const EntityHandle g : guards)
    if (Alive(g) && Call<EntityHandle>(hash::GET_VEHICLE_PED_IS_USING, g, 0).lo == 0) ready.push_back(g);
  // people.rs:367-375: what the player aims at (free aim, then lock-on), else the melee target; a ped
  // that is not the player or a guard, alive, and that the player shoots at or has hurt.
  const uint64_t pid = PlayerIndex();
  auto aimed = [pid](uint64_t native) -> std::optional<EntityHandle> {
    uint64_t buf[2] = {0, 0};
    if (Call<bool>(native, pid, buf) && buf[0] != 0) return EntityHandle{buf[0], buf[1]};
    return std::nullopt;
  };
  std::optional<EntityHandle> t = aimed(hash::GET_ENTITY_PLAYER_IS_FREE_AIMING_AT);
  if (!t) t = aimed(hash::GET_PLAYER_TARGET_ENTITY);
  if (!t) t = Call<EntityHandle>(hash::GET_MELEE_TARGET_FOR_PED, me);
  if (t && !(t->lo != 0 && *t != me && std::find(guards.begin(), guards.end(), *t) == guards.end() &&
             Call<bool>(hash::IS_ENTITY_A_PED, *t) && Alive(*t)))
    t.reset();
  if (t && !(Call<bool>(hash::IS_PED_SHOOTING, me) || Call<bool>(hash::HAS_ENTITY_BEEN_DAMAGED_BY_ENTITY, *t, me, 1, 1)))
    t.reset();
  // people.rs:376-388: forget a dead target; send the ready guards at a new one.
  if (target_ && !Alive(*target_)) target_.reset();
  if (!t || (target_ && *target_ == *t)) return;
  for (const EntityHandle g : ready) {  // people.rs:497-501 attack (its status read is only logged; not ported)
    Call(hash::REGISTER_TARGET, g, *t, 1);
    Call(hash::TASK_COMBAT_PED, g, *t, 0, 0, hash::kCombatTimeAny, 0);
  }
  target_ = *t;
  attack_engaged_ = true;
  Say("bodyguards: " + std::to_string(ready.size()) + " sent at the player's target");
}

void Bodyguards::Abandon() {
  ++gen_;
  chain_ = false;
  attack_queued_ = false;
  target_.reset();
}

Bodyguards& Guards() {
  static Bodyguards g(Tasks(), Spooner(), [](std::string_view text) { NativeLog(text); });
  return g;
}

// ---- the menu ----

namespace {

using namespace rows;

const char* const kNoNative = "no native for it is identified on this build (Leonida's PS5 handlers are not mapped to hashes)";
const char* const kTodoMap =
    "Leonida does it without a native call the extraction could find (memory write or detour hook, Part C TODO-map)";
const char* const kTextEntry = "needs on-screen text entry (not ported yet)";
const char* const kDynamic =
    "Leonida builds this page at run time from its own tables, which are not extracted; its natives are not "
    "identified on this build";
const char* const kPool =
    "needs the nearby-ped search over the game's entity pools, which Worldsmith reads at fixed offsets (not ported)";
const char* const kFollow =
    "Worldsmith makes guards follow by joining them to the player's group with 0xC753288C9B024633 and "
    "0x4E6F915D5756A313, which the NativeDB leaves unnamed (people.rs guard; its third hash, 0x4C0DB9B8D1D0BDBF, is "
    "SET_PED_CAN_TELEPORT_TO_GROUP_LEADER, which alone makes nobody follow); Leonida's follow calls (ps5:0x6d48d00 "
    "argc 11 at menu 0xf13e, ps5:0x6d3c070 argc 14 at menu 0x2f9c5) take arguments the extraction could not source";
const char* const kWeapon =
    "Leonida arms guards by writing the gun into one of the game's weapon-collection records in memory (menu 0x6b345) "
    "and then giving that collection with ps5:0x6d7a0b0 argc 4 (ped, 0x8171d92, joaat(\"loadout\")); the memory "
    "write is not ported and that handler's NativeDB name (_GIVE_WEAPON_COLLECTION_TO_PED) is confidence guide, not "
    "trusted";
// Task 6: Leonida's animation player. Every clip (Quick pages, Paired, typed, All animations) goes through
// ps5:0x6d3e140 argc 3 (the target ped and a pointer to a 0x98-byte parameter block; Leonida calls at menu 0x1e682,
// 0x1e6cc, 0x6b02f, 0x8f134), which does TASK_PLAY_ANIM's job; TASK_PLAY_ANIM has no NativeDB entry at any confidence.
const char* const kPlayAnim =
    "Leonida plays clips with ps5:0x6d3e140 (argc 3: the target ped and a 0x98-byte parameter block), TASK_PLAY_ANIM's "
    "job; TASK_PLAY_ANIM has no NativeDB entry at any confidence, so no clip is played on PC";
const char* const kStopAnim =
    "Leonida's stop (menu 0x6ba65) stops only the clips its animation player started (its play-target list, var "
    "0x151bd0), which is not ported; its stop call, ps5:0x6d1db30 argc 4 (ped, 0, 0), fits three trusted natives "
    "(CLEAR_PED_TASKS, CLEAR_PED_TASKS_IMMEDIATELY, STOP_ANIM_PLAYBACK; all argc 4) and nothing sourced picks one";
const char* const kFaceClip =
    "Leonida streams the face dict through its anim-dict helper (menu 0x71805: ps5:0x6cd1830, 0x6cd12e0, 0x6cd1940, "
    "0x6cd0d30, each argc 2 through wrapper menu 0x5d01a) before ps5:0x6c3b2f0 argc 4 (menu 0x1e88e: ped, clip, dict, "
    "PLAY_FACIAL_ANIM's shape); the NativeDB's anim-dict natives (REQUEST_ANIM_DICT, HAS_ANIM_DICT_LOADED, "
    "DOES_ANIM_DICT_EXIST, REMOVE_ANIM_DICT) are argc 1, so the streaming step is not proven; not ported";
const char* const kStopScenario =
    "Leonida's stop is ps5:0x6d293e0 argc 7 (menu 0x95d4d: player ped, 0, 0, 1, 1, 0), a handler not mapped to a "
    "hash; no trusted argc-7 NativeDB entry is a stop or clear-task native. On PC, Cross on Scenario again stops a "
    "scenario the port started";
const char* const kPain =
    "Leonida says it with ps5:0x6adeeb0 argc 5 (menu 0x95eea: player ped, Pain sound type, 0, 0); its NativeDB "
    "name, PLAY_PAIN (0xFC75A31343651E99), is confidence guide-order-conflict with argc 6: not trusted, not "
    "Leonida's argc";
const char* const kWalkStyle =
    "Leonida sets it with ps5:0x6c516e0 argc 7 (menu 0x12353: ped, the style's mood hash, 0, 0, -1, 4); the only "
    "NativeDB entry of that shape, _PED_EMOTIONAL_PRESET_LOCO_MOTION (0xB74A8687554FAF25; ped, presetName, "
    "targetPed, duration, flag; argc 7), is confidence guide, not trusted";
const char* const kOutfit =
    "dressing a guard needs the model's outfit list, which Worldsmith reads at fixed addresses (outfit.rs); not "
    "ported";
const char* const kConvoy =
    "Worldsmith's convoy (people.rs escort) picks the guards' cars from the game's vehicle pool at fixed offsets "
    "(not ported)";
const char* const kOtherModels =
    "Leonida's attacker models (Cartel, Armored SWAT, Security) come from its own model table (not extracted); "
    "Worldsmith's enemies copy a nearby ped's model (entity pool) and use setup hashes its source does not name "
    "(people.rs hostile)";
const char* const kAnimals =
    "Leonida's pet and attack-dog code is not mapped on PC, and Worldsmith's source names no animal (Leonida's animal "
    "models are on Pick model and Object Spooner > Peds & animals)";
const char* const kNothingHere =
    "nothing on this page spawns on PC yet; Object Spooner > Remove Entities deletes what the menu spawned";

// A disabled info row with Leonida's static text.
RowSpec Note(Path path, std::string label, std::string text, std::string why) {
  RowSpec s = Off(Row(std::move(path), std::move(label), ItemKind::Info), std::move(why));
  s.info = [text = std::move(text)] { return text; };
  return s;
}

}  // namespace

void AddBodyguardMenu(FeatureRegistry& reg, Bodyguards* g_in) {
  Bodyguards* g = g_in ? g_in : &Guards();
  const bool tasks = ScriptTasksAvailable();
  const std::string no_tasks(kNoScriptTask);
  auto count = std::make_shared<int>(2);  // Count: var 0x119294 = 2
  const Path root{"Bodyguard Menu"};
  const Path anim{"Bodyguard Menu", "Animations (play on bodyguards)"};
  const Path face{"Bodyguard Menu", "Animations (play on bodyguards)", "Face, scenarios, voice"};
  const Path convoy{"Bodyguard Menu", "Vehicle convoy"};
  const Path other{"Bodyguard Menu", "Other peds"};
  const Path attackers{"Bodyguard Menu", "Other peds", "Spawn and attackers"};
  const Path player{"Bodyguard Menu", "Player actions"};

  // Guards exist only through script tasks: without them every guard row is greyed.
  auto Action = [&](const Path& path, std::string label, std::function<void()> fn) {
    RowSpec s = Row(path, std::move(label), ItemKind::Action);
    if (!tasks) return Off(std::move(s), no_tasks);
    s.apply = [fn = std::move(fn)](const RowValue&) { fn(); };
    return s;
  };

  // ---- Bodyguard Menu ----
  reg.Add(Action(root, "Spawn bodyguard(s)", [g, count] { g->Spawn(*count); }));
  reg.Add(Action(root, "Delete all bodyguards", [g] { g->DeleteAll(); }));
  reg.Add(Action(root, "Kill all bodyguards", [g] { g->KillAll(); }));
  reg.Add(Off(Row(root, "Stop animation", ItemKind::Action), kStopAnim));
  reg.Add(Off(Row(root, "Give weapon to guards", ItemKind::Action), kWeapon));
  reg.Add(Off(Row(root, "Revive dead ped next to me", ItemKind::Action),
              std::string(kPool) +
                  "; Leonida's revive calls (menu 0x2d12f-0x2d240: ps5:0x6c406b0, 0x6b5e690, 0x6d293e0) take the dead "
                  "ped that search finds, so their arguments are not sourced, and their handlers are not mapped to "
                  "hashes"));
  {
    RowSpec s = Row(root, "Invincible", ItemKind::Toggle, "bodyguardInvincible");
    s.init.on = true;  // var 0x119298 = 1: guards are made invincible (nothing happens before one is made)
    if (tasks) {
      s.apply = [g](const RowValue& v) { g->SetInvincible(v.on); };
      s.engaged = [g] { return g->invincible_engaged(); };
      reg.Add(std::move(s));
    } else {
      reg.Add(Off(std::move(s), no_tasks));
    }
  }
  {
    RowSpec s = Row(root, "Follow me", ItemKind::Toggle, "bodyguardFollowMe");
    s.init.on = true;  // var 0x11929c = 1
    reg.Add(Off(std::move(s), kFollow));
  }
  {
    RowSpec s = Row(root, "Attack my target", ItemKind::Toggle, "bodyguardAttackMyTarget");
    s.init.on = true;  // var 0x1192dc = 1: on from the start, so it ticks; with no guards the tick does nothing
    if (tasks) {
      s.apply = [g](const RowValue& v) { g->SetAttack(v.on); };
      s.tick = [g] { g->AttackTick(); };
      s.tick_ms = kGuardTickMs;
      s.engaged = [g] { return g->attack_engaged(); };
      reg.Add(std::move(s));
    } else {
      reg.Add(Off(std::move(s), no_tasks));
    }
  }
  reg.Add(Off(Row(root, "Hold fire until I shoot", ItemKind::Toggle), kNoNative));
  reg.Add(Off(Slider(root, "Max chase distance (m)", 0, 150, 10, 60), kTodoMap));
  {
    // Task 4 (Leonida's tables): Pick model (Model Changer list) is a submenu to Leonida's page 0x11 (page 0x42
    // row 12), the Model Changer list (model_pages.h): its Favorites row (greyed: the list is not ported), then the
    // 17 model categories, each listing its models, 1,664 rows.
    // What Leonida does with a row: action 0x10 with the model index; with page 0x42 (Bodyguard Menu) on the menu
    // stack (var 0x18a2d0, depth 0x18a2c4; menu 0xac028-0xac05f) it calls menu 0x6adcf, which copies the row's
    // label into var 0x1192a0 (default "Any (pick below)"), sets var 0x1192c8 = the index and the guard-model mode
    // var 0x1192cc = 6 (menu 0x6ae41-0x6ae47) and shows message 3 (menu 0x5c645); nothing is spawned. Spawn
    // bodyguard(s) (menu 0x2e15b) calls the guard spawn menu 0x6a033: with mode 6 it takes the key at menu 0xea750
    // + 12 * var 0x1192c8 (menu 0x6a0ff-0x6a11a) into var 0x151978 (menu 0x6a11e); modes 1..5 take a key from the
    // menu table 0xfbae0 instead (mode 1 is the start value, key 0x4c526f3bba2d8444; that table is not extracted).
    // The key then goes where the spooner's ped key goes (Peds & animals, spooner.cpp): ps5:0x6cd1e10 (key, 0),
    // argc 2, made directly at menu 0x6a18a (the spooner makes the same call inside its helper menu 0x65d1c, menu
    // 0x65d54); the same game functions 0x2ec0430 / 0x1d07e80 (menu 0x6a1a7, 0x6a1e6; spooner 0x6593f, 0x65982),
    // ps5:0x6badd30 argc 2 (menu 0x2e21d; spooner 0x659c9) and ps5:0x6cd0cd0 through wrapper menu 0x5d01a (menu
    // 0x2e237; spooner 0x65924), and var 0x151978 into the same ped-make helpers menu 0x5d082 / 0x5d11c / 0x5ce1b
    // (menu 0x2e2e0, 0x2e382, 0x2e396; spooner 0x65dc8, 0x65df2, 0x65e13). Tied by that data flow in the menu code
    // (var 0x1192c8 -> var 0x151978 -> the calls), read by hand.
    // PARTIAL PORT (controller ruling R12: the port's spooner spawn for the same path): a row is
    // Bodyguards::PickModel, and Spawn bodyguard(s) makes its guards with that key through the same
    // ObjectSpooner::SpawnPed the Peds & animals rows use (IS_MODEL_VALID / IS_MODEL_A_PED, CREATE_PED script task,
    // one at a time, journaled), then Worldsmith's guard setup as before. With no pick the guards stay Worldsmith's
    // soldier, not Leonida's mode-1 key. The pick is kept in memory only (Leonida keeps it until the menu reloads; no
    // config key) and is not shown on the Bodyguard Menu. No native is added.
    const Path pick{"Bodyguard Menu", "Pick model (Model Changer list)"};
    reg.Add(Off(Row(pick, "Favorites", ItemKind::Action), std::string(kModelFavorites)));
    ForEachModelRow(pick, [&](const Path& path, size_t i) {
      const uint64_t key = leonida_tables::kModels[i].model;
      const std::string name = leonida_tables::kModels[i].label;
      reg.Add(Action(path, name, [g, key, name] { g->PickModel(key, name); }));
    });
  }
  reg.Add(Off(Row(root, "Type model name", ItemKind::Action), kTextEntry));
  {
    // A setting of Spawn bodyguard(s): how many guards a press makes.
    RowSpec s = Slider(root, "Count", 1, kMaxGuards, 1, 2, "bodyguardCount");
    s.apply = [count](const RowValue& v) { *count = int(v.value); };
    reg.Add(std::move(s));
  }
  reg.Add(Off(List(root, "Weapon",
                   {"None", "Girardi ES9", "AdB PD-90", "Fortune & Son Moreland 850", "Duke 556", "Kozlov KZ-59",
                    "AdB M350"},
                   4, "bodyguardWeapon"),
              std::string("a setting of Give weapon to guards; ") + kWeapon));
  reg.Add(Off(Row(root, "Type weapon name for guards", ItemKind::Action), std::string(kTextEntry) + "; " + kWeapon));
  reg.Add(Off(List(root, "Formation",
                   {"Loose", "Line behind", "Single file", "V / wedge", "Circle around me", "Side by side"}, 0,
                   "bodyguardFormation"),
              std::string("places the guards around the player as they follow; ") + kFollow));
  reg.Add(Off(Slider(root, "Spacing (m)", 1, 8, 1, 2, "bodyguardSpacing"), kTodoMap));

  // ---- Animations (play on bodyguards) ----
  // Play on .. Sync are settings of Leonida's animation player (kPlayAnim). Play on's "Me" (0) is the one value that
  // targets the player; the player is also the only target of Leonida's face clips and scenarios.
  const std::string player_setting = std::string("a setting of Leonida's animation player; ") + kPlayAnim;
  reg.Add(Off(List(anim, "Play on",
                   {"Me", "Nearest ped", "All nearby peds on foot", "My bodyguards", "My clones",
                    "Spooner ped (selected)", "All Spooner peds"},
                   0),
              player_setting));
  reg.Add(Off(Slider(anim, "Radius (m)", 5, 100, 5, 15), player_setting));
  reg.Add(Off(Row(anim, "Type animation (dict clip)", ItemKind::Action), std::string(kTextEntry) + "; " + kPlayAnim));
  reg.Add(Off(Row(anim, "Type facial animation (dict clip)", ItemKind::Action),
              std::string(kTextEntry) + "; " + kFaceClip));
  reg.Add(Off(Row(anim, "Loop", ItemKind::Toggle), player_setting));
  reg.Add(Off(List(anim, "Blend (smooth loop)", {"Off", "Smooth", "Very smooth"}, 0), player_setting));
  reg.Add(Off(Row(anim, "Stop animation", ItemKind::Action), kStopAnim));
  reg.Add(Off(Row(anim, "Playing now", ItemKind::Action),
              std::string("lists the peds Leonida's animation player is playing on (var 0x151bd0); ") + kPlayAnim));
  reg.Add(Off(List(anim, "Walk style (mood)",
                   {"Off", "Angry", "Agitated", "Furious", "Cautious", "Excited", "Nervous", "Relaxed", "Anxious",
                    "Scared", "Panic", "Curious", "Brave", "Combat", "WTF", "Shocked (Lucia)", "Sexy (Lucia)"},
                   0),
              kWalkStyle));
  reg.Add(Off(List(anim, "Sync with partner (?)", {"Off", "Me", "Nearest ped", "A bodyguard", "Spooner ped (selected)"},
                   0),
              player_setting));
  reg.Add(Off(Row(anim, "Paired (ready)", ItemKind::Action),
              std::string("Leonida's paired table (animation_table.h, menu 0xbd4a0) picks a dict by reading the "
                          "player's game object (menu 0x7186b) and plays it through its animation player; ") +
                  kPlayAnim));
  // Face, scenarios, voice
  reg.Add(Off(List(face, "Face dict",
                   {"Lucia mood (26)", "Jason mood (29)", "Lucia layer (35)", "Lucia 1-shot (13)",
                    "Jason 1-shot (12)"},
                   0, "faceScenariosVoiceFaceDict"),
              std::string("a setting of Play face clip; ") + kFaceClip));
  reg.Add(Off(Slider(face, "Face clip #", 1, 35, 1, 1, "faceScenariosVoiceFaceClip"),
              std::string("a setting of Play face clip; ") + kFaceClip));
  reg.Add(Off(Row(face, "Play face clip", ItemKind::Action), kFaceClip));
  reg.Add(Off(Row(face, "Stop face clip", ItemKind::Action),
              std::string("Leonida runs its animation stop when its face-clip flag (var 0x182d08) is set; ") +
                  kStopAnim));
  {
    // Task 6 (NativeDB, Leonida's call arguments): Scenario. menu.elf t = 0x503003a0004: Cross plays the picked
    // scenario. Leonida call at menu 0x95cf1 (case 3 of the action helper menu 0x959e2, medium helper link; the same
    // call shape is at menu 0x1d817 for its keyboard path): ps5:0x6d42870 argc 8. In calls.tsv slot numbers:
    // a0/a1 = the player ped; a2 = entry (var 0x184254, the row's list index) of the scenario table at menu 0x102220
    // (animation_table.h kScenarios); a3..a6 = the constant block at menu 0xd3d80: a3 = -1, a4 = 1, a5 = 0,
    // a6 = 0xbf800000 (-1.0f); a7 = 0 (all "Leonida call at menu 0x95cf1", medium helper). That is
    // TASK_START_SCENARIO_IN_PLACE_HASH (0xEDD6EAB0ADB4ABC9; ped, scenarioHash, duration, playEnterAnim,
    // conditionalHash, heading, arg6; NativeDB corroborated, argc 8), called on the player on the script thread like
    // Auto-drive's task. Same-shape sibling: none; TASK_START_SCENARIO_AT_POSITION (0xCB50C32EB2E09E03) is argc 12.
    // Not ported (Leonida does these and the port does not): case 3's pre-checks (the player ped through its ped
    // helper menu 0x9adad, which checks the game object with helpers menu 0x5bae8 / 0x5c049; menu 0x61d96, which
    // reads a game structure (PS5 0xdc27100) and goes on only while its count + 0x190 is below its limit, a capacity
    // check; var 0x182d10, set by another feature at menu 0x99414, must be 0); its Stop scenario (case 4, menu
    // 0x95d13: only with its flag var 0x182d0c set, ps5:0x6d293e0 argc 7 (ped, 0, 0, 1, 1, 0), no trusted native);
    // and its reset (menu 0x3eb39-0x3eb83: only with var 0x182d0c set, ps5:0x6cc7e20 argc 3 (ped, 0), an
    // is-in-scenario check, then case 4 if it holds).
    // The port's exit instead (a port behaviour, not Leonida's; controller ruling, Task 6 fix 1; final review I1):
    // in place of Leonida's var 0x182d0c the port remembers the player ped handle it sent the start to, and only
    // when the start was not refused (TryCall). Cross on Scenario while that same ped is the player (PLAYER_PED_ID
    // equals the handle) sends Worldsmith's player-task clear CLEAR_PED_TASKS (ped, 1, 0) (car.rs:115, the shape
    // and constant of Auto-drive's off, vehicle.cpp) instead of a start, and forgets the handle; with any other
    // player ped (respawned, or another model through Player Model) the stale handle is dropped and the picked
    // scenario starts on the current ped. Reset / unload send that clear only while the player is the ped the start
    // went to, and always forget the handle. The port has no is-in-scenario check (controller ruling: the trusted
    // argc-3 IS_PED_USING_ANY_SCENARIO and IS_PED_ACTIVE_IN_SCENARIO cannot be told apart by argc): while the same
    // ped handle is the player, the clear is sent even if the player already left the scenario. A null or refused
    // PLAYER_PED_ID sends nothing (Cross keeps the handle; reset forgets it).
    auto started = std::make_shared<std::optional<EntityHandle>>();
    RowSpec s = CrossAction(List(face, "Scenario",
                                 {"Smoke", "Arms crossed", "Wait", "Phone", "Stand", "Sit ground", "Sit + phone",
                                  "Lean + phone", "Lean wall", "Sit ground 2", "Lean wall 2"},
                                 0));
    s.apply = [started](const RowValue& v) {
      if (v.index >= std::size(animation_table::kScenarios)) return;
      const EntityHandle ped = PlayerPed();  // a refused PLAYER_PED_ID reads as null: nothing is sent
      if (IsNull(ped)) return;
      if (*started == ped) {
        Call(hash::CLEAR_PED_TASKS, ped, 1, 0);
        started->reset();
        return;
      }
      started->reset();  // a start on another ped (or none): not the player now
      if (TryCall<uint64_t>(hash::TASK_START_SCENARIO_IN_PLACE_HASH, ped, animation_table::kScenarios[v.index].hash,
                            -1, true, uint32_t{0}, -1.0f, false))
        *started = ped;
    };
    s.reset = [started] {
      if (!*started) return false;
      const EntityHandle was = **started;
      started->reset();
      const EntityHandle ped = PlayerPed();
      if (IsNull(ped) || ped != was) return false;
      Call(hash::CLEAR_PED_TASKS, ped, 1, 0);
      return true;
    };
    reg.Add(std::move(s));
  }
  reg.Add(Off(Row(face, "Stop scenario", ItemKind::Action), kStopScenario));
  reg.Add(Off(Slider(face, "Pain sound type", 0, 13, 1, 6, "faceScenariosVoicePainSoundType"),
              std::string("a setting of Say ouch; ") + kPain));
  reg.Add(Off(Row(face, "Say ouch", ItemKind::Action), kPain));
  // Quick pages: Leonida's quick-animation table (animation_table.h, menu 0xbda30), clip 0 of each record's dict.
  for (const char* p : animation_table::kQuickPages)
    reg.Add(Off(Row(anim, p, ItemKind::Action),
                std::string("plays Leonida's quick-animation table (animation_table.h) through its animation "
                            "player; ") +
                    kPlayAnim));
  // All animations: Leonida's data.bin table ("LDT1"), not in the menu image and not extracted.
  for (const char* p : {"Facial (182)", "Dances (1362)", "Workout (288)", "Phone &amp; selfies (2018)",
                        "Smoking &amp; drinking (4393)", "Gestures &amp; reactions (7972)", "Animals (4276)",
                        "Vehicles (12065)", "Combat (9311)", "Sitting &amp; lying (5127)", "Movement (6925)",
                        "Ambient &amp; scenarios (3319)", "Cutscenes &amp; missions (7220)", "Other (5661)"})
    reg.Add(Off(Row(anim, p, ItemKind::Action),
                std::string("Leonida builds this page from its data.bin animation table, which is not in the menu "
                            "image and not extracted; ") +
                    kPlayAnim));

  // ---- Outfits and consumables ----
  reg.Add(Off(Row(root, "Outfit Changer (dress guards)", ItemKind::Action), std::string(kDynamic) + "; " + kOutfit));
  reg.Add(Off(Slider(root, "Guard to dress (0 = all)", 0, 8, 1, 0), kOutfit));
  reg.Add(Off(Row(root, "Consumables (guards use them)", ItemKind::Action),
              "Leonida builds this page at run time from its item table (not extracted); no item native is named in "
              "Worldsmith's source"));
  reg.Add(Off(Slider(root, "Guard to use them (0 = all)", 0, 8, 1, 0),
              "a setting for Consumables (guards use them), which is not available on PC yet"));
  reg.Add(Off(Row(root, "Outfits per bodyguard", ItemKind::Action), std::string(kDynamic) + "; " + kOutfit));

  // ---- Vehicle convoy ----
  reg.Add(Off(Row(convoy, "Convoy (guards drive behind me)", ItemKind::Toggle), kConvoy));
  reg.Add(Note(convoy, "Convoy", "-", kConvoy));
  reg.Add(Off(Row(convoy, "Add nearest empty car", ItemKind::Action), std::string(kConvoy) + "; Part C TODO-map"));
  reg.Add(Off(Row(convoy, "Add my car (I take another)", ItemKind::Action), std::string(kConvoy) + "; Part C TODO-map"));
  // Spawn vehicle plan, Task 9: the car spawn exists now (spawn.h); the convoy that would use it does not.
  reg.Add(Off(Row(convoy, "Spawn convoy car (vehicle list)", ItemKind::Action), kConvoy));
  reg.Add(Off(Row(convoy, "Remove convoy cars", ItemKind::Action), std::string(kConvoy) + "; Part C TODO-map"));
  reg.Add(Off(Row(root, "Weapon Editor (guards' guns)", ItemKind::Action), std::string(kDynamic) + "; " + kWeapon));

  // ---- Other peds > Spawn and attackers ----
  reg.Add(Off(List(attackers, "Model", {"Cartel", "Armored SWAT", "Security"}, 0), kOtherModels));
  reg.Add(Off(Slider(attackers, "Count", 1, 6, 1, 3), std::string("a setting of Spawn attackers; ") + kOtherModels));
  reg.Add(Off(List(attackers, "Weapon",
                   {"None", "Girardi ES9", "AdB PD-90", "Fortune & Son Moreland 850", "Duke 556", "Kozlov KZ-59",
                    "AdB M350"},
                   4),
              std::string("a setting of Spawn attackers; ") + kOtherModels));
  reg.Add(Off(Row(attackers, "Spawn attackers", ItemKind::Action), kOtherModels));
  // menu.elf t = 0x80a003a0004 / 0x803003a0004: Cross spawns the picked kind.
  // Spawn vehicle plan, Task 9: the car spawn exists now (spawn.h); the attackers in it do not.
  reg.Add(Off(CrossAction(List(attackers, "Vehicle attackers", {"Car", "Heli (?)"}, 0)), kOtherModels));
  reg.Add(Off(CrossAction(List(attackers, "Clone of me as", {"Neutral", "Companion", "Enemy"}, 0)),
              "needs the player's own model key and outfit, which Worldsmith reads from memory at fixed offsets "
              "(people.rs spawn_copy / nearest_person); not ported"));
  reg.Add(Off(Row(attackers, "Passengers in my car", ItemKind::Action), kOtherModels));
  reg.Add(Off(Row(attackers, "Sentry here", ItemKind::Action), kOtherModels));
  reg.Add(Off(Row(attackers, "Attack dogs (?)", ItemKind::Action), kAnimals));
  reg.Add(Off(Row(attackers, "Delete attackers", ItemKind::Action), kNothingHere));
  // ---- Other peds: Pet & chauffeur, Clean up ----
  // menu.elf t = 0x80d003a0004 / 0x80e003a0004: Cross spawns the pet / the chauffeur.
  reg.Add(Off(CrossAction(List(other, "Pet", {"German shepherd", "Doberman", "Border collie"}, 0)), kAnimals));
  // Not kSpawnUnavailable: the script tasks (PIN / UNPIN) resolve; the chauffeur itself is what is missing.
  reg.Add(Off(CrossAction(List(other, "Chauffeur to waypoint", {"Safe", "Fast", "Reckless"}, 0)),
              "not available on PC yet: the chauffeur (its ped, its car and the drive to the waypoint) is not ported, "
              "and this row is not wired to the vehicle spawn"));
  reg.Add(Off(Row(other, "Dismiss chauffeur", ItemKind::Action), "no chauffeur is made on PC yet"));
  reg.Add(Off(Row(other, "Delete spawned peds", ItemKind::Action), kNothingHere));

  // ---- Player actions ----
  reg.Add(Off(List(player, "Walk me to waypoint", {"Off", "Walk", "Run", "Wander"}, 0),
              "Leonida walks the player with ps5:0x6d2f1f0 argc 6 (menu 0x9b272) after ps5:0x6d293e0 argc 7 (menu "
              "0x9b183), handlers not mapped to hashes, with arguments the extraction could not source"));
  reg.Add(Off(Row(player, "Become nearest animal", ItemKind::Action), kPool));
  reg.Add(Off(Row(player, "Return to my body", ItemKind::Action),
              "returns from Become nearest animal, which is not available on PC yet"));
  reg.Add(Off(Row(player, "Tennis swing (+racket, saved)", ItemKind::Action),
              "the racket is a prop (" + std::string(kPropSpawnUnavailable) +
                  "), and no animation native is named in Worldsmith's source"));
}

}  // namespace leonida::features
