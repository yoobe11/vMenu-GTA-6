// SPDX-License-Identifier: GPL-3.0-or-later
// Port of Leonida by AlexZero / goodfeelings (see CREDITS.md).
// Task 9b: the XML Community pages (reference/leonida-v0.6/XML_COMMUNITY.md) over a temp data folder, a fake
// queue and fake feature actions: listing, entries per kind, saving only on a press, the old .cfg files.
#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <tuple>
#include <vector>

#include "features.h"
#include "game_mods.h"
#include "model.h"
#include "player_model.h"
#include "registry.h"
#include "spooner.h"
#include "teleport.h"
#include "xml_community.h"
#include "xml_store.h"

using namespace leonida;
using namespace leonida::features;
namespace fs = std::filesystem;
using xml::Kind;

namespace {

std::string ReadAll(const fs::path& p) {
  std::ifstream f(p, std::ios::binary);
  std::ostringstream ss;
  ss << f.rdbuf();
  return ss.str();
}

void WriteAll(const fs::path& p, std::string_view s) {
  fs::create_directories(p.parent_path());
  std::ofstream f(p, std::ios::binary | std::ios::trunc);
  f.write(s.data(), std::streamsize(s.size()));
}

fs::path FreshDir(const char* name) {
  static int n = 0;
  const auto tick = std::chrono::steady_clock::now().time_since_epoch().count();
  const auto dir = fs::temp_directory_path() / (std::string(name) + "-" + std::to_string(tick) + "-" + std::to_string(++n));
  fs::create_directories(dir);
  return dir;
}

fs::path Sample(const char* file) { return fs::path(LEONIDA_TEST_DATA) / "xml" / file; }

constexpr uint64_t kMandy = 0x95460bfdb3907738ull;
constexpr uint64_t kVicki = 0x63073d1ee4a0783aull;

std::string Hex16(uint64_t v) {
  char b[24];
  std::snprintf(b, sizeof b, "0x%016llX", static_cast<unsigned long long>(v));
  return b;
}

std::vector<fs::path> FilesUnder(const fs::path& dir) {
  std::vector<fs::path> out;
  for (const auto& e : fs::recursive_directory_iterator(dir))
    if (!e.is_directory()) out.push_back(e.path());
  return out;
}

struct Rig {
  fs::path dir;
  std::vector<std::function<void()>> jobs;
  FeatureRegistry reg{[this](std::function<void()> j) { jobs.push_back(std::move(j)); }};
  std::vector<std::string> log;
  std::vector<xml::Location> teleported;
  std::optional<xml::Location> here = xml::Location{"", "", 1.2, -2.4, 3.0, 90.0};
  std::vector<std::tuple<uint64_t, std::string, uint32_t>> worn;
  std::vector<std::pair<uint64_t, std::string>> played;
  std::map<int, OutfitRecord> slots;
  std::string presets_text, garage_text;
  bool models = true;
  size_t read_budget = 0;  // 0: XmlFiles' own
  Menu menu;
  std::unique_ptr<XmlCommunity> xc;

  explicit Rig(const char* name = "xml-pages") : dir(FreshDir(name)) {}

  void Make() {
    menu = BuildMenu(reg);
    XmlActions a;
    a.teleport = [this](const xml::Location& l) { teleported.push_back(l); };
    a.position = [this] { return here; };
    a.wear = [this](uint64_t m, std::string n, uint32_t o) { worn.emplace_back(m, std::move(n), o); };
    a.play_as = [this](uint64_t m, std::string n) { played.emplace_back(m, std::move(n)); };
    a.outfit_slot = [this](int s) -> std::optional<OutfitRecord> {
      const auto it = slots.find(s);
      if (it == slots.end()) return std::nullopt;
      return it->second;
    };
    a.presets_file_text = [this](std::string t) { presets_text = std::move(t); };
    a.garage_file_text = [this](std::string t) { garage_text = std::move(t); };
    a.models = models;
    xml::XmlFiles files(dir);
    if (read_budget) files.set_read_budget(read_budget);
    xc = std::make_unique<XmlCommunity>(reg, menu, std::move(files), std::move(a),
                                        [this](std::string_view s) { log.emplace_back(s); });
    menu.SetOnChange([this](const Change& c) {
      if (!xc->OnChange(c)) reg.OnChange(c);
    });
  }
  void MakeXmlOnly() {
    AddXmlCommunityMenu(reg);
    Make();
    xc->Start();
  }
  fs::path Folder(Kind k) const { return xml::XmlFiles(dir).Folder(k); }

