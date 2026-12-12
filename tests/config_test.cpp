// SPDX-License-Identifier: GPL-3.0-or-later
// Task 9a: Leonida v0.6's config.json (reference/leonida-v0.6/CONFIG.md): the JSON reader / writer, the files
// (atomic write, old-location move, crash-guard marker) and the Settings rows (save, load, delete, load on start).
#include <gtest/gtest.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <limits>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "config.h"
#include "features.h"
#include "json.h"
#include "model.h"
#include "registry.h"
#include "rows.h"
#include "settings.h"

using namespace leonida;
using namespace leonida::features;
namespace fs = std::filesystem;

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

// A new, empty directory under %TEMP% for this run (unique: a virus scanner may still hold an old one).
fs::path FreshDir(const char* name) {
  static int n = 0;
  const auto tick = std::chrono::steady_clock::now().time_since_epoch().count();
  const auto dir = fs::temp_directory_path() / (std::string(name) + "-" + std::to_string(tick) + "-" + std::to_string(++n));
  fs::create_directories(dir);
  return dir;
}

// The sample as written (LF line ends; a checkout with autocrlf may have given it CRLF).
std::string Sample() {
  std::string s = ReadAll(fs::path(LEONIDA_TEST_DATA) / "config.json");
  std::string out;
  for (char c : s)
    if (c != '\r') out += c;
  return out;
}

}  // namespace

// ======================= JSON =======================

TEST(Json, TheSampleReadsInAndWritesBackByteForByte) {
  const std::string text = Sample();
  json::ParseError err;
  const auto obj = json::ParseObject(text, &err);
  ASSERT_TRUE(obj) << err.Text();
  EXPECT_EQ(obj->size(), 9u);
  ASSERT_TRUE(obj->Find("godMode"));
  EXPECT_EQ(obj->Find("godMode")->type, json::Type::Bool);
  EXPECT_TRUE(obj->Find("godMode")->boolean);
  EXPECT_EQ(obj->Find("viewCameraFOV")->number, 65);
  EXPECT_EQ(obj->Find("unknownFutureKey")->number, 7);
  // CONFIG.md: sorted by name, 2-space indent. The sample is written that way, so it comes back unchanged.
  EXPECT_EQ(json::Serialize(*obj), text);
}

TEST(Json, WritingSortsByNameAndKeepsUnknownValuesVerbatim) {
  const auto obj = json::ParseObject(R"({"z": [1, 2,  {"a": "b"}], "b": 1.50, "a": "x\u00e9\n", "n": null, "o": {}})");
  ASSERT_TRUE(obj);
  EXPECT_EQ(obj->Find("a")->string, "x\xC3\xA9\n");
  EXPECT_EQ(json::Serialize(*obj),
            "{\n  \"a\": \"x\\u00e9\\n\",\n  \"b\": 1.50,\n  \"n\": null,\n  \"o\": {},\n  \"z\": [1, 2,  {\"a\": \"b\"}]\n}\n");
}

TEST(Json, ValuesSetInCodeAreFormattedAndALaterDuplicateWins) {
  auto obj = json::ParseObject(R"({"k": 1, "k": 2, "s": "\"q\" \\ /"})");
  ASSERT_TRUE(obj);
  EXPECT_EQ(obj->size(), 2u);
  EXPECT_EQ(obj->Find("k")->number, 2);
  EXPECT_EQ(obj->Find("s")->string, "\"q\" \\ /");
  obj->Set("k", json::Value::Bool(false));
  obj->Set("f", json::Value::Number(0.25));
  obj->Set("i", json::Value::Number(60));
  obj->Set("t", json::Value::String("a\"b\\c\x01"));
  EXPECT_EQ(json::Serialize(*obj),
            "{\n  \"f\": 0.25,\n  \"i\": 60,\n  \"k\": false,\n  \"s\": \"\\\"q\\\" \\\\ /\",\n  \"t\": \"a\\\"b\\\\c\\u0001\"\n}\n");
  EXPECT_EQ(json::Serialize(json::Object{}), "{}\n");
}

TEST(Json, SurrogatePairsAndABomAreRead) {
  const auto obj = json::ParseObject("\xEF\xBB\xBF{\"e\": \"\\ud83d\\ude00\"}");
  ASSERT_TRUE(obj);
  EXPECT_EQ(obj->Find("e")->string, "\xF0\x9F\x98\x80");
}

TEST(Json, BadTextGivesTheLineAndColumn) {
  json::ParseError err;
  EXPECT_FALSE(json::ParseObject("{\n  \"a\": true,\n  \"b\": tru\n}", &err));
  EXPECT_EQ(err.line, 3u);
  EXPECT_EQ(err.column, 8u);
  EXPECT_NE(err.Text().find("line 3, column 8"), std::string::npos) << err.Text();
  for (const char* bad : {"", "[]", "{", "{\"a\": 1,}", "{\"a\" 1}", "{\"a\": 01}", "{\"a\": 1} x", "{\"a\": \"\x01\"}",
                          "{\"a\": [1, 2}", "{\"a\": \"\\x\"}", "{a: 1}", "{\"a\": -}", "{\"a\": 1.}", "{\"a\": .5}",
                          "{\"a\": \"\\ud83d\"}"}) {
    EXPECT_FALSE(json::ParseObject(bad)) << bad;
  }
  const std::string nul("{\"menuRows\": 10\0}", 17);
  EXPECT_FALSE(json::ParseObject(nul));
}

TEST(Json, NumbersFollowTheJsonGrammar) {
  const auto obj = json::ParseObject(R"({"a": -0.5e2, "b": 0, "c": 1E+3, "d": 123456789012})");
  ASSERT_TRUE(obj);
  EXPECT_EQ(obj->Find("a")->number, -50);
  EXPECT_EQ(obj->Find("c")->number, 1000);
  EXPECT_EQ(json::FormatNumber(123456789012.0), "123456789012");
  EXPECT_EQ(json::FormatNumber(-3), "-3");
  EXPECT_EQ(json::FormatNumber(1.5), "1.5");
}

// ======================= The files =======================

TEST(Config, ReadsTheSampleFromConfigFolder) {
  const fs::path dir = FreshDir("leonida-cfg");
  WriteAll(dir / "config" / "config.json", Sample());
  const ConfigFiles files(dir);
  EXPECT_EQ(files.config_json(), dir / "config" / "config.json");
  EXPECT_EQ(files.applying_marker(), dir / "config" / "config.applying");
  EXPECT_EQ(files.language_json(), dir / "lang" / "language.json");
  const ConfigRead r = files.Read();
  ASSERT_EQ(r.status, ConfigRead::Status::Ok) << r.error;
  EXPECT_EQ(r.object.size(), 9u);
  std::string err;
  ASSERT_TRUE(files.Write(r.object, &err)) << err;
  EXPECT_EQ(ReadAll(files.config_json()), Sample());
  // The write went through a temp file that is gone now.
  size_t n = 0;
  for (const auto& e : fs::directory_iterator(dir / "config")) n += e.is_regular_file();
  EXPECT_EQ(n, 1u);
}

