// SPDX-License-Identifier: GPL-3.0-or-later
// The rename to Yoobe Menu: the migration plan, the two-loader rule (pure), and the loader's copy (Windows, in a temp
// dir).
#include <gtest/gtest.h>
#include <windows.h>

#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>

#include "config.h"
#include "runtime.h"
#include "yoobe_rename.h"

namespace fs = std::filesystem;
using namespace leonida;
using Names = std::vector<std::string>;

using Steps = std::vector<CopyStep>;
Steps Same(std::initializer_list<const char*> paths) {
  Steps s;
  for (const char* p : paths) s.push_back({p, p});
  return s;
}

TEST(YoobeMigration, NothingToDoWhenTheOldFolderIsMissing) {
  EXPECT_TRUE(PlanMigration({false, {}}, {false, {}}).empty());
  EXPECT_TRUE(PlanMigration({false, {}}, {true, {"loader.log"}}).empty());
  // A stale listing of a missing folder counts for nothing.
  EXPECT_TRUE(PlanMigration({false, {"settings.txt", "config\\config.json"}}, {false, {}}).empty());
}

TEST(YoobeMigration, NothingToDoWhenTheNewFolderHasItAll) {
  const FolderState old_dir{true, {"settings.txt", "config\\config.json", "lang\\language.json",
                                   "xml\\teleports\\a_by_b.xml", "loader.log"}};
  EXPECT_TRUE(PlanMigration(old_dir, {true, {"settings.txt", "config\\config.json", "lang\\language.json",
                                             "xml\\teleports\\a_by_b.xml"}}).empty());
  EXPECT_TRUE(PlanMigration({true, {"loader.log", "spawn-journal.txt", "leonida-core.dll"}}, {false, {}}).empty());
  EXPECT_TRUE(PlanMigration({true, {}}, {false, {}}).empty());
}

TEST(YoobeMigration, AFullCopyIntoANewOrMissingFolder) {
  const FolderState old_dir{true, {"xml\\teleports\\a_by_b.xml", "loader.log", "lang\\language.json",
                                   "config\\config.json", "settings.txt", "spawn-journal.txt"}};
  const Steps all = Same({"xml\\teleports\\a_by_b.xml", "lang\\language.json", "config\\config.json", "settings.txt"});
  EXPECT_EQ(PlanMigration(old_dir, {false, {}}), all);
  EXPECT_EQ(PlanMigration(old_dir, {true, {"loader.log"}}), all);  // the new loader already wrote its log there
}

// File by file: a copy cut short earlier (config\ created, one file of two copied) is completed.
TEST(YoobeMigration, APartialCopyIsCompletedFileByFile) {
  const FolderState old_dir{true, {"config\\config.json", "config\\config.json.old", "xml\\outfits\\o_by_me.xml",
                                   "xml\\teleports\\t_by_me.xml"}};
  EXPECT_EQ(PlanMigration(old_dir, {true, {"config\\config.json.old", "xml\\teleports\\t_by_me.xml"}}),
            Same({"config\\config.json", "xml\\outfits\\o_by_me.xml"}));
  // A temp file left by a copy cut short is not the file: it is copied again (and the temp never is).
  EXPECT_EQ(PlanMigration({true, {"config\\config.json", "config\\config.json.yoobe-migrating"}},
                          {true, {"config\\config.json.yoobe-migrating"}}),
            Same({"config\\config.json"}));
  EXPECT_TRUE(IsMigrationTemp("xml\\a.xml.yoobe-migrating"));
  EXPECT_FALSE(IsMigrationTemp("xml\\a.xml"));
}

TEST(YoobeMigration, NeverOverwritesWhatTheNewFolderHas) {
  const FolderState old_dir{true, {"settings.txt", "config\\config.json", "lang\\language.json"}};
  EXPECT_EQ(PlanMigration(old_dir, {true, {"config\\config.json"}}), Same({"settings.txt", "lang\\language.json"}));
  // Windows names: no case, either slash.
  EXPECT_TRUE(PlanMigration(old_dir, {true, {"SETTINGS.TXT", "Config\\Config.JSON", "lang/LANGUAGE.json"}}).empty());
  EXPECT_EQ(PlanMigration({true, {"Settings.txt", "CONFIG\\x.json"}}, {true, {}}),
            Same({"Settings.txt", "CONFIG\\x.json"}));
}

// The layout up to v0.5b: config.json and language.json at the root. Copied to the new root (the core moves them
// into config\ and lang\ at its start), only when neither place has one, so the move never leads to a second copy.
TEST(YoobeMigration, TheOldRootFilesGoWhereTheCoreLooks) {
  const FolderState old_dir{true, {"config.json", "language.json", "stray.xml"}};
  EXPECT_EQ(PlanMigration(old_dir, {true, {}}), Same({"config.json", "language.json"}));  // root xml: never read
  // After the core moved them: nothing again.
  EXPECT_TRUE(PlanMigration(old_dir, {true, {"config\\config.json", "lang\\language.json"}}).empty());
  EXPECT_TRUE(PlanMigration(old_dir, {true, {"config.json", "language.json"}}).empty());
  // The old folder has the moved file too: that one wins.
  EXPECT_EQ(PlanMigration({true, {"config.json", "config\\config.json"}}, {true, {}}), Same({"config\\config.json"}));
}