  // Back to the root, then into each page by its row's label; one Tick (the page has opened).
  void Open(std::vector<std::string> path) {
    while (menu.Back()) {
    }
    xc->Tick();
    for (const std::string& label : path) ASSERT_TRUE(Enter(label)) << label;
    xc->Tick();
  }
  bool Enter(const std::string& label) {
    const Page& p = menu.Current();
    for (size_t i = 0; i < p.items.size(); ++i)
      if (p.items[i].label == label && p.items[i].kind == ItemKind::Submenu) {
        menu.Move(int(i) - int(menu.Cursor()));
        menu.Activate();
        return true;
      }
    return false;
  }
  // Presses the row with this label on the current page (nothing if it is disabled).
  void Press(const std::string& label) {
    const Page& p = menu.Current();
    for (size_t i = 0; i < p.items.size(); ++i)
      if (p.items[i].label == label) {
        menu.Move(int(i) - int(menu.Cursor()));
        menu.Activate();
        return;
      }
    ADD_FAILURE() << "no row " << label;
  }
  void RunJobs() {
    auto now = std::move(jobs);
    jobs.clear();
    for (auto& j : now) j();
  }
  std::vector<std::string> Labels() const {
    std::vector<std::string> out;
    for (const Item& it : menu.Current().items) out.push_back(it.label);
    return out;
  }
  const Item& Row(const std::string& label) const {
    for (const Item& it : menu.Current().items)
      if (it.label == label) return it;
    ADD_FAILURE() << "no row " << label;
    static Item none;
    return none;
  }
  std::string Value(const std::string& label) const {
    const Item& it = Row(label);
    return it.text ? it.text() : "";
  }
  bool LogHas(std::string_view part) const {
    for (const std::string& l : log)
      if (l.find(part) != std::string::npos) return true;
    return false;
  }
};

std::string Na(std::string s) { return s + std::string(kUnavailableSuffix); }

}  // namespace

// ======================= the pages =======================

TEST(XmlPages, TheSixXmlCommunityRowsOpenPagesBuiltAtRunTime) {
  Rig r;
  r.MakeXmlOnly();
  std::vector<std::string> rows;
  for (const Item& it : r.menu.GetPage(0).items)
    if (it.label == "XML Community Menu") {
      for (const Item& sub : r.menu.GetPage(it.target).items) {
        rows.push_back(sub.label);
        EXPECT_EQ(sub.kind, ItemKind::Submenu) << sub.label;
        EXPECT_FALSE(sub.disabled) << sub.label;
      }
    }
  EXPECT_EQ(rows, (std::vector<std::string>{"Teleport Menu", "Outfits", "Garage", "Model favorites", "Spooner maps",
                                            "Spooner vehicles"}));
  r.Open({"XML Community Menu", "Teleport Menu"});
  EXPECT_EQ(r.menu.CurrentPage(), r.xc->PageOf(Kind::Teleports));
  EXPECT_EQ(r.Labels(), (std::vector<std::string>{"Save current position", "Reload folder"}));
  EXPECT_EQ(r.Value("Reload folder"), "files: 0");
  r.Open({"XML Community Menu", "Outfits"});
  EXPECT_EQ(r.Labels(), (std::vector<std::string>{Na("Save current outfit"), "Export the 20 preset slots",
                                                  "Reload folder"}));
  r.Open({"XML Community Menu", "Garage"});
  EXPECT_EQ(r.Labels(), (std::vector<std::string>{Na("Save current car"), Na("Export the 10 slots"), "Reload folder"}));
  r.Open({"XML Community Menu", "Model favorites"});
  EXPECT_EQ(r.Labels(), (std::vector<std::string>{Na("Save my favorites as a list"), "Reload folder"}));
  r.Open({"XML Community Menu", "Spooner maps"});
  EXPECT_EQ(r.Labels(), (std::vector<std::string>{Na("Save all spawned as a map"), "Reload folder"}));
  r.Open({"XML Community Menu", "Spooner vehicles"});
  EXPECT_EQ(r.Labels(), (std::vector<std::string>{Na("Save my car + attachments"), "Reload folder"}));
  EXPECT_TRUE(r.jobs.empty());
}

