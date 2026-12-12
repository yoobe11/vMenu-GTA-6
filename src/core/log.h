// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <filesystem>
#include <string>
#include <string_view>

namespace leonida {

// Appends "[<unix secs>.<ms>] <text>" lines to <dir>\loader.log. The loader and the core both
// write to the same file; each line is one append, and the file is closed again after every write
// so a hot reload or an overwrite never meets an open handle.
// UTF-8 text of a path, safe for non-ANSI characters (path::string() throws on those).
std::string Utf8(const std::filesystem::path& p);

class LogFile {
 public:
  LogFile() = default;
  explicit LogFile(const std::filesystem::path& dir, std::string prefix = {});
  void Write(std::string_view text) const;
  const std::filesystem::path& path() const { return path_; }

 private:
  std::filesystem::path path_;
  std::string prefix_;
};

}  // namespace leonida