TEST(Config, Config_BadFileKeepsDefaults) {
  const fs::path dir = FreshDir("leonida-cfg-bad");
  WriteAll(dir / "config" / "config.json", "{\n  \"godMode\": true,\n  oops\n}\n");
  const ConfigFiles files(dir);
  const ConfigRead r = files.Read();
  EXPECT_EQ(r.status, ConfigRead::Status::Invalid);
  EXPECT_NE(r.error.find("line 3, column 3"), std::string::npos) << r.error;
  EXPECT_EQ(r.object.size(), 0u);
  EXPECT_EQ(ConfigFiles(FreshDir("leonida-cfg-none")).Read().status, ConfigRead::Status::Missing);
}

TEST(Config, AFileAtTheOldPlaceMovesIntoConfigAndAClashIsKeptAsOld) {
  const fs::path dir = FreshDir("leonida-cfg-move");
  WriteAll(dir / "config.json", "{\"godMode\": true}");
  WriteAll(dir / "language.json", "{\"God mode\": \"Modo dios\"}");
  const ConfigFiles files(dir);
  const std::vector<std::string> lines = files.MigrateOldFiles();
  EXPECT_EQ(lines.size(), 2u);
  EXPECT_FALSE(fs::exists(dir / "config.json"));
  EXPECT_EQ(ReadAll(dir / "config" / "config.json"), "{\"godMode\": true}");
  EXPECT_EQ(ReadAll(dir / "lang" / "language.json"), "{\"God mode\": \"Modo dios\"}");
  // One put at the old place later, while config/config.json exists: kept next to it, nothing deleted.
  WriteAll(dir / "config.json", "{\"later\": 1}");
  files.MigrateOldFiles();
  EXPECT_EQ(ReadAll(dir / "config" / "config.json"), "{\"godMode\": true}");
  EXPECT_EQ(ReadAll(dir / "config" / "config.json.old"), "{\"later\": 1}");
  WriteAll(dir / "config.json", "{\"later\": 2}");
  files.MigrateOldFiles();
  EXPECT_EQ(ReadAll(dir / "config" / "config.json.old"), "{\"later\": 1}");
  EXPECT_EQ(ReadAll(dir / "config" / "config.json.old2"), "{\"later\": 2}");
  EXPECT_TRUE(files.MigrateOldFiles().empty());  // nothing left at the old place
}

TEST(Config, TheMarkerIsWrittenAndRemoved) {
  const ConfigFiles files(FreshDir("leonida-cfg-marker"));
  EXPECT_FALSE(files.MarkerExists());
  EXPECT_TRUE(files.WriteMarker());
  EXPECT_TRUE(files.MarkerExists());
  EXPECT_TRUE(files.RemoveMarker());
  EXPECT_FALSE(files.MarkerExists());
}

// ======================= The Settings rows =======================

namespace {

// A registry with a fake queue (jobs wait until Pump) and a few rows of each kind, plus the Settings rows.
struct Rig {
  std::vector<std::function<void()>> jobs;
  FeatureRegistry reg{[this](std::function<void()> j) { jobs.push_back(std::move(j)); }};
  std::vector<std::string> applied;  // "<key>=<value>[ file]" per apply, in order
  std::vector<std::string> logs;
  fs::path dir = FreshDir("leonida-settings");
  ConfigFiles files{dir};
  Menu menu;
  std::unique_ptr<SettingsController> ctl;
  int god = 0, fov = 0, run = 0, slow_self = 0, slow_fun = 0, stars = 0, off_row = 0, list = 0, plain = 0;

  RowSpec Track(RowSpec s) {
    const std::string key = s.config_key.empty() ? s.label : s.config_key;
    s.apply = [this, key](const RowValue& v) {
      std::string text = key + "=";
      if (v.on) text += "on";
      text += std::to_string(int(v.value)) + "/" + std::to_string(v.index);
      if (v.from_file) text += " file";
      applied.push_back(text);
    };
    return s;
  }

  Rig() {
    using namespace rows;
    god = reg.Add(Track(Row({"Self Menu"}, "God mode", ItemKind::Toggle, "godMode")));
    fov = reg.Add(Track(Slider({"Misc Menu", "View & Camera"}, "FOV (50 = game)", 30, 120, 5, 50, "viewCameraFOV")));
    run = reg.Add(Track(Slider({"Self Menu", "Movement"}, "Run speed", 1, 5, 1, 1, "movementRunSpeed")));
    list = reg.Add(Track(List({"Weapon Menu"}, "Bullet type", {"Normal", "Fire", "Ice"}, 0, "bulletsBulletType")));
    {
      RowSpec s = Track(List({"Self Menu", "Movement"}, "Slow motion", {"Off", "75%", "50%", "25%"}, 0, "slowMotionX"));
      s.shared = "slow";
      slow_self = reg.Add(s);
      s.path = {"Fun Menu"};
      s.config_key = "";  // one key for one variable: only the first row carries it
      slow_fun = reg.Add(s);
    }
    stars = reg.Add(Track(CrossAction(List({"Wanted Level Menu"}, "Set wanted stars", {"0", "1", "2"}, 0, "starsX"))));
    off_row = reg.Add(Off(Track(Row({"Self Menu"}, "Infinite breath", ItemKind::Toggle, "infiniteBreath")), "no native"));
    plain = reg.Add(Track(Row({"Self Menu"}, "Ragdoll", ItemKind::Toggle)));  // no key: never saved
    AddSettingsMenu(reg);
    menu = BuildMenu(reg);
    menu.SetOnChange([this](const Change& c) {
      if (!ctl->OnChange(c)) reg.OnChange(c);
    });
    ctl = std::make_unique<SettingsController>(reg, menu, files, [this](std::string_view s) { logs.emplace_back(s); });
  }
  void Pump() {
    auto run_jobs = std::move(jobs);
    jobs.clear();
    for (auto& j : run_jobs) j();
  }
  const Item& ItemOf(int id) const {
    const auto at = menu.Locate(id);
    EXPECT_TRUE(at.has_value()) << id;
    return menu.GetPage(at->first).items[at->second];
  }
  // Presses a row as the user would: walks to it and activates / adjusts it.
  void Press(std::string_view label, int dir = 0) {
    const int id = reg.Find(label);
    ASSERT_NE(id, 0) << label;
    const auto at = menu.Locate(id);
    ASSERT_TRUE(at);
    // The menu has no "go to page" API: drive the cursor through the root.
    while (menu.Back()) {
    }
    GoTo(at->first);
    while (menu.Cursor() != at->second) menu.Move(1);
    if (dir == 0) menu.Activate();
    else menu.Adjust(dir);
  }
  void GoTo(int page) {
    // Breadth-first over submenu rows from the current page (the root).
    std::vector<std::vector<size_t>> paths{{}};
    std::vector<int> pages{0};
    for (size_t i = 0; i < pages.size(); ++i) {
      if (pages[i] == page) {
        for (size_t row : paths[i]) {
          while (menu.Cursor() != row) menu.Move(1);
          menu.Activate();
        }
        return;
      }
      const Page& p = menu.GetPage(pages[i]);
      for (size_t r = 0; r < p.items.size(); ++r)
        if (p.items[r].kind == ItemKind::Submenu) {
          auto next = paths[i];
          next.push_back(r);
          paths.push_back(next);
          pages.push_back(p.items[r].target);
        }
    }
    FAIL() << "page " << page << " not reachable";
  }
  std::string Status() const { return SavedSettingsStatus(); }
  json::Object File() const {
    const auto obj = json::ParseObject(ReadAll(files.config_json()));
    EXPECT_TRUE(obj);
    return obj ? *obj : json::Object{};
  }
};

}  // namespace