TEST(YoobeLoaders, ExactlyOneMenuRuns) {
  using C = MutexClaim;
  using R = LoaderRole;
  for (const bool core : {true, false}) {
    EXPECT_EQ(DecideLoaderRole(C::Created, C::Created, core), R::Run);
    EXPECT_EQ(DecideLoaderRole(C::Created, C::Failed, core), R::Run);  // no old loader can hold a name nobody created
    EXPECT_EQ(DecideLoaderRole(C::AlreadyHeld, C::Created, core), R::IdleSecondCopy);
    EXPECT_EQ(DecideLoaderRole(C::AlreadyHeld, C::AlreadyHeld, core), R::IdleSecondCopy);
    EXPECT_EQ(DecideLoaderRole(C::Failed, C::Created, core), R::IdleNoMutex);
    EXPECT_EQ(DecideLoaderRole(C::Failed, C::AlreadyHeld, core), R::IdleNoMutex);
  }
  EXPECT_EQ(DecideLoaderRole(C::Created, C::AlreadyHeld, true), R::IdleOldLoaderRunning);
  // The old loader holds its name but has no core to start: it shows no menu, so this one runs.
  EXPECT_EQ(DecideLoaderRole(C::Created, C::AlreadyHeld, false), R::Run);
}

// The names: the old loader's mutex (which the old loader also takes, so whichever is first wins) and the new files.
TEST(YoobeLoaders, TheMutexNamesAreTheOldAndTheNew) {
  const std::wstring pid = std::to_wstring(GetCurrentProcessId());
  EXPECT_EQ(std::wstring(kOldLoaderMutexPrefix) + pid, L"Local\\leonida-loader-" + pid);
  EXPECT_EQ(std::wstring(kLoaderMutexPrefix) + pid, L"Local\\yoobe-loader-" + pid);
  EXPECT_EQ(std::wstring(kCoreFileName), L"yoobe-core.dll");
  EXPECT_EQ(std::wstring(kDataDirName), L"yoobe");
  EXPECT_EQ(std::wstring(kLiveDirName), L"yoobe-live");
}

namespace {

struct MigrationSandbox {
  fs::path root, old_dir, new_dir;
  MigrationSandbox() {
    root = fs::temp_directory_path() / (L"yoobe-migration-test-" + std::to_wstring(GetCurrentProcessId()));
    fs::remove_all(root);
    old_dir = root / "mods" / "leonida";
    new_dir = root / "mods" / "yoobe";
  }
  ~MigrationSandbox() {
    std::error_code ec;
    fs::remove_all(root, ec);
  }
  static void Put(const fs::path& file, const std::string& text) {
    fs::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary) << text;
  }
  static std::string Read(const fs::path& file) {
    std::ifstream f(file, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
  }
  // Every file under a folder, with its text.
  static std::set<std::pair<std::wstring, std::string>> Snapshot(const fs::path& dir) {
    std::set<std::pair<std::wstring, std::string>> s;
    for (const auto& e : fs::recursive_directory_iterator(dir))
      if (e.is_regular_file()) s.emplace(fs::relative(e.path(), dir).wstring(), Read(e.path()));
    return s;
  }
};

}  // namespace

TEST(YoobeMigration, TheLoaderCopiesWhatIsMissingAndLeavesTheOldFolderAlone) {
  MigrationSandbox sb;
  sb.Put(sb.old_dir / "settings.txt", "key_open=76\n");
  sb.Put(sb.old_dir / "config" / "config.json", "{\"godMode\": true}");
  sb.Put(sb.old_dir / "lang" / "language.json", "{}");
  sb.Put(sb.old_dir / "xml" / "teleports" / "home_by_me.xml", "<x/>");
  sb.Put(sb.old_dir / "xml" / "spooner" / "maps" / "m_by_me.xml", "<m/>");
  sb.Put(sb.old_dir / "loader.log", "old log\n");
  sb.Put(sb.old_dir / "leonida-core.dll", "MZ");
  sb.Put(sb.new_dir / "config" / "config.json", "{\"godMode\": false}");  // the new folder's own: kept
  const auto old_before = MigrationSandbox::Snapshot(sb.old_dir);
  const LogFile log(sb.new_dir, "loader: ");

  EXPECT_EQ(MigrateDataFolder(sb.old_dir, sb.new_dir, log), 4u);  // settings.txt, language.json and the two XML files
  EXPECT_EQ(MigrationSandbox::Read(sb.new_dir / "settings.txt"), "key_open=76\n");
  EXPECT_EQ(MigrationSandbox::Read(sb.new_dir / "config" / "config.json"), "{\"godMode\": false}");  // not overwritten
  EXPECT_EQ(MigrationSandbox::Read(sb.new_dir / "lang" / "language.json"), "{}");
  EXPECT_EQ(MigrationSandbox::Read(sb.new_dir / "xml" / "teleports" / "home_by_me.xml"), "<x/>");
  EXPECT_EQ(MigrationSandbox::Read(sb.new_dir / "xml" / "spooner" / "maps" / "m_by_me.xml"), "<m/>");
  EXPECT_FALSE(fs::exists(sb.new_dir / "leonida-core.dll"));  // only the four parts
  EXPECT_EQ(MigrationSandbox::Snapshot(sb.old_dir), old_before);  // the old folder: unchanged, nothing removed

  const std::string text = MigrationSandbox::Read(sb.new_dir / "loader.log");
  EXPECT_NE(text.find("migration: copied settings.txt"), std::string::npos) << text;
  EXPECT_NE(text.find("home_by_me.xml"), std::string::npos) << text;
  EXPECT_NE(text.find("migration: 4 file(s) copied"), std::string::npos) << text;
  EXPECT_EQ(text.find("old log"), std::string::npos);  // the old log is not carried over

  // A second start: everything is there, nothing is copied or logged again.
  EXPECT_EQ(MigrateDataFolder(sb.old_dir, sb.new_dir, log), 0u);
  EXPECT_EQ(MigrationSandbox::Read(sb.new_dir / "loader.log"), text);
}

