// SPDX-License-Identifier: GPL-3.0-or-later
// Leonida v0.6's own files, at their PC places under the data folder (mods\yoobe, the PC equivalent of
// /data/leonida): config\config.json (reference/leonida-v0.6/CONFIG.md), its crash-guard marker
// config\config.applying, and lang\language.json (TRANSLATING.md). Pure logic (std::filesystem; Win32 only to flush a write to disk).
//
// Nothing here runs by itself: the Settings rows (features/settings.h) decide when to read or write. The files are
// small and read whole; the overlay thread does the I/O, never the script thread.
#pragma once
#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "json.h"

namespace leonida {

inline constexpr size_t kConfigFileMax = 1 << 20;  // a bigger config.json is not read (it is ~5 KB)

// The UTF-8 text of a path, for log lines and menu labels. Never throws: a name that is not valid UTF-16 (a lone
// surrogate, which NTFS allows) shows U+FFFD in its place (path::u8string() would throw std::system_error).
std::string PathText(const std::filesystem::path& p);

struct ConfigRead {
  enum class Status { Ok, Missing, Invalid, Unreadable };
  Status status = Status::Missing;
  json::Object object;  // Ok only
  std::string error;    // Invalid: "line L, column C: what"; Unreadable: why
  std::string note;     // Ok: something worth one log line (numbers outside the double range), else empty
};

// Reads a whole file of at most `max` bytes. Nullopt if it is missing (`missing` set), unreadable or too big
// (`error` says which).
std::optional<std::string> ReadSmallFile(const std::filesystem::path& p, size_t max, bool* missing, std::string* error);
// Writes `text` to a temp file next to `p`, then renames it over `p`, so a crash never leaves half a file
// (CONFIG.md). False (and `error`) if it could not; `p` is then as it was.
bool WriteFileAtomic(const std::filesystem::path& p, std::string_view text, std::string* error);
// The same flushed temp, but the final rename never replaces a file (MoveFileExW without
// MOVEFILE_REPLACE_EXISTING): for new files that must never land on someone else's (XmlFiles::WriteNew). If `p`
// exists at that moment: false with `taken` set, `p` untouched and the temp removed.
bool WriteFileNew(const std::filesystem::path& p, std::string_view text, std::string* error, bool* taken = nullptr);

class ConfigFiles {
 public:
  explicit ConfigFiles(std::filesystem::path data_dir);

  const std::filesystem::path& data_dir() const { return data_dir_; }
  std::filesystem::path config_json() const { return data_dir_ / L"config" / L"config.json"; }
  std::filesystem::path applying_marker() const { return data_dir_ / L"config" / L"config.applying"; }
  std::filesystem::path language_json() const { return data_dir_ / L"lang" / L"language.json"; }

  ConfigRead Read() const;
  // Sorted by name, 2-space indent, atomic. Creates config\ if needed.
  bool Write(const json::Object& obj, std::string* error) const;

  // The crash guard (CONFIG.md): written before the file is applied at start, removed after 60 s of game.
  bool MarkerExists() const;
  bool WriteMarker() const;
  bool RemoveMarker() const;

  // Up to v0.5b the files sat directly in the data folder. One found there (also one put there later) is moved
  // into its folder: config.json into config\, language.json into lang\. Nothing is deleted: if the folder already
  // has one, the old one is kept next to it as <name>.old (then .old2, .old3...). Returns one log line per move.
  std::vector<std::string> MigrateOldFiles() const;
  // Copies config.json to config\config.json.old (then .old2, .old3...: MigrateOldFiles' naming) before a write
  // that replaces its content wholesale (Delete saved settings). The file itself stays. Nullopt (and `error`) if
  // there is no file or the copy failed.
  std::optional<std::filesystem::path> Backup(std::string* error) const;
  // At start: removes temp files a crash left half-written (config\config.json.tmp<n>, WriteFileAtomic's name).
  // Returns one log line per file removed.
  std::vector<std::string> RemoveStrayTemps() const;

 private:
  std::filesystem::path data_dir_;
};

}  // namespace leonida
