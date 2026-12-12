// SPDX-License-Identifier: GPL-3.0-or-later
// The free mod shop: Vehicle Menu > Customize, Paint and Stance & wheels (docs/mod-shop-map.md, the authority).
// Ported from Worldsmith's car-look code (worldsmith by worldsmithh, GPL-3.0-or-later; see CREDITS.md):
// core/src/spawn.rs install_items, install_item, remove_def, rebuild_look, respray, palette, item_defs, appearance,
// liveries, paint_colours, is_live_vehicle, NO_RANDOM_SLOTS; core/src/scriptthread.rs handle_of. Part names: Leonida
// v0.6's own table (LDT1 section 9, leonida_tables/parts.h).
//
// On this build a car's look is a list of item definitions on the car's item component. A part is installed with
// the game's install function (the game replaces the item of the same slot), a slot is emptied with its remove
// function, and the look is rebuilt with its rebuild function. Paint is Worldsmith's respray: the list entry of a
// painted definition is swapped for its sibling definition with the wanted colour (one 8-byte compare-and-swap in
// the car's list: the only memory write, approved by the user for paint only), then the look is rebuilt.
//
// Free: nothing here reads or changes money. Offline: no network, no online feature. Live only: nothing is written
// to the inventory, so the changes last while the car exists and are not part of saved progress (a real purchase is
// very likely an inventory change, which the project keeps greyed; docs/mod-shop-map.md "Does a change stick?").
//
// Threads: a Shop's car methods run on the script thread (inside Pump, through the native queue), where the game
// functions are called. The catalog (which parts fit which model) is read once on a worker thread, read only.
// Pure logic: the game is behind the Game interface (mod_shop_win.cpp is the real one; tests use a fake).
#pragma once
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include <span>

#include "addresses.h"
#include "entity_pools.h"
#include "natives.h"

