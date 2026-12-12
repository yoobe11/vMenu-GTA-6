// SPDX-License-Identifier: GPL-3.0-or-later
#include "model.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace leonida {

namespace {
constexpr size_t kNone = std::numeric_limits<size_t>::max();

double Snap(const Item& it, double v) {
  if (it.integer) v = std::round(v);
  return std::clamp(v, std::min(it.min, it.max), std::max(it.min, it.max));
}
}  // namespace

const Page& Menu::GetPage(int page) const {
  static const Page kEmpty{};
  if (page < 0 || size_t(page) >= pages_.size()) return kEmpty;
  return pages_[size_t(page)];
}

Page* Menu::Mut(int page) {
  if (page < 0 || size_t(page) >= pages_.size()) return nullptr;
  return &pages_[size_t(page)];
}

int Menu::AddPage(std::string title) {
  pages_.push_back(Page{std::move(title), {}, 0, 0});
  if (stack_.empty()) stack_.push_back(0);
  ++revision_;
  return int(pages_.size()) - 1;
}

size_t Menu::AddAction(int page, std::string label, int id) {
  Page* p = Mut(page);
  if (!p) return kNone;
  Item it;
  it.label = std::move(label);
  it.kind = ItemKind::Action;
  it.id = id;
  p->items.push_back(std::move(it));
  ++revision_;
  return p->items.size() - 1;
}

size_t Menu::AddToggle(int page, std::string label, bool on, int id) {
  Page* p = Mut(page);
  if (!p) return kNone;
  Item it;
  it.label = std::move(label);
  it.kind = ItemKind::Toggle;
  it.on = on;
  it.def_on = on;
  it.id = id;
  p->items.push_back(std::move(it));
  ++revision_;
  return p->items.size() - 1;
}

size_t Menu::AddSlider(int page, std::string label, double value, double min, double max, double step, int id,
                       bool integer) {
  Page* p = Mut(page);
  if (!p) return kNone;
  Item it;
  it.label = std::move(label);
  it.kind = ItemKind::Slider;
  it.min = min;
  it.max = max;
  it.step = step > 0 ? step : 1;
  it.integer = integer;
  it.id = id;
  it.value = Snap(it, value);
  it.def_value = it.value;
  p->items.push_back(std::move(it));
  ++revision_;
  return p->items.size() - 1;
}

size_t Menu::AddList(int page, std::string label, std::vector<std::string> options, size_t index, int id) {
  Page* p = Mut(page);
  if (!p) return kNone;
  Item it;
  it.label = std::move(label);
  it.kind = ItemKind::List;
  it.id = id;
  it.index = options.empty() ? 0 : std::min(index, options.size() - 1);
  it.def_index = it.index;
  it.options = std::move(options);
  p->items.push_back(std::move(it));
  ++revision_;
  return p->items.size() - 1;
}

size_t Menu::AddSubmenu(int page, std::string label, int target_page) {
  Page* p = Mut(page);
  if (!p) return kNone;
  Item it;
  it.label = std::move(label);
  it.kind = ItemKind::Submenu;
  it.target = target_page;
  p->items.push_back(std::move(it));
  ++revision_;
  return p->items.size() - 1;
}

size_t Menu::AddInfo(int page, std::string label, std::function<std::string()> text, int id) {
  Page* p = Mut(page);
  if (!p) return kNone;
  Item it;
  it.label = std::move(label);
  it.kind = ItemKind::Info;
  it.text = std::move(text);
  it.id = id;
  p->items.push_back(std::move(it));
  ++revision_;
  return p->items.size() - 1;
}

const Item* Menu::CursorItem() const {
  if (pages_.empty()) return nullptr;
  const Page& p = Current();
  return p.cursor < p.items.size() ? &p.items[p.cursor] : nullptr;
}

void Menu::Fire(const Item& it, int page, size_t index) {
  if (!on_change_) return;
  Change c;
  c.page = page;
  c.item = index;
  c.id = it.id;
  c.kind = it.kind;
  c.on = it.on;
  c.value = it.value;
  c.index = it.index;
  on_change_(c);
}

void Menu::Move(int delta) {
  if (pages_.empty()) return;
  Page& p = pages_[size_t(CurrentPage())];
  const long long n = static_cast<long long>(p.items.size());
  if (n == 0) return;
  long long c = (static_cast<long long>(p.cursor) + delta) % n;
  if (c < 0) c += n;
  p.cursor = size_t(c);
  ++revision_;
}

