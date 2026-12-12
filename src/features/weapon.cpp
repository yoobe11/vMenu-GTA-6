// SPDX-License-Identifier: GPL-3.0-or-later
// Task 8b: Leonida v0.6's Weapon Menu. Labels and order from the v0.6 menu (Task 2's menu tree);
// slider ranges, defaults and list options from the menu's own records and option arrays in the
// v0.6 menu image; config keys from CONFIG.md (docs/leonida-features.md Part C). Natives, their
// argument order and the weapon list follow Worldsmith (worldsmith by worldsmithh,
// GPL-3.0-or-later; see hashes.h). Rows whose native is not identified with confidence on this
// build are registered unavailable, with the reason.
#include "weapon.h"

#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "hashes.h"
#include "invoke.h"
#include "rows.h"
#include "script_task.h"
#include "weapon_table.h"

namespace leonida::features {

namespace {

using namespace rows;

// Worldsmith's weapon set (people.rs WEAPONS, "a full set of guns") and the long guns it also
// checks (people.rs LONG), without the two they share. Max ammo tops up every one the player owns.
constexpr uint32_t kWeapons[] = {
    0x63900E61, 0x3B209582, 0xB371B958, 0x1FEF3CBD, 0xC24E18BF, 0x517AB3F0, 0x6B992EEE,
    0xA856495A, 0x42A2194A, 0x5EA6E528, 0x5DD5E66D, 0x1CDD313E, 0xACBF3E81, 0xF238661C,
    0xA4C51AAE, 0x62315124, 0xF6F083A9, 0x3DB03763, 0xF2FB85F4, 0x7115D13A,
};

// Give all weapons (Task 8s): Worldsmith's give_weapons (people.rs:680-719) gives exactly its
// WEAPONS set (people.rs:48-57) and checks the long guns in LONG (people.rs:58-61).
constexpr uint32_t kGiveSet[] = {0x63900E61, 0x3B209582, 0xB371B958, 0x1FEF3CBD,
                                 0xC24E18BF, 0x517AB3F0, 0x6B992EEE, 0xA856495A};
constexpr uint32_t kLongGuns[] = {0x42A2194A, 0x5EA6E528, 0x5DD5E66D, 0x1CDD313E, 0xB371B958, 0xACBF3E81, 0xF238661C,
                                  0xA4C51AAE, 0x62315124, 0xF6F083A9, 0x3DB03763, 0xF2FB85F4, 0x1FEF3CBD, 0x7115D13A};
constexpr uint32_t kDrawWaitMs = 800;  // people.rs:695 nap after drawing the long gun

template <size_t N>
bool In(const uint32_t (&set)[N], uint32_t w) {
  for (const uint32_t x : set)
    if (x == w) return true;
  return false;
}

bool Owns(EntityHandle me, uint32_t w) { return Call<bool>(hash::HAS_PED_GOT_WEAPON, me, w, 0xFFFFFFFFu, 0); }

// people.rs:707-712: the ammo of weapon `w` to its type's max (the max is written through a pointer into an 8-byte
// cell, read as i32, as there). The caller checks that the ped owns `w`.
void FillAmmo(EntityHandle me, uint32_t w) {
  const uint32_t type = Call<uint32_t>(hash::GET_PED_AMMO_TYPE_FROM_WEAPON, me, w);
  uint64_t max = 0;
  Call(hash::GET_MAX_AMMO, me, &max, w);
  const auto n = static_cast<int32_t>(static_cast<uint32_t>(max));
  if (type != 0 && n > 0) Call(hash::SET_PED_AMMO_BY_TYPE, me, type, uint32_t(n), hash::kAmmoByTypeTag);
}

// people.rs:690-696 (give_weapons): before a long gun (LONG) is given, the first long gun of LONG that is outside
// Worldsmith's WEAPONS set and that the player owns is drawn with Worldsmith's equip (people.rs:672-678:
// SET_CURRENT_PED_WEAPON (ped, k, 1, 0, 0, 0, 4)); the caller then waits kDrawWaitMs (people.rs:695 nap) before the
// give. Returns whether a gun was drawn. Shared by Give all weapons and Give weapon.
bool DrawOwnedLongGun(EntityHandle me, uint32_t w) {
  if (!In(kLongGuns, w)) return false;
  for (const uint32_t k : kLongGuns) {
    if (In(kGiveSet, k) || !Owns(me, k)) continue;
    Call(hash::SET_CURRENT_PED_WEAPON, me, k, 1, 0, 0, 0, 4);
    return true;
  }
  return false;
}

// One Give all weapons run, over several ticks. Script thread only.
class GiveAll : public std::enable_shared_from_this<GiveAll> {
 public:
  explicit GiveAll(ScriptTasks& tasks) : tasks_(tasks) {}
  bool busy() const { return busy_ && Current(); }