namespace leonida::features::mod_shop {

// Slot hashes: joaat of plain words (docs/mod-shop-map.md "Slots and names").
inline constexpr uint32_t kLiverySlot = 0x805D8F10;     // "livery" (Worldsmith LIVERY_SLOT)
inline constexpr uint32_t kTrackerSlot = 0x8C570222;    // "tracker" (Worldsmith TRACKER_SLOT)
inline constexpr uint32_t kWheelsSlot = 0x975AC445;     // "wheels"
inline constexpr uint32_t kChassisSlot = 0xD418625E;    // "chassis": the whole look
inline constexpr uint32_t kPlateTextSlot = 0xA622A940;  // "plate_text"
// Worldsmith's NO_RANDOM_SLOTS (spawn.rs): the slots its "Max out upgrades" leaves alone. Customize lists none of
// them but the wheels (Wheel design); Max upgrades touches none of them.
inline constexpr uint32_t kNoRandomSlots[] = {kTrackerSlot, kChassisSlot, 0x57F3C1F7, 0x5F826643, kPlateTextSlot,
                                              0x6E24E5B7,   0x6BB95519,   0x080C1E2A, 0x00000000, 0x93F5716C,
                                              0xD450D996,   kWheelsSlot,  0x6387AEDF};
// A paint value's type (value + 0x10; Worldsmith respray / palette).
inline constexpr uint32_t kPaintValueTypes[] = {0xA16130B6, 0x7ED76B9F, 0x4C440679};
inline constexpr uint64_t kColourStride = 0x38;  // sibling colour values
inline constexpr uint64_t kFinishStride = 0x20;  // sibling finish values
inline constexpr uint64_t kDefStride = 0x80;     // item definitions in the pool
inline constexpr uint32_t kMaxList = 512;        // Worldsmith's bound on a component's list

bool IsNoRandomSlot(uint32_t slot);
// Worldsmith mem.rs ptr_ok (entity_pools.h).
using pools::PtrOk;

// Absolute addresses (game base + the data offset its signature found); 0: not found (logged "missed <name>").
struct Targets {
  uintptr_t item_registry = 0;   // the global holding the item registry pointer
  uintptr_t item_pool = 0;       // the global holding the item pool base
  uintptr_t paint_registry = 0;  // the global holding the paint colour registry pointer
  uintptr_t entity_pools = 0;    // the entity pool array (vehicles: element 2)
  uintptr_t vt_appearance = 0;   // types (vtables) the catalog scan looks for
  uintptr_t vt_catalog1 = 0;
  uintptr_t vt_catalog2 = 0;
  uintptr_t vt_decal = 0;
  uintptr_t vt_modset = 0;
  uintptr_t vt_kit = 0;
  // Game functions whose signature matched.
  bool component = false, install = false, remove = false, rebuild = false, handle = false;
};

// The targets from the resolved signatures (data through their RIP-relative loads, + base). Each one missing is
// logged "mod shop: missed <name>"; only the rows that need it are greyed (Shop::Unavailable).
Targets TargetsFrom(const Addresses& a, std::span<const ScanRegion> regions, uintptr_t base,
                    const std::function<void(std::string_view)>& log);

// The game as the mod shop sees it. Read (fault-safe, any thread) and HandleOf (ENTITY_TO_SCRIPT_HANDLE) come from
// pools::Source; the shop finds its car through pools::EntityPools.
class Game : public pools::Source {
 public:
  // Script thread: the game functions. Each is false / 0 / nullopt if it is not found or faulted.
  virtual uintptr_t ItemComponent(uint32_t entity_id) = 0;
  virtual bool Install(uintptr_t component, uintptr_t def, bool more) = 0;
  virtual bool RemoveSlot(uintptr_t component, uint32_t slot) = 0;
  virtual bool Rebuild(uintptr_t component, uintptr_t vehicle) = 0;
  // Script thread: the game's own REMOVE_VEHICLE_CUSTOM_ITEM (car, item hash), the native its shops take a part off
  // with (docs/mod-shop-rims-map.md Q2): it queues the installed definition whose item hash (+0x20) is `item` for
  // removal, with its child items, and marks the look for update; an item not on the car does nothing. False: the
  // native could not be called (not in the native map, or off the script thread).
  virtual bool RemoveItem(EntityHandle car, uint32_t item) = 0;
  // Script thread: runs `fn` on the script thread in the first Pump at least `ms` from now (never a sleep).
  virtual void After(uint32_t ms, std::function<void()> fn) = 0;
  // Script thread: the paint write. Compare-and-swap of one 8-byte definition pointer in a car's list; false if the
  // entry no longer holds `expected` or is not writable data.
  virtual bool SwapListEntry(uintptr_t at, uintptr_t expected, uintptr_t desired) = 0;
  // Worker thread, read only: hands every committed, readable 8-byte word of the memory around the allocations that
  // hold `samples` (Worldsmith model_data_ranges / scan_model_data) to `f` in chunks (address of words[0], words).
  // Stops when `f` returns false.
  using ChunkFn = std::function<bool(uintptr_t, const uint64_t*, size_t)>;
  virtual void ScanAround(const std::vector<uintptr_t>& samples, const ChunkFn& f) = 0;
  // Script thread, once: a line saying whether this is the game window's thread (Worldsmith's context).
  virtual std::string ThreadNote() { return {}; }
};

// The game's shops (docs/mod-shop-shops-map.md "Shop set format"; offsets found from the game's own parser data
// with SixNG, no game data shipped): a shop set is 6 bytes, read as a u64 and masked; shop n = bit n (0..43).
inline constexpr uint64_t kShopMask = 0x00000FFFFFFFFFFFull;
// The respray slot: its parts (a kit's, on every car) stay on the Paint pages, out of every part list.
inline constexpr uint32_t kRespraySlot = 0x45080836;

// One vehicle record (appearance object) of a model. A model can have several (a police variant has its own).
struct ModelRecord {
  uintptr_t object = 0;          // the appearance object
  std::vector<uint32_t> own;     // +0x28/+0x30, game order
  std::vector<uint32_t> shared;  // parts of its mod sets (+0x38/+0x40) then of its kits' mod sets (+0x48/+0x50),
                                 // game order, no duplicates, none already in `own`
  uint64_t serves = 0, specialist = 0;  // +0xA0, +0xB8, masked
};

// Which parts fit which model, and their definitions (read once).
struct Catalog {
  std::unordered_map<uint32_t, uintptr_t> defs;                // item hash -> definition (item registry)
  std::unordered_map<uint32_t, uint32_t> slot_of;              // item hash -> slot (catalog entries)
  std::unordered_map<uint64_t, std::vector<uint32_t>> models;  // model key -> items that fit it, game order
  std::unordered_set<uint32_t> decals;                         // livery items holding a decal value
  // For the part data dump (Shop::DumpParts): where the catalog entries of each item and each model's appearance
  // object are.
  std::unordered_map<uint32_t, std::vector<uintptr_t>> entries;  // item -> catalog entry objects
  std::unordered_map<uint64_t, uintptr_t> objects;               // model key -> appearance object
  // `models` and `objects` hold a model's first record with own parts. `records` holds every record of it, an empty
  // own list included when the record has shared parts or a shop set (a record with none of them is dropped).
  std::unordered_map<uint64_t, std::vector<ModelRecord>> records;  // model key -> every record, scan order
  std::unordered_map<uint32_t, uint64_t> part_shops;               // item -> key record +0x40, masked (0 if unread)
  size_t modsets = 0, kits = 0, unresolved = 0;                     // for the summary line
};

// The record a car uses: the one whose `own` holds the most of `fitted`; ties: the larger `own`, then the first.
// Null if the model has no record.
const ModelRecord* PickRecord(const Catalog& c, uint64_t model, const std::vector<uint32_t>& fitted);

// Reads the item registry (Worldsmith item_defs). Empty when its targets are missing.
std::unordered_map<uint32_t, uintptr_t> ReadItemDefs(Game& g, const Targets& t);
// The whole catalog (Worldsmith item_defs + appearance + liveries' decal test). Read only; `stop` ends it early.
Catalog BuildCatalog(Game& g, const Targets& t, const std::atomic<bool>* stop, std::string* summary);

struct Option {
  uint32_t item = 0;
  std::string label;    // the row: Leonida's name, the recovered name, or "<slot name> <n>" ("Comet7 Bumf Offr 04a")
  std::string name;     // the game's internal name ("comet7_bumf_offr_04a"), "" when not recovered
  uint64_t shops = 0;   // the shops that sell it (Catalog::part_shops; 0: none, or not read)
  bool decal = false;   // liveries: a decal, not a paint
};
struct Slot {
  uint32_t slot = 0;
  std::string name;
  std::vector<Option> options;  // game order: the record's own parts, then its shared parts
};
// One of the game's shops that sells a car's parts (ShopName; docs/mod-shop-shops-plan.md "Part names").
struct ShopGroup {
  int shop = 0;             // shop number (bit of a shop set, 0..43)
  std::string name;         // "Rideout Customs"
  bool specialist = false;  // the car's specialist shop (ModelRecord::specialist)
  size_t parts = 0;         // the car's listed parts its page lists (PageShops: its own and the standard layer's)
};
struct Colour {
  uint32_t hash = 0;
  std::string label;
};

// Leonida's name of an item (LDT1 section 9), or "" if it has none.
std::string_view PartName(uint32_t item);
// A slot's name: its own word when its hash matches one (bumper_f -> Front bumper; mod_shop_names.h), else the part
// word its options' names share most, else "More parts 0x... (N parts)".
std::string SlotName(uint32_t slot, const std::vector<Option>& options);
// A colour's row label from its paint registry RGB (0xRRGGBB): the nearest plain colour word and the hex value;
// "Colour n" (1-based) when the registry does not have it.
std::string ColourLabel(size_t index, std::optional<uint32_t> rgb);

// The slot of a definition: its key record's u32 at +0xc (Worldsmith remove_def: slot = key), else the catalog's.
uint32_t SlotOfDef(Game& g, const Catalog& c, uintptr_t def);
// Customize's slots for a vehicle record: its own parts, then its shared parts, grouped by slot in game order (first
// seen). Every slot but Worldsmith's NO_RANDOM_SLOTS (the wheels stay) and the respray slot (Paint pages). Options:
// the items of that slot that are in the item registry; damage meshes ("Dmg") are left out. Labels: Leonida's name,
// else the name recovered from the hash (mod_shop_names.h) pretty-printed, else "<slot name> <n>" (n: 1-based among
// the slot's unnamed options); liveries "Livery n".
std::vector<Slot> SlotsFor(Game& g, const Catalog& c, const ModelRecord& r);
// The shops a car's ShopsFor considers: the record's serves-it set, or the union of its own parts' shop sets when
// that is 0 (a car no shop lists, e.g. the Coquette); its specialist shops (+0xB8) always count.
uint64_t ServedBy(const std::vector<Slot>& slots, const ModelRecord& r);
// The car's shops: those of ServedBy that sell at least one of its listed parts themselves; specialist ones first,
// then by number; `parts` = its listed parts the shop's page lists (PageShops: the shop's own and the standard layer's,
// each once).
std::vector<ShopGroup> ShopsFor(const std::vector<Slot>& slots, const ModelRecord& r);
// Max upgrades for one shop: per slot outside NO_RANDOM_SLOTS, the last (top) option whose shop set has `shop`.
// Parts of different shops can exclude each other in the game (a bumper bar replaces the stock bumper), so Max
// upgrades never mixes shops.
std::vector<uint32_t> MaxPicks(const std::vector<Slot>& slots, int shop);
// The standard-parts shop a car is served by (`served`: CarView::served), for Max upgrades on a spawned car
// (vehicle.cpp, W4): 11 "Any car shop (standard parts)" if it serves the car, else 16 "Any bike shop (standard
// parts)", else -1 (none).
int StandardShopFor(uint64_t served);
// The shops whose parts the page of `shop` lists (Ruling R16b, 2026-12-13: the game's car shops also sell the standard
// parts; the user saw Transmission 2 and 3 in a specialist shop): `shop` and the car's standard layer
// (StandardShopFor(served)), as a shop set. Only `shop` when it is a standard row itself (11 or 16: neither merges the
// other) or the car has no standard layer; 0 for a number out of range. Max upgrades does not use it (MaxPicks: the shop's own parts only).
uint64_t PageShops(int shop, uint64_t served);

// What the pages show for the car in use (a copy for the overlay thread).
struct CarView {
  bool car = false;      // the player is in a car the shop found
  std::string why;       // no car, or why the pages cannot work for it now
  bool catalog = false;  // the part lists are read (Customize, Wheel design, Wraps & liveries can list parts)
  uint64_t model = 0;
  std::vector<Slot> slots;                // Customize (the chosen record's parts, game order)
  std::map<uint32_t, uint32_t> fitted;    // slot -> item on the car now
  std::map<uint32_t, uint32_t> stock;     // slot -> item before the menu's first change (the car now if none)
  std::vector<Colour> colours;            // Respray colours: the car's colour table
  std::vector<ShopGroup> shops;           // the car's shops (ShopsFor): Max upgrades rows, one per shop
  uint64_t served = 0;                    // the shop set ShopsFor used (ServedBy)
  bool changed = false;                   // the menu changed this car since it was stock
};

// Rows the shop can serve, decided once from the targets found (each greyed with its reason otherwise).
enum class Need { Parts, Stock, Paint, Reset };

// How long after a game remove (Game::RemoveItem) Stock and Reset re-read the car's list (Worldsmith custom.rs `put`).
inline constexpr uint32_t kRemoveCheckMs = 250;

class Shop {
 public:
  using LogFn = std::function<void(std::string_view)>;