TEST(SettingsMenu, TheCreditsPageNamesLeonidaWorldsmithTheNativeDBAndTheSpawnSources) {
  FeatureRegistry reg([](std::function<void()>) {});
  AddSettingsMenu(reg);
  // worldsmith's NOTICE.md (GPL-3.0 section 7(b)) asks for this exact visible credit in the in-game credits.
  const std::vector<std::pair<std::string, std::string>> want{{"Yoobe Menu", "GPL-3.0-or-later"},
                                                              {"Leonida v0.6", "AlexZero / goodfeelings"},
                                                              {"worldsmith", "worldsmith by worldsmithh"},
                                                              {"NativeDB", "ScriptHook VI, CC BY 4.0"},
                                                              {"vicehook", "MIT, Ethan Aldrich"},
                                                              {"Kerosene", "MIT, ACDevkit and the Kerosene contributors"},
                                                              {"gta6master", "MIT, gta6master contributors"}};
  for (const auto& [label, text] : want) {
    const RowSpec& row = reg.row(reg.Find(label));
    EXPECT_EQ(row.path, (std::vector<std::string>{"Settings Menu", "Credits"})) << label;
    EXPECT_EQ(row.kind, ItemKind::Info) << label;
    EXPECT_TRUE(row.config_key.empty()) << label;
    ASSERT_TRUE(row.info) << label;
    EXPECT_EQ(row.info(), text) << label;
  }
}

TEST(SettingsMenu, RowsAreCONFIGmdsSettingsRows) {
  FeatureRegistry reg([](std::function<void()>) {});
  AddSettingsMenu(reg);
  Menu m = BuildMenu(reg);
  const Page& root = m.GetPage(0);
  const Item* settings = nullptr;
  for (const Item& it : root.items)
    if (it.label == "Settings Menu") settings = &it;
  ASSERT_TRUE(settings);
  std::vector<std::string> labels;
  for (const Item& it : m.GetPage(settings->target).items) labels.push_back(it.label);
  EXPECT_EQ(labels, (std::vector<std::string>{"Load on start", "Save settings", "Load saved settings",
                                              "Delete saved settings", "Saved settings", "Language", "Menu theme",
                                              "Theme effects", "Flashing effects", "Credits"}));
  // Port-only: the menu's look (Yoobe Menu), keys starting with "menu" like the theme keys.
  const RowSpec& theme = reg.row(reg.Find("Menu theme"));
  EXPECT_EQ(theme.kind, ItemKind::List);
  EXPECT_EQ(theme.options, (std::vector<std::string>{"Live", "Sunset", "Classic"}));
  EXPECT_EQ(theme.init.index, 0u);
  EXPECT_EQ(theme.config_key, "menuTheme");
  const RowSpec& fx = reg.row(reg.Find("Theme effects"));
  EXPECT_EQ(fx.options, (std::vector<std::string>{"Full", "Subtle", "Off"}));
  EXPECT_EQ(fx.config_key, "menuThemeEffects");
  const RowSpec& flash = reg.row(reg.Find("Flashing effects"));
  EXPECT_EQ(flash.kind, ItemKind::Toggle);
  EXPECT_FALSE(flash.init.on);  // off by default
  EXPECT_EQ(flash.config_key, "menuFlashingEffects");
  const RowSpec& los = reg.row(reg.Find("Load on start"));
  EXPECT_EQ(los.kind, ItemKind::Toggle);
  EXPECT_EQ(los.config_key, "loadOnStart");
  EXPECT_FALSE(los.init.on);  // CONFIG.md: off by default
  EXPECT_EQ(reg.row(reg.Find("Saved settings")).kind, ItemKind::Info);
  EXPECT_TRUE(reg.row(reg.Find("Saved settings")).info);
  EXPECT_EQ(reg.row(reg.Find("Language")).kind, ItemKind::Info);
  for (size_t id = 1; id <= reg.size(); ++id) EXPECT_TRUE(reg.row(int(id)).available()) << reg.row(int(id)).label;
}

TEST(SettingsMenu, TheMenuLookRowsAreReadAtStartSavedAndKeptByDelete) {
  Rig r;
  EXPECT_EQ(r.ctl->Look().mode, ThemeMode::Live);  // the defaults: Live, Full, no flashing
  EXPECT_EQ(r.ctl->Look().effects, EffectsLevel::Full);
  EXPECT_FALSE(r.ctl->Look().flashing);
  // Read at every start, Load on start off or not (as the theme keys are); nothing is applied.
  WriteAll(r.files.config_json(),
           R"({"loadOnStart": false, "menuTheme": 2, "menuThemeEffects": 1, "menuFlashingEffects": true})");
  r.ctl->Start(r.files.Read(), 0);
  EXPECT_EQ(r.ctl->Look().mode, ThemeMode::Classic);
  EXPECT_EQ(r.ctl->Look().effects, EffectsLevel::Subtle);
  EXPECT_TRUE(r.ctl->Look().flashing);
  // A press changes the look and goes nowhere else (no script-thread job).
  r.Press("Menu theme", -1);
  r.Press("Theme effects", 1);
  r.Press("Flashing effects");
  EXPECT_TRUE(r.jobs.empty());
  EXPECT_EQ(r.ctl->Look().mode, ThemeMode::Sunset);
  EXPECT_EQ(r.ctl->Look().effects, EffectsLevel::Off);
  EXPECT_FALSE(r.ctl->Look().flashing);
  EXPECT_NE(r.Status().find("Save settings keeps it"), std::string::npos) << r.Status();
  // Save settings writes them.
  r.Press("Save settings");
  json::Object f = r.File();
  EXPECT_EQ(f.Find("menuTheme")->number, 1);
  EXPECT_EQ(f.Find("menuThemeEffects")->number, 2);
  EXPECT_FALSE(f.Find("menuFlashingEffects")->boolean);
  // Load saved settings sets them as the file says (bounded), and sends nothing to the script thread for them.
  WriteAll(r.files.config_json(), R"({"menuTheme": 9, "menuThemeEffects": 0, "menuFlashingEffects": true})");
  r.Press("Load saved settings");
  r.Pump();
  EXPECT_TRUE(r.applied.empty());
  EXPECT_EQ(r.ctl->Look().mode, ThemeMode::Classic);
  EXPECT_EQ(r.ctl->Look().effects, EffectsLevel::Full);
  EXPECT_TRUE(r.ctl->Look().flashing);
  // Delete saved settings keeps them in the file, as it keeps the theme keys.
  WriteAll(r.files.config_json(), R"({"godMode": true, "menuTheme": 1, "menuFlashingEffects": true})");
  r.Press("Delete saved settings");
  f = r.File();
  EXPECT_FALSE(f.Find("godMode"));
  EXPECT_EQ(f.Find("menuTheme")->number, 1);
  EXPECT_TRUE(f.Find("menuFlashingEffects")->boolean);
}

