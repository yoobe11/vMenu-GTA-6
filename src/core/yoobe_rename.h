// SPDX-License-Identifier: GPL-3.0-or-later
// The rename to "Yoobe Menu" (docs/superpowers/specs/2026-12-11-yoobe-look-design.md Part 1), pure logic: the new
// file names, which parts of the old data folder to carry over, and which loader runs when the old one is still
// installed. The Windows side (the copy itself, the mutexes) is in src/loader.
#pragma once
#include <array>
#include <string>
#include <string_view>
#include <vector>

namespace leonida {

// The menu's shown name (the root page's title by default, the log lines that name the menu).
inline constexpr std::string_view kMenuName = "Yoobe Menu";

// File names, next to the loader (mods\yoobe.dll). Before the rename: mods\leonida.dll, mods\leonida\,
// mods\leonida\leonida-core.dll and %TEMP%\leonida-live\.
inline constexpr wchar_t kDataDirName[] = L"yoobe";             // mods\yoobe
inline constexpr wchar_t kOldDataDirName[] = L"leonida";        // mods\leonida
inline constexpr wchar_t kOldLoaderFileName[] = L"leonida.dll"; // mods\leonida.dll
inline constexpr wchar_t kOldCoreFileName[] = L"leonida-core.dll";  // in mods\leonida: the old loader's core
inline constexpr wchar_t kCoreFileName[] = L"yoobe-core.dll";   // in mods\yoobe
inline constexpr wchar_t kLiveDirName[] = L"yoobe-live";        // in %TEMP%
// One loader per process: each takes Local\<prefix><pid>. The new loader takes the old name too (below).
inline constexpr wchar_t kLoaderMutexPrefix[] = L"Local\\yoobe-loader-";
inline constexpr wchar_t kOldLoaderMutexPrefix[] = L"Local\\leonida-loader-";

// ---- migration: mods\leonida\ -> mods\yoobe\ ----

// The parts of the data folder a migration carries over: the file settings.txt and every file under config\,
// lang\ and xml\. Everything else (loader.log, spawn-journal.txt, the old core) stays behind. Also the layout up
// to v0.5b: config.json and language.json at the folder's root (the core moves them into config\ and lang\ at its
// start, ConfigFiles::MigrateOldFiles). XML files were only ever read from xml\<kind>\ (xml_store.h), so no other
// root file is carried.
inline constexpr std::array<std::string_view, 4> kMigratedEntries = {"settings.txt", "config", "lang", "xml"};

// A copy is written under this suffix, then renamed into place: a copy cut short (a crash, a full disk) never shows
// under the real name, and the next start removes the leftover and copies the file again.
inline constexpr std::string_view kMigrationTempTag = ".yoobe-migrating";
bool IsMigrationTemp(std::string_view path);

// A data folder as the migration sees it: whether it exists, and every file in it that the migration looks at, as
// a path relative to the folder with '\' between the parts (e.g. "xml\teleports\home_by_me.xml").
struct FolderState {
  bool exists = false;
  std::vector<std::string> files;
};

// One file to copy: from old_dir\<from> to new_dir\<to> (relative paths, as in FolderState).
struct CopyStep {
  std::string from, to;
  bool operator==(const CopyStep&) const = default;
};

// Which files to copy, file by file, in the old listing's order: each migrated file the new folder does not have
// (paths compared without case, as Windows does). Nothing when the old folder is missing.
// - Per file, so a copy cut short earlier is completed at the next start: the files already there stay, the missing
//   ones are copied.
// - It never lists a file the new folder has, so a copy never overwrites one.
// - Temp files (kMigrationTempTag) are never copied, and a temp file in the new folder does not count as the file.
// - A root config.json (language.json) is copied only when the old folder has no config\config.json
//   (lang\language.json) and the new one has neither the root file nor the moved one, so the core's move at start
//   never makes it copy again.
// - It only reads: nothing is removed or moved, and the old folder is never changed (the user removes it).
std::vector<CopyStep> PlanMigration(const FolderState& old_dir, const FolderState& new_dir);

// ---- two loaders: mods\leonida.dll left beside mods\yoobe.dll ----

// The result of creating a named mutex: this call created it, it existed already (another loader holds it), or the
// call failed.
enum class MutexClaim { Created, AlreadyHeld, Failed };

enum class LoaderRole {
  Run,                   // this loader runs the menu
  IdleSecondCopy,        // another copy of this (new) loader holds its own mutex
  IdleOldLoaderRunning,  // the old loader (mods\leonida.dll) holds the old mutex: it runs, remove it
  IdleNoMutex,           // the loader's own mutex could not be created
};

// The new loader claims its own mutex first, then (only if it created it) the old loader's name. Exactly one menu
// runs: when the new loader takes the old name first, the old loader finds it taken and stays idle, as it does for a
// second copy of itself. A failure on the old name alone does not stop the new loader (no old loader can hold it).
// `old_core_present`: mods\leonida\leonida-core.dll exists. Without it the old loader has no core to start, so it
// cannot show a menu: this loader runs even while the old loader holds the old name.
LoaderRole DecideLoaderRole(MutexClaim own, MutexClaim old, bool old_core_present);

}  // namespace leonida