TEST(XmlPages, TheOtherMenusEntriesOpenTheSamePages) {
  Rig r;
  AddTeleportMenu(r.reg);
  AddPlayerModelMenu(r.reg);
  AddObjectSpoonerMenu(r.reg);
  AddXmlCommunityMenu(r.reg);
  r.Make();
  const struct {
    const char* label;
    const char* page;
    Kind kind;
  } kEntries[] = {{"Saved locations", "Teleport Menu", Kind::Teleports},
                  {"Model favorites (XML)", "Player Model Menu", Kind::Favorites},
                  {"Saved outfits (XML)", "Outfit presets", Kind::Outfits},
                  {"Saved maps (XML)", "Object Spooner Menu", Kind::SpoonerMaps},
                  {"Saved vehicles (XML)", "Object Spooner Menu", Kind::SpoonerVehicles}};
  for (const auto& e : kEntries) {
    const int id = r.reg.Find(e.label, e.page);
    ASSERT_NE(id, 0) << e.label;
    bool found = false;
    for (size_t p = 0; p < r.menu.PageCount(); ++p)
      for (const Item& it : r.menu.GetPage(int(p)).items)
        if (it.id == id) {
          found = true;
          EXPECT_EQ(it.kind, ItemKind::Submenu) << e.label;
          EXPECT_EQ(it.label, e.label);  // no "not available" suffix any more
          EXPECT_FALSE(it.disabled) << e.label;
          EXPECT_EQ(it.target, r.xc->PageOf(e.kind)) << e.label;
        }
    EXPECT_TRUE(found) << e.label;
  }
}

TEST(XmlPages, APageListsItsFilesInFileNameOrderWithNameAndAuthorFromInside) {
  Rig r;
  r.MakeXmlOnly();
  fs::copy_file(Sample("teleports/Test spot_by_Tester.xml"), r.Folder(Kind::Teleports) / "Test spot_by_Tester.xml");
  WriteAll(r.Folder(Kind::Teleports) / "A first_by_X.xml",
           "<Teleports><Location name=\"Zebra\" author=\"Ann\" x=\"1\" y=\"2\" z=\"3\"/></Teleports>");
  WriteAll(r.Folder(Kind::Teleports) / "Z last.xml", "<Teleports><Location x=\"1\" y=\"2\" z=\"3\"/></Teleports>");
  WriteAll(r.Folder(Kind::Teleports) / ".hidden.xml", "<Teleports><Location x=\"1\" y=\"2\" z=\"3\"/></Teleports>");
  r.Open({"XML Community Menu", "Teleport Menu"});
  EXPECT_EQ(r.Labels(), (std::vector<std::string>{"Save current position", "Reload folder", "Zebra  by Ann",
                                                  "Test spot  by Tester", "Z last"}));
  EXPECT_EQ(r.Value("Reload folder"), "files: 3");
  EXPECT_TRUE(r.LogHas("xml: teleports: 3 file(s) listed"));
  // A file added later shows when the page opens again, or on Reload folder.
  WriteAll(r.Folder(Kind::Teleports) / "M_by_X.xml", "<Teleports><Location name=\"Mid\" x=\"1\" y=\"2\" z=\"3\"/></Teleports>");
  r.Press("Reload folder");
  EXPECT_EQ(r.Labels().size(), 6u);
  EXPECT_EQ(r.Labels()[3], "Mid");
  EXPECT_TRUE(r.jobs.empty());  // listing never reaches the script thread
}

TEST(XmlPages, BadFilesAreCountedAndTheFirstIsLoggedWithWhy) {
  Rig r;
  r.MakeXmlOnly();
  WriteAll(r.Folder(Kind::Favorites) / "a_bad.xml", "<Favorites>\n  <Model hash=\"0x1\"\n</Favorites>");
  WriteAll(r.Folder(Kind::Favorites) / "b_bad.xml", "<!DOCTYPE x><Favorites/>");
  WriteAll(r.Folder(Kind::Favorites) / "c_good.xml", "<Favorites name=\"Good\"><Model hash=\"1\"/></Favorites>");
  r.Open({"XML Community Menu", "Model favorites"});
  EXPECT_EQ(r.Value("Reload folder"), "files (bad ones: loader.log): 3");
  EXPECT_TRUE(r.LogHas("xml: favorites: 2 file(s) skipped, the first: a_bad.xml: line 3, column 1: a tag is not "
                       "understood"))
      << (r.log.empty() ? "" : r.log.back());
  EXPECT_EQ(r.Labels().back(), "Good");
}

