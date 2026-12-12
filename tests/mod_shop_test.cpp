// SPDX-License-Identifier: GPL-3.0-or-later
// The free mod shop (features/mod_shop.h, mod_shop_pages.h; docs/mod-shop-map.md): its signatures, the catalog and
// page building from fake slot / option data, the rows disabled without a car, the paint respray and Reset to stock,
// all on a fake game (no game bytes; the real-image test runs when LEONIDA_GAME_IMAGE is set).
#include <gtest/gtest.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "addresses.h"
#include "game_image.h"
#include "mod_shop.h"
#include "mod_shop_names.h"
#include "mod_shop_pages.h"
#include "registry.h"
#include "resolver.h"
#include "vehicle.h"

using namespace leonida;
using namespace leonida::features;
namespace ms = leonida::features::mod_shop;

namespace {

using Bytes = std::vector<uint8_t>;

Bytes Concrete(const char* pattern, uint8_t fill = 0xCC) {
  Bytes out;
  std::istringstream ss(pattern);
  std::string tok;
  while (ss >> tok) out.push_back(tok[0] == '?' ? fill : static_cast<uint8_t>(std::stoul(tok, nullptr, 16)));
  return out;
}

// ---- a fake game: one arena of memory, a car, its component, an item registry, a catalog, a paint table ----

class FakeGame final : public ms::Game {
 public:
  static constexpr uintptr_t kBase = 0x10000000;
  Bytes mem = Bytes(0x80000);
  uintptr_t next = kBase + 0x100;

  uintptr_t Alloc(size_t n) {
    const uintptr_t a = next;
    next += (n + 0x7f) & ~size_t{0x7f};
    EXPECT_LE(next, kBase + mem.size());
    return a;
  }
  void W64(uintptr_t a, uint64_t v) { std::memcpy(&mem[a - kBase], &v, 8); }
  void W32(uintptr_t a, uint32_t v) { std::memcpy(&mem[a - kBase], &v, 4); }
  void W16(uintptr_t a, uint16_t v) { std::memcpy(&mem[a - kBase], &v, 2); }
  uint64_t R64(uintptr_t a) const {
    uint64_t v;
    std::memcpy(&v, &mem[a - kBase], 8);
    return v;
  }
  uint32_t R32(uintptr_t a) const {
    uint32_t v;
    std::memcpy(&v, &mem[a - kBase], 4);
    return v;
  }

  bool Read(uintptr_t at, void* out, size_t n) override {
    if (at < kBase || at + n > kBase + mem.size()) return false;
    if (fail_list_reads > 0 && component && at == component + 0x304) {
      --fail_list_reads;
      return false;
    }
    std::memcpy(out, &mem[at - kBase], n);
    return true;
  }

  // The component lookup, the car's handle and the list edits a real game makes.
  uint32_t entity_id = 0;
  uintptr_t component = 0, vehicle = 0;
  EntityHandle handle;
  uintptr_t ItemComponent(uint32_t id) override { return id == entity_id ? component : 0; }
  std::optional<EntityHandle> HandleOf(uintptr_t e) override {
    ++handle_calls;
    return e == vehicle ? handle : EntityHandle{e, 0};
  }
  uint32_t SlotOf(uintptr_t def) const { return R32(R64(def + 0x10) + 0xc); }
  // A part that takes another slot's part off when it goes on (the in-game Rideout bumper bar took the stock bumper).
  std::map<uintptr_t, uint32_t> evicts;
  // A part whose install also puts a companion definition of another slot on the car (hypothesis H3: one install
  // adds two list entries).
  std::map<uintptr_t, std::vector<uintptr_t>> companions;
  // Definitions the game adds next to the item of the same slot instead of replacing it (two in one slot).
  std::set<uintptr_t> stacks;
  // The next N reads of the component's list count fail (an unreadable list).
  int fail_list_reads = 0;
  bool Install(uintptr_t c, uintptr_t def, bool more) override {
    installs.push_back({def, more});
    if (const auto e = evicts.find(def); e != evicts.end()) {
      const std::vector<uint32_t> keep = removes;
      RemoveSlot(c, e->second);
      removes = keep;  // not a call the shop made
    }
    Place(c, def);
    if (const auto e = companions.find(def); e != companions.end())
      for (const uintptr_t x : e->second) Place(c, x);
    return true;
  }
  void Place(uintptr_t c, uintptr_t def) {
    const uint32_t n = R32(c + 0x304);
    const uintptr_t l = R64(c + 0x308);
    for (uint32_t i = 0; i < n && !stacks.count(def); ++i)
      if (SlotOf(R64(l + 8 * i)) == SlotOf(def)) {
        W64(l + 8 * i, def);  // the game replaces the item of the same slot
        return;
      }
    W64(l + 8 * n, def);
    W32(c + 0x304, n + 1);
  }
  bool RemoveSlot(uintptr_t c, uint32_t slot) override {
    removes.push_back(slot);
    const uint32_t n = R32(c + 0x304);
    const uintptr_t l = R64(c + 0x308);
    std::vector<uint64_t> keep;
    for (uint32_t i = 0; i < n; ++i)
      if (SlotOf(R64(l + 8 * i)) != slot) keep.push_back(R64(l + 8 * i));
    for (size_t i = 0; i < keep.size(); ++i) W64(l + 8 * i, keep[i]);
    W32(c + 0x304, uint32_t(keep.size()));
    return true;
  }
  bool Rebuild(uintptr_t, uintptr_t) override {
    ++rebuilds;
    return true;
  }
  // REMOVE_VEHICLE_CUSTOM_ITEM: the game queues the definition holding that item (+0x20) for removal and takes it off
  // on a later frame (Settle); an item not on the car does nothing. `remove_native` false: the native is refused;
  // `remove_works` false: it is called, but nothing comes off.
  bool remove_native = true, remove_works = true;
  std::vector<uint32_t> item_removes;
  std::vector<EntityHandle> item_remove_cars;
  std::vector<uint32_t> pending;
  bool RemoveItem(EntityHandle car, uint32_t item) override {
    if (!remove_native) return false;
    item_removes.push_back(item);
    item_remove_cars.push_back(car);
    if (remove_works && car == handle) pending.push_back(item);
    return true;
  }
  // Game::After: recorded with its delay; Settle runs it.
  std::vector<std::pair<uint32_t, std::function<void()>>> later;
  void After(uint32_t ms, std::function<void()> fn) override { later.emplace_back(ms, std::move(fn)); }
  // Child items REMOVE takes off with a definition (docs/mod-shop-rims-map.md Q2, step 3).
  std::map<uintptr_t, std::vector<uintptr_t>> children;
  // A later frame: the queued removals happen (with their children), then every job queued with After runs, in order.
  void Settle() {
    const uint32_t n = R32(component + 0x304);
    const uintptr_t l = R64(component + 0x308);
    std::set<uintptr_t> off;
    for (uint32_t i = 0; i < n; ++i) {
      const uintptr_t d = R64(l + 8 * i);
      if (std::find(pending.begin(), pending.end(), R32(d + 0x20)) == pending.end()) continue;
      off.insert(d);
      if (const auto c = children.find(d); c != children.end()) off.insert(c->second.begin(), c->second.end());
    }
    std::vector<uint64_t> keep;
    for (uint32_t i = 0; i < n; ++i) {
      const uintptr_t d = R64(l + 8 * i);
      if (!off.count(d)) keep.push_back(d);
    }
    for (size_t i = 0; i < keep.size(); ++i) W64(l + 8 * i, keep[i]);
    W32(component + 0x304, uint32_t(keep.size()));
    pending.clear();
    auto jobs = std::move(later);
    later.clear();
    for (auto& j : jobs) j.second();
  }
  bool SwapListEntry(uintptr_t at, uintptr_t expected, uintptr_t desired) override {
    ++swaps;
    if (R64(at) != expected) return false;
    W64(at, desired);
    return true;
  }
  void ScanAround(const std::vector<uintptr_t>&, const ChunkFn& f) override {
    std::vector<uint64_t> words(mem.size() / 8);
    std::memcpy(words.data(), mem.data(), mem.size());
    f(kBase, words.data(), words.size());
  }

  std::vector<std::pair<uintptr_t, bool>> installs;
  std::vector<uint32_t> removes;
  int rebuilds = 0, swaps = 0, handle_calls = 0;
};

// Items: two front bumpers and three exhausts of Leonida's Buccaneer, a damage mesh, two rims, two liveries with no
// Leonida name (one a decal), and a part in Worldsmith's tracker slot.
constexpr uint32_t kBumf = 0x0B0F0001, kExhaust = 0x0E0E0002, kPaintSlot = 0x0C0C0003;
constexpr uint32_t kBumfStock = 0x22AE6C97, kBumfOffr = 0x22555707;            // "Buccaneer Bumf 1", "... Offr 04a"
constexpr uint32_t kEx9 = 0x28732DED, kEx13 = 0x25A4A9A4, kEx18 = 0x0025DEA7;  // "Buccaneer Exhaust Mu 9 / 13 / 18"
constexpr uint32_t kDmg = 0x1F60AEF4;                                          // "Buccaneer Dmg Mod Bumper R 1"
constexpr uint32_t kRim8 = 0x008DAB45, kRim15 = 0x041D35E8;                    // "Rim Race 8", "Rim Race 15"
constexpr uint32_t kLivA = 0x7A000001, kLivB = 0x7A000002, kTracker = 0x7B000001;
constexpr uint64_t kModel = 0x1122334455667788ull;
constexpr uintptr_t kVtAppearance = 0x7FF600001000, kVtCatalog = 0x7FF600002000, kVtDecal = 0x7FF600003000;
constexpr uintptr_t kVtModSet = 0x7FF600004000, kVtKit = 0x7FF600005000;
constexpr int kColours = 17;  // Worldsmith needs a table of more than 16 (hi - lo >= 16 strides)

struct World {
  std::shared_ptr<FakeGame> g = std::make_shared<FakeGame>();
  ms::Targets t;
  EntityHandle car{0x1234, 0x77};
  uintptr_t list = 0;
  uintptr_t app = 0;  // the model's appearance object
  uintptr_t pool_flags = 0;  // the vehicle pool's live flags (slot 2: the car)
  std::map<uint32_t, uintptr_t> def;
  std::vector<uintptr_t> paint_defs;
  std::vector<uint32_t> colour_hashes;

  uintptr_t Def(uint32_t item, uint32_t slot) {
    const uintptr_t d = g->Alloc(0x80);
    const uintptr_t key = g->Alloc(0x48);  // the part's key record (+0x40: the shops that sell it)
    g->W64(d + 0x10, key);
    g->W32(key + 0xc, slot);
    g->W32(d + 0x20, item);
    def[item] = d;
    return d;
  }

  // `extra`: more items (item, slot) in the item registry, in no model's list.
  explicit World(const std::vector<std::pair<uint32_t, uint32_t>>& extra = {}) {
    FakeGame& m = *g;
    // Item pool and registry (Worldsmith item_defs).
    const uintptr_t pool_global = m.Alloc(8), reg_global = m.Alloc(8);
    m.W64(pool_global, FakeGame::kBase);
    for (const auto& [item, slot] : std::initializer_list<std::pair<uint32_t, uint32_t>>{
             {kBumfStock, kBumf}, {kBumfOffr, kBumf}, {kEx9, kExhaust}, {kEx13, kExhaust}, {kEx18, kExhaust},
             {kDmg, kBumf}, {kRim8, ms::kWheelsSlot}, {kRim15, ms::kWheelsSlot}, {kLivA, ms::kLiverySlot},
             {kLivB, ms::kLiverySlot}, {kTracker, ms::kTrackerSlot}})
      Def(item, slot);
    for (const auto& [item, slot] : extra) Def(item, slot);
    // Paint: kColours sibling definitions (stride 0x80) whose single value sits in a colour table (stride 0x38).
    const uintptr_t table = m.Alloc(0x38 * (kColours + 2)) + 0x38;  // a gap before and after
    const uintptr_t pdefs = m.Alloc(0x80 * kColours);
    const uintptr_t pkey = m.Alloc(0x10);
    m.W32(pkey + 0xc, kPaintSlot);
    for (int k = 0; k < kColours; ++k) {
      const uintptr_t v = table + 0x38 * k;
      m.W64(v, 0xC0C0C0C0C0C0C0C0ull);
      m.W32(v + 0x10, ms::kPaintValueTypes[0]);
      m.W32(v + 0x14, 0xC0100000u + uint32_t(k));
      colour_hashes.push_back(0xC0100000u + uint32_t(k));
      const uintptr_t d = pdefs + 0x80 * k;
      const uintptr_t values = m.Alloc(8), entry = m.Alloc(0x18);
      m.W64(d + 0x10, pkey);
      m.W32(d + 0x20, 0xD0000000u + uint32_t(k));
      m.W32(d + 0x2c, 1);
      m.W64(d + 0x30, values);
      m.W64(values, entry);
      m.W64(entry + 0x10, v);
      paint_defs.push_back(d);
    }
    // The registry's offsets (pool-relative).
    const uintptr_t reg = m.Alloc(0x20), offs = m.Alloc(4 * def.size());
    m.W64(reg_global, reg);
    m.W32(reg + 0x14, uint32_t(def.size()));
    m.W64(reg + 0x18, offs);
    uint32_t i = 0;
    for (const auto& [item, d] : def) m.W32(offs + 4 * i++, uint32_t(d - FakeGame::kBase));
    // Paint colour registry: colour 2 is a known RGB.
    const uintptr_t preg_global = m.Alloc(8), preg = m.Alloc(0x20), poffs = m.Alloc(4), pd = m.Alloc(0x80);
    m.W64(preg_global, preg);
    m.W32(preg + 0x14, 1);
    m.W64(preg + 0x18, poffs);
    m.W32(poffs, uint32_t(pd - FakeGame::kBase));
    m.W32(pd + 0x20, colour_hashes[2]);
    m.W16(pd + 0x28, 0xffff);
    m.W32(pd + 0x2c, 0xFF1414C8);  // bytes C8 14 14 FF: R 0xC8, G 0x14, B 0x14, A 0xFF
    // The appearance catalog: the model's items, game order, and a catalog entry (item -> slot).
    const uint32_t order[] = {kBumfStock, kBumfOffr, kDmg, kEx9, kEx13, kEx18, kRim8, kRim15, kLivA, kLivB, kTracker};
    app = m.Alloc(0xD0);
    const uintptr_t items = m.Alloc(4 * std::size(order));
    m.W64(app, kVtAppearance);
    m.W64(app + 0x18, kModel);
    m.W32(app + 0x28, uint32_t(std::size(order)));
    m.W64(app + 0x30, items);
    for (size_t k = 0; k < std::size(order); ++k) m.W32(items + 4 * k, order[k]);
    const uintptr_t entry = m.Alloc(0x10);
    m.W64(entry, kVtCatalog);
    m.W32(entry + 8, kEx13);
    m.W32(entry + 0xc, kExhaust);
    // Livery B holds a decal value.
    {
      const uintptr_t d = def[kLivB], values = m.Alloc(8), e = m.Alloc(0x18), v = m.Alloc(0x10);
      m.W32(d + 0x2c, 1);
      m.W64(d + 0x30, values);
      m.W64(values, e);
      m.W64(e + 0x10, v);
      m.W64(v, kVtDecal);
    }
    // The car: vehicle pool (element 2 of the pools), the vehicle, its model, its component and look list.
    const uintptr_t pools = m.Alloc(0x20), vpool = m.Alloc(0x40), storage = m.Alloc(0x400), flags = m.Alloc(16);
    m.W64(pools + 16, vpool);
    m.W64(vpool, storage);
    m.W32(vpool + 8, 0x100);
    m.W32(vpool + 0xc, 4);
    m.W64(vpool + 0x28, flags);
    m.W32(vpool + 0x30, 1);
    m.W32(flags + 4 * 2, 1);
    pool_flags = flags;
    const uintptr_t veh = storage + 0x100 * 2;
    const uintptr_t mi = m.Alloc(0x80), comp = m.Alloc(0x400);
    list = m.Alloc(8 * 64);
    m.W64(veh + 0x20, mi);
    m.W64(mi + 0x60, kModel);
    m.W32(veh + 0x9c, 77);
    m.W64(comp + 0x308, list);
    m.W32(comp + 0x304, 3);
    m.W64(list, def[kBumfStock]);
    m.W64(list + 8, def[kEx9]);
    m.W64(list + 16, paint_defs[3]);
    m.entity_id = 77;
    m.component = comp;
    m.vehicle = veh;
    m.handle = car;

    t.item_registry = reg_global;
    t.item_pool = pool_global;
    t.paint_registry = preg_global;
    t.entity_pools = pools;
    t.vt_appearance = kVtAppearance;
    t.vt_catalog1 = kVtCatalog;
    t.vt_decal = kVtDecal;
    t.vt_modset = kVtModSet;
    t.vt_kit = kVtKit;
    t.component = t.install = t.remove = t.rebuild = t.handle = true;
  }

  std::vector<uintptr_t> List() const {
    std::vector<uintptr_t> out;
    for (uint32_t i = 0; i < g->R32(g->component + 0x304); ++i) out.push_back(g->R64(list + 8 * i));
    return out;
  }
  bool Holds(uintptr_t d) const {
    const auto l = List();
    return std::find(l.begin(), l.end(), d) != l.end();
  }

  // A livery whose (single) value is of the decal type (Worldsmith liveries).
  void Decal(uint32_t item) {
    const uintptr_t d = def.at(item), values = g->Alloc(8), e = g->Alloc(0x18), v = g->Alloc(0x10);
    g->W32(d + 0x2c, 1);
    g->W64(d + 0x30, values);
    g->W64(values, e);
    g->W64(e + 0x10, v);
    g->W64(v, kVtDecal);
  }

  // The shops that sell a part: its key record's +0x40.
  void Sells(uint32_t item, uint64_t shops) { g->W64(g->R64(def.at(item) + 0x10) + 0x40, shops); }

