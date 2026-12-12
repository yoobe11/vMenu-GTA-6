// SPDX-License-Identifier: GPL-3.0-or-later
// Task 9a: Leonida v0.6's saved-settings rows; see settings.h.
#include "settings.h"

#include <algorithm>
#include <cmath>
#include <mutex>

#include "rows.h"

namespace leonida::features {

namespace {

constexpr char kPage[] = "Settings Menu";
constexpr char kNothingYet[] = "Nothing saved or loaded yet";

std::mutex g_status_mutex;
std::string g_saved_status = kNothingYet;
std::string g_language_status = "no language.json: English";

}  // namespace

std::string SavedSettingsStatus() {
  std::lock_guard lock(g_status_mutex);
  return g_saved_status;
}

void SetSavedSettingsStatus(std::string text) {
  std::lock_guard lock(g_status_mutex);
  g_saved_status = std::move(text);
}

std::string LanguageStatus() {
  std::lock_guard lock(g_status_mutex);
  return g_language_status;
}

void SetLanguageStatus(std::string text) {
  std::lock_guard lock(g_status_mutex);
  g_language_status = std::move(text);
}

void AddSettingsMenu(FeatureRegistry& reg) {
  using namespace rows;
  const Path p{kPage};
  // CONFIG.md: "Off by default ... Stored in the file as loadOnStart". No apply: the controller reads the toggle.
  reg.Add(Row(p, "Load on start", ItemKind::Toggle, "loadOnStart"));
  reg.Add(Row(p, "Save settings", ItemKind::Action));
  reg.Add(Row(p, "Load saved settings", ItemKind::Action));
  reg.Add(Row(p, "Delete saved settings", ItemKind::Action));
  {
    RowSpec s = Row(p, "Saved settings", ItemKind::Info);
    s.info = &SavedSettingsStatus;
    reg.Add(std::move(s));
  }
  {
    RowSpec s = Row(p, "Language", ItemKind::Info);
    s.info = &LanguageStatus;
    reg.Add(std::move(s));
  }
  // Port-only (Yoobe Menu, docs/superpowers/specs/2026-12-11-yoobe-look-design.md Part 4): the menu's look. No apply:
  // the controller keeps them (they never reach the script thread) and the overlay reads them (ThemeSettings).
  reg.Add(List(p, "Menu theme", {"Live", "Sunset", "Classic"}, 0, std::string(kMenuThemeKey)));
  reg.Add(List(p, "Theme effects", {"Full", "Subtle", "Off"}, 0, std::string(kThemeEffectsKey)));
  reg.Add(Row(p, "Flashing effects", ItemKind::Toggle, std::string(kFlashingEffectsKey)));
  // Port-only: the in-menu credits. worldsmith's NOTICE.md (GPL-3.0 section 7(b)) asks for the visible credit
  // "worldsmith by worldsmithh" in any in-game credits screen (NOTICES/worldsmith-NOTICE.md). Info rows only.
  const Path credits{kPage, "Credits"};
  const auto credit = [&](const char* label, const char* text) {
    RowSpec s = Row(credits, label, ItemKind::Info);
    s.info = [text] { return std::string(text); };
    reg.Add(std::move(s));
  };
  credit("Yoobe Menu", "GPL-3.0-or-later");
  credit("Leonida v0.6", "AlexZero / goodfeelings");
  credit("worldsmith", "worldsmith by worldsmithh");
  credit("NativeDB", "ScriptHook VI, CC BY 4.0");
  // The vehicle spawn (NOTICES/): each MIT licence asks that its notice travels with substantial portions.
  credit("vicehook", "MIT, Ethan Aldrich");
  credit("Kerosene", "MIT, ACDevkit and the Kerosene contributors");
  credit("gta6master", "MIT, gta6master contributors");
}

uint64_t RunningClock::Advance(uint64_t wall_ms, uint64_t script_ticks) {
  constexpr uint64_t kMaxStepMs = 1000;
  if (!primed_) {
    primed_ = true;
  } else if (script_ticks != last_ticks_) {
    const uint64_t step = wall_ms >= last_wall_ ? wall_ms - last_wall_ : 0;
    ms_ += std::min(step, kMaxStepMs);
  } else {
    return ms_;  // no script tick since the last count: keep its wall time, so no time is dropped at any poll rate
  }
  last_wall_ = wall_ms;
  last_ticks_ = script_ticks;
  return ms_;
}

SettingsController::SettingsController(FeatureRegistry& reg, Menu& menu, ConfigFiles files, LogFn log)
    : reg_(reg), menu_(menu), files_(std::move(files)), log_(std::move(log)) {
  load_on_start_ = reg_.Find("Load on start", kPage);
  save_ = reg_.Find("Save settings", kPage);
  load_ = reg_.Find("Load saved settings", kPage);
  delete_ = reg_.Find("Delete saved settings", kPage);
  theme_ = reg_.Find("Menu theme", kPage);
  effects_ = reg_.Find("Theme effects", kPage);
  flashing_ = reg_.Find("Flashing effects", kPage);
  // Item ids are registry ids; the first item of an id is its row (the menu is built once and never changes).
  std::unordered_map<int, std::pair<int, size_t>> at;
  for (size_t p = 0; p < menu_.PageCount(); ++p) {
    const Page& page = menu_.GetPage(int(p));
    for (size_t i = 0; i < page.items.size(); ++i) {
      const Item& it = page.items[i];
      if (it.id != 0 && it.kind != ItemKind::Submenu) at.emplace(it.id, std::pair<int, size_t>{int(p), i});
    }
  }
  for (int id = 1; id <= int(reg_.size()); ++id) {
    if (reg_.row(id).config_key.empty()) continue;
    const auto found = at.find(id);
    if (found == at.end()) continue;
    keyed_.push_back(Spot{id, found->second.first, found->second.second});
    if (id == load_on_start_) los_spot_ = keyed_.back();
    if (id == theme_) theme_spot_ = keyed_.back();
    if (id == effects_) effects_spot_ = keyed_.back();
    if (id == flashing_) flashing_spot_ = keyed_.back();
  }
  SetSavedSettingsStatus(kNothingYet);
}

void SettingsController::Log(const std::string& line) const {
  if (log_) log_(line);
}

void SettingsController::Status(std::string text) const { SetSavedSettingsStatus(std::move(text)); }

bool SettingsController::LoadOnStartShown() const {
  if (!los_spot_) return false;
  const Page& p = menu_.GetPage(los_spot_->page);
  return los_spot_->item < p.items.size() && p.items[los_spot_->item].on;
}

void SettingsController::ShowLoadOnStart(bool on) {
  if (los_spot_) menu_.SetToggle(los_spot_->page, los_spot_->item, on);
}

bool SettingsController::MenuOnly(int id) const {
  return id != 0 && (id == load_on_start_ || id == theme_ || id == effects_ || id == flashing_);
}

ThemeSettings SettingsController::Look() const {
  ThemeSettings t;
  auto item = [&](const std::optional<Spot>& s) -> const Item* {
    if (!s) return nullptr;
    const Page& p = menu_.GetPage(s->page);
    return s->item < p.items.size() ? &p.items[s->item] : nullptr;
  };
  if (const Item* it = item(theme_spot_)) t.mode = ThemeMode(std::min<size_t>(it->index, 2));
  if (const Item* it = item(effects_spot_)) t.effects = EffectsLevel(std::min<size_t>(it->index, 2));
  if (const Item* it = item(flashing_spot_)) t.flashing = it->on;
  return t;
}

void SettingsController::ShowTheme(const json::Object& obj) {
  auto list = [&](const std::optional<Spot>& s, std::string_view key) {
    const json::Value* v = obj.Find(std::string(key));
    if (s && v && v->type == json::Type::Number) menu_.SetList(s->page, s->item, size_t(std::clamp(std::round(v->number), 0.0, 2.0)));
  };
  list(theme_spot_, kMenuThemeKey);
  list(effects_spot_, kThemeEffectsKey);
  const json::Value* f = obj.Find(std::string(kFlashingEffectsKey));
  if (flashing_spot_ && f && f->type == json::Type::Bool) menu_.SetToggle(flashing_spot_->page, flashing_spot_->item, f->boolean);
}

void SettingsController::Follow(const Change& c) {
  if (c.id <= 0 || size_t(c.id) > reg_.size()) return;
  const RowSpec& src = reg_.row(c.id);
  if (!src.sets || !src.available()) return;
  RowValue v;
  v.on = c.on;
  v.value = c.value;
  v.index = c.index;
  for (const RowSet& s : src.sets(v)) {
    if (s.id <= 0 || size_t(s.id) > reg_.size() || s.id == c.id || !reg_.row(s.id).available()) continue;
    if (MenuOnly(s.id)) continue;  // a row the controller keeps (menu look, Load on start): never sent to the script thread
    const auto at = menu_.Locate(s.id);
    if (!at) continue;
    const Item& it = menu_.GetPage(at->first).items[at->second];
    Change f;
    f.page = at->first;
    f.item = at->second;
    f.id = s.id;
    f.kind = it.kind;
    switch (it.kind) {
      case ItemKind::Toggle:
        if (it.on == s.value.on) continue;
        menu_.SetToggle(f.page, f.item, s.value.on);
        f.on = s.value.on;
        break;
      case ItemKind::Slider:
        if (it.value == s.value.value) continue;
        menu_.SetSlider(f.page, f.item, s.value.value);
        f.value = menu_.GetPage(f.page).items[f.item].value;  // clamped
        break;
      case ItemKind::List:
        if (it.index == s.value.index) continue;
        menu_.SetList(f.page, f.item, s.value.index);
        f.index = menu_.GetPage(f.page).items[f.item].index;
        break;
      default:
        continue;
    }
    reg_.OnChange(f);
  }
}

bool SettingsController::OnChange(const Change& c) {
  if (c.id == 0) return false;
  Follow(c);
  if (c.id == theme_ || c.id == effects_ || c.id == flashing_) {  // the overlay reads the row; Save settings keeps it
    Status("Menu look changed: Save settings keeps it");
    return true;
  }
  if (c.id == load_on_start_) {  // a setting like any other: kept by Save settings, never written by itself
    Status(std::string("Load on start ") + (c.on ? "on" : "off") + ": Save settings keeps it");
    return true;
  }
  if (c.id == save_) {
    Save();
    return true;
  }
  if (c.id == load_) {
    Load();
    return true;
  }
  if (c.id == delete_) {
    Delete();
    return true;
  }
  return false;
}

size_t SettingsController::Apply(const json::Object& obj, bool note_problems) {
  size_t n = 0;
  for (const Spot& s : keyed_) {
    const RowSpec& r = reg_.row(s.id);
    if (r.runs_on_cross) continue;  // an action's argument: actions never run from the file
    const json::Value* v = obj.Find(r.config_key);
    if (!v) continue;  // a key missing: the row keeps its value
    const char* want = nullptr;
    switch (r.kind) {
      case ItemKind::Toggle:
        if (v->type == json::Type::Bool) menu_.SetToggle(s.page, s.item, v->boolean);
        else want = "true / false";
        break;
      case ItemKind::Slider:  // clamped to the row's range (and rounded as a press would) by the menu
        if (v->type == json::Type::Number) menu_.SetSlider(s.page, s.item, v->number);
        else want = "a number";
        break;
      case ItemKind::List: {
        const size_t count = r.options.size();
        if (v->type == json::Type::Number && count > 0) {
          const double i = std::clamp(std::round(v->number), 0.0, double(count - 1));
          menu_.SetList(s.page, s.item, size_t(i));
        } else {
          want = "an option number";
        }
        break;
      }
      default:
        want = "nothing (this row holds no value)";
    }
    if (want) {
      if (note_problems) Log("config: " + r.config_key + ": expected " + want + ", kept the row's value");
      continue;
    }
    ++n;
    if (MenuOnly(s.id) || !r.available()) continue;  // a Settings row, or a disabled row: the value only
    const Item& it = menu_.GetPage(s.page).items[s.item];
    Change c;
    c.page = s.page;
    c.item = s.item;
    c.id = s.id;
    c.kind = it.kind;
    c.on = it.on;
    c.value = it.value;
    c.index = it.index;
    reg_.ApplyFromFile(c);
  }
  return n;
}

void SettingsController::ApplyNow(const json::Object& obj, const char* how) {
  const size_t n = Apply(obj, true);
  second_ = obj;  // CONFIG.md: again a quarter second later, so a row that switches another one on ends as saved
  second_at_ = now_ + kSecondPassMs;
  Status("Loaded " + std::to_string(n) + " setting(s)" + how);
  Log("config: " + std::to_string(n) + " setting(s) loaded from config.json" + how +
      " (applied twice, 0.25 s apart)");
}

void SettingsController::Save() {
  const ConfigRead cur = files_.Read();
  if (cur.status == ConfigRead::Status::Invalid) {
    Log("config: config.json is not valid JSON at " + cur.error + ": not written");
    Status("Not saved: config.json is not valid JSON (see loader.log)");
    return;
  }
  if (cur.status == ConfigRead::Status::Unreadable) {
    Log("config: config.json " + cur.error + ": not written");
    Status("Not saved: config.json could not be read");
    return;
  }
  json::Object obj = cur.status == ConfigRead::Status::Ok ? cur.object : json::Object{};
  size_t n = 0;
  for (const Spot& s : keyed_) {
    const RowSpec& r = reg_.row(s.id);
    if (r.runs_on_cross) continue;
    // A row the port cannot run keeps what the file says; it is written only if the file has no value yet.
    if (!r.available() && obj.Find(r.config_key)) continue;
    const Item& it = menu_.GetPage(s.page).items[s.item];
    switch (r.kind) {
      case ItemKind::Toggle: obj.Set(r.config_key, json::Value::Bool(it.on)); break;
      case ItemKind::Slider: obj.Set(r.config_key, json::Value::Number(it.value)); break;
      case ItemKind::List: obj.Set(r.config_key, json::Value::Number(double(it.index))); break;
      default: continue;
    }
    ++n;
  }
  std::string err;
  if (!files_.Write(obj, &err)) {
    Log("config: could not save: " + err);
    Status("Not saved: the file could not be written (see loader.log)");
    return;
  }
  Status("Saved " + std::to_string(n) + " setting(s)");
  Log("config: " + std::to_string(n) + " setting(s) saved to config.json (" + std::to_string(obj.size()) +
      " key(s) in the file)");
}

void SettingsController::Load() {
  const ConfigRead cur = files_.Read();
  switch (cur.status) {
    case ConfigRead::Status::Missing:
      Status("No saved settings (no config.json)");
      return;
    case ConfigRead::Status::Invalid:
      Log("config: config.json is not valid JSON at " + cur.error + ": not loaded");
      Status("Not loaded: config.json is not valid JSON (see loader.log)");
      return;
    case ConfigRead::Status::Unreadable:
      Log("config: config.json " + cur.error + ": not loaded");
      Status("Not loaded: config.json could not be read");
      return;
    case ConfigRead::Status::Ok:
      break;
  }
  ApplyNow(cur.object, "");
}

void SettingsController::Delete() {
  const ConfigRead cur = files_.Read();
  if (cur.status == ConfigRead::Status::Unreadable) {  // cannot be backed up either: left alone
    Log("config: config.json " + cur.error + ": not deleted");
    Status("Not deleted: config.json could not be read");
    return;
  }
  // The PC theme lives in config.json's menu* keys (theme.h); CONFIG.md keeps the theme out of the saved settings
  // ("their own files"), so Delete keeps them. An invalid file has none that can be read.
  json::Object keep;
  if (cur.status == ConfigRead::Status::Ok)
    for (const json::Member& m : cur.object.members())
      if (m.key.rfind("menu", 0) == 0) keep.Set(m.key, m.value);
  std::string backup;
  if (cur.status != ConfigRead::Status::Missing) {  // the whole file first, so nothing is lost
    std::string err;
    const auto at = files_.Backup(&err);
    if (!at) {
      Log("config: could not back up config.json (" + err + "): not deleted");
      Status("Not deleted: config.json could not be backed up (see loader.log)");
      return;
    }
    backup = PathText(at->filename());
    Log("config: config.json backed up to " + backup + " before deleting the saved settings");
  }
  std::string err;
  if (!files_.Write(keep, &err)) {
    Log("config: could not delete the saved settings: " + err);
    Status("Not deleted: the file could not be written (see loader.log)");
    return;
  }
  ShowLoadOnStart(false);
  start_pending_ = false;
  second_.reset();
  if (cur.status == ConfigRead::Status::Invalid) {
    Log("config: config.json was not valid JSON at " + cur.error + ": backed up, then written as {}");
    Status("Deleted: config.json was not valid JSON (kept as " + backup + ")");
  } else {
    Status(backup.empty() ? std::string("Deleted (Load on start off)")
                          : "Deleted (Load on start off; the old file is " + backup + ")");
  }
  Log("config: saved settings deleted (" + std::to_string(keep.size()) + " menu theme key(s) kept)");
}

void SettingsController::Start(const ConfigRead& at_start, uint64_t running_ms) {
  now_ = started_at_ = running_ms;
  // The menu's look is read at every start, as the theme keys are (not a saved setting that waits for Load on start).
  if (at_start.status == ConfigRead::Status::Ok) ShowTheme(at_start.object);
  if (!at_start.note.empty()) Log("config: " + at_start.note);
  if (files_.MarkerExists()) {  // the crash guard: the game closed within 60 s of the last load at start
    Log("config: config.applying found: the game closed last time right after loading the saved settings; they "
        "are not loaded and loadOnStart is set to false");
    // The marker goes only once no start can load the file unguarded: loadOnStart = false is written, or the file
    // is missing or invalid (neither loads). Otherwise it stays, and every start stays guarded (fails closed).
    bool settled = false;
    switch (at_start.status) {
      case ConfigRead::Status::Ok: {
        json::Object obj = at_start.object;
        obj.Set("loadOnStart", json::Value::Bool(false));
        std::string err;
        settled = files_.Write(obj, &err);
        if (!settled) Log("config: could not write loadOnStart = false (" + err + "): config.applying kept, so the "
                          "next start is guarded too");
        break;
      }
      case ConfigRead::Status::Invalid:
        Log("config: config.json is not valid JSON at " + at_start.error + ": not written");
        settled = true;
        break;
      case ConfigRead::Status::Missing:
        settled = true;
        break;
      case ConfigRead::Status::Unreadable:
        Log("config: config.json " + at_start.error + ": config.applying kept, so the next start is guarded too");
        break;
    }
    if (settled && !files_.RemoveMarker()) Log("config: could not remove config.applying");
    ShowLoadOnStart(false);
    Status(std::string(kGuardMessage));
    return;
  }
  switch (at_start.status) {
    case ConfigRead::Status::Missing:
      Status("No saved settings");
      return;
    case ConfigRead::Status::Invalid:
      Log("config: config.json is not valid JSON at " + at_start.error + ": not loaded / not written");
      Status("config.json is not valid JSON (see loader.log)");
      return;
    case ConfigRead::Status::Unreadable:
      Log("config: config.json " + at_start.error + ": not loaded");
      Status("config.json could not be read");
      return;
    case ConfigRead::Status::Ok:
      break;
  }
  const json::Value* los = at_start.object.Find("loadOnStart");
  const bool on = los && los->type == json::Type::Bool && los->boolean;
  ShowLoadOnStart(on);
  if (!on) {
    Status("Not loaded (Load on start is off)");
    return;
  }
  start_pending_ = true;
  Status("Load on start: loading ~10 s after the menu starts");
  Log("config: Load on start is on: the saved settings are applied ~10 s after the menu starts");
}

void SettingsController::Tick(uint64_t running_ms) {
  now_ = running_ms;
  if (start_pending_ && running_ms - started_at_ >= kLoadOnStartDelayMs) {
    start_pending_ = false;
    const ConfigRead cur = files_.Read();  // as it is now: a Save or Delete since the start counts
    const json::Value* los = cur.status == ConfigRead::Status::Ok ? cur.object.Find("loadOnStart") : nullptr;
    if (cur.status == ConfigRead::Status::Invalid) {
      Log("config: config.json is not valid JSON at " + cur.error + ": not loaded");
      Status("Not loaded: config.json is not valid JSON (see loader.log)");
    } else if (!LoadOnStartShown() || !los || los->type != json::Type::Bool || !los->boolean) {
      Log("config: Load on start is off now: the saved settings are not loaded");
      Status("Not loaded (Load on start is off)");
    } else {
      if (!files_.WriteMarker()) {  // no guard, no load: a crash now would crash every start
        Log("config: could not write config.applying (the crash guard): the saved settings are not loaded at start");
        Status("Not loaded at start: config.applying could not be written (Load saved settings still works)");
      } else {
        Log("config: config.applying written (crash guard) before loading at start");
        marker_pending_ = true;
        marker_at_ = running_ms;
        ApplyNow(cur.object, " at start");
      }
    }
  }
  if (second_ && running_ms >= second_at_) {
    const json::Object obj = std::move(*second_);
    second_.reset();
    Apply(obj, false);
  }
  if (marker_pending_ && running_ms - marker_at_ >= kGuardClearMs) {
    marker_pending_ = false;
    if (files_.RemoveMarker()) Log("config: 60 s of game since loading at start: config.applying removed");
    else Log("config: could not remove config.applying");
  }
}

void SettingsController::Stop() {
  start_pending_ = false;  // this menu loads nothing any more (the next core's menu does its own Load on start)
  second_.reset();
  if (!marker_pending_) return;
  marker_pending_ = false;
  if (files_.RemoveMarker()) Log("config: menu stopped cleanly (core reload) within 60 s of loading at start: "
                                 "config.applying removed");
  else Log("config: could not remove config.applying at the menu's clean stop");
}

}  // namespace leonida::features