TEST(XmlPages, OnlyTheFirst200FilesAreListedThenMoreFilesNotShown) {
  Rig r;
  r.MakeXmlOnly();
  for (int i = 0; i < 202; ++i) {
    char name[32];
    std::snprintf(name, sizeof name, "f%03d.xml", i);
    WriteAll(r.Folder(Kind::SpoonerMaps) / name, "<SpoonerPlacements/>");
  }
  r.Open({"XML Community Menu", "Spooner maps"});
  const auto labels = r.Labels();
  ASSERT_EQ(labels.size(), 2u + 200u + 1u);
  EXPECT_EQ(labels[2], Na("f000"));
  EXPECT_EQ(labels[201], Na("f199"));
  EXPECT_EQ(labels.back(), "More files not shown");
  EXPECT_EQ(r.Value("More files not shown"), "2");
  EXPECT_EQ(r.Row("More files not shown").kind, ItemKind::Info);
}

// Fix round 1 (I-3): opening a page again reads only new or changed files, and one opening reads at most the budget;
// the files left are counted on a row and read by the next opening or Reload folder.
TEST(XmlPages, APageReadsOnlyItsBudgetAndOpeningItAgainReadsNothingNew) {
  Rig r;
  r.read_budget = 700;
  r.MakeXmlOnly();
  const std::string text =
      "<Teleports><Location x=\"1\" y=\"2\" z=\"3\"/></Teleports>" + std::string(250, ' ');
  for (const char* n : {"a.xml", "b.xml", "c.xml", "d.xml", "e.xml"})
    WriteAll(r.Folder(Kind::Teleports) / n, text.substr(0, 300));
  r.Open({"XML Community Menu", "Teleport Menu"});
  auto labels = r.Labels();
  ASSERT_EQ(labels.size(), 2u + 3u + 1u);
  EXPECT_EQ(labels.back(), "Not read yet (Reload folder)");
  EXPECT_EQ(r.Value("Not read yet (Reload folder)"), "2");
  EXPECT_EQ(r.Row("Not read yet (Reload folder)").kind, ItemKind::Info);
  EXPECT_TRUE(r.LogHas("xml: teleports: 2 file(s) not read yet (over the 700-byte read budget)"));
  r.Press("Reload folder");
  labels = r.Labels();
  ASSERT_EQ(labels.size(), 2u + 5u);
  EXPECT_EQ(labels.back(), "e");
  r.log.clear();
  r.Open({"XML Community Menu", "Teleport Menu"});  // opened again: nothing changed, nothing read
  EXPECT_EQ(r.Labels().size(), 2u + 5u);
  EXPECT_TRUE(r.LogHas("xml: teleports: 5 file(s) listed (0 read)"));
}

// ======================= entries per kind =======================

TEST(XmlPages, ASavedLocationTeleportsThroughTheScriptThreadQueue) {
  Rig r;
  r.MakeXmlOnly();
  fs::copy_file(Sample("teleports/Test spot_by_Tester.xml"), r.Folder(Kind::Teleports) / "Test spot_by_Tester.xml");
  r.Open({"XML Community Menu", "Teleport Menu"});
  r.Press("Test spot  by Tester");
  ASSERT_EQ(r.jobs.size(), 1u);
  EXPECT_TRUE(r.teleported.empty());  // nothing runs on the overlay thread
  r.RunJobs();
  ASSERT_EQ(r.teleported.size(), 1u);
  EXPECT_DOUBLE_EQ(r.teleported[0].x, 123.45);
  EXPECT_DOUBLE_EQ(r.teleported[0].y, -678.90);
  EXPECT_DOUBLE_EQ(r.teleported[0].z, 12.0);
  EXPECT_DOUBLE_EQ(r.teleported[0].heading, 270.0);
}

