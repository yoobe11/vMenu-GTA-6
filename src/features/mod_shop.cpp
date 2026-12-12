// SPDX-License-Identifier: GPL-3.0-or-later
// The free mod shop's logic (mod_shop.h). Every game read, call and the paint write follow Worldsmith's spawn.rs
// (worldsmith by worldsmithh, GPL-3.0-or-later; see CREDITS.md); docs/mod-shop-map.md has the offsets and RVAs.
#include "mod_shop.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <set>
#include <utility>

#include "leonida_tables/parts.h"
#include "mod_shop_names.h"

namespace leonida::features::mod_shop {

namespace lt = leonida_tables;

bool IsNoRandomSlot(uint32_t slot) {
  return std::find(std::begin(kNoRandomSlots), std::end(kNoRandomSlots), slot) != std::end(kNoRandomSlots);
}

namespace {

template <class T>
std::optional<T> Rd(Game& g, uintptr_t at) {
  T v{};
  if (!g.Read(at, &v, sizeof v)) return std::nullopt;
  return v;
}

std::string Hex32(uint32_t v) {
  char buf[16];
  std::snprintf(buf, sizeof buf, "0x%08X", unsigned(v));
  return buf;
}

bool HasToken(std::string_view label, std::string_view token) {
  size_t at = 0;
  while (at < label.size()) {
    const size_t end = std::min(label.find(' ', at), label.size());
    if (label.substr(at, end - at) == token) return true;
    at = end + 1;
  }
  return false;
}

// A damage mesh of Leonida's table ("Biff Dmg Bonnet 1"): never a shop part.
bool IsDamage(std::string_view label) { return HasToken(label, "Dmg"); }

bool IsPaintType(uint32_t type) {
  return std::find(std::begin(kPaintValueTypes), std::end(kPaintValueTypes), type) != std::end(kPaintValueTypes);
}

// Leonida's part words (LDT1 section 9 labels) and the slot each names.
constexpr std::pair<const char*, const char*> kPartWords[] = {
    {"Bumf", "Front bumper"}, {"Bumr", "Rear bumper"},   {"Spoiler", "Spoiler"},   {"Whaletail", "Spoiler"},
    {"Wing", "Wing"},         {"Splitter", "Splitter"},  {"Bonnet", "Bonnet"},     {"Scoop", "Bonnet scoop"},
    {"Exhaust", "Exhaust"},   {"Exhausts", "Exhaust"},   {"Stwheel", "Steering wheel"}, {"Rim", "Wheels"},
    {"Tyre", "Tyres"},        {"Seat", "Seats"},         {"Roof", "Roof"},         {"Door", "Doors"},
    {"Grill", "Grille"},      {"Canopy", "Canopy"},      {"Boot", "Boot"},         {"Mudguard", "Mudguards"},
    {"Int", "Interior"},      {"Sign", "Sign"},          {"Adboard", "Adboard"},   {"Searchlight", "Searchlight"},
    {"Sunshade", "Sunshade"},
};
// Slot words matched offline (docs/mod-shop-map.md "Slots and names").
constexpr std::pair<uint32_t, const char*> kSlotWords[] = {
    {kLiverySlot, "Livery"}, {kWheelsSlot, "Wheels"}, {kTrackerSlot, "Tracker"},
    {kChassisSlot, "Chassis"}, {kPlateTextSlot, "Plate text"},
};

struct Basic {
  const char* name;
  int r, g, b;
};
constexpr Basic kBasic[] = {
    {"Black", 0, 0, 0},         {"White", 255, 255, 255},   {"Grey", 128, 128, 128},  {"Silver", 192, 192, 192},
    {"Red", 200, 20, 20},       {"Dark red", 110, 10, 10},  {"Orange", 245, 130, 20}, {"Yellow", 245, 215, 30},
    {"Gold", 200, 160, 60},     {"Green", 30, 160, 50},     {"Dark green", 15, 80, 30}, {"Lime", 160, 220, 40},
    {"Blue", 20, 70, 200},      {"Dark blue", 10, 20, 100}, {"Light blue", 110, 170, 240}, {"Cyan", 20, 200, 220},
    {"Purple", 120, 40, 160},   {"Pink", 240, 110, 170},    {"Brown", 110, 70, 30},   {"Beige", 220, 200, 160},
};

// The internal name behind a Leonida label ("Comet7 Bumf Offr 4" -> "comet7_bumf_offr_04"): the spelling of the
// number whose hash is the item's; "" if none is.
std::string InternalOf(uint32_t item, std::string_view label) {
  std::string base;
  std::string last;
  std::vector<std::string> words;
  std::string w;
  for (const char ch : label) {
    if (ch == ' ') {
      if (!w.empty()) words.push_back(w);
      w.clear();
    } else {
      w += char(std::tolower(uint8_t(ch)));
    }
  }
  if (!w.empty()) words.push_back(w);
  if (words.empty()) return {};
  for (size_t i = 0; i + 1 < words.size(); ++i) base += words[i] + "_";
  last = words.back();
  std::vector<std::string> tries{last};
  size_t digits = 0;
  while (digits < last.size() && std::isdigit(uint8_t(last[digits]))) ++digits;
  if (digits == 1) tries.push_back("0" + last);
  if (digits == 1) tries.push_back("00" + last);
  if (digits == 2) tries.push_back("0" + last);
  for (const std::string& t : tries)
    if (Joaat(base + t) == item) return base + t;
  return {};
}

// Customize's grouping: slot -> options, the record's own parts then its shared parts, game order (first seen).
// Labels are set by SlotsFor (an unnamed part's label needs its slot's name): named options get Leonida's name or the
// recovered one here; unnamed ones an empty label.
std::vector<Slot> Group(Game& g, const Catalog& c, const ModelRecord& r) {
  // The cheap filters first, so name recovery (hashing) only sees parts that can be listed: in the item registry (the
  // game can install it), not the respray slot (Paint pages), outside NO_RANDOM_SLOTS but the wheels, not a damage
  // mesh by Leonida's label.
  struct Candidate {
    uint32_t item, slot;
  };
  std::vector<Candidate> listable;
  std::set<uint32_t> seen;
  auto consider = [&](uint32_t item) {
    if (!seen.insert(item).second) return;
    const auto d = c.defs.find(item);
    if (d == c.defs.end()) return;
    const uint32_t slot = SlotOfDef(g, c, d->second);
    if (slot == kRespraySlot) return;
    if (IsNoRandomSlot(slot) && slot != kWheelsSlot) return;
    if (IsDamage(PartName(item))) return;
    listable.push_back({item, slot});
  };
  for (const uint32_t item : r.own) consider(item);
  for (const uint32_t item : r.shared) consider(item);
  // Names: Leonida's table first, the rest recovered from their hashes (mod_shop_names.h), own and shared parts.
  std::vector<uint32_t> unnamed;
  std::vector<std::string> known;
  std::unordered_map<uint32_t, std::string> names;
  for (const Candidate& k : listable) {
    const std::string_view label = PartName(k.item);
    if (label.empty()) {
      unnamed.push_back(k.item);
      continue;
    }
    std::string internal = InternalOf(k.item, label);
    if (internal.empty()) internal = std::string(label);  // a label that is not a plain name: keep it as it is
    if (known.size() < 16) known.push_back(internal);
    names.emplace(k.item, std::move(internal));
  }
  for (auto& [item, name] : RecoverNames(unnamed, known)) names.emplace(item, std::move(name));
  std::vector<Slot> out;
  std::map<uint32_t, size_t> at;
  for (const Candidate& k : listable) {
    const auto n = names.find(k.item);
    if (n != names.end() && IsDamage(PrettyName(n->second))) continue;  // a recovered damage mesh name
    auto [pos, fresh] = at.emplace(k.slot, out.size());
    if (fresh) out.push_back(Slot{k.slot, {}, {}});
    Option o;
    o.item = k.item;
    o.decal = c.decals.count(k.item) != 0;
    if (const auto sh = c.part_shops.find(k.item); sh != c.part_shops.end()) o.shops = sh->second;
    if (n != names.end()) {
      o.name = n->second;
      const std::string_view leonida = PartName(k.item);
      o.label = leonida.empty() ? PrettyName(o.name) : std::string(leonida);
    }
    out[pos->second].options.push_back(std::move(o));
  }
  return out;
}

}  // namespace

std::string_view PartName(uint32_t item) {
  const auto* b = std::begin(lt::kVehicleParts);
  const auto* e = std::end(lt::kVehicleParts);
  const auto* p = std::lower_bound(b, e, item, [](const lt::VehiclePart& v, uint32_t k) { return v.item < k; });
  return p != e && p->item == item ? std::string_view(p->label) : std::string_view();
}

std::string SlotName(uint32_t slot, const std::vector<Option>& options) {
  if (const std::string_view l = SlotLabel(slot); !l.empty()) return std::string(l);
  if (const std::string_view w = SlotWord(slot); !w.empty()) return PrettySlot(w);
  for (const auto& [s, title] : kSlotWords)
    if (s == slot) return title;
  size_t best = 0;
  const char* name = nullptr;
  for (const auto& [word, title] : kPartWords) {
    size_t n = 0;
    for (const Option& o : options) n += HasToken(o.label, word) ? 1 : 0;
    if (n > best) {
      best = n;
      name = title;
    }
  }
  if (name) return name;
  return "More parts " + Hex32(slot) + " (" + std::to_string(options.size()) + " part" +
         (options.size() == 1 ? "" : "s") + ")";
}

std::string ColourLabel(size_t index, std::optional<uint32_t> rgb) {
  if (!rgb) return "Colour " + std::to_string(index + 1);
  const int r = int(*rgb >> 16 & 0xff), g = int(*rgb >> 8 & 0xff), b = int(*rgb & 0xff);
  const Basic* best = &kBasic[0];
  long best_d = -1;
  for (const Basic& k : kBasic) {
    const long d = long(k.r - r) * (k.r - r) + long(k.g - g) * (k.g - g) + long(k.b - b) * (k.b - b);
    if (best_d < 0 || d < best_d) {
      best_d = d;
      best = &k;
    }
  }
  char buf[64];
  std::snprintf(buf, sizeof buf, "%s #%02X%02X%02X", best->name, r, g, b);
  return buf;
}

uint32_t SlotOfDef(Game& g, const Catalog& c, uintptr_t def) {
  if (const auto key = Rd<uint64_t>(g, def + 0x10); key && PtrOk(*key))
    if (const auto slot = Rd<uint32_t>(g, *key + 0xc)) return *slot;
  if (const auto item = Rd<uint32_t>(g, def + 0x20)) {
    const auto s = c.slot_of.find(*item);
    if (s != c.slot_of.end()) return s->second;
  }
  return 0;
}

std::vector<Slot> SlotsFor(Game& g, const Catalog& c, const ModelRecord& r) {
  std::vector<Slot> out = Group(g, c, r);
  std::map<std::string, int> used;
  for (Slot& s : out) {
    s.name = SlotName(s.slot, s.options);  // from the named options' labels (unnamed ones are still "")
    const int n = ++used[s.name];
    if (n > 1) s.name += " " + std::to_string(n);
    size_t unnamed = 0;
    for (size_t i = 0; i < s.options.size(); ++i) {
      Option& o = s.options[i];
      if (s.slot == kLiverySlot && o.label.empty()) {
        o.label = "Livery " + std::to_string(i + 1);
      } else if (o.label.empty()) {
        o.label = s.name + " " + std::to_string(++unnamed);
      }
    }
  }
  return out;
}

uint64_t ServedBy(const std::vector<Slot>& slots, const ModelRecord& r) {
  uint64_t served = r.serves;
  if (served == 0)
    for (const Slot& s : slots)
      for (const Option& o : s.options)
        if (std::find(r.own.begin(), r.own.end(), o.item) != r.own.end()) served |= o.shops;
  return (served | r.specialist) & kShopMask;  // the car's specialist shops always serve it
}

std::vector<ShopGroup> ShopsFor(const std::vector<Slot>& slots, const ModelRecord& r) {
  const uint64_t served = ServedBy(slots, r);
  std::vector<ShopGroup> out;
  for (int shop = 0; shop < 64; ++shop) {
    const uint64_t bit = uint64_t{1} << shop;
    if (!(served & bit)) continue;
    // Listed when it sells one of the car's parts itself; the count is its page's (with the standard layer).
    const uint64_t page = PageShops(shop, served);
    size_t own = 0, parts = 0;
    for (const Slot& s : slots)
      for (const Option& o : s.options) {
        own += (o.shops & bit) ? 1 : 0;
        parts += (o.shops & page) ? 1 : 0;
      }
    if (own == 0) continue;
    out.push_back(ShopGroup{shop, ShopName(shop), (r.specialist & bit) != 0, parts});
  }
  // Specialist first; by number within each (stable: already by number).
  std::stable_partition(out.begin(), out.end(), [](const ShopGroup& g) { return g.specialist; });
  return out;
}

std::vector<uint32_t> MaxPicks(const std::vector<Slot>& slots, int shop) {
  std::vector<uint32_t> out;
  if (shop < 0 || shop >= 64) return out;
  const uint64_t bit = uint64_t{1} << shop;
  for (const Slot& s : slots) {
    if (IsNoRandomSlot(s.slot)) continue;
    const Option* top = nullptr;
    for (const Option& o : s.options)
      if (o.shops & bit) top = &o;
    if (top) out.push_back(top->item);
  }
  return out;
}

int StandardShopFor(uint64_t served) {
  for (const int shop : {11, 16})
    if (served & (uint64_t{1} << shop)) return shop;
  return -1;
}

uint64_t PageShops(int shop, uint64_t served) {
  if (shop < 0 || shop >= 64) return 0;
  const uint64_t own = uint64_t{1} << shop;
  if (shop == 11 || shop == 16) return own;  // a standard row never merges the other one (a car served by both)
  const int standard = StandardShopFor(served);
  return standard < 0 || standard == shop ? own : own | uint64_t{1} << standard;
}

std::unordered_map<uint32_t, uintptr_t> ReadItemDefs(Game& g, const Targets& t) {
  std::unordered_map<uint32_t, uintptr_t> out;
  if (!t.item_registry || !t.item_pool) return out;
  const auto reg = Rd<uint64_t>(g, t.item_registry);
  const auto pool = Rd<uint64_t>(g, t.item_pool);
  if (!reg || !PtrOk(*reg) || !pool) return out;
  const auto n = Rd<uint32_t>(g, *reg + 0x14);
  const auto offs = Rd<uint64_t>(g, *reg + 0x18);
  if (!n || !offs) return out;
  std::vector<uint32_t> o(std::min<uint32_t>(*n, 200000));
  if (o.empty() || !g.Read(*offs, o.data(), o.size() * sizeof(uint32_t))) return out;
  for (const uint32_t off : o) {
    if (off == 0) continue;
    const uintptr_t d = *pool + off;
    if (const auto item = Rd<uint32_t>(g, d + 0x20)) out.emplace(*item, d);
  }
  return out;
}

namespace {

// A record's list of u32 name hashes, {u32 count, u32 cap, ptr} at `at` (docs/mod-shop-shops-map.md): read in one
// Read. Empty for a count of 0; nullopt for a count over 4096 or an unreadable pointer or list.
std::optional<std::vector<uint32_t>> ReadNames(Game& g, uintptr_t at) {
  const auto n = Rd<uint32_t>(g, at);
  if (!n || *n > 4096) return std::nullopt;
  if (*n == 0) return std::vector<uint32_t>{};
  const auto p = Rd<uint64_t>(g, at + 8);
  if (!p || !PtrOk(*p)) return std::nullopt;
  std::vector<uint32_t> out(*n);
  if (!g.Read(*p, out.data(), out.size() * sizeof(uint32_t))) return std::nullopt;
  return out;
}

// Mod sets or kits by name: several objects with one name join their lists in scan order, no name twice.
struct Joined {
  std::vector<uint32_t> list;
  std::unordered_set<uint32_t> seen;
};
std::unordered_map<uint32_t, Joined> JoinByName(Game& g, const std::vector<uintptr_t>& objects) {
  std::unordered_map<uint32_t, Joined> out;
  for (const uintptr_t o : objects) {
    const auto name = Rd<uint32_t>(g, o + 0x08);
    const auto list = ReadNames(g, o + 0x20);
    if (!name || !list) continue;  // an unreadable object: its name stays unresolved
    Joined& j = out[*name];
    for (const uint32_t v : *list)
      if (j.seen.insert(v).second) j.list.push_back(v);
  }
  return out;
}

}  // namespace

const ModelRecord* PickRecord(const Catalog& c, uint64_t model, const std::vector<uint32_t>& fitted) {
  const auto it = c.records.find(model);
  if (it == c.records.end()) return nullptr;
  // Most fitted items in `own`, then the larger `own` (an empty-own record found first does not win a 0-0 tie), then
  // the first found.
  const ModelRecord* best = nullptr;
  size_t best_n = 0;
  for (const ModelRecord& r : it->second) {
    size_t n = 0;
    for (const uint32_t item : fitted) n += std::find(r.own.begin(), r.own.end(), item) != r.own.end() ? 1 : 0;
    if (!best || n > best_n || (n == best_n && r.own.size() > best->own.size())) {
      best = &r;
      best_n = n;
    }
  }
  return best;
}

Catalog BuildCatalog(Game& g, const Targets& t, const std::atomic<bool>* stop, std::string* summary) {
  Catalog c;
  c.defs = ReadItemDefs(g, t);
  auto say = [&](std::string s) {
    if (summary) *summary = std::move(s);
  };
  if (c.defs.empty()) {
    say("mod shop: the item registry could not be read; Customize lists no parts");
    return c;
  }
  // The shops that sell each part: its key record's shop set (def+0x10 -> +0x40, docs/mod-shop-shops-map.md), read
  // through the live definition. Unreadable: no entry (0 for the callers).
  for (const auto& [item, d] : c.defs) {
    const auto key = Rd<uint64_t>(g, d + 0x10);
    if (!key || !PtrOk(*key)) continue;
    if (const auto shops = Rd<uint64_t>(g, *key + 0x40)) c.part_shops.emplace(item, *shops & kShopMask);
  }
  if (stop && stop->load()) return c;
  if (!t.vt_appearance) {
    say("mod shop: " + std::to_string(c.defs.size()) +
        " items; the appearance catalog's type was not found, so no model's parts are known");
    return c;
  }
  // Worldsmith model_data_ranges: the allocations that hold item values (up to 4 per definition).
  std::vector<uintptr_t> samples;
  for (const auto& [item, d] : c.defs) {
    const auto n = Rd<uint32_t>(g, d + 0x2c);
    const auto l = Rd<uint64_t>(g, d + 0x30);
    if (!n || !l) continue;
    for (uint32_t j = 0; j < std::min<uint32_t>(*n, 4); ++j) {
      const auto e = Rd<uint64_t>(g, *l + 8 * j);
      if (!e) continue;
      const auto v = Rd<uint64_t>(g, *e + 0x10);
      if (v && PtrOk(*v)) samples.push_back(*v);
    }
    if (stop && stop->load()) return c;
  }
  // Worldsmith appearance: appearance objects (model -> items) and catalog entries (item -> slot). The same pass
  // finds the mod sets and kits (docs/mod-shop-shops-map.md), which the appearance objects list by name.
  std::vector<uintptr_t> objects, modset_objects, kit_objects;
  g.ScanAround(samples, [&](uintptr_t at, const uint64_t* words, size_t n) {
    for (size_t k = 0; k < n; ++k) {
      const uint64_t q = words[k];
      if (q == 0) continue;
      if (q == t.vt_appearance) {
        objects.push_back(at + 8 * k);
      } else if (t.vt_modset && q == t.vt_modset) {
        modset_objects.push_back(at + 8 * k);
      } else if (t.vt_kit && q == t.vt_kit) {
        kit_objects.push_back(at + 8 * k);
      } else if ((t.vt_catalog1 && q == t.vt_catalog1) || (t.vt_catalog2 && q == t.vt_catalog2)) {
        const uintptr_t o = at + 8 * k;
        const auto item = Rd<uint32_t>(g, o + 8);
        const auto slot = Rd<uint32_t>(g, o + 0xc);
        if (item && slot) {
          c.slot_of.emplace(*item, *slot);
          auto& e = c.entries[*item];
          if (e.size() < 4) e.push_back(o);
        }
      }
    }
    return !(stop && stop->load());
  });
  // Mod set: name +0x08, part names +0x20/+0x28. Kit: name +0x08, mod-set names +0x20/+0x28. A kit only reaches
  // parts through mod sets, so without the mod-set type the kits are not read either.
  const auto modsets = t.vt_modset ? JoinByName(g, modset_objects) : std::unordered_map<uint32_t, Joined>{};
  const auto kits = t.vt_modset && t.vt_kit ? JoinByName(g, kit_objects) : std::unordered_map<uint32_t, Joined>{};
  c.modsets = modsets.size();
  c.kits = kits.size();
  std::unordered_set<uint32_t> unresolved;  // mod-set and kit names no record resolves
  for (const uintptr_t o : objects) {
    const auto model = Rd<uint64_t>(g, o + 0x18);
    if (!model) continue;
    ModelRecord r;
    r.object = o;
    // Own parts; empty when the list is empty or rejected (the record can still have shared parts and shops).
    if (auto own = ReadNames(g, o + 0x28)) r.own = std::move(*own);
    r.serves = Rd<uint64_t>(g, o + 0xA0).value_or(0) & kShopMask;
    r.specialist = Rd<uint64_t>(g, o + 0xB8).value_or(0) & kShopMask;
    // Shared: its mod sets' parts (+0x38/+0x40), then its kits' mod sets' parts (+0x48/+0x50); none twice, none of
    // its own.
    std::unordered_set<uint32_t> have(r.own.begin(), r.own.end());
    auto add_set = [&](uint32_t name) {
      const auto s = modsets.find(name);
      if (s == modsets.end()) {
        unresolved.insert(name);
        return;
      }
      for (const uint32_t part : s->second.list)
        if (have.insert(part).second) r.shared.push_back(part);
    };
    if (t.vt_modset)
      if (const auto names = ReadNames(g, o + 0x38))
        for (const uint32_t name : *names) add_set(name);
    if (t.vt_modset && t.vt_kit)
      if (const auto names = ReadNames(g, o + 0x48))
        for (const uint32_t name : *names) {
          const auto k = kits.find(name);
          if (k == kits.end()) {
            unresolved.insert(name);
            continue;
          }
          for (const uint32_t set : k->second.list) add_set(set);
        }
    // Nothing to offer at all: not kept. models / objects: the first record with own parts.
    if (r.own.empty() && r.shared.empty() && r.serves == 0 && r.specialist == 0) continue;
    if (!r.own.empty() && c.models.emplace(*model, r.own).second) c.objects.emplace(*model, o);
    c.records[*model].push_back(std::move(r));
    if (stop && stop->load()) return c;
  }
  c.unresolved = unresolved.size();
  // Worldsmith liveries: a livery whose value is of the decal type is a decal.
  if (t.vt_decal) {
    // Every livery a record can list: own and shared parts of every record of every model.
    std::set<uint32_t> liveries, seen;
    auto consider = [&](uint32_t item) {
      if (!seen.insert(item).second) return;
      const auto d = c.defs.find(item);
      if (d != c.defs.end() && SlotOfDef(g, c, d->second) == kLiverySlot) liveries.insert(item);
    };
    for (const auto& [model, records] : c.records)
      for (const ModelRecord& r : records) {
        for (const uint32_t item : r.own) consider(item);
        for (const uint32_t item : r.shared) consider(item);
      }
    for (const uint32_t item : liveries) {
      const uintptr_t d = c.defs.at(item);
      const auto n = Rd<uint32_t>(g, d + 0x2c);
      const auto l = Rd<uint64_t>(g, d + 0x30);
      if (!n || !l) continue;
      for (uint32_t j = 0; j < std::min<uint32_t>(*n, 64); ++j) {
        const auto e = Rd<uint64_t>(g, *l + 8 * j);
        const auto v = e ? Rd<uint64_t>(g, *e + 0x10) : std::nullopt;
        const auto type = v ? Rd<uint64_t>(g, *v) : std::nullopt;
        if (type && *type == t.vt_decal) {
          c.decals.insert(item);
          break;
        }
      }
    }
  }
  say("mod shop: catalog read: " + std::to_string(c.defs.size()) + " items, " + std::to_string(c.models.size()) +
      " models, " + std::to_string(c.slot_of.size()) + " catalog entries, " + std::to_string(c.decals.size()) +
      " decal liveries, " + std::to_string(c.modsets) + " mod sets, " + std::to_string(c.kits) + " kits, " +
      std::to_string(c.unresolved) + " unresolved names" +
      (!t.vt_modset ? "; the mod-set type (vt_modset) was not found, so the shared parts are left out (own parts only)"
       : !t.vt_kit  ? "; the kit type (vt_kit) was not found, so the kits' shared parts are left out"
                    : ""));
  return c;
}

Targets TargetsFrom(const Addresses& a, std::span<const ScanRegion> regions, uintptr_t base,
                    const std::function<void(std::string_view)>& log) {
  auto missed = [&](const char* name) {
    if (log) log(std::string("mod shop: missed ") + name + " (its signature did not match; the rows that need it stay greyed)");
  };
  auto fn = [&](const std::optional<uintptr_t>& f, const char* name) {
    if (!f) missed(name);
    return f.has_value();
  };
  auto data = [&](const std::optional<uintptr_t>& f, const char* name) -> uintptr_t {
    const auto at = f ? RipTarget(regions, *f, sig::kModShopRipDispAt, sig::kModShopRipLen) : std::nullopt;
    if (!at) {
      missed(name);
      return 0;
    }
    return base + *at;
  };
  Targets t;
  t.component = fn(a.item_component, "item_component");
  t.install = fn(a.item_install, "item_install");
  t.remove = fn(a.item_remove_slot, "item_remove_slot");
  t.rebuild = fn(a.look_rebuild, "look_rebuild");
  t.handle = fn(a.entity_handle, "entity_handle");
  t.item_registry = data(a.item_registry, "item_registry");
  t.item_pool = data(a.item_pool, "item_pool");
  t.paint_registry = data(a.paint_registry, "paint_registry");
  t.entity_pools = data(a.entity_pools, "entity_pools");
  t.vt_appearance = data(a.vt_appearance, "vt_appearance");
  t.vt_catalog1 = data(a.vt_catalog1, "vt_catalog1");
  t.vt_catalog2 = data(a.vt_catalog2, "vt_catalog2");
  t.vt_decal = data(a.vt_decal, "vt_decal");
  t.vt_modset = data(a.vt_modset, "vt_modset");
  t.vt_kit = data(a.vt_kit, "vt_kit");
  return t;
}

// ---- Shop ----

Shop::~Shop() {
  *stop_ = true;
  if (worker_.joinable()) worker_.detach();  // it holds its own state (CatalogBox); joining at process exit can hang
}

void Shop::Attach(std::shared_ptr<Game> g, const Targets& t, LogFn log) {
  Stop();
  std::lock_guard lock(mutex_);
  game_ = std::move(g);
  t_ = t;
  log_ = std::move(log);
  epoch_ = std::make_shared<const int>(0);  // a check queued under the last Attach does nothing now
  pending_.clear();
  stop_ = std::make_shared<std::atomic<bool>>(false);
  box_ = std::make_shared<CatalogBox>();
  started_ = false;
  memory_.clear();
  pools_.Attach(game_, {.entity_pools = t.entity_pools});
  slots_.clear();
  records_logged_.clear();
  registry_rgb_.clear();
  registry_read_ = false;
  thread_logged_ = false;
}

std::string Shop::Unavailable(Need n) const {
  if (!game_) return "the game's memory is not attached";
  std::vector<const char*> missing;
  auto need = [&](bool ok, const char* name) {
    if (!ok) missing.push_back(name);
  };
  need(t_.handle, "entity_handle");
  need(t_.entity_pools != 0, "entity_pools");
  need(t_.component, "item_component");
  switch (n) {
    case Need::Parts:
      need(t_.install, "item_install");
      need(t_.item_registry != 0, "item_registry");
      need(t_.item_pool != 0, "item_pool");
      need(t_.vt_appearance != 0, "vt_appearance");
      break;
    case Need::Stock:
      need(t_.install, "item_install");
      need(t_.remove, "item_remove_slot");
      need(t_.rebuild, "look_rebuild");
      break;
    case Need::Paint:
      need(t_.rebuild, "look_rebuild");
      break;
    case Need::Reset:
      need(t_.install, "item_install");
      need(t_.rebuild, "look_rebuild");
      break;
  }
  if (missing.empty()) return {};
  std::string names;
  for (const char* m : missing) names += (names.empty() ? "" : ", ") + std::string(m);
  return "the game's " + names + " was not found on this build (its signature did not match; docs/mod-shop-map.md)";
}

void Shop::Stop() {
  std::thread w;
  {
    std::lock_guard lock(mutex_);
    *stop_ = true;
    started_ = true;  // no new worker after a stop (Attach clears it)
    w = std::move(worker_);
  }
  if (w.joinable()) w.join();
}

void Shop::Log(std::string_view line) const {
  if (log_) log_(line);
}

bool Shop::CatalogReady() { return CatalogNow() != nullptr; }

std::shared_ptr<const Catalog> Shop::CatalogNow() {
  std::lock_guard lock(mutex_);
  {
    std::lock_guard got(box_->mutex);
    if (box_->catalog) return box_->catalog;
  }
  if (started_ || !game_ || !Unavailable(Need::Parts).empty()) return nullptr;
  started_ = true;
  worker_ = std::thread([g = game_, t = t_, stop = stop_, box = box_, log = log_] {
    std::string summary;
    auto c = std::make_shared<const Catalog>(BuildCatalog(*g, t, stop.get(), &summary));
    if (*stop) return;
    if (log) log(summary);
    std::lock_guard put(box->mutex);
    box->catalog = std::move(c);
  });
  return nullptr;
}

bool Shop::IsLive(uintptr_t v) { return pools_.IsLive(pools::Kind::Vehicle, v); }

uintptr_t Shop::VehicleOf(EntityHandle h) { return pools_.FromHandle(pools::Kind::Vehicle, h); }

std::optional<Shop::Car> Shop::Find(EntityHandle car, std::string* why) {
  auto fail = [&](std::string s) -> std::optional<Car> {
    if (why) *why = std::move(s);
    return std::nullopt;
  };
  if (car.lo == 0) return fail("get in a car first");
  if (!game_ || !t_.handle || !t_.entity_pools || !t_.component) return fail(Unavailable(Need::Paint));
  if (!thread_logged_) {
    thread_logged_ = true;
    if (std::string note = game_->ThreadNote(); !note.empty()) Log(note);
  }
  Car c;
  c.vehicle = VehicleOf(car);
  if (!c.vehicle) return fail("this car was not found in the game's vehicle pool");
  const auto id = Rd<uint32_t>(c.vehicle + 0x9c);
  c.component = id ? game_->ItemComponent(*id) : 0;
  if (!PtrOk(c.component)) return fail("this car has no item component (the game gives it no parts)");
  if (const auto mi = Rd<uint64_t>(c.vehicle + 0x20); mi && PtrOk(*mi)) c.model = Rd<uint64_t>(*mi + 0x60).value_or(0);
  const Key key{car.lo, car.hi};
  c.key = key;
  if (auto it = memory_.find(key); it != memory_.end()) {
    if (it->second.vehicle == c.vehicle)
      c.memory = &it->second;
    else
      memory_.erase(it);  // the handle now names another car
  }
  if (!c.memory) {
    if (memory_.size() >= 16)  // forget cars that are gone
      for (auto it = memory_.begin(); it != memory_.end();) it = IsLive(it->second.vehicle) ? std::next(it) : memory_.erase(it);
    Memory& m = memory_[key];
    m.vehicle = c.vehicle;
    c.memory = &m;
  }
  return c;
}

std::vector<uintptr_t> Shop::List(uintptr_t component) {
  const auto n = Rd<uint32_t>(component + 0x304);
  const auto l = Rd<uint64_t>(component + 0x308);
  if (!n || !l || !PtrOk(*l) || *n == 0) return {};
  std::vector<uintptr_t> out(std::min(*n, kMaxList));
  if (!game_->Read(*l, out.data(), out.size() * sizeof(uintptr_t))) return {};
  return out;
}

std::map<uint32_t, uint32_t> Shop::Fitted(const std::vector<uintptr_t>& list, const Catalog* c) {
  static const Catalog kNone;
  std::map<uint32_t, uint32_t> out;
  for (const uintptr_t d : list) {
    if (!PtrOk(d)) continue;
    const auto item = Rd<uint32_t>(d + 0x20);
    if (!item) continue;
    out.emplace(SlotOfDef(*game_, c ? *c : kNone, d), *item);
  }
  return out;
}

void Shop::Snapshot(Car& c) {
  if (c.memory->snapshot) return;
  std::vector<uintptr_t> list = List(c.component);
  for (const Pending& p : pending_)
    if (p.key == c.key && p.vehicle == c.vehicle)
      list.erase(std::remove_if(list.begin(), list.end(),
                                [&p](uintptr_t d) { return std::find(p.defs.begin(), p.defs.end(), d) != p.defs.end(); }),
                 list.end());
  c.memory->stock = std::move(list);
  c.memory->snapshot = true;
}

CarView Shop::View(EntityHandle car) {
  CarView v;
  auto c = Find(car, &v.why);
  if (!c) return v;
  v.car = true;
  v.model = c->model;
  const auto cat = CatalogNow();
  v.catalog = cat != nullptr;
  const std::vector<uintptr_t> list = List(c->component);
  v.fitted = Fitted(list, cat.get());
  v.changed = c->memory->snapshot;
  v.stock = v.changed ? Fitted(c->memory->stock, cat.get()) : v.fitted;
  if (cat) {
    const ModelRecord* r = RecordOf(*c, v.fitted, *cat);
    v.slots = SlotsOf(c->model, r, *cat);
    if (r) {
      v.served = ServedBy(v.slots, *r);
      v.shops = ShopsFor(v.slots, *r);
      if (!v.shops.empty() && StandardShopFor(v.served) < 0 && no_standard_logged_.insert({c->model, r->object}).second)
        Log("mod shop: no standard-parts shop serves this car; shop pages show only each shop's own parts");
    }
  }
  const std::vector<uint32_t> pal = Palette(c->component, kColourStride);
  for (size_t i = 0; i < pal.size(); ++i) v.colours.push_back(Colour{pal[i], ColourLabel(i, RegistryRgb(pal[i]))});
  return v;
}

namespace {
// A slot Stock and Reset never empty for a part some fit added elsewhere: no slot (0), the respray slot (Paint pages)
// and Worldsmith's NO_RANDOM_SLOTS (tracker, chassis, plate text...) but the wheels.
bool Guarded(uint32_t s) { return s == 0 || s == kRespraySlot || (IsNoRandomSlot(s) && s != kWheelsSlot); }
}  // namespace

std::string Shop::Fit(EntityHandle car, uint32_t slot, uint32_t item) {
  std::string why;
  auto c = Find(car, &why);
  if (!c) return "mod shop: " + why;
  const auto cat = CatalogNow();
  if (!cat) return "mod shop: the part lists are still being read; try again in a moment";
  Snapshot(*c);
  const std::vector<uintptr_t> list = List(c->component);
  auto in_slot = [&](const std::vector<uintptr_t>& l) {
    std::vector<uintptr_t> out;
    for (const uintptr_t d : l)
      if (PtrOk(d) && SlotOfDef(*game_, *cat, d) == slot) out.push_back(d);
    return out;
  };
  const std::vector<uintptr_t> now = in_slot(list);
  if (item == 0) {
    // The slot first, then every stock part another change took off (in-game test 2026-12-11: a Rideout bumper bar
    // took the stock bumper away, and emptying its slot alone left the car with no bumper).
    // A part comes off with the game's own remove (Ruling R17: REMOVE_VEHICLE_CUSTOM_ITEM with its installed item hash,
    // as the game's shops do; in-game 2026-12-12 remove-slot + rebuild left parts showing), checked kRemoveCheckMs
    // later (CheckRemoved: what is still listed then goes the old way). A slot with a definition without an item hash,
    // or every slot once the native is refused, goes the old way at once.
    Memory& m = *c->memory;
    const std::vector<uintptr_t> stock = in_slot(m.stock);
    std::string line = "mod shop: slot " + Hex32(slot);
    std::vector<uintptr_t> put;
    std::vector<Gone> gone;
    std::set<uint32_t> slot_emptied;  // emptied with remove-slot (the look is rebuilt then)
    bool native = true;
    if (stock == now) {
      line += " is already stock";
    } else if (!stock.empty()) {
      // The non-stock definitions of the slot off (never a painted entry), then the stock part back as before (its
      // install replaces the slot's item: the old way when the game's remove cannot be used).
      std::vector<uintptr_t> off;
      for (const uintptr_t d : now)
        if (!m.paint.count(d) && std::find(stock.begin(), stock.end(), d) == stock.end()) off.push_back(d);
      if (!off.empty()) GameRemove(car, slot, off, *cat, native, gone, "left to the stock part's install");
      put = stock;
      line += " back to stock";
    } else if (!t_.remove || !t_.rebuild) {
      return "mod shop: emptying a slot needs " + Unavailable(Need::Stock);
    } else if (GameRemove(car, slot, now, *cat, native, gone, "used remove-slot")) {
      line += " emptied with the game's remove (stock has no part there)";
    } else {
      const bool emptied = game_->RemoveSlot(c->component, slot);
      if (emptied) slot_emptied.insert(slot);
      line += emptied ? " emptied (stock has no part there)" : ": the game refused to empty it";
    }
    // Every definition this slot's fits added that is still on the car and not stock (a companion of another slot:
    // in-game 2026-12-12, Stock left the lights / wheels on) comes off; the old way, its own slot emptied once. The
    // picked slot is the logic above's.
    // Never a protected slot (Guarded), a painted entry, or a slot holding a part the user fitted there on purpose
    // (a definition recorded by that slot's own fits). With no stock snapshot nothing is known to be extra: skipped.
    std::vector<uint32_t> also, kept;
    size_t left = 0;
    if (const auto a = m.added.find(slot); a != m.added.end()) {
      const std::vector<uintptr_t> cur = List(c->component);
      const std::vector<uintptr_t>& snap = m.stock;
      auto holds = [&cur](uintptr_t x) { return std::find(cur.begin(), cur.end(), x) != cur.end(); };
      if (snap.empty()) {
        Log("mod shop: Stock of slot " + Hex32(slot) + ": the car's stock snapshot is empty (its list read failed); "
            "parts this slot's fits added elsewhere are left on");
      } else {
        std::vector<std::pair<uint32_t, std::vector<uintptr_t>>> by_slot;  // first seen order
        std::set<uint32_t> skip;                                           // kept slots
        for (const uintptr_t d : a->second) {
          if (!PtrOk(d) || !holds(d) || m.paint.count(d) || std::find(snap.begin(), snap.end(), d) != snap.end())
            continue;
          const uint32_t s = SlotOfDef(*game_, *cat, d);
          if (Guarded(s) || s == slot || skip.count(s)) continue;
          auto it = std::find_if(by_slot.begin(), by_slot.end(), [s](const auto& e) { return e.first == s; });
          if (it == by_slot.end()) {
            if (const auto own = m.added.find(s);
                own != m.added.end() && std::any_of(own->second.begin(), own->second.end(), holds)) {
              skip.insert(s);
              kept.push_back(s);
              continue;
            }
            by_slot.emplace_back(s, std::vector<uintptr_t>{});
            it = std::prev(by_slot.end());
          }
          it->second.push_back(d);
        }
        for (const auto& [s, defs] : by_slot) {
          if (GameRemove(car, s, defs, *cat, native, gone, "used remove-slot")) {
            also.push_back(s);
          } else if (t_.remove && game_->RemoveSlot(c->component, s)) {
            slot_emptied.insert(s);
            also.push_back(s);
          } else {
            ++left;
          }
        }
      }
      m.added.erase(a);
    }
    // A definition the game's remove is taking off counts as off already (the game applies it on a later frame).
    std::vector<uintptr_t> going;
    for (const Gone& g : gone) going.push_back(g.def);
    size_t others = 0;
    for (const uintptr_t d : MissingStock(c->component, m.stock, *cat, going))
      if (std::find(put.begin(), put.end(), d) == put.end()) {
        put.push_back(d);
        ++others;
      }
    const std::vector<uintptr_t> removed = gone.empty() ? std::vector<uintptr_t>{} : List(c->component);
    size_t k = 0;
    for (size_t i = 0; i < put.size(); ++i) k += game_->Install(c->component, put[i], i + 1 < put.size());
    // No rebuild after the game's remove: it marks the look for update itself (the game's shops call no refresh).
    if (!slot_emptied.empty() && put.empty()) game_->Rebuild(c->component, c->vehicle);
    if (!put.empty()) line += " (" + std::to_string(k) + " of " + std::to_string(put.size()) + " part(s) installed)";
    if (!also.empty()) {
      line += "; " + std::to_string(also.size()) + " other slot(s) its fits added parts to emptied (";
      for (size_t i = 0; i < also.size(); ++i) line += (i ? ", " : "") + Hex32(also[i]);
      line += ")";
    }
    for (const uint32_t s : kept) line += "; kept " + Hex32(s) + " (fitted on purpose)";
    if (left)
      line += "; " + std::to_string(left) + " part(s) its fits added left on (" +
              (t_.remove ? "the game refused to empty their slot" : "item_remove_slot not found") + ")";
    if (others) line += "; " + std::to_string(others) + " stock part(s) another change took off put back";
    if (gone.empty()) {
      Log(StockCheck(c->component, m.stock, *cat));
    } else {
      line += "; " + std::to_string(gone.size()) + " item(s) off with the game's remove, checked in " +
              std::to_string(kRemoveCheckMs) + " ms";
      RemoveCheck r;
      r.car = car;
      r.vehicle = c->vehicle;
      r.gone = std::move(gone);
      r.before = list;
      r.removed = removed;
      r.installed = List(c->component);
      r.emptied = std::move(slot_emptied);
      r.stock = m.stock;
      for (const auto& [painted, was] : m.paint) r.painted.push_back(painted);
      r.on_purpose = OnPurpose(m, *cat);
      r.catalog = cat;
      ScheduleCheck(std::move(r));
    }
    return line;
  }
  const auto d = cat->defs.find(item);
  if (d == cat->defs.end()) return "mod shop: item " + Hex32(item) + " is not in the item registry";
  if (std::find(list.begin(), list.end(), d->second) != list.end())
    return "mod shop: item " + Hex32(item) + " is fitted already";
  const bool ok = game_->Install(c->component, d->second, false);
  // What this install changed in the list: one install can add more than the chosen definition (a companion of
  // another slot), which the slot's Stock must take off again.
  const std::vector<uintptr_t> after = List(c->component);
  std::vector<uintptr_t> added, removed;
  for (const uintptr_t x : after)
    if (std::find(list.begin(), list.end(), x) == list.end() && std::find(added.begin(), added.end(), x) == added.end())
      added.push_back(x);
  for (const uintptr_t x : list)
    if (std::find(after.begin(), after.end(), x) == after.end() &&
        std::find(removed.begin(), removed.end(), x) == removed.end())
      removed.push_back(x);
  // The chosen part is now on the car on purpose: no other slot's Stock takes it off.
  for (auto& [s, rec] : c->memory->added)
    if (s != slot) rec.erase(std::remove(rec.begin(), rec.end(), d->second), rec.end());
  // An empty read (before or after) would make the whole list look added: nothing recorded then.
  const bool readable = !list.empty() && !after.empty();
  if (readable && !added.empty()) {
    std::vector<uintptr_t>& rec = c->memory->added[slot];
    for (const uintptr_t x : added)
      if (std::find(rec.begin(), rec.end(), x) == rec.end()) rec.push_back(x);
  }
  const std::string_view name = PartName(item);
  return "mod shop: fit " + Hex32(item) + (name.empty() ? "" : " (" + std::string(name) + ")") + " in slot " +
         Hex32(slot) + (ok ? ": " : ": the game refused; ") + "list " + std::to_string(list.size()) + " -> " +
         std::to_string(after.size()) + "; added " + DefsText(added, *cat) + "; removed " + DefsText(removed, *cat) +
         (readable ? "" : " (a list read was empty: nothing recorded for Stock)");
}

std::string Shop::DefsText(const std::vector<uintptr_t>& defs, const Catalog& cat) {
  if (defs.empty()) return "none";
  constexpr size_t kShown = 32;
  std::string out;
  char buf[32];
  for (size_t i = 0; i < std::min(defs.size(), kShown); ++i) {
    const uintptr_t d = defs[i];
    std::snprintf(buf, sizeof buf, "0x%llX", static_cast<unsigned long long>(d));
    const uint32_t item = PtrOk(d) ? Rd<uint32_t>(d + 0x20).value_or(0) : 0;
    const uint32_t slot = PtrOk(d) ? SlotOfDef(*game_, cat, d) : 0;
    out += (out.empty() ? "" : ", ") + std::string(buf) + "=" + Hex32(item) + "@" + Hex32(slot);
  }
  if (defs.size() > kShown) out += " (+" + std::to_string(defs.size() - kShown) + " more)";
  return out;
}

std::string Shop::StockCheck(uintptr_t component, const std::vector<uintptr_t>& stock, const Catalog& cat) {
  const std::vector<uintptr_t> list = List(component);
  std::vector<uintptr_t> extra, missing;
  for (const uintptr_t d : list)
    if (std::find(stock.begin(), stock.end(), d) == stock.end() &&
        std::find(extra.begin(), extra.end(), d) == extra.end())
      extra.push_back(d);
  for (const uintptr_t d : stock)
    if (std::find(list.begin(), list.end(), d) == list.end() &&
        std::find(missing.begin(), missing.end(), d) == missing.end())
      missing.push_back(d);
  if (extra.empty() && missing.empty()) return "mod shop: stock check: matches stock";
  return "mod shop: stock check: extra " + DefsText(extra, cat) + "; missing " + DefsText(missing, cat);
}

std::string Shop::MaxUpgrades(EntityHandle car, int shop_number) {
  std::string why;
  auto c = Find(car, &why);
  if (!c) return "mod shop: " + why;
  const auto cat = CatalogNow();
  if (!cat) return "mod shop: the part lists are still being read; try again in a moment";
  const std::vector<uintptr_t> list = List(c->component);
  const ModelRecord* r = RecordOf(*c, Fitted(list, cat.get()), *cat);
  const std::vector<Slot>& slots = SlotsOf(c->model, r, *cat);
  const std::string shop = ShopName(shop_number);
  if (!r)
    return "mod shop: Max upgrades (" + shop + "): the game lists no such parts for this car (no record of its model)";
  // Only a shop that serves this car (the set its shop rows come from): another shop's parts can be wrong for it.
  const bool serves = shop_number >= 0 && shop_number < 64 && (ServedBy(slots, *r) >> shop_number & 1) != 0;
  if (!serves) return "mod shop: Max upgrades (" + shop + "): this shop does not serve this car; nothing installed";
  const std::vector<uint32_t> picks = MaxPicks(slots, shop_number);
  if (picks.empty()) return "mod shop: Max upgrades (" + shop + "): the game lists no such parts for this car";
  Snapshot(*c);
  std::vector<uintptr_t> defs;
  for (const uint32_t item : picks) {
    const uintptr_t d = cat->defs.at(item);
    if (std::find(list.begin(), list.end(), d) == list.end()) defs.push_back(d);
  }
  size_t k = 0;
  for (size_t i = 0; i < defs.size(); ++i) k += game_->Install(c->component, defs[i], i + 1 < defs.size());
  return "mod shop: Max upgrades (" + shop + "): " + std::to_string(k) + " part(s) installed over " + std::to_string(picks.size()) +
         " slot(s) (" + std::to_string(picks.size() - defs.size()) + " already top)";
}

namespace {
struct PaintEntry {
  uintptr_t at = 0;  // the list entry
  uintptr_t def = 0;
  uintptr_t value = 0;
  uint32_t j = 0;    // the value's index in the definition
  uintptr_t lo = 0, hi = 0;  // its sibling table
};

std::optional<uintptr_t> ValueOf(Game& g, uintptr_t d, uint32_t j) {
  const auto s = Rd<uint64_t>(g, d + 0x30);
  const auto e = s ? Rd<uint64_t>(g, *s + 8 * uint64_t{j}) : std::nullopt;
  const auto v = e ? Rd<uint64_t>(g, *e + 0x10) : std::nullopt;
  if (!v || !PtrOk(*v)) return std::nullopt;
  return *v;
}

// Worldsmith respray's `table`: the run of values around v that share its first qword and its type.
std::pair<uintptr_t, uintptr_t> Table(Game& g, uintptr_t v, uint64_t vs) {
  const auto q = Rd<uint64_t>(g, v);
  const auto ty = Rd<uint32_t>(g, v + 0x10);
  auto same = [&](uintptr_t x) { return q && ty && Rd<uint64_t>(g, x) == q && Rd<uint32_t>(g, x + 0x10) == ty; };
  uintptr_t lo = v, hi = v;
  while (v - lo < vs * 4096 && lo >= vs && same(lo - vs)) lo -= vs;
  while (hi - v < vs * 4096 && same(hi + vs)) hi += vs;
  return {lo, hi};
}

std::vector<PaintEntry> PaintEntries(Game& g, uintptr_t component, uint64_t vs) {
  std::vector<PaintEntry> out;
  const auto n = Rd<uint32_t>(g, component + 0x304);
  const auto l = Rd<uint64_t>(g, component + 0x308);
  if (!n || !l || !PtrOk(*l)) return out;
  for (uint32_t i = 0; i < std::min(*n, kMaxList); ++i) {
    const auto d = Rd<uint64_t>(g, *l + 8 * uint64_t{i});
    if (!d || !PtrOk(*d)) continue;
    const auto cnt = Rd<uint32_t>(g, *d + 0x2c);
    if (!cnt) continue;
    for (uint32_t j = 0; j < std::min<uint32_t>(*cnt, 8); ++j) {
      const auto v = ValueOf(g, *d, j);
      if (!v) continue;
      const auto type = Rd<uint32_t>(g, *v + 0x10);
      if (!type || !IsPaintType(*type)) continue;
      const auto [lo, hi] = Table(g, *v, vs);
      if (hi - lo < vs * 16) continue;
      out.push_back(PaintEntry{*l + 8 * uint64_t{i}, *d, *v, j, lo, hi});
      break;
    }
  }
  return out;
}

std::vector<uint32_t> Hashes(Game& g, uintptr_t lo, uintptr_t hi, uint64_t vs) {
  std::vector<uint32_t> out;
  for (uintptr_t x = lo; x <= hi; x += vs)
    if (const auto h = Rd<uint32_t>(g, x + 0x14)) out.push_back(*h);
  return out;
}
}  // namespace

std::vector<uint32_t> Shop::Palette(uintptr_t component, uint64_t stride) {
  const std::vector<PaintEntry> e = PaintEntries(*game_, component, stride);
  if (e.empty()) return {};
  return Hashes(*game_, e.front().lo, e.front().hi, stride);
}

std::optional<uint32_t> Shop::RegistryRgb(uint32_t hash) {
  if (!registry_read_) {
    registry_read_ = true;
    const auto reg = t_.paint_registry ? Rd<uint64_t>(t_.paint_registry) : std::nullopt;
    const auto pool = t_.item_pool ? Rd<uint64_t>(t_.item_pool) : std::nullopt;
    const auto n = reg && PtrOk(*reg) ? Rd<uint32_t>(*reg + 0x14) : std::nullopt;
    const auto arr = reg && PtrOk(*reg) ? Rd<uint64_t>(*reg + 0x18) : std::nullopt;
    if (pool && n && arr) {
      for (uint32_t i = 0; i < std::min<uint32_t>(*n, 4096); ++i) {
        const auto o = Rd<uint32_t>(*arr + 4 * uint64_t{i});
        if (!o) continue;
        const uintptr_t d = *pool + *o;
        const auto h = Rd<uint32_t>(d + 0x20);
        const auto rgba = Rd<std::array<uint8_t, 4>>(d + 0x2c);
        if (h && rgba && (*rgba)[3] == 0xff && Rd<uint16_t>(d + 0x28) == uint16_t{0xffff})
          registry_rgb_.emplace(*h, uint32_t{(*rgba)[0]} << 16 | uint32_t{(*rgba)[1]} << 8 | (*rgba)[2]);
      }
    }
  }
  const auto it = registry_rgb_.find(hash);
  if (it == registry_rgb_.end()) return std::nullopt;
  return it->second;
}

std::string Shop::Respray(Car& c, uint64_t vs, std::optional<uint32_t> hash, std::optional<size_t> index) {
  if (!t_.rebuild) return "mod shop: paint needs " + Unavailable(Need::Paint);
  const std::vector<PaintEntry> entries = PaintEntries(*game_, c.component, vs);
  if (entries.empty()) return "mod shop: no painted part found on this car";
  const PaintEntry& e0 = entries.front();
  uint32_t target = 0;
  if (hash) {
    target = *hash;
  } else if (index) {
    const std::vector<uint32_t> pal = Hashes(*game_, e0.lo, e0.hi, vs);
    if (pal.empty()) return "mod shop: the car's paint table could not be read";
    target = pal[*index % pal.size()];
  } else {  // Worldsmith respray with no hash: the next colour every painted part has
    const auto cur = Rd<uint32_t>(e0.value + 0x14);
    if (!cur) return "mod shop: the car's paint could not be read";
    auto has = [&](const PaintEntry& e, uint32_t h) {
      for (uintptr_t x = e.lo; x <= e.hi; x += vs)
        if (Rd<uint32_t>(x + 0x14) == h) return true;
      return false;
    };
    uintptr_t x = e0.value;
    for (;;) {
      x = x >= e0.hi ? e0.lo : x + vs;
      const auto h = Rd<uint32_t>(x + 0x14);
      if (!h) return "mod shop: the car's paint table could not be read";
      if (x == e0.value) {
        target = *h;
        break;
      }
      if (*h != *cur && std::all_of(entries.begin(), entries.end(), [&](const PaintEntry& e) { return has(e, *h); })) {
        target = *h;
        break;
      }
    }
  }
  Snapshot(c);
  size_t done = 0;
  for (const PaintEntry& e : entries) {
    std::optional<uintptr_t> t;
    for (uintptr_t x = e.lo; x <= e.hi; x += vs)
      if (Rd<uint32_t>(x + 0x14) == target) {
        t = x;
        break;
      }
    if (!t) continue;
    const int64_t steps = (int64_t(*t) - int64_t(e.value)) / int64_t(vs);
    const uintptr_t nd = uintptr_t(int64_t(e.def) + steps * int64_t(kDefStride));
    if (ValueOf(*game_, nd, e.j) != t) continue;  // the sibling definition must hold that value
    if (nd == e.def) {
      ++done;
      continue;
    }
    if (!game_->SwapListEntry(e.at, e.def, nd)) continue;
    auto& paint = c.memory->paint;
    const auto prev = paint.find(e.def);
    const uintptr_t orig = prev != paint.end() ? prev->second : e.def;
    if (prev != paint.end()) paint.erase(prev);
    if (nd != orig) paint[nd] = orig;
    ++done;
  }
  if (done == 0) return "mod shop: respray " + Hex32(target) + ": no painted part has that colour";
  game_->Rebuild(c.component, c.vehicle);
  return "mod shop: respray (stride 0x" + std::string(vs == kColourStride ? "38" : "20") + "): " +
         std::to_string(done) + " part(s) -> " + Hex32(target);
}

std::string Shop::PaintIndex(EntityHandle car, uint64_t stride, size_t index) {
  std::string why;
  auto c = Find(car, &why);
  if (!c) return "mod shop: " + why;
  return Respray(*c, stride, std::nullopt, index);
}

std::string Shop::PaintHash(EntityHandle car, uint32_t hash) {
  std::string why;
  auto c = Find(car, &why);
  if (!c) return "mod shop: " + why;
  return Respray(*c, kColourStride, hash, std::nullopt);
}

std::string Shop::PaintNext(EntityHandle car) {
  std::string why;
  auto c = Find(car, &why);
  if (!c) return "mod shop: " + why;
  return Respray(*c, kColourStride, std::nullopt, std::nullopt);
}

const ModelRecord* Shop::RecordOf(Car& car, const std::map<uint32_t, uint32_t>& fitted, const Catalog& cat) {
  const uint64_t model = car.model;
  Memory& m = *car.memory;
  const auto all = cat.records.find(model);
  // Pinned at the car's first look: fitting another record's part must not switch the car's lists.
  if (m.record_picked && m.record_model == model) {
    if (all == cat.records.end()) return nullptr;
    for (const ModelRecord& r : all->second)
      if (r.object == m.record_object) return &r;
  }
  std::vector<uint32_t> items;
  items.reserve(fitted.size());
  for (const auto& [slot, item] : fitted) items.push_back(item);
  const ModelRecord* r = PickRecord(cat, model, items);
  m.record_picked = true;
  m.record_model = model;
  m.record_object = r ? r->object : 0;
  // Once per (model, chosen record): a second car of the model that picks another record is logged too.
  if (r && all != cat.records.end() && all->second.size() >= 2 &&
      records_logged_.insert(Key{model, uint64_t(r->object)}).second) {
    const auto in_own = [&items](const ModelRecord& x) {
      size_t k = 0;
      for (const uint32_t item : items) k += std::find(x.own.begin(), x.own.end(), item) != x.own.end() ? 1 : 0;
      return k;
    };
    char buf[200];
    std::snprintf(buf, sizeof buf,
                  "mod shop: model %016llX has %zu records; using 0x%llX (%zu of %zu fitted parts in its own list); "
                  "candidates:",
                  static_cast<unsigned long long>(model), all->second.size(),
                  static_cast<unsigned long long>(r->object), in_own(*r), items.size());
    std::string line = buf;
    for (size_t i = 0; i < all->second.size(); ++i) {
      const ModelRecord& x = all->second[i];
      std::snprintf(buf, sizeof buf, "%s 0x%llX: %zu of %zu fitted, own %zu%s", i ? ";" : "",
                    static_cast<unsigned long long>(x.object), in_own(x), items.size(), x.own.size(),
                    &x == r ? " (chosen)" : "");
      line += buf;
    }
    Log(line);
  }
  return r;
}

const std::vector<Slot>& Shop::SlotsOf(uint64_t model, const ModelRecord* r, const Catalog& cat) {
  static const std::vector<Slot> kNone;
  if (!r) return kNone;
  const Key key{model, uint64_t(r->object)};
  auto it = slots_.find(key);
  if (it == slots_.end()) it = slots_.emplace(key, SlotsFor(*game_, cat, *r)).first;
  return it->second;
}

std::vector<uintptr_t> Shop::MissingStock(uintptr_t component, const std::vector<uintptr_t>& stock, const Catalog& cat,
                                          const std::vector<uintptr_t>& going) {
  std::vector<uintptr_t> list;
  for (const uintptr_t d : List(component))
    if (std::find(going.begin(), going.end(), d) == going.end()) list.push_back(d);
  std::set<uint32_t> filled;
  for (const uintptr_t d : list)
    if (PtrOk(d)) filled.insert(SlotOfDef(*game_, cat, d));
  std::vector<uintptr_t> missing;
  for (const uintptr_t d : stock) {
    if (!PtrOk(d) || std::find(list.begin(), list.end(), d) != list.end()) continue;
    if (!filled.count(SlotOfDef(*game_, cat, d)) && std::find(missing.begin(), missing.end(), d) == missing.end())
      missing.push_back(d);
  }
  return missing;
}

std::string Shop::HexBytes(uintptr_t at, size_t n) {
  std::vector<uint8_t> b(n);
  if (!PtrOk(at) || !game_->Read(at, b.data(), n)) return "(unreadable)";
  std::string out;
  char buf[4];
  for (size_t i = 0; i < n; ++i) {
    std::snprintf(buf, sizeof buf, "%02X", b[i]);
    out += buf;
    if (i % 8 == 7 && i + 1 < n) out += ' ';
  }
  return out;
}

std::string Shop::DumpParts(EntityHandle car) {
  std::string why;
  auto c = Find(car, &why);
  if (!c) return "mod shop: " + why;
  const auto cat = CatalogNow();
  if (!cat) return "mod shop: the part lists are still being read; try again in a moment";
  char buf[64];
  std::snprintf(buf, sizeof buf, "%016llX", static_cast<unsigned long long>(c->model));
  Log(std::string("mod shop dump: car model ") + buf);
  const std::vector<uintptr_t> list = List(c->component);
  const ModelRecord* r = RecordOf(*c, Fitted(list, cat.get()), *cat);
  // The chosen record's appearance object (0xD0 bytes: +0xA0 serves it, +0xB8 specialist), else the model's first.
  uintptr_t object = r ? r->object : 0;
  if (const auto o = cat->objects.find(c->model); !object && o != cat->objects.end()) object = o->second;
  if (object) Log("mod shop dump: appearance object " + HexBytes(object, 0xD0));
  if (r) {
    char sets[160];
    std::snprintf(sets, sizeof sets, "mod shop dump: record 0x%llX serves 0x%llX specialist 0x%llX",
                  static_cast<unsigned long long>(r->object), static_cast<unsigned long long>(r->serves),
                  static_cast<unsigned long long>(r->specialist));
    Log(sets);
  }
  for (const uintptr_t d : list)
    if (PtrOk(d)) Log("mod shop dump: fitted def " + Hex32(Rd<uint32_t>(d + 0x20).value_or(0)) + " " + HexBytes(d, 0x80));
  size_t parts = 0;
  for (const Slot& s : SlotsOf(c->model, r, *cat)) {
    Log("mod shop dump: slot " + Hex32(s.slot) + " " + s.name);
    for (const Option& o : s.options) {
      ++parts;
      const auto d = cat->defs.find(o.item);
      const uintptr_t def = d == cat->defs.end() ? 0 : d->second;
      const auto key = def ? Rd<uint64_t>(def + 0x10) : std::nullopt;
      std::string line = "mod shop dump: part " + Hex32(o.item) + " " + (o.name.empty() ? "?" : o.name) + " def " +
                         HexBytes(def, 0x80) + " key " + (key ? HexBytes(*key, 0x48) : "(none)");
      if (const auto e = cat->entries.find(o.item); e != cat->entries.end())
        for (const uintptr_t at : e->second) line += " entry " + HexBytes(at, 0x40);
      Log(line);
    }
  }
  return "mod shop: part data written to the log: " + std::to_string(parts) + " part(s); send loader.log to find the shops";
}

std::string Shop::ResetToStock(EntityHandle car) {
  std::string why;
  auto c = Find(car, &why);
  if (!c) return "mod shop: " + why;
  Memory& m = *c->memory;
  if (!m.snapshot) return "mod shop: Reset to stock: the menu has not changed this car";
  const auto cat = CatalogNow();
  static const Catalog kNone;
  const Catalog& catalog = cat ? *cat : kNone;
  // 1. Paint: every list entry the respray changed goes back to the stock definition.
  size_t painted = 0;
  if (const auto l = Rd<uint64_t>(c->component + 0x308); l && PtrOk(*l)) {
    const std::vector<uintptr_t> list = List(c->component);
    for (size_t i = 0; i < list.size(); ++i) {
      const auto it = m.paint.find(list[i]);
      if (it != m.paint.end() && game_->SwapListEntry(*l + 8 * i, list[i], it->second)) ++painted;
    }
  }
  // With no record of the stock parts (the snapshot read was empty) every part would look added: parts are left as
  // they are (steps 2 and 3 skipped); the paint above does not depend on the snapshot.
  std::vector<uint32_t> left;  // slots whose parts stay on (item_remove_slot not found)
  std::vector<Gone> gone;
  std::vector<uintptr_t> before, removed;  // the list before the game's removes, and right after them
  std::set<uint32_t> slots_emptied;
  size_t put = 0, emptied = 0, tries = 0;
  if (m.stock.empty()) {
    Log("mod shop: reset: no record of this car's stock parts; parts left as they are");
  } else {
    // 2. Every definition on the car that stock does not have comes off (a part in a slot stock had empty, a second
    // one in a slot stock fills, the part a fit put in place of a stock one) with the game's remove (Ruling R17),
    // checked later, slot by slot. Never a painted entry (step 1's) or a protected slot (Guarded).
    bool native = true;
    before = List(c->component);
    std::vector<std::pair<uint32_t, std::vector<uintptr_t>>> by_slot;  // first seen order
    for (const uintptr_t d : before) {
      if (!PtrOk(d) || m.paint.count(d) || std::find(m.stock.begin(), m.stock.end(), d) != m.stock.end()) continue;
      const uint32_t s = SlotOfDef(*game_, catalog, d);
      if (Guarded(s)) continue;
      auto it = std::find_if(by_slot.begin(), by_slot.end(), [s](const auto& e) { return e.first == s; });
      if (it == by_slot.end()) {
        by_slot.emplace_back(s, std::vector<uintptr_t>{});
        it = std::prev(by_slot.end());
      }
      it->second.push_back(d);
    }
    std::vector<uint32_t> old_way;  // slots without an item hash, or the native refused: step 4
    for (const auto& [s, defs] : by_slot)
      if (!GameRemove(car, s, defs, catalog, native, gone, "used remove-slot")) old_way.push_back(s);
    removed = List(c->component);
    // 3. The stock definitions not on the car go back. Every install here is "more to come"; the look is rebuilt once
    // at the end.
    std::vector<uintptr_t> install;
    for (const uintptr_t d : m.stock)
      if (PtrOk(d) && std::find(removed.begin(), removed.end(), d) == removed.end() &&
          std::find(install.begin(), install.end(), d) == install.end())
        install.push_back(d);
    tries = install.size();
    for (const uintptr_t d : install) put += game_->Install(c->component, d, true);
    // 4. The old way, as before: a step-2 slot the game's remove could not take that still holds a non-stock
    // definition (the stock part's install did not replace it) is emptied; then the stock parts that left missing are
    // put back.
    std::vector<uintptr_t> going;
    for (const Gone& g : gone) going.push_back(g.def);
    size_t again = 0;
    for (const uint32_t s : old_way) {
      bool holds = false;
      for (const uintptr_t d : List(c->component))
        if (PtrOk(d) && !m.paint.count(d) && std::find(m.stock.begin(), m.stock.end(), d) == m.stock.end() &&
            SlotOfDef(*game_, catalog, d) == s)
          holds = true;
      if (!holds) continue;
      if (!t_.remove) {
        left.push_back(s);
      } else if (game_->RemoveSlot(c->component, s)) {
        ++again;
        slots_emptied.insert(s);
      }
    }
    if (again) {
      emptied += again;
      const std::vector<uintptr_t> back = MissingStock(c->component, m.stock, catalog, going);
      tries += back.size();
      for (const uintptr_t d : back) put += game_->Install(c->component, d, true);
    }
  }
  if (painted || emptied || tries) game_->Rebuild(c->component, c->vehicle);
  std::string line = "mod shop: Reset to stock: " + std::to_string(put) + " part(s) put back, " +
                     std::to_string(emptied) + " slot(s) emptied, " + std::to_string(painted) + " paint entr" +
                     (painted == 1 ? "y" : "ies") + " restored";
  if (!left.empty())
    line += "; " + std::to_string(left.size()) + " added slot(s) left (item_remove_slot not found)";
  if (gone.empty()) {
    Log(StockCheck(c->component, m.stock, catalog));
  } else {
    line += "; " + std::to_string(gone.size()) + " item(s) off with the game's remove, checked in " +
            std::to_string(kRemoveCheckMs) + " ms";
    RemoveCheck r;
    r.car = car;
    r.vehicle = c->vehicle;
    r.gone = std::move(gone);
    r.before = std::move(before);
    r.removed = std::move(removed);
    r.installed = List(c->component);
    r.emptied = std::move(slots_emptied);
    r.stock = m.stock;
    for (const auto& [p, was] : m.paint) r.painted.push_back(p);
    r.on_purpose = OnPurpose(m, catalog);
    r.catalog = cat;
    ScheduleCheck(std::move(r));
  }
  memory_.erase(Key{car.lo, car.hi});  // the snapshot, paint and every `added` entry with it
  return line;
}

namespace {
// "0x<def>=0x<item>@0x<slot>" (DefsText's form) from what was recorded.
std::string GoneText(uintptr_t def, uint32_t item, uint32_t slot) {
  char buf[32];
  std::snprintf(buf, sizeof buf, "0x%llX", static_cast<unsigned long long>(def));
  return std::string(buf) + "=" + Hex32(item) + "@" + Hex32(slot);
}
}  // namespace

bool Shop::GameRemove(EntityHandle car, uint32_t slot, const std::vector<uintptr_t>& defs, const Catalog& cat,
                      bool& native, std::vector<Gone>& gone, std::string_view old_way) {
  if (!native) return false;
  std::vector<uint32_t> items;
  bool all = true;
  for (const uintptr_t d : defs) {
    const std::optional<uint32_t> item = PtrOk(d) ? Rd<uint32_t>(d + 0x20) : std::nullopt;
    if (!item || *item == 0) {
      Log("mod shop: " + DefsText({d}, cat) + ": no item hash to pass to the game's remove; " + std::string(old_way));
      all = false;
    }
    items.push_back(item.value_or(0));
  }
  if (!all) return false;
  for (size_t i = 0; i < defs.size(); ++i) {
    if (!game_->RemoveItem(car, items[i])) {
      native = false;
      Log("mod shop: REMOVE_VEHICLE_CUSTOM_ITEM was refused (not in the native map, or off the script thread); " +
          std::string(old_way));
      return false;  // refused on the first call: a refusal does not depend on the item
    }
    gone.push_back(Gone{defs[i], items[i], slot});
  }
  return true;
}

std::vector<uintptr_t> Shop::OnPurpose(const Memory& m, const Catalog& cat) {
  std::vector<uintptr_t> out;
  for (const auto& [s, rec] : m.added)
    for (const uintptr_t d : rec)
      if (PtrOk(d) && SlotOfDef(*game_, cat, d) == s) out.push_back(d);
  return out;
}

void Shop::ScheduleCheck(RemoveCheck r) {
  r.id = ++next_check_;
  Pending p{r.id, Key{r.car.lo, r.car.hi}, r.vehicle, {}};
  for (const Gone& g : r.gone) p.defs.push_back(g.def);
  pending_.push_back(std::move(p));
  std::weak_ptr<const int> alive = epoch_;
  game_->After(kRemoveCheckMs, [this, alive, r = std::move(r)] {
    if (const auto keep = alive.lock()) CheckRemoved(r);  // the shop is still the one that queued it
  });
}

void Shop::CheckRemoved(const RemoveCheck& r) {
  pending_.erase(std::remove_if(pending_.begin(), pending_.end(), [&r](const Pending& p) { return p.id == r.id; }),
                 pending_.end());
  static const Catalog kNone;
  const Catalog& cat = r.catalog ? *r.catalog : kNone;
  // The same car: its handle still names the vehicle the remove was for, and it still has its item component.
  const uintptr_t v = VehicleOf(r.car);
  const std::optional<uint32_t> id = v != 0 && v == r.vehicle ? Rd<uint32_t>(v + 0x9c) : std::nullopt;
  const uintptr_t comp = id ? game_->ItemComponent(*id) : 0;
  if (!PtrOk(comp)) {
    Log("mod shop: check of the game's remove: the car changed or is gone; nothing done");
    return;
  }
  const std::vector<uintptr_t> now = List(comp);
  if (now.empty()) {
    Log("mod shop: check of the game's remove: the car's list did not read; nothing done");
    return;
  }
  auto in = [](const std::vector<uintptr_t>& l, uintptr_t d) { return std::find(l.begin(), l.end(), d) != l.end(); };
  // Who took each one off: gone before the installs, or after them (REMOVE); gone with an install (the stock part's
  // install replaced it); still listed.
  size_t by_remove = 0, replaced = 0;
  std::vector<Gone> on;
  for (const Gone& g : r.gone) {
    if (in(now, g.def))
      on.push_back(g);
    else if (in(r.removed, g.def) && !in(r.installed, g.def))
      ++replaced;
    else
      ++by_remove;
  }
  Log("mod shop: stock via game remove: " + std::to_string(by_remove) + " off by REMOVE, " + std::to_string(replaced) +
      " replaced by the stock part's install" + (on.empty() ? "" : "; " + std::to_string(on.size()) + " still listed"));
  // Everything else that left the list since the removes, not by an install nor by remove-slot: a child item the game
  // took with REMOVE. Logged; a stock one goes back with the missing stock parts below, a non-stock one does not.
  std::vector<uintptr_t> logged;
  for (const uintptr_t d : r.before) {
    if (!PtrOk(d) || in(now, d) || in(logged, d)) continue;
    if (std::any_of(r.gone.begin(), r.gone.end(), [d](const Gone& g) { return g.def == d; })) continue;
    if (in(r.removed, d) && !in(r.installed, d)) continue;  // an install replaced it
    const uint32_t s = SlotOfDef(*game_, cat, d);
    if (r.emptied.count(s)) continue;  // remove-slot emptied its slot
    logged.push_back(d);
    std::string why;
    if (in(r.stock, d))
      why = " (stock)";
    else if (Guarded(s))
      why = " (protected slot)";
    else if (in(r.painted, d))
      why = " (painted)";
    else if (in(r.on_purpose, d))
      why = " (fitted on purpose)";
    Log("mod shop: REMOVE also took " + DefsText({d}, cat) + " off" + why);
  }
  // What is still listed goes the old way: its slot emptied (each slot once), unless something new is in that slot
  // since the installs (a later fit: its slot is left as it is).
  std::map<uint32_t, bool> old_way;  // slot -> emptied the old way (false: changed since, left as it is)
  bool emptied = false;
  for (const Gone& g : on) {
    const auto [it, first] = old_way.try_emplace(g.slot, true);
    if (first) {
      const bool changed = std::any_of(now.begin(), now.end(), [&](uintptr_t d) {
        return PtrOk(d) && !in(r.installed, d) && SlotOfDef(*game_, cat, d) == g.slot;
      });
      if (changed) {
        it->second = false;
        Log("mod shop: slot " + Hex32(g.slot) + " changed since Stock; left as it is");
      } else if (t_.remove) {
        emptied = game_->RemoveSlot(comp, g.slot) || emptied;
      }
    }
    if (it->second) Log("mod shop: REMOVE left " + GoneText(g.def, g.item, g.slot) + " on; used remove-slot");
  }
  if (!on.empty() && !t_.remove)
    Log("mod shop: check of the game's remove: item_remove_slot not found; those parts stay on");
  // The stock parts missing whose slot is empty now (one a child removal or the old way took) go back.
  const std::vector<uintptr_t> back = MissingStock(comp, r.stock, cat);
  size_t k = 0;
  for (size_t i = 0; i < back.size(); ++i) k += game_->Install(comp, back[i], i + 1 < back.size());
  if (!back.empty())
    Log("mod shop: check of the game's remove: " + std::to_string(k) + " of " + std::to_string(back.size()) +
        " stock part(s) put back");
  else if (emptied)
    game_->Rebuild(comp, v);
  Log(StockCheck(comp, r.stock, cat));
}

Shop& ProcessShop() {
  static Shop shop;
  return shop;
}

}  // namespace leonida::features::mod_shop
