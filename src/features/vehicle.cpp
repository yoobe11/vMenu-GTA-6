// SPDX-License-Identifier: GPL-3.0-or-later
// Task 8c: Leonida v0.6's Vehicle Menu. Labels and order from the v0.6 menu (Task 2's menu tree);
// slider ranges, defaults and list options from the menu's own records and option arrays in the
// v0.6 menu image; config keys from CONFIG.md (docs/leonida-features.md Part C). Natives and their
// argument order follow Worldsmith (worldsmith by worldsmithh, GPL-3.0-or-later; see hashes.h).
// Rows whose native is not identified with confidence on this build are registered unavailable,
// with the reason. The Spawn Vehicle pages and Spawn Options run on the vehicle spawn (spawn.h) and wait for the
// user's OK (kSpawnVehicleApproved) and the script tasks. Task 4 (NativeDB rows) enabled Car on fire, Keep engine on
// and Next seat from trusted NativeDB entries with Leonida's call arguments (docs/leonida-features.md Parts F and G).
#include "vehicle.h"

#include <algorithm>
#include <cstdint>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "drift.h"
#include "hashes.h"
#include "invoke.h"
#include "mod_shop.h"
#include "mod_shop_pages.h"
#include "native_queue.h"
#include "rows.h"
#include "script_task.h"
#include "spawn.h"
#include "teleport.h"
#include "vehicle_catalog.h"
#include "vehicle_logic.h"