  // Lets go of a worker still running without a join: at process exit Windows has ended it already (core/dll_exit.h);
  // CoreStop joins it first (Stop) on an unload or a hot reload.
  ~Shop();
  // Before the menus are built. A null game, or targets missing, leaves the rows that need them greyed.
  void Attach(std::shared_ptr<Game> g, const Targets& t, LogFn log);
  // "" if the rows of this kind can work, else why not (for the greyed rows).
  std::string Unavailable(Need n) const;
  // Joins the catalog worker and drops the game (CoreStop, or a test). Any thread but the worker.
  void Stop();

  // Script thread. `car` is the player's car (GET_VEHICLE_PED_IS_USING); null: no car.
  CarView View(EntityHandle car);
  // item 0: put the slot back to stock. Each returns the line for the log.
  // Stock (item 0) also puts back every stock part another change took off (a part of one slot can remove the stock
  // part of another), and takes off every non-stock definition the slot's fits added (Memory::added: a companion of
  // another slot), so a slot's Stock gives the stock look back. A part comes off with the game's own remove
  // (GameRemove; Ruling R17), checked kRemoveCheckMs later (CheckRemoved, which falls back to remove-slot for what is
  // left); without an item hash or the native, the old way at once (remove-slot; in a slot stock fills, the stock
  // part's install). A fit logs the list diff it made; Stock logs StockCheck (after the check when it used the game's
  // remove).
  std::string Fit(EntityHandle car, uint32_t slot, uint32_t item);
  // The top part of one shop (ShopGroup::shop) in every slot where it sells one (MaxPicks); fitted parts are skipped.
  std::string MaxUpgrades(EntityHandle car, int shop);
  // Writes this car's parts, their definitions, key records and catalog entries, its chosen record's appearance
  // object and shop sets (raw bytes / hex) to the log, to check the shop offsets in game (docs/mod-shop-shops-map.md).
  // Read only.
  std::string DumpParts(EntityHandle car);
  // Paint (respray): the index-th entry of the car's colour (kColourStride) or finish (kFinishStride) table
  // (wrapping), a colour by its hash, or the next colour every painted part has (Rainbow paint).
  std::string PaintIndex(EntityHandle car, uint64_t stride, size_t index);
  std::string PaintHash(EntityHandle car, uint32_t hash);
  std::string PaintNext(EntityHandle car);
  // Paint back, then every non-stock definition off (never a painted entry or a protected slot) as Stock does (the
  // game's remove, checked later; else remove-slot), then the stock definitions not on the car installed, one rebuild.
  std::string ResetToStock(EntityHandle car);
  // Any thread: the catalog has been read (Customize can list parts). Starts reading it the first time.
  bool CatalogReady();