  // The game's records (docs/mod-shop-shops-map.md): lists are {u32 count, u32 cap, ptr -> u32[]}. `count` other
  // than the list's size plants a bad count.
  void Names(uintptr_t at, const std::vector<uint32_t>& v, std::optional<uint32_t> count = std::nullopt) {
    const uintptr_t p = g->Alloc(4 * std::max<size_t>(v.size(), 1));
    for (size_t k = 0; k < v.size(); ++k) g->W32(p + 4 * k, v[k]);
    g->W32(at, count.value_or(uint32_t(v.size())));
    g->W32(at + 4, uint32_t(v.size()));
    g->W64(at + 8, p);
  }
  // A mod set: name +0x08, its parts +0x20/+0x28.
  uintptr_t ModSet(uint32_t name, const std::vector<uint32_t>& parts, std::optional<uint32_t> count = std::nullopt) {
    const uintptr_t o = g->Alloc(0x48);
    g->W64(o, kVtModSet);
    g->W32(o + 8, name);
    Names(o + 0x20, parts, count);
    return o;
  }
  // A kit: name +0x08, its mod-set names +0x20/+0x28.
  uintptr_t Kit(uint32_t name, const std::vector<uint32_t>& modsets, std::optional<uint32_t> count = std::nullopt) {
    const uintptr_t o = g->Alloc(0x38);
    g->W64(o, kVtKit);
    g->W32(o + 8, name);
    Names(o + 0x20, modsets, count);
    return o;
  }
  // A vehicle record (appearance object): model +0x18, own parts +0x28, mod-set names +0x38, kit names +0x48, the
  // shops that serve it +0xA0, its specialist +0xB8.
  uintptr_t Record(uint64_t model, const std::vector<uint32_t>& own, const std::vector<uint32_t>& modsets,
                   const std::vector<uint32_t>& kits, uint64_t serves = 0, uint64_t specialist = 0) {
    const uintptr_t o = g->Alloc(0xD0);
    g->W64(o, kVtAppearance);
    g->W64(o + 0x18, model);
    Names(o + 0x28, own);
    Names(o + 0x38, modsets);
    Names(o + 0x48, kits);
    g->W64(o + 0xA0, serves);
    g->W64(o + 0xB8, specialist);
    return o;
  }
};

bool WaitCatalog(ms::Shop& shop) {
  for (int i = 0; i < 5000; ++i) {
    if (shop.CatalogReady()) return true;
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  return false;
}

struct Attached {
  World w;
  ms::Shop shop;
  std::vector<std::string> log;
  explicit Attached(const std::vector<std::pair<uint32_t, uint32_t>>& extra = {}) : w(extra) {
    shop.Attach(w.g, w.t, [this](std::string_view s) { log.emplace_back(s); });
  }
  ~Attached() { shop.Stop(); }  // the reader logs into `log`: done before it goes
  void Settle() { w.g->Settle(); }  // a later frame: the game's removals, then the shop's checks
};

}  // namespace

// ---- signatures ----

TEST(ModShop, SignaturesResolveOnSyntheticImage) {
  struct Plant {
    const char* sig;
    uintptr_t at;
    std::optional<uintptr_t> Addresses::*field;
  };
  const Plant plants[] = {{sig::kModShopItemComponent, 0, &Addresses::item_component},
                          {sig::kModShopItemInstall, 0, &Addresses::item_install},
                          {sig::kModShopItemRemoveSlot, 0, &Addresses::item_remove_slot},
                          {sig::kModShopLookRebuild, 0, &Addresses::look_rebuild},
                          {sig::kModShopEntityHandle, 0, &Addresses::entity_handle},
                          {sig::kModShopItemRegistry, sig::kModShopItemRegistryAt, &Addresses::item_registry},
                          {sig::kModShopItemPool, sig::kModShopItemPoolAt, &Addresses::item_pool},
                          {sig::kModShopPaintRegistry, sig::kModShopPaintRegistryAt, &Addresses::paint_registry},
                          {sig::kModShopEntityPools, sig::kModShopEntityPoolsAt, &Addresses::entity_pools},
                          {sig::kModShopVtAppearance, sig::kModShopVtAppearanceAt, &Addresses::vt_appearance},
                          {sig::kModShopVtCatalog1, sig::kModShopVtCatalog1At, &Addresses::vt_catalog1},
                          {sig::kModShopVtCatalog2, sig::kModShopVtCatalog2At, &Addresses::vt_catalog2},
                          {sig::kModShopVtDecal, sig::kModShopVtDecalAt, &Addresses::vt_decal},
                          {sig::kModShopVtModSet, sig::kModShopVtModSetAt, &Addresses::vt_modset},
                          {sig::kModShopVtKit, sig::kModShopVtKitAt, &Addresses::vt_kit}};
  // All planted, then each one left out in turn: only its own field goes missing.
  for (size_t missing = 0; missing <= std::size(plants); ++missing) {
    Bytes img(0x200 * (std::size(plants) + 1), 0x90);
    for (size_t i = 0; i < std::size(plants); ++i) {
      if (i == missing) continue;
      const Bytes b = Concrete(plants[i].sig);
      std::memcpy(img.data() + 0x200 * i, b.data(), b.size());
    }
    const Addresses a = ResolveAll(img);
    for (size_t i = 0; i < std::size(plants); ++i) {
      const auto& f = a.*plants[i].field;
      if (i == missing) {
        EXPECT_FALSE(f.has_value()) << i;
      } else {
        ASSERT_TRUE(f.has_value()) << i << " (missing " << missing << ")";
        EXPECT_EQ(*f, 0x200 * i + plants[i].at) << i;
      }
    }
  }
  // A signature that matches twice is not found.
  Bytes twice(0x400, 0x90);
  const Bytes b = Concrete(sig::kModShopLookRebuild);
  std::memcpy(twice.data(), b.data(), b.size());
  std::memcpy(twice.data() + 0x200, b.data(), b.size());
  EXPECT_FALSE(ResolveAll(twice).look_rebuild.has_value());
}

TEST(ModShop, MissedTargetIsLoggedAndGreysOnlyItsRows) {
  // Four data loads planted with displacement 0x100 (target = the load's end + 0x100), three functions.
  Bytes img(0x2000, 0x90);
  const std::pair<const char*, uintptr_t> data[] = {
      {sig::kModShopItemRegistry, sig::kModShopItemRegistryAt},
      {sig::kModShopItemPool, sig::kModShopItemPoolAt},
      {sig::kModShopEntityPools, sig::kModShopEntityPoolsAt},
      {sig::kModShopVtAppearance, sig::kModShopVtAppearanceAt},
      {sig::kModShopVtModSet, sig::kModShopVtModSetAt}};
  for (size_t i = 0; i < std::size(data); ++i) {
    Bytes b = Concrete(data[i].first, 0);
    const int32_t disp = 0x100;
    std::memcpy(b.data() + data[i].second + 3, &disp, 4);
    std::memcpy(img.data() + 0x300 * i, b.data(), b.size());
  }
  size_t at = 0x1200;
  for (const char* f : {sig::kModShopItemComponent, sig::kModShopItemInstall, sig::kModShopEntityHandle}) {
    const Bytes b = Concrete(f);
    std::memcpy(img.data() + at, b.data(), b.size());
    at += 0x100;
  }
  const Addresses a = ResolveAll(img);
  const ScanRegion whole{img, 0};
  std::vector<std::string> log;
  const ms::Targets t = ms::TargetsFrom(a, std::span<const ScanRegion>(&whole, 1), 0x7FF000000000,
                                        [&](std::string_view s) { log.emplace_back(s); });
  EXPECT_EQ(t.item_registry, 0x7FF000000000 + sig::kModShopItemRegistryAt + 7 + 0x100);
  EXPECT_TRUE(t.component && t.install && t.handle);
  EXPECT_FALSE(t.remove || t.rebuild);
  auto logged = [&](const std::string& name) {
    return std::any_of(log.begin(), log.end(),
                       [&](const std::string& l) { return l.find("mod shop: missed " + name + " ") == 0; });
  };
  for (const char* name : {"item_remove_slot", "look_rebuild", "paint_registry", "vt_catalog1", "vt_catalog2", "vt_decal", "vt_kit"})
    EXPECT_TRUE(logged(name)) << name;
  EXPECT_FALSE(logged("vt_modset"));
  EXPECT_EQ(t.vt_modset, 0x7FF000000000 + 0x300 * 4 + sig::kModShopVtModSetAt + 7 + 0x100);
  EXPECT_EQ(t.vt_kit, 0u);
  EXPECT_NE(std::find(log.begin(), log.end(),
                      "mod shop: missed vt_kit (its signature did not match; the rows that need it stay greyed)"),
            log.end());
  EXPECT_FALSE(logged("item_install"));
  EXPECT_FALSE(logged("item_registry"));
  // Parts work; paint and stock (they need the rebuild) are greyed with the names of what is missing.
  World w;
  ms::Shop shop;
  shop.Attach(w.g, t, {});
  EXPECT_EQ(shop.Unavailable(ms::Need::Parts), "");
  EXPECT_NE(shop.Unavailable(ms::Need::Paint).find("look_rebuild was not found"), std::string::npos);
  EXPECT_NE(shop.Unavailable(ms::Need::Stock).find("item_remove_slot, look_rebuild"), std::string::npos);
  ms::Shop none;
  EXPECT_EQ(none.Unavailable(ms::Need::Parts), "the game's memory is not attached");
}

// The darner image (file layout) when present: each signature once in the executable sections, at Worldsmith's
// RVAs (spawn.rs, scriptthread.rs; docs/mod-shop-map.md). Evidence only: src/ holds no RVA.
TEST(ModShop, RealImageMatchesWorldsmith) {
  const auto image = leonida::test::GameImagePath();
  if (!image) GTEST_SKIP() << leonida::test::kNoGameImage;
  std::ifstream fin(*image, std::ios::binary);
  ASSERT_TRUE(fin);
  const Bytes file((std::istreambuf_iterator<char>(fin)), std::istreambuf_iterator<char>());
  auto rd32 = [&](size_t o) { uint32_t v = 0; std::memcpy(&v, file.data() + o, 4); return v; };
  auto rd16 = [&](size_t o) { uint16_t v = 0; std::memcpy(&v, file.data() + o, 2); return v; };
  const size_t pe = rd32(0x3C);
  ASSERT_EQ(rd32(pe), 0x00004550u);
  const size_t nsec = rd16(pe + 6), sec = pe + 24 + rd16(pe + 20);
  std::vector<ScanRegion> regions;
  for (size_t i = 0; i < nsec; ++i) {
    const size_t h = sec + i * 40;
    const uint32_t vsize = rd32(h + 8), va = rd32(h + 12), rawsize = rd32(h + 16), raw = rd32(h + 20);
    if (!(rd32(h + 36) & 0x20000000u)) continue;  // IMAGE_SCN_MEM_EXECUTE
    regions.push_back({std::span<const uint8_t>(file.data() + raw, std::min(rawsize, vsize)), va});
  }
  const Addresses a = ResolveAllRegions(regions);
  EXPECT_EQ(a.item_component, std::optional<uintptr_t>(0x4e68150u));
  EXPECT_EQ(a.item_install, std::optional<uintptr_t>(0x3d1e560u));
  EXPECT_EQ(a.item_remove_slot, std::optional<uintptr_t>(0x4691a0u));
  EXPECT_EQ(a.look_rebuild, std::optional<uintptr_t>(0x82c970u));
  EXPECT_EQ(a.entity_handle, std::optional<uintptr_t>(0x2a6520u));
  std::vector<std::string> log;
  const ms::Targets t = ms::TargetsFrom(a, regions, 0, [&](std::string_view s) { log.emplace_back(s); });
  EXPECT_TRUE(log.empty()) << log.front();
  EXPECT_EQ(t.item_registry, 0xab83eb8u);
  EXPECT_EQ(t.item_pool, 0xab83ec0u);
  EXPECT_EQ(t.paint_registry, 0xa922f70u);
  EXPECT_EQ(t.entity_pools, 0xabbe7c0u);
  EXPECT_EQ(t.vt_appearance, 0x63e3020u);
  EXPECT_EQ(t.vt_catalog1, 0x63e2240u);
  EXPECT_EQ(t.vt_catalog2, 0x63e21f0u);
  EXPECT_EQ(t.vt_decal, 0x63e1150u);
  EXPECT_EQ(t.vt_modset, 0x63e2f80u);
  EXPECT_EQ(t.vt_kit, 0x63e2fd0u);
}

// ---- catalog and page data ----

TEST(ModShop, CatalogReadsRegistryAppearanceAndDecals) {
  World w;
  std::string summary;
  const ms::Catalog c = ms::BuildCatalog(*w.g, w.t, nullptr, &summary);
  EXPECT_EQ(c.defs.size(), 11u);  // the registry lists the 11 parts
  EXPECT_EQ(c.defs.at(kEx18), w.def.at(kEx18));
  ASSERT_EQ(c.models.count(kModel), 1u);
  EXPECT_EQ(c.models.at(kModel).size(), 11u);
  EXPECT_EQ(c.slot_of.at(kEx13), kExhaust);
  EXPECT_EQ(c.decals.count(kLivB), 1u);
  EXPECT_EQ(c.decals.count(kLivA), 0u);
  EXPECT_NE(summary.find("1 models"), std::string::npos) << summary;
  // Without the appearance type no model is known, and the summary says why.
  ms::Targets t = w.t;
  t.vt_appearance = 0;
  const ms::Catalog none = ms::BuildCatalog(*w.g, t, nullptr, &summary);
  EXPECT_TRUE(none.models.empty());
  EXPECT_NE(summary.find("appearance catalog's type was not found"), std::string::npos) << summary;
}

namespace {

// Shared parts (docs/mod-shop-shops-map.md): a second model whose record lists mod sets and kits, some of them not
// in memory. Part names: plain hashes (a shared part need not be in the item registry).
constexpr uint64_t kModel2 = 0x0A0B0C0D0E0F1011ull;
constexpr uint32_t kP1 = 0x5A000001, kP2 = 0x5A000002, kP3 = 0x5A000003, kP4 = 0x5A000004, kP5 = 0x5A000005;
constexpr uint32_t kSetA = 0x5E000001, kSetB = 0x5E000002, kSetC = 0x5E000003, kSetGone = 0x5E0000F1,
                   kSetGone2 = 0x5E0000F2;
constexpr uint32_t kKit1 = 0x6B000001, kKitGone = 0x6B0000F1;

void PlantShared(World& w) {
  w.ModSet(kSetA, {kP1, kBumfStock, kP2});  // two mod sets with one name: their lists join, scan order
  w.ModSet(kSetB, {kP3, kP4});
  w.ModSet(kSetA, {kP2, kP3});
  w.ModSet(kSetC, {kP5, kP1});
  w.Kit(kKit1, {kSetC, kSetA, kSetGone2});
  w.Record(kModel2, {kBumfStock}, {kSetA, kSetGone, kSetB}, {kKit1, kKitGone});
}

}  // namespace

TEST(ModShop, CatalogJoinsModSetsAndKitsIntoSharedParts) {
  World w;
  PlantShared(w);
  std::string summary;
  const ms::Catalog c = ms::BuildCatalog(*w.g, w.t, nullptr, &summary);
  ASSERT_EQ(c.records.count(kModel2), 1u);
  ASSERT_EQ(c.records.at(kModel2).size(), 1u);
  const ms::ModelRecord& r = c.records.at(kModel2)[0];
  EXPECT_EQ(r.own, (std::vector<uint32_t>{kBumfStock}));
  // Its mod sets in list order (A = A + A joined: P1, P2, P3; the own part left out; B adds P4), then its kits' mod
  // sets (C adds P5; A adds nothing new). No part twice.
  EXPECT_EQ(r.shared, (std::vector<uint32_t>{kP1, kP2, kP3, kP4, kP5}));
  EXPECT_EQ(c.modsets, 3u);
  EXPECT_EQ(c.kits, 1u);
  // Names no record resolves are skipped and counted: kSetGone, kSetGone2 (through the kit) and kKitGone.
  EXPECT_EQ(c.unresolved, 3u);
  EXPECT_NE(summary.find("3 mod sets, 1 kits, 3 unresolved names"), std::string::npos) << summary;
  // The first model's record lists no mod set or kit: no shared part; it is the model's first (only) record.
  ASSERT_EQ(c.records.at(kModel).size(), 1u);
  EXPECT_EQ(c.records.at(kModel)[0].object, w.app);
  EXPECT_TRUE(c.records.at(kModel)[0].shared.empty());
  EXPECT_EQ(c.records.at(kModel)[0].own, c.models.at(kModel));
}

TEST(ModShop, CatalogFindsDecalsAmongEveryRecordsLiveries) {
  // A livery only a mod set lists (shared), and one only a second record lists (own): both decals.
  constexpr uint32_t kLivShared = 0x7A0000A1, kLivSecond = 0x7A0000A2;
  World w({{kLivShared, ms::kLiverySlot}, {kLivSecond, ms::kLiverySlot}});
  w.Decal(kLivShared);
  w.Decal(kLivSecond);
  w.ModSet(kSetA, {kLivShared});
  w.Record(kModel2, {kBumfStock}, {kSetA}, {});
  w.Record(kModel, {kLivSecond}, {}, {});
  const ms::Catalog c = ms::BuildCatalog(*w.g, w.t, nullptr, nullptr);
  EXPECT_EQ(c.decals.count(kLivShared), 1u);
  EXPECT_EQ(c.decals.count(kLivSecond), 1u);
  EXPECT_EQ(c.decals.count(kLivB), 1u);
  EXPECT_EQ(c.decals.count(kLivA), 0u);
}

TEST(ModShop, CatalogReadsShopSetsMasked) {
  World w;
  // A shop set is 6 bytes read as a u64: the 2 bytes past it are masked off.
  w.g->W64(w.app + 0xA0, 0xFFFF020000000EFDull);
  w.g->W64(w.app + 0xB8, 0xABCD000000000001ull);
  w.g->W64(w.g->R64(w.def.at(kBumfOffr) + 0x10) + 0x40, 0xFFFF020000000EFDull);
  w.g->W64(w.def.at(kTracker) + 0x10, 0);                   // no key record: no entry
  w.g->W64(w.def.at(kLivA) + 0x10, 0x00007FF000000000ull);  // a key record that cannot be read: no entry
  const ms::Catalog c = ms::BuildCatalog(*w.g, w.t, nullptr, nullptr);
  ASSERT_EQ(c.records.at(kModel).size(), 1u);
  EXPECT_EQ(c.records.at(kModel)[0].serves, 0x020000000EFDull);
  EXPECT_EQ(c.records.at(kModel)[0].specialist, 1u);
  EXPECT_EQ(ms::kShopMask, 0x00000FFFFFFFFFFFull);
  EXPECT_EQ(c.part_shops.at(kBumfOffr), 0x020000000EFDull);
  EXPECT_EQ(c.part_shops.at(kBumfStock), 0u);  // read: no shop sells it
  EXPECT_EQ(c.part_shops.count(kTracker), 0u);
  EXPECT_EQ(c.part_shops.count(kLivA), 0u);
}

TEST(ModShop, CatalogWithoutTheModSetOrKitTypeLeavesSharedPartsOut) {
  World w;
  PlantShared(w);
  std::string summary;
  ms::Targets t = w.t;
  t.vt_modset = 0;
  const ms::Catalog none = ms::BuildCatalog(*w.g, t, nullptr, &summary);
  ASSERT_EQ(none.records.at(kModel2).size(), 1u);
  EXPECT_EQ(none.records.at(kModel2)[0].own, (std::vector<uint32_t>{kBumfStock}));  // own parts still read
  EXPECT_TRUE(none.records.at(kModel2)[0].shared.empty());
  EXPECT_EQ(none.modsets, 0u);
  EXPECT_EQ(none.unresolved, 0u);
  EXPECT_NE(summary.find("vt_modset"), std::string::npos) << summary;
  EXPECT_NE(summary.find("shared parts are left out"), std::string::npos) << summary;
  EXPECT_EQ(none.models.at(kModel2), (std::vector<uint32_t>{kBumfStock}));
  // Without the kit type only the kits' parts go: the mod sets' parts stay.
  t = w.t;
  t.vt_kit = 0;
  const ms::Catalog no_kits = ms::BuildCatalog(*w.g, t, nullptr, &summary);
  EXPECT_EQ(no_kits.records.at(kModel2)[0].shared, (std::vector<uint32_t>{kP1, kP2, kP3, kP4}));
  EXPECT_EQ(no_kits.kits, 0u);
  EXPECT_EQ(no_kits.unresolved, 1u);  // kSetGone
  EXPECT_NE(summary.find("vt_kit"), std::string::npos) << summary;
  EXPECT_NE(summary.find("shared parts are left out"), std::string::npos) << summary;
  // With both types found, the summary does not say so.
  ms::BuildCatalog(*w.g, w.t, nullptr, &summary);
  EXPECT_EQ(summary.find("left out"), std::string::npos) << summary;
}

TEST(ModShop, CatalogKeepsEveryRecordOfAModelAndPicksByFittedParts) {
  World w;
  // A second record for the same model (a police variant): own parts P1, P2 and the Rideout bumper.
  const uintptr_t second = w.Record(kModel, {kP1, kP2, kBumfOffr}, {}, {});
  const ms::Catalog c = ms::BuildCatalog(*w.g, w.t, nullptr, nullptr);
  ASSERT_EQ(c.records.at(kModel).size(), 2u);
  EXPECT_EQ(c.records.at(kModel)[0].object, w.app);  // scan order
  EXPECT_EQ(c.records.at(kModel)[1].object, second);
  // models / objects keep the first record.
  EXPECT_EQ(c.objects.at(kModel), w.app);
  EXPECT_EQ(c.models.at(kModel).size(), 11u);
  // The record whose own list holds the most fitted items; the first on a tie.
  const ms::ModelRecord* p = ms::PickRecord(c, kModel, {kP1, kP2, kBumfStock});
  ASSERT_NE(p, nullptr);
  EXPECT_EQ(p->object, second);
  p = ms::PickRecord(c, kModel, {kBumfStock, kEx9});
  ASSERT_NE(p, nullptr);
  EXPECT_EQ(p->object, w.app);
  p = ms::PickRecord(c, kModel, {kBumfOffr});  // both hold it
  ASSERT_NE(p, nullptr);
  EXPECT_EQ(p->object, w.app);
  p = ms::PickRecord(c, kModel, {});
  ASSERT_NE(p, nullptr);
  EXPECT_EQ(p->object, w.app);
  EXPECT_EQ(ms::PickRecord(c, 0x99, {kP1}), nullptr);  // no record for the model
}

TEST(ModShop, CatalogRejectsListCountsOver4096) {
  World w;
  w.ModSet(kSetA, {kP1}, 5000);  // a mod set with a bad count: skipped, so its name is unresolved
  w.ModSet(kSetB, {kP2});
  w.Kit(kKit1, {kSetB}, 5000);   // a kit with a bad count: skipped
  w.Record(kModel2, {kBumfStock}, {kSetA, kSetB}, {kKit1});
  const uintptr_t bad_sets = w.Record(0x2222, {kEx9}, {kSetB}, {});
  w.g->W32(bad_sets + 0x38, 5000);  // its mod-set names: rejected, the own parts stay
  const uintptr_t bad_own = w.Record(0x3333, {kEx13}, {kSetB}, {});
  w.g->W32(bad_own + 0x28, 5000);  // its own parts: rejected (empty); kept for its shared parts, not a model's parts
  const ms::Catalog c = ms::BuildCatalog(*w.g, w.t, nullptr, nullptr);
  ASSERT_EQ(c.records.count(kModel2), 1u);
  EXPECT_EQ(c.records.at(kModel2)[0].shared, (std::vector<uint32_t>{kP2}));
  EXPECT_EQ(c.modsets, 1u);
  EXPECT_EQ(c.kits, 0u);
  EXPECT_EQ(c.unresolved, 2u);  // kSetA and kKit1
  ASSERT_EQ(c.records.count(0x2222), 1u);
  EXPECT_EQ(c.records.at(0x2222)[0].own, (std::vector<uint32_t>{kEx9}));
  EXPECT_TRUE(c.records.at(0x2222)[0].shared.empty());
  ASSERT_EQ(c.records.count(0x3333), 1u);
  EXPECT_TRUE(c.records.at(0x3333)[0].own.empty());
  EXPECT_EQ(c.records.at(0x3333)[0].shared, (std::vector<uint32_t>{kP2}));
  EXPECT_EQ(c.models.count(0x3333), 0u);
  EXPECT_EQ(c.objects.count(0x3333), 0u);
}

TEST(ModShop, CatalogKeepsRecordsWithOnlySharedPartsOrShops) {
  World w;
  PlantShared(w);
  // Empty own lists: one with mod sets (kept), one with only a serving shop set (kept), one with nothing (dropped).
  const uintptr_t sets_only = w.Record(0x4444, {}, {kSetB}, {}, 0xFFFF000000000400ull);
  const uintptr_t shops_only = w.Record(0x5555, {}, {}, {}, 0, 0x0000000000000004ull);
  w.Record(0x6666, {}, {}, {});
  const ms::Catalog c = ms::BuildCatalog(*w.g, w.t, nullptr, nullptr);
  ASSERT_EQ(c.records.count(0x4444), 1u);
  EXPECT_EQ(c.records.at(0x4444)[0].object, sets_only);
  EXPECT_TRUE(c.records.at(0x4444)[0].own.empty());
  EXPECT_EQ(c.records.at(0x4444)[0].shared, (std::vector<uint32_t>{kP3, kP4}));
  EXPECT_EQ(c.records.at(0x4444)[0].serves, 0x400u);
  ASSERT_EQ(c.records.count(0x5555), 1u);
  EXPECT_EQ(c.records.at(0x5555)[0].object, shops_only);
  EXPECT_EQ(c.records.at(0x5555)[0].specialist, 4u);
  EXPECT_EQ(c.records.count(0x6666), 0u);
  // models / objects: only records with own parts.
  EXPECT_EQ(c.models.count(0x4444), 0u);
  EXPECT_EQ(c.objects.count(0x4444), 0u);
  EXPECT_EQ(c.models.count(0x5555), 0u);
}

TEST(ModShop, PickRecordPrefersMoreOwnPartsOnATie) {
  World w;
  // An empty-own record found first, then two records of equal size.
  const uintptr_t empty = w.Record(0x7777, {}, {kSetA}, {});
  const uintptr_t small = w.Record(0x7777, {kP1}, {}, {});
  const uintptr_t big = w.Record(0x7777, {kP2, kP3}, {}, {});
  const uintptr_t big2 = w.Record(0x7777, {kP4, kP5}, {}, {});
  w.ModSet(kSetA, {kP5});
  const ms::Catalog c = ms::BuildCatalog(*w.g, w.t, nullptr, nullptr);
  ASSERT_EQ(c.records.at(0x7777).size(), 4u);
  EXPECT_EQ(c.records.at(0x7777)[0].object, empty);
  EXPECT_EQ(c.objects.at(0x7777), small);  // the first record with own parts
  // No fitted item in any own list (0-0): the larger own list wins over the empty one found first; equal sizes:
  // the first.
  const ms::ModelRecord* p = ms::PickRecord(c, 0x7777, {kBumfStock});
  ASSERT_NE(p, nullptr);
  EXPECT_EQ(p->object, big);
  p = ms::PickRecord(c, 0x7777, {});
  ASSERT_NE(p, nullptr);
  EXPECT_EQ(p->object, big);
  // More matches still come first, whatever the size.
  p = ms::PickRecord(c, 0x7777, {kP1});
  ASSERT_NE(p, nullptr);
  EXPECT_EQ(p->object, small);
  // Equal matches and equal sizes: the first found.
  p = ms::PickRecord(c, 0x7777, {kP2, kP4});
  ASSERT_NE(p, nullptr);
  EXPECT_EQ(p->object, big);
  EXPECT_EQ(c.records.at(0x7777)[3].object, big2);  // scan order
}

namespace {

constexpr uint64_t Bit(int n) { return uint64_t{1} << n; }

// The game's shops for the Buccaneer (docs/mod-shop-shops-map.md): which shops sell each part, which serve the car
// (0, 2, 11, 12, 41) and its specialist (2). Shop 12 serves it but sells none of its parts; shop 5 sells a part but
// does not serve it.
constexpr uint64_t kServes = Bit(0) | Bit(2) | Bit(11) | Bit(12) | Bit(41);
void PlantShops(World& w) {
  w.Sells(kBumfStock, Bit(11));
  w.Sells(kBumfOffr, Bit(41));
  w.Sells(kEx9, Bit(11));
  w.Sells(kEx13, Bit(11) | Bit(2));
  w.Sells(kEx18, Bit(2) | Bit(5));
  w.Sells(kRim8, Bit(11));
  w.Sells(kRim15, Bit(0));
  w.g->W64(w.app + 0xA0, kServes);
  w.g->W64(w.app + 0xB8, Bit(2));
}

std::vector<int> ShopIds(const std::vector<ms::ShopGroup>& shops) {
  std::vector<int> out;
  for (const ms::ShopGroup& g : shops) out.push_back(g.shop);
  return out;
}

}  // namespace

TEST(ModShop, SlotsGroupNameAndFilter) {
  World w;
  PlantShops(w);
  const ms::Catalog c = ms::BuildCatalog(*w.g, w.t, nullptr, nullptr);
  const ms::ModelRecord* r = ms::PickRecord(c, kModel, {});
  ASSERT_NE(r, nullptr);
  const std::vector<ms::Slot> slots = ms::SlotsFor(*w.g, c, *r);
  // Catalog order; the tracker slot (Worldsmith's NO_RANDOM_SLOTS) is left out, the wheels stay.
  ASSERT_EQ(slots.size(), 4u);
  EXPECT_EQ(slots[0].slot, kBumf);
  EXPECT_EQ(slots[0].name, "Front bumper");
  ASSERT_EQ(slots[0].options.size(), 2u);  // the damage mesh is not a shop part
  // Leonida's names, no shop in the label (the shop set says which shops sell it).
  EXPECT_EQ(slots[0].options[0].label, "Buccaneer Bumf 1");
  EXPECT_EQ(slots[0].options[1].label, "Buccaneer Bumf Offr 04a");
  EXPECT_EQ(slots[0].options[1].name, "buccaneer_bumf_offr_04a");
  EXPECT_EQ(slots[0].options[0].shops, Bit(11));
  EXPECT_EQ(slots[0].options[1].shops, Bit(41));
  EXPECT_EQ(slots[1].name, "Exhaust");
  EXPECT_EQ(slots[1].options.back().label, "Buccaneer Exhaust Mu 18");
  EXPECT_EQ(slots[1].options.back().shops, Bit(2) | Bit(5));
  EXPECT_EQ(slots[2].slot, ms::kWheelsSlot);
  EXPECT_EQ(slots[2].name, "Wheels");
  EXPECT_EQ(slots[3].name, "Livery");
  EXPECT_EQ(slots[3].options[0].label, "Livery 1");  // not in Leonida's table, no name recovered
  EXPECT_TRUE(slots[3].options[0].name.empty());
  EXPECT_EQ(slots[3].options[0].shops, 0u);
  EXPECT_TRUE(slots[3].options[1].decal);
}

TEST(ModShop, ShopsForTheCarSpecialistFirstWithCounts) {
  World w;
  PlantShops(w);
  const ms::Catalog c = ms::BuildCatalog(*w.g, w.t, nullptr, nullptr);
  const ms::ModelRecord* r = ms::PickRecord(c, kModel, {});
  ASSERT_NE(r, nullptr);
  const std::vector<ms::Slot> slots = ms::SlotsFor(*w.g, c, *r);
  // Specialist first (2), then by number; 12 serves it but sells none of its parts, 5 sells one but does not serve
  // it: neither appears.
  const std::vector<ms::ShopGroup> shops = ms::ShopsFor(slots, *r);
  ASSERT_EQ(ShopIds(shops), (std::vector<int>{2, 0, 11, 41}));
  EXPECT_EQ(shops[0].name, "Euroform Automotive");
  EXPECT_TRUE(shops[0].specialist);
  // A brand shop's count is its page's (R16b): its own parts plus the standard layer's (11: stock bumper, Exhaust Mu 9,
  // 13, Rim Race 8), each once.
  EXPECT_EQ(shops[0].parts, 5u);  // Exhaust Mu 13, 18 + Mu 9, stock bumper, Rim Race 8
  EXPECT_EQ(shops[1].name, "Rideout Customs");
  EXPECT_FALSE(shops[1].specialist);
  EXPECT_EQ(shops[1].parts, 5u);  // Rim Race 15 (the wheels count) + the standard layer's 4
  EXPECT_EQ(shops[2].name, "Any car shop (standard parts)");
  EXPECT_EQ(shops[2].parts, 4u);  // stock bumper, Exhaust Mu 9, 13, Rim Race 8
  EXPECT_EQ(shops[3].name, "One-Eyed Willie's Auto Shop");
  EXPECT_EQ(shops[3].parts, 5u);  // its bumper bar + the standard layer's 4
  // A record no shop serves (serves 0): its shops are the union of its own parts' shop sets.
  w.g->W64(w.app + 0xA0, 0);
  const ms::Catalog c0 = ms::BuildCatalog(*w.g, w.t, nullptr, nullptr);
  const ms::ModelRecord* r0 = ms::PickRecord(c0, kModel, {});
  ASSERT_NE(r0, nullptr);
  const std::vector<ms::ShopGroup> union_shops = ms::ShopsFor(ms::SlotsFor(*w.g, c0, *r0), *r0);
  EXPECT_EQ(ShopIds(union_shops), (std::vector<int>{2, 0, 5, 11, 41}));
  EXPECT_EQ(union_shops[2].name, "Capri Classic");
  EXPECT_EQ(union_shops[2].parts, 5u);  // Exhaust Mu 18 + the standard layer's 4 (11 is in the union)
}

TEST(ModShop, TheSpecialistAlwaysServesTheCar) {
  World w;
  PlantShops(w);
  w.g->W64(w.app + 0xA0, Bit(0) | Bit(11) | Bit(41));  // the serves-it set leaves out the specialist (2)
  const ms::Catalog c = ms::BuildCatalog(*w.g, w.t, nullptr, nullptr);
  const ms::ModelRecord* r = ms::PickRecord(c, kModel, {});
  ASSERT_NE(r, nullptr);
  const std::vector<ms::Slot> slots = ms::SlotsFor(*w.g, c, *r);
  EXPECT_EQ(ms::ServedBy(slots, *r), Bit(0) | Bit(2) | Bit(11) | Bit(41));
  const std::vector<ms::ShopGroup> shops = ms::ShopsFor(slots, *r);
  ASSERT_EQ(ShopIds(shops), (std::vector<int>{2, 0, 11, 41}));
  EXPECT_TRUE(shops[0].specialist);
  EXPECT_EQ(shops[0].parts, 5u);  // its 2 exhausts + the standard layer's 3 others (R16b)
  // Also with the fallback union (serves 0) when none of its own parts names the specialist.
  w.g->W64(w.app + 0xA0, 0);
  w.Sells(kEx13, Bit(11));
  w.Sells(kEx18, Bit(5));
  w.g->W64(w.app + 0xB8, Bit(12));
  const ms::Catalog c0 = ms::BuildCatalog(*w.g, w.t, nullptr, nullptr);
  const ms::ModelRecord* r0 = ms::PickRecord(c0, kModel, {});
  ASSERT_NE(r0, nullptr);
  const std::vector<ms::Slot> slots0 = ms::SlotsFor(*w.g, c0, *r0);
  EXPECT_NE(ms::ServedBy(slots0, *r0) & Bit(12), 0u);
}

TEST(ModShop, MaxUpgradesAcceptsTheSpecialistWhenServesLeavesItOut) {
  Attached a;
  World& w = a.w;
  PlantShops(w);
  w.g->W64(w.app + 0xA0, Bit(11));  // the specialist (2) is not in the serves-it set
  ASSERT_TRUE(WaitCatalog(a.shop));
  const ms::CarView v = a.shop.View(w.car);
  ASSERT_FALSE(v.shops.empty());
  EXPECT_EQ(v.shops[0].shop, 2);
  EXPECT_NE(v.served & Bit(2), 0u);
  // The served-shop guard uses the same set: shop 2's Max upgrades installs its top exhaust.
  const std::string line = a.shop.MaxUpgrades(w.car, 2);
  EXPECT_EQ(line.find("does not serve this car"), std::string::npos) << line;
  EXPECT_NE(line.find("1 part(s) installed over 1 slot(s)"), std::string::npos) << line;
}

TEST(ModShop, MaxPicksTakeOnlyThatShopsParts) {
  World w;
  PlantShops(w);
  const ms::Catalog c = ms::BuildCatalog(*w.g, w.t, nullptr, nullptr);
  const std::vector<ms::Slot> slots = ms::SlotsFor(*w.g, c, *ms::PickRecord(c, kModel, {}));
  // Per slot outside NO_RANDOM_SLOTS, the last option that shop sells: the bumper slot holds only other shops' parts
  // for shop 2, so it gives no pick; the wheels are never picked.
  EXPECT_EQ(ms::MaxPicks(slots, 2), (std::vector<uint32_t>{kEx18}));
  EXPECT_EQ(ms::MaxPicks(slots, 41), (std::vector<uint32_t>{kBumfOffr}));
  EXPECT_EQ(ms::MaxPicks(slots, 11), (std::vector<uint32_t>{kBumfStock, kEx13}));
  EXPECT_TRUE(ms::MaxPicks(slots, 0).empty());   // its only part is a rim
  EXPECT_TRUE(ms::MaxPicks(slots, 12).empty());  // sells none of them
}

namespace {
constexpr uint32_t kBumfX1 = 0x0B0F00A1, kBumfX2 = 0x0B0F00A2, kResprayPart = 0x45F000A3;  // no name anywhere
}  // namespace

TEST(ModShop, SlotsForListOwnThenSharedWithoutRespray) {
  // A shared part Leonida's table does not name, whose name is recovered from its hash.
  const uint32_t histr = ms::Joaat("buccaneer_exhaust_histr_19");
  ASSERT_TRUE(ms::PartName(histr).empty());
  World w({{kBumfX1, kBumf}, {kBumfX2, kBumf}, {kResprayPart, ms::kRespraySlot}, {histr, kExhaust}});
  w.ModSet(kSetA, {kBumfX2, kResprayPart, kEx13, histr});
  w.Record(kModel2, {kBumfStock, kBumfX1, kResprayPart}, {kSetA}, {});
  const ms::Catalog c = ms::BuildCatalog(*w.g, w.t, nullptr, nullptr);
  const ms::ModelRecord* r = ms::PickRecord(c, kModel2, {});
  ASSERT_NE(r, nullptr);
  const std::vector<ms::Slot> slots = ms::SlotsFor(*w.g, c, *r);
  // The respray slot (own or shared) stays on the Paint pages; own parts first, then shared, game order.
  ASSERT_EQ(slots.size(), 2u);
  for (const ms::Slot& s : slots) EXPECT_NE(s.slot, ms::kRespraySlot);
  EXPECT_EQ(slots[0].slot, kBumf);
  ASSERT_EQ(slots[0].options.size(), 3u);
  EXPECT_EQ(slots[0].options[0].item, kBumfStock);
  EXPECT_EQ(slots[0].options[1].item, kBumfX1);
  EXPECT_EQ(slots[0].options[2].item, kBumfX2);
  // An unnamed part: the slot's name and its number among the slot's unnamed parts.
  EXPECT_EQ(slots[0].options[0].label, "Buccaneer Bumf 1");
  EXPECT_EQ(slots[0].options[1].label, "Front bumper 1");
  EXPECT_EQ(slots[0].options[2].label, "Front bumper 2");
  EXPECT_EQ(slots[1].slot, kExhaust);
  ASSERT_EQ(slots[1].options.size(), 2u);
  EXPECT_EQ(slots[1].options[0].label, "Buccaneer Exhaust Mu 13");  // a shared part keeps Leonida's name
  EXPECT_EQ(slots[1].options[1].label, "Buccaneer Exhaust Histr 19");
  EXPECT_EQ(slots[1].options[1].name, "buccaneer_exhaust_histr_19");
}

TEST(ModShop, NamesAndColourLabels) {
  EXPECT_EQ(ms::PartName(0x0025DEA7), "Buccaneer Exhaust Mu 18");
  EXPECT_EQ(ms::PartName(0x00000001), "");
  EXPECT_EQ(ms::SlotName(0x12345678, {}), "More parts 0x12345678 (0 parts)");
  EXPECT_EQ(ms::SlotName(ms::kLiverySlot, {}), "Livery");
  EXPECT_EQ(ms::ColourLabel(4, std::nullopt), "Colour 5");
  EXPECT_EQ(ms::ColourLabel(0, 0xC81414), "Red #C81414");
  EXPECT_EQ(ms::ColourLabel(0, 0x101010), "Black #101010");
}

// ---- the shop on the fake car ----

TEST(ModShop, NoCarSaysSoAndChangesNothing) {
  Attached a;
  const ms::CarView v = a.shop.View(EntityHandle{});
  EXPECT_FALSE(v.car);
  EXPECT_EQ(v.why, "get in a car first");
  EXPECT_NE(a.shop.Fit(EntityHandle{}, kBumf, kBumfOffr).find("get in a car first"), std::string::npos);
  EXPECT_NE(a.shop.MaxUpgrades(EntityHandle{}, 11).find("get in a car first"), std::string::npos);
  EXPECT_NE(a.shop.DumpParts(EntityHandle{}).find("get in a car first"), std::string::npos);
  EXPECT_NE(a.shop.PaintNext(EntityHandle{}).find("get in a car first"), std::string::npos);
  EXPECT_NE(a.shop.ResetToStock(EntityHandle{}).find("get in a car first"), std::string::npos);
  EXPECT_TRUE(a.w.g->installs.empty());
  EXPECT_EQ(a.w.g->swaps, 0);
  const ms::CarView gone = a.shop.View(EntityHandle{0x999, 1});
  EXPECT_EQ(gone.why, "this car was not found in the game's vehicle pool");
}

TEST(ModShop, ViewFitMaxUpgradesPaintAndResetToStock) {
  Attached a;
  World& w = a.w;
  const std::vector<uintptr_t> stock = w.List();
  PlantShops(w);  // before the catalog is read (on the first CatalogReady)
  ASSERT_TRUE(WaitCatalog(a.shop));
  ms::CarView v = a.shop.View(w.car);
  ASSERT_TRUE(v.car);
  EXPECT_TRUE(v.catalog);
  EXPECT_EQ(v.model, kModel);
  EXPECT_EQ(v.fitted.at(kBumf), kBumfStock);
  EXPECT_EQ(v.fitted.at(kExhaust), kEx9);
  EXPECT_EQ(v.slots.size(), 4u);
  ASSERT_EQ(v.colours.size(), size_t(kColours));
  EXPECT_EQ(v.colours[2].label, "Red #C81414");  // named from the paint registry
  EXPECT_EQ(v.colours[0].label, "Colour 1");
  EXPECT_FALSE(v.changed);
  // The car's shops (one record: no candidates line).
  EXPECT_EQ(v.served, kServes);
  EXPECT_EQ(ShopIds(v.shops), (std::vector<int>{2, 0, 11, 41}));
  EXPECT_TRUE(std::none_of(a.log.begin(), a.log.end(),
                           [](const std::string& l) { return l.find("mod shop: model ") == 0; }));

  // One body part.
  a.shop.Fit(w.car, kBumf, kBumfOffr);
  EXPECT_EQ(w.List()[0], w.def.at(kBumfOffr));
  v = a.shop.View(w.car);
  EXPECT_TRUE(v.changed);
  EXPECT_EQ(v.fitted.at(kBumf), kBumfOffr);
  EXPECT_EQ(v.stock.at(kBumf), kBumfStock);
  // Wheels (stock had none).
  a.shop.Fit(w.car, ms::kWheelsSlot, kRim15);
  EXPECT_TRUE(w.Holds(w.def.at(kRim15)));
  // Max upgrades of a shop that does not serve this car (5 sells Mu 18 but is not in its served set): refused.
  w.g->installs.clear();
  std::string line = a.shop.MaxUpgrades(w.car, 5);
  EXPECT_NE(line.find("Max upgrades (Capri Classic): this shop does not serve this car"), std::string::npos) << line;
  EXPECT_NE(a.shop.MaxUpgrades(w.car, 64).find("does not serve this car"), std::string::npos);
  EXPECT_TRUE(w.g->installs.empty());
  // Max upgrades of one shop: its top part in each slot where it sells one, not already fitted.
  line = a.shop.MaxUpgrades(w.car, 2);
  EXPECT_NE(line.find("(Euroform Automotive): 1 part(s) installed over 1 slot(s) (0 already top)"),
            std::string::npos) << line;
  ASSERT_EQ(w.g->installs.size(), 1u);
  EXPECT_EQ(w.g->installs[0].first, w.def.at(kEx18));
  EXPECT_FALSE(w.g->installs[0].second);
  EXPECT_EQ(a.shop.View(w.car).fitted.at(kExhaust), kEx18);
  // A second press installs nothing.
  line = a.shop.MaxUpgrades(w.car, 2);
  EXPECT_NE(line.find("(Euroform Automotive): 0 part(s) installed over 1 slot(s) (1 already top)"),
            std::string::npos) << line;
  EXPECT_EQ(w.g->installs.size(), 1u);
  line = a.shop.MaxUpgrades(w.car, 41);
  EXPECT_NE(line.find("0 part(s) installed over 1 slot(s) (1 already top)"), std::string::npos) << line;
  line = a.shop.MaxUpgrades(w.car, 12);
  EXPECT_NE(line.find("Max upgrades (Ledford): the game lists no such parts for this car"), std::string::npos)
      << line;
  EXPECT_EQ(w.g->installs.size(), 1u);
  // Primary colour: the 7th entry of the colour table; the list entry now holds the sibling definition.
  a.shop.PaintIndex(w.car, ms::kColourStride, 7);
  EXPECT_TRUE(w.Holds(w.paint_defs[7]));
  // Rainbow: the next colour.
  a.shop.PaintNext(w.car);
  EXPECT_TRUE(w.Holds(w.paint_defs[8]));
  // The part data dump: one line per part, the definition's bytes.
  a.log.clear();
  EXPECT_NE(a.shop.DumpParts(w.car).find("9 part(s)"), std::string::npos);
  EXPECT_TRUE(std::any_of(a.log.begin(), a.log.end(), [](const std::string& l) {
    return l.find("mod shop dump: part 0x22555707 buccaneer_bumf_offr_04a def ") == 0;
  }));
  // The chosen record: 0xD0 bytes of its appearance object (to check +0xA0 / +0xB8 in game), its shop sets in hex,
  // and 0x48 bytes of each part's key record (+0x40: the shops that sell it).
  auto hex_digits = [](const std::string& l, const std::string& from, const std::string& to) {
    const size_t a0 = l.find(from);
    if (a0 == std::string::npos) return size_t{0};
    const size_t b0 = to.empty() ? l.size() : l.find(to, a0 + from.size());
    size_t n = 0;
    for (size_t i = a0 + from.size(); i < std::min(b0, l.size()); ++i) n += std::isxdigit(uint8_t(l[i])) ? 1 : 0;
    return n;
  };
  const auto app_line = std::find_if(a.log.begin(), a.log.end(), [](const std::string& l) {
    return l.find("mod shop dump: appearance object ") == 0;
  });
  ASSERT_NE(app_line, a.log.end());
  EXPECT_EQ(hex_digits(*app_line, "appearance object ", ""), 2u * 0xD0);
  char shops_line[160];
  std::snprintf(shops_line, sizeof shops_line, "mod shop dump: record 0x%llX serves 0x%llX specialist 0x%llX",
                static_cast<unsigned long long>(w.app), static_cast<unsigned long long>(kServes),
                static_cast<unsigned long long>(Bit(2)));
  EXPECT_NE(std::find(a.log.begin(), a.log.end(), std::string(shops_line)), a.log.end()) << shops_line;
  const auto part_line = std::find_if(a.log.begin(), a.log.end(), [](const std::string& l) {
    return l.find("mod shop dump: part 0x22555707 ") == 0;
  });
  ASSERT_NE(part_line, a.log.end());
  EXPECT_EQ(hex_digits(*part_line, " key ", " entry "), 2u * 0x48) << *part_line;
  // Stock of one slot: the exhaust back.
  a.shop.Fit(w.car, kExhaust, 0);
  EXPECT_EQ(a.shop.View(w.car).fitted.at(kExhaust), kEx9);

  // Reset to stock: the list is the stock list again (parts put back, added slots emptied, paint restored).
  w.g->rebuilds = 0;
  const size_t before_reset = w.g->installs.size();
  const std::string reset = a.shop.ResetToStock(w.car);
  a.Settle();  // the game's removals and the shop's check of them
  for (size_t i = before_reset; i < w.g->installs.size(); ++i)
    EXPECT_TRUE(w.g->installs[i].second) << "Reset installs with more=true, then rebuilds once";
  std::vector<uintptr_t> now = w.List(), want = stock;
  std::sort(now.begin(), now.end());
  std::sort(want.begin(), want.end());
  EXPECT_EQ(now, want) << reset;
  EXPECT_NE(reset.find("1 paint entry restored"), std::string::npos) << reset;
  EXPECT_EQ(w.g->rebuilds, 1) << reset;  // one rebuild at the end
  EXPECT_FALSE(a.shop.View(w.car).changed);
  EXPECT_NE(a.shop.ResetToStock(w.car).find("has not changed this car"), std::string::npos);
}

TEST(ModShop, StockPutsBackWhatAnotherPartTookOff) {
  Attached a;
  World& w = a.w;
  ASSERT_TRUE(WaitCatalog(a.shop));
  // The rim (wheels slot, empty at stock) takes the stock bumper off when it goes on.
  w.g->evicts[w.def.at(kRim15)] = kBumf;
  a.shop.Fit(w.car, ms::kWheelsSlot, kRim15);
  ASSERT_FALSE(w.Holds(w.def.at(kBumfStock)));
  // Stock on the wheels slot: the rim goes and the stock bumper comes back.
  const std::string line = a.shop.Fit(w.car, ms::kWheelsSlot, 0);
  EXPECT_NE(line.find("emptied"), std::string::npos) << line;
  EXPECT_NE(line.find("1 stock part(s) another change took off put back"), std::string::npos) << line;
  a.Settle();
  EXPECT_FALSE(w.Holds(w.def.at(kRim15)));
  EXPECT_TRUE(w.Holds(w.def.at(kBumfStock)));
  // Also from a slot that is itself stock: Stock on the bumper slot after the rim went on again.
  a.shop.Fit(w.car, ms::kWheelsSlot, kRim15);
  const std::string again = a.shop.Fit(w.car, kBumf, 0);
  EXPECT_TRUE(w.Holds(w.def.at(kBumfStock))) << again;
}

namespace {
struct Candidate {
  uintptr_t object;
  size_t in_own, own;
};
// The record-choice log line: the chosen record, then every candidate's score, the chosen one marked.
std::string CandidatesLine(uintptr_t chosen, size_t k, size_t n, const std::vector<Candidate>& all) {
  char buf[200];
  std::snprintf(buf, sizeof buf,
                "mod shop: model 1122334455667788 has %zu records; using 0x%llX (%zu of %zu fitted parts in its own "
                "list); candidates:",
                all.size(), static_cast<unsigned long long>(chosen), k, n);
  std::string out = buf;
  for (size_t i = 0; i < all.size(); ++i) {
    std::snprintf(buf, sizeof buf, "%s 0x%llX: %zu of %zu fitted, own %zu%s", i ? ";" : "",
                  static_cast<unsigned long long>(all[i].object), all[i].in_own, n, all[i].own,
                  all[i].object == chosen ? " (chosen)" : "");
    out += buf;
  }
  return out;
}
}  // namespace

TEST(ModShop, ViewPicksTheRecordByFittedPartsAndLogsTheCandidatesOnce) {
  Attached a;
  World& w = a.w;
  PlantShops(w);
  // A second record of the car's model (a police variant): its own list holds all three fitted items (stock bumper,
  // Exhaust Mu 9 and the paint), the first record's two.
  const uintptr_t second = w.Record(kModel, {kBumfStock, kEx9, 0xD0000003u}, {}, {}, Bit(11));
  ASSERT_TRUE(WaitCatalog(a.shop));
  ms::CarView v = a.shop.View(w.car);
  ASSERT_TRUE(v.car);
  // Its parts only (the paint item is not in the item registry), its shops.
  ASSERT_EQ(v.slots.size(), 2u);
  EXPECT_EQ(v.slots[0].options.size(), 1u);
  EXPECT_EQ(v.slots[1].options.size(), 1u);
  EXPECT_EQ(v.served, Bit(11));
  ASSERT_EQ(ShopIds(v.shops), (std::vector<int>{11}));
  EXPECT_EQ(v.shops[0].parts, 2u);
  v = a.shop.View(w.car);
  // Every candidate with its score (fitted parts in its own list, own size), the chosen one marked.
  const std::string want = CandidatesLine(second, 3, 3, {{w.app, 2, 11}, {second, 3, 3}});
  EXPECT_EQ(std::count(a.log.begin(), a.log.end(), want), 1) << want;
  EXPECT_EQ(std::count_if(a.log.begin(), a.log.end(),
                          [](const std::string& l) { return l.find("mod shop: model ") == 0; }),
            1);
  // Max upgrades uses the same record: shop 11's top part in each of its slots is fitted already.
  const std::string line = a.shop.MaxUpgrades(w.car, 11);
  EXPECT_NE(line.find("0 part(s) installed over 2 slot(s) (2 already top)"), std::string::npos) << line;
  // A second car of the same model whose fitted parts pick the other record: logged too.
  w.g->W64(w.list, w.def.at(kBumfOffr));
  w.g->W64(w.list + 8, w.def.at(kEx13));
  const EntityHandle other{0x1235, 0x78};
  w.g->handle = other;
  v = a.shop.View(other);
  ASSERT_TRUE(v.car);
  const std::string want2 = CandidatesLine(w.app, 2, 3, {{w.app, 2, 11}, {second, 1, 3}});
  EXPECT_EQ(std::count(a.log.begin(), a.log.end(), want2), 1) << want2;
  // A third car picking the first record again: not logged again (once per model and chosen record).
  const EntityHandle third{0x1236, 0x79};
  w.g->handle = third;
  ASSERT_TRUE(a.shop.View(third).car);
  EXPECT_EQ(std::count_if(a.log.begin(), a.log.end(),
                          [](const std::string& l) { return l.find("mod shop: model ") == 0; }),
            2);
}

TEST(ModShop, ViewKeepsTheRecordPickedAtTheFirstView) {
  // Record B's own list holds a bumper no other record has; at stock record A (the model's first) wins the tie.
  Attached a({{kBumfX1, kBumf}});
  World& w = a.w;
  const uintptr_t b = w.Record(kModel, {kBumfX1, kEx9, 0xD0000003u}, {}, {});
  ASSERT_TRUE(WaitCatalog(a.shop));
  ms::CarView v = a.shop.View(w.car);
  ASSERT_EQ(v.slots.size(), 4u);  // A's slots
  // Fit B's own bumper: B now holds 3 of the 3 fitted items, A 1. The car keeps A.
  a.shop.Fit(w.car, kBumf, kBumfX1);
  ASSERT_TRUE(w.Holds(w.def.at(kBumfX1)));
  v = a.shop.View(w.car);
  ASSERT_EQ(v.slots.size(), 4u);
  for (const ms::Slot& s : v.slots)
    for (const ms::Option& o : s.options) EXPECT_NE(o.item, kBumfX1);
  // Max upgrades uses the same record (A's exhausts, no shop set here: nothing served, so refused).
  EXPECT_NE(a.shop.MaxUpgrades(w.car, 11).find("does not serve this car"), std::string::npos);
  // The candidates line once, naming A at its first View (2 of 3 fitted parts; B ties at 2 with a shorter own list).
  const std::string want = CandidatesLine(w.app, 2, 3, {{w.app, 2, 11}, {b, 2, 3}});
  EXPECT_EQ(std::count(a.log.begin(), a.log.end(), want), 1) << want;
  EXPECT_EQ(std::count_if(a.log.begin(), a.log.end(),
                          [](const std::string& l) { return l.find("mod shop: model ") == 0; }),
            1);
  EXPECT_NE(b, w.app);
}

TEST(ModShop, ACarWhoseModelHasNoRecordListsNothing) {
  Attached a;
  World& w = a.w;
  PlantShops(w);
  w.g->W64(w.g->R64(w.g->vehicle + 0x20) + 0x60, 0x99);  // a model the catalog has no record of
  ASSERT_TRUE(WaitCatalog(a.shop));
  const ms::CarView v = a.shop.View(w.car);
  ASSERT_TRUE(v.car);
  EXPECT_TRUE(v.catalog);
  EXPECT_EQ(v.model, 0x99u);
  EXPECT_TRUE(v.slots.empty());
  EXPECT_TRUE(v.shops.empty());
  EXPECT_EQ(v.served, 0u);
  const std::string line = a.shop.MaxUpgrades(w.car, 11);
  EXPECT_NE(line.find("the game lists no such parts for this car"), std::string::npos) << line;
  EXPECT_TRUE(w.g->installs.empty());
}

TEST(ModShop, StandardShopIsTheCarOrBikeShopTheCarIsServedBy) {
  EXPECT_EQ(ms::StandardShopFor(Bit(2) | Bit(11) | Bit(16)), 11);  // a car (11 first)
  EXPECT_EQ(ms::StandardShopFor(Bit(13) | Bit(16)), 16);           // a bike
  EXPECT_EQ(ms::StandardShopFor(Bit(2) | Bit(41)), -1);            // neither
  EXPECT_EQ(ms::StandardShopFor(0), -1);
}

// ---- Ruling R16b: a shop page also lists the car's standard layer (StandardShopFor) ----

namespace {
// Three transmission levels in one shared mod set, listed in the game's data order (mod set 0x9D92380C lists
// 0xFB581211, 0x31CA7EF5, 0x20D4DD0A): "T3", "T2", "T1". T1 is sold by Euroform (2) and others; T2 and T3 by the
// standard layer (11) and 42 only.
constexpr uint32_t kTransmission = 0x03BC4FB4;
constexpr uint32_t kT3 = 0xFB581211, kT2 = 0x31CA7EF5, kT1 = 0x20D4DD0A, kSetT = 0x9D92380C;

void PlantTransmission(World& w) {
  w.ModSet(kSetT, {kT3, kT2, kT1});
  w.Names(w.app + 0x38, {kSetT});
  w.Sells(kT1, Bit(0) | Bit(2) | Bit(41));
  w.Sells(kT2, Bit(11) | Bit(42));
  w.Sells(kT3, Bit(11) | Bit(42));
}

const ms::Slot* SlotOf(const std::vector<ms::Slot>& slots, uint32_t slot) {
  for (const ms::Slot& s : slots)
    if (s.slot == slot) return &s;
  return nullptr;
}
}  // namespace

TEST(ModShop, ShopRowsCountTheStandardLayerTheirPagesList) {
  World w({{kT3, kTransmission}, {kT2, kTransmission}, {kT1, kTransmission}});
  PlantShops(w);
  PlantTransmission(w);
  const ms::Catalog c = ms::BuildCatalog(*w.g, w.t, nullptr, nullptr);
  const ms::ModelRecord* r = ms::PickRecord(c, kModel, {});
  ASSERT_NE(r, nullptr);
  const std::vector<ms::Slot> slots = ms::SlotsFor(*w.g, c, *r);
  const ms::Slot* tr = SlotOf(slots, kTransmission);
  ASSERT_NE(tr, nullptr);
  ASSERT_EQ(tr->options.size(), 3u);  // game order, unsorted
  EXPECT_EQ(tr->options[0].item, kT3);
  EXPECT_EQ(tr->options[1].item, kT2);
  EXPECT_EQ(tr->options[2].item, kT1);
  const uint64_t served = ms::ServedBy(slots, *r);
  // The page of a brand shop: its own shop and the standard layer; the standard layer's page: itself.
  EXPECT_EQ(ms::PageShops(2, served), Bit(2) | Bit(11));
  EXPECT_EQ(ms::PageShops(11, served), Bit(11));
  EXPECT_EQ(ms::PageShops(2, Bit(2) | Bit(41)), Bit(2));  // no standard layer
  EXPECT_EQ(ms::PageShops(64, served), 0u);
  // Counts: Euroform's own Exhaust Mu 13, 18 and T1, plus the standard layer's stock bumper, Exhaust Mu 9, Rim Race
  // 8, T3 and T2 (Mu 13 once).
  const std::vector<ms::ShopGroup> shops = ms::ShopsFor(slots, *r);
  ASSERT_EQ(ShopIds(shops), (std::vector<int>{2, 0, 11, 41}));
  EXPECT_EQ(shops[0].parts, 8u);
  EXPECT_EQ(shops[2].parts, 6u);  // the standard row: its own parts only, as before (+ T3, T2)
  // Max upgrades is unchanged (R13): shop 2's own last part per slot; the standard layer's parts are never its picks.
  EXPECT_EQ(ms::MaxPicks(slots, 2), (std::vector<uint32_t>{kEx18, kT1}));
  EXPECT_EQ(ms::MaxPicks(slots, 11), (std::vector<uint32_t>{kBumfStock, kEx13, kT2}));
}

TEST(ModShop, MaxUpgradesOfABrandShopStaysOnItsOwnLevel) {
  Attached a({{kT3, kTransmission}, {kT2, kTransmission}, {kT1, kTransmission}});
  World& w = a.w;
  PlantShops(w);
  PlantTransmission(w);
  ASSERT_TRUE(WaitCatalog(a.shop));
  const ms::CarView v = a.shop.View(w.car);
  ASSERT_FALSE(v.shops.empty());
  EXPECT_EQ(v.shops[0].shop, 2);
  EXPECT_EQ(v.shops[0].parts, 8u);
  const std::string line = a.shop.MaxUpgrades(w.car, 2);
  EXPECT_NE(line.find("2 part(s) installed over 2 slot(s)"), std::string::npos) << line;
  EXPECT_TRUE(w.Holds(w.def.at(kT1)));
  EXPECT_FALSE(w.Holds(w.def.at(kT2)));
  EXPECT_FALSE(w.Holds(w.def.at(kT3)));
  // Served by 11: no "no standard-parts shop" line.
  for (const std::string& l : a.log) EXPECT_EQ(l.find("no standard-parts shop"), std::string::npos) << l;
}

TEST(ModShop, ACarNoStandardShopServesLogsItOnce) {
  Attached a;
  World& w = a.w;
  PlantShops(w);
  w.g->W64(w.app + 0xA0, Bit(0) | Bit(2) | Bit(41));  // no 11, no 16
  ASSERT_TRUE(WaitCatalog(a.shop));
  ms::CarView v = a.shop.View(w.car);
  ASSERT_EQ(ShopIds(v.shops), (std::vector<int>{2, 0, 41}));
  EXPECT_EQ(v.shops[0].parts, 2u);  // Euroform's own parts only
  v = a.shop.View(w.car);
  const std::string want =
      "mod shop: no standard-parts shop serves this car; shop pages show only each shop's own parts";
  EXPECT_EQ(std::count(a.log.begin(), a.log.end(), want), 1);
}

TEST(ModShop, NamesTheMaterialAndColourSlotsTheUserRead) {
  EXPECT_EQ(ms::SlotName(0xA4148D12, {}), "Exhaust colour");
  EXPECT_EQ(ms::SlotName(0xAD04B881, {}), "Hood material");
  EXPECT_EQ(ms::SlotName(0x0C11AE5A, {}), "Front bumper material");
  EXPECT_EQ(ms::SlotName(0x18EC47FB, {}), "Rear bumper material");
  EXPECT_EQ(ms::SlotName(0x0D18AAB9, {}), "Mirror material");
  EXPECT_EQ(ms::SlotName(0x138DFF3F, {}), "Roof material");
  EXPECT_EQ(ms::SlotName(0x1B5879F1, {}), "Spoiler material");
  EXPECT_EQ(ms::SlotName(0x2D2757FB, {}), "Trim material");
  EXPECT_EQ(ms::SlotName(0x46268FEE, {}), "Customizable liveries");
}

TEST(ModShopNames, HashesNamesSlotsAndShops) {
  // The game's names (in-game log of 2026-12-11, Comet7).
  EXPECT_EQ(ms::Joaat("comet7_bumf_offr_04a"), 0x7AC793B4u);
  EXPECT_EQ(ms::Joaat("bumper_f"), 0xE7A4B1F5u);
  EXPECT_EQ(ms::SlotName(0xE7A4B1F5, {}), "Front bumper");
  EXPECT_EQ(ms::SlotName(0x8D48FD33, {}), "Rear bumper");
  EXPECT_EQ(ms::SlotName(0x80116E55, {}), "Exhaust");
  EXPECT_EQ(ms::SlotName(0x473DDC0C, {}), "Splitter");
  EXPECT_EQ(ms::SlotName(0x75705483, {}), "Interior rollcage");
  // Leonida's slot table, and the slots named by hashing (in-game dump of a Primo, 2026-12-11).
  EXPECT_EQ(ms::SlotName(0x9BBFB64C, {}), "Body kit");
  EXPECT_EQ(ms::SlotName(0xFF4FB4A6, {}), "Roof attachments");
  EXPECT_EQ(ms::SlotName(0x0796D948, {}), "Bonnet catches");
  EXPECT_EQ(ms::SlotName(0xB341236F, {}), "Stickers windows side");
  EXPECT_EQ(ms::SlotName(ms::Joaat("stickers_body_main"), {}), "Stickers body main");
  EXPECT_EQ(ms::SlotName(ms::Joaat("propset_interior_seat"), {}), "Seat props");
  EXPECT_EQ(ms::SlotName(ms::Joaat("propset_interior"), {}), "Interior props");
  // Seen in the game's own mod shop by the user (2026-12-12): the paint stripes slot.
  EXPECT_EQ(ms::SlotName(0x46268FEE, {}), "Customizable liveries");
  EXPECT_EQ(ms::PrettyName("comet7_exhaust_histr_19"), "Comet7 Exhaust Histr 19");
  const ms::NameParts p = ms::SplitName("comet7_bumf_offr_04a");
  EXPECT_EQ(p.car, "comet7");
  EXPECT_EQ(p.part, "bumf");
  EXPECT_EQ(p.tag, "offr");
  EXPECT_EQ(ms::SplitName("Comet7 Spoiler 2").tag, "");
  // Our names of the game's shops (constraints table), "Shop N" for the others.
  EXPECT_EQ(ms::ShopName(0), "Rideout Customs");
  EXPECT_EQ(ms::ShopName(11), "Any car shop (standard parts)");
  EXPECT_EQ(ms::ShopName(41), "One-Eyed Willie's Auto Shop");
  EXPECT_EQ(ms::ShopName(42), "Shop 42");
  EXPECT_EQ(ms::ShopName(1), "Shop 1");
}

TEST(ModShopNames, RecoversNamesLeonidaDoesNotHave) {
  // Comet7 parts from the in-game log that Leonida's table does not name, with one it does (its car word).
  const std::vector<uint32_t> items{0xCD4DC89F, 0x493FBD40, 0x4B78B8B3, 0x12345678};
  const auto got = ms::RecoverNames(items, {"comet7_bonnet_01"});
  EXPECT_EQ(got.at(0xCD4DC89F), "comet7_exhaust_histr_19");
  EXPECT_EQ(got.at(0x493FBD40), "comet7_splitter_histr_20");
  EXPECT_EQ(got.at(0x4B78B8B3), "comet7_exhaust_histr_41");
  EXPECT_EQ(got.count(0x12345678), 0u);  // nothing is guessed
  // Without a known name the car word is found from the parts themselves.
  const auto probe = ms::RecoverNames({ms::Joaat("comet7_spoiler_02"), ms::Joaat("comet7_bumr_offr_01")}, {});
  EXPECT_EQ(probe.size(), 2u);
}

TEST(ModShop, PaintByIndexAndHash) {
  Attached a;
  World& w = a.w;
  a.shop.PaintIndex(w.car, ms::kColourStride, kColours + 1);  // wraps to entry 1
  EXPECT_EQ(w.List()[2], w.paint_defs[1]);
  a.shop.PaintHash(w.car, w.colour_hashes[5]);
  EXPECT_EQ(w.List()[2], w.paint_defs[5]);
  const std::string no = a.shop.PaintHash(w.car, 0x12345678);
  EXPECT_NE(no.find("no painted part has that colour"), std::string::npos) << no;
  EXPECT_EQ(w.List()[2], w.paint_defs[5]);
  // Reset puts the stock paint back even after several resprays.
  a.shop.ResetToStock(w.car);
  EXPECT_EQ(w.List()[2], w.paint_defs[3]);
}

// ---- Stock undoes everything a fit added (companion parts; controller Ruling R14) ----

namespace {
constexpr uint32_t kLightsSlot = 0x1E614435;                    // in game: "Lights front 1"
constexpr uint32_t kSlotT = 0x0D0D0005, kSlotU = 0x0D0D0006;    // the companions' own slots
constexpr uint32_t kLightX = 0x5A000001, kLightY = 0x5A000002;  // options of the lights slot
constexpr uint32_t kCompC = 0x5B000001, kCompD = 0x5B000002;    // their companions (slots T, U)
constexpr uint32_t kStockP = 0x5B000003;                        // a stock part in slot T
constexpr uint32_t kLightZ = 0x5A000003;                        // a part of slot T, fitted on purpose
constexpr uint32_t kCompZero = 0x5B000010, kCompResp = 0x5B000011;  // companions in slot 0 / the respray slot
constexpr uint32_t kStockR = 0x5B000012;                            // a stock part in the respray slot

const std::vector<std::pair<uint32_t, uint32_t>> kCompanionItems = {
    {kLightX, kLightsSlot}, {kLightY, kLightsSlot}, {kCompC, kSlotT}, {kCompD, kSlotU},
    {kStockP, kSlotT},      {kLightZ, kSlotT},      {kCompZero, 0},  {kCompResp, ms::kRespraySlot},
    {kStockR, ms::kRespraySlot}};

std::vector<uintptr_t> Sorted(std::vector<uintptr_t> v) {
  std::sort(v.begin(), v.end());
  return v;
}
bool Logged(const std::vector<std::string>& log, std::string_view part) {
  return std::any_of(log.begin(), log.end(), [&](const std::string& l) { return l.find(part) != std::string::npos; });
}
bool Removed(const FakeGame& g, uint32_t slot) {
  return std::find(g.removes.begin(), g.removes.end(), slot) != g.removes.end();
}
// REMOVE_VEHICLE_CUSTOM_ITEM was called with this item.
bool ItemRemoved(const FakeGame& g, uint32_t item) {
  return std::find(g.item_removes.begin(), g.item_removes.end(), item) != g.item_removes.end();
}
}  // namespace

TEST(ModShop, StockRemovesTheCompanionAFitAdded) {
  Attached a(kCompanionItems);
  World& w = a.w;
  ASSERT_TRUE(WaitCatalog(a.shop));
  w.g->companions[w.def.at(kLightX)] = {w.def.at(kCompC)};
  const std::vector<uintptr_t> stock = w.List();
  const std::string fit = a.shop.Fit(w.car, kLightsSlot, kLightX);
  EXPECT_TRUE(w.Holds(w.def.at(kLightX)));
  ASSERT_TRUE(w.Holds(w.def.at(kCompC)));
  // The fit line keeps its first part and adds the list diff.
  EXPECT_EQ(fit.find("mod shop: fit 0x5A000001 in slot 0x1E614435"), 0u) << fit;
  EXPECT_NE(fit.find(": list 3 -> 5; added "), std::string::npos) << fit;
  EXPECT_NE(fit.find("=0x5A000001@0x1E614435"), std::string::npos) << fit;
  EXPECT_NE(fit.find("=0x5B000001@0x0D0D0005"), std::string::npos) << fit;
  EXPECT_NE(fit.find("; removed none"), std::string::npos) << fit;
  // Stock on the lights slot: the light and its companion go.
  a.log.clear();
  const std::string line = a.shop.Fit(w.car, kLightsSlot, 0);
  EXPECT_TRUE(ItemRemoved(*w.g, kLightX)) << line;
  EXPECT_TRUE(ItemRemoved(*w.g, kCompC)) << line;
  a.Settle();
  EXPECT_FALSE(w.Holds(w.def.at(kLightX)));
  EXPECT_FALSE(w.Holds(w.def.at(kCompC)));
  EXPECT_EQ(Sorted(w.List()), Sorted(stock)) << line;
  EXPECT_TRUE(w.g->removes.empty()) << line;
  EXPECT_TRUE(Logged(a.log, "mod shop: stock check: matches stock")) << line;
  // A second Stock: nothing left to do.
  w.g->removes.clear();
  w.g->item_removes.clear();
  const std::string again = a.shop.Fit(w.car, kLightsSlot, 0);
  EXPECT_NE(again.find("already stock"), std::string::npos) << again;
  EXPECT_TRUE(w.g->removes.empty()) << again;
  EXPECT_TRUE(w.g->item_removes.empty()) << again;
}

TEST(ModShop, StockPutsBackTheStockPartACompanionReplaced) {
  Attached a(kCompanionItems);
  World& w = a.w;
  // Stock has P in slot T; the light's companion C replaces it.
  w.g->W64(w.list + 8 * 3, w.def.at(kStockP));
  w.g->W32(w.g->component + 0x304, 4);
  ASSERT_TRUE(WaitCatalog(a.shop));
  w.g->companions[w.def.at(kLightX)] = {w.def.at(kCompC)};
  const std::vector<uintptr_t> stock = w.List();
  const std::string fit = a.shop.Fit(w.car, kLightsSlot, kLightX);
  ASSERT_FALSE(w.Holds(w.def.at(kStockP)));
  EXPECT_NE(fit.find(": list 4 -> 5; added "), std::string::npos) << fit;
  EXPECT_NE(fit.find("; removed "), std::string::npos) << fit;
  EXPECT_NE(fit.find("=0x5B000003@0x0D0D0005"), std::string::npos) << fit;
  a.log.clear();
  const std::string line = a.shop.Fit(w.car, kLightsSlot, 0);
  a.Settle();
  EXPECT_FALSE(w.Holds(w.def.at(kCompC))) << line;
  EXPECT_TRUE(w.Holds(w.def.at(kStockP))) << line;
  EXPECT_FALSE(w.Holds(w.def.at(kLightX))) << line;
  EXPECT_EQ(Sorted(w.List()), Sorted(stock)) << line;
  EXPECT_TRUE(Logged(a.log, "mod shop: stock check: matches stock")) << line;
}

TEST(ModShop, StockRemovesWhatEveryFitOfTheSlotAdded) {
  Attached a(kCompanionItems);
  World& w = a.w;
  ASSERT_TRUE(WaitCatalog(a.shop));
  w.g->companions[w.def.at(kLightX)] = {w.def.at(kCompC)};
  w.g->companions[w.def.at(kLightY)] = {w.def.at(kCompD)};
  const std::vector<uintptr_t> stock = w.List();
  a.shop.Fit(w.car, kLightsSlot, kLightX);  // X + C
  a.shop.Fit(w.car, kLightsSlot, kLightY);  // Y (replaces X) + D
  a.shop.Fit(w.car, kLightsSlot, kLightX);  // X (replaces Y); C is on already
  ASSERT_TRUE(w.Holds(w.def.at(kCompC)));
  ASSERT_TRUE(w.Holds(w.def.at(kCompD)));
  a.log.clear();
  const std::string line = a.shop.Fit(w.car, kLightsSlot, 0);
  EXPECT_TRUE(ItemRemoved(*w.g, kCompC)) << line;
  EXPECT_TRUE(ItemRemoved(*w.g, kCompD)) << line;
  a.Settle();
  EXPECT_FALSE(w.Holds(w.def.at(kCompC))) << line;
  EXPECT_FALSE(w.Holds(w.def.at(kCompD))) << line;
  EXPECT_EQ(Sorted(w.List()), Sorted(stock)) << line;
  EXPECT_TRUE(Logged(a.log, "mod shop: stock check: matches stock")) << line;
  // Each part taken off once, Y (no longer on the car) not at all.
  EXPECT_EQ(std::count(w.g->item_removes.begin(), w.g->item_removes.end(), kCompC), 1);
  EXPECT_EQ(std::count(w.g->item_removes.begin(), w.g->item_removes.end(), kLightX), 1);
  EXPECT_FALSE(ItemRemoved(*w.g, kLightY));
  EXPECT_TRUE(w.g->removes.empty());
}

TEST(ModShop, ResetToStockRemovesCompanionsAndClearsWhatFitsAdded) {
  Attached a(kCompanionItems);
  World& w = a.w;
  ASSERT_TRUE(WaitCatalog(a.shop));
  w.g->companions[w.def.at(kLightX)] = {w.def.at(kCompC)};
  w.g->companions[w.def.at(kLightY)] = {w.def.at(kCompD)};
  const std::vector<uintptr_t> stock = w.List();
  a.shop.Fit(w.car, kLightsSlot, kLightX);
  a.log.clear();
  const std::string reset = a.shop.ResetToStock(w.car);
  EXPECT_TRUE(ItemRemoved(*w.g, kCompC)) << reset;
  a.Settle();
  EXPECT_EQ(Sorted(w.List()), Sorted(stock)) << reset;
  EXPECT_TRUE(Logged(a.log, "mod shop: stock check: matches stock")) << reset;
  // What the earlier fit added is forgotten: a new fit and its Stock touch only what that fit added.
  a.shop.Fit(w.car, kLightsSlot, kLightY);
  w.g->removes.clear();
  w.g->item_removes.clear();
  a.log.clear();
  const std::string line = a.shop.Fit(w.car, kLightsSlot, 0);
  a.Settle();
  EXPECT_EQ(Sorted(w.List()), Sorted(stock)) << line;
  EXPECT_EQ(w.g->item_removes, (std::vector<uint32_t>{kLightY, kCompD})) << line;
  EXPECT_TRUE(w.g->removes.empty()) << line;
  EXPECT_TRUE(Logged(a.log, "mod shop: stock check: matches stock")) << line;
}

TEST(ModShop, ResetToStockRemovesASecondPartInAStockSlot) {
  Attached a;
  World& w = a.w;
  ASSERT_TRUE(WaitCatalog(a.shop));
  const std::vector<uintptr_t> stock = w.List();
  a.shop.Fit(w.car, kExhaust, kEx13);  // the snapshot
  // The game's list now holds a second definition in the bumper slot, next to the stock one.
  const uint32_t n = w.g->R32(w.g->component + 0x304);
  w.g->W64(w.list + 8 * n, w.def.at(kBumfOffr));
  w.g->W32(w.g->component + 0x304, n + 1);
  a.log.clear();
  const std::string reset = a.shop.ResetToStock(w.car);
  EXPECT_TRUE(ItemRemoved(*w.g, kBumfOffr)) << reset;
  a.Settle();
  EXPECT_FALSE(w.Holds(w.def.at(kBumfOffr))) << reset;
  EXPECT_TRUE(w.Holds(w.def.at(kBumfStock))) << reset;
  EXPECT_EQ(Sorted(w.List()), Sorted(stock)) << reset;
  EXPECT_TRUE(Logged(a.log, "mod shop: stock check: matches stock")) << reset;
}

TEST(ModShop, StockCheckNamesWhatDiffersFromStock) {
  Attached a(kCompanionItems);
  World& w = a.w;
  ASSERT_TRUE(WaitCatalog(a.shop));
  a.shop.Fit(w.car, kExhaust, kEx13);
  a.shop.Fit(w.car, kLightsSlot, kLightX);
  a.log.clear();
  a.shop.Fit(w.car, kLightsSlot, 0);  // the exhaust stays changed
  a.Settle();                          // the stock check comes with the check of the game's remove
  EXPECT_TRUE(Logged(a.log, "mod shop: stock check: extra 0x")) << (a.log.empty() ? "" : a.log.back());
  EXPECT_TRUE(Logged(a.log, "=0x25A4A9A4@0x0E0E0002; missing 0x"));
  EXPECT_TRUE(Logged(a.log, "=0x28732DED@0x0E0E0002"));
}

// ---- round 1: guards (protected slots, parts fitted on purpose, empty reads) ----

TEST(ModShop, StockNeverEmptiesAProtectedSlotACompanionIsIn) {
  Attached a(kCompanionItems);
  World& w = a.w;
  ASSERT_TRUE(WaitCatalog(a.shop));
  w.g->companions[w.def.at(kLightX)] = {w.def.at(kTracker), w.def.at(kCompZero), w.def.at(kCompResp)};
  a.shop.Fit(w.car, kLightsSlot, kLightX);
  ASSERT_TRUE(w.Holds(w.def.at(kTracker)));
  const std::string line = a.shop.Fit(w.car, kLightsSlot, 0);
  a.Settle();
  EXPECT_EQ(w.g->item_removes, (std::vector<uint32_t>{kLightX})) << line;
  EXPECT_TRUE(w.g->removes.empty()) << line;
  EXPECT_TRUE(w.Holds(w.def.at(kTracker))) << line;
  EXPECT_TRUE(w.Holds(w.def.at(kCompZero))) << line;
  EXPECT_TRUE(w.Holds(w.def.at(kCompResp))) << line;
}

TEST(ModShop, ResetNeverEmptiesAProtectedSlotForASecondPart) {
  Attached a(kCompanionItems);
  World& w = a.w;
  w.g->W64(w.list + 8 * 3, w.def.at(kStockR));  // stock has a respray-slot part
  w.g->W32(w.g->component + 0x304, 4);
  ASSERT_TRUE(WaitCatalog(a.shop));
  a.shop.Fit(w.car, kExhaust, kEx13);  // the snapshot
  // A second respray-slot definition next to the stock one.
  const uint32_t n = w.g->R32(w.g->component + 0x304);
  w.g->W64(w.list + 8 * n, w.def.at(kCompResp));
  w.g->W32(w.g->component + 0x304, n + 1);
  const std::string reset = a.shop.ResetToStock(w.car);
  a.Settle();
  EXPECT_EQ(std::count(w.g->removes.begin(), w.g->removes.end(), ms::kRespraySlot), 0) << reset;
  EXPECT_FALSE(ItemRemoved(*w.g, kCompResp)) << reset;
  EXPECT_TRUE(w.Holds(w.def.at(kStockR))) << reset;
  EXPECT_TRUE(w.Holds(w.def.at(kEx9))) << reset;
}

TEST(ModShop, ResetWithAnEmptySnapshotLeavesThePartsAlone) {
  Attached a(kCompanionItems);
  World& w = a.w;
  ASSERT_TRUE(WaitCatalog(a.shop));
  w.g->companions[w.def.at(kLightX)] = {w.def.at(kCompC)};
  w.g->fail_list_reads = 1;  // the snapshot's read
  a.shop.Fit(w.car, kLightsSlot, kLightX);
  const std::vector<uintptr_t> before = w.List();
  w.g->installs.clear();
  w.g->removes.clear();
  a.log.clear();
  const std::string reset = a.shop.ResetToStock(w.car);
  a.Settle();
  EXPECT_TRUE(w.g->removes.empty()) << reset;
  EXPECT_TRUE(w.g->item_removes.empty()) << reset;
  EXPECT_TRUE(w.g->installs.empty()) << reset;
  EXPECT_EQ(w.List(), before) << reset;
  EXPECT_TRUE(Logged(a.log, "mod shop: reset: no record of this car's stock parts; parts left as they are")) << reset;
}

TEST(ModShop, ResetNeverEmptiesAProtectedSlotStockHadEmpty) {
  Attached a(kCompanionItems);
  World& w = a.w;
  ASSERT_TRUE(WaitCatalog(a.shop));
  w.g->companions[w.def.at(kLightX)] = {w.def.at(kTracker), w.def.at(kCompZero), w.def.at(kCompResp)};
  a.shop.Fit(w.car, kLightsSlot, kLightX);
  const std::string reset = a.shop.ResetToStock(w.car);
  a.Settle();
  EXPECT_EQ(w.g->item_removes, (std::vector<uint32_t>{kLightX})) << reset;
  EXPECT_TRUE(w.g->removes.empty()) << reset;
  EXPECT_TRUE(w.Holds(w.def.at(kTracker))) << reset;
  EXPECT_TRUE(w.Holds(w.def.at(kCompZero))) << reset;
  EXPECT_TRUE(w.Holds(w.def.at(kCompResp))) << reset;
  EXPECT_FALSE(w.Holds(w.def.at(kLightX))) << reset;
}

TEST(ModShop, StockLeavesACompanionTheUserThenFittedOnPurpose) {
  Attached a(kCompanionItems);
  World& w = a.w;
  ASSERT_TRUE(WaitCatalog(a.shop));
  w.g->companions[w.def.at(kLightX)] = {w.def.at(kCompC)};
  a.shop.Fit(w.car, kLightsSlot, kLightX);  // X + C (in T)
  a.shop.Fit(w.car, kSlotT, 0);             // Stock T: C goes
  a.Settle();
  ASSERT_FALSE(w.Holds(w.def.at(kCompC)));
  a.shop.Fit(w.car, kSlotT, kCompC);  // C in T, on purpose
  ASSERT_TRUE(w.Holds(w.def.at(kCompC)));
  w.g->removes.clear();
  w.g->item_removes.clear();
  const std::string line = a.shop.Fit(w.car, kLightsSlot, 0);
  a.Settle();
  EXPECT_TRUE(w.Holds(w.def.at(kCompC))) << line;
  EXPECT_FALSE(w.Holds(w.def.at(kLightX))) << line;
  EXPECT_EQ(w.g->item_removes, (std::vector<uint32_t>{kLightX})) << line;
  EXPECT_TRUE(w.g->removes.empty()) << line;
}

TEST(ModShop, StockKeepsASlotTheUserFittedOnPurpose) {
  Attached a(kCompanionItems);
  World& w = a.w;
  ASSERT_TRUE(WaitCatalog(a.shop));
  w.g->companions[w.def.at(kLightX)] = {w.def.at(kCompC)};
  w.g->stacks.insert(w.def.at(kLightZ));    // Z goes on next to C (two definitions in slot T)
  a.shop.Fit(w.car, kLightsSlot, kLightX);  // X + C (in T)
  a.shop.Fit(w.car, kSlotT, kLightZ);       // Z in T, on purpose
  ASSERT_TRUE(w.Holds(w.def.at(kCompC)));
  ASSERT_TRUE(w.Holds(w.def.at(kLightZ)));
  w.g->removes.clear();
  const std::string line = a.shop.Fit(w.car, kLightsSlot, 0);
  a.Settle();
  EXPECT_EQ(w.g->item_removes, (std::vector<uint32_t>{kLightX})) << line;
  EXPECT_TRUE(w.g->removes.empty()) << line;
  EXPECT_TRUE(w.Holds(w.def.at(kLightZ))) << line;
  EXPECT_NE(line.find("kept 0x0D0D0005 (fitted on purpose)"), std::string::npos) << line;
}

TEST(ModShop, AFitWhoseListReadFailedRecordsNothing) {
  Attached a(kCompanionItems);
  World& w = a.w;
  ASSERT_TRUE(WaitCatalog(a.shop));
  w.g->companions[w.def.at(kLightX)] = {w.def.at(kCompC)};
  a.shop.Fit(w.car, kExhaust, kEx13);  // the snapshot
  w.g->fail_list_reads = 1;            // the fit's before-read
  a.shop.Fit(w.car, kLightsSlot, kLightX);
  ASSERT_TRUE(w.Holds(w.def.at(kCompC)));
  w.g->removes.clear();
  const std::string line = a.shop.Fit(w.car, kLightsSlot, 0);
  a.Settle();
  EXPECT_EQ(w.g->item_removes, (std::vector<uint32_t>{kLightX})) << line;
  EXPECT_TRUE(w.g->removes.empty()) << line;
  EXPECT_TRUE(w.Holds(w.def.at(kCompC))) << line;
  EXPECT_TRUE(w.Holds(w.def.at(kBumfStock))) << line;
}

TEST(ModShop, StockWithAnEmptySnapshotRemovesNoCompanion) {
  Attached a(kCompanionItems);
  World& w = a.w;
  ASSERT_TRUE(WaitCatalog(a.shop));
  w.g->companions[w.def.at(kLightX)] = {w.def.at(kCompC)};
  w.g->fail_list_reads = 1;  // the snapshot's read
  a.shop.Fit(w.car, kLightsSlot, kLightX);
  ASSERT_TRUE(w.Holds(w.def.at(kCompC)));
  a.log.clear();
  const std::string line = a.shop.Fit(w.car, kLightsSlot, 0);
  a.Settle();
  EXPECT_EQ(w.g->item_removes, (std::vector<uint32_t>{kLightX})) << line;
  EXPECT_TRUE(w.g->removes.empty()) << line;
  EXPECT_TRUE(w.Holds(w.def.at(kCompC))) << line;
  EXPECT_TRUE(Logged(a.log, "stock snapshot is empty")) << line;
}

// ---- Ruling R17: Stock and Reset take parts off with the game's own remove (REMOVE_VEHICLE_CUSTOM_ITEM) ----

namespace {
// "0x<def>=0x<item>@0x<slot>", as DefsText writes one definition.
std::string DefText(uintptr_t def, uint32_t item, uint32_t slot) {
  char buf[64];
  std::snprintf(buf, sizeof buf, "0x%llX=0x%08X@0x%08X", static_cast<unsigned long long>(def), unsigned(item),
                unsigned(slot));
  return buf;
}
}  // namespace

TEST(ModShop, StockTakesAPartOffWithTheGamesRemoveAndChecksItLater) {
  Attached a(kCompanionItems);
  World& w = a.w;
  ASSERT_TRUE(WaitCatalog(a.shop));
  w.g->companions[w.def.at(kLightX)] = {w.def.at(kCompC)};
  const std::vector<uintptr_t> stock = w.List();
  a.shop.Fit(w.car, kLightsSlot, kLightX);
  w.g->rebuilds = 0;
  a.log.clear();
  const std::string line = a.shop.Fit(w.car, kLightsSlot, 0);
  // REMOVE with each definition's installed item hash (+0x20), on this car; no remove-slot, no rebuild (the game's
  // shops call no refresh after REMOVE).
  EXPECT_EQ(w.g->item_removes, (std::vector<uint32_t>{kLightX, kCompC})) << line;
  for (const EntityHandle& c : w.g->item_remove_cars) EXPECT_EQ(c, w.car);
  EXPECT_TRUE(w.g->removes.empty()) << line;
  EXPECT_EQ(w.g->rebuilds, 0) << line;
  // The check is queued kRemoveCheckMs (250 ms) later, not run now.
  ASSERT_EQ(w.g->later.size(), 1u);
  EXPECT_EQ(w.g->later[0].first, ms::kRemoveCheckMs);
  EXPECT_EQ(ms::kRemoveCheckMs, 250u);
  EXPECT_FALSE(Logged(a.log, "stock check")) << line;
  a.Settle();
  EXPECT_EQ(Sorted(w.List()), Sorted(stock)) << line;
  EXPECT_TRUE(w.g->removes.empty());
  EXPECT_TRUE(Logged(a.log, "mod shop: stock via game remove: 2 off by REMOVE, 0 replaced by the stock part's install"));
  EXPECT_TRUE(Logged(a.log, "mod shop: stock check: matches stock"));
  EXPECT_FALSE(Logged(a.log, "REMOVE left"));
  EXPECT_FALSE(Logged(a.log, "REMOVE also took"));
}

TEST(ModShop, StockOfASlotStockFillsRemovesTheFittedItemThenPutsStockBack) {
  Attached a;
  World& w = a.w;
  ASSERT_TRUE(WaitCatalog(a.shop));
  const std::vector<uintptr_t> stock = w.List();
  a.shop.Fit(w.car, kBumf, kBumfOffr);
  w.g->installs.clear();
  a.log.clear();
  const std::string line = a.shop.Fit(w.car, kBumf, 0);
  EXPECT_EQ(w.g->item_removes, (std::vector<uint32_t>{kBumfOffr})) << line;  // the fitted item, not the slot
  EXPECT_TRUE(w.g->removes.empty()) << line;
  ASSERT_EQ(w.g->installs.size(), 1u) << line;  // the stock part back, as before
  EXPECT_EQ(w.g->installs[0].first, w.def.at(kBumfStock));
  a.Settle();
  EXPECT_EQ(Sorted(w.List()), Sorted(stock)) << line;
  // The fake applies REMOVE on a later frame: the stock part's install replaced the bumper first.
  EXPECT_TRUE(Logged(a.log, "mod shop: stock via game remove: 0 off by REMOVE, 1 replaced by the stock part's install"));
  EXPECT_TRUE(Logged(a.log, "mod shop: stock check: matches stock"));
}

TEST(ModShop, StockFallsBackToRemoveSlotWhenTheGamesRemoveLeavesAPartOn) {
  Attached a(kCompanionItems);
  World& w = a.w;
  ASSERT_TRUE(WaitCatalog(a.shop));
  w.g->companions[w.def.at(kLightX)] = {w.def.at(kCompC)};
  w.g->remove_works = false;  // REMOVE is called but nothing comes off
  const std::vector<uintptr_t> stock = w.List();
  a.shop.Fit(w.car, kLightsSlot, kLightX);
  w.g->rebuilds = 0;
  a.log.clear();
  const std::string line = a.shop.Fit(w.car, kLightsSlot, 0);
  EXPECT_EQ(w.g->item_removes, (std::vector<uint32_t>{kLightX, kCompC})) << line;
  EXPECT_TRUE(w.g->removes.empty()) << line;  // nothing the old way yet
  a.Settle();
  EXPECT_EQ(w.g->removes, (std::vector<uint32_t>{kLightsSlot, kSlotT}));
  EXPECT_GE(w.g->rebuilds, 1);
  EXPECT_EQ(Sorted(w.List()), Sorted(stock));
  EXPECT_TRUE(Logged(a.log, "mod shop: REMOVE left " + DefText(w.def.at(kLightX), kLightX, kLightsSlot) +
                                " on; used remove-slot"));
  EXPECT_TRUE(Logged(a.log, "mod shop: REMOVE left " + DefText(w.def.at(kCompC), kCompC, kSlotT) +
                                " on; used remove-slot"));
  EXPECT_TRUE(Logged(a.log, "mod shop: stock check: matches stock"));
  EXPECT_TRUE(Logged(a.log, "mod shop: stock via game remove: 0 off by REMOVE, 0 replaced by the stock part's install; "
                            "2 still listed"));
}

TEST(ModShop, StockWithoutAnItemHashUsesRemoveSlotAtOnce) {
  Attached a(kCompanionItems);
  World& w = a.w;
  ASSERT_TRUE(WaitCatalog(a.shop));
  w.g->companions[w.def.at(kLightX)] = {w.def.at(kCompC)};
  const std::vector<uintptr_t> stock = w.List();
  a.shop.Fit(w.car, kLightsSlot, kLightX);
  w.g->W32(w.def.at(kLightX) + 0x20, 0);  // the light's item hash now reads 0
  a.log.clear();
  const std::string line = a.shop.Fit(w.car, kLightsSlot, 0);
  EXPECT_TRUE(Removed(*w.g, kLightsSlot)) << line;  // at once, the old way
  EXPECT_FALSE(Removed(*w.g, kSlotT)) << line;
  EXPECT_EQ(w.g->item_removes, (std::vector<uint32_t>{kCompC})) << line;  // its companion still by the game's remove
  EXPECT_TRUE(Logged(a.log, "no item hash to pass to the game's remove; used remove-slot")) << line;
  a.Settle();
  EXPECT_EQ(Sorted(w.List()), Sorted(stock)) << line;
  EXPECT_TRUE(Logged(a.log, "mod shop: stock check: matches stock"));
}

TEST(ModShop, StockWithTheNativeRefusedUsesRemoveSlotAtOnce) {
  Attached a(kCompanionItems);
  World& w = a.w;
  ASSERT_TRUE(WaitCatalog(a.shop));
  w.g->companions[w.def.at(kLightX)] = {w.def.at(kCompC)};
  w.g->remove_native = false;
  const std::vector<uintptr_t> stock = w.List();
  a.shop.Fit(w.car, kLightsSlot, kLightX);
  a.log.clear();
  const std::string line = a.shop.Fit(w.car, kLightsSlot, 0);
  EXPECT_EQ(w.g->removes, (std::vector<uint32_t>{kLightsSlot, kSlotT})) << line;
  EXPECT_TRUE(w.g->later.empty()) << line;  // nothing to check later
  EXPECT_EQ(Sorted(w.List()), Sorted(stock)) << line;
  EXPECT_EQ(std::count_if(a.log.begin(), a.log.end(),
                          [](const std::string& l) { return l.find("REMOVE_VEHICLE_CUSTOM_ITEM was refused") != std::string::npos; }),
            1) << line;  // logged once, not tried again
  EXPECT_TRUE(Logged(a.log, "mod shop: stock check: matches stock")) << line;
}

TEST(ModShop, ResetToStockUsesTheGamesRemoveForEveryNonStockPart) {
  Attached a(kCompanionItems);
  World& w = a.w;
  ASSERT_TRUE(WaitCatalog(a.shop));
  w.g->companions[w.def.at(kLightX)] = {w.def.at(kCompC), w.def.at(kTracker)};
  const std::vector<uintptr_t> stock = w.List();
  a.shop.Fit(w.car, kBumf, kBumfOffr);
  a.shop.Fit(w.car, kExhaust, kEx13);
  a.shop.Fit(w.car, kLightsSlot, kLightX);
  a.log.clear();
  const std::string reset = a.shop.ResetToStock(w.car);
  std::vector<uint32_t> took = w.g->item_removes;
  std::sort(took.begin(), took.end());
  std::vector<uint32_t> want{kBumfOffr, kEx13, kLightX, kCompC};
  std::sort(want.begin(), want.end());
  EXPECT_EQ(took, want) << reset;  // never the tracker (a protected slot)
  EXPECT_TRUE(w.g->removes.empty()) << reset;
  ASSERT_EQ(w.g->later.size(), 1u) << reset;
  EXPECT_EQ(w.g->later[0].first, ms::kRemoveCheckMs);
  a.Settle();
  EXPECT_TRUE(w.Holds(w.def.at(kTracker)));
  std::vector<uintptr_t> now = w.List();
  now.erase(std::remove(now.begin(), now.end(), w.def.at(kTracker)), now.end());
  EXPECT_EQ(Sorted(now), Sorted(stock)) << reset;
  EXPECT_TRUE(Logged(a.log, "mod shop: stock via game remove: 2 off by REMOVE, 2 replaced by the stock part's install"));
  EXPECT_TRUE(Logged(a.log, "mod shop: stock check: extra ")) << "the tracker stays";
}

TEST(ModShop, ResetToStockFallsBackToRemoveSlotWhenTheGamesRemoveLeavesAPartOn) {
  Attached a(kCompanionItems);
  World& w = a.w;
  ASSERT_TRUE(WaitCatalog(a.shop));
  w.g->companions[w.def.at(kLightX)] = {w.def.at(kCompC)};
  w.g->remove_works = false;
  const std::vector<uintptr_t> stock = w.List();
  a.shop.Fit(w.car, kExhaust, kEx13);
  a.shop.Fit(w.car, kLightsSlot, kLightX);
  a.log.clear();
  const std::string reset = a.shop.ResetToStock(w.car);
  EXPECT_TRUE(w.g->removes.empty()) << reset;
  a.Settle();
  // The exhaust went with the stock one's install; the light and its companion stayed: their slots emptied.
  EXPECT_EQ(Sorted(std::vector<uintptr_t>(w.g->removes.begin(), w.g->removes.end())),
            Sorted(std::vector<uintptr_t>{kLightsSlot, kSlotT}));
  EXPECT_EQ(Sorted(w.List()), Sorted(stock)) << reset;
  EXPECT_TRUE(Logged(a.log, "mod shop: REMOVE left " + DefText(w.def.at(kLightX), kLightX, kLightsSlot) +
                                " on; used remove-slot"));
  EXPECT_TRUE(Logged(a.log, "mod shop: stock check: matches stock"));
}

TEST(ModShop, TheRemoveCheckDoesNothingWhenTheCarIsGone) {
  Attached a(kCompanionItems);
  World& w = a.w;
  ASSERT_TRUE(WaitCatalog(a.shop));
  w.g->remove_works = false;
  a.shop.Fit(w.car, kLightsSlot, kLightX);
  a.shop.Fit(w.car, kLightsSlot, 0);
  w.g->handle = EntityHandle{0x9999, 1};  // the car's handle names nothing now
  a.log.clear();
  w.g->rebuilds = 0;
  a.Settle();
  EXPECT_TRUE(w.g->removes.empty());
  EXPECT_EQ(w.g->installs.size(), 1u);  // only the fit
  EXPECT_EQ(w.g->rebuilds, 0);
  EXPECT_TRUE(Logged(a.log, "the car changed or is gone; nothing done"));
  EXPECT_FALSE(Logged(a.log, "stock check"));
}

TEST(ModShop, TheRemoveCheckDoesNothingWhenTheHandleNamesAnotherCar) {
  Attached a(kCompanionItems);
  World& w = a.w;
  ASSERT_TRUE(WaitCatalog(a.shop));
  w.g->remove_works = false;
  a.shop.Fit(w.car, kLightsSlot, kLightX);
  a.shop.Fit(w.car, kLightsSlot, 0);
  // The handle is reused: it now names the vehicle in the next pool slot.
  w.g->W32(w.pool_flags + 4 * 3, 1);
  w.g->vehicle += 0x100;
  a.log.clear();
  a.Settle();
  EXPECT_TRUE(w.g->removes.empty());
  EXPECT_TRUE(Logged(a.log, "the car changed or is gone; nothing done"));
  EXPECT_FALSE(Logged(a.log, "stock check"));
}

TEST(ModShop, ARemoveCheckFromAnEarlierAttachDoesNothing) {
  Attached a(kCompanionItems);
  World& w = a.w;
  ASSERT_TRUE(WaitCatalog(a.shop));
  w.g->remove_works = false;
  a.shop.Fit(w.car, kLightsSlot, kLightX);
  a.shop.Fit(w.car, kLightsSlot, 0);
  a.shop.Attach(w.g, w.t, [&a](std::string_view s) { a.log.emplace_back(s); });
  a.log.clear();
  a.Settle();
  EXPECT_TRUE(w.g->removes.empty());
  EXPECT_FALSE(Logged(a.log, "REMOVE left"));
  EXPECT_FALSE(Logged(a.log, "stock check"));
}

// ---- Ruling R17, round 1: honest log, stock children, timing guards ----

TEST(ModShop, ARemoveThatDoesNothingInASlotStockFillsCountsAsReplaced) {
  Attached a;
  World& w = a.w;
  ASSERT_TRUE(WaitCatalog(a.shop));
  w.g->remove_works = false;
  const std::vector<uintptr_t> stock = w.List();
  a.shop.Fit(w.car, kBumf, kBumfOffr);
  a.log.clear();
  a.shop.Fit(w.car, kBumf, 0);
  a.Settle();
  EXPECT_EQ(Sorted(w.List()), Sorted(stock));
  EXPECT_TRUE(Logged(a.log, "mod shop: stock via game remove: 0 off by REMOVE, 1 replaced by the stock part's install"));
  EXPECT_FALSE(Logged(a.log, "still listed"));
  EXPECT_FALSE(Logged(a.log, "REMOVE left"));
}

TEST(ModShop, TheCheckPutsBackAStockChildAndLogsWhatElseREMOVETook) {
  Attached a(kCompanionItems);
  World& w = a.w;
  // Stock has P in slot T.
  w.g->W64(w.list + 8 * 3, w.def.at(kStockP));
  w.g->W32(w.g->component + 0x304, 4);
  ASSERT_TRUE(WaitCatalog(a.shop));
  const std::vector<uintptr_t> stock = w.List();
  a.shop.Fit(w.car, kLightsSlot, kLightX);
  a.shop.Fit(w.car, kSlotU, kCompD);  // D in U, on purpose
  // REMOVE of the light also takes its children: the stock P and D.
  w.g->children[w.def.at(kLightX)] = {w.def.at(kStockP), w.def.at(kCompD)};
  w.g->installs.clear();
  a.log.clear();
  a.shop.Fit(w.car, kLightsSlot, 0);
  EXPECT_TRUE(w.g->installs.empty());
  a.Settle();
  // P comes back (its slot is empty); D, not stock, does not.
  ASSERT_EQ(w.g->installs.size(), 1u);
  EXPECT_EQ(w.g->installs[0].first, w.def.at(kStockP));
  EXPECT_TRUE(w.Holds(w.def.at(kStockP)));
  EXPECT_FALSE(w.Holds(w.def.at(kCompD)));
  EXPECT_TRUE(Logged(a.log, "mod shop: stock via game remove: 1 off by REMOVE, 0 replaced by the stock part's install"));
  EXPECT_TRUE(Logged(a.log, "mod shop: REMOVE also took " + DefText(w.def.at(kStockP), kStockP, kSlotT) + " off"));
  EXPECT_TRUE(Logged(a.log, "mod shop: REMOVE also took " + DefText(w.def.at(kCompD), kCompD, kSlotU) +
                                " off (fitted on purpose)"));
}

TEST(ModShop, TheAlsoTookLineMarksAProtectedSlot) {
  Attached a(kCompanionItems);
  World& w = a.w;
  ASSERT_TRUE(WaitCatalog(a.shop));
  w.g->companions[w.def.at(kLightX)] = {w.def.at(kTracker)};
  a.shop.Fit(w.car, kLightsSlot, kLightX);
  w.g->children[w.def.at(kLightX)] = {w.def.at(kTracker)};
  a.log.clear();
  a.shop.Fit(w.car, kLightsSlot, 0);
  a.Settle();
  EXPECT_TRUE(Logged(a.log, "mod shop: REMOVE also took " + DefText(w.def.at(kTracker), kTracker, ms::kTrackerSlot) +
                                " off (protected slot)"));
}

TEST(ModShop, ASnapshotTakenWhileACheckIsPendingLeavesTheGoingPartsOut) {
  Attached a(kCompanionItems);
  World& w = a.w;
  ASSERT_TRUE(WaitCatalog(a.shop));
  const std::vector<uintptr_t> stock = w.List();
  a.shop.Fit(w.car, kLightsSlot, kLightX);
  a.shop.ResetToStock(w.car);  // REMOVE of X pending; the car's record is forgotten
  ASSERT_TRUE(w.Holds(w.def.at(kLightX)));
  a.shop.Fit(w.car, kExhaust, kEx13);  // a new snapshot while X is still listed
  ms::CarView v = a.shop.View(w.car);
  EXPECT_EQ(v.stock.count(kLightsSlot), 0u) << "the light on its way off is not stock";
  a.Settle();
  EXPECT_FALSE(w.Holds(w.def.at(kLightX)));
  a.log.clear();
  a.shop.Fit(w.car, kExhaust, 0);
  a.Settle();
  EXPECT_EQ(Sorted(w.List()), Sorted(stock));
  EXPECT_TRUE(Logged(a.log, "mod shop: stock check: matches stock"));
  // Once the check has run, a new snapshot is taken as it is.
  a.shop.ResetToStock(w.car);
  a.Settle();
  a.shop.Fit(w.car, kExhaust, kEx13);
  v = a.shop.View(w.car);
  EXPECT_EQ(v.stock.at(kExhaust), kEx9);
}

TEST(ModShop, TheFallbackLeavesASlotALaterFitChanged) {
  Attached a(kCompanionItems);
  World& w = a.w;
  ASSERT_TRUE(WaitCatalog(a.shop));
  w.g->remove_works = false;
  w.g->stacks.insert(w.def.at(kLightY));  // Y goes on next to X
  a.shop.Fit(w.car, kLightsSlot, kLightX);
  a.shop.Fit(w.car, kLightsSlot, 0);  // REMOVE of X does nothing
  a.shop.Fit(w.car, kLightsSlot, kLightY);  // a later fit, before the check
  a.log.clear();
  a.Settle();
  EXPECT_FALSE(Removed(*w.g, kLightsSlot));
  EXPECT_TRUE(w.Holds(w.def.at(kLightX)));
  EXPECT_TRUE(w.Holds(w.def.at(kLightY)));
  EXPECT_TRUE(Logged(a.log, "mod shop: slot 0x1E614435 changed since Stock; left as it is"));
  EXPECT_FALSE(Logged(a.log, "used remove-slot"));
}

TEST(ModShop, ListDiffTextIsCapped) {
  std::vector<std::pair<uint32_t, uint32_t>> items = kCompanionItems;
  for (uint32_t i = 0; i < 40; ++i) items.emplace_back(0x5C000000u + i, 0x0E000000u + i);
  Attached a(items);
  World& w = a.w;
  ASSERT_TRUE(WaitCatalog(a.shop));
  for (uint32_t i = 0; i < 40; ++i) w.g->companions[w.def.at(kLightX)].push_back(w.def.at(0x5C000000u + i));
  const std::string fit = a.shop.Fit(w.car, kLightsSlot, kLightX);
  EXPECT_NE(fit.find("list 3 -> 44; added "), std::string::npos) << fit;
  EXPECT_NE(fit.find(" (+9 more); removed none"), std::string::npos) << fit;
  size_t entries = 0;
  for (size_t at = fit.find('@'); at != std::string::npos; at = fit.find('@', at + 1)) ++entries;
  EXPECT_EQ(entries, 32u) << fit;
}

// ---- pages and rows ----

namespace {
struct PageRig {
  std::vector<std::function<void()>> jobs;
  FeatureRegistry reg{[this](std::function<void()> j) { jobs.push_back(std::move(j)); }};
  World w;
  ms::Shop shop;
  GarageSlots garage;
  Menu menu;
  std::vector<std::pair<uint32_t, uint32_t>> fits;
  std::vector<int> max_shops;
  int dumps = 0;
  std::unique_ptr<ModShopPages> pages;