TEST(XmlPages, AnOutfitWearsItsBaseOnAModelChangerModelAndOthersAreDisabledWithTheReason) {
  Rig r;
  r.MakeXmlOnly();
  auto outfit = [](const char* name, uint64_t model, const char* base, const char* items = "") {
    return std::string("<Outfit name=\"") + name + "\" author=\"A\" model=\"" + Hex16(model) + "\"" +
           (base ? std::string(" base=\"") + base + "\"" : std::string()) + ">" + items + "</Outfit>";
  };
  WriteAll(r.Folder(Kind::Outfits) / "1.xml", outfit("Mandy look", kMandy, "0x00C0FFEE", "<Item hash=\"0x5\"/>"));
  WriteAll(r.Folder(Kind::Outfits) / "2.xml", outfit("Stranger", 0x0123456789ABCDEFull, "0x1"));
  WriteAll(r.Folder(Kind::Outfits) / "3.xml", outfit("Items only", kVicki, nullptr, "<Item hash=\"0x5\"/>"));
  r.Open({"XML Community Menu", "Outfits"});
  const auto labels = r.Labels();
  ASSERT_EQ(labels.size(), 6u);
  EXPECT_EQ(labels[3], "Mandy look  by A");
  EXPECT_EQ(labels[4], "Stranger  by A (model not on the PC Model Changer)");
  EXPECT_EQ(labels[5], "Items only  by A (no base outfit: items alone are not put on on PC)");
  EXPECT_FALSE(r.Row(labels[3]).disabled);
  EXPECT_TRUE(r.Row(labels[4]).disabled);
  EXPECT_TRUE(r.Row(labels[5]).disabled);
  r.Press(labels[4]);
  r.Press(labels[5]);
  EXPECT_TRUE(r.jobs.empty());
  r.Press(labels[3]);
  ASSERT_EQ(r.jobs.size(), 1u);
  r.RunJobs();
  ASSERT_EQ(r.worn.size(), 1u);
  EXPECT_EQ(r.worn[0], std::make_tuple(kMandy, std::string("Mandy"), uint32_t(0x00C0FFEE)));
  EXPECT_TRUE(r.LogHas("1 item(s) not put on"));
}

TEST(XmlPages, WithoutTheModelChangerEveryOutfitAndModelIsDisabled) {
  Rig r;
  r.models = false;
  r.MakeXmlOnly();
  WriteAll(r.Folder(Kind::Outfits) / "1.xml",
           "<Outfit name=\"M\" model=\"" + Hex16(kMandy) + "\" base=\"0x1\"/>");
  r.Open({"XML Community Menu", "Outfits"});
  EXPECT_EQ(r.Labels().back(), Na("M"));
  EXPECT_TRUE(r.Row(Na("M")).disabled);
}

// Task 4: the PC Model Changer is Leonida's model list (leonida_tables/models.h), so any of its 1,664 models plays,
// under its Model Changer label.
TEST(XmlPages, AFavoritesListPlaysAnyModelOfLeonidasList) {
  Rig r;
  r.MakeXmlOnly();
  WriteAll(r.Folder(Kind::Favorites) / "Mix_by_A.xml",
           "<Favorites name=\"Mix\" author=\"A\"><Model hash=\"0x201823EAD37CAABA\"/>"
           "<Model hash=\"0x6B13B6B43F959856\"/></Favorites>");
  r.Open({"XML Community Menu", "Model favorites"});
  ASSERT_TRUE(r.Enter("Mix  by A"));
  EXPECT_EQ(r.Labels(), (std::vector<std::string>{"Yoga Sport (F)", "Lucia Caminos"}));
  r.Press("Yoga Sport (F)");
  ASSERT_EQ(r.jobs.size(), 1u);
  r.RunJobs();
  ASSERT_EQ(r.played.size(), 1u);
  EXPECT_EQ(r.played[0], std::make_pair(uint64_t{0x201823EAD37CAABAull}, std::string("Yoga Sport (F)")));
}