 private:
  struct Memory {
    uintptr_t vehicle = 0;                           // the car it belongs to (a handle can be reused)
    bool snapshot = false;
    std::vector<uintptr_t> stock;                    // the list before the menu's first change
    std::unordered_map<uintptr_t, uintptr_t> paint;  // painted definition -> the stock one it replaced
    // Slot -> every definition the fits of that slot added to the list (in the list after the install, not before),
    // in order, no duplicates, merged over repeated fits. One install can add a companion definition of another slot
    // (in-game 2026-12-12: Stock left lights / wheels on); the slot's Stock takes those off too.
    std::map<uint32_t, std::vector<uintptr_t>> added;
    // The vehicle record the car uses (RecordOf), picked at its first look with the catalog read.
    bool record_picked = false;
    uint64_t record_model = 0;
    uintptr_t record_object = 0;  // 0: its model has no record
  };
  using Key = std::pair<uint64_t, uint64_t>;
  struct Car {
    uintptr_t vehicle = 0;
    uintptr_t component = 0;
    uint64_t model = 0;
    Memory* memory = nullptr;
    Key key{};  // the handle it was found by
  };
  std::optional<Car> Find(EntityHandle car, std::string* why);
  uintptr_t VehicleOf(EntityHandle h);
  bool IsLive(uintptr_t v);
  std::vector<uintptr_t> List(uintptr_t component);
  std::map<uint32_t, uint32_t> Fitted(const std::vector<uintptr_t>& list, const Catalog* c);
  // The car's list before the menu's first change. A definition a game remove of this car is still taking off (a check
  // pending: pending_) is left out: it is on its way off, not stock.
  void Snapshot(Car& c);
  // The stock parts (`stock`, the snapshot) missing from the list whose slot is now empty (another change took them
  // off). A definition in `going` (a game remove still pending) counts as off the list already.
  std::vector<uintptr_t> MissingStock(uintptr_t component, const std::vector<uintptr_t>& stock, const Catalog& cat,
                                      const std::vector<uintptr_t>& going = {});
  // "<def>=<item>@<slot>" for each definition, comma separated; "none" for no definition.
  std::string DefsText(const std::vector<uintptr_t>& defs, const Catalog& cat);
  // "mod shop: stock check: matches stock", or "...: extra <defs>; missing <defs>": the car's list against its stock
  // snapshot (as sets).
  std::string StockCheck(uintptr_t component, const std::vector<uintptr_t>& stock, const Catalog& cat);
  // A definition Stock or Reset took off with the game's remove (Game::RemoveItem), to check later.
  struct Gone {
    uintptr_t def = 0;
    uint32_t item = 0, slot = 0;
  };
  // Takes `defs` (all of slot `slot`) off with the game's remove: REMOVE_VEHICLE_CUSTOM_ITEM (car, each one's item
  // hash, def +0x20), each added to `gone`. All or none: false, with nothing called, when one item hash does not read
  // or is 0 (logged, with `old_way`, what the caller does instead), or when the native is refused (`native` turns false:
  // no later call of this Stock / Reset tries it again; the refusal is logged once). A slot is never part game remove,
  // part remove-slot, so the check can tell who took what off.
  bool GameRemove(EntityHandle car, uint32_t slot, const std::vector<uintptr_t>& defs, const Catalog& cat, bool& native,
                  std::vector<Gone>& gone, std::string_view old_way);
  // What the check kRemoveCheckMs after a game remove needs: the same car (handle and vehicle), what should be gone,
  // the car's list before the removes, right after them (before any install) and after the installs, the slots
  // remove-slot emptied, the stock snapshot (Reset forgets the car's Memory at once), the painted entries and the
  // parts fitted on purpose (for the log), and the catalog.
  struct RemoveCheck {
    uint64_t id = 0;  // its pending_ entry
    EntityHandle car;
    uintptr_t vehicle = 0;
    std::vector<Gone> gone;
    std::vector<uintptr_t> before, removed, installed;
    std::set<uint32_t> emptied;
    std::vector<uintptr_t> stock, painted, on_purpose;
    std::shared_ptr<const Catalog> catalog;  // null: none read (Reset without the part lists)
  };
  // The parts fitted on purpose: each definition its own slot's fits recorded (Memory::added).
  std::vector<uintptr_t> OnPurpose(const Memory& m, const Catalog& cat);
  // Marks the car's check pending (pending_) and queues CheckRemoved kRemoveCheckMs from now (Game::After); it does
  // nothing once the shop is attached again or gone.
  void ScheduleCheck(RemoveCheck r);
  // Script thread, kRemoveCheckMs after a game remove: re-reads the same car's list (another car, or none: nothing
  // done, logged). Logs `mod shop: stock via game remove: <a> off by REMOVE, <b> replaced by the stock part's install`
  // (a: gone before the installs, or after them; b: gone with an install; `; <c> still listed` when some are). Each
  // still listed: `mod shop: REMOVE left <def>=<item>@<slot> on; used remove-slot` and its slot emptied the old way,
  // unless something new is in that slot since the installs (a later fit): `mod shop: slot <slot> changed since Stock;
  // left as it is`. Every other definition that left the list (a child item the game took with REMOVE): `mod shop:
  // REMOVE also took <def>=<item>@<slot> off` (+ `(stock)`, `(protected slot)`, `(painted)`, `(fitted on purpose)`).
  // Then the stock parts missing (their slot empty) are put back (a non-stock child is not), the look rebuilt if a
  // slot was emptied and nothing installed, and the stock check line logged.
  void CheckRemoved(const RemoveCheck& r);
  // Checks queued and not yet run: per car (handle, vehicle), the definitions on their way off (Snapshot leaves them
  // out).
  struct Pending {
    uint64_t id = 0;
    Key key{};
    uintptr_t vehicle = 0;
    std::vector<uintptr_t> defs;
  };
  std::vector<Pending> pending_;
  uint64_t next_check_ = 0;
  // The record the car uses (PickRecord on its fitted items; null if the model has none). For a model with 2+
  // records, logs every candidate's score (fitted parts in its own list, own size) and the chosen one, once per
  // (model, chosen record).
  // Pinned per car (Memory) at its first pick, so a later fit does not switch the car's lists.
  const ModelRecord* RecordOf(Car& car, const std::map<uint32_t, uint32_t>& fitted, const Catalog& cat);
  // Customize's slots for the car's record (cached by model and record object); empty for no record.
  const std::vector<Slot>& SlotsOf(uint64_t model, const ModelRecord* r, const Catalog& cat);
  std::string HexBytes(uintptr_t at, size_t n);
  std::string Respray(Car& c, uint64_t stride, std::optional<uint32_t> hash, std::optional<size_t> index);
  std::vector<uint32_t> Palette(uintptr_t component, uint64_t stride);
  std::optional<uint32_t> RegistryRgb(uint32_t hash);
  std::shared_ptr<const Catalog> CatalogNow();  // null until the worker is done
  void Log(std::string_view line) const;
  template <class T>
  std::optional<T> Rd(uintptr_t at) {
    T v{};
    if (!game_ || !game_->Read(at, &v, sizeof v)) return std::nullopt;
    return v;
  }