  void Start() {
    if (busy()) {
      tasks_.Log("weapons: still giving the last set");
      return;
    }
    if (IsNull(PlayerPed())) return;
    busy_ = true;
    tasks_gen_ = tasks_.Generation();
    env_gen_ = TaskEnvGeneration();
    given_ = 0;
    Step(0);
  }

 private:
  // people.rs:689-697: the next weapon of the set the player does not own. Before a long gun, a long
  // gun the player owns outside the set is drawn first (Worldsmith: so the new one is not dropped in
  // its place) and 800 ms pass.
  void Step(size_t i) {
    if (!Current()) return;  // abandoned or a new environment: this run is over (a new press restarts)
    const EntityHandle me = PlayerPed();
    while (i < std::size(kGiveSet) && (IsNull(me) || Owns(me, kGiveSet[i]))) ++i;
    if (i == std::size(kGiveSet)) return Finish();
    if (DrawOwnedLongGun(me, kGiveSet[i])) {
      auto self = shared_from_this();
      tasks_.After(kDrawWaitMs, [self, i] {
        if (self->Current()) self->Give(i);
      });
      return;
    }
    Give(i);
  }

  // people.rs:663-670 give_one(w, 0, 2 << 32): GIVE_WEAPON as an INT_TASK script task.
  void Give(size_t i) {
    auto self = shared_from_this();
    const uint32_t w = kGiveSet[i];
    tasks_.Run(
        task_hash::INT_TASK, task_hash::GIVE_WEAPON,
        [w](uint32_t token) { return GiveWeaponCells(PlayerPed(), w, 0, uint64_t{2} << 32, token); },
        [self, i](const TaskOutcome& o) {
          self->given_ += o.ok && o.entity.lo != 0;
          self->Step(i + 1);
        });
  }

  // people.rs:699-716: the ammo of every owned weapon of the set to its type's max.
  void Finish() {
    busy_ = false;
    const EntityHandle me = PlayerPed();
    if (IsNull(me)) return;
    int owned = 0;
    for (const uint32_t w : kGiveSet) {
      if (!Owns(me, w)) continue;
      ++owned;
      FillAmmo(me, w);
    }
    tasks_.Log("weapons: given " + std::to_string(given_) + ", owned " + std::to_string(owned) + "/" +
               std::to_string(std::size(kGiveSet)) + ", ammo full");
  }

  // The run belongs to the tasks generation and environment it started under. After Abandon (core
  // unload / reset) or a new environment its queued steps were dropped or are stale, so the run
  // counts as over: busy() is false and a late step does nothing.
  bool Current() const { return tasks_gen_ == tasks_.Generation() && env_gen_ == TaskEnvGeneration(); }

  ScriptTasks& tasks_;
  bool busy_ = false;
  uint64_t tasks_gen_ = 0, env_gen_ = 0;
  int given_ = 0;
};

// One press of a Give weapon row (Task 3): the weapon of Leonida's table (weapon_table.h) as Worldsmith's single give
// (people.rs give_one(w, 0, 2 << 32), a GIVE_WEAPON INT_TASK script task), skipped if the player already owns it.
// Before the give, Worldsmith's long-gun step (people.rs:690-696, DrawOwnedLongGun above): for a weapon in its LONG
// list, an owned long gun of LONG outside its WEAPONS set is drawn and 800 ms pass. Leonida gives through its own
// helper (menu 0x60d4f) and has its own owned-item step instead (menu 0x6e06f / 0x6e37a: an owned item of the same
// slot class sent to storage through ps5:0x6d88ca0, before a melee or sports item and on a failed give); that call has
// no identified native and is not ported. After the give, the weapon is drawn with Worldsmith's equip (people.rs:672-678:
// SET_CURRENT_PED_WEAPON (ped, w, 1, 0, 0, 0, 4); Leonida's own call at menu 0x18842-0x188ec passes 1, 0, 0, 1, 0, but
// a Worldsmith-named native keeps Worldsmith's call shape) and its ammo filled (people.rs:707-712). Leonida's other
// call in that range (ps5:0x6d81b10 (ped, 1) at menu 0x188ab) has no identified native and is not made. How the give
// ended is reported: a task that failed or timed out with its reason, a task that finished without adding the weapon as
// the game refusing it (CHANGELOG v0.6: "Give weapon tells you when the game refuses a weapon"). One give at a time.
// Script thread only.
class GiveOne : public std::enable_shared_from_this<GiveOne> {
 public:
  explicit GiveOne(ScriptTasks& tasks) : tasks_(tasks) {}