TEST(XmlPages, AFavoritesListOpensItsModelsAndOnlyPlayableOnesWork) {
  Rig r;
  r.MakeXmlOnly();
  WriteAll(r.Folder(Kind::Favorites) / "Gang_by_A.xml",
           "<Favorites name=\"Gang\" author=\"A\"><Model hash=\"" + Hex16(kVicki) +
               "\"/><Model hash=\"0x0123456789ABCDEF\"/></Favorites>");
  r.Open({"XML Community Menu", "Model favorites"});
  EXPECT_EQ(r.Labels().back(), "Gang  by A");
  EXPECT_EQ(r.Row("Gang  by A").kind, ItemKind::Submenu);
  ASSERT_TRUE(r.Enter("Gang  by A"));
  EXPECT_EQ(r.menu.Current().title, "Gang");
  EXPECT_EQ(r.Labels(), (std::vector<std::string>{"Vicki", "0x0123456789ABCDEF (not on the PC Model Changer)"}));
  r.Press("0x0123456789ABCDEF (not on the PC Model Changer)");
  EXPECT_TRUE(r.jobs.empty());
  r.Press("Vicki");
  ASSERT_EQ(r.jobs.size(), 1u);
  r.RunJobs();
  ASSERT_EQ(r.played.size(), 1u);
  EXPECT_EQ(r.played[0], std::make_pair(kVicki, std::string("Vicki")));
}

TEST(XmlPages, GarageCarsAndSpoonerFilesAreListedButDisabled) {
  Rig r;
  r.MakeXmlOnly();
  fs::copy_file(Sample("garage/Test car_by_Tester.xml"), r.Folder(Kind::Garage) / "Test car_by_Tester.xml");
  fs::copy_file(Sample("spooner/maps/Test map_by_Tester.xml"), r.Folder(Kind::SpoonerMaps) / "Test map_by_Tester.xml");
  fs::copy_file(Sample("spooner/vehicles/Test build_by_Tester.xml"),
                r.Folder(Kind::SpoonerVehicles) / "Test build_by_Tester.xml");
  for (const auto& [page, entry] : std::vector<std::pair<std::string, std::string>>{
           {"Garage", "Test car  by Tester"}, {"Spooner maps", "Test map  by Tester"},
           {"Spooner vehicles", "Test build  by Tester"}}) {
    r.Open({"XML Community Menu", page});
    EXPECT_EQ(r.Labels().back(), Na(entry)) << page;
    EXPECT_TRUE(r.Row(Na(entry)).disabled) << page;
    EXPECT_EQ(r.Value("Reload folder"), "files: 1") << page;
    r.Press(Na(entry));
  }
  EXPECT_TRUE(r.jobs.empty());
  EXPECT_TRUE(r.LogHas("xml: garage cars are listed, not spawned: not available on PC yet: garage files are not "
                       "wired to the vehicle spawn yet"));
  EXPECT_TRUE(r.LogHas("xml: Spooner vehicle builds are listed, not spawned: not available on PC yet: Spooner "
                       "vehicle builds are not wired to the vehicle spawn yet"));
  EXPECT_FALSE(r.LogHas("PIN / UNPIN"));  // Task 5 fix round 1: the script tasks are not what is missing
}

// ======================= saving =======================

TEST(XmlPages, NothingIsWrittenWithoutAPress) {
  Rig r;
  r.MakeXmlOnly();
  for (const char* page : {"Teleport Menu", "Outfits", "Garage", "Model favorites", "Spooner maps", "Spooner vehicles"}) {
    r.Open({"XML Community Menu", page});
    r.Press("Reload folder");
  }
  for (int i = 0; i < 5; ++i) r.xc->Tick();
  EXPECT_TRUE(FilesUnder(r.dir).empty());
  for (Kind k : xml::kKinds) EXPECT_TRUE(fs::is_directory(r.Folder(k)));  // "The loader creates the folders"
  EXPECT_TRUE(r.jobs.empty());
}

