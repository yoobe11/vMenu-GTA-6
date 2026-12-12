// SPDX-License-Identifier: GPL-3.0-or-later
// Port of Leonida by AlexZero / goodfeelings (see CREDITS.md).
// Task 9b: Leonida v0.6's XML Community pages; see xml_community.h. Row labels from XML_COMMUNITY.md ("Menu rows",
// "Spooner maps and vehicles") and the v0.6 menu image (its strings "Reload folder", "More files not shown",
// "files (bad ones: loader.log):", "Outfit slot ").
#include "xml_community.h"

#include <cstdio>
#include <mutex>
#include <utility>
#include <variant>

#include "config.h"
#include "leonida_tables/models.h"
#include "script_task.h"
#include "spawn.h"
#include "teleport.h"
#include "vehicle.h"

namespace leonida::features {

using xml::Kind;

struct XmlCommunity::Mailbox {
  std::mutex mutex;
  std::vector<std::optional<xml::Location>> positions;  // read on the script thread, written on the overlay thread
};

namespace {

struct PageSpec {
  const char* title;  // the XML Community Menu row
  const char* save;   // its save row (XML_COMMUNITY.md "Menu rows" / "How to use it")
};
// In xml::Kind order.
constexpr PageSpec kPageSpecs[] = {
    {"Teleport Menu", "Save current position"},  {"Outfits", "Save current outfit"},
    {"Garage", "Save current car"},              {"Model favorites", "Save my favorites as a list"},
    {"Spooner maps", "Save all spawned as a map"}, {"Spooner vehicles", "Save my car + attachments"},
};

// The placeholder rows that open these pages (registry label, its page, the kind).
struct EntryPoint {
  const char* label;
  const char* page;
  Kind kind;
};
constexpr EntryPoint kEntryPoints[] = {
    {"Teleport Menu", "XML Community Menu", Kind::Teleports},
    {"Outfits", "XML Community Menu", Kind::Outfits},
    {"Garage", "XML Community Menu", Kind::Garage},
    {"Model favorites", "XML Community Menu", Kind::Favorites},
    {"Spooner maps", "XML Community Menu", Kind::SpoonerMaps},
    {"Spooner vehicles", "XML Community Menu", Kind::SpoonerVehicles},
    {"Saved locations", "Teleport Menu", Kind::Teleports},
    {"Model favorites (XML)", "Player Model Menu", Kind::Favorites},
    {"Saved outfits (XML)", "Outfit presets", Kind::Outfits},
    {"Saved maps (XML)", "Object Spooner Menu", Kind::SpoonerMaps},
    {"Saved vehicles (XML)", "Object Spooner Menu", Kind::SpoonerVehicles},
};

constexpr std::string_view kNotOnChanger = " (model not on the PC Model Changer)";
constexpr std::string_view kModelNotOnChanger = " (not on the PC Model Changer)";
constexpr std::string_view kNoBase = " (no base outfit: items alone are not put on on PC)";

std::string U8(const std::filesystem::path& p) { return PathText(p); }  // never throws (config.h)

std::string Hex16(uint64_t v) {
  char b[24];
  std::snprintf(b, sizeof b, "0x%016llX", static_cast<unsigned long long>(v));
  return b;
}

// Task 4: the PC Model Changer is Leonida's model list (leonida_tables/models.h); a model plays under its label there.
const leonida_tables::PedModel* PlayableModel(uint64_t key) {
  for (const leonida_tables::PedModel& m : leonida_tables::kModels)
    if (m.model == key) return &m;
  return nullptr;
}

// XML_COMMUNITY.md: shown as "Beach day  by AlexZero".
std::string EntryLabel(const std::string& name, const std::string& author) {
  return author.empty() ? name : name + "  by " + author;
}

}  // namespace

XmlActions ProcessXmlActions() {
  XmlActions a;
  a.teleport = [](const xml::Location& l) {
    GoTo(Teleports(), Vector3{float(l.x), float(l.y), float(l.z)}, float(l.heading));
  };
  a.position = []() -> std::optional<xml::Location> {
    const auto s = CarriedSpot();
    if (!s) return std::nullopt;
    xml::Location l;
    l.x = s->at.x;
    l.y = s->at.y;
    l.z = s->at.z;
    l.heading = s->heading;
    return l;
  };
  a.wear = [](uint64_t model, std::string name, uint32_t outfit) { Models().LoadOutfit(model, std::move(name), outfit); };
  a.play_as = [](uint64_t model, std::string name) { Models().PlayModel(model, std::move(name)); };
  a.outfit_slot = [](int slot) { return Models().SlotAt(slot); };
  a.presets_file_text = [](std::string t) { SetPresetsFileText(std::move(t)); };
  a.garage_file_text = [](std::string t) { SetGarageFileText(std::move(t)); };
  a.models = ScriptTasksAvailable();
  return a;
}

XmlCommunity::XmlCommunity(FeatureRegistry& reg, Menu& menu, xml::XmlFiles files, XmlActions actions, LogFn log)
    : reg_(reg),
      menu_(menu),
      files_(std::move(files)),
      actions_(std::move(actions)),
      log_(std::move(log)),
      box_(std::make_shared<Mailbox>()) {
  for (Kind k : xml::kKinds) pages_[size_t(k)] = menu_.AddPage(kPageSpecs[size_t(k)].title);
  for (const EntryPoint& e : kEntryPoints) {
    const int id = reg_.Find(e.label, e.page);
    if (id == 0) continue;
    const auto at = menu_.Locate(id);
    if (!at) continue;
    menu_.PointSubmenu(at->first, at->second, pages_[size_t(e.kind)], reg_.row(id).label);
  }
  for (Kind k : xml::kKinds) Build(k, nullptr);
}

void XmlCommunity::Log(const std::string& line) const {
  if (log_) log_(line);
}

void XmlCommunity::Send(std::function<void()> job) const { reg_.Enqueuer()(std::move(job)); }

void XmlCommunity::SetStatus(Kind k, std::string text) {
  (*status_)[size_t(k)] = std::move(text);
  const int page = pages_[size_t(k)];
  std::string title = menu_.GetPage(page).title;
  menu_.SetTitle(page, std::move(title));  // the same title: only so the menu draws the new value
}

Item XmlCommunity::Row(std::string label, std::function<void()> run, std::vector<int>& ids,
                       std::function<std::string()> text) {
  Item it;
  it.label = std::move(label);
  it.kind = ItemKind::Action;
  it.id = next_id_++;
  it.text = std::move(text);
  runs_[it.id] = std::move(run);
  ids.push_back(it.id);
  return it;
}

Item XmlCommunity::Disabled(std::string label, std::string suffix) const {
  Item it;
  it.label = std::move(label) + suffix;
  it.kind = ItemKind::Action;
  it.disabled = true;
  return it;
}

void XmlCommunity::Start() {
  files_.CreateFolders();  // "The loader creates the folders": empty folders only
  for (const std::string& line : files_.RemoveStrayTemps()) Log(line);
  bool outfits_cfg = false, garage_cfg = false;
  for (const xml::XmlFiles::OldFile& f : files_.OldFiles()) {
    const std::string where = "xml: " + U8(f.path) + " found: not read on PC";
    if (f.name == "outfits.cfg") {
      outfits_cfg = true;
      Log(where + " (Leonida's format of it is not mapped); kept as it is. The 20 Outfit presets slots stay in "
                  "memory; XML Community Menu > Outfits > Export the 20 preset slots writes them as XML outfit files");
    } else if (f.name == "garage.cfg") {
      garage_cfg = true;
      Log(where + " (Leonida's format of it is not mapped); kept as it is. The 10 garage slots stay in memory (they "
                  "hold the car's 64-bit model key)");
    } else if (f.name == "theme.cfg") {
      Log(where + " (its format is not mapped); kept as it is. The PC menu's theme is config.json's menu* keys, "
                  "which win");
    } else if (f.name == "layout.cfg") {
      Log(where + " (its format is not mapped); kept as it is. The PC menu keeps its own layout");
    } else {
      Log(where + ": the VI-Patches are PS5 game patches the PC port does not apply; kept as it is");
    }
  }
  if (actions_.presets_file_text)
    actions_.presets_file_text(outfits_cfg ? "outfits.cfg kept, not read on PC (slots in memory)"
                                           : "in memory (no outfits.cfg)");
  if (actions_.garage_file_text)
    actions_.garage_file_text(garage_cfg ? "garage.cfg kept, not read on PC (slots in memory)"
                                         : "in memory (no garage.cfg)");
}

bool XmlCommunity::OnChange(const Change& c) {
  if (c.id < kFirstId) return false;
  const auto it = runs_.find(c.id);
  if (it != runs_.end()) {
    const std::function<void()> run = it->second;  // a copy: the run may rebuild the page (and drop this row)
    run();
  }
  return true;
}

void XmlCommunity::Tick() {
  std::vector<std::optional<xml::Location>> got;
  {
    std::lock_guard lock(box_->mutex);
    got.swap(box_->positions);
  }
  for (const auto& at : got) WritePosition(at);
  const int cur = menu_.CurrentPage();
  if (cur == last_page_) return;
  last_page_ = cur;
  for (Kind k : xml::kKinds)
    if (pages_[size_t(k)] == cur) Reload(k);  // "also done each time the page opens"
}

void XmlCommunity::Reload(Kind k) {
  const xml::Listing l = files_.List(k);
  const std::string folder = xml::Info(k).folder_u8;
  const size_t n = l.entries.size() + l.bad;
  Log("xml: " + folder + ": " + std::to_string(l.entries.size()) + " file(s) listed (" + std::to_string(l.read) +
      " read)");
  if (l.not_read)
    Log("xml: " + folder + ": " + std::to_string(l.not_read) + " file(s) not read yet (over the " +
        std::to_string(files_.read_budget()) + "-byte read budget): Reload folder reads on");
  if (l.bad)
    Log("xml: " + folder + ": " + std::to_string(l.bad) + " file(s) skipped, the first: " + l.first_bad);
  if (l.not_shown)
    Log("xml: " + folder + ": " + std::to_string(l.not_shown) + " more file(s) not shown (the first 200 are listed)");
  if (!l.error.empty()) Log("xml: " + l.error);
  Build(k, &l);
  SetStatus(k, !l.error.empty() ? "file error"
                : l.bad        ? "files (bad ones: loader.log): " + std::to_string(n)
                               : "files: " + std::to_string(n));
  if (l.entries.empty()) return;
  // Garage cars and Spooner vehicle builds: not kSpawnUnavailable (the script tasks resolve); the files are simply
  // not wired to the vehicle spawn yet.
  if (k == Kind::Garage)
    Log("xml: garage cars are listed, not spawned: not available on PC yet: garage files are not wired to the vehicle "
        "spawn yet");
  else if (k == Kind::SpoonerMaps)
    Log("xml: Spooner maps are listed, not spawned: " + std::string(kPropSpawnUnavailable));
  else if (k == Kind::SpoonerVehicles)
    Log("xml: Spooner vehicle builds are listed, not spawned: not available on PC yet: Spooner vehicle builds are not "
        "wired to the vehicle spawn yet");
}

void XmlCommunity::Build(Kind k, const xml::Listing* listing) {
  std::vector<int>& ids = page_ids_[size_t(k)];
  for (int id : ids) runs_.erase(id);
  ids.clear();
  const std::string na(kUnavailableSuffix);
  std::vector<Item> items;
  // The save rows (XML_COMMUNITY.md "Menu rows"). Leonida asks the name and author on the PS5 keyboard; the PC port
  // has no text entry, so only the rows that need no typed text are available (see the report: names are made up).
  const char* save = kPageSpecs[size_t(k)].save;
  switch (k) {
    case Kind::Teleports: items.push_back(Row(save, [this] { SavePosition(); }, ids)); break;
    case Kind::Outfits:
      items.push_back(Disabled(save, na));
      items.push_back(Row("Export the 20 preset slots", [this] { ExportSlots(); }, ids));
      break;
    case Kind::Garage:
      items.push_back(Disabled(save, na));
      items.push_back(Disabled("Export the 10 slots", na));
      break;
    default: items.push_back(Disabled(save, na)); break;
  }
  items.push_back(Row("Reload folder", [this, k] { Reload(k); }, ids, [st = status_, k] { return (*st)[size_t(k)]; }));

  size_t favorites = 0;
  if (listing) {
    for (const xml::FileEntry& e : listing->entries) {
      const std::string label = EntryLabel(e.name, e.author);
      if (const auto* locs = std::get_if<std::vector<xml::Location>>(&e.content)) {
        for (const xml::Location& loc : *locs) {
          const std::string name = loc.name.empty() ? xml::ShowText(e.file.substr(0, e.file.size() - 4))
                                                    : xml::ShowText(loc.name);
          const std::string author = xml::ShowText(loc.author);
          items.push_back(Row(EntryLabel(name, author), [this, loc] {
            Send([go = actions_.teleport, loc] {
              if (go) go(loc);
            });
          }, ids));
        }
      } else if (const auto* o = std::get_if<xml::Outfit>(&e.content)) {
        const leonida_tables::PedModel* m = PlayableModel(o->model);
        if (!actions_.models) {
          items.push_back(Disabled(label, na));
        } else if (!m) {
          items.push_back(Disabled(label, std::string(kNotOnChanger)));
        } else if (!o->base) {
          items.push_back(Disabled(label, std::string(kNoBase)));
        } else {
          const uint64_t model = o->model;
          const uint32_t base = *o->base;
          const size_t skipped = o->items.size();
          const std::string file = e.file, name = m->label;
          items.push_back(Row(label, [this, model, base, skipped, file, name] {
            if (skipped)
              Log("xml: " + file + ": " + std::to_string(skipped) +
                  " item(s) not put on (no item-by-item dressing on PC); its base outfit is");
            Send([wear = actions_.wear, model, name, base] {
              if (wear) wear(model, name, base);
            });
          }, ids));
        }
      } else if (const auto* f = std::get_if<xml::Favorites>(&e.content)) {
        // "Open (its models: Cross = become that model)": a page of its own, reused across reloads.
        if (favorites >= favorite_pages_.size()) favorite_pages_.push_back(menu_.AddPage(e.name));
        const int page = favorite_pages_[favorites++];
        menu_.SetTitle(page, e.name);
        std::vector<Item> models;
        for (const uint64_t key : f->models) {
          const leonida_tables::PedModel* m = PlayableModel(key);
          if (!m) {
            models.push_back(Disabled(Hex16(key), std::string(kModelNotOnChanger)));
          } else if (!actions_.models) {
            models.push_back(Disabled(m->label, na));
          } else {
            const std::string name = m->label;
            models.push_back(Row(name, [this, key, name] {
              Send([play = actions_.play_as, key, name] {
                if (play) play(key, name);
              });
            }, ids));
          }
        }
        menu_.SetItems(page, std::move(models));
        Item sub;
        sub.label = label;
        sub.kind = ItemKind::Submenu;
        sub.target = page;
        items.push_back(std::move(sub));
      } else {
        // Garage cars, Spooner maps and vehicle builds: listed (name and author), not spawned on PC.
        items.push_back(Disabled(label, na));
      }
    }
    if (listing->not_read) {  // past the read budget (fix round 1, I-3): the next opening or Reload folder reads them
      Item later;
      later.label = "Not read yet (Reload folder)";
      later.kind = ItemKind::Info;
      const std::string count = std::to_string(listing->not_read);
      later.text = [count] { return count; };
      items.push_back(std::move(later));
    }
    if (listing->not_shown) {
      Item more;
      more.label = "More files not shown";
      more.kind = ItemKind::Info;
      const std::string count = std::to_string(listing->not_shown);
      more.text = [count] { return count; };
      items.push_back(std::move(more));
    }
  }
  for (size_t i = favorites; k == Kind::Favorites && i < favorite_pages_.size(); ++i) menu_.SetItems(favorite_pages_[i], {});
  menu_.SetItems(pages_[size_t(k)], std::move(items));
}

void XmlCommunity::SavePosition() {
  if (!actions_.position) return;
  // The position is read on the script thread (natives); the file is written here, at the next Tick.
  Send([box = box_, where = actions_.position] {
    std::optional<xml::Location> at = where();
    std::lock_guard lock(box->mutex);
    box->positions.push_back(std::move(at));
  });
}

void XmlCommunity::WritePosition(const std::optional<xml::Location>& at) {
  if (!at) {
    Log("xml: teleports: no player: nothing saved");
    SetStatus(Kind::Teleports, "no player: nothing saved");
    return;
  }
  if (!xml::InsideMap(at->x, at->y, at->z)) {
    Log("xml: teleports: position outside the map: not saved");  // the loader's words
    SetStatus(Kind::Teleports, "position outside the map: not saved");
    return;
  }
  xml::Location l = *at;
  char name[64];
  std::snprintf(name, sizeof name, "Location %.0f %.0f %.0f", l.x, l.y, l.z);
  l.name = name;
  l.author = files_.Author();
  if (l.author.empty()) l.author = std::string(kDefaultAuthor);
  const auto w = files_.WriteNew(Kind::Teleports, l.name, l.author, xml::WriteLocation(l));
  const std::string file = U8(w.path.filename());
  switch (w.status) {
    case xml::XmlFiles::Written::Status::Written:
      Log("xml: saved " + U8(w.path));
      Reload(Kind::Teleports);
      SetStatus(Kind::Teleports, "saved: " + file);
      break;
    case xml::XmlFiles::Written::Status::Same:
      Log("xml: teleports: " + file + " already holds this location: nothing written");
      SetStatus(Kind::Teleports, "already saved: " + file);
      break;
    default:
      Log("xml: teleports: not saved: " + w.error);
      SetStatus(Kind::Teleports, "file error");
      break;
  }
}

void XmlCommunity::ExportSlots() {
  std::string author = files_.Author();
  if (author.empty()) author = std::string(kDefaultAuthor);
  size_t written = 0, same = 0, failed = 0;
  for (int slot = 1; slot <= PlayerModels::kSlots; ++slot) {
    const auto rec = actions_.outfit_slot ? actions_.outfit_slot(slot) : std::nullopt;
    if (!rec || rec->model == 0) continue;
    // XML_COMMUNITY.md: "Writes every used old slot ... as a file, "Outfit slot 3" by the last author". A PC slot
    // holds the model and the outfit worn on it: the outfit is the file's base, with no items.
    xml::Outfit o;
    o.name = "Outfit slot " + std::to_string(slot);
    o.author = author;
    o.model = rec->model;
    if (rec->outfit != 0) o.base = rec->outfit;
    const auto w = files_.WriteNew(Kind::Outfits, o.name, author, xml::WriteOutfit(o));
    switch (w.status) {
      case xml::XmlFiles::Written::Status::Written:
        ++written;
        Log("xml: saved " + U8(w.path));
        break;
      case xml::XmlFiles::Written::Status::Same: ++same; break;
      default:
        ++failed;
        Log("xml: outfits: slot " + std::to_string(slot) + " not exported: " + w.error);
        break;
    }
  }
  if (written + same + failed == 0) {
    SetStatus(Kind::Outfits, "no used preset slot to export");
    return;
  }
  Reload(Kind::Outfits);
  std::string text = "exported: " + std::to_string(written) + " (already there: " + std::to_string(same) + ")";
  if (failed) text += ", file errors: " + std::to_string(failed);
  Log("xml: outfits: " + text);
  SetStatus(Kind::Outfits, text);
}

}  // namespace leonida::features