TEST(SettingsMenu, ABadMenuLookValueKeepsTheDefault) {
  Rig r;
  WriteAll(r.files.config_json(), R"({"menuTheme": "Classic", "menuThemeEffects": -3, "menuFlashingEffects": 1})");
  r.ctl->Start(r.files.Read(), 0);
  EXPECT_EQ(r.ctl->Look().mode, ThemeMode::Live);
  EXPECT_EQ(r.ctl->Look().effects, EffectsLevel::Full);  // -3 is bounded to the first option
  EXPECT_FALSE(r.ctl->Look().flashing);
}

TEST(SettingsMenu, NothingIsReadAppliedOrWrittenByItself) {
  Rig r;
  WriteAll(r.files.config_json(), Sample());
  r.ctl->Start(r.files.Read(), 0);  // loadOnStart is false in the sample
  for (uint64_t t = 0; t <= 120000; t += 50) r.ctl->Tick(t);
  r.Pump();
  EXPECT_TRUE(r.applied.empty());
  EXPECT_FALSE(r.files.MarkerExists());
  EXPECT_EQ(ReadAll(r.files.config_json()), Sample());
  EXPECT_FALSE(r.ItemOf(r.god).on);
}

TEST(SettingsMenu, SaveWritesEveryKeyedRowAndKeepsUnknownKeys) {
  Rig r;
  WriteAll(r.files.config_json(), Sample());
  r.ctl->Start(r.files.Read(), 0);
  r.Press("God mode");  // on
  r.Pump();
  r.applied.clear();
  r.Press("Save settings");
  r.Pump();
  EXPECT_TRUE(r.applied.empty());  // the Settings rows run nothing on the script thread
  const json::Object f = r.File();
  EXPECT_TRUE(f.Find("godMode")->boolean);
  EXPECT_EQ(f.Find("viewCameraFOV")->number, 50);  // the row's value now (the file had 65: not loaded)
  EXPECT_EQ(f.Find("movementRunSpeed")->number, 1);
  EXPECT_EQ(f.Find("bulletsBulletType")->number, 0);
  EXPECT_EQ(f.Find("slowMotionX")->number, 0);
  EXPECT_FALSE(f.Find("loadOnStart")->boolean);
  EXPECT_EQ(f.Find("unknownFutureKey")->number, 7);   // a key the menu does not know stays
  EXPECT_EQ(f.Find("timeFreezeTime")->type, json::Type::Bool);  // a row not built on PC: kept as it was
  EXPECT_TRUE(f.Find("timeFreezeTime")->boolean);
  EXPECT_EQ(f.Find("healthBodySweat")->number, 30);
  EXPECT_FALSE(f.Find("starsX"));    // a list whose Cross runs an action is never saved
  EXPECT_FALSE(f.Find("Ragdoll"));
  // Unavailable on PC, but CONFIG.md names its key: its current (starting) value is saved.
  ASSERT_TRUE(f.Find("infiniteBreath"));
  EXPECT_FALSE(f.Find("infiniteBreath")->boolean);
  EXPECT_NE(r.Status().find("Saved"), std::string::npos) << r.Status();
  // Sorted by name, 2-space indent.
  const std::string text = ReadAll(r.files.config_json());
  EXPECT_EQ(text, json::Serialize(f));
}

TEST(SettingsMenu, AnUnavailableRowKeepsTheValueTheFileHas) {
  Rig r;
  WriteAll(r.files.config_json(), R"({"infiniteBreath": true})");
  r.Press("Save settings");
  EXPECT_TRUE(r.File().Find("infiniteBreath")->boolean);
}

TEST(SettingsMenu, SaveOnAnInvalidFileLeavesItAlone) {
  Rig r;
  WriteAll(r.files.config_json(), "{ bad");
  r.Press("Save settings");
  EXPECT_EQ(ReadAll(r.files.config_json()), "{ bad");
  EXPECT_NE(r.Status().find("not valid JSON"), std::string::npos) << r.Status();
  ASSERT_FALSE(r.logs.empty());
  EXPECT_NE(r.logs.back().find("line 1, column 3"), std::string::npos) << r.logs.back();
}

TEST(SettingsMenu, LoadSetsRowsAsAPressWouldTwiceAQuarterSecondApart) {
  Rig r;
  WriteAll(r.files.config_json(),
           R"({"godMode": true, "viewCameraFOV": 999, "movementRunSpeed": -4, "bulletsBulletType": 7,
               "unknownFutureKey": 1})");
  r.ctl->Start(r.files.Read(), 0);
  r.Press("Load saved settings");
  EXPECT_TRUE(r.ItemOf(r.god).on);
  EXPECT_EQ(r.ItemOf(r.fov).value, 120);  // clamped to the row's range
  EXPECT_EQ(r.ItemOf(r.run).value, 1);
  EXPECT_EQ(r.ItemOf(r.list).index, 2u);  // a list is bounded to its options
  r.Pump();  // natives only on the script thread, through the queue
  EXPECT_EQ(r.applied, (std::vector<std::string>{"godMode=on0/0 file", "viewCameraFOV=120/0 file",
                                                 "movementRunSpeed=1/0 file", "bulletsBulletType=0/2 file"}));
  r.applied.clear();
  r.ctl->Tick(249);
  r.Pump();
  EXPECT_TRUE(r.applied.empty());
  r.ctl->Tick(250);
  r.Pump();
  EXPECT_EQ(r.applied.size(), 4u);  // the second pass
  r.applied.clear();
  r.ctl->Tick(10000);
  r.Pump();
  EXPECT_TRUE(r.applied.empty());  // twice only
  EXPECT_NE(r.Status().find("Loaded 4"), std::string::npos) << r.Status();
}