TEST(YoobeMigration, TheLoaderDoesNothingWithoutAnOldFolder) {
  MigrationSandbox sb;
  const LogFile log(sb.new_dir, "loader: ");
  EXPECT_EQ(MigrateDataFolder(sb.old_dir, sb.new_dir, log), 0u);
  EXPECT_FALSE(fs::exists(sb.old_dir));  // never created
  EXPECT_FALSE(fs::exists(sb.new_dir / "loader.log"));
}

TEST(YoobeMigration, AnInterruptedCopyIsCompletedAndItsLeftoverRemoved) {
  MigrationSandbox sb;
  sb.Put(sb.old_dir / "config" / "config.json", "{\"godMode\": true}");
  sb.Put(sb.old_dir / "xml" / "teleports" / "a_by_me.xml", "<a/>");
  sb.Put(sb.old_dir / "xml" / "teleports" / "b_by_me.xml", "<b/>");
  // An earlier start: config\ made, a.xml copied, config.json cut short (only its temp), b.xml not reached.
  sb.Put(sb.new_dir / "xml" / "teleports" / "a_by_me.xml", "<a edited/>");
  sb.Put(sb.new_dir / "config" / "config.json.yoobe-migrating", "{\"god");
  const LogFile log(sb.new_dir, "loader: ");
  EXPECT_EQ(MigrateDataFolder(sb.old_dir, sb.new_dir, log), 2u);
  EXPECT_EQ(MigrationSandbox::Read(sb.new_dir / "config" / "config.json"), "{\"godMode\": true}");
  EXPECT_EQ(MigrationSandbox::Read(sb.new_dir / "xml" / "teleports" / "b_by_me.xml"), "<b/>");
  EXPECT_EQ(MigrationSandbox::Read(sb.new_dir / "xml" / "teleports" / "a_by_me.xml"), "<a edited/>");  // untouched
  EXPECT_FALSE(fs::exists(sb.new_dir / "config" / "config.json.yoobe-migrating"));
  for (const auto& e : fs::recursive_directory_iterator(sb.new_dir))
    EXPECT_FALSE(IsMigrationTemp(e.path().string())) << e.path().string();
  const std::string text = MigrationSandbox::Read(sb.new_dir / "loader.log");
  EXPECT_NE(text.find("removed the leftover config\\config.json.yoobe-migrating"), std::string::npos) << text;
  EXPECT_EQ(MigrateDataFolder(sb.old_dir, sb.new_dir, log), 0u);
}

TEST(YoobeMigration, AnOldRootConfigEndsInConfigOnceAndOnlyOnce) {
  MigrationSandbox sb;
  sb.Put(sb.old_dir / "config.json", "{\"godMode\": true}");
  sb.Put(sb.old_dir / "language.json", "{\"Self Menu\": \"Moi\"}");
  const LogFile log(sb.new_dir, "loader: ");
  EXPECT_EQ(MigrateDataFolder(sb.old_dir, sb.new_dir, log), 2u);
  const ConfigFiles files(sb.new_dir);  // the core's start
  files.MigrateOldFiles();
  EXPECT_EQ(MigrationSandbox::Read(files.config_json()), "{\"godMode\": true}");
  EXPECT_EQ(MigrationSandbox::Read(files.language_json()), "{\"Self Menu\": \"Moi\"}");
  // The next start: nothing again, and no config.json.old from a second copy.
  EXPECT_EQ(MigrateDataFolder(sb.old_dir, sb.new_dir, log), 0u);
  files.MigrateOldFiles();
  EXPECT_FALSE(fs::exists(sb.new_dir / "config" / "config.json.old"));
  EXPECT_FALSE(fs::exists(sb.new_dir / "config.json"));
}
