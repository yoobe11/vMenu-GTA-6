// SPDX-License-Identifier: GPL-3.0-or-later
// The mod shop's pages built at run time (Leonida builds them at run time too; menu page 0x29): Vehicle Menu >
// Customize, Stance & wheels > Wheel design (Customize), Paint > Wraps & liveries (gold) and Paint > Respray colours
// (by name). Customize for the car in use, by the game's real shops (docs/mod-shop-shops-plan.md):
//   Shops for this car > one row per shop (CarView::shops: specialist first; "<name> - <n> parts") > Max upgrades
//     (that shop's own parts only), then a page per slot where it or the car's standard layer (11 cars, 16 bikes:
//     the standard parts every shop sells; mod_shop::PageShops) sells a part (Stock + those parts, game order);
//   All parts > a page per slot (every part, " - <the served shops that sell it>"; " - no shop" when no shop sells
//     it, " - no shop for this car" when only shops that do not serve the car do);
//   Parts no shop sells (only when a part's shop set is 0) > a page per slot of those parts;
//   Write part data to the log (for shop names).
// Wheel design and Wraps & liveries list every part of their slot. The registry rows of those
// names are placeholders this controller points at its pages (as features/xml_community.h does). Logic:
// features/mod_shop.h; map: docs/mod-shop-map.md.
//
// Without a car every row of these pages is disabled and says why ("get in a car first"), and so are the registry
// rows that need one (Paint > Colour, Finish; Stance & wheels > Reset to stock): their label gets the reason. A slot
// page marks the part on the car now "fitted" and the stock one "stock".
//
// Threads: the controller lives on the overlay thread (it owns the menu). It asks the script thread for the car's
// view (Shop::View) through the registry's queue when one of its pages (or Paint / Stance & wheels) opens and every
// ~0.5 s while it stays open, and sends each press there the same way; the answer comes back through a mailbox.
#pragma once
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "mod_shop.h"
#include "model.h"
#include "registry.h"

namespace leonida::features {

// Why the placeholder rows are disabled when no mod shop pages point them anywhere (registry-only menus, tests).
inline constexpr std::string_view kModShopPageReason =
    "a page of the car's own parts, built at run time by the overlay's mod shop pages (features/mod_shop_pages.h)";
inline constexpr std::string_view kNoCarReason = "get in a car first";

// What the pages do on the script thread (the process-wide ones: ProcessModShopActions).
struct ModShopActions {
  std::function<mod_shop::CarView()> view;
  std::function<std::string(uint32_t slot, uint32_t item)> fit;  // item 0: stock
  std::function<std::string(int shop)> max_upgrades;  // one shop (ShopGroup::shop)
  std::function<std::string()> dump;  // the car's part data to the log
  std::function<std::string(uint32_t hash)> respray;
  // "" if parts / paint can work, else why not (decided at start).
  std::string parts_unavailable, paint_unavailable;
};
// Shop() calls on the player's car (GET_VEHICLE_PED_IS_USING (PLAYER_PED_ID, 0)).
ModShopActions ShopActions(mod_shop::Shop& shop);

class ModShopPages {
 public:
  using LogFn = std::function<void(std::string_view)>;
  static constexpr int kFirstId = 0x50000000;  // ids of the rows built here (above the XML pages' 0x40000000 range)
  static constexpr int kLastId = 0x5FFFFFFF;
  static constexpr int kRefreshTicks = 10;     // Tick runs every ~50 ms: a view every ~0.5 s

  // `menu` is BuildMenu(reg). Adds the pages and points the placeholder rows at them (when the shop can work).
  ModShopPages(FeatureRegistry& reg, Menu& menu, ModShopActions actions, LogFn log);

  // The menu's change callback: true if it was one of these pages' rows (handled here).
  bool OnChange(const Change& c);
  // Every overlay tick: takes a view that came back, asks for one when a watched page is open.
  void Tick();
  // Builds the pages from this view now (Tick does it with the script thread's answer; tests call it directly).
  void Show(const mod_shop::CarView& v);

  int customize_page() const { return customize_; }
  int wheels_page() const { return wheels_; }
  int liveries_page() const { return liveries_; }
  int colours_page() const { return colours_; }
  // The All parts page of slot `slot` (-1 if none is shown).
  int SlotPage(uint32_t slot) const;

 private:
  struct Mailbox {
    std::mutex mutex;
    std::optional<mod_shop::CarView> view;
    bool pending = false;
  };
  Item Action(std::string label, std::function<void()> run, std::string value = {});
  static Item Disabled(std::string label, std::string_view why);
  static Item Sub(std::string label, int target, std::string value = {});
  // Stock, then the slot's options `keep` takes (every one if empty); `shops`: the label gets its served shops.
  std::vector<Item> SlotRows(const mod_shop::CarView& v, const mod_shop::Slot& s,
                             const std::function<bool(const mod_shop::Option&)>& keep = {}, bool shops = false);
  // The next page of the pool (added the first time), titled `title`. Show empties the ones it did not take, or
  // gives each one disabled row with the reason when Customize lists no parts (no car, catalog not read...).
  int TakePage(const std::string& title);
  void Request();
  void Send(std::function<std::string()> job);
  void GreyRows(bool car, std::string_view why);
  void Point(const char* label, const char* page, int target);
  bool Watched(int page) const;

  FeatureRegistry& reg_;
  Menu& menu_;
  ModShopActions actions_;
  LogFn log_;
  int customize_ = -1, wheels_ = -1, liveries_ = -1, colours_ = -1;
  int paint_ = -1, stance_ = -1, vehicle_ = -1;  // registry pages watched for the greyed rows
  std::vector<int> pool_;                        // the built pages, reused across cars (pages are never deleted)
  size_t pool_used_ = 0;                         // taken by the last Show
  std::map<uint32_t, int> slot_page_of_;         // All parts' slot pages
  std::map<int, std::function<void()>> runs_;
  int next_id_ = kFirstId;
  int last_page_ = -1;
  int ticks_ = 0;
  std::string shown_;                // what the pages show now (rebuilt only when it changes)
  std::optional<bool> greyed_car_;   // the car state the registry rows were last set for
  std::vector<std::pair<int, std::string>> grey_rows_;  // registry id, its label
  std::shared_ptr<Mailbox> box_ = std::make_shared<Mailbox>();
};

}  // namespace leonida::features