  void Start(uint32_t w, const char* name) {
    if (busy_ && Current()) {
      tasks_.Log(std::string("weapons: still giving ") + name_);
      return;
    }
    const EntityHandle me = PlayerPed();
    if (IsNull(me)) return;
    busy_ = true;
    tasks_gen_ = tasks_.Generation();
    env_gen_ = TaskEnvGeneration();
    weapon_ = w;
    name_ = name;
    if (Owns(me, w)) return Finish(nullptr);
    if (DrawOwnedLongGun(me, w)) {
      auto self = shared_from_this();
      tasks_.After(kDrawWaitMs, [self] {
        if (self->Current()) self->Give();
      });
      return;
    }
    Give();
  }

 private:
  void Give() {
    auto self = shared_from_this();
    const uint32_t w = weapon_;
    tasks_.Run(
        task_hash::INT_TASK, task_hash::GIVE_WEAPON,
        [w](uint32_t token) { return GiveWeaponCells(PlayerPed(), w, 0, uint64_t{2} << 32, token); },
        [self](const TaskOutcome& o) {
          if (self->Current()) self->Finish(&o);
        });
  }

  // `o` is the give task's outcome, or null when the player already owned the weapon.
  void Finish(const TaskOutcome* o) {
    busy_ = false;
    const EntityHandle me = PlayerPed();
    if (IsNull(me)) return;
    if (!Owns(me, weapon_)) {
      if (o && !o->ok)
        tasks_.Log(std::string("weapons: ") + name_ + " not given: " + o->error);
      else
        tasks_.Log(std::string("weapons: the game refused ") + name_ + " (the give task finished, the weapon is not owned)");
      return;
    }
    Call(hash::SET_CURRENT_PED_WEAPON, me, weapon_, 1, 0, 0, 0, 4);
    FillAmmo(me, weapon_);
    tasks_.Log(std::string("weapons: ") + name_ + " in hand, ammo full");
  }

  // As GiveAll: after Abandon or a new environment the queued steps are gone and the give counts as over.
  bool Current() const { return tasks_gen_ == tasks_.Generation() && env_gen_ == TaskEnvGeneration(); }

