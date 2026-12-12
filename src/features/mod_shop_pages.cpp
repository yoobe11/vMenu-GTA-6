// SPDX-License-Identifier: GPL-3.0-or-later
// The mod shop's pages built at run time (mod_shop_pages.h).
#include "mod_shop_pages.h"

#include <algorithm>
#include <cstdio>
#include <utility>

#include "hashes.h"
#include "invoke.h"
#include "mod_shop_names.h"

namespace leonida::features {

namespace {

// The car the player is using (Worldsmith: GET_VEHICLE_PED_IS_USING (ped, 0)); null on foot.
EntityHandle CarInUse() {
  const EntityHandle ped = PlayerPed();
  if (IsNull(ped)) return {};
  return Call<EntityHandle>(hash::GET_VEHICLE_PED_IS_USING, ped, 0);
}

std::string Hex32(uint32_t v) {
  char buf[16];
  std::snprintf(buf, sizeof buf, "%08X", unsigned(v));
  return buf;
}

uint64_t ShopBit(int shop) { return shop >= 0 && shop < 64 ? uint64_t{1} << shop : 0; }

// All parts: " - " + the served shops that sell the part (`shops`, already masked by the served set), by number, at
// most 2 then " +N"; when none, " - no shop" for a part no shop sells (`all` 0, as on Parts no shop sells) and
// " - no shop for this car" for one only other shops sell.
std::string ShopSuffix(uint64_t shops, uint64_t all) {
  std::string out;
  int named = 0, more = 0;
  for (int n = 0; n < 64; ++n) {
    if (!(shops & ShopBit(n))) continue;
    if (named == 2) {
      ++more;
      continue;
    }
    out += (named++ ? ", " : " - ") + mod_shop::ShopName(n);
  }
  if (!named) return all == 0 ? " - no shop" : " - no shop for this car";
  if (more) out += " +" + std::to_string(more);
  return out;
}

}  // namespace

ModShopActions ShopActions(mod_shop::Shop& shop) {
  ModShopActions a;
  mod_shop::Shop* s = &shop;
  a.view = [s] { return s->View(CarInUse()); };
  a.fit = [s](uint32_t slot, uint32_t item) { return s->Fit(CarInUse(), slot, item); };
  a.max_upgrades = [s](int shop) { return s->MaxUpgrades(CarInUse(), shop); };
  a.dump = [s] { return s->DumpParts(CarInUse()); };
  a.respray = [s](uint32_t hash) { return s->PaintHash(CarInUse(), hash); };
  a.parts_unavailable = shop.Unavailable(mod_shop::Need::Parts);
  a.paint_unavailable = shop.Unavailable(mod_shop::Need::Paint);
  return a;
}

ModShopPages::ModShopPages(FeatureRegistry& reg, Menu& menu, ModShopActions actions, LogFn log)
    : reg_(reg), menu_(menu), actions_(std::move(actions)), log_(std::move(log)) {
  customize_ = menu_.AddPage("Customize");
  wheels_ = menu_.AddPage("Wheel design");
  liveries_ = menu_.AddPage("Wraps & liveries");
  colours_ = menu_.AddPage("Respray colours");
  if (actions_.parts_unavailable.empty()) {
    Point("Customize", "Vehicle Menu", customize_);
    Point("Wheel design (Customize)", "Stance & wheels", wheels_);
    Point("Wraps & liveries (gold)", "Paint", liveries_);
  }
  if (actions_.paint_unavailable.empty()) Point("Respray colours (by name)", "Paint", colours_);
  // The registry rows that need a car, greyed with the reason while there is none.
  for (const auto& [label, page] : {std::pair{"Colour", "Paint"}, std::pair{"Finish", "Paint"},
                                    std::pair{"Reset to stock", "Stance & wheels"}}) {
    const int id = reg_.Find(label, page);
    if (id == 0 || !reg_.row(id).available()) continue;
    grey_rows_.emplace_back(id, reg_.row(id).label);
  }
  auto page_of = [&](const char* label, const char* page) {
    const int id = reg_.Find(label, page);
    const auto at = id ? menu_.Locate(id) : std::nullopt;
    return at ? at->first : -1;
  };
  paint_ = page_of("Colour", "Paint");
  stance_ = page_of("Reset to stock", "Stance & wheels");
  vehicle_ = page_of("Repair vehicle", "Vehicle Menu");
  mod_shop::CarView none;
  none.why = std::string(kNoCarReason);
  Show(none);
}

void ModShopPages::Point(const char* label, const char* page, int target) {
  const int id = reg_.Find(label, page);
  if (id == 0) return;
  const auto at = menu_.Locate(id);
  if (at) menu_.PointSubmenu(at->first, at->second, target, reg_.row(id).label);
}

Item ModShopPages::Action(std::string label, std::function<void()> run, std::string value) {
  Item it;
  it.label = std::move(label);
  it.kind = ItemKind::Action;
  it.id = next_id_++;
  if (next_id_ > kLastId) next_id_ = kFirstId;
  if (!value.empty()) it.text = [value] { return value; };
  runs_[it.id] = std::move(run);
  return it;
}

Item ModShopPages::Disabled(std::string label, std::string_view why) {
  Item it;
  it.label = std::move(label) + " (" + std::string(why) + ")";
  it.kind = ItemKind::Action;
  it.disabled = true;
  return it;
}

Item ModShopPages::Sub(std::string label, int target, std::string value) {
  Item it;
  it.label = std::move(label);
  it.kind = ItemKind::Submenu;
  it.target = target;
  if (!value.empty()) it.text = [value] { return value; };
  return it;
}

int ModShopPages::TakePage(const std::string& title) {
  if (pool_used_ == pool_.size()) pool_.push_back(menu_.AddPage(title));
  const int page = pool_[pool_used_++];
  menu_.SetTitle(page, title);
  return page;
}

int ModShopPages::SlotPage(uint32_t slot) const {
  const auto it = slot_page_of_.find(slot);
  return it == slot_page_of_.end() ? -1 : it->second;
}

void ModShopPages::Send(std::function<std::string()> job) {
  reg_.Enqueuer()([job = std::move(job)] {
    const std::string line = job();
    if (!line.empty()) NativeLog(line);
  });
  Request();
}

void ModShopPages::Request() {
  {
    std::lock_guard lock(box_->mutex);
    if (box_->pending) return;
    box_->pending = true;
  }
  std::weak_ptr<Mailbox> weak = box_;
  auto view = actions_.view;
  reg_.Enqueuer()([weak, view] {
    const auto box = weak.lock();
    if (!box) return;
    mod_shop::CarView v = view ? view() : mod_shop::CarView{};
    std::lock_guard lock(box->mutex);
    box->view = std::move(v);
    box->pending = false;
  });
}

std::vector<Item> ModShopPages::SlotRows(const mod_shop::CarView& v, const mod_shop::Slot& s,
                                         const std::function<bool(const mod_shop::Option&)>& keep, bool shops) {
  std::vector<Item> rows;
  const auto fitted = v.fitted.find(s.slot);
  const auto stock = v.stock.find(s.slot);
  const uint32_t now = fitted == v.fitted.end() ? 0 : fitted->second;
  const uint32_t was = stock == v.stock.end() ? 0 : stock->second;
  const uint32_t slot = s.slot;
  auto fit = actions_.fit;
  rows.push_back(Action("Stock", [this, fit, slot] { Send([fit, slot] { return fit(slot, 0); }); },
                        now == was ? "fitted" : ""));
  for (const mod_shop::Option& o : s.options) {
    if (keep && !keep(o)) continue;
    const uint32_t item = o.item;
    std::string value = o.item == now ? "fitted" : (o.item == was ? "stock" : "");
    rows.push_back(Action(o.label + (o.decal ? " (decal)" : "") + (shops ? ShopSuffix(o.shops & v.served, o.shops) : ""),
                          [this, fit, slot, item] { Send([fit, slot, item] { return fit(slot, item); }); },
                          std::move(value)));
  }
  return rows;
}

void ModShopPages::Show(const mod_shop::CarView& v) {
  // A key of what is shown: rebuild only when it changes (keeps the cursor and avoids churn).
  std::string key = v.car ? "car " + std::to_string(v.model) + (v.catalog ? " c" : " -") : "none " + v.why;
  if (v.car) {
    for (const auto& [slot, item] : v.fitted) key += " " + Hex32(slot) + "=" + Hex32(item);
    key += " |";
    for (const auto& [slot, item] : v.stock) key += " " + Hex32(slot) + "=" + Hex32(item);
    key += " | " + std::to_string(v.slots.size()) + " " + std::to_string(v.colours.size());
    key += " | served " + std::to_string(v.served);
    for (const mod_shop::ShopGroup& g : v.shops)
      key += " " + std::to_string(g.shop) + (g.specialist ? "s" : "") + ":" + std::to_string(g.parts);
    // Every option and its shop set, folded (FNV-1a): which pages a part is on, and its All parts label.
    uint64_t parts = 0xCBF29CE484222325ull;
    for (const mod_shop::Slot& s : v.slots)
      for (const mod_shop::Option& o : s.options)
        for (const uint64_t x : {uint64_t{s.slot}, uint64_t{o.item}, o.shops, uint64_t{o.decal}})
          parts = (parts ^ x) * 0x100000001B3ull;
    key += " | parts " + std::to_string(parts);
  }
  GreyRows(v.car, v.why);
  if (key == shown_) return;
  shown_ = key;
  runs_.clear();
  slot_page_of_.clear();
  pool_used_ = 0;

  const std::string why = v.car ? std::string() : (v.why.empty() ? std::string(kNoCarReason) : v.why);
  const std::string reading = "reading the game's part lists, a few seconds";
  // Customize.
  std::vector<Item> rows;
  std::string blocked;  // why Customize lists no parts now ("" when it does)
  if (!v.car)
    blocked = why;
  else if (!actions_.parts_unavailable.empty())
    blocked = actions_.parts_unavailable;
  else if (!v.catalog)
    blocked = reading;
  else if (v.slots.empty())
    blocked = "the game lists no parts for this car";
  if (!blocked.empty()) {
    rows.push_back(Disabled("Max upgrades", blocked));
  } else {
    // A page per slot holding the options `keep` takes; `shops`: their labels name the shops.
    auto slot_pages = [&](const std::function<bool(const mod_shop::Option&)>& keep, bool shops) {
      std::vector<Item> subs;
      for (const mod_shop::Slot& s : v.slots) {
        if (keep && std::none_of(s.options.begin(), s.options.end(), keep)) continue;
        const int page = TakePage(s.name);
        menu_.SetItems(page, SlotRows(v, s, keep, shops));
        if (!keep) slot_page_of_[s.slot] = page;
        subs.push_back(Sub(s.name, page));
      }
      return subs;
    };

    // Shops for this car: Max upgrades per shop (parts of different shops can exclude each other, so one press
    // never mixes them: the shop's own parts only), then the shop's parts by slot with the standard parts every car
    // (bike) shop sells (PageShops, Ruling R16b), in the slot's game order.
    if (v.shops.empty()) {
      rows.push_back(Disabled("Shops for this car", "no shop the game lists for this car sells its parts"));
    } else {
      const int shops_page = TakePage("Shops for this car");
      std::vector<Item> shop_rows;
      auto max = actions_.max_upgrades;
      for (const mod_shop::ShopGroup& g : v.shops) {
        const int shop = g.shop;
        const uint64_t listed = mod_shop::PageShops(shop, v.served);
        const int page = TakePage(g.name);
        std::vector<Item> r;
        if (mod_shop::MaxPicks(v.slots, shop).empty())
          r.push_back(Disabled("Max upgrades", "this shop sells no upgradable parts for this car"));
        else
          r.push_back(Action("Max upgrades", [this, max, shop] { Send([max, shop] { return max(shop); }); }));
        for (Item& sub : slot_pages([listed](const mod_shop::Option& o) { return (o.shops & listed) != 0; }, false))
          r.push_back(std::move(sub));
        menu_.SetItems(page, std::move(r));
        // The count in the label: a submenu row draws no value.
        shop_rows.push_back(Sub(g.name + (g.specialist ? " (specialist)" : "") + " - " + std::to_string(g.parts) +
                                    (g.parts == 1 ? " part" : " parts"),
                                page));
      }
      menu_.SetItems(shops_page, std::move(shop_rows));
      rows.push_back(Sub("Shops for this car", shops_page));
    }

    // All parts: every part, its shops in the label.
    const int all_page = TakePage("All parts");
    menu_.SetItems(all_page, slot_pages({}, true));
    rows.push_back(Sub("All parts", all_page));

    // Parts no shop sells (shop set 0), only when there are some.
    const auto no_shop = [](const mod_shop::Option& o) { return o.shops == 0; };
    if (std::any_of(v.slots.begin(), v.slots.end(), [&](const mod_shop::Slot& s) {
          return std::any_of(s.options.begin(), s.options.end(), no_shop);
        })) {
      const int none_page = TakePage("Parts no shop sells");
      menu_.SetItems(none_page, slot_pages(no_shop, false));
      rows.push_back(Sub("Parts no shop sells", none_page));
    }

    if (auto dump = actions_.dump)
      rows.push_back(Action("Write part data to the log (for shop names)", [this, dump] { Send(dump); }));
  }
  // The pool's pages this view did not take (a page is never deleted): emptied, or, when Customize lists no parts
  // now, one disabled row saying why (someone left on a deep page, e.g. a shop's Exhaust, sees the reason).
  for (size_t i = pool_used_; i < pool_.size(); ++i) {
    std::vector<Item> r;
    if (!blocked.empty()) r.push_back(Disabled(menu_.GetPage(pool_[i]).title, blocked));
    menu_.SetItems(pool_[i], std::move(r));
  }
  menu_.SetItems(customize_, std::move(rows));

  // Wheel design and Wraps & liveries: one slot each.
  auto one_slot = [&](int page, uint32_t slot, const char* none) {
    std::vector<Item> r;
    const auto s = std::find_if(v.slots.begin(), v.slots.end(), [&](const mod_shop::Slot& x) { return x.slot == slot; });
    if (!v.car)
      r.push_back(Disabled("Stock", why));
    else if (!actions_.parts_unavailable.empty())
      r.push_back(Disabled("Stock", actions_.parts_unavailable));
    else if (!v.catalog)
      r.push_back(Disabled("Stock", reading));
    else if (s == v.slots.end())
      r.push_back(Disabled("Stock", none));
    else
      r = SlotRows(v, *s);
    menu_.SetItems(page, std::move(r));
  };
  one_slot(wheels_, mod_shop::kWheelsSlot, "the game lists no wheels for this car");
  one_slot(liveries_, mod_shop::kLiverySlot, "the game lists no liveries for this car");

  // Respray colours: the car's colour table, named from the paint registry's RGB.
  std::vector<Item> colours;
  if (!v.car) {
    colours.push_back(Disabled("Colour 1", why));
  } else if (!actions_.paint_unavailable.empty()) {
    colours.push_back(Disabled("Colour 1", actions_.paint_unavailable));
  } else if (v.colours.empty()) {
    colours.push_back(Disabled("Colour 1", "no painted part of this car has a colour table the shop can find"));
  } else {
    auto respray = actions_.respray;
    for (const mod_shop::Colour& c : v.colours) {
      const uint32_t hash = c.hash;
      colours.push_back(Action(c.label, [this, respray, hash] { Send([respray, hash] { return respray(hash); }); }));
    }
  }
  menu_.SetItems(colours_, std::move(colours));
}

void ModShopPages::GreyRows(bool car, std::string_view why) {
  if (greyed_car_ == car) return;
  greyed_car_ = car;
  const std::string reason = why.empty() ? std::string(kNoCarReason) : std::string(why);
  for (const auto& [id, label] : grey_rows_) {
    const auto at = menu_.Locate(id);
    if (!at) continue;
    std::vector<Item> items = menu_.GetPage(at->first).items;
    if (at->second >= items.size()) continue;
    items[at->second].disabled = !car;
    items[at->second].label = car ? label : label + " (" + reason + ")";
    menu_.SetItems(at->first, std::move(items));
  }
}

bool ModShopPages::Watched(int page) const {
  if (page == customize_ || page == wheels_ || page == liveries_ || page == colours_) return true;
  if (page == paint_ || page == stance_ || page == vehicle_) return true;
  return std::find(pool_.begin(), pool_.end(), page) != pool_.end();
}

bool ModShopPages::OnChange(const Change& c) {
  if (c.id < kFirstId || c.id > kLastId) return false;
  const auto it = runs_.find(c.id);
  if (it != runs_.end()) {
    const std::function<void()> run = it->second;  // a copy: the run may rebuild the page
    run();
  }
  return true;
}

void ModShopPages::Tick() {
  std::optional<mod_shop::CarView> got;
  {
    std::lock_guard lock(box_->mutex);
    got.swap(box_->view);
  }
  if (got) Show(*got);
  const int cur = menu_.CurrentPage();
  const bool opened = cur != last_page_;
  last_page_ = cur;
  if (!Watched(cur)) return;
  if (opened || ++ticks_ >= kRefreshTicks) {
    ticks_ = 0;
    Request();
  }
}

}  // namespace leonida::features