void Menu::Step(Item& it, int dir, size_t index) {
  const int page = CurrentPage();
  switch (it.kind) {
    case ItemKind::Toggle:
      it.on = !it.on;
      break;
    case ItemKind::Slider: {
      const double v = Snap(it, it.value + dir * it.step);
      if (v == it.value) return;  // already at the limit: nothing changed, nothing to report
      it.value = v;
      break;
    }
    case ItemKind::List:
      if (it.options.empty()) return;
      it.index = (it.index + (dir > 0 ? 1 : it.options.size() - 1)) % it.options.size();
      if (it.fires_on_activate) {  // only the action's argument moved: nothing to report yet
        ++revision_;
        return;
      }
      break;
    default:
      return;
  }
  ++revision_;
  Propagate(it);
  Fire(it, page, index);
}

void Menu::Adjust(int dir) {
  if (pages_.empty() || dir == 0) return;
  Page& p = pages_[size_t(CurrentPage())];
  if (p.cursor >= p.items.size()) return;
  Item& it = p.items[p.cursor];
  if (it.disabled) return;
  if (it.kind == ItemKind::Action || it.kind == ItemKind::Submenu) {
    if (dir > 0) Activate();
    return;
  }
  Step(it, dir, p.cursor);
}

void Menu::Activate() {
  if (pages_.empty()) return;
  Page& p = pages_[size_t(CurrentPage())];
  if (p.cursor >= p.items.size()) return;
  Item& it = p.items[p.cursor];
  if (it.disabled) return;
  switch (it.kind) {
    case ItemKind::Action: {
      const int page = CurrentPage();
      const size_t index = p.cursor;
      if (!it.resets.empty()) RunResets(it);
      Fire(pages_[size_t(page)].items[index], page, index);
      ++revision_;
      break;
    }
    case ItemKind::Submenu:
      if (it.target >= 0 && size_t(it.target) < pages_.size()) {
        if (!RememberRows()) {  // Leonida's "Remember submenu rows" off: open on the first row
          pages_[size_t(it.target)].cursor = 0;
          pages_[size_t(it.target)].top = 0;
        }
        stack_.push_back(it.target);
        ++revision_;
      }
      break;
    case ItemKind::List:
      if (it.fires_on_activate) {  // Cross runs the action with the value picked
        Fire(it, CurrentPage(), p.cursor);
        ++revision_;
        break;
      }
      Step(it, 1, p.cursor);
      break;
    default:
      Step(it, 1, p.cursor);
  }
}

bool Menu::Back() {
  if (stack_.size() <= 1) return false;
  stack_.pop_back();
  ++revision_;
  return true;
}

bool Menu::SetToggle(int page, size_t item, bool on) {
  Page* p = Mut(page);
  if (!p || item >= p->items.size() || p->items[item].kind != ItemKind::Toggle) return false;
  p->items[item].on = on;
  Propagate(p->items[item]);
  ++revision_;
  return true;
}

bool Menu::SetSlider(int page, size_t item, double value) {
  Page* p = Mut(page);
  if (!p || item >= p->items.size() || p->items[item].kind != ItemKind::Slider) return false;
  p->items[item].value = Snap(p->items[item], value);
  Propagate(p->items[item]);
  ++revision_;
  return true;
}

bool Menu::SetList(int page, size_t item, size_t index) {
  Page* p = Mut(page);
  if (!p || item >= p->items.size() || p->items[item].kind != ItemKind::List || index >= p->items[item].options.size())
    return false;
  p->items[item].index = index;
  Propagate(p->items[item]);
  ++revision_;
  return true;
}

std::optional<std::pair<int, size_t>> Menu::Locate(int id) const {
  if (id == 0) return std::nullopt;
  for (size_t p = 0; p < pages_.size(); ++p)
    for (size_t i = 0; i < pages_[p].items.size(); ++i) {
      const Item& it = pages_[p].items[i];
      if (it.id == id && it.kind != ItemKind::Submenu) return std::pair<int, size_t>{int(p), i};
    }
  return std::nullopt;
}

bool Menu::SetLink(int page, size_t item, int link) {
  Page* p = Mut(page);
  if (!p || item >= p->items.size()) return false;
  p->items[item].link = link;
  return true;
}

void Menu::Propagate(const Item& it) {
  if (it.link == 0) return;
  for (Page& p : pages_)
    for (Item& other : p.items) {
      if (&other == &it || other.link != it.link || other.kind != it.kind) continue;
      other.on = it.on;
      other.value = it.value;
      other.index = it.index;
    }
}