  ScriptTasks& tasks_;
  bool busy_ = false;
  uint64_t tasks_gen_ = 0, env_gen_ = 0;
  uint32_t weapon_ = 0;
  const char* name_ = "";
};

// Script-thread state shared by the two rows that drive the clip native.
struct WeaponState {
  bool infinite_ammo = false;
  bool no_reload = false;
  bool explosive_set = false;  // this session sent Explosive ammo's on value (Off / ResetAll send the off value only then)
};

// Reasons, shared by many rows.
const char* const kNoNative = "no native for it is identified on this build (Leonida's PS5 handlers are not mapped to hashes)";
const char* const kTodoMap =
    "Leonida does it without a native call the extraction could find (memory write or detour hook, Part C TODO-map)";
const char* const kAllVariants =
    "Leonida builds this list at run time from the game's own weapon data (menu 0xa2fae: a list filled while the game "
    "runs), not from its weapon table; the port has no copy of that list";
const char* const kAim = "needs the aim target and camera aim, for which no native is identified on this build";
const char* const kExplosionTypes =
    "its 29 explosion types need explosion ids that have no source on this build; Bullets > Explosive ammo is "
    "worldsmith's on / off version";

}  // namespace

void AddWeaponMenu(FeatureRegistry& reg, ScriptTasks* tasks) {
  auto st = std::make_shared<WeaponState>();
  const Path weapon{"Weapon Menu"};
  const Path inv{"Weapon Menu", "Inventory"};
  const Path aim{"Weapon Menu", "Aimbot"};
  const Path bullets{"Weapon Menu", "Bullets"};
  const Path fun{"Weapon Menu", "Fun guns"};
  const Path modes{"Weapon Menu", "Gun modes and aim"};

  // ---- Weapon Menu: the give pages ----
  // Give weapon (Task 3): Leonida's 14 category pages over its weapon table (weapon_table.h, with the menu address of
  // every record), each row giving its weapon with Worldsmith's GIVE_WEAPON script task (GiveOne above).
  {
    const bool can = ScriptTasksAvailable();
    auto give = can ? std::make_shared<GiveOne>(tasks ? *tasks : Tasks()) : nullptr;
    for (const weapon_table::Category& cat : weapon_table::kCategories) {
      const Path page{"Weapon Menu", "Give weapon", cat.name};
      for (size_t i = cat.first; i < cat.first + cat.count; ++i) {
        const weapon_table::Weapon& w = weapon_table::kWeapons[i];
        if (!can) {
          reg.Add(Off(Row(page, w.name, ItemKind::Action), std::string(kNoScriptTask)));
          continue;
        }
        RowSpec s = Row(page, w.name, ItemKind::Action);
        s.apply = [give, hash = w.hash, name = w.name](const RowValue&) { give->Start(hash, name); };
        reg.Add(std::move(s));
      }
    }
  }
  // All weapons & variants and Weapon Editor (held gun) are submenus in Leonida (pages it builds at run time). They
  // are registered here as disabled actions only as placeholders: when ported they must become real submenus.
  reg.Add(Off(Row(weapon, "All weapons & variants", ItemKind::Action), kAllVariants));
  reg.Add(Off(Row(weapon, "Type weapon name", ItemKind::Action),
              "needs on-screen text entry (not ported yet); the weapon would be given with Worldsmith's GIVE_WEAPON "
              "script task (Task 8s)"));
  reg.Add(Off(Row(weapon, "Weapon Editor (held gun)", ItemKind::Action),
              "Leonida builds this page at run time; its weapon-component natives are not identified on this build"));

  // ---- Inventory ----
  if (ScriptTasksAvailable()) {
    // Worldsmith's give_weapons (people.rs): its 8-weapon set as GIVE_WEAPON script tasks, one after
    // the other, then their ammo filled.
    auto give = std::make_shared<GiveAll>(tasks ? *tasks : Tasks());
    RowSpec s = Row(inv, "Give all weapons", ItemKind::Action);
    s.apply = [give](const RowValue&) { give->Start(); };
    reg.Add(std::move(s));
  } else {
    reg.Add(Off(Row(inv, "Give all weapons", ItemKind::Action), std::string(kNoScriptTask)));
  }
  reg.Add(Off(Row(inv, "Put moved weapons back", ItemKind::Action), kNoNative));
  reg.Add(Off(Row(inv, "Remove all weapons (reset owned)", ItemKind::Action), kNoNative));
  reg.Add(Off(Row(inv, "Reset owned weapons", ItemKind::Action), kNoNative));
  reg.Add(Off(Row(inv, "Carry every gun", ItemKind::Toggle),
              "Leonida calls a game function directly (Part C), not a native; no native is identified"));
  reg.Add(Off(Row(inv, "Next carried gun", ItemKind::Action), kNoNative));
  reg.Add(Off(Row(inv, "Save loadout", ItemKind::Action), kNoNative));
  reg.Add(Off(Row(inv, "Restore loadout", ItemKind::Action), kNoNative));
  reg.Add(Off(Row(inv, "Give parachute", ItemKind::Action), kTodoMap));
  reg.Add(Off(Row(inv, "Infinite parachutes", ItemKind::Toggle, "inventoryInfiniteParachutes"), kNoNative));

  // ---- Aimbot ----
  reg.Add(Off(Row(aim, "Aimbot (hold L2)", ItemKind::Toggle, "aimbotAimbot"), kAim));
  reg.Add(Off(Row(aim, "Silent aim", ItemKind::Toggle, "aimbotSilentAim"), kAim));
  reg.Add(Off(List(aim, "Silent aim mode", {"Normal", "Knock down"}, 0, "aimbotSilentAimMode"), kAim));
  reg.Add(Off(List(aim, "Aim at", {"Head", "Body"}, 0, "aimbotAimAt"), kTodoMap));
  reg.Add(Off(Row(aim, "Target animals", ItemKind::Toggle, "aimbotTargetAnimals"), kTodoMap));
  reg.Add(Off(Row(aim, "Target police", ItemKind::Toggle, "aimbotTargetPolice"), kAim));
  reg.Add(Off(Row(aim, "Target people in vehicles", ItemKind::Toggle, "aimbotTargetPeopleInVehicles"), kAim));
  reg.Add(Off(Row(aim, "No recoil", ItemKind::Toggle, "aimbotNoRecoil"), kTodoMap));
  reg.Add(Off(Row(aim, "No sway", ItemKind::Toggle, "aimbotNoSway"), kTodoMap));

  // ---- Bullets ----
  reg.Add(Off(List(bullets, "Explosive bullets",
                   {"Off", "Grenade", "Sticky bomb", "Molotov", "Big fire", "Hi-octane", "Car", "Plane", "Petrol pump",
                    "Train", "Tanker", "Truck", "Helicopter", "Boat", "Rocket", "Torpedo", "Dynamite", "Dynamite stack",
                    "Lightning", "Firework", "Gas canister", "Lantern", "Smoke", "Tear gas", "Steam", "Flame jet",
                    "Water jet", "Extinguisher", "Bird crap"},
                   0, "bulletsExplosiveBullets"),
              kExplosionTypes));
  {
    // from worldsmith by worldsmithh (toggles.rs): the game's own explosive-ammo cheat on the player,
    // re-asserted every slow tick while on, false to restore.
    RowSpec s = Row(bullets, "Explosive ammo", ItemKind::Toggle, "bulletsExplosiveAmmo");
    s.apply = [st](const RowValue& v) {
      if (v.on) {
        Call(hash::SET_EXPLOSIVE_AMMO, PlayerIndex(), true);
        st->explosive_set = true;
        return;
      }
      if (st->explosive_set) Call(hash::SET_EXPLOSIVE_AMMO, PlayerIndex(), false);
      st->explosive_set = false;
    };
    s.tick = [st] {
      Call(hash::SET_EXPLOSIVE_AMMO, PlayerIndex(), true);
      st->explosive_set = true;
    };
    s.tick_ms = hash::kWsSlowTickMs;
    reg.Add(std::move(s));
  }
  reg.Add(Off(Row(bullets, "One shot kill", ItemKind::Toggle, "bulletsOneShotKill"), kNoNative));
  reg.Add(Off(Row(bullets, "Rapid fire (hold R2)", ItemKind::Toggle, "bulletsRapidFire"), kTodoMap));
  reg.Add(Off(Row(bullets, "No explosion effects", ItemKind::Toggle), kTodoMap));
  reg.Add(Off(Row(bullets, "No explosion camera shake", ItemKind::Toggle), kNoNative));
  {
    // Worldsmith's "Fire ammo" toggle (toggles.rs): the game's own fire-ammo cheat on the player,
    // re-asserted while on, false to restore.
    RowSpec s = Row(bullets, "Fire ammo (hit point burns)", ItemKind::Toggle, "bulletsFireAmmo");
    s.apply = [](const RowValue& v) { Call(hash::SET_FIRE_AMMO, PlayerIndex(), v.on); };
    s.tick = [] { Call(hash::SET_FIRE_AMMO, PlayerIndex(), true); };
    s.tick_ms = kReapplyMs;
    reg.Add(std::move(s));
  }
  reg.Add(Off(List(bullets, "Bullet type", {"Off", "Rocket", "Grenade", "Flare", "Stun", "Spear"}, 0, "bulletsBulletType"),
              kNoNative));

  // ---- Fun guns ----
  reg.Add(Off(Row(fun, "Teleport gun", ItemKind::Toggle, "funGunsTeleportGun"), kTodoMap));
  reg.Add(Off(Row(fun, "Shoot vehicles", ItemKind::Toggle, "funGunsShootVehicles"), kNoNative));
  reg.Add(Off(Row(fun, "Gravity gun (hold R2)", ItemKind::Toggle, "funGunsGravityGun"), kTodoMap));
  reg.Add(Off(Row(fun, "Black hole", ItemKind::Toggle, "funGunsBlackHole"), kTodoMap));
  reg.Add(Off(Slider(fun, "Black hole strength", 1, 10, 1, 5, "funGunsBlackHoleStrength"), kNoNative));
  reg.Add(Off(List(fun, "Shoot peds",
                   {"Off", "Person", "Dog", "Cat", "Pig", "Chicken", "Alligator", "Flamingo", "Pelican", "Deer"}, 0,
                   "funGunsShootPeds"),
              kNoNative));
  reg.Add(Off(Row(fun, "Shoot anywhere", ItemKind::Toggle, "funGunsShootAnywhere"), kNoNative));
  reg.Add(Off(Slider(fun, "Launch power", 1, 20, 1, 4), kTodoMap));
  reg.Add(Off(Slider(fun, "Grab reach (m)", 20, 300, 10, 120), kNoNative));
  reg.Add(Off(Row(fun, "Pull in / out (L1 / R1)", ItemKind::Toggle), kTodoMap));
  reg.Add(Off(Row(fun, "Super punch", ItemKind::Toggle, "funGunsSuperPunch"),
              "Worldsmith's Super strength is close, but Leonida's punch (and its Punch power scale) is not identified"));
  reg.Add(Off(Slider(fun, "Punch power", 1, 10, 1, 3, "funGunsPunchPower"), kNoNative));
  reg.Add(Off(Row(fun, "Explosive punch", ItemKind::Toggle, "funGunsExplosivePunch"), kNoNative));
  reg.Add(Off(Row(fun, "One hit kill (melee)", ItemKind::Toggle, "funGunsOneHitKill"), kNoNative));

  // ---- Gun modes and aim ----
  reg.Add(Off(Row(modes, "Airstrike gun (shoot > 10 m)", ItemKind::Toggle, "gunModesAndAimAirstrikeGun"), kNoNative));
  reg.Add(Off(Row(modes, "Tenfold bullets", ItemKind::Toggle, "gunModesAndAimTenfoldBullets"), kNoNative));
  reg.Add(Off(Row(modes, "Guided rocket", ItemKind::Toggle, "gunModesAndAimGuidedRocket"), kNoNative));
  reg.Add(Off(List(modes, "Gun mode",
                   {"Off", "Delete", "Force", "Revive", "Repair", "Info", "Grapple", "Paint", "Open doors", "Duplicate",
                    "Objects", "Magnet", "Tether", "Speed (aim)"},
                   0, "gunModesAndAimGunMode"),
              kTodoMap));
  reg.Add(Off(Slider(modes, "Objects: prop # (0 random)", 0, 49, 1, 0, "gunModesAndAimObjectsProp"), kTodoMap));
  reg.Add(Off(List(modes, "Slow-mo aim", {"Off", "While aiming", "While shooting"}, 0, "gunModesAndAimSlowMoAim"),
              kTodoMap));
  reg.Add(Off(Row(modes, "Night vision on aim (L2)", ItemKind::Toggle, "gunModesAndAimNightVisionOnAim"),
              "Leonida's calls under it (Part G: menu 0x96202, ps5:0x6b87970 argc 1 with arg 0 = 0x8655eac1; menu "
              "0x9622d, ps5:0x6b88150 argc 1 with 1.0f or ps5:0x6b84040 argc 0) are not identified with trusted "
              "natives"));
  reg.Add(Off(Row(modes, "Invisible weapon", ItemKind::Toggle, "gunModesAndAimInvisibleWeapon"),
              "SET_PED_CURRENT_WEAPON_VISIBLE (NativeDB) has the argc of Leonida's calls (Part G: menu 0x9629c and "
              "0x9630b, argc 5, arg 3 = 0, arg 4 = 0), but the visibility value Leonida passes (arg 2) is not "
              "determined (Part G: ?{0 | 1}) and the ped of the second call is not determined"));
  reg.Add(Off(Row(modes, "Triggerbot (aim)", ItemKind::Toggle, "gunModesAndAimTriggerbot"), kAim));
  reg.Add(Off(Row(modes, "Aim snap", ItemKind::Toggle, "gunModesAndAimAimSnap"), kAim));
  reg.Add(Off(Row(modes, "Laser sight (L2)", ItemKind::Toggle, "gunModesAndAimLaserSight"), kNoNative));
  reg.Add(Off(List(modes, "Laser colour", {"Red", "Green", "Blue", "White", "Yellow", "Pink", "Cyan", "Orange"}, 0,
                   "gunModesAndAimLaserColour"),
              kNoNative));
  reg.Add(Off(List(modes, "Impact FX",
                   {"Off", "Firework", "Flashbang", "RPG blast", "Sparks", "Electric", "Embers", "Blood burst", "Glass",
                    "Dust", "Sand", "Water"},
                   0, "gunModesAndAimImpactFX"),
              kNoNative));
  reg.Add(Off(Row(modes, "Flamethrower (R2)", ItemKind::Toggle, "gunModesAndAimFlamethrower"), kTodoMap));
  reg.Add(Off(Row(modes, "Firework muzzle", ItemKind::Toggle, "gunModesAndAimFireworkMuzzle"), kNoNative));

  // ---- Weapon Menu: Ammo ----
  // Infinite ammo is Worldsmith's set_ammo (player.rs): both natives. No reload is Worldsmith's "No
  // reload" toggle (toggles.rs): the clip native alone. They share the clip native, so switching one
  // off leaves the clip infinite while the other is still on. Both are re-applied every 2 s.
  {
    RowSpec s = Row(weapon, "Infinite ammo", ItemKind::Toggle, "infiniteAmmo");
    s.apply = [st](const RowValue& v) {
      st->infinite_ammo = v.on;
      const EntityHandle ped = PlayerPed();
      if (IsNull(ped)) return;
      Call(hash::SET_PED_INFINITE_AMMO_CLIP, ped, v.on || st->no_reload);
      Call(hash::SET_PED_INFINITE_AMMO_ALL_WEAPONS, ped, v.on);
    };
    s.tick = [] {
      const EntityHandle ped = PlayerPed();
      if (IsNull(ped)) return;
      Call(hash::SET_PED_INFINITE_AMMO_CLIP, ped, true);
      Call(hash::SET_PED_INFINITE_AMMO_ALL_WEAPONS, ped, true);
    };
    s.tick_ms = kReapplyMs;
    reg.Add(std::move(s));
  }
  {
    RowSpec s = Row(weapon, "No reload", ItemKind::Toggle, "noReload");
    s.apply = [st](const RowValue& v) {
      st->no_reload = v.on;
      const EntityHandle ped = PlayerPed();
      if (!IsNull(ped)) Call(hash::SET_PED_INFINITE_AMMO_CLIP, ped, v.on || st->infinite_ammo);
    };
    s.tick = [] {
      const EntityHandle ped = PlayerPed();
      if (!IsNull(ped)) Call(hash::SET_PED_INFINITE_AMMO_CLIP, ped, true);
    };
    s.tick_ms = kReapplyMs;
    reg.Add(std::move(s));
  }
  {
    // Worldsmith's ammo fill (people.rs give_weapons): every owned weapon of its list gets its ammo
    // type's max. The max is written through a pointer into an 8-byte cell, read as i32 (as there).
    RowSpec s = Row(weapon, "Max ammo", ItemKind::Action);
    s.apply = [](const RowValue&) {
      const EntityHandle ped = PlayerPed();
      if (IsNull(ped)) return;
      for (const uint32_t w : kWeapons)
        if (Owns(ped, w)) FillAmmo(ped, w);
    };
    reg.Add(std::move(s));
  }
  reg.Add(Off(Row(weapon, "Refill clip", ItemKind::Action),
              "Leonida's Refill clip is one call with only the ped (menu 0x18962, ps5:0x6d7eb00, argc 2); the NativeDB "
              "entry of that shape (_REFILL_AMMO_IN_CURRENT_PED_WEAPON) is not a trusted entry, and SET_AMMO_IN_CLIP "
              "(argc 4) is not the call Leonida makes"));
  reg.Add(Off(List(weapon, "Crosshair style",
                   {"Game", "None", "Dot", "Simple", "Pistol", "Auto", "Shotgun", "Sniper", "Rocket launcher",
                    "Grenade launcher", "Centre dot"},
                   0),
              kTodoMap));
}

}  // namespace leonida::features