TEST(SettingsMenu, RowsTheFileDoesNotNameKeepTheirValue) {
  Rig r;
  r.Press("Bullet type", 1);
  r.Press("God mode");
  r.Pump();
  r.applied.clear();
  WriteAll(r.files.config_json(), R"({"viewCameraFOV": 65})");
  r.Press("Load saved settings");
  r.Pump();
  EXPECT_TRUE(r.ItemOf(r.god).on);
  EXPECT_EQ(r.ItemOf(r.list).index, 1u);
  EXPECT_EQ(r.ItemOf(r.fov).value, 65);
  EXPECT_EQ(r.applied, std::vector<std::string>{"viewCameraFOV=65/0 file"});
}

TEST(SettingsMenu, AValueOfTheWrongTypeIsSkippedAndLogged) {
  Rig r;
  WriteAll(r.files.config_json(), R"({"godMode": 1, "viewCameraFOV": "60", "bulletsBulletType": true})");
  r.Press("Load saved settings");
  r.Pump();
  EXPECT_TRUE(r.applied.empty());
  EXPECT_FALSE(r.ItemOf(r.god).on);
  EXPECT_EQ(r.ItemOf(r.fov).value, 50);
  size_t noted = 0;
  for (const std::string& l : r.logs) noted += l.find("kept the row's value") != std::string::npos;
  EXPECT_EQ(noted, 3u);
}

TEST(SettingsMenu, DisabledRowsTakeTheValueButNeverFire) {
  Rig r;
  WriteAll(r.files.config_json(), R"({"infiniteBreath": true})");
  r.Press("Load saved settings");
  r.ctl->Tick(300);
  r.Pump();
  EXPECT_TRUE(r.ItemOf(r.off_row).on);
  EXPECT_TRUE(r.applied.empty());
  EXPECT_TRUE(r.jobs.empty());
}

TEST(SettingsMenu, ACrossActionListNeverRunsFromTheFile) {
  Rig r;
  WriteAll(r.files.config_json(), R"({"starsX": 2})");
  r.Press("Load saved settings");
  r.ctl->Tick(300);
  r.Pump();
  EXPECT_TRUE(r.applied.empty());
  EXPECT_EQ(r.ItemOf(r.stars).index, 0u);
  // Nor through the registry's file path directly.
  Change c;
  c.id = r.stars;
  c.kind = ItemKind::List;
  c.index = 2;
  r.reg.ApplyFromFile(c);
  EXPECT_TRUE(r.jobs.empty());
}

TEST(SettingsMenu, ASharedValueLoadsOnceIntoBothRows) {
  Rig r;
  WriteAll(r.files.config_json(), R"({"slowMotionX": 2})");
  r.Press("Load saved settings");
  EXPECT_EQ(r.ItemOf(r.slow_self).index, 2u);
  EXPECT_EQ(r.ItemOf(r.slow_fun).index, 2u);  // the linked item shows the same value
  r.Pump();
  EXPECT_EQ(r.applied, std::vector<std::string>{"slowMotionX=0/2 file"});  // one apply for one variable
  EXPECT_EQ(r.reg.Value(r.slow_fun).index, 2u);
  // Saved once, from either row.
  r.Press("Slow motion", 1);  // the Self row (registered first) to 3
  r.Pump();
  r.Press("Save settings");
  EXPECT_EQ(r.File().Find("slowMotionX")->number, 3);
}

TEST(SettingsMenu, LoadOnAnInvalidOrMissingFileChangesNothing) {
  Rig r;
  r.Press("Load saved settings");
  EXPECT_NE(r.Status().find("No saved settings"), std::string::npos) << r.Status();
  WriteAll(r.files.config_json(), "{\"godMode\": true,}");
  r.Press("Load saved settings");
  r.Pump();
  EXPECT_TRUE(r.applied.empty());
  EXPECT_FALSE(r.ItemOf(r.god).on);
  EXPECT_NE(r.Status().find("not valid JSON"), std::string::npos) << r.Status();
  EXPECT_EQ(ReadAll(r.files.config_json()), "{\"godMode\": true,}");  // not overwritten
}

TEST(SettingsMenu, DeleteWritesAnEmptyObjectAndSwitchesLoadOnStartOff) {
  Rig r;
  WriteAll(r.files.config_json(), Sample());
  r.Press("Load on start");
  EXPECT_TRUE(r.ItemOf(r.reg.Find("Load on start")).on);
  r.Press("Delete saved settings");
  EXPECT_EQ(ReadAll(r.files.config_json()), "{}\n");
  EXPECT_FALSE(r.ItemOf(r.reg.Find("Load on start")).on);
  EXPECT_NE(r.Status().find("Deleted"), std::string::npos) << r.Status();
}

TEST(SettingsMenu, LoadOnStartAppliesAboutTenSecondsAfterTheMenuStartsAndGuardsTheStart) {
  Rig r;
  WriteAll(r.files.config_json(), R"({"godMode": true, "loadOnStart": true})");
  r.ctl->Start(r.files.Read(), 1000);
  EXPECT_TRUE(r.ItemOf(r.reg.Find("Load on start")).on);  // the toggle shows the file's choice
  r.ctl->Tick(10999);
  r.Pump();
  EXPECT_TRUE(r.applied.empty());
  EXPECT_FALSE(r.files.MarkerExists());
  r.ctl->Tick(11000);
  EXPECT_TRUE(r.files.MarkerExists());  // written before the rows are set
  r.Pump();
  EXPECT_EQ(r.applied, std::vector<std::string>{"godMode=on0/0 file"});
  r.ctl->Tick(11250);
  r.Pump();
  EXPECT_EQ(r.applied.size(), 2u);
  r.ctl->Tick(70999);
  EXPECT_TRUE(r.files.MarkerExists());
  r.ctl->Tick(71000);  // 60 s of game running after the load
  EXPECT_FALSE(r.files.MarkerExists());
  r.ctl->Tick(200000);
  r.Pump();
  EXPECT_EQ(r.applied.size(), 2u);  // once at start
}

TEST(SettingsMenu, CrashGuardAtStartSkipsTheLoadAndSwitchesLoadOnStartOff) {
  Rig r;
  WriteAll(r.files.config_json(), R"({"godMode": true, "loadOnStart": true, "unknownFutureKey": 7})");
  ASSERT_TRUE(r.files.WriteMarker());  // the game closed right after the last load
  r.ctl->Start(r.files.Read(), 0);
  for (uint64_t t = 0; t <= 80000; t += 50) r.ctl->Tick(t);
  r.Pump();
  EXPECT_TRUE(r.applied.empty());
  const json::Object f = r.File();
  EXPECT_FALSE(f.Find("loadOnStart")->boolean);  // written
  EXPECT_TRUE(f.Find("godMode")->boolean);       // the rest kept
  EXPECT_EQ(f.Find("unknownFutureKey")->number, 7);
  EXPECT_FALSE(r.ItemOf(r.reg.Find("Load on start")).on);
  EXPECT_FALSE(r.files.MarkerExists());  // handled: the next start is normal
  EXPECT_EQ(r.Status(), "Saved settings not loaded: the game closed last time right after loading them");
  bool logged = false;
  for (const std::string& l : r.logs) logged |= l.find("config.applying") != std::string::npos;
  EXPECT_TRUE(logged);
}

