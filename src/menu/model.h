// SPDX-License-Identifier: GPL-3.0-or-later
// Menu model: a tree of pages, the cursor and back stack, and a change event for Task 8 to bind
// items to natives. Pure logic (no Windows). Design follows Leonida v0.6's menu (pages of
// action / toggle / slider / list / submenu rows, English labels as the language.json keys) and
// Worldsmith's menu.rs (wrapping cursor, a fixed number of visible rows).
//
// Thread: not thread-safe. The overlay thread owns it (input, drawing and the change callback all
// run there); a change callback that needs a native must Enqueue a job for the script thread.
#pragma once
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace leonida {

enum class ItemKind { Action, Toggle, Slider, List, Submenu, Info };

struct Item {
  std::string label;  // the English text, exactly as in language.json
  ItemKind kind = ItemKind::Action;
  int id = 0;  // the caller's tag (Task 8 maps it to a native / config key)
  bool on = false;                                       // Toggle
  double value = 0, min = 0, max = 0, step = 1;          // Slider
  bool integer = true;                                   // Slider: show and round to whole numbers
  std::vector<std::string> options;                      // List
  size_t index = 0;                                      // List
  int target = -1;                                       // Submenu: page id
  std::function<std::string()> text;                     // Info: the value shown, read when drawn
  bool disabled = false;  // drawn dim; Activate / Adjust do nothing (Task 8: no PC native yet)
  // List only: Leonida's lists whose Cross runs an action (CONFIG.md: Set wanted stars, Add cash, Door,
  // Trick...). Left / Right only pick the value (no change event); Activate (Cross) reports the current
  // value without stepping, so the same value can run again.
  bool fires_on_activate = false;
  // Non-zero: items with the same link show one value (two rows on one Leonida variable). A change on
  // one copies its value to the others silently; only the changed item reports.
  int link = 0;
  // The value the item was added with (Toggle / Slider / List): what a reset puts back.
  bool def_on = false;
  double def_value = 0;
  size_t def_index = 0;
  // Action only (Menu::SetResets): running it first puts these items (page id, item index) back to
  // their starting values; each one that changes reports, then the action itself reports. Leonida's
  // Debug Menu > Preview > Reset preview values.
  std::vector<std::pair<int, size_t>> resets;
};

struct Page {
  std::string title;
  std::vector<Item> items;
  size_t cursor = 0;  // remembered while the page is left
  size_t top = 0;     // first visible row (kept by Menu::Visible)
};

// What changed. Fired for every Action run, Toggle flip, Slider move and List move (not for
// navigation, not for a slider already at its limit, and not for a step of a list whose Cross runs an
// action: that list reports on Cross only).
struct Change {
  int page = 0;
  size_t item = 0;
  int id = 0;
  ItemKind kind = ItemKind::Action;
  bool on = false;     // Toggle: the new state
  double value = 0;    // Slider: the new value
  size_t index = 0;    // List: the new index
};
using ChangeFn = std::function<void(const Change&)>;

struct Window {
  size_t first = 0;  // index of the first visible item
  size_t count = 0;  // how many are visible (<= rows)
};

class Menu {
 public:
  // The first page added is the root. Returns the page id (its index).
  int AddPage(std::string title);
  // Item adders return the item's index on the page; a bad page id is ignored (returns SIZE_MAX).
  size_t AddAction(int page, std::string label, int id = 0);
  size_t AddToggle(int page, std::string label, bool on, int id = 0);
  size_t AddSlider(int page, std::string label, double value, double min, double max, double step, int id = 0,
                   bool integer = true);
  size_t AddList(int page, std::string label, std::vector<std::string> options, size_t index = 0, int id = 0);
  size_t AddSubmenu(int page, std::string label, int target_page);
  // A status row (Leonida's "info" rows): `text` is drawn as its value. Selecting or adjusting it
  // does nothing and reports nothing.
  size_t AddInfo(int page, std::string label, std::function<std::string()> text, int id = 0);

  void SetOnChange(ChangeFn fn) { on_change_ = std::move(fn); }

  // Input. Move wraps at both ends; an empty page ignores everything but Back.
  void Move(int delta);
  // Left / Right on the cursor row: flips a toggle, steps a slider (clamped) or a list (wraps).
  // On an action or submenu Right runs it and Left does nothing.
  void Adjust(int dir);
  // Select: runs an action, flips a toggle, enters a submenu, steps a slider / list forward.
  void Activate();
  // Leaves the current submenu (true). At the root it is a no-op (false): closing the menu is the
  // input module's job (the open key).
  bool Back();

  // Values set from outside (Task 9 loading config.json). Silent: no change event. A linked item (Item::link)
  // takes the value too. Return false for a bad index or the wrong kind.
  bool SetToggle(int page, size_t item, bool on);
  bool SetSlider(int page, size_t item, double value);  // clamped
  bool SetList(int page, size_t item, size_t index);
  // Marks a row disabled (or enabled again). False for a bad index.
  bool SetDisabled(int page, size_t item, bool disabled);
  // Marks a list as one whose Cross runs an action (Item::fires_on_activate). False for a bad index or
  // a row that is not a list.
  bool SetFiresOnActivate(int page, size_t item, bool on);
  // Links an item to every other item with the same non-zero `link` (Item::link). False for a bad index.
  bool SetLink(int page, size_t item, int link);
  // Makes an action reset other items to their starting values (Item::resets). False for a bad index or a
  // row that is not an action. Targets that do not exist, are disabled or have no value are skipped.
  bool SetResets(int page, size_t item, std::vector<std::pair<int, size_t>> targets);
  // Binds Leonida's "Remember submenu rows" setting to a toggle of this menu (Debug Menu > Navigation):
  // while that toggle is off, entering a submenu opens it on its first row. The menu reads the toggle
  // itself (overlay thread), so the setting needs no script-thread round trip. False for a bad index or a
  // row that is not a toggle.
  bool BindRememberRows(int page, size_t item);
  // True while submenus open on the row they were left on: always when unbound.
  bool RememberRows() const;

  // Pages built at run time (Task 9b, the XML file pages; Leonida's "dynamic pages"). SetItems replaces the page's
  // rows as a whole (the cursor stays inside the new rows); SetTitle renames it. False for a bad page id.
  bool SetItems(int page, std::vector<Item> items);
  bool SetTitle(int page, std::string title);
  // Turns a row into an enabled entry onto `target` with this label (a placeholder row becomes the way into a page
  // built at run time). False for a bad index or target.
  bool PointSubmenu(int page, size_t item, int target, std::string label);

  // The (page, item) of the first item with this caller id (submenu rows have none); nullopt if none.
  std::optional<std::pair<int, size_t>> Locate(int id) const;

  // State.
  int CurrentPage() const { return stack_.empty() ? 0 : stack_.back(); }
  // An empty menu or a bad page id gives an empty page (never throws).
  const Page& Current() const { return GetPage(CurrentPage()); }
  const Page& GetPage(int page) const;
  size_t PageCount() const { return pages_.size(); }
  size_t Depth() const { return stack_.empty() ? 0 : stack_.size() - 1; }  // 0 at the root
  // The page ids from the root to the current page (the root alone at the root; empty for an empty menu).
  // Read-only: the renderer's breadcrumb.
  const std::vector<int>& PagePath() const { return stack_; }
  size_t Cursor() const { return Current().cursor; }
  const Item* CursorItem() const;  // null on an empty page
  // The slice of the current page to draw in `rows` rows; scrolls the minimum to keep the cursor in.
  Window Visible(size_t rows);
  // Bumped by every change to what is drawn (cursor, values, page), so the renderer can skip frames.
  uint64_t revision() const { return revision_; }

 private:
  Page* Mut(int page);
  void Fire(const Item& it, int page, size_t index);
  void Step(Item& it, int dir, size_t index);
  void Propagate(const Item& it);
  void RunResets(const Item& action);

  std::vector<Page> pages_;
  std::vector<int> stack_;  // pages_ ids from the root to the current page
  ChangeFn on_change_;
  int remember_page_ = -1;  // BindRememberRows
  size_t remember_item_ = 0;
  uint64_t revision_ = 1;
};

// The skeleton tree: the root ("Leonida") lists Leonida's top-level menus, each an
// empty page. features::BuildMenu starts from it and adds the ported rows.
Menu BuildPlaceholderMenu();

}  // namespace leonida
