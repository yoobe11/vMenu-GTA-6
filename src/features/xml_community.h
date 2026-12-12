// SPDX-License-Identifier: GPL-3.0-or-later
// Port of Leonida by AlexZero / goodfeelings (see CREDITS.md).
// Task 9b: Leonida v0.6's XML Community pages (reference/leonida-v0.6/XML_COMMUNITY.md): one page per kind of
// community file (saved locations, outfits, garage cars, model favorites, Spooner maps, Spooner vehicle builds),
// built at run time from the files in <data_dir>\xml\<kind>\ (core/xml_store.h).
//
// The six XML Community Menu rows and the same pages' other entries (Teleport Menu > Saved locations, Player Model
// Menu > Model favorites (XML), Outfit presets > Saved outfits (XML), Object Spooner Menu > Saved maps (XML) and
// Saved vehicles (XML)) are registry placeholders; this controller turns them into entries onto its pages.
//
// Each page: its save row(s), Reload folder (its value: "files: N", "files (bad ones: loader.log): N"), then one row
// per file in file-name order ("<name>  by <author>"), at most 200, then "More files not shown" with how many are
// left out. The folder is read again each time the page opens and on Reload folder. An entry does what the PC port
// can do with it, through the feature APIs only:
//  - saved location: teleport there (Teleports, teleport.h GoTo);
//  - outfit: Load (model, then outfit) of its base outfit when the model is one the PC Model Changer plays as
//    (player_model.h); otherwise listed disabled with the reason;
//  - model favorites: a page of its models; the ones the PC Model Changer plays as become that model, the others
//    are listed disabled;
//  - garage car, Spooner map, Spooner vehicle build: listed disabled (garage cars and vehicle builds are not wired to
//    the vehicle spawn yet; props: script_task.h kPropSpawnUnavailable).
// Saving, only when a row is pressed (never by itself): Save current position writes a new saved-location file;
// Export the 20 preset slots writes each used Outfit presets slot as an outfit file. A file is never overwritten.
//
// Threads: the controller lives on the overlay thread (it owns the menu): it reads and writes the files there.
// What touches the game (teleport, model, outfit, reading the player's position) is sent to the script thread
// through the registry's queue (FeatureRegistry::Enqueuer), exactly like a press of a registry row.
#pragma once
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "model.h"
#include "player_model.h"
#include "registry.h"
#include "xml_store.h"

namespace leonida::features {

// Why the placeholder rows are disabled when no XML pages point them anywhere (registry-only menus, tests).
inline constexpr std::string_view kXmlPageReason =
    "a page of Leonida's community files (xml folder), built at run time by the overlay's XML pages "
    "(features/xml_community.h)";
// The author written into a new file when teleport_author.txt gives none (the PC port has no keyboard to ask one).
inline constexpr std::string_view kDefaultAuthor = "Player";

// What the XML pages do in the game and with the other features.
struct XmlActions {
  // Script thread (sent through the registry's queue).
  std::function<void(const xml::Location&)> teleport;
  std::function<std::optional<xml::Location>()> position;  // where the player (or their car) is now
  std::function<void(uint64_t model, std::string name, uint32_t outfit)> wear;
  std::function<void(uint64_t model, std::string name)> play_as;
  // Overlay thread (thread-safe).
  std::function<std::optional<OutfitRecord>(int slot)> outfit_slot;  // Outfit presets slot 1..20
  std::function<void(std::string)> presets_file_text, garage_file_text;
  bool models = false;  // the Model Changer works on this build (script tasks)
};
// The process-wide ones: Teleports(), Models(), the Presets file / Garage file rows.
XmlActions ProcessXmlActions();

class XmlCommunity {
 public:
  using LogFn = std::function<void(std::string_view)>;
  static constexpr int kFirstId = 0x40000000;  // ids of the rows built here (far above the registry's)

  // `menu` is BuildMenu(reg). Adds the six pages and points the placeholder rows at them. No file I/O.
  XmlCommunity(FeatureRegistry& reg, Menu& menu, xml::XmlFiles files, XmlActions actions, LogFn log);

  // At overlay start: creates the empty xml folders, removes stray temp files, and says what is done with
  // Leonida's old .cfg files (log lines, Presets file / Garage file rows). Writes no file.
  void Start();
  // The menu's change callback: true if it was one of these pages' rows (handled here).
  bool OnChange(const Change& c);
  // Every overlay tick: a page just opened is listed again; a position read for Save current position is written.
  void Tick();
  // Lists a kind's folder again and rebuilds its page.
  void Reload(xml::Kind k);

  int PageOf(xml::Kind k) const { return pages_[size_t(k)]; }
  std::string Status(xml::Kind k) const { return (*status_)[size_t(k)]; }

 private:
  struct Mailbox;
  Item Row(std::string label, std::function<void()> run, std::vector<int>& ids, std::function<std::string()> text = {});
  Item Disabled(std::string label, std::string suffix) const;
  void Build(xml::Kind k, const xml::Listing* listing);
  void SetStatus(xml::Kind k, std::string text);
  void Log(const std::string& line) const;
  void SavePosition();
  void WritePosition(const std::optional<xml::Location>& at);
  void ExportSlots();
  void Send(std::function<void()> job) const;

  FeatureRegistry& reg_;
  Menu& menu_;
  xml::XmlFiles files_;
  XmlActions actions_;
  LogFn log_;
  int pages_[6] = {-1, -1, -1, -1, -1, -1};
  std::vector<int> page_ids_[6];      // the ids of each page's rows (dropped when it is rebuilt)
  std::vector<int> favorite_pages_;   // one page per favorites file, reused
  std::map<int, std::function<void()>> runs_;
  int next_id_ = kFirstId;
  int last_page_ = -1;
  std::shared_ptr<std::vector<std::string>> status_ = std::make_shared<std::vector<std::string>>(6);
  std::shared_ptr<Mailbox> box_;
};

}  // namespace leonida::features
