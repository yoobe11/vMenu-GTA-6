// SPDX-License-Identifier: GPL-3.0-or-later
#include "registry.h"

#include <atomic>
#include <map>
#include <utility>

#include "hashes.h"
#include "invoke.h"
#include "native_queue.h"

namespace leonida::features {

namespace {
std::atomic<InvokerFn> g_invoker{nullptr};
}  // namespace

void SetInvoker(InvokerFn fn) { g_invoker.store(fn); }

InvokerFn CurrentInvoker() {
  const InvokerFn fn = g_invoker.load();
  return fn ? fn : &detail::CallNative;
}

EntityHandle PlayerPed() { return Call<EntityHandle>(kPlayerPedId); }

uint64_t PlayerIndex() { return Call<uint64_t>(hash::GET_PLAYER_INDEX) & 0xffffffffu; }

namespace {
bool IsOn(const RowSpec& r, const RowValue& v) {
  switch (r.kind) {
    case ItemKind::Toggle:
      return v.on;
    case ItemKind::List:
      return !r.runs_on_cross && v.index != 0;
    case ItemKind::Slider:
      return r.slider_ticks && r.slider_ticks(v.value);
    default:
      return false;
  }
}
}  // namespace

FeatureRegistry::FeatureRegistry(EnqueueFn enqueue) : enqueue_(std::move(enqueue)) {
  if (!enqueue_) enqueue_ = [](std::function<void()> job) { leonida::Enqueue(std::move(job)); };
}

int FeatureRegistry::Add(RowSpec spec) {
  State st;
  st.value = spec.init;
  // On from the start: ticks at once, so AnyTicking holds from the start (the process registry's
  // "Hold the picked weather" is such a row); its tick does nothing until the user acts.
  if (spec.available() && spec.tick && (spec.always_ticks || IsOn(spec, spec.init))) {
    st.ticking = true;
    ++ticking_;
  }
  rows_.push_back(std::move(spec));
  state_.push_back(st);
  return int(rows_.size());
}

int FeatureRegistry::Find(std::string_view label, std::string_view page) const {
  for (size_t i = 0; i < rows_.size(); ++i) {
    const RowSpec& r = rows_[i];
    if (r.label != label) continue;
    if (!page.empty() && (r.path.empty() || r.path.back() != page)) continue;
    return int(i + 1);
  }
  return 0;
}

void FeatureRegistry::OnChange(const Change& c) { Submit(c, false); }

void FeatureRegistry::ApplyFromFile(const Change& c) {
  if (c.id < 1 || size_t(c.id) > rows_.size() || rows_[size_t(c.id - 1)].runs_on_cross) return;
  Submit(c, true);
}

void FeatureRegistry::Submit(const Change& c, bool from_file) {
  if (c.id < 1 || size_t(c.id) > rows_.size()) return;
  const RowSpec& r = rows_[size_t(c.id - 1)];
  if (!r.available()) return;
  RowValue v;
  v.on = c.on;
  v.value = c.value;
  v.index = c.index;
  v.from_file = from_file;
  const int id = c.id;
  enqueue_([this, id, v] { Run(id, v); });
}

void FeatureRegistry::Run(int id, const RowValue& v) {
  const RowSpec& r = rows_[size_t(id - 1)];
  State& st = state_[size_t(id - 1)];
  st.value = v;
  st.value.from_file = false;  // the row's value; how it came is the apply's business only
  if (!r.shared.empty()) {  // one Leonida variable: the other rows take the value and stop ticking
    for (size_t j = 0; j < rows_.size(); ++j) {
      if (j == size_t(id - 1) || rows_[j].shared != r.shared) continue;
      state_[j].value = st.value;
      if (state_[j].ticking) {
        state_[j].ticking = false;
        --ticking_;
      }
    }
  }
  const bool tick = IsOn(r, v) && bool(r.tick);
  if (tick != st.ticking) {
    st.ticking = tick;
    if (tick) ++ticking_;
    else --ticking_;
  }
  st.due = 0;  // a row switched (back) on ticks at once
  if (r.apply) r.apply(v);
}

void FeatureRegistry::Tick(uint64_t now_ms) {
  if (ticking_ == 0) return;
  for (size_t i = 0; i < rows_.size(); ++i) {
    State& st = state_[i];
    if (!st.ticking || now_ms < st.due) continue;
    st.due = now_ms + rows_[i].tick_ms;
    rows_[i].tick();
  }
}

size_t FeatureRegistry::ResetAll() {
  size_t n = 0;
  for (size_t i = 0; i < rows_.size(); ++i) {
    const RowSpec& r = rows_[i];
    State& st = state_[i];
    const RowValue& v = st.value;
    if (r.always_ticks) {  // owns a tick for good: only its reset may undo what the tick looks after
      if (r.available() && r.reset && r.reset()) ++n;
      continue;
    }
    if (r.runs_on_cross) {  // never on: only its reset may undo an earlier Cross
      if (r.available() && r.reset && r.reset()) ++n;
      continue;
    }
    if (!IsOn(r, v) || !r.available()) continue;
    if (r.kind == ItemKind::Slider) {  // a setting: kept; only its per-frame work stops
      if (st.ticking) {
        st.ticking = false;
        --ticking_;
        ++n;
      }
      continue;
    }
    const bool counted = !r.engaged || r.engaged();  // read before the off path clears it
    RowValue off = v;
    off.from_file = false;
    off.on = false;
    off.index = 0;
    Run(int(i + 1), off);
    if (counted) ++n;
  }
  return n;
}

Menu BuildMenu(const FeatureRegistry& reg) {
  Menu m = BuildPlaceholderMenu();
  std::map<std::string, int> pages;  // "A\x1fB" path -> page id
  std::map<std::string, int> links;  // RowSpec::shared -> Item::link
  std::map<int, std::pair<int, size_t>> at;  // registry id -> (page, item)
  for (const Item& it : m.GetPage(0).items) pages[it.label] = it.target;
  for (int id = 1; id <= int(reg.size()); ++id) {
    const RowSpec& r = reg.row(id);
    int page = 0;
    std::string key;
    for (const std::string& name : r.path) {
      key += key.empty() ? name : "\x1f" + name;
      auto found = pages.find(key);
      if (found == pages.end()) {
        const int sub = m.AddPage(name);
        m.AddSubmenu(page, name, sub);
        found = pages.emplace(key, sub).first;
      }
      page = found->second;
    }
    const std::string label =
        r.available() ? r.label
                      : r.label + (r.disabled_suffix.empty() ? std::string(kUnavailableSuffix) : r.disabled_suffix);
    size_t item = 0;
    switch (r.kind) {
      case ItemKind::Toggle:
        item = m.AddToggle(page, label, r.init.on, id);
        break;
      case ItemKind::Slider:
        item = m.AddSlider(page, label, r.init.value, r.min, r.max, r.step, id);
        break;
      case ItemKind::List:
        item = m.AddList(page, label, r.options, r.init.index, id);
        break;
      case ItemKind::Info:
        item = m.AddInfo(page, label, r.info, id);
        break;
      default:
        item = m.AddAction(page, label, id);
        break;
    }
    if (r.runs_on_cross) m.SetFiresOnActivate(page, item, true);
    if (!r.shared.empty()) {
      const int link = links.emplace(r.shared, int(links.size()) + 1).first->second;
      m.SetLink(page, item, link);
    }
    if (!r.available()) m.SetDisabled(page, item, true);
    at[id] = {page, item};
    if (!r.resets.empty()) {
      std::vector<std::pair<int, size_t>> targets;
      for (int t : r.resets) {
        auto found = at.find(t);
        if (found != at.end()) targets.push_back(found->second);
      }
      m.SetResets(page, item, std::move(targets));
    }
    if (r.remember_rows && r.available()) m.BindRememberRows(page, item);
  }
  return m;
}

}  // namespace leonida::features