TEST(SettingsMenu, LoadOnStartWaitsForItsToggleAndTheFileAtTheTime) {
  Rig r;
  WriteAll(r.files.config_json(), R"({"godMode": true, "loadOnStart": true})");
  r.ctl->Start(r.files.Read(), 0);
  r.Press("Delete saved settings");  // before the 10 s are up
  for (uint64_t t = 0; t <= 20000; t += 50) r.ctl->Tick(t);
  r.Pump();
  EXPECT_TRUE(r.applied.empty());
  EXPECT_FALSE(r.files.MarkerExists());
}

TEST(SettingsMenu, TheRunningClockCountsOnlyWhileTheScriptThreadTicks) {
  RunningClock c;
  EXPECT_EQ(c.Advance(1000, 5), 0u);
  EXPECT_EQ(c.Advance(1050, 6), 50u);
  EXPECT_EQ(c.Advance(5000, 6), 50u);    // no script tick: the game is not running (loading, hung)
  EXPECT_EQ(c.Advance(5050, 7), 1050u);  // the gap since the last tick counts as one step of at most ~1 s
  EXPECT_EQ(c.Advance(9050, 8), 2050u);
}

// Menu-look fix round 1: the overlay polls every 16 ms; a 30 fps game ticks on every second poll. No time is dropped.
TEST(SettingsMenu, TheRunningClockKeepsAllTheTimeWhenPolledFasterThanTheGameTicks) {
  RunningClock c;
  uint64_t ticks = 100;
  c.Advance(10000, ticks);
  for (int i = 1; i <= 100; ++i) {
    if (i % 2 == 0) ++ticks;
    c.Advance(10000 + uint64_t(i) * 16, ticks);
  }
  EXPECT_EQ(c.ms(), 1600u);  // all 100 polls x 16 ms
}

// Task 8f1 minor: a row applied from the file is flagged, so a row may stay quiet about it (Lock outfit's "needs a
// model" message).
TEST(SettingsMenu, AFileApplyIsFlaggedAndAPressIsNot) {
  Rig r;
  r.Press("God mode");
  r.Pump();
  EXPECT_EQ(r.applied, std::vector<std::string>{"godMode=on0/0"});
}

// The process registry: Save writes one key per keyed row (every row CONFIG.md names that the port has built), and
// the file reads back into the same rows.
TEST(SettingsMenu, TheProcessRegistrySavesEveryKeyedRow) {
  FeatureRegistry& reg = Features();
  Menu menu = BuildMenu(reg);
  const fs::path dir = FreshDir("leonida-settings-all");
  SettingsController ctl(reg, menu, ConfigFiles(dir), {});
  size_t keyed = 0, unavailable = 0;
  for (int id = 1; id <= int(reg.size()); ++id) {
    const RowSpec& r = reg.row(id);
    if (r.config_key.empty() || r.runs_on_cross) continue;
    ++keyed;
    unavailable += !r.available();
    EXPECT_TRUE(menu.Locate(id)) << r.config_key;
  }
  ctl.Save();
  const auto f = json::ParseObject(ReadAll(dir / "config" / "config.json"));
  ASSERT_TRUE(f);
  EXPECT_EQ(f->size(), keyed);
  ASSERT_TRUE(f->Find("loadOnStart"));
  EXPECT_FALSE(f->Find("loadOnStart")->boolean);
  EXPECT_GE(keyed, 170u);
  std::printf("[ keys     ] %zu keyed rows saved (%zu of them unavailable on PC)\n", keyed, unavailable);
}

// ======================= Fix round 1 =======================

// Important 1: Delete keeps the PC theme (menu* keys: CONFIG.md "Theme ... their own files") and backs the file up
// first, with MigrateOldFiles' naming.
TEST(SettingsMenu, DeleteKeepsTheThemeKeysAndBacksTheFileUp) {
  Rig r;
  const std::string before = R"({"godMode": true, "loadOnStart": true, "menuHeaderColour": "#c0392b", "menuRows": 10})";
  WriteAll(r.files.config_json(), before);
  r.Press("Delete saved settings");
  EXPECT_EQ(ReadAll(r.files.config_json()), "{\n  \"menuHeaderColour\": \"#c0392b\",\n  \"menuRows\": 10\n}\n");
  EXPECT_EQ(ReadAll(r.dir / "config" / "config.json.old"), before);
  EXPECT_FALSE(r.ItemOf(r.reg.Find("Load on start")).on);
  r.Press("Delete saved settings");  // a second delete keeps the first backup
  EXPECT_EQ(ReadAll(r.dir / "config" / "config.json.old"), before);
  EXPECT_TRUE(fs::exists(r.dir / "config" / "config.json.old2"));
  EXPECT_NE(r.Status().find("Deleted"), std::string::npos) << r.Status();
}

TEST(SettingsMenu, DeleteOnAnInvalidFileBacksItUpThenWritesAnEmptyObject) {
  Rig r;
  WriteAll(r.files.config_json(), "{\"godMode\": true,");
  r.Press("Delete saved settings");
  EXPECT_EQ(ReadAll(r.dir / "config" / "config.json.old"), "{\"godMode\": true,");
  EXPECT_EQ(ReadAll(r.files.config_json()), "{}\n");
  EXPECT_NE(r.Status().find("not valid JSON"), std::string::npos) << r.Status();
  EXPECT_NE(r.Status().find("config.json.old"), std::string::npos) << r.Status();
}

TEST(SettingsMenu, DeleteWithNoFileWritesAnEmptyObjectAndNoBackup) {
  Rig r;
  r.Press("Delete saved settings");
  EXPECT_EQ(ReadAll(r.files.config_json()), "{}\n");
  EXPECT_FALSE(fs::exists(r.dir / "config" / "config.json.old"));
}

TEST(Config, BackupCopiesTheFileToTheNextFreeOldName) {
  const fs::path dir = FreshDir("leonida-cfg-backup");
  const ConfigFiles files(dir);
  std::string err;
  EXPECT_FALSE(files.Backup(&err));  // nothing to back up
  WriteAll(files.config_json(), "a");
  const auto first = files.Backup(&err);
  ASSERT_TRUE(first) << err;
  EXPECT_EQ(*first, dir / "config" / "config.json.old");
  EXPECT_EQ(ReadAll(files.config_json()), "a");  // a copy: the file stays
  const auto second = files.Backup(&err);
  ASSERT_TRUE(second) << err;
  EXPECT_EQ(*second, dir / "config" / "config.json.old2");
}