TEST(XmlPages, SaveCurrentPositionReadsThePositionOnTheScriptThreadThenWritesANewFile) {
  Rig r;
  WriteAll(r.dir / "config" / "teleport_author.txt", "Tester\n");
  r.MakeXmlOnly();
  r.Open({"XML Community Menu", "Teleport Menu"});
  r.Press("Save current position");
  ASSERT_EQ(r.jobs.size(), 1u);
  r.xc->Tick();
  EXPECT_TRUE(fs::is_empty(r.Folder(Kind::Teleports)));  // the position is not read yet
  r.RunJobs();
  EXPECT_TRUE(fs::is_empty(r.Folder(Kind::Teleports)));  // written on the overlay thread, at its next tick
  r.xc->Tick();
  const fs::path file = r.Folder(Kind::Teleports) / "Location 1 -2 3_by_Tester.xml";
  ASSERT_TRUE(fs::exists(file));
  xml::Location expect{"Location 1 -2 3", "Tester", 1.2, -2.4, 3.0, 90.0};
  EXPECT_EQ(ReadAll(file), xml::WriteLocation(expect));
  EXPECT_EQ(r.Labels().back(), "Location 1 -2 3  by Tester");
  EXPECT_EQ(r.Value("Reload folder"), "saved: Location 1 -2 3_by_Tester.xml");
  EXPECT_TRUE(r.LogHas("xml: saved"));
  // The very same thing again writes nothing.
  r.Press("Save current position");
  r.RunJobs();
  r.xc->Tick();
  EXPECT_EQ(FilesUnder(r.Folder(Kind::Teleports)).size(), 1u);
  EXPECT_EQ(r.Value("Reload folder"), "already saved: Location 1 -2 3_by_Tester.xml");
  // Another heading at the same spot: a new file, the old one untouched.
  r.here->heading = 180.0;
  r.Press("Save current position");
  r.RunJobs();
  r.xc->Tick();
  EXPECT_TRUE(fs::exists(r.Folder(Kind::Teleports) / "Location 1 -2 3_by_Tester (2).xml"));
  EXPECT_EQ(ReadAll(file), xml::WriteLocation(expect));
}

TEST(XmlPages, APositionOutsideTheMapOrNoPlayerSavesNothing) {
  Rig r;
  r.MakeXmlOnly();
  r.Open({"XML Community Menu", "Teleport Menu"});
  r.here->x = 50000;
  r.Press("Save current position");
  r.RunJobs();
  r.xc->Tick();
  EXPECT_EQ(r.Value("Reload folder"), "position outside the map: not saved");
  r.here.reset();
  r.Press("Save current position");
  r.RunJobs();
  r.xc->Tick();
  EXPECT_EQ(r.Value("Reload folder"), "no player: nothing saved");
  EXPECT_TRUE(FilesUnder(r.dir).empty());
}

TEST(XmlPages, WithoutTeleportAuthorTxtTheAuthorIsPlayer) {
  Rig r;
  r.MakeXmlOnly();
  r.Open({"XML Community Menu", "Teleport Menu"});
  r.Press("Save current position");
  r.RunJobs();
  r.xc->Tick();
  EXPECT_TRUE(fs::exists(r.Folder(Kind::Teleports) / "Location 1 -2 3_by_Player.xml"));
  EXPECT_FALSE(fs::exists(r.dir / "config" / "teleport_author.txt"));  // never written
}

TEST(XmlPages, ExportTheOutfitSlotsWritesEachUsedSlotOnceAndNeverOverwrites) {
  Rig r;
  WriteAll(r.dir / "config" / "teleport_author.txt", "Tester");
  r.slots[3] = OutfitRecord{kMandy, "Mandy", 0x00C0FFEE};
  r.slots[7] = OutfitRecord{kVicki, "Vicki", 0x12345678};
  r.MakeXmlOnly();
  // A file of that name with other content is already there: kept, the export goes to " (2)".
  WriteAll(r.Folder(Kind::Outfits) / "Outfit slot 7_by_Tester.xml", "<Outfit model=\"1\"/>");
  r.Open({"XML Community Menu", "Outfits"});
  r.Press("Export the 20 preset slots");
  EXPECT_TRUE(r.jobs.empty());  // slots are read on the overlay thread (thread-safe), no native
  const fs::path three = r.Folder(Kind::Outfits) / "Outfit slot 3_by_Tester.xml";
  ASSERT_TRUE(fs::exists(three));
  std::string why;
  const auto c = xml::ParseFile(Kind::Outfits, ReadAll(three), &why);
  ASSERT_TRUE(c) << why;
  const xml::Outfit& o = std::get<xml::Outfit>(*c);
  EXPECT_EQ(o.name, "Outfit slot 3");
  EXPECT_EQ(o.author, "Tester");
  EXPECT_EQ(o.model, kMandy);
  EXPECT_EQ(o.base, 0x00C0FFEEu);
  EXPECT_TRUE(o.items.empty());
  EXPECT_EQ(ReadAll(r.Folder(Kind::Outfits) / "Outfit slot 7_by_Tester.xml"), "<Outfit model=\"1\"/>");
  EXPECT_TRUE(fs::exists(r.Folder(Kind::Outfits) / "Outfit slot 7_by_Tester (2).xml"));
  EXPECT_EQ(r.Value("Reload folder"), "exported: 2 (already there: 0)");
  // "A second export adds nothing."
  r.Press("Export the 20 preset slots");
  EXPECT_EQ(FilesUnder(r.Folder(Kind::Outfits)).size(), 3u);
  EXPECT_EQ(r.Value("Reload folder"), "exported: 0 (already there: 2)");
  // The exported outfits are listed, and they wear on their model.
  const auto labels = r.Labels();
  EXPECT_NE(std::find(labels.begin(), labels.end(), "Outfit slot 3  by Tester"), labels.end());
}