namespace leonida::features {

// ---- garage slots ----

void GarageSlots::Select(int slot) {
  std::lock_guard lock(mutex_);
  selected_ = std::clamp(slot, 1, kSlots);
}

int GarageSlots::Selected() const {
  std::lock_guard lock(mutex_);
  return selected_;
}

void GarageSlots::Save(uint64_t model) {
  std::lock_guard lock(mutex_);
  slots_[selected_ - 1] = model;
}

void GarageSlots::Clear() {
  std::lock_guard lock(mutex_);
  slots_[selected_ - 1].reset();
}

std::optional<uint64_t> GarageSlots::At(int slot) const {
  std::lock_guard lock(mutex_);
  if (slot < 1 || slot > kSlots) return std::nullopt;
  return slots_[slot - 1];
}

void GarageSlots::Load(int slot, std::optional<uint64_t> model) {
  std::lock_guard lock(mutex_);
  if (slot >= 1 && slot <= kSlots) slots_[slot - 1] = model;
}

std::string GarageSlots::SlotText() const {
  std::lock_guard lock(mutex_);
  const std::optional<uint64_t>& s = slots_[selected_ - 1];
  if (!s) return "Empty";
  for (const leonida_tables::VehicleModel& v : leonida_tables::kVehicles)
    if (v.key == *s) return VehicleRowLabel(v);
  char buf[40];
  std::snprintf(buf, sizeof buf, "model 0x%016llX", static_cast<unsigned long long>(*s));
  return buf;
}

GarageSlots& Garage() {
  static GarageSlots g;
  return g;
}

namespace {
std::mutex g_garage_file_mutex;
std::string g_garage_file_text = kGarageFileText;
}  // namespace

std::string GarageFileText() {
  std::lock_guard lock(g_garage_file_mutex);
  return g_garage_file_text;
}

void SetGarageFileText(std::string text) {
  std::lock_guard lock(g_garage_file_mutex);
  g_garage_file_text = std::move(text);
}

namespace {

using namespace rows;

bool NoCar(EntityHandle h) { return h.lo == 0; }  // Worldsmith: GET_VEHICLE_PED_IS_USING r[0] == 0
// The same car, from two sources (a create task's result and GET_VEHICLE_PED_IS_USING): as NoCar, a car is known by
// its low half (Worldsmith reads r[0]); the high half may differ between sources, and then it is still the same car.
bool SameCar(EntityHandle a, EntityHandle b) { return a.lo == b.lo; }

// Script-thread state shared by the vehicle rows.
struct VehicleState {
  EntityHandle last;     // the last car the player was seen using
  EntityHandle god;      // the car God mode protects
  EntityHandle tyres;    // the car Bulletproof tyres protects
  EntityHandle frozen;   // the car Freeze vehicle holds
  EntityHandle alpha;    // the car See-through changed
  EntityHandle doors;    // the car Open doors opened
  EntityHandle lit;      // the car Lights forced
  EntityHandle fire;     // the car Car on fire last set alight (sent START_ENTITY_FIRE to)
  EntityHandle fire_seen;  // the car in use Car on fire last looked at (lit or found burning already)
  EntityHandle engine;   // the car Keep engine on last held
  // Whether this session applied the row (and has not sent its Off since): its Off goes only to a car it changed, so a
  // saved Off, an On with no car or a second reset sends nothing (the Task 2b / 3 rule, src/features/self.cpp). For
  // Car on fire, applied means a START_ENTITY_FIRE was sent: a car that burned already was not changed.
  bool fire_set = false;
  bool engine_set = false;
  bool god_on = false;
  bool tyres_on = false;
  size_t see_through = 0;
  size_t lights = 0;     // "Lights" index = SET_VEHICLE_LIGHTS value
  int door = 0;          // "Door (0 = all)"
  bool autopilot = false;  // Auto-drive started the drive task (car.rs AUTOPILOT)
  // from worldsmith by worldsmithh (menu.rs, car.rs, toggles.rs)
  std::vector<EntityHandle> locked_cars;  // every car Lock doors locked this session (Off / ResetAll unlock each once)
  EntityHandle lit_car;     // the car Indicators > Hazards lit (its Off darkens it)
  size_t indicators = 0;    // "Indicators" index
};

// The car the player is using (Worldsmith: GET_VEHICLE_PED_IS_USING (ped, 0)); null on foot or with
// no player. A car found is remembered as the last car.
EntityHandle MyCar(VehicleState& st) {
  const EntityHandle ped = PlayerPed();
  if (IsNull(ped)) return {};
  const EntityHandle car = Call<EntityHandle>(hash::GET_VEHICLE_PED_IS_USING, ped, 0);
  if (NoCar(car)) return {};
  st.last = car;
  return car;
}

bool Alive(EntityHandle h) { return !NoCar(h) && Call<bool>(hash::DOES_ENTITY_EXIST, h); }

// The car in use, else the last car if it still exists ("current / last vehicle").
EntityHandle CurrentOrLast(VehicleState& st) {
  const EntityHandle car = MyCar(st);
  if (!NoCar(car)) return car;
  return Alive(st.last) ? st.last : EntityHandle{};
}

// For switching something off: the car it was put on if that still exists, else the car in use.
EntityHandle Target(VehicleState& st, EntityHandle stored) {
  const EntityHandle car = MyCar(st);
  if (!NoCar(stored) && (stored == car || Alive(stored))) return stored;
  return car;
}

void SetGod(EntityHandle car, bool on, bool tyres_on) {
  Call(hash::SET_ENTITY_INVINCIBLE, car, on);
  Call(hash::SET_VEHICLE_STRONG, car, on);
  Call(hash::SET_VEHICLE_TYRES_CAN_BURST, car, !(on || tyres_on));
}

void Freeze(EntityHandle car, bool on) { Call(hash::FREEZE_ENTITY_POSITION, car, on); }

// Worldsmith's nitrous (toggles.rs "Unlimited nitrous"): fit the kit when the car has none.
void FitNitrous(EntityHandle car) {
  if (!Call<bool>(hash::HAS_NITROUS, car)) Call(hash::FIT_NITROUS, car, hash::kNitrousKit);
}

// See-through: Leonida sets alpha (100 - p) * 255 / 100 for its "p %" options (Part C).
constexpr uint32_t kSeeThroughPct[] = {0, 25, 50, 75, 90};
uint32_t SeeThroughAlpha(size_t index) { return (100 - kSeeThroughPct[index % 5]) * 255 / 100; }

// ---- Task 4: rows from the NativeDB (docs/leonida-features.md Part F, Leonida's values from Part G) ----
//
// Car on fire (Extras slot 3, var 0x18248c). Part C: Leonida's slot function menu 0x9c7ce, case 3, run when the value
// or the car changes: on: ps5:0x6b54230 check, then ps5:0x6b54400; off: ps5:0x6b54310 (rows.tsv links the row only low:
// the slot is reached by base + index). Natives by name and argc, each handler's argc being the same at every call
// site in calls.tsv: IS_ENTITY_ON_FIRE (2; ps5:0x6b54230 argc 2 at its 4 sites), START_ENTITY_FIRE (5; ps5:0x6b54400
// argc 5 at its 4 determined sites), STOP_ENTITY_FIRE (4; ps5:0x6b54310 argc 4 at its one site). No other trusted
// entity-fire native has these shapes (START_SCRIPT_FIRE and STOP_FIRE_IN_RANGE take a position).
// Values: Leonida call at menu 0x40800 (high path, Self > Burn mode), arg 2 = 0x3f800000 (1.0f), arg 3 = 0, arg 4 = 0,
// the same at the handler's other determined sites 0x329e1, 0x97123, 0x97ca7; Leonida call at menu 0x3fa9a (high
// path, Burn mode), arg 2 = 0, arg 3 = 0. (Car on fire's own calls are made through the shared tail call menu 0x9c9aa,
// which Part G leaves `?`.)
constexpr float kFireIntensity = 1.0f;  // START_ENTITY_FIRE intensity: Leonida call at menu 0x40800, arg 2
constexpr int kFireBone = 0;            // boneIndex: Leonida call at menu 0x40800, arg 3
constexpr int kFireFlags = 0;           // fireFlags: Leonida call at menu 0x40800, arg 4
constexpr int kStopFireArg = 0;         // STOP_ENTITY_FIRE p0 and p1: Leonida call at menu 0x3fa9a, args 2 and 3

// Sets the car alight unless it burns already; true when START_ENTITY_FIRE was sent (the port lit it).
bool SetAlight(EntityHandle car) {
  if (Call<bool>(hash::IS_ENTITY_ON_FIRE, car)) return false;
  Call(hash::START_ENTITY_FIRE, car, kFireIntensity, kFireBone, kFireFlags);
  return true;
}

// Car on fire looks at a car in use once (Leonida applies it when the car changes); the car is tracked for the Off
// only if the port set it alight.
void LightCarInUse(VehicleState& st, EntityHandle car) {
  st.fire_seen = car;
  if (!SetAlight(car)) return;
  st.fire = car;
  st.fire_set = true;
}

// Keep engine on (Extras slot 4, var 0x182490). Part C: menu 0x9c7ce case 4: ps5:0x6dc2e80 and ps5:0x6d96ba0 with the
// on/off flag, then ps5:0x6d9abf0 when on (rows.tsv: low links only). SET_VEHICLE_KEEP_ENGINE_ON_WHEN_ABANDONED (3) for
// ps5:0x6dc2e80 (argc 3 at its one site, menu 0x9c913); its trusted same-shape (vehicle, BOOL) sibling
// SET_VEHICLE_ENGINE_CAN_DEGRADE 0x58E3D977B71B3EC8 is about engine wear, not about the engine running. Its BOOL is the
// entry's `toggle` (1 on, 0 off). Then Worldsmith's SET_VEHICLE_ENGINE_ON switch-on shape (car, 1, 1, 0) (car.rs:36
// with the engine off; people.rs:1078 verbatim) for ps5:0x6d9abf0 (argc 5 at its 6 determined sites, e.g. Leonida call
// at menu 0x18afb: 1, 1, 0). Not ported: the ps5:0x6d96ba0 call (Part G: menu 0x9c92b, arg 2 = `?{0 | 1 | 2}`, no
// source for its value).
void HoldEngine(EntityHandle car) {
  Call(hash::SET_VEHICLE_KEEP_ENGINE_ON_WHEN_ABANDONED, car, true);
  Call(hash::SET_VEHICLE_ENGINE_ON, car, 1, 1, 0);
}

// Next seat (pending 0x11a3a0 == 514). Part G: Leonida's call ps5:0x6aed140 at menu 0x3f7f0 (high path), argc 5 =
// SET_PED_INTO_VEHICLE (ped, vehicle, int seatIndex), cells [2, 2, 1]. Its trusted same-shape sibling
// TASK_WARP_PED_INTO_VEHICLE 0xEE3A097B6582F6EB (corroborated, 5) gives the ped a task; Next seat is the instant move
// (the animated one is Shuffle seat), so the command that seats the ped is used. Call shape: Worldsmith makes the same
// 5-slot call unnamed (spawn.rs:1429: ped, vehicle, seat u32::MAX = the driver). Leonida finds the seat with game
// functions (seat count menu 0x5ee68, occupant menu 0x5ea2c); the port uses Worldsmith's seat natives and numbers
// (people.rs:1022-1023, :1056, :1076): seats -1 (driver, DRIVER = 0xffffffff, people.rs:926), 0 .. passengers - 1,
// the next free one after the player's, wrapping round. (Part G's arg 0 / 1 at 0x3f7f0 are PLAYER_PED_ID's result
// from menu 0x3ee34.)
// PARTIAL PORT: right before SET_PED_INTO_VEHICLE, Leonida calls helper menu 0x5eb86 at menu 0x3f7de, which calls
// ps5:0x6c3ee80 at menu 0x5ebc2 (rows.tsv: medium helper; argc 4: the ped, a2 = 51, a3 = new seat != driver). The
// value 51 is determined, but the native ps5:0x6c3ee80 is not identified on this build, so that call is not ported.
// Without it the game may move the player straight back (for example from passenger seat 0 to a free driver's seat).
// Passenger seats looked at: 0 .. 14 at most, the cap of Last used vehicle's seat search (teleport.cpp
// kMaxPassengerSeats: Leonida's seat helper menu 0x5cc0e looks at internal seats 1 .. 15 at most, menu 0x5cc89 cmp 0xf;
// final review M5). A player in a passenger seat above 14 is outside the seats looked at.
constexpr int32_t kMaxPassengerSeats = 15;
// The next free seat; nullopt with `*why` set when there is none, or the player is not in one of the seats looked at.
std::optional<uint32_t> NextFreeSeat(EntityHandle ped, EntityHandle car, const char** why) {
  const int32_t seat = Call<int32_t>(hash::GET_SEAT_PED_IS_USING, ped);
  const int32_t passengers =
      std::clamp(Call<int32_t>(hash::GET_VEHICLE_MAX_NUMBER_OF_PASSENGERS, car), int32_t{0}, kMaxPassengerSeats);
  if (seat < -1 || seat >= passengers) {
    *why = "next seat: the player is not in one of this car's seats";
    return std::nullopt;
  }
  const int32_t seats = passengers + 1;  // the driver's seat and the passenger seats
  for (int32_t k = 1; k < seats; ++k) {
    const uint32_t next = static_cast<uint32_t>((seat + 1 + k) % seats - 1);  // -1 is Worldsmith's DRIVER 0xffffffff
    if (Call<bool>(hash::IS_VEHICLE_SEAT_FREE, car, next)) return next;
  }
  *why = "next seat: no free seat in this car";
  return std::nullopt;
}
static_assert(static_cast<uint32_t>(-1) == hash::kDriverSeat);

void OpenDoors(EntityHandle car, int door) {
  if (door == 0) {
    for (uint32_t d = 0; d < 6; ++d) Call(hash::SET_VEHICLE_DOOR_OPEN, car, d, 0, 0);  // car.rs doors()
  } else {
    Call(hash::SET_VEHICLE_DOOR_OPEN, car, uint32_t(door - 1), 0, 0);
  }
}

// A one-shot action on the car in use.
RowSpec CarAction(Path path, std::string label, std::shared_ptr<VehicleState> st, void (*act)(EntityHandle)) {
  RowSpec s = Row(std::move(path), std::move(label), ItemKind::Action);
  s.apply = [st, act](const RowValue&) {
    const EntityHandle car = MyCar(*st);
    if (!NoCar(car)) act(car);
  };
  return s;
}

// Reasons, shared by many rows.
const char* const kNoNative = "no native for it is identified on this build (Leonida's PS5 handlers are not mapped to hashes)";
const char* const kTodoMap =
    "Leonida does it without a native call the extraction could find (memory write or detour hook, Part C TODO-map)";
const char* const kDynamic =
    "Leonida builds this page at run time from its own tables, which are not extracted; its natives are not "
    "identified on this build";
const char* const kRandomStyleWaits =
    "not enabled: respray on spawned cars was not approved (W3)";
const char* const kSpawnCustomizedWaits =
    "not enabled: Max upgrades on spawned cars were not approved (W4)";
const char* const kTuning =
    "Worldsmith changes paint, parts, stance and lights through the game's vehicle-item functions at hard-coded "
    "addresses; no native for it is identified on this build";
// The mod shop's rows with no path on this build (docs/mod-shop-map.md "Each path").
const char* const kNoStance =
    "no path on this build: no native for it is identified, and Worldsmith has no stance code (ride height, camber, "
    "track width, rim and wheel size are not items of the car's look; docs/mod-shop-map.md)";
const char* const kNoTint =
    "no path on this build: no native for light tints is identified (0xF572D40E6E37C972, which Worldsmith names "
    "SET_VEHICLE_TINT_RGB, is never called by it; its meaning is unproven), and no tint item is known";
const char* const kNoPaintTypes =
    "no path on this build: the respray changes colour and finish tables only; no pearl or flake value is known "
    "(docs/mod-shop-map.md)";
const char* const kNoTrim =
    "no path on this build: no trim slot or item is identified among the car's parts (docs/mod-shop-map.md)";
const char* const kDriving =
    "needs Leonida's own driving controls (pad reads and physics pushes); no native for it is identified on this build";

// ---- Spawn Vehicle and Spawn Options (docs/spawn-vehicle-map.md section 5) ----

// Script-thread state of the Spawn Options Menu and of this menu's own spawns.
struct SpawnOptions {
  SpawnPrefs prefs;           // Spawn inside, Aircraft spawn in the air, Delete previous spawn
  bool random_style = false;  // W3
  bool customized = false;    // W4
  EntityHandle previous;      // the car this menu spawned last: Delete previous spawn deletes it after the next one,
                              // Delete last spawned deletes it now
};

// Random style: one of the Colour row's 141 entries (0 .. 140) of the car's colour table (PaintIndex wraps).
constexpr size_t kStyleColours = 141;

// A greyed row runs nothing (and has no apply, like every unavailable row).
RowSpec Greyed(RowSpec s, std::string why) {
  s.apply = {};
  s.tick = {};
  s.engaged = {};
  return Off(std::move(s), std::move(why));
}

// Script thread, the spawner's done: the car from a Vehicle Menu spawn exists (and the player sits in it if seated).
void AfterMenuSpawn(VehicleSpawner& sp, SpawnOptions& o, mod_shop::Shop& shop, bool style_ok, EntityHandle car) {
  const EntityHandle prev = o.previous;
  o.previous = car;
  if (style_ok) {
    if (o.random_style && shop.Unavailable(mod_shop::Need::Paint).empty())
      NativeLog(shop.PaintIndex(car, mod_shop::kColourStride, size_t(std::rand()) % kStyleColours));
    if (o.customized && shop.Unavailable(mod_shop::Need::Parts).empty()) {
      // The standard-parts shop that serves this car (11 cars, 16 bikes); never another shop's parts.
      const mod_shop::CarView v = shop.View(car);
      const int standard = mod_shop::StandardShopFor(v.served);
      if (!v.catalog)
        NativeLog("mod shop: Spawn customized: the part lists are still being read; no parts installed");
      else if (standard < 0)
        NativeLog("mod shop: Spawn customized: no standard-parts shop (11 or 16) serves this car; no parts installed");
      else
        NativeLog(shop.MaxUpgrades(car, standard));
    }
  }
  // from Kerosene (MIT): delete the old car after the new one, never the one I am in
  if (!o.prefs.delete_previous || IsNull(prev) || SameCar(prev, car)) return;
  const EntityHandle me = PlayerPed();
  if (IsNull(me)) return;  // no player: which car is mine is unknown, so the old one stays
  if (SameCar(Call<EntityHandle>(hash::GET_VEHICLE_PED_IS_USING, me, 0), prev)) return;  // a mismatch keeps the car
  if (!Call<bool>(hash::DOES_ENTITY_EXIST, prev)) return;
  sp.Delete(prev);
}

// Script thread: a Spawn Vehicle row. The car is placed in front of the player (PlaceSpawn), so with no player ped
// nothing is spawned.
void MenuSpawn(VehicleSpawner& sp, const std::shared_ptr<SpawnOptions>& o, mod_shop::Shop* shop, bool style_ok,
               size_t index) {
  if (IsNull(PlayerPed())) {
    NativeLog("vehicle spawn: no player ped, so no car is spawned");
    return;
  }
  const leonida_tables::VehicleModel& v = leonida_tables::kVehicles[index];
  sp.Spawn({v.key, PlaceSpawn(v, o->prefs, SpawnSite::Menu)},
           [&sp, o, shop, style_ok](EntityHandle car) { AfterMenuSpawn(sp, *o, *shop, style_ok, car); });
}

// Script thread: spawn a 64-bit model key (Clone last car, Spawn saved car). A key in the catalog is placed like its
// row; any other is placed as a plain car (no class, no flags).
void MenuSpawnKey(VehicleSpawner& sp, const std::shared_ptr<SpawnOptions>& o, mod_shop::Shop* shop, bool style_ok,
                  uint64_t key) {
  if (IsNull(PlayerPed())) {
    NativeLog("vehicle spawn: no player ped, so no car is spawned");
    return;
  }
  leonida_tables::VehicleModel plain{"", key, 0, 0, 0, ""};
  for (const leonida_tables::VehicleModel& v : leonida_tables::kVehicles)
    if (v.key == key) {
      plain = v;
      break;
    }
  sp.Spawn({key, PlaceSpawn(plain, o->prefs, SpawnSite::Menu)},
           [&sp, o, shop, style_ok](EntityHandle car) { AfterMenuSpawn(sp, *o, *shop, style_ok, car); });
}

}  // namespace

void AddVehicleMenu(FeatureRegistry& reg, GarageSlots& garage, mod_shop::Shop* shop_in, VehicleSpawner* spawner,
                    bool approved, bool style_approved) {
  auto st = std::make_shared<VehicleState>();
  mod_shop::Shop* shop = shop_in ? shop_in : &mod_shop::ProcessShop();
  GarageSlots* g = &garage;
  const Path veh{"Vehicle Menu"};
  const Path opt{"Vehicle Menu", "Spawn Options Menu"};
  const Path paint{"Vehicle Menu", "Paint"};
  const Path stance{"Vehicle Menu", "Stance & wheels"};
  const Path extras{"Vehicle Menu", "Extras"};
  const Path funny{"Vehicle Menu", "Funny car"};

  // ---- Spawn ----
  // Leonida: Spawn Vehicle from kVeh (menu 0xF1E30) / kVehClass (menu 0xFA130); Spawn Options vars 0x118fec / 0x1465d0 / 0x118fe8
  // Every spawn row waits for the user's OK (W1), then for the script tasks (PIN / UNPIN found at start).
  VehicleSpawner* sp = spawner ? spawner : &Spawner();
  auto so = std::make_shared<SpawnOptions>();
  const bool tasks = ScriptTasksAvailable();
  const std::string spawn_why = !approved ? std::string(kSpawnAwaitingApproval)
                                : !tasks  ? std::string(kNoScriptTask)
                                          : std::string();
  auto spawn_row = [&spawn_why](RowSpec s) {
    if (!spawn_why.empty()) return Greyed(std::move(s), spawn_why);
    return s;
  };
  ForEachVehicleRow(Path{"Vehicle Menu", "Spawn Vehicle"}, [&](const Path& page, size_t i) {
    RowSpec s = Row(page, VehicleRowLabel(leonida_tables::kVehicles[i]), ItemKind::Action);
    s.apply = [sp, so, shop, style_approved, i](const RowValue&) { MenuSpawn(*sp, so, shop, style_approved, i); };
    reg.Add(spawn_row(std::move(s)));
  });
  reg.Add(Off(Row(veh, "Spawn by name (type it)", ItemKind::Action), "needs on-screen text entry (not ported yet)"));
  {
    // Settings of the next spawn (vehicle_catalog.h PlaceSpawn reads them when a row runs).
    auto pref = [&](const char* label, const char* key, bool SpawnPrefs::*field) {
      RowSpec s = Row(opt, label, ItemKind::Toggle, key);
      s.apply = [so, field](const RowValue& v) { so->prefs.*field = v.on; };
      reg.Add(spawn_row(std::move(s)));
    };
    pref("Spawn inside", "spawnInside", &SpawnPrefs::inside);
    pref("Aircraft spawn in the air", "", &SpawnPrefs::aircraft_in_air);
    pref("Delete previous spawn", "deletePreviousSpawn", &SpawnPrefs::delete_previous);
    // W3 / W4: applied to the new car in AfterMenuSpawn, only once the user OKs them (kSpawnStyleApproved).
    auto style = [&](const char* label, const char* key, bool SpawnOptions::*field, const char* waits) {
      RowSpec s = Row(opt, label, ItemKind::Toggle, key);
      s.apply = [so, field](const RowValue& v) { (*so).*field = v.on; };
      reg.Add(style_approved ? spawn_row(std::move(s)) : Greyed(std::move(s), waits));
    };
    style("Random style", "randomStyle", &SpawnOptions::random_style, kRandomStyleWaits);
    style("Spawn customized", "spawnCustomized", &SpawnOptions::customized, kSpawnCustomizedWaits);
    RowSpec del = Row(opt, "Delete last spawned", ItemKind::Action);
    // This menu's own last car (Task 9): the spawner is shared with the Object Spooner, whose cars its own Remove
    // Entities rows delete, so its last() may be a Spooner car.
    del.apply = [sp, so](const RowValue&) {
      const EntityHandle car = so->previous;
      if (IsNull(car)) {
        NativeLog("vehicle spawn: Nothing spawned yet");  // Leonida's string
        return;
      }
      sp->Delete(car);
      sp->Forget(car);
      so->previous = {};
    };
    reg.Add(spawn_row(std::move(del)));
  }

  // ---- Paint ---- The free mod shop (features/mod_shop.h, docs/mod-shop-map.md): Worldsmith's respray (spawn.rs
  // respray / palette, worldsmith by worldsmithh, GPL-3.0-or-later), live only. A row the shop cannot serve is greyed
  // with the shop's reason; without a car the overlay's mod shop pages grey Colour, Finish and Reset to stock.
  const std::string paint_why = shop->Unavailable(mod_shop::Need::Paint);
  const std::string parts_why = shop->Unavailable(mod_shop::Need::Parts);
  const std::string reset_why = shop->Unavailable(mod_shop::Need::Reset);
  const std::string page_why(kModShopPageReason);
  auto served = [](RowSpec s, const std::string& why) {
    if (why.empty()) return s;
    s.apply = {};  // a greyed row does nothing (and has no apply, like every unavailable row)
    s.tick = {};
    s.engaged = {};
    return Off(std::move(s), why);
  };
  {
    // Colour: the n-th entry of the car's colour table (wrapping; Worldsmith changes every paint value type at
    // once, so primary and secondary are not told apart).
    RowSpec s = Slider(paint, "Colour", 0, 140, 1, 20);
    s.apply = [shop, st](const RowValue& v) {
      NativeLog(shop->PaintIndex(MyCar(*st), mod_shop::kColourStride, size_t(std::max(0.0, v.value))));
    };
    reg.Add(served(std::move(s), paint_why));
  }
  {
    // Finish: the n-th entry of the car's finish table (stride 0x20). The game's order against Leonida's seven
    // names is not known yet (docs/in-game-checks.md).
    RowSpec s = List(paint, "Finish", {"Gloss", "Metallic", "Matte", "Satin", "Matte metallic", "Satin metallic", "Chrome"},
                     0);
    s.apply = [shop, st](const RowValue& v) {
      NativeLog(shop->PaintIndex(MyCar(*st), mod_shop::kFinishStride, v.index));
    };
    reg.Add(served(std::move(s), paint_why));
  }
  {
    // Rainbow paint: Worldsmith's respray to the next colour every painted part has, every 2000 / speed ms (the
    // port's pace: Leonida's own is not extracted). Off leaves the last colour (Reset to stock puts the stock back).
    struct Rainbow {
      int speed = 3;
      int ticks = 0;
      bool painted = false;
    };
    auto rb = std::make_shared<Rainbow>();
    RowSpec on = Row(paint, "Rainbow paint", ItemKind::Toggle, "paintRainbowPaint");
    on.apply = [rb](const RowValue& v) {
      rb->ticks = 0;
      if (!v.on) rb->painted = false;
    };
    on.tick_ms = 100;
    on.tick = [shop, st, rb] {
      if (++rb->ticks < std::max(1, 20 / std::clamp(rb->speed, 1, 10))) return;
      rb->ticks = 0;
      const EntityHandle car = MyCar(*st);
      if (NoCar(car)) return;
      shop->PaintNext(car);
      rb->painted = true;
    };
    on.engaged = [rb] { return rb->painted; };
    reg.Add(served(std::move(on), paint_why));
    RowSpec speed = Slider(paint, "Rainbow speed", 1, 10, 1, 3, "paintRainbowSpeed");
    speed.apply = [rb](const RowValue& v) { rb->speed = std::clamp(int(v.value), 1, 10); };
    reg.Add(served(std::move(speed), paint_why));
  }
  // Leonida's submenus built at run time: the overlay's mod shop pages (features/mod_shop_pages.h) point the
  // placeholders that can work at their pages.
  reg.Add(Off(Row(paint, "Paint types (pearl, flake)", ItemKind::Action), kNoPaintTypes));
  reg.Add(Off(Row(paint, "Respray colours (by name)", ItemKind::Action), paint_why.empty() ? page_why : paint_why));
  reg.Add(Off(Row(paint, "Wraps & liveries (gold)", ItemKind::Action), parts_why.empty() ? page_why : parts_why));
  reg.Add(Off(Row(paint, "Body trim (gold, carbon)", ItemKind::Action), kNoTrim));
  reg.Add(Off(Row(veh, "Customize", ItemKind::Action), parts_why.empty() ? page_why : parts_why));
  reg.Add(Off(Row(veh, "Handling", ItemKind::Action), kDynamic));
  // Vehicle Menu > Drift (drift.h): the PC port's drift page; Extras > Drift mode below is linked with its toggle.
  const std::shared_ptr<DriftState> drift = AddDriftPage(reg);

  // ---- Stance & wheels ----
  struct Range {
    const char* name;
    double min, max;
  };
  for (const Range& r : {Range{"Ride height", -30, 30}, Range{"Camber", -10, 10}, Range{"Track width", -8, 30},
                         Range{"Rim size", -15, 20}, Range{"Wheel size", -8, 15}, Range{"Wheel width", -6, 10}})
    for (const char* side : {"", " front", " rear"})
      reg.Add(Off(Slider(stance, std::string(r.name) + side, r.min, r.max, 1, 0), kNoStance));
  reg.Add(Off(Row(stance, "Wheel design (Customize)", ItemKind::Action), parts_why.empty() ? page_why : parts_why));
  const std::vector<std::string> tints{"Stock",      "None",       "Red",  "Smoked 30%", "Smoked 50%",
                                       "Smoked 70%", "Smoked 90%", "Blue", "Cyan",       "Green",
                                       "Orange",     "Pink",       "Purple", "Yellow"};
  reg.Add(Off(List(stance, "Tail light tint (?)", tints, 0), kNoTint));
  reg.Add(Off(List(stance, "Headlight tint (?)", tints, 0), kNoTint));
  {
    // Reset to stock: everything the mod shop changed on this car back (parts, liveries, wheels, paint).
    RowSpec s = Row(stance, "Reset to stock", ItemKind::Action);
    s.apply = [shop, st](const RowValue&) { NativeLog(shop->ResetToStock(MyCar(*st))); };
    reg.Add(served(std::move(s), reset_why));
  }

  // ---- Quick fixes ----
  // Worldsmith's fix_car (player.rs): fixed, then clean.
  reg.Add(CarAction(veh, "Repair vehicle", st, [](EntityHandle car) {
    Call(hash::SET_VEHICLE_FIXED, car);
    Call(hash::SET_VEHICLE_DIRT_LEVEL, car, 0.0f);
  }));
  {
    // from worldsmith by worldsmithh (toggles.rs): SET_VEHICLE_FIXED on the car in use every slow tick. Off: nothing
    // to restore.
    RowSpec s = Row(veh, "Auto-repair", ItemKind::Toggle, "vehicleAutoRepair");
    auto fix = [st] {
      const EntityHandle car = MyCar(*st);
      if (!NoCar(car)) Call(hash::SET_VEHICLE_FIXED, car);
    };
    s.apply = [fix](const RowValue& v) {
      if (v.on) fix();
    };
    s.tick = fix;
    s.tick_ms = hash::kWsSlowTickMs;
    reg.Add(std::move(s));
  }
  reg.Add(Off(Row(veh, "Repair car (doors, glass)", ItemKind::Action),
              "Leonida does this partial repair through a game function (Part C); no native for it is identified on "
              "this build (Repair vehicle fixes doors and glass too)"));
  reg.Add(Off(Row(veh, "Fix engine", ItemKind::Action),
              "SET_VEHICLE_ENGINE_HEALTH (NativeDB, corroborated) fits, but the health value has no source: Leonida's "
              "argc-3 calls in its repair block pass `?` or `?{0 | 1.0f}` (Part G: menu 0x18ca2, 0x18bfe) and Worldsmith "
              "never sets engine health"));
  // Worldsmith's refuel (toggles.rs REFUEL). The charge of an electric car has no native here.
  reg.Add(CarAction(veh, "Refill fuel & charger", st,
                    [](EntityHandle car) { Call(hash::SET_PETROL_LEVEL_FRACTION, car, 1.0f); }));
  // Worldsmith's flip (toggles.rs FLIP): pitch and roll to 0, heading kept, then onto its wheels.
  reg.Add(CarAction(veh, "Flip upright", st, [](EntityHandle car) {
    const Vector3 rot = Call<Vector3>(hash::GET_ENTITY_ROTATION, car, 2);
    Call(hash::SET_ENTITY_ROTATION, car, Vector3{0, 0, rot.z}, 2, 1);
    Call(hash::SET_VEHICLE_ON_GROUND_PROPERLY, car, 0, 0, 0);
  }));
  // Worldsmith's "Always clean vehicle" (toggles.rs CAR_CLEAN), once.
  reg.Add(CarAction(veh, "Wash", st, [](EntityHandle car) {
    Call(hash::RESET_ALL_VEHICLE_DIRT, car);
    Call(hash::REMOVE_DECALS_FROM_VEHICLE, car);
    for (const uint64_t id : {hash::SET_VEHICLE_DIRT_LEVEL, hash::SET_VEHICLE_MUD_LEVEL, hash::SET_INTERIOR_DIRT_LEVEL,
                              hash::SET_VEHICLE_WET_LEVEL})
      Call(id, car, 0.0f);
  }));

  // ---- Protection ----
  {
    // Worldsmith's "Invincible vehicle" (toggles.rs CAR_GOD): invincible, strong, tyres that do not
    // burst; re-applied every 2 s to the car in use. Off restores the car it protected.
    RowSpec s = Row(veh, "God mode", ItemKind::Toggle, "vehicleGodMode");
    s.apply = [st](const RowValue& v) {
      st->god_on = v.on;
      if (v.on) {
        const EntityHandle car = MyCar(*st);
        if (NoCar(car)) return;
        SetGod(car, true, st->tyres_on);
        st->god = car;
        return;
      }
      const EntityHandle car = Target(*st, st->god);
      st->god = {};
      if (!NoCar(car)) SetGod(car, false, st->tyres_on);
    };
    s.tick = [st] {
      const EntityHandle car = MyCar(*st);
      if (NoCar(car)) return;
      // A new car: let the old one go (its tyres stay bulletproof only while that row holds it).
      if (!NoCar(st->god) && st->god != car && Alive(st->god))
        SetGod(st->god, false, st->tyres_on && st->tyres == st->god);
      SetGod(car, true, st->tyres_on);
      st->god = car;
    };
    s.tick_ms = kReapplyMs;
    reg.Add(std::move(s));
  }
  reg.Add(Off(Row(veh, "No visual damage", ItemKind::Toggle, "noVisualDamage"),
              "SET_VEHICLE_CAN_BE_VISIBLY_DAMAGED (NativeDB, argc 3) fits the label, but Leonida's handler for the row "
              "(Part C ps5:0x6b50df0) has argc 2 at its one call site (menu 0x15ce8): Leonida does it another way, not "
              "identified on this build"));
  reg.Add(Off(Row(veh, "No contact (pass through cars)", ItemKind::Toggle, "vehicleNoContact"), kTodoMap));
  {
    // The tyre part of Worldsmith's CAR_GOD on its own. Shares the tyre native with God mode.
    RowSpec s = Row(veh, "Bulletproof tyres", ItemKind::Toggle, "bulletproofTyres");
    s.apply = [st](const RowValue& v) {
      st->tyres_on = v.on;
      if (v.on) {
        const EntityHandle car = MyCar(*st);
        if (NoCar(car)) return;
        Call(hash::SET_VEHICLE_TYRES_CAN_BURST, car, false);
        st->tyres = car;
        return;
      }
      const EntityHandle car = Target(*st, st->tyres);
      st->tyres = {};
      if (!NoCar(car)) Call(hash::SET_VEHICLE_TYRES_CAN_BURST, car, !st->god_on);
    };
    s.tick = [st] {
      const EntityHandle car = MyCar(*st);
      if (NoCar(car)) return;
      // A new car: the old one's tyres can burst again unless God mode still holds that car.
      if (!NoCar(st->tyres) && st->tyres != car && Alive(st->tyres))
        Call(hash::SET_VEHICLE_TYRES_CAN_BURST, st->tyres, !(st->god_on && st->god == st->tyres));
      Call(hash::SET_VEHICLE_TYRES_CAN_BURST, car, false);
      st->tyres = car;
    };
    s.tick_ms = kReapplyMs;
    reg.Add(std::move(s));
  }
  {
    // Worldsmith's "Infinite fuel" (toggles.rs FUEL): the tank refilled every second. Off: nothing to
    // restore (the tank drains normally again).
    RowSpec s = Row(veh, "Infinite fuel", ItemKind::Toggle, "infiniteFuel");
    s.apply = [st](const RowValue& v) {
      if (!v.on) return;
      const EntityHandle car = MyCar(*st);
      if (!NoCar(car)) Call(hash::SET_PETROL_LEVEL_FRACTION, car, 1.0f);
    };
    s.tick = [st] {
      const EntityHandle car = MyCar(*st);
      if (!NoCar(car)) Call(hash::SET_PETROL_LEVEL_FRACTION, car, 1.0f);
    };
    s.tick_ms = 1000;
    reg.Add(std::move(s));
  }
  reg.Add(Off(Row(veh, "Auto flip", ItemKind::Toggle, "autoFlip"),
              "IS_ENTITY_UPSIDEDOWN (NativeDB, argc 2) fits Leonida's check (ps5:0x6b62940, menu 0x15b77), but Leonida "
              "flips only a car that is also nearly still (a speed read, menu 0x6c9b8, against a threshold in its own "
              "code, read by hand: not a source); without it a car would be flipped mid-roll"));
  reg.Add(Off(Row(veh, "Remove tracker (no police)", ItemKind::Toggle, "vehicleRemoveTracker"), kNoNative));
  reg.Add(Off(Row(veh, "Remove trackers on nearby cars", ItemKind::Action), kNoNative));
  {
    // Partial port of Leonida's row, with Worldsmith's lock step (menu.rs:1449-1456) every 500 ms: the car in use,
    // else the last car; in it, lock (2); on foot, unlock (1) within 3 m, else lock (2). Only sent when the status
    // differs (status > 1 is locked). Leonida's grace period and its distance table are not ported. Off unlocks the
    // cars this session locked, once each.
    RowSpec s = Row(veh, "Lock doors", ItemKind::Toggle, "vehicleLockDoors");
    s.apply = [st](const RowValue& v) {
      if (v.on) return;
      const std::vector<EntityHandle> cars = std::move(st->locked_cars);
      st->locked_cars.clear();
      for (const EntityHandle& car : cars)
        if (Alive(car)) Call(hash::SET_VEHICLE_DOORS_LOCKED, car, 1);
    };
    s.tick = [st] {
      const bool in_car = !NoCar(MyCar(*st));
      const EntityHandle car = CurrentOrLast(*st);
      if (NoCar(car)) return;
      float dist = 0.0f;
      if (!in_car) {
        const EntityHandle ped = PlayerPed();
        if (IsNull(ped)) return;
        const Vector3 a = Call<Vector3>(kGetEntityCoords, ped, 0);
        const Vector3 b = Call<Vector3>(kGetEntityCoords, car, 0);
        dist = std::sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) + (a.z - b.z) * (a.z - b.z));
      }
      const int want = LockValue(in_car, dist);
      const bool locked = Call<uint32_t>(hash::GET_VEHICLE_DOOR_LOCK_STATUS, car) > 1;
      if (locked == (want == 2)) return;
      Call(hash::SET_VEHICLE_DOORS_LOCKED, car, want);
      auto& cars = st->locked_cars;
      if (want == 2) {
        if (std::find(cars.begin(), cars.end(), car) == cars.end()) cars.push_back(car);
      } else {
        cars.erase(std::remove(cars.begin(), cars.end(), car), cars.end());
      }
    };
    s.tick_ms = 500;
    reg.Add(std::move(s));
  }

  // ---- Driving ----
  {
    // Fits Worldsmith's nitrous kit to the car in use (re-applied every 2 s, so a new car gets it);
    // the game's own nitrous button fires it. Off: no native removes the kit, so it stays fitted.
    RowSpec s = Row(veh, "Nitro (fire with L3)", ItemKind::Toggle, "vehicleNitro");
    s.apply = [st](const RowValue& v) {
      if (!v.on) return;
      const EntityHandle car = MyCar(*st);
      if (!NoCar(car)) FitNitrous(car);
    };
    s.tick = [st] {
      const EntityHandle car = MyCar(*st);
      if (!NoCar(car)) FitNitrous(car);
    };
    s.tick_ms = kReapplyMs;
    reg.Add(std::move(s));
  }
  {
    // Worldsmith's "Unlimited nitrous" (toggles.rs NITROUS, run every script tick there): kit fitted,
    // level full. Off: the level drains normally again.
    RowSpec s = Row(veh, "Infinite nitro", ItemKind::Toggle, "vehicleInfiniteNitro");
    auto fill = [st] {
      const EntityHandle car = MyCar(*st);
      if (NoCar(car)) return;
      FitNitrous(car);
      Call(hash::SET_NITROUS_LEVEL, car, 1.0f);
    };
    s.apply = [fill](const RowValue& v) {
      if (v.on) fill();
    };
    s.tick = fill;
    s.tick_ms = 100;
    reg.Add(std::move(s));
  }
  // Worldsmith's boost (toggles.rs BOOST): 45 m/s forward.
  reg.Add(CarAction(veh, "Boost now", st, [](EntityHandle car) { Call(hash::SET_VEHICLE_FORWARD_SPEED, car, 45.0f, 0); }));
  reg.Add(Off(Row(veh, "Jump (L3)", ItemKind::Toggle, "vehicleJump"), kDriving));
  reg.Add(Off(Row(veh, "Flying car (R1 up, R1 twice glides down)", ItemKind::Toggle, "vehicleFlyingCar"), kDriving));
  reg.Add(Off(Slider(veh, "Flying top speed", 50, 500, 25, 200, "vehicleFlyingTopSpeed"), kDriving));
  reg.Add(Off(Row(veh, "No speed cap (over 335 mph)", ItemKind::Toggle, "vehicleNoSpeedCap"), kTodoMap));
  reg.Add(Off(Slider(veh, "R2 boost to (km/h, 0 = off)", 0, 2000, 50, 0, "vehicleR2BoostTo"), kDriving));
  reg.Add(Off(Row(veh, "Stick to ground", ItemKind::Toggle, "vehicleStickToGround"), kTodoMap));
  reg.Add(Off(Row(veh, "Drive in air", ItemKind::Toggle, "vehicleDriveInAir"), kDriving));
  reg.Add(Off(Slider(veh, "Lift car (m)", 0, 100, 5, 0), kTodoMap));
  reg.Add(Off(Row(veh, "Drive on water", ItemKind::Toggle, "vehicleDriveOnWater"), kDriving));
  reg.Add(Off(List(veh, "Speedometer", {"Off", "km/h", "mph"}, 0, "speedometer"),
              "needs an on-screen speedometer (not ported yet)"));

  // ---- Extras ----
  {
    // FREEZE_ENTITY_POSITION (Worldsmith toggles.rs / people.rs) on the car in use, else the last car.
    // Leonida re-applies its Extras when the car changes, so a new car is frozen and the old one let
    // go; on foot the frozen car stays frozen. Off lets the frozen car go.
    RowSpec s = Row(extras, "Freeze vehicle", ItemKind::Toggle);
    s.apply = [st](const RowValue& v) {
      if (v.on) {
        const EntityHandle car = CurrentOrLast(*st);
        if (NoCar(car)) return;
        Freeze(car, true);
        st->frozen = car;
        return;
      }
      const EntityHandle car = Target(*st, st->frozen);
      st->frozen = {};
      if (!NoCar(car)) Freeze(car, false);
    };
    s.tick = [st] {
      const EntityHandle car = MyCar(*st);
      if (!NoCar(car) && car != st->frozen) {
        if (Alive(st->frozen)) Freeze(st->frozen, false);
        Freeze(car, true);
        st->frozen = car;
      } else if (!NoCar(car) || Alive(st->frozen)) {
        Freeze(st->frozen, true);
      }
    };
    s.tick_ms = kReapplyMs;
    reg.Add(std::move(s));
  }
  {
    // Car on fire (Task 4, NativeDB; see SetAlight): the car in use is set alight unless it burns already; Leonida
    // applies it again only when the car changes, so the tick looks at a new car in use once, sets it alight unless
    // it burns already, and leaves the old one burning. Only a car the port set alight (START_ENTITY_FIRE sent) is
    // tracked. Off: STOP_ENTITY_FIRE (car, 0, 0) to the car the port last set alight, only if that car still exists;
    // otherwise (none lit, or it is gone) no call, and never to a car that was burning already.
    RowSpec s = Row(extras, "Car on fire", ItemKind::Toggle);
    s.apply = [st](const RowValue& v) {
      if (v.on) {
        const EntityHandle car = MyCar(*st);
        if (!NoCar(car)) LightCarInUse(*st, car);
        return;
      }
      st->fire_seen = {};
      if (!st->fire_set) return;
      const EntityHandle car = st->fire;
      st->fire = {};
      st->fire_set = false;
      if (Alive(car)) Call(hash::STOP_ENTITY_FIRE, car, kStopFireArg, kStopFireArg);
    };
    s.tick = [st] {
      const EntityHandle car = MyCar(*st);
      if (NoCar(car) || car == st->fire_seen) return;
      LightCarInUse(*st, car);
    };
    s.tick_ms = kReapplyMs;
    reg.Add(std::move(s));
  }
  {
    // Keep engine on (Task 4, NativeDB + Worldsmith; see HoldEngine): the car in use keeps its engine running when
    // the player leaves it, and the engine is switched on; a new car in use gets the same on the tick (Leonida applies
    // it when the car changes). Off: SET_VEHICLE_KEEP_ENGINE_ON_WHEN_ABANDONED (car, 0) to the car it last held, only
    // if this session held one and that car still exists (as Car on fire's Off); never to a car it did not hold.
    RowSpec s = Row(extras, "Keep engine on", ItemKind::Toggle, "extrasKeepEngineOn");
    s.apply = [st](const RowValue& v) {
      if (v.on) {
        const EntityHandle car = MyCar(*st);
        if (NoCar(car)) return;
        HoldEngine(car);
        st->engine = car;
        st->engine_set = true;
        return;
      }
      if (!st->engine_set) return;
      const EntityHandle car = st->engine;
      st->engine = {};
      st->engine_set = false;
      if (Alive(car)) Call(hash::SET_VEHICLE_KEEP_ENGINE_ON_WHEN_ABANDONED, car, false);
    };
    s.tick = [st] {
      const EntityHandle car = MyCar(*st);
      if (NoCar(car) || car == st->engine) return;
      HoldEngine(car);
      st->engine = car;
      st->engine_set = true;
    };
    s.tick_ms = kReapplyMs;
    reg.Add(std::move(s));
  }
  reg.Add(DriftExtrasRow(drift, extras));  // var 0x182494: one value with Vehicle Menu > Drift > Drift mode
  reg.Add(Off(Row(extras, "Instant stop (L2+X)", ItemKind::Toggle, "extrasInstantStop"), kDriving));
  reg.Add(Off(List(extras, "Car weapons (hold R3)", {"Off", "MG", "Grenade", "Rocket", "Flare", "Bombs (aircraft)"}, 0,
                   "extrasCarWeapons"),
              kTodoMap));
  reg.Add(Off(Row(extras, "Hydraulics (L1 + stick)", ItemKind::Toggle, "extrasHydraulics"), kTodoMap));
  reg.Add(Off(Row(extras, "Collision bomb", ItemKind::Toggle), kNoNative));
  reg.Add(Off(CrossAction(List(extras, "Trick (in a car, X runs it)",
                   {"Kickflip", "Backflip", "Bunny hop", "360 spin", "Launch", "Front flip", "Slingshot"}, 0)),
              kDriving));
  reg.Add(Off(List(extras, "Speed limiter (my car)", {"Off", "30 km/h", "50 km/h", "80 km/h", "120 km/h", "160 km/h"}, 0,
                   "extrasSpeedLimiter"),
              kNoNative));
  {
    // Worldsmith's autopilot (car.rs:107-131). On: the waypoint (spawn.rs waypoint), its ground z from
    // 1000 m (spawn.rs ground_z, 0 without a hit), then TASK_VEHICLE_DRIVE_TO_DESTINATION on the player
    // and the car in use with Worldsmith's speed, style and constants. Off: CLEAR_PED_TASKS (ped, 1, 0)
    // with Worldsmith's four slots (the map's argc is 3; project rule: Worldsmith's extra trailing slot is
    // passed), only if the drive was started. No waypoint or no car: nothing starts (logged).
    RowSpec s = Row(extras, "Auto-drive to waypoint (driver)", ItemKind::Toggle);
    s.apply = [st](const RowValue& v) {
      if (!v.on) {
        if (!st->autopilot) return;
        st->autopilot = false;
        const EntityHandle ped = PlayerPed();
        if (!IsNull(ped)) Call(hash::CLEAR_PED_TASKS, ped, 1, 0);
        NativeLog("autopilot off");
        return;
      }
      if (st->autopilot) return;
      const std::optional<Vector3> wp = WaypointXY();
      if (!wp) {
        NativeLog(std::string("autopilot: ") + std::string(kNoWaypoint));
        return;
      }
      const float z = GroundZ(wp->x, wp->y, kProbeFromZ).value_or(0.0f);
      const EntityHandle ped = PlayerPed();
      if (IsNull(ped)) return;
      const EntityHandle car = MyCar(*st);
      if (NoCar(car)) {
        NativeLog("autopilot: get in a car first");
        return;
      }
      Call(hash::TASK_VEHICLE_DRIVE_TO_DESTINATION, ped, car, Vector3{wp->x, wp->y, z}, hash::kAutopilotSpeed,
           hash::kAutopilotStyle, 1, 4.0f, 5.0f, 0, 0);
      st->autopilot = true;
      char buf[96];
      std::snprintf(buf, sizeof buf, "autopilot: driving you to the waypoint %.0f, %.0f", double(wp->x), double(wp->y));
      NativeLog(buf);
    };
    s.engaged = [st] { return st->autopilot; };
    reg.Add(std::move(s));
  }
  reg.Add(Off(List(extras, "R1 stunt (hold R1)", {"Off", "Wheelie", "Stoppie", "Two wheels L", "Two wheels R"}, 0,
                   "extrasR1Stunt"),
              kDriving));
  reg.Add(Off(Row(extras, "Spin", ItemKind::Toggle), kDriving));
  {
    // from worldsmith by worldsmithh (car.rs:75-88 hazards): both sides on (SET_VEHICLE_INDICATOR_LIGHTS side 0 and 1),
    // re-sent every 2 s to the car in use. Off, or a switch away from Hazards, darkens the car it lit. Which side
    // index is left is not identified on this build, so Left and Right log that and send nothing.
    RowSpec s = List(extras, "Indicators", {"Off", "Hazards", "Left", "Right"}, 0, "extrasIndicators");
    auto light = [](EntityHandle car, bool on) {
      for (int side : {0, 1}) Call(hash::SET_VEHICLE_INDICATOR_LIGHTS, car, side, on);
    };
    s.apply = [st, light](const RowValue& v) {
      st->indicators = v.index;
      if (v.index == 1) {
        const EntityHandle car = MyCar(*st);
        if (NoCar(car)) return;
        light(car, true);
        st->lit_car = car;
        return;
      }
      if (!NoCar(st->lit_car)) {
        const EntityHandle car = st->lit_car;
        st->lit_car = {};
        if (Alive(car)) light(car, false);
      }
      if (v.index >= 2) NativeLog("indicators: which side index is left is not identified on this build");
    };
    s.tick = [st, light] {
      if (st->indicators != 1) return;
      const EntityHandle car = MyCar(*st);
      if (NoCar(car)) return;
      if (!NoCar(st->lit_car) && st->lit_car != car && Alive(st->lit_car)) light(st->lit_car, false);
      light(car, true);
      st->lit_car = car;
    };
    s.tick_ms = kReapplyMs;
    reg.Add(std::move(s));
  }
  reg.Add(Off(Row(extras, "Siren", ItemKind::Toggle, "extrasSiren"), kNoNative));
  reg.Add(Off(Row(extras, "Mute siren", ItemKind::Toggle, "extrasMuteSiren"), kNoNative));
  {
    // Leonida's See-through (Part C: alpha (100 - p) * 255 / 100) with Worldsmith's alpha natives
    // (toggles.rs "See-through me"): SET_ENTITY_ALPHA (car, alpha, 0); Off resets the car's alpha.
    // Re-applied every 2 s so the car in use follows; the old car is reset.
    RowSpec s = List(extras, "See-through", {"Off", "25 %", "50 %", "75 %", "90 %"}, 0, "extrasSeeThrough");
    s.apply = [st](const RowValue& v) {
      st->see_through = v.index;
      if (v.index != 0) {
        const EntityHandle car = MyCar(*st);
        if (NoCar(car)) return;
        Call(hash::SET_ENTITY_ALPHA, car, SeeThroughAlpha(v.index), 0);
        st->alpha = car;
        return;
      }
      const EntityHandle car = Target(*st, st->alpha);
      st->alpha = {};
      if (!NoCar(car)) Call(hash::RESET_ENTITY_ALPHA, car);
    };
    s.tick = [st] {
      const EntityHandle car = MyCar(*st);
      if (NoCar(car)) return;
      if (!NoCar(st->alpha) && st->alpha != car && Alive(st->alpha)) Call(hash::RESET_ENTITY_ALPHA, st->alpha);
      Call(hash::SET_ENTITY_ALPHA, car, SeeThroughAlpha(st->see_through), 0);
      st->alpha = car;
    };
    s.tick_ms = kReapplyMs;
    reg.Add(std::move(s));
  }
  {
    // Next seat (Task 4, NativeDB + Worldsmith; see NextFreeSeat): the player moves at once to the next free seat of
    // the car in use. No car, no free seat, or the player not in a seat: nothing moves (the last two are logged, as
    // Last used vehicle logs its failures). Partial port: Leonida's ps5:0x6c3ee80 (ped, 51, seat != driver) call
    // before the move (menu 0x3f7de -> 0x5eb86) is not ported (native not identified; see NextFreeSeat).
    RowSpec s = Row(extras, "Next seat", ItemKind::Action);
    s.apply = [st](const RowValue&) {
      const EntityHandle car = MyCar(*st);
      if (NoCar(car)) return;
      const EntityHandle ped = PlayerPed();
      if (IsNull(ped)) return;
      const char* why = nullptr;
      if (const std::optional<uint32_t> seat = NextFreeSeat(ped, car, &why)) {
        Call(hash::SET_PED_INTO_VEHICLE, ped, car, *seat);
      } else {
        NativeLog(why);
      }
    };
    reg.Add(std::move(s));
  }
  reg.Add(Off(Row(extras, "Shuffle seat (animated)", ItemKind::Action),
              "TASK_SHUFFLE_TO_NEXT_VEHICLE_SEAT (NativeDB, argc 5) matches Leonida's argc-5 call (menu 0x45407), but "
              "its last argument has no source: Leonida passes `?{0 | -1}` (Part G) where NativeDB names it "
              "useAlternateShuffle"));
  reg.Add(Off(List(extras, "Carry nearest car", {"Off", "Tow behind", "On my roof", "On the forks"}, 0), kNoNative));
  reg.Add(Off(Row(extras, "Last car: come to me", ItemKind::Action),
              "Worldsmith brings the car with a game teleport function at a hard-coded address; no native for it is "
              "identified on this build"));
  {
    // from vicehook (MIT, Ethan Aldrich): the car's whole 64-bit model key. The last car is the one in use, else the
    // last one used that still exists.
    RowSpec s = Row(extras, "Clone last car (model)", ItemKind::Action);
    s.apply = [sp, so, shop, style_approved, st](const RowValue&) {
      const EntityHandle car = CurrentOrLast(*st);
      if (NoCar(car)) {
        NativeLog("vehicle spawn: no last car to clone");
        return;
      }
      const uint64_t key = Call<uint64_t>(hash::GET_ENTITY_MODEL, car);
      if (key != 0) MenuSpawnKey(*sp, so, shop, style_approved, key);
    };
    reg.Add(spawn_row(std::move(s)));
  }

  // ---- Tuning & look ----
  reg.Add(Off(Row(veh, "Max performance", ItemKind::Toggle, "vehicleMaxPerformance"), kTuning));
  reg.Add(Off(Row(veh, "Max out nearby cars (chrome)", ItemKind::Action), kTuning));
  reg.Add(Off(List(veh, "Max out look", {"Chrome paint", "Chrome (shop)", "Chrome wrap", "Gold wrap"}, 0), kTuning));
  reg.Add(Off(Row(veh, "All parts (modded)", ItemKind::Toggle, "vehicleAllParts"), kTuning));
  reg.Add(Off(List(veh, "Neon underglow",
                   {"Off", "Red", "Green", "Blue", "Pink", "Purple", "White", "Cyan", "Yellow", "Orange", "Rainbow"}, 0,
                   "vehicleNeonUnderglow"),
              kTuning));
  {
    // SET_VEHICLE_DIRT_LEVEL (Worldsmith: 0.0 clean ... 1.0 filthy) at Dirt (%) / 100.
    RowSpec s = Slider(veh, "Dirt (%)", 0, 100, 10, 0);
    s.apply = [st](const RowValue& v) {
      const EntityHandle car = MyCar(*st);
      if (!NoCar(car)) Call(hash::SET_VEHICLE_DIRT_LEVEL, car, float(v.value / 100.0));
    };
    reg.Add(std::move(s));
  }
  {
    // SET_VEHICLE_LIGHTS (car.rs LIGHTS: 0 game, 1 off, 2 on): Leonida's Auto / Off / On are exactly
    // those values. Re-applied every 2 s so a new car follows; Auto hands the lights back to the game.
    RowSpec s = List(veh, "Lights", {"Auto", "Off", "On"}, 0, "vehicleLights");
    s.apply = [st](const RowValue& v) {
      st->lights = v.index;
      if (v.index != 0) {
        const EntityHandle car = MyCar(*st);
        if (NoCar(car)) return;
        Call(hash::SET_VEHICLE_LIGHTS, car, uint32_t(v.index));
        st->lit = car;
        return;
      }
      const EntityHandle car = Target(*st, st->lit);  // Auto: the car it forced, else the car in use
      st->lit = {};
      if (!NoCar(car)) Call(hash::SET_VEHICLE_LIGHTS, car, 0);
    };
    s.tick = [st] {
      const EntityHandle car = MyCar(*st);
      if (NoCar(car)) return;
      if (!NoCar(st->lit) && st->lit != car && Alive(st->lit)) Call(hash::SET_VEHICLE_LIGHTS, st->lit, 0);
      Call(hash::SET_VEHICLE_LIGHTS, car, uint32_t(st->lights));
      st->lit = car;
    };
    s.tick_ms = kReapplyMs;
    reg.Add(std::move(s));
  }
  {
    // Worldsmith's doors (car.rs): SET_VEHICLE_DOOR_OPEN (car, d, 0, 0), d = 0..5 for all; Door (0 =
    // all) picks one (door n = index n - 1). Off: SET_VEHICLE_DOORS_SHUT (car, 0).
    RowSpec s = Row(veh, "Open doors", ItemKind::Toggle);
    s.apply = [st](const RowValue& v) {
      if (v.on) {
        const EntityHandle car = MyCar(*st);
        if (NoCar(car)) return;
        OpenDoors(car, st->door);
        st->doors = car;
        return;
      }
      const EntityHandle car = Target(*st, st->doors);
      st->doors = {};
      if (!NoCar(car)) Call(hash::SET_VEHICLE_DOORS_SHUT, car, 0);
    };
    reg.Add(std::move(s));
  }
  {
    RowSpec s = Slider(veh, "Door (0 = all)", 0, 8, 1, 0, "vehicleDoor");
    s.apply = [st](const RowValue& v) { st->door = int(v.value); };  // a setting for Open doors
    reg.Add(std::move(s));
  }
  reg.Add(Off(CrossAction(List(veh, "Door", {"Open", "Shut", "Break off"}, 0)),
              "SET_VEHICLE_DOOR_SHUT and SET_VEHICLE_DOOR_BROKEN (NativeDB, argc 4) fit Shut and Break off, but their "
              "BOOL (shut at once, delete the door) has no source: Leonida's call (menu 0x452da) takes its native and "
              "arguments from a table Part G does not resolve, and Worldsmith calls neither"));
  reg.Add(Off(CrossAction(List(veh, "All windows", {"Roll down", "Roll up", "Smash", "Remove glass"}, 0)),
              "only Remove glass has a trusted native (REMOVE_VEHICLE_WINDOW); rolling windows down or up has only "
              "untrusted NativeDB entries and smashing them none, and Leonida takes each call's native from a table "
              "(menu 0x45172, Part G `?`)"));

  // ---- Funny car ----
  reg.Add(Off(List(funny, "Disguise",
                   {"Bike ramp", "Bowling ramp", "Shipping container", "Giant tyre", "Hay bale", "Dumpster", "Sofa",
                    "Piano", "Portable toilet", "Coffin", "Shopping cart", "Dinghy"},
                   0),
              "needs props attached to the car; Worldsmith creates props through game functions at hard-coded "
              "addresses"));
  reg.Add(Off(Slider(funny, "Height (m)", -100, 300, 10, 50), kNoNative));
  reg.Add(Off(Row(funny, "Disguise my car", ItemKind::Toggle), kNoNative));
  reg.Add(Off(Row(veh, "Alarm", ItemKind::Toggle), kNoNative));

  // ---- Garage (saved cars) ----
  // The slots are in memory only; config/garage.cfg is not read or written on PC (Task 9b, vehicle.h).
  reg.Add(Off(Row(veh, "Make personal vehicle", ItemKind::Action),
              "Worldsmith makes a car the player's own through game functions at hard-coded addresses; no native for "
              "it is identified on this build"));
  {
    RowSpec s = Slider(veh, "Garage slot", 1, GarageSlots::kSlots, 1, 1);
    s.apply = [g](const RowValue& v) { g->Select(int(v.value)); };
    reg.Add(std::move(s));
  }
  {
    RowSpec s = Row(veh, "In this slot", ItemKind::Info);
    s.info = [g] { return g->SlotText(); };
    reg.Add(std::move(s));
  }
  {
    // The car's model (GET_ENTITY_MODEL, Worldsmith toggles.rs / body.rs) into the selected slot.
    RowSpec s = Row(veh, "Save current car here", ItemKind::Action);
    s.apply = [st, g](const RowValue&) {
      const EntityHandle car = MyCar(*st);
      if (NoCar(car)) return;
      // from vicehook (MIT, Ethan Aldrich): the whole key
      const uint64_t model = Call<uint64_t>(hash::GET_ENTITY_MODEL, car);
      if (model != 0) g->Save(model);
    };
    reg.Add(std::move(s));
  }
  {
    RowSpec s = Row(veh, "Spawn saved car", ItemKind::Action);
    s.apply = [sp, so, shop, style_approved, g](const RowValue&) {
      const std::optional<uint64_t> key = g->At(g->Selected());
      if (!key) {
        NativeLog("Empty");
        return;
      }
      MenuSpawnKey(*sp, so, shop, style_approved, *key);
    };
    reg.Add(spawn_row(std::move(s)));
  }
  {
    RowSpec s = Row(veh, "Clear this slot", ItemKind::Action);
    s.apply = [g](const RowValue&) { g->Clear(); };
    reg.Add(std::move(s));
  }
  {
    RowSpec s = Row(veh, "Garage file", ItemKind::Info);
    s.info = &GarageFileText;
    reg.Add(std::move(s));
  }

  // ---- Destruction ----
  // Worldsmith's engine switch (car.rs engine()) turning it off: (car, 0, 1, 1).
  reg.Add(CarAction(veh, "Kill engine", st, [](EntityHandle car) { Call(hash::SET_VEHICLE_ENGINE_ON, car, 0, 1, 1); }));
  reg.Add(CarAction(veh, "Empty fuel", st, [](EntityHandle car) { Call(hash::SET_PETROL_LEVEL_FRACTION, car, 0.0f); }));
  reg.Add(Off(Row(veh, "Burst tyres", ItemKind::Action),
              "Worldsmith only sets whether tyres can burst; no tyre-burst native is identified on this build"));
  reg.Add(Off(Row(veh, "Destroy body", ItemKind::Action),
              "SET_VEHICLE_BODY_HEALTH (NativeDB, corroborated) fits, but the value has no source: Leonida's argc-3 "
              "call linked to the row (menu 0x1825b, also linked to Burst tyres) passes `?{0 | 1.0f}` (Part G)"));
  {
    // Worldsmith's explosion (world.rs nuke: ADD_EXPLOSION (at, 55, 10.0, 1, 0, 1.0)), once, at the
    // car in use or the last car.
    RowSpec s = Row(veh, "Explode vehicle", ItemKind::Action);
    s.apply = [st](const RowValue&) {
      const EntityHandle car = CurrentOrLast(*st);
      if (NoCar(car)) return;
      const Vector3 at = Call<Vector3>(kGetEntityCoords, car, 0);
      Call(hash::ADD_EXPLOSION, at, hash::kExplosionType, hash::kExplosionScale, 1, 0, 1.0f);
    };
    reg.Add(std::move(s));
  }
}

}  // namespace leonida::features