void Menu::RunResets(const Item& action) {
  const std::vector<std::pair<int, size_t>> targets = action.resets;  // copied: the loop runs change callbacks
  for (const auto& [page, index] : targets) {
    Page* p = Mut(page);
    if (!p || index >= p->items.size()) continue;
    Item& t = p->items[index];
    if (t.disabled) continue;
    bool changed = false;
    switch (t.kind) {
      case ItemKind::Toggle:
        changed = t.on != t.def_on;
        t.on = t.def_on;
        break;
      case ItemKind::Slider:
        changed = t.value != t.def_value;
        t.value = t.def_value;
        break;
      case ItemKind::List:
        changed = t.index != t.def_index;
        t.index = t.def_index;
        break;
      default:
        break;
    }
    if (!changed) continue;
    ++revision_;
    Propagate(t);
    Fire(t, page, index);
  }
}

bool Menu::SetResets(int page, size_t item, std::vector<std::pair<int, size_t>> targets) {
  Page* p = Mut(page);
  if (!p || item >= p->items.size() || p->items[item].kind != ItemKind::Action) return false;
  p->items[item].resets = std::move(targets);
  return true;
}

bool Menu::BindRememberRows(int page, size_t item) {
  Page* p = Mut(page);
  if (!p || item >= p->items.size() || p->items[item].kind != ItemKind::Toggle) return false;
  remember_page_ = page;
  remember_item_ = item;
  return true;
}

bool Menu::RememberRows() const {
  if (remember_page_ < 0) return true;
  const Page& p = GetPage(remember_page_);
  return remember_item_ >= p.items.size() || p.items[remember_item_].on;
}

bool Menu::SetFiresOnActivate(int page, size_t item, bool on) {
  Page* p = Mut(page);
  if (!p || item >= p->items.size() || p->items[item].kind != ItemKind::List) return false;
  p->items[item].fires_on_activate = on;
  ++revision_;
  return true;
}

bool Menu::SetItems(int page, std::vector<Item> items) {
  Page* p = Mut(page);
  if (!p) return false;
  p->items = std::move(items);
  if (p->cursor >= p->items.size()) p->cursor = p->items.empty() ? 0 : p->items.size() - 1;
  if (p->top > p->cursor) p->top = p->cursor;
  ++revision_;
  return true;
}

bool Menu::SetTitle(int page, std::string title) {
  Page* p = Mut(page);
  if (!p) return false;
  p->title = std::move(title);
  ++revision_;
  return true;
}

bool Menu::PointSubmenu(int page, size_t item, int target, std::string label) {
  Page* p = Mut(page);
  if (!p || item >= p->items.size() || target < 0 || size_t(target) >= pages_.size()) return false;
  Item& it = p->items[item];
  it.kind = ItemKind::Submenu;
  it.target = target;
  it.label = std::move(label);
  it.disabled = false;
  ++revision_;
  return true;
}

bool Menu::SetDisabled(int page, size_t item, bool disabled) {
  Page* p = Mut(page);
  if (!p || item >= p->items.size()) return false;
  p->items[item].disabled = disabled;
  ++revision_;
  return true;
}

Window Menu::Visible(size_t rows) {
  if (pages_.empty() || rows == 0) return {};
  Page& p = pages_[size_t(CurrentPage())];
  const size_t n = p.items.size();
  if (n == 0) {
    p.top = 0;
    return {};
  }
  if (n <= rows) {
    p.top = 0;
  } else {
    if (p.cursor < p.top) p.top = p.cursor;
    if (p.cursor >= p.top + rows) p.top = p.cursor + 1 - rows;
    p.top = std::min(p.top, n - rows);
  }
  return {p.top, std::min(rows, n)};
}

Menu BuildPlaceholderMenu() {
  Menu m;
  const int root = m.AddPage("Leonida");
  // Leonida v0.6's top-level menus, in its order (Task 2's menu tree); Task 8 fills the pages.
  for (const char* name : {"Self Menu", "Player Model Menu", "Stats Menu", "Wanted Level Menu", "Vehicle Menu",
                           "Teleport Menu", "Weapon Menu", "World Menu", "Consumables Menu", "Object Spooner Menu",
                           "Bodyguard Menu", "Animations Menu", "Fun Menu", "Particles Menu", "Game Mods Menu",
                           "XML Community Menu", "IPL Menu", "Misc Menu", "Settings Menu", "Debug Menu"}) {
    const int page = m.AddPage(name);
    m.AddSubmenu(root, name, page);
  }
  return m;
}

}  // namespace leonida