namespace {
// Makes a file read-only (Windows: FILE_ATTRIBUTE_READONLY) for the scope.
struct ReadOnly {
  fs::path p;
  explicit ReadOnly(fs::path f) : p(std::move(f)) {
    fs::permissions(p, fs::perms::owner_write | fs::perms::group_write | fs::perms::others_write,
                    fs::perm_options::remove);
  }
  ~ReadOnly() {
    std::error_code ec;
    fs::permissions(p, fs::perms::owner_write, fs::perm_options::add, ec);
  }
};
}  // namespace

// Important 2: the guard fails closed. If loadOnStart = false cannot be written, the marker stays, so every start
// stays guarded until it can be.
TEST(SettingsMenu, CrashGuardKeepsTheMarkerWhenTheFileCannotBeWritten) {
  {
    Rig r;
    WriteAll(r.files.config_json(), R"({"godMode": true, "loadOnStart": true})");
    ASSERT_TRUE(r.files.WriteMarker());
    {
      ReadOnly lock(r.files.config_json());
      r.ctl->Start(r.files.Read(), 0);
      for (uint64_t t = 0; t <= 80000; t += 50) r.ctl->Tick(t);
      r.Pump();
      EXPECT_TRUE(r.applied.empty());
      EXPECT_TRUE(r.files.MarkerExists());  // kept: the next start is guarded again
      EXPECT_TRUE(r.File().Find("loadOnStart")->boolean);
      EXPECT_EQ(r.Status(), std::string(kGuardMessage));
      bool why = false;
      for (const std::string& l : r.logs) why |= l.find("config.applying kept") != std::string::npos;
      EXPECT_TRUE(why);
    }
    // Writable again: the next start writes false and only then removes the marker.
    Menu m = BuildMenu(r.reg);
    SettingsController again(r.reg, m, r.files, {});
    again.Start(r.files.Read(), 0);
    EXPECT_FALSE(r.File().Find("loadOnStart")->boolean);
    EXPECT_FALSE(r.files.MarkerExists());
  }
}

// Final review M3: a hot reload within 60 s of a load at start is a clean stop, not a crash. The overlay's clean
// shutdown calls Stop, which removes the marker this menu wrote, so the next core loads normally.
TEST(SettingsMenu, ACleanStopRemovesThePendingCrashGuardSoAReloadIsNotACrash) {
  Rig r;
  WriteAll(r.files.config_json(), R"({"godMode": true, "loadOnStart": true})");
  r.ctl->Start(r.files.Read(), 1000);
  r.ctl->Tick(11000);
  ASSERT_TRUE(r.files.MarkerExists());
  r.ctl->Tick(30000);  // reloaded 19 s after the load at start
  r.ctl->Stop();
  EXPECT_FALSE(r.files.MarkerExists());
  bool logged = false;
  for (const std::string& l : r.logs) logged |= l.find("config.applying removed") != std::string::npos;
  EXPECT_TRUE(logged);
  // The next core's menu: Load on start is still on and loads, not the crash guard.
  Menu m = BuildMenu(r.reg);
  SettingsController again(r.reg, m, r.files, {});
  again.Start(r.files.Read(), 0);
  EXPECT_TRUE(r.File().Find("loadOnStart")->boolean);
  EXPECT_NE(r.Status(), std::string(kGuardMessage));
  again.Tick(kLoadOnStartDelayMs);
  EXPECT_TRUE(r.files.MarkerExists());  // guarded again for its own load
}

TEST(SettingsMenu, ACleanStopLeavesAMarkerItDidNotWrite) {
  Rig r;
  ASSERT_TRUE(r.files.WriteMarker());  // e.g. a guard that could not be settled (the file unreadable)
  r.ctl->Stop();
  EXPECT_TRUE(r.files.MarkerExists());
  ASSERT_TRUE(r.files.RemoveMarker());
  // After the 60 s the marker is gone already: Stop does nothing more.
  WriteAll(r.files.config_json(), R"({"godMode": true, "loadOnStart": true})");
  r.ctl->Start(r.files.Read(), 0);
  r.ctl->Tick(kLoadOnStartDelayMs);
  r.ctl->Tick(kLoadOnStartDelayMs + kGuardClearMs);
  EXPECT_FALSE(r.files.MarkerExists());
  ASSERT_TRUE(r.files.WriteMarker());  // a later crash marker by someone else
  r.ctl->Stop();
  EXPECT_TRUE(r.files.MarkerExists());
}

TEST(SettingsMenu, CrashGuardWithAnInvalidOrMissingFileRemovesTheMarker) {
  Rig r;
  WriteAll(r.files.config_json(), "{ bad");
  ASSERT_TRUE(r.files.WriteMarker());
  r.ctl->Start(r.files.Read(), 0);
  EXPECT_FALSE(r.files.MarkerExists());  // nothing can load from it anyway
  EXPECT_EQ(ReadAll(r.files.config_json()), "{ bad");
}

TEST(SettingsMenu, NoLoadAtStartWhenTheMarkerCannotBeWritten) {
  Rig r;
  WriteAll(r.files.config_json(), R"({"godMode": true, "loadOnStart": true})");
  r.ctl->Start(r.files.Read(), 0);
  fs::create_directories(r.files.applying_marker());  // a directory where the marker goes: the write fails
  for (uint64_t t = 0; t <= 20000; t += 50) r.ctl->Tick(t);
  r.Pump();
  EXPECT_TRUE(r.applied.empty());
  EXPECT_FALSE(r.ItemOf(r.god).on);
  EXPECT_NE(r.Status().find("config.applying"), std::string::npos) << r.Status();
  fs::remove(r.files.applying_marker());
}

// M4: a temp file left by a crash mid-write is removed at start; nothing else is.
TEST(Config, StrayTempFilesAreRemoved) {
  const fs::path dir = FreshDir("leonida-cfg-temp");
  const ConfigFiles files(dir);
  WriteAll(files.config_json(), "{}");
  WriteAll(dir / "config" / "config.json.tmp123456", "half");
  WriteAll(dir / "config" / "config.json.old", "old");
  EXPECT_EQ(files.RemoveStrayTemps().size(), 1u);
  EXPECT_FALSE(fs::exists(dir / "config" / "config.json.tmp123456"));
  EXPECT_TRUE(fs::exists(files.config_json()));
  EXPECT_TRUE(fs::exists(dir / "config" / "config.json.old"));
}

// Task 9b fix round 1 (I-2): a data folder whose name is not valid UTF-16 (a lone surrogate) is shown with U+FFFD in
// the log lines; nothing throws.
TEST(Config, AFolderNameThatIsNotValidUtf16IsShownNotThrown) {
  const fs::path dir = FreshDir("leonida-cfg-surrogate") / (std::wstring(L"d") + wchar_t(0xD800));
  const ConfigFiles files(dir);
  WriteAll(dir / "config" / "config.json.tmp77", "half");
  ASSERT_TRUE(fs::exists(dir / "config" / "config.json.tmp77"));
  std::vector<std::string> lines;
  EXPECT_NO_THROW(lines = files.RemoveStrayTemps());
  ASSERT_EQ(lines.size(), 1u);
  EXPECT_NE(lines[0].find("d\xEF\xBF\xBD"), std::string::npos) << lines[0];
}