TEST(XmlPages, ExportWithNoUsedSlotWritesNothing) {
  Rig r;
  r.MakeXmlOnly();
  r.Open({"XML Community Menu", "Outfits"});
  r.Press("Export the 20 preset slots");
  EXPECT_TRUE(FilesUnder(r.dir).empty());
  EXPECT_EQ(r.Value("Reload folder"), "no used preset slot to export");
}

// ======================= the old files =======================

TEST(XmlPages, OldCfgFilesAreReportedAndLeftAsTheyAre) {
  Rig r;
  WriteAll(r.dir / "config" / "outfits.cfg", "OUTFITS");
  WriteAll(r.dir / "garage.cfg", "GARAGE");
  WriteAll(r.dir / "config" / "theme.cfg", "THEME");
  WriteAll(r.dir / "config" / "layout.cfg", "LAYOUT");
  WriteAll(r.dir / "config" / "vipatch.cfg", "VIPATCH");
  WriteAll(r.Folder(Kind::Teleports) / "x.xml.tmp123", "half");
  r.MakeXmlOnly();
  EXPECT_EQ(r.presets_text, "outfits.cfg kept, not read on PC (slots in memory)");
  EXPECT_EQ(r.garage_text, "garage.cfg kept, not read on PC (slots in memory)");
  EXPECT_TRUE(r.LogHas("outfits.cfg found: not read on PC"));
  EXPECT_TRUE(r.LogHas("garage.cfg found: not read on PC"));
  EXPECT_TRUE(r.LogHas("theme.cfg found: not read on PC"));
  EXPECT_TRUE(r.LogHas("config.json's menu* keys"));
  EXPECT_TRUE(r.LogHas("layout.cfg found: not read on PC"));
  EXPECT_TRUE(r.LogHas("vipatch.cfg found: not read on PC"));
  EXPECT_TRUE(r.LogHas("a temp file left half-written by a crash"));
  EXPECT_EQ(ReadAll(r.dir / "config" / "outfits.cfg"), "OUTFITS");
  EXPECT_EQ(ReadAll(r.dir / "garage.cfg"), "GARAGE");
  EXPECT_EQ(ReadAll(r.dir / "config" / "theme.cfg"), "THEME");
  EXPECT_EQ(ReadAll(r.dir / "config" / "layout.cfg"), "LAYOUT");
  EXPECT_EQ(ReadAll(r.dir / "config" / "vipatch.cfg"), "VIPATCH");
}

TEST(XmlPages, WithoutOldCfgFilesTheSlotRowsSayInMemory) {
  Rig r;
  r.MakeXmlOnly();
  EXPECT_EQ(r.presets_text, "in memory (no outfits.cfg)");
  EXPECT_EQ(r.garage_text, "in memory (no garage.cfg)");
}

// ======================= the process menu =======================

TEST(XmlPages, InTheProcessMenuEveryEntryOpensItsPage) {
  FeatureRegistry& reg = Features();
  Menu menu = BuildMenu(reg);
  const fs::path dir = FreshDir("xml-process");
  XmlCommunity xc(reg, menu, xml::XmlFiles(dir), XmlActions{}, {});
  size_t pointed = 0;
  std::vector<std::string> still_off;
  for (size_t p = 0; p < menu.PageCount(); ++p)
    for (const Item& it : menu.GetPage(int(p)).items) {
      for (Kind k : xml::kKinds)
        if (it.kind == ItemKind::Submenu && it.target == xc.PageOf(k)) ++pointed;
      if (it.label.find("(XML)") != std::string::npos && it.disabled) still_off.push_back(it.label);
    }
  EXPECT_EQ(pointed, 11u);  // six XML Community rows + Saved locations + four "(XML)" rows
  EXPECT_TRUE(still_off.empty());
  EXPECT_TRUE(FilesUnder(dir).empty());  // building the pages reads and writes nothing
}