  std::shared_ptr<Game> game_;
  Targets t_;
  LogFn log_;
  // Replaced by each Attach: a check queued under an older one (or by a shop that is gone) sees it expired.
  std::shared_ptr<const int> epoch_ = std::make_shared<const int>(0);
  bool thread_logged_ = false;
  std::map<Key, Memory> memory_;     // by handle; only cars the menu changed
  pools::EntityPools pools_;           // the vehicle pool (element 2): handle -> vehicle, checked before use
  std::map<Key, std::vector<Slot>> slots_;  // (model, record object) -> Customize's slots (the catalog does not change)
  std::set<Key> records_logged_;            // (model, chosen record object) whose candidates were logged
  std::set<Key> no_standard_logged_;        // (model, record object) logged as served by no standard-parts shop
  std::unordered_map<uint32_t, uint32_t> registry_rgb_;  // paint registry: colour hash -> 0xRRGGBB
  bool registry_read_ = false;

  // The catalog reader's state is shared with its thread, never `this`: a detached reader (~Shop at process exit)
  // only ever touches what it holds. A new Attach gets a new box and stop flag, so an old reader cannot write there.
  struct CatalogBox {
    std::mutex mutex;
    std::shared_ptr<const Catalog> catalog;
  };
  mutable std::mutex mutex_;  // box_, stop_, worker_, started_
  std::shared_ptr<CatalogBox> box_ = std::make_shared<CatalogBox>();
  std::shared_ptr<std::atomic<bool>> stop_ = std::make_shared<std::atomic<bool>>(false);
  std::thread worker_;
  bool started_ = false;
};

// The process-wide shop (the menus, main.cpp and CoreStop use it).
Shop& ProcessShop();

}  // namespace leonida::features::mod_shop