// M3: a number below the double range is a valid JSON number: read as 0 (noted), not a broken file.
TEST(Json, NumbersOutOfTheDoubleRangeAreReadNotRejected) {
  json::ParseInfo info;
  const auto obj = json::ParseObject(R"({"a": 1E-400, "b": -1e-999, "c": 2e400, "d": -1e999, "e": 1})", nullptr, &info);
  ASSERT_TRUE(obj);
  EXPECT_EQ(obj->Find("a")->number, 0);
  EXPECT_EQ(obj->Find("b")->number, 0);
  EXPECT_EQ(obj->Find("c")->number, std::numeric_limits<double>::max());
  EXPECT_EQ(obj->Find("d")->number, -std::numeric_limits<double>::max());
  EXPECT_EQ(info.out_of_range, 4u);
  EXPECT_EQ(json::Serialize(*obj).find("1E-400") != std::string::npos, true);  // written back verbatim
}

// M1: many keys parse in linear time (a 1 MB file of ~100k keys).
TEST(Json, AHundredThousandKeysParseQuickly) {
  std::string text = "{";
  for (int i = 0; i < 100000; ++i) text += (i ? ",\"k" : "\"k") + std::to_string(i) + "\":1";
  text += "}";
  const auto t0 = std::chrono::steady_clock::now();
  const auto obj = json::ParseObject(text);
  const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
  ASSERT_TRUE(obj);
  EXPECT_EQ(obj->size(), 100000u);
  EXPECT_LT(ms, 1500);
  auto copy = *obj;
  copy.Set("k5", json::Value::Number(2));  // a set after parsing still finds the key
  EXPECT_EQ(copy.size(), 100000u);
  EXPECT_EQ(copy.Find("k5")->number, 2);
  EXPECT_TRUE(copy.Erase("k5"));
  EXPECT_FALSE(copy.Find("k5"));
  EXPECT_EQ(copy.Find("k99999")->number, 1);
}

// Task 10a I-3: the no-replace writer behind XmlFiles::WriteNew. Unlike WriteFileAtomic (config.json's own atomic
// replace, unchanged), its final rename never replaces a file that is already there.
TEST(Config, WriteFileNewWritesANewFileAtomically) {
  const fs::path dir = FreshDir("cfg-new");
  bool taken = true;
  std::string error;
  ASSERT_TRUE(WriteFileNew(dir / "a" / "x.xml", "new", &error, &taken)) << error;
  EXPECT_FALSE(taken);
  EXPECT_EQ(ReadAll(dir / "a" / "x.xml"), "new");
  for (const auto& e : fs::directory_iterator(dir / "a")) EXPECT_EQ(e.path().filename(), "x.xml");  // no temp left
}

TEST(Config, WriteFileNewNeverReplacesAFileThatIsAlreadyThere) {
  const fs::path dir = FreshDir("cfg-new-taken");
  WriteAll(dir / "x.xml", "the user's file");
  bool taken = false;
  std::string error;
  EXPECT_FALSE(WriteFileNew(dir / "x.xml", "mine", &error, &taken));
  EXPECT_TRUE(taken);
  EXPECT_EQ(ReadAll(dir / "x.xml"), "the user's file");
  for (const auto& e : fs::directory_iterator(dir)) EXPECT_EQ(e.path().filename(), "x.xml");  // temp removed
}

// Drift mode's Preset and sliders (RowSpec::sets, settings.h Follow): a press of a row sets the rows that follow it,
// in the menu and through the registry; a change made that way never runs the target's own `sets`.
TEST(SettingsMenu, RowSetsFollowWithoutCascade) {
  std::vector<std::function<void()>> jobs;
  FeatureRegistry reg([&](std::function<void()> f) { jobs.push_back(std::move(f)); });
  std::vector<std::string> applied;
  auto ids = std::make_shared<std::pair<int, int>>();  // preset, slider
  RowSpec preset = rows::List({"Vehicle Menu", "Test"}, "Preset", {"Low", "High", "Custom"}, 2);
  preset.apply = [&](const RowValue& v) { applied.push_back("Preset=" + std::to_string(v.index)); };
  preset.sets = [ids](const RowValue& v) -> std::vector<RowSet> {
    if (v.index > 1) return {};
    RowSet s{ids->second, {}};
    s.value.value = v.index == 0 ? 10 : 90;
    return {s};
  };
  RowSpec slider = rows::Slider({"Vehicle Menu", "Test"}, "Amount", 0, 100, 5, 50);
  slider.apply = [&](const RowValue& v) { applied.push_back("Amount=" + std::to_string(int(v.value))); };
  slider.sets = [ids](const RowValue&) -> std::vector<RowSet> {
    RowSet s{ids->first, {}};
    s.value.index = 2;
    return {s};
  };
  ids->first = reg.Add(std::move(preset));
  ids->second = reg.Add(std::move(slider));
  Menu menu = BuildMenu(reg);
  const fs::path dir = FreshDir("leonida-settings-sets");
  SettingsController ctl(reg, menu, ConfigFiles(dir), {});
  const auto p = menu.Locate(ids->first), s = menu.Locate(ids->second);
  ASSERT_TRUE(p && s);
  auto press = [&](Change c) {
    if (!ctl.OnChange(c)) reg.OnChange(c);
    for (auto& j : jobs) j();
    jobs.clear();
  };

  // Preset to High: the slider takes 90, the preset stays High (no cascade back to Custom).
  menu.SetList(p->first, p->second, 1);
  press(Change{p->first, p->second, ids->first, ItemKind::List, false, 0, 1});
  EXPECT_EQ(menu.GetPage(s->first).items[s->second].value, 90);
  EXPECT_EQ(menu.GetPage(p->first).items[p->second].index, 1u);
  EXPECT_EQ(applied, (std::vector<std::string>{"Amount=90", "Preset=1"}));

  // Moving the slider sets the preset to Custom.
  applied.clear();
  menu.SetSlider(s->first, s->second, 40);
  press(Change{s->first, s->second, ids->second, ItemKind::Slider, false, 40, 0});
  EXPECT_EQ(menu.GetPage(p->first).items[p->second].index, 2u);
  EXPECT_EQ(menu.GetPage(s->first).items[s->second].value, 40);
  EXPECT_EQ(applied, (std::vector<std::string>{"Preset=2", "Amount=40"}));

  // Custom sets nothing; a second slider move with the preset already Custom sends no preset change.
  applied.clear();
  menu.SetSlider(s->first, s->second, 45);
  press(Change{s->first, s->second, ids->second, ItemKind::Slider, false, 45, 0});
  EXPECT_EQ(applied, (std::vector<std::string>{"Amount=45"}));
}
