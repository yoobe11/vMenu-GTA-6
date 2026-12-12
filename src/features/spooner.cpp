// SPDX-License-Identifier: GPL-3.0-or-later
// Task 8d: the Object Spooner Menu. Labels and order from the v0.6 menu (Task 2's menu tree);
// ranges, defaults and options from the menu's own records in the v0.6 menu image; config keys from
// CONFIG.md (docs/leonida-features.md Part C). Spawning, deleting and the journal follow Worldsmith
// (worldsmith by worldsmithh, GPL-3.0-or-later; people.rs create / valid_ped / delete, spawn.rs
// journal); see spooner.h.
#include "spooner.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <memory>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include "hashes.h"
#include "invoke.h"
#include "leonida_tables/models.h"
#include "model_pages.h"
#include "native_queue.h"
#include "rows.h"
#include "script_task.h"
#include "spawn.h"
#include "xml_community.h"

namespace leonida::features {

namespace {

std::string Hex16(uint64_t v) {
  char buf[24];
  std::snprintf(buf, sizeof buf, "%016llx", static_cast<unsigned long long>(v));
  return buf;
}

bool Exists(EntityHandle h) { return !IsNull(h) && Call<bool>(hash::DOES_ENTITY_EXIST, h); }

}  // namespace

// ---- spawn-journal.txt ----

SpawnJournalFile::SpawnJournalFile(std::filesystem::path path, uintmax_t max_bytes)
    : path_(std::move(path)), max_bytes_(max_bytes) {}

void SpawnJournalFile::SetPath(std::filesystem::path path) {
  std::lock_guard lock(mutex_);
  path_ = std::move(path);
}

std::filesystem::path SpawnJournalFile::path() const {
  std::lock_guard lock(mutex_);
  return path_;
}

void SpawnJournalFile::Append(std::string_view line) {
  try {
    std::lock_guard lock(mutex_);
    if (path_.empty()) return;
    std::error_code ec;
    const uintmax_t size = std::filesystem::file_size(path_, ec);
    if (!ec && size > 0 && size + line.size() + 1 > max_bytes_) {
      std::filesystem::path old = path_;
      old.replace_filename(path_.stem().wstring() + L".old" + path_.extension().wstring());
      std::filesystem::rename(path_, old, ec);  // replaces an older .old file
      if (ec) std::filesystem::remove(path_, ec);
    }
    std::ofstream out(path_, std::ios::binary | std::ios::app);
    out << line << '\n';
    out.flush();
  } catch (...) {
    // A journal line is diagnosis only: never let it stop a spawn.
  }
}

void SpawnJournalFile::Try(uint64_t model) { Append("try " + Hex16(model)); }
void SpawnJournalFile::Ok(uint64_t model) { Append("ok " + Hex16(model)); }

SpawnJournalFile& SpawnJournal() {
  static SpawnJournalFile f;
  return f;
}

void SetSpawnJournalPath(std::filesystem::path path) { SpawnJournal().SetPath(std::move(path)); }

// ---- the ped backend ----

PedBackend WorldsmithPedBackend(ScriptTasks& tasks) {
  PedBackend b;
  // people.rs:182-184 valid_ped: IS_MODEL_VALID and IS_MODEL_A_PED, each (model).
  b.valid = [](uint64_t model) {
    return Call<bool>(hash::IS_MODEL_VALID, model) && Call<bool>(hash::IS_MODEL_A_PED, model);
  };
  // people.rs:204-219 create, with the caller's setup (none for the spooner, as spawn_story calls it).
  b.create = [&tasks](uint64_t model, Vector3 at, float heading, PedSetupFn setup,
                      std::function<void(EntityHandle)> done) {
    features::SpawnPed(tasks, model, at, heading, std::move(setup), std::move(done));
  };
  return b;
}

// ---- the spooner ----

ObjectSpooner::ObjectSpooner(ScriptTasks& tasks, PedBackend backend, ClockFn now, NotifyFn notify, LineFn journal,
                             VehicleSpawner* vehicles)
    : tasks_(tasks),
      backend_(std::move(backend)),
      now_(std::move(now)),
      notify_(std::move(notify)),
      journal_(std::move(journal)),
      vehicles_(vehicles) {}

void ObjectSpooner::Say(std::string_view text) const {
  if (notify_) notify_(text);
}

bool ObjectSpooner::busy() const { return busy_ && now_() < deadline_ && tasks_.Generation() == tasks_gen_; }

PedSpawnResult ObjectSpooner::SpawnPed(uint64_t model, SpawnKind kind, Vector3 at, float heading, PedSetupFn setup,
                                       std::function<void(EntityHandle)> made) {
  if (!backend_.complete()) {
    Say(kNoScriptTask);
    return PedSpawnResult::Unavailable;
  }
  if (busy()) {
    Say(kPedStillSpawning);
    return PedSpawnResult::Busy;
  }
  if (!backend_.valid(model)) {
    Say(kPedNotValid);
    return PedSpawnResult::Invalid;
  }
  busy_ = true;
  deadline_ = now_() + kTimeoutMs;
  tasks_gen_ = tasks_.Generation();
  const uint64_t id = ++spawn_id_;
  const uint64_t gen = gen_;
  if (journal_) journal_("try " + Hex16(model));  // spawn.rs:365
  in_flight_.push_back({id, model});
  backend_.create(model, at, heading, std::move(setup),
                  [this, gen, id, model, kind, made = std::move(made)](EntityHandle ped) {
                    if (gen != gen_) return;  // abandoned (unload): journaled then, the list is gone, nothing is recorded
                    std::erase_if(in_flight_, [id](const InFlight& f) { return !f.car && f.id == id; });
                    if (journal_) journal_("ok " + Hex16(model));  // spawn.rs:367: the create came back
                    if (id == spawn_id_) busy_ = false;  // a late answer from a timed-out spawn leaves the next one alone
                    if (IsNull(ped)) {
                      Say(kPedNotMade);
                      if (made) made({});
                      return;
                    }
                    Record(ped, model, kind);
                    if (freeze_ && kind != SpawnKind::Bodyguard && Exists(ped))
                      Call(hash::FREEZE_ENTITY_POSITION, ped, true);
                    if (made) made(ped);
                  });
  return PedSpawnResult::Started;
}

// Leonida: Spawn Entity Into World > Spawn Vehicle, Towing > Spawn a trailer (CHANGELOG v0.6)
// The car itself is the Vehicle Menu's spawn (spawn.h: from Kerosene (MIT) stream-first and mission entity, from
// vicehook (MIT, Ethan Aldrich) the create block, from worldsmith by worldsmithh the script task); the journal lines are
// Worldsmith's spawn.rs:365-384 journal, as for peds; listing it is the port's (docs/spawn-vehicle-map.md section 5, P).
void ObjectSpooner::SpawnVehicle(VehicleSpawner& spawner, const leonida_tables::VehicleModel& v, SpawnSite site) {
  if (IsNull(PlayerPed())) {  // the car is placed by the player: none, no car
    Say("no player ped, so no car is spawned");
    return;
  }
  vehicles_ = &spawner;  // the spawner that makes a car deletes it
  const uint64_t key = v.key;
  const uint64_t id = ++car_id_;
  const uint64_t gen = gen_;
  const SpawnResult started =
      spawner.Spawn({key, PlaceSpawn(v, SpawnPrefs{}, site)}, [this, gen, id, key](EntityHandle car) {
        if (gen != gen_) return;  // abandoned (unload): journaled then, the list is gone, nothing is recorded
        std::erase_if(in_flight_, [id](const InFlight& f) { return f.car && f.id == id; });
        if (journal_) journal_("ok " + Hex16(key));  // spawn.rs:367: the create came back
        Record(car, key, SpawnKind::Vehicle);
        if (freeze_ && Exists(car)) Call(hash::FREEZE_ENTITY_POSITION, car, true);
      });
  if (started != SpawnResult::Started) return;  // the spawner said why; nothing was created
  // spawn.rs:365: "try" before the create. Spawn only checked the key and asked for the model: the create task starts
  // on a later Pump, after this line.
  if (journal_) journal_("try " + Hex16(key));
  in_flight_.push_back({id, key, true});
}

void ObjectSpooner::Record(EntityHandle handle, uint64_t model, SpawnKind kind) {
  list_.push_back({handle, model, kind});
}

namespace {
bool IsCar(const SpawnedEntity& e) { return e.kind == SpawnKind::Vehicle; }
}  // namespace

// A listed car goes through the vehicle spawn's delete (spawn.h TaskSpawnBackend remove: from worldsmith by worldsmithh
// (spawn.rs script_delete, the people.rs owner-thread pattern) and from Kerosene (MIT) the mission entity first), on a
// thread that owns VEHICLE_TASK; the car is forgotten once that says it is gone.
void ObjectSpooner::DeleteCar(EntityHandle car) {
  if (!vehicles_) {
    Say("spooner: no vehicle spawn to delete a car with; it stays listed");
    return;
  }
  const uint64_t gen = gen_;
  vehicles_->Delete(car, [this, gen, car](bool gone) {
    if (gen != gen_) return;  // unloaded meanwhile: the list is gone
    if (!gone) {
      Say("spooner: a car is still there (or no script that owns the vehicle task ticked); it stays listed");
      return;
    }
    std::erase_if(list_, [car](const SpawnedEntity& e) { return IsCar(e) && e.handle == car; });
    Say("spooner: deleted a car");
  });
}

template <class Pred>
void ObjectSpooner::DeleteWhere(Pred pred, bool last_only) {
  if (std::none_of(list_.begin(), list_.end(), pred)) {
    Say(kNothingSpawned);
    return;
  }
  // Cars first, here on the script thread: a car that is gone already is only forgotten, one that is there goes to
  // DeleteCar. Delete last object stops at the newest listed object that is a ped (the PED_TASK step below takes it)
  // or a car that is still there.
  int cars_gone = 0;
  for (size_t i = list_.size(); i-- > 0;) {
    if (!pred(list_[i])) continue;
    if (!IsCar(list_[i])) {
      if (last_only) break;
      continue;
    }
    const EntityHandle car = list_[i].handle;
    if (!Exists(car)) {
      list_.erase(list_.begin() + std::ptrdiff_t(i));
      ++cars_gone;
      continue;
    }
    DeleteCar(car);
    if (last_only) {
      if (cars_gone) Say("spooner: " + std::to_string(cars_gone) + " car(s) already gone");
      return;
    }
  }
  if (cars_gone) Say("spooner: " + std::to_string(cars_gone) + " car(s) already gone");
  auto ped_pred = [pred](const SpawnedEntity& e) { return !IsCar(e) && pred(e); };
  if (std::none_of(list_.begin(), list_.end(), ped_pred)) return;
  const uint64_t gen = gen_;
  tasks_.OnOwner(
      task_hash::PED_TASK,
      [this, gen, pred, ped_pred, last_only] {
        if (gen != gen_) return;
        int deleted = 0, gone = 0, kept = 0;
        bool car = false;
        for (size_t i = list_.size(); i-- > 0;) {
          // Delete last object takes the newest listed object that is still there when this runs: past a gone ped
          // it may be a car (handed to DeleteCar) or one listed since the row was pressed.
          if (!(last_only ? pred(list_[i]) : ped_pred(list_[i]))) continue;
          const EntityHandle ped = list_[i].handle;
          if (!Exists(ped)) {  // gone already (despawned, deleted by the game): only forgotten
            list_.erase(list_.begin() + std::ptrdiff_t(i));
            ++gone;
            continue;
          }
          if (IsCar(list_[i])) {
            DeleteCar(ped);  // says its own answer
            car = true;
            break;
          }
          // people.rs:598-605 delete.
          EntityHandle e = ped;
          Call(hash::SET_ENTITY_AS_MISSION_ENTITY, e, 1, 1);
          Call(hash::DELETE_PED, &e);
          if (Exists(ped)) {
            ++kept;
          } else {
            list_.erase(list_.begin() + std::ptrdiff_t(i));
            ++deleted;
          }
          if (last_only) break;
        }
        if (car && !gone) return;
        std::string text = "spooner: deleted " + std::to_string(deleted);
        if (gone) text += ", " + std::to_string(gone) + " already gone";
        if (kept) text += ", " + std::to_string(kept) + " still there";
        Say(text);
      },
      [this] { Say("spooner: no script that owns the ped task ticked; nothing deleted"); });
}

namespace {
bool IsObject(const SpawnedEntity& e) { return e.kind != SpawnKind::Bodyguard; }
}  // namespace

void ObjectSpooner::DeleteLast() { DeleteWhere(IsObject, true); }
void ObjectSpooner::DeleteAll() { DeleteWhere(IsObject, false); }
void ObjectSpooner::DeleteEverything() {
  DeleteWhere([](const SpawnedEntity&) { return true; }, false);
}
void ObjectSpooner::DeleteKind(SpawnKind kind) {
  DeleteWhere([kind](const SpawnedEntity& e) { return e.kind == kind; }, false);
}

void ObjectSpooner::DeleteEntities(std::vector<EntityHandle> handles) {
  DeleteWhere(
      [handles = std::move(handles)](const SpawnedEntity& e) {
        return std::find(handles.begin(), handles.end(), e.handle) != handles.end();
      },
      false);
}

void ObjectSpooner::SetFreeze(bool on) {
  freeze_ = on;
  for (size_t i = list_.size(); i-- > 0;) {
    if (!IsObject(list_[i])) continue;  // a guard is the Bodyguard Menu's
    if (!Exists(list_[i].handle)) {
      list_.erase(list_.begin() + std::ptrdiff_t(i));
      continue;
    }
  }
  for (const SpawnedEntity& e : list_)
    if (IsObject(e)) Call(hash::FREEZE_ENTITY_POSITION, e.handle, on);
}

void ObjectSpooner::Abandon() {
  // An unload is not a crash: close each "try" still open so the journal never blames its model.
  for (const InFlight& f : in_flight_)
    if (journal_) journal_("abandoned " + Hex16(f.model));
  in_flight_.clear();
  ++gen_;
  busy_ = false;
  freeze_ = false;
  list_.clear();  // references only: nothing is deleted on unload
}

ObjectSpooner& Spooner() {
  static ObjectSpooner s(
      Tasks(), WorldsmithPedBackend(Tasks()),
      [] {
        return uint64_t(std::chrono::duration_cast<std::chrono::milliseconds>(
                            std::chrono::steady_clock::now().time_since_epoch())
                            .count());
      },
      [](std::string_view text) {
        const std::string t(text);
        NativeLog(t.rfind("spooner: ", 0) == 0 ? t : "spooner: " + t);
      },
      [](std::string_view line) { SpawnJournal().Append(line); }, &Spawner());
  return s;
}

// ---- the menu ----

namespace {

using namespace rows;

const std::string kProps(kPropSpawnUnavailable);
const char* const kTextEntry = "needs on-screen text entry (not ported yet)";
const char* const kNoModels =
    "the typed name would have to be found in Leonida's model list (Peds & animals; Leonida's name search is not "
    "ported)";
// Fix round 1 (Task 7): Leonida's key table at menu 0xea750 (12-byte records, 8-byte key first) holds Worldsmith's
// soldier key 0x3fdca8bfd9f800ae as record 672 (menu 0xec6d0), which points to the same key space; record 672 is
// outside the seven animal categories Leonida uses (category < 7: records 391-651). The blocker is the spawn.
const char* const kNoAnimals =
    "Leonida spawns the animal with its own natives (ps5:0x6cd1e10, ps5:0x6cd0cd0, ps5:0x6badd30), which are not "
    "identified on this build; it picks the model from its own tables (categories at menu 0xfb5e0, 64-bit keys at "
    "menu 0xea750, where Worldsmith's soldier key is record 672, so the key space looks shared), but the animal keys "
    "themselves are not checked against a PC source and no animal model is named in Worldsmith's source (Peds & "
    "animals spawns the listed animals with Worldsmith's CREATE_PED script task, a partial port of its rows only; "
    "this row's random pick from a category is not ported)";
// Task 7 (Part G): Leonida's map icon calls.
const char* const kNoBlip =
    "Leonida adds the icon with ps5:0x6d13090 argc 8 (menu 0x7653, hand-read; four of its arguments not "
    "determined), whose "
    "same-shape entry BLIP_ADD_FOR_ENTITY has a signature the NativeDB marks as differing, and removes it with "
    "ps5:0x6d15090 argc 2 (menu 0x745f), which no NativeDB entry matches (REMOVE_BLIP is argc 1): no sourced undo";
const char* const kNoLeftoverIcons =
    "no Leonida call site is linked for it in the call data (rows.tsv has no link), and Leonida's icon removal "
    "elsewhere, ps5:0x6d15090 argc 2, matches no NativeDB entry (REMOVE_BLIP is argc 1)";

}  // namespace

// Worldsmith's soldier is a row of Leonida's list (docs/leonida-tables.md, "Model keys proven").
static_assert(leonida_tables::kModels[672].model == kSoldierModel);  // "Navy Combat (M)"

void AddObjectSpoonerMenu(FeatureRegistry& reg, ObjectSpooner* sp_in, VehicleSpawner* spawner, bool approved) {
  ObjectSpooner* sp = sp_in ? sp_in : &Spooner();
  VehicleSpawner* vsp = spawner ? spawner : &Spawner();
  const bool tasks = ScriptTasksAvailable();
  const std::string no_tasks(kNoScriptTask);
  // The car rows wait for the user's OK (W1), then for the script tasks, as the Vehicle Menu's (vehicle.cpp).
  const std::string car_why = !approved ? std::string(kSpawnAwaitingApproval) : !tasks ? no_tasks : std::string();
  auto CarRow = [&](const Path& path, size_t i, SpawnSite site) {
    RowSpec s = Row(path, VehicleRowLabel(leonida_tables::kVehicles[i]), ItemKind::Action);
    if (!car_why.empty()) return Off(std::move(s), car_why);  // greyed: no apply
    s.apply = [sp, vsp, i, site](const RowValue&) { sp->SpawnVehicle(*vsp, leonida_tables::kVehicles[i], site); };
    return s;
  };
  const Path root{"Object Spooner Menu"};
  const Path spawn{"Object Spooner Menu", "Spawn Entity Into World"};
  const Path peds{"Object Spooner Menu", "Spawn Entity Into World", "Peds & animals"};
  const Path remove{"Object Spooner Menu", "Remove Entities"};
  const Path extras{"Object Spooner Menu", "Extras"};
  const Path settings{"Object Spooner Menu", "Settings"};
  const Path towing{"Object Spooner Menu", "Towing"};

  // A row that works on the spawned list (or spawns): greyed without script tasks, since then
  // nothing can be spawned and Worldsmith's delete needs a script that owns the ped task.
  auto Action = [&](const Path& path, std::string label, std::function<void()> fn) {
    RowSpec s = Row(path, std::move(label), ItemKind::Action);
    if (!tasks) return Off(std::move(s), no_tasks);
    s.apply = [fn = std::move(fn)](const RowValue&) { fn(); };
    return s;
  };

  // ---- Spawn Entity Into World ----
  // Favourite objects, All objects and Peds & animals are submenus Leonida fills at run time.
  // The object pages stay disabled placeholders; Peds & animals holds Leonida's model list (Task 4).
  reg.Add(Off(Row(spawn, "Favourite objects", ItemKind::Action),
              "Leonida builds this page at run time from its object table (not extracted); " + kProps));
  reg.Add(Off(Row(spawn, "All objects", ItemKind::Action),
              "Leonida builds this page at run time from its object table (not extracted); " + kProps));
  reg.Add(Off(Row(spawn, "Type object name", ItemKind::Action), std::string(kTextEntry) + "; " + kProps));
  // Task 4 (Leonida's tables): Peds & animals is Leonida's page 0x4a (model_pages.h): its 17 model categories, each
  // listing its models, 1,664 rows. Leonida's list replaces the one Worldsmith row, the soldier: Worldsmith's soldier
  // (people.rs:37 SOLDIER, kSoldierModel) is Leonida's model 672, "Navy Combat (M)", in Police & Uniformed Services
  // (151) (static_assert above the menu).
  // What Leonida does with a row (docs/leonida-tables.md section 4): action 0x37 with 0x200000 + model index (menu
  // 0xa17ad-0xa17e0) stores it in the spooner command var 0x146b90 (menu 0xab958); the spooner (menu 0x8f35-0x8f62)
  // takes the key at menu 0xea750 + 12 * index and calls the ped spawn helper menu 0x65d1c, which requests it with
  // ps5:0x6cd1e10 (key, 0), argc 2 (menu 0x65d54); its tick waits with ps5:0x6cd0cd0 (menu 0x65924) and
  // ps5:0x6badd30 (menu 0x659c9), game functions at fixed addresses in between, then makes the ped through menu
  // 0x5d082 / 0x5d11c (menu 0x65dc8, 0x65df2). None of those handlers is identified on PC.
  // PARTIAL PORT (controller ruling R12: Worldsmith's action with Leonida's list): a row is Task 8d's spawn, as the
  // soldier row was: ObjectSpooner::SpawnPed (Worldsmith's people.rs create, CREATE_PED as a script task) with the
  // row's key, after IS_MODEL_VALID / IS_MODEL_A_PED, one at a time and journaled; placed at people.rs spot(p, 0),
  // 3 m along +x with heading 90, z the player's (the ground probe, spawn.rs ground_z, is not ported: Worldsmith's
  // own fallback). Every row records a SpawnKind::Ped, as the soldier did (how Leonida's Remove Entities > Delete
  // spawned animals tells an animal from a ped is not mapped); Delete last / all objects delete them. No native is
  // added.
  ForEachModelRow(peds, [&](const Path& path, size_t i) {
    const uint64_t key = leonida_tables::kModels[i].model;
    reg.Add(Action(path, leonida_tables::kModels[i].label, [sp, key] {
      const EntityHandle me = PlayerPed();
      if (IsNull(me)) return;
      const Vector3 p = Call<Vector3>(kGetEntityCoords, me, 0);
      sp->SpawnPed(key, SpawnKind::Ped, {p.x + 3.0f, p.y, p.z}, 90.0f);
    }));
  });
  reg.Add(Off(Row(spawn, "Type ped / animal name", ItemKind::Action),
              std::string(kTextEntry) +
                  "; the ped would be made with Worldsmith's CREATE_PED script task (ported); " + kNoModels));
  // Leonida: Spawn Entity Into World > Spawn Vehicle, Towing > Spawn a trailer (CHANGELOG v0.6)
  // The Vehicle Menu's 24 class pages and 327 rows (vehicle_catalog.h, Leonida's kVeh / kVehClass), here placed in
  // front of the player and never seated (PlaceSpawn, SpawnSite::Spooner), listed as SpawnKind::Vehicle.
  ForEachVehicleRow(Path{"Object Spooner Menu", "Spawn Entity Into World", "Spawn Vehicle"},
                    [&](const Path& page, size_t i) { reg.Add(CarRow(page, i, SpawnSite::Spooner)); });

  reg.Add(Off(Row(root, "Manage Entity Database", ItemKind::Action),
              "Leonida builds this page at run time from its spooner database of placed entities (not ported); the "
              "PC port keeps only an in-memory list of what it spawned, used by Remove Entities"));

  // ---- Remove Entities ----
  reg.Add(Action(remove, "Delete last object", [sp] { sp->DeleteLast(); }));
  reg.Add(Action(remove, "Delete all objects", [sp] { sp->DeleteAll(); }));
  reg.Add(Action(remove, "Delete spawned animals", [sp] { sp->DeleteKind(SpawnKind::Animal); }));
  reg.Add(Off(Row(remove, "Remove leftover map icons (50 m)", ItemKind::Action), kNoLeftoverIcons));
  // Everything this mod spawned is exactly the spawned list on PC, bodyguards included (Leonida's
  // catch-all, XML_COMMUNITY.md:118-119); the rows above leave the guards to the Bodyguard Menu.
  reg.Add(Action(remove, "Delete everything spawned", [sp] { sp->DeleteEverything(); }));

  // ---- Extras ----
  const std::string bag = "the stash bag is a prop (" + kProps +
                          "); its only link in the call data is low (handler ps5:0x6d15a90, no call site), and "
                          "CREATE_PICKUP, though in the NativeDB, is linked to no Leonida call site";
  reg.Add(Off(Slider(extras, "Cash in bag", 1000, 1000000, 1000, 10000), "the cash for Drop stash bag: " + bag));
  reg.Add(Off(Row(extras, "Drop stash bag", ItemKind::Action), bag));
  reg.Add(Off(List(extras, "Animal", {"Dogs", "Cats", "Birds", "Sea life", "Reptiles", "Farm", "Wild"}, 0),
              kNoAnimals));
  reg.Add(Off(Row(extras, "Spawn animal", ItemKind::Action), kNoAnimals));
  reg.Add(Off(Row(extras, "Raining animals", ItemKind::Toggle), kNoAnimals));
  reg.Add(Off(Slider(extras, "Rain max count", 4, 30, 2, 16), kNoAnimals));

  // ---- Settings ----
  {
    RowSpec s = Row(settings, "Freeze spawned objects", ItemKind::Toggle, "settingsFreezeSpawnedObjects");
    if (tasks) {
      // FREEZE_ENTITY_POSITION (people.rs:724, its "Freeze" action) on every spawned entity; off lets
      // them go (also through ResetAll before unload).
      s.apply = [sp](const RowValue& v) { sp->SetFreeze(v.on); };
      reg.Add(std::move(s));
    } else {
      reg.Add(Off(std::move(s), no_tasks));
    }
  }
  {
    RowSpec s = Row(settings, "Show spawned on map", ItemKind::Toggle, "settingsShowSpawnedOnMap");
    s.init.on = true;  // menu.elf var 0x119034 = 1
    reg.Add(Off(std::move(s), kNoBlip));
  }

  // The XML file pages (Task 9b): the overlay points these rows at its pages (features/xml_community.h), which list
  // the files; their entries stay disabled (props and the vehicle spawn are unavailable on PC).
  reg.Add(Off(Row(root, "Saved maps (XML)", ItemKind::Action), std::string(kXmlPageReason)));
  reg.Add(Off(Row(root, "Saved vehicles (XML)", ItemKind::Action), std::string(kXmlPageReason)));

  // ---- Towing ----
  const char* const kTrailer = "no trailer attach / detach native is identified on this build (Part C TODO-map)";
  reg.Add(Off(Row(towing, "Attach nearest trailer", ItemKind::Action), kTrailer));
  reg.Add(Off(Row(towing, "Detach trailer", ItemKind::Action), kTrailer));
  // Leonida's Trailers class (22, 28 rows) as the page, placed 10 m behind the player (PlaceSpawn, SpawnSite::Trailer);
  // attaching it stays greyed above.
  ForEachVehicleInClass(Path{"Object Spooner Menu", "Towing", "Spawn a trailer"}, kClassTrailers,
                        [&](const Path& page, size_t i) { reg.Add(CarRow(page, i, SpawnSite::Trailer)); });
  for (const char* hook : {"Tow hook", "Tow hook (large)", "Tow hook (small)", "Tow hook (extra small)",
                           "Airport tow bar 1", "Airport tow bar 2"})
    reg.Add(Off(Row(towing, hook, ItemKind::Action), kProps));
}

}  // namespace leonida::features