  // `extra`: more items (item, slot) in the item registry (World).
  explicit PageRig(const std::vector<std::pair<uint32_t, uint32_t>>& extra = {}) : w(extra) {
    shop.Attach(w.g, w.t, {});
    AddVehicleMenu(reg, garage, &shop);
    menu = BuildMenu(reg);
    ModShopActions act;
    act.view = [] { return ms::CarView{}; };
    act.fit = [this](uint32_t s, uint32_t i) {
      fits.emplace_back(s, i);
      return std::string();
    };
    act.max_upgrades = [this](int shop) {
      max_shops.push_back(shop);
      return std::string();
    };
    act.dump = [this] {
      ++dumps;
      return std::string();
    };
    act.respray = [](uint32_t) { return std::string(); };
    pages = std::make_unique<ModShopPages>(reg, menu, act, [](std::string_view) {});
  }
  ~PageRig() { shop.Stop(); }
  // The row's item, a pointed submenu included (Menu::Locate skips submenus).
  const Item& Row(std::string_view label, std::string_view page) const {
    const int id = reg.Find(label, page);
    EXPECT_NE(id, 0) << label;
    for (size_t p = 0; p < menu.PageCount(); ++p)
      for (const Item& it : menu.GetPage(int(p)).items)
        if (it.id == id) return it;
    ADD_FAILURE() << "no row " << label;
    return menu.GetPage(0).items.front();
  }
  void Press(int page, size_t item) {
    Change c;
    c.page = page;
    c.item = item;
    c.id = menu.GetPage(page).items[item].id;
    EXPECT_TRUE(pages->OnChange(c));
  }
  void RunJobs() {
    auto j = std::move(jobs);
    jobs.clear();
    for (auto& f : j) f();
  }
};

ms::CarView CarWithParts(PageRig& r) {
  PlantShops(r.w);
  const ms::Catalog c = ms::BuildCatalog(*r.w.g, r.w.t, nullptr, nullptr);
  const ms::ModelRecord& rec = *ms::PickRecord(c, kModel, {});
  ms::CarView v;
  v.car = true;
  v.catalog = true;
  v.model = kModel;
  v.slots = ms::SlotsFor(*r.w.g, c, rec);
  v.shops = ms::ShopsFor(v.slots, rec);
  v.served = ms::ServedBy(v.slots, rec);
  v.fitted = {{kBumf, kBumfOffr}, {kExhaust, kEx9}};
  v.stock = {{kBumf, kBumfStock}, {kExhaust, kEx9}};
  v.colours = {{0xC0100000u, "Colour 1"}, {0xC0100001u, "Red #C81414"}};
  return v;
}
}  // namespace

TEST(ModShopPages, PlaceholdersBecomeThePages) {
  PageRig r;
  const Item& customize = r.Row("Customize", "Vehicle Menu");
  EXPECT_EQ(customize.kind, ItemKind::Submenu);
  EXPECT_EQ(customize.target, r.pages->customize_page());
  EXPECT_FALSE(customize.disabled);
  EXPECT_EQ(r.Row("Wheel design (Customize)", "Stance & wheels").target, r.pages->wheels_page());
  EXPECT_EQ(r.Row("Wraps & liveries (gold)", "Paint").target, r.pages->liveries_page());
  EXPECT_EQ(r.Row("Respray colours (by name)", "Paint").target, r.pages->colours_page());
  // The rows with no path stay greyed with their reason.
  EXPECT_TRUE(r.Row("Paint types (pearl, flake)", "Paint").disabled);
  EXPECT_TRUE(r.Row("Body trim (gold, carbon)", "Paint").disabled);
  EXPECT_TRUE(r.Row("Camber front", "Stance & wheels").disabled);
  EXPECT_TRUE(r.Row("Headlight tint (?)", "Stance & wheels").disabled);
  // Labels and config keys are Leonida's.
  EXPECT_EQ(r.reg.row(r.reg.Find("Rainbow paint", "Paint")).config_key, "paintRainbowPaint");
  EXPECT_EQ(r.reg.row(r.reg.Find("Rainbow speed", "Paint")).config_key, "paintRainbowSpeed");
  // README's Vehicle count with every target found: 28 + Colour, Finish, Rainbow paint, Rainbow speed, Reset to stock,
  // + 16 from Drift (test/combined): 15 working rows of its 16-row page (Steering lock is greyed) and Extras > "Drift
  // mode (low tyre grip)", which now works.
  int working = 0;
  for (size_t id = 1; id <= r.reg.size(); ++id) working += r.reg.row(int(id)).available();
  EXPECT_EQ(working, 52);  // +3 (ws2 Task 5): Auto-repair, Lock doors, Indicators
  EXPECT_EQ(r.reg.size(), 134u - 1u + 327u);  // Spawn Vehicle's 327 rows (greyed until the user's OK) for its placeholder
}

TEST(ModShopPages, DisabledWithoutACarWithTheReason) {
  PageRig r;  // starts with no car
  const Page& cust = r.menu.GetPage(r.pages->customize_page());
  ASSERT_EQ(cust.items.size(), 1u);
  EXPECT_TRUE(cust.items[0].disabled);
  EXPECT_EQ(cust.items[0].label, "Max upgrades (get in a car first)");
  EXPECT_EQ(r.menu.GetPage(r.pages->wheels_page()).items[0].label, "Stock (get in a car first)");
  EXPECT_TRUE(r.menu.GetPage(r.pages->liveries_page()).items[0].disabled);
  EXPECT_TRUE(r.menu.GetPage(r.pages->colours_page()).items[0].disabled);
  for (const auto& [label, page] : {std::pair{"Colour", "Paint"}, std::pair{"Finish", "Paint"},
                                    std::pair{"Reset to stock", "Stance & wheels"}}) {
    const Item& it = r.Row(label, page);
    EXPECT_TRUE(it.disabled) << label;
    EXPECT_EQ(it.label, std::string(label) + " (get in a car first)");
  }
  EXPECT_TRUE(r.jobs.empty());

  // In a car: enabled, with the plain labels back.
  r.pages->Show(CarWithParts(r));
  EXPECT_FALSE(r.Row("Colour", "Paint").disabled);
  EXPECT_EQ(r.Row("Colour", "Paint").label, "Colour");
  EXPECT_EQ(r.Row("Reset to stock", "Stance & wheels").label, "Reset to stock");
  // Out of the car again: greyed again.
  ms::CarView none;
  none.why = "get in a car first";
  r.pages->Show(none);
  EXPECT_TRUE(r.Row("Finish", "Paint").disabled);
}

TEST(ModShopPages, CustomizeBuildsShopsAllPartsAndTheDump) {
  PageRig r;
  r.pages->Show(CarWithParts(r));
  const Page& cust = r.menu.GetPage(r.pages->customize_page());
  // Shops for this car, All parts, Parts no shop sells (the liveries have no shop), the data dump.
  ASSERT_EQ(cust.items.size(), 4u);
  EXPECT_EQ(cust.items[0].label, "Shops for this car");
  EXPECT_EQ(cust.items[0].kind, ItemKind::Submenu);
  EXPECT_EQ(cust.items[1].label, "All parts");
  EXPECT_EQ(cust.items[1].kind, ItemKind::Submenu);
  EXPECT_EQ(cust.items[2].label, "Parts no shop sells");
  EXPECT_EQ(cust.items[3].label, "Write part data to the log (for shop names)");
  const Page& all = r.menu.GetPage(cust.items[1].target);
  ASSERT_EQ(all.items.size(), 4u);  // the car's 4 slots
  EXPECT_EQ(all.items[0].label, "Front bumper");
  EXPECT_EQ(all.items[0].kind, ItemKind::Submenu);
  const int bumper = r.pages->SlotPage(kBumf);
  EXPECT_EQ(all.items[0].target, bumper);
  const Page& bp = r.menu.GetPage(bumper);
  EXPECT_EQ(bp.title, "Front bumper");
  ASSERT_EQ(bp.items.size(), 3u);  // Stock + 2 options
  EXPECT_EQ(bp.items[0].label, "Stock");
  EXPECT_EQ(bp.items[1].label, "Buccaneer Bumf 1 - Any car shop (standard parts)");
  EXPECT_EQ(bp.items[1].text(), "stock");
  EXPECT_EQ(bp.items[2].text(), "fitted");
  // The livery page and its decal mark; Wheel design is the wheels slot; Respray colours by name.
  const Page& liv = r.menu.GetPage(r.pages->liveries_page());
  EXPECT_EQ(liv.items[2].label, "Livery 2 (decal)");
  EXPECT_EQ(r.menu.GetPage(r.pages->wheels_page()).items[1].label, "Rim Race 8");
  EXPECT_EQ(r.menu.GetPage(r.pages->colours_page()).items[1].label, "Red #C81414");

  // A press queues the fit on the script thread (through the registry's queue) and asks for a new view.
  r.Press(bumper, 1);
  r.Press(bumper, 0);
  r.Press(r.pages->customize_page(), 3);
  r.RunJobs();
  EXPECT_EQ(r.fits, (std::vector<std::pair<uint32_t, uint32_t>>{{kBumf, kBumfStock}, {kBumf, 0}}));
  EXPECT_EQ(r.dumps, 1);
  // Ids of other controllers are not taken.
  Change other;
  other.id = 0x40000001;
  EXPECT_FALSE(r.pages->OnChange(other));
}

namespace {
constexpr uint32_t kEx20 = 0x0E0E00A4;  // a part three shops sell

// A hand-made view: the car's shops are 41, 2 (its specialist) and 11 (CarView::shops in ShopsFor's order:
// specialist first, then by number); shop 5 sells a part but does not serve the car; the liveries have no shop.
ms::CarView ShopView() {
  ms::CarView v;
  v.car = true;
  v.catalog = true;
  v.model = kModel;
  auto opt = [](uint32_t item, const char* label, uint64_t shops, bool decal = false) {
    ms::Option o;
    o.item = item;
    o.label = label;
    o.shops = shops;
    o.decal = decal;
    return o;
  };
  v.slots = {
      {kBumf, "Front bumper", {opt(kBumfStock, "Bumper 1", Bit(11)), opt(kBumfOffr, "Bumper Offr", Bit(41))}},
      {kExhaust,
       "Exhaust",
       {opt(kEx9, "Exhaust 9", Bit(11)), opt(kEx13, "Exhaust 13", Bit(2) | Bit(11)),
        opt(kEx18, "Exhaust 18", Bit(2) | Bit(5)), opt(kEx20, "Exhaust 20", Bit(2) | Bit(11) | Bit(41))}},
      {ms::kWheelsSlot, "Wheels", {opt(kRim8, "Rim Race 8", Bit(11)), opt(kRim15, "Rim Race 15", Bit(41))}},
      {ms::kLiverySlot, "Livery", {opt(kLivA, "Livery 1", 0), opt(kLivB, "Livery 2", 0, true)}},
  };
  v.served = Bit(2) | Bit(11) | Bit(41);
  v.shops = {{2, "Euroform Automotive", true, 3},
             {11, "Any car shop (standard parts)", false, 5},
             {41, "One-Eyed Willie's Auto Shop", false, 3}};
  v.fitted = {{kBumf, kBumfOffr}, {kExhaust, kEx9}};
  v.stock = {{kBumf, kBumfStock}, {kExhaust, kEx9}};
  return v;
}

std::vector<std::string> Labels(const Page& p) {
  std::vector<std::string> out;
  for (const Item& it : p.items) out.push_back(it.label);
  return out;
}
}  // namespace

TEST(ModShopPages, ShopsPageListsTheCarsShopsSpecialistFirst) {
  PageRig r;
  r.pages->Show(ShopView());
  const Page& cust = r.menu.GetPage(r.pages->customize_page());
  ASSERT_FALSE(cust.items.empty());
  ASSERT_EQ(cust.items[0].label, "Shops for this car");
  const Page& shops = r.menu.GetPage(cust.items[0].target);
  // The part count is in the label (a submenu row draws no value).
  EXPECT_EQ(Labels(shops), (std::vector<std::string>{"Euroform Automotive (specialist) - 3 parts",
                                                     "Any car shop (standard parts) - 5 parts",
                                                     "One-Eyed Willie's Auto Shop - 3 parts"}));
  for (const Item& it : shops.items) {
    EXPECT_EQ(it.kind, ItemKind::Submenu) << it.label;
    EXPECT_FALSE(bool(it.text)) << it.label;
  }
  EXPECT_EQ(r.menu.GetPage(shops.items[0].target).title, "Euroform Automotive");
}

TEST(ModShopPages, AShopsPageHoldsMaxUpgradesAndOnlyItsSlots) {
  PageRig r;
  r.pages->Show(ShopView());
  const Page& shops = r.menu.GetPage(r.menu.GetPage(r.pages->customize_page()).items[0].target);
  // Euroform sells only exhausts for this car; its page also lists the standard layer's (11) bumper and rim (R16b).
  const int euro = shops.items[0].target;
  const Page& ep = r.menu.GetPage(euro);
  EXPECT_EQ(Labels(ep), (std::vector<std::string>{"Max upgrades", "Front bumper", "Exhaust", "Wheels"}));
  EXPECT_FALSE(ep.items[0].disabled);
  EXPECT_EQ(ep.items[2].kind, ItemKind::Submenu);
  const Page& ex = r.menu.GetPage(ep.items[2].target);
  EXPECT_EQ(ex.title, "Exhaust");
  // Stock + this shop's and the standard layer's options, game order, no shop suffix (the page is the shop's), marked
  // as today. Shop 5's parts are not listed.
  EXPECT_EQ(Labels(ex), (std::vector<std::string>{"Stock", "Exhaust 9", "Exhaust 13", "Exhaust 18", "Exhaust 20"}));
  EXPECT_EQ(ex.items[0].text(), "fitted");  // Exhaust 9 is both fitted and stock
  // One-Eyed Willie's: a bumper, an exhaust and a rim, in the car's slot order (+ the standard layer's parts).
  const Page& wp = r.menu.GetPage(shops.items[2].target);
  EXPECT_EQ(Labels(wp), (std::vector<std::string>{"Max upgrades", "Front bumper", "Exhaust", "Wheels"}));
  const Page& wb = r.menu.GetPage(wp.items[1].target);
  EXPECT_EQ(Labels(wb), (std::vector<std::string>{"Stock", "Bumper 1", "Bumper Offr"}));
  EXPECT_EQ(wb.items[2].text(), "fitted");
  EXPECT_EQ(wb.items[1].text(), "stock");
  EXPECT_EQ(wb.items[0].text ? wb.items[0].text() : std::string(), "");  // the stock bumper is not on the car

  // Max upgrades of a shop sends only that shop; a fit on its slot page sends that part.
  r.Press(euro, 0);
  r.Press(wp.items[1].target, 2);
  r.RunJobs();
  EXPECT_EQ(r.max_shops, (std::vector<int>{2}));
  EXPECT_EQ(r.fits, (std::vector<std::pair<uint32_t, uint32_t>>{{kBumf, kBumfOffr}}));
}

TEST(ModShopPages, MaxUpgradesIsGreyedForAShopWithNoUpgradableParts) {
  PageRig r;
  ms::CarView v = ShopView();
  // Rideout sells this car only a rim (the wheels are never picked by Max upgrades).
  v.slots[2].options[1].shops |= Bit(0);
  v.served |= Bit(0);
  v.shops.insert(v.shops.begin() + 1, ms::ShopGroup{0, "Rideout Customs", false, 1});
  r.pages->Show(v);
  const Page& shops = r.menu.GetPage(r.menu.GetPage(r.pages->customize_page()).items[0].target);
  ASSERT_EQ(shops.items.size(), 4u);
  EXPECT_EQ(shops.items[1].label, "Rideout Customs - 1 part");
  const Page& rp = r.menu.GetPage(shops.items[1].target);
  // Its page also lists the standard layer's (11) bumper and exhausts (R16b); Max upgrades stays greyed: it takes only
  // the shop's own parts.
  ASSERT_EQ(rp.items.size(), 4u);
  EXPECT_TRUE(rp.items[0].disabled);
  EXPECT_EQ(rp.items[0].label, "Max upgrades (this shop sells no upgradable parts for this car)");
  EXPECT_EQ(Labels(rp), (std::vector<std::string>{"Max upgrades (this shop sells no upgradable parts for this car)",
                                                  "Front bumper", "Exhaust", "Wheels"}));
  EXPECT_EQ(rp.items[0].id, 0);  // no action behind it (a disabled row is never reported anyway)
}

TEST(ModShopPages, AllPartsLabelsCarryTheirShops) {
  PageRig r;
  r.pages->Show(ShopView());
  const Page& cust = r.menu.GetPage(r.pages->customize_page());
  ASSERT_GE(cust.items.size(), 2u);
  ASSERT_EQ(cust.items[1].label, "All parts");
  const Page& all = r.menu.GetPage(cust.items[1].target);
  EXPECT_EQ(Labels(all), (std::vector<std::string>{"Front bumper", "Exhaust", "Wheels", "Livery"}));
  EXPECT_EQ(all.items[1].target, r.pages->SlotPage(kExhaust));
  // Served shops only (5 does not serve the car), ascending, at most 2 then " +N"; shop set 0: " - no shop".
  EXPECT_EQ(Labels(r.menu.GetPage(r.pages->SlotPage(kExhaust))),
            (std::vector<std::string>{"Stock", "Exhaust 9 - Any car shop (standard parts)",
                                      "Exhaust 13 - Euroform Automotive, Any car shop (standard parts)",
                                      "Exhaust 18 - Euroform Automotive",
                                      "Exhaust 20 - Euroform Automotive, Any car shop (standard parts) +1"}));
  EXPECT_EQ(Labels(r.menu.GetPage(r.pages->SlotPage(ms::kLiverySlot))),
            (std::vector<std::string>{"Stock", "Livery 1 - no shop", "Livery 2 (decal) - no shop"}));
  // Wheel design and Wraps & liveries list every part of their slot, no shop suffix.
  EXPECT_EQ(Labels(r.menu.GetPage(r.pages->wheels_page())),
            (std::vector<std::string>{"Stock", "Rim Race 8", "Rim Race 15"}));
  EXPECT_EQ(Labels(r.menu.GetPage(r.pages->liveries_page())),
            (std::vector<std::string>{"Stock", "Livery 1", "Livery 2 (decal)"}));
}

TEST(ModShopPages, PartsNoShopSellsOnlyWhenAPartHasNoShop) {
  PageRig r;
  r.pages->Show(ShopView());
  const Page& cust = r.menu.GetPage(r.pages->customize_page());
  ASSERT_EQ(Labels(cust), (std::vector<std::string>{"Shops for this car", "All parts", "Parts no shop sells",
                                                    "Write part data to the log (for shop names)"}));
  const Page& none = r.menu.GetPage(cust.items[2].target);
  EXPECT_EQ(Labels(none), (std::vector<std::string>{"Livery"}));
  EXPECT_EQ(Labels(r.menu.GetPage(none.items[0].target)),
            (std::vector<std::string>{"Stock", "Livery 1", "Livery 2 (decal)"}));

  // Every part has a shop: the row is not there.
  PageRig r2;
  ms::CarView v = ShopView();
  for (ms::Option& o : v.slots[3].options) o.shops = Bit(11);
  r2.pages->Show(v);
  EXPECT_EQ(Labels(r2.menu.GetPage(r2.pages->customize_page())),
            (std::vector<std::string>{"Shops for this car", "All parts", "Write part data to the log (for shop names)"}));
}

TEST(ModShopPages, PagesAreReusedAndEmptiedWithoutACar) {
  PageRig r;
  r.pages->Show(ShopView());
  const size_t pages = r.menu.PageCount();
  const int exhaust = r.pages->SlotPage(kExhaust);
  const int shops_page = r.menu.GetPage(r.pages->customize_page()).items[0].target;
  const int euro = r.menu.GetPage(shops_page).items[0].target;
  const int euro_exhaust = r.menu.GetPage(euro).items[2].target;  // after Front bumper (standard layer, R16b)
  // A part fitted: the pages are rebuilt on the same pages.
  ms::CarView v = ShopView();
  v.fitted[kExhaust] = kEx13;
  r.pages->Show(v);
  EXPECT_EQ(r.menu.PageCount(), pages);
  EXPECT_EQ(r.pages->SlotPage(kExhaust), exhaust);
  EXPECT_EQ(r.menu.GetPage(exhaust).items[2].text(), "fitted");

  // Out of the car: every Customize row disabled with the reason, the built pages emptied.
  ms::CarView out;
  out.why = std::string(kNoCarReason);
  r.pages->Show(out);
  const Page& cust = r.menu.GetPage(r.pages->customize_page());
  ASSERT_FALSE(cust.items.empty());
  for (const Item& it : cust.items) {
    EXPECT_TRUE(it.disabled) << it.label;
    EXPECT_NE(it.label.find("(get in a car first)"), std::string::npos) << it.label;
  }
  // Every built page: one disabled row with the reason (someone left on Euroform > Exhaust sees why it is empty).
  for (const int page : {shops_page, euro, euro_exhaust, exhaust}) {
    const Page& p = r.menu.GetPage(page);
    ASSERT_EQ(p.items.size(), 1u) << p.title;
    EXPECT_TRUE(p.items[0].disabled) << p.title;
    EXPECT_NE(p.items[0].label.find("(get in a car first)"), std::string::npos) << p.items[0].label;
  }
  EXPECT_EQ(r.menu.GetPage(euro_exhaust).items[0].label, "Exhaust (get in a car first)");
  EXPECT_EQ(r.pages->SlotPage(kExhaust), -1);
  // In again: no new pages.
  r.pages->Show(ShopView());
  EXPECT_EQ(r.menu.PageCount(), pages);
  const int no_shop = r.menu.GetPage(r.pages->customize_page()).items[2].target;
  // With a car, pages the view does not take stay empty: the liveries now have a shop (5, which does not serve the
  // car, so no shop page changes), so Parts no shop sells and its Livery page go: taken last, they are the leftovers.
  ms::CarView all_sold = ShopView();
  for (ms::Option& o : all_sold.slots[3].options) o.shops = Bit(5);
  r.pages->Show(all_sold);
  EXPECT_EQ(r.menu.PageCount(), pages);
  EXPECT_TRUE(r.menu.GetPage(no_shop).items.empty());
  // Catalog not read yet: the pages say so.
  ms::CarView reading;
  reading.car = true;
  r.pages->Show(reading);
  EXPECT_EQ(r.menu.GetPage(euro_exhaust).items.at(0).label, "Exhaust (reading the game's part lists, a few seconds)");
}

TEST(ModShopPages, ACarWithNoShopsKeepsAllPartsAndTheDump) {
  PageRig r;
  ms::CarView v = ShopView();
  v.shops.clear();
  v.served = 0;
  r.pages->Show(v);
  const Page& cust = r.menu.GetPage(r.pages->customize_page());
  ASSERT_EQ(Labels(cust),
            (std::vector<std::string>{"Shops for this car (no shop the game lists for this car sells its parts)",
                                      "All parts", "Parts no shop sells",
                                      "Write part data to the log (for shop names)"}));
  EXPECT_TRUE(cust.items[0].disabled);
  EXPECT_FALSE(cust.items[1].disabled);
  EXPECT_EQ(Labels(r.menu.GetPage(cust.items[1].target)),
            (std::vector<std::string>{"Front bumper", "Exhaust", "Wheels", "Livery"}));
  // No served shop: a part some shop sells says " - no shop for this car"; one no shop sells (shop set 0, as on
  // Parts no shop sells) " - no shop".
  EXPECT_EQ(r.menu.GetPage(r.pages->SlotPage(kBumf)).items.at(1).label, "Bumper 1 - no shop for this car");
  EXPECT_EQ(r.menu.GetPage(r.pages->SlotPage(ms::kLiverySlot)).items.at(1).label, "Livery 1 - no shop");
  r.Press(r.pages->customize_page(), 3);
  r.RunJobs();
  EXPECT_EQ(r.dumps, 1);
}

TEST(ModShopPages, APartSoldOnlyByUnservedShopsIsOnlyInAllParts) {
  constexpr uint32_t kEx5 = 0x0E0E00A5;
  PageRig r;
  ms::CarView v = ShopView();
  ms::Option o;
  o.item = kEx5;
  o.label = "Exhaust 5";
  o.shops = Bit(5);  // Capri Classic sells it, but does not serve this car
  v.slots[1].options.push_back(o);
  r.pages->Show(v);
  const Page& cust = r.menu.GetPage(r.pages->customize_page());
  // All parts: a shop sells it, none of this car's: " - no shop for this car".
  EXPECT_EQ(Labels(r.menu.GetPage(r.pages->SlotPage(kExhaust))).back(), "Exhaust 5 - no shop for this car");
  // Parts no shop sells: only the liveries (shop set 0), not this part.
  ASSERT_EQ(cust.items.at(2).label, "Parts no shop sells");
  EXPECT_EQ(Labels(r.menu.GetPage(cust.items[2].target)), (std::vector<std::string>{"Livery"}));
  // No shop page lists it.
  const Page& shops = r.menu.GetPage(cust.items[0].target);
  for (const Item& shop : shops.items)
    for (const Item& slot : r.menu.GetPage(shop.target).items) {
      if (slot.kind != ItemKind::Submenu) continue;
      for (const Item& row : r.menu.GetPage(slot.target).items)
        EXPECT_EQ(row.label.find("Exhaust 5"), std::string::npos) << shop.label << " > " << slot.label;
    }
}

namespace {
// The pages' view of the rig's car from its catalog (as Shop::View builds it).
ms::CarView ViewFromCatalog(PageRig& r) {
  const ms::Catalog c = ms::BuildCatalog(*r.w.g, r.w.t, nullptr, nullptr);
  const ms::ModelRecord& rec = *ms::PickRecord(c, kModel, {});
  ms::CarView v;
  v.car = true;
  v.catalog = true;
  v.model = kModel;
  v.slots = ms::SlotsFor(*r.w.g, c, rec);
  v.shops = ms::ShopsFor(v.slots, rec);
  v.served = ms::ServedBy(v.slots, rec);
  v.fitted = {{kBumf, kBumfStock}, {kExhaust, kEx9}};
  v.stock = v.fitted;
  return v;
}

// The page of the shop row whose label starts with `name`, from Customize > Shops for this car.
int ShopPage(PageRig& r, std::string_view name) {
  const Page& cust = r.menu.GetPage(r.pages->customize_page());
  const Page& shops = r.menu.GetPage(cust.items.at(0).target);
  for (const Item& it : shops.items)
    if (it.label.rfind(name, 0) == 0) return it.target;
  ADD_FAILURE() << "no shop row " << name;
  return -1;
}

// The slot page `slot_name` on a shop page.
int SlotSub(PageRig& r, int shop_page, std::string_view slot_name) {
  for (const Item& it : r.menu.GetPage(shop_page).items)
    if (it.kind == ItemKind::Submenu && it.label == slot_name) return it.target;
  ADD_FAILURE() << "no slot " << slot_name;
  return -1;
}
}  // namespace

TEST(ModShopPages, ACarShopPageAlsoListsTheStandardPartsInGameOrder) {
  PageRig r({{kT3, kTransmission}, {kT2, kTransmission}, {kT1, kTransmission}});
  PlantShops(r.w);
  PlantTransmission(r.w);
  r.pages->Show(ViewFromCatalog(r));
  const Page& shops = r.menu.GetPage(r.menu.GetPage(r.pages->customize_page()).items.at(0).target);
  EXPECT_EQ(shops.items.at(0).label, "Euroform Automotive (specialist) - 8 parts");
  const int euro = ShopPage(r, "Euroform Automotive");
  // Every slot where Euroform or the standard layer sells a part, the car's slot order.
  EXPECT_EQ(Labels(r.menu.GetPage(euro)),
            (std::vector<std::string>{"Max upgrades", "Front bumper", "Exhaust", "Wheels", "Transmission"}));
  // Transmission: T3, T2 (standard layer) and T1 (Euroform's own), in the game's order, nothing reordered.
  const int tr = SlotSub(r, euro, "Transmission");
  EXPECT_EQ(Labels(r.menu.GetPage(tr)),
            (std::vector<std::string>{"Stock", "Transmission 1", "Transmission 2", "Transmission 3"}));
  for (size_t i = 1; i <= 3; ++i) r.Press(tr, i);
  // Exhaust: Mu 9 (standard), Mu 13 (both, once), Mu 18 (Euroform).
  EXPECT_EQ(Labels(r.menu.GetPage(SlotSub(r, euro, "Exhaust"))),
            (std::vector<std::string>{"Stock", "Buccaneer Exhaust Mu 9", "Buccaneer Exhaust Mu 13",
                                      "Buccaneer Exhaust Mu 18"}));
  // The standard layer's own page is unchanged: only its parts.
  EXPECT_EQ(Labels(r.menu.GetPage(SlotSub(r, ShopPage(r, "Any car shop"), "Transmission"))),
            (std::vector<std::string>{"Stock", "Transmission 1", "Transmission 2"}));
  // Max upgrades on the Euroform page still sends shop 2 (Shop::MaxUpgrades keeps R13: T1 there).
  r.Press(euro, 0);
  r.RunJobs();
  EXPECT_EQ(r.fits, (std::vector<std::pair<uint32_t, uint32_t>>{
                        {kTransmission, kT3}, {kTransmission, kT2}, {kTransmission, kT1}}));
  EXPECT_EQ(r.max_shops, (std::vector<int>{2}));
}

TEST(ModShopPages, ABikeShopPageAlsoListsTheBikeStandardParts) {
  PageRig r;
  ms::CarView v = ShopView();
  // A bike: Dirt Merchants (14) and the bike standard layer (16).
  v.slots[1].options = {v.slots[1].options[0], v.slots[1].options[2]};
  v.slots[1].options[0].shops = Bit(16);  // Exhaust 9
  v.slots[1].options[1].shops = Bit(14);  // Exhaust 18
  v.slots[0].options[0].shops = Bit(16);  // Bumper 1
  v.slots[0].options[1].shops = Bit(5);   // Bumper Offr: a shop that does not serve it
  v.slots[2].options[0].shops = Bit(16);
  v.slots[2].options[1].shops = Bit(5);
  ms::ModelRecord rec;
  rec.serves = Bit(14) | Bit(16);
  rec.own = {kBumfStock, kBumfOffr, kEx9, kEx18, kRim8, kRim15};
  v.served = ms::ServedBy(v.slots, rec);
  v.shops = ms::ShopsFor(v.slots, rec);
  ASSERT_EQ(ShopIds(v.shops), (std::vector<int>{14, 16}));
  EXPECT_EQ(v.shops[0].parts, 4u);  // Exhaust 18 + the bike standard layer's Bumper 1, Exhaust 9, Rim Race 8
  EXPECT_EQ(v.shops[1].parts, 3u);
  r.pages->Show(v);
  const int dirt = ShopPage(r, v.shops[0].name);
  EXPECT_EQ(Labels(r.menu.GetPage(dirt)),
            (std::vector<std::string>{"Max upgrades", "Front bumper", "Exhaust", "Wheels"}));
  EXPECT_EQ(Labels(r.menu.GetPage(SlotSub(r, dirt, "Exhaust"))),
            (std::vector<std::string>{"Stock", "Exhaust 9", "Exhaust 18"}));
  EXPECT_EQ(Labels(r.menu.GetPage(SlotSub(r, dirt, "Front bumper"))), (std::vector<std::string>{"Stock", "Bumper 1"}));
}

TEST(ModShopPages, WithoutAStandardLayerAShopPageListsOnlyItsOwnParts) {
  PageRig r;
  ms::CarView v = ShopView();
  v.served = Bit(2) | Bit(41);
  v.shops = {{2, "Euroform Automotive", true, 3}, {41, "One-Eyed Willie's Auto Shop", false, 3}};
  r.pages->Show(v);
  const int euro = ShopPage(r, "Euroform Automotive");
  EXPECT_EQ(Labels(r.menu.GetPage(euro)), (std::vector<std::string>{"Max upgrades", "Exhaust"}));
  EXPECT_EQ(Labels(r.menu.GetPage(SlotSub(r, euro, "Exhaust"))),
            (std::vector<std::string>{"Stock", "Exhaust 13", "Exhaust 18", "Exhaust 20"}));
}

TEST(ModShopPages, TheStandardRowsNeverMergeEachOther) {
  // A car served by Euroform, the car standard layer (11) and the bike standard layer (16).
  const uint64_t served = Bit(2) | Bit(11) | Bit(16);
  EXPECT_EQ(ms::PageShops(16, served), Bit(16));
  EXPECT_EQ(ms::PageShops(11, served), Bit(11));
  EXPECT_EQ(ms::PageShops(2, served), Bit(2) | Bit(11));
  PageRig r;
  ms::CarView v = ShopView();
  v.slots[3].options[0].shops = Bit(16);  // Livery 1: only the bike standard layer sells it
  v.served = served;
  v.shops = {{2, "Euroform Automotive", true, 6},
             {11, "Any car shop (standard parts)", false, 5},
             {16, "Any bike shop (standard parts)", false, 1}};
  r.pages->Show(v);
  // Shop 16's page: its own part only (no shop-11 part).
  const int bike = ShopPage(r, "Any bike shop");
  EXPECT_EQ(Labels(r.menu.GetPage(bike)), (std::vector<std::string>{"Max upgrades", "Livery"}));
  EXPECT_EQ(Labels(r.menu.GetPage(SlotSub(r, bike, "Livery"))), (std::vector<std::string>{"Stock", "Livery 1"}));
  // Shop 11's page: its own parts only (no shop-16 livery).
  EXPECT_EQ(Labels(r.menu.GetPage(ShopPage(r, "Any car shop"))),
            (std::vector<std::string>{"Max upgrades", "Front bumper", "Exhaust", "Wheels"}));
  // Shop 2's page still merges 11 (not 16).
  EXPECT_EQ(Labels(r.menu.GetPage(ShopPage(r, "Euroform Automotive"))),
            (std::vector<std::string>{"Max upgrades", "Front bumper", "Exhaust", "Wheels"}));
}

TEST(ModShopPages, CatalogStillReadingSaysSo) {
  PageRig r;
  ms::CarView v;
  v.car = true;
  r.pages->Show(v);
  const Item& max = r.menu.GetPage(r.pages->customize_page()).items[0];
  EXPECT_TRUE(max.disabled);
  EXPECT_EQ(max.label, "Max upgrades (reading the game's part lists, a few seconds)");
  EXPECT_FALSE(r.Row("Colour", "Paint").disabled);  // paint does not need the catalog
}

TEST(ModShopPages, UnattachedShopKeepsRowsGreyedWithTheReason) {
  std::vector<std::function<void()>> jobs;
  FeatureRegistry reg([&](std::function<void()> j) { jobs.push_back(std::move(j)); });
  GarageSlots garage;
  ms::Shop shop;  // never attached
  AddVehicleMenu(reg, garage, &shop);
  for (const char* label : {"Colour", "Finish", "Rainbow paint", "Rainbow speed"}) {
    const RowSpec& s = reg.row(reg.Find(label, "Paint"));
    EXPECT_FALSE(s.available()) << label;
    EXPECT_FALSE(bool(s.apply)) << label;
    EXPECT_EQ(s.unavailable, "the game's memory is not attached") << label;
  }
  EXPECT_FALSE(reg.row(reg.Find("Reset to stock", "Stance & wheels")).available());
  EXPECT_EQ(reg.row(reg.Find("Customize", "Vehicle Menu")).unavailable, "the game's memory is not attached");
}
