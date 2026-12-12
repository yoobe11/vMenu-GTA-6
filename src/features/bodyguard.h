// SPDX-License-Identifier: GPL-3.0-or-later
// Task 8f2: Leonida v0.6's Bodyguard Menu (docs/leonida-features.md Part C) and the guards it makes.
//
// Ported from Worldsmith (worldsmith by worldsmithh, GPL-3.0-or-later; reference/worldsmith-src/core/src),
// with only the hashes Worldsmith's source names (unnamed hashes are never called):
//  - a guard is made like people.rs:445-491 bodyguards: the model picked on Pick model (Model Changer list), one of
//    Leonida's 1,664 models (Task 4), else Worldsmith's soldier (people.rs:37, the only ped model its source names
//    for plain spawning; Leonida's model 672) at spot(p, i) (people.rs:147-150: angle i * 2.399963,
//    3 + sqrt(i) m out, heading angle + 90), z = ground z from p.z + 3 plus 1 (spawn.rs ground_z, else
//    p.z), made with the spooner's one-at-a-time SpawnPed (CREATE_PED script task) and recorded in its
//    spawned list as SpawnKind::Bodyguard, one after the other up to Count; guards already there are
//    dismissed first (people.rs:448-450 dismiss: the spooner's delete of those guards). The spooner's
//    object rows (Delete last / all objects, Freeze) leave guards alone; Delete everything spawned
//    takes them;
//  - each guard's setup is people.rs:277-312 guard() restricted to its named calls, on the guard's
//    script thread: SET_ENTITY_AS_MISSION_ENTITY (ped, 1, 1), SET_PED_COMBAT_INFO (ped, joaat
//    "aggressive"), SET_PED_RELATIONSHIP_GROUP_HASH (ped, joaat "rel_player_ally"),
//    SET_PED_COMBAT_ATTRIBUTES (ped, 7, 1) and (ped, 8, 0), SET_BLOCKING_OF_NON_TEMPORARY_EVENTS (ped, 0),
//    and SET_RELATIONSHIP_BETWEEN_GROUPS (5, ally, enemy) both ways for "rel_player_enemy" and
//    "hates_player". guard()'s unnamed calls (the group join among them) are not made, so guards do not
//    follow the player (Follow me is disabled);
//  - Kill all bodyguards is world.rs:47 kill_near's SET_ENTITY_HEALTH (ped, 0, 0, 0, 1, 1) on each guard;
//  - Invincible is people.rs:770 / :792's SET_ENTITY_INVINCIBLE (ped, on) on each guard;
//  - Attack my target is people.rs:343-388 combat_tick's target part, once a second (people.rs:974) on a
//    script thread that owns the ped task (people.rs:971 has_ped_task): the guards alive and on foot are
//    sent with REGISTER_TARGET and TASK_COMBAT_PED at what the player aims at (free aim, then lock-on)
//    or is in melee with, when the player shoots or has hurt it, once per new target. combat_tick's
//    police part (guards fight the police while wanted) has no Leonida row and is not ported;
//  - Delete all bodyguards is the spooner's delete (people.rs:598-605) of the Bodyguard entries.
// Unload never deletes a guard: ResetAll gives back what the toggles changed, then the spooner only lets
// the references go.
//
// Script thread, except where noted.
#pragma once
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "natives.h"
#include "registry.h"
#include "script_task.h"
#include "spooner.h"

namespace leonida::features {

inline constexpr uint32_t kGuardTickMs = 1000;  // people.rs:974: the guards' tick runs once a second
inline constexpr int kMaxGuards = 8;           // Leonida's Count: 1..8 (menu.elf a = 0x8'00000001)
inline constexpr std::string_view kNoGuards = "no bodyguards (Spawn bodyguard(s) first)";

// people.rs:147-150 spot(p, i): where the i-th guard stands and its heading (degrees).
struct GuardSpot {
  float x, y, heading;
};
GuardSpot GuardSpotAt(Vector3 p, int i);

class Bodyguards {
 public:
  using NotifyFn = std::function<void(std::string_view)>;
  Bodyguards(ScriptTasks& tasks, ObjectSpooner& spooner, NotifyFn notify);

  // Spawn bodyguard(s): `count` (1..8) guards of the picked model (the soldier when none is picked), one
  // after the other. Guards already there are dismissed first (people.rs:448-450: the spooner's delete of
  // exactly those guards). A press while a ped is still spawning is refused (kPedStillSpawning) and
  // dismisses nobody.
  void Spawn(int count);
  bool spawning() const;

  // Pick model (Model Changer list), Task 4: the model the next Spawn bodyguard(s) makes (kept in memory; a chain
  // already under way keeps its model). No native.
  void PickModel(uint64_t key, std::string name);

  // The guards this mod made that the spooner still lists (dead ones included).
  std::vector<EntityHandle> List() const;

  void DeleteAll();  // the spooner's delete of every guard
  void KillAll();    // each guard that exists and is not dead or dying

  // Invincible: applied to every guard now and to each new one while on. engaged: it made a guard
  // invincible since it was last switched off.
  void SetInvincible(bool on);
  bool invincible_engaged() const;

  // Attack my target. Off forgets the last target (Worldsmith never clears a fight it started).
  void SetAttack(bool on);
  void AttackTick();  // the row's tick: with no guards it does nothing (no native, nothing queued)
  bool attack_engaged() const { return attack_engaged_; }

  // Before the core unloads: a spawn chain and a queued attack check are forgotten (no natives).
  void Abandon();

 private:
  void SpawnOne(Vector3 p, int i, int n, uint64_t gen, uint64_t model);
  void Combat();
  void Say(std::string_view text) const;

  ScriptTasks& tasks_;
  ObjectSpooner& spooner_;
  NotifyFn notify_;
  uint64_t gen_ = 0;  // bumped by Abandon
  uint64_t model_ = kSoldierModel;  // Pick model; Worldsmith's soldier until a pick
  bool chain_ = false;
  uint64_t chain_gen_ = 0;
  bool invincible_ = true;  // Leonida's Invincible starts on (var 0x119298 = 1)
  bool invincible_engaged_ = false;
  bool attack_ = true;      // Leonida's Attack my target starts on (var 0x1192dc = 1)
  bool attack_engaged_ = false;
  bool attack_queued_ = false;
  uint64_t attack_tasks_gen_ = 0;
  std::optional<EntityHandle> target_;  // people.rs TARGET: the last target the guards were sent at
};

// The process-wide guards: Tasks(), Spooner() and the native log.
Bodyguards& Guards();

// The Bodyguard Menu rows, in Leonida's order. `g` defaults to Guards().
void AddBodyguardMenu(FeatureRegistry& reg, Bodyguards* g = nullptr);

}  // namespace leonida::features
