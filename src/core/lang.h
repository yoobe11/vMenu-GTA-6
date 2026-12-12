// SPDX-License-Identifier: GPL-3.0-or-later
// Leonida v0.6's language.json (reference/leonida-v0.6/TRANSLATING.md): a flat object, English text -> translation.
// Pure logic. The English text stays every row's identity (ids and config keys never change with the language);
// only what is drawn is translated, so a missing or bad file simply leaves the menu English.
//
// Rules kept from Leonida's loader (docs/leonida-features.md Part D): an empty value or a missing key is English; a
// later duplicate wins; a translation over 120 bytes is dropped; one that drops "Leonida", "LeonidaVI",
// "AlexZero" or "goodfeelings" where the English has it is dropped; `<` / `>` become `(` / `)`; a file over 1 MB is
// not read; the loaded texts stop at 128 KB; invalid JSON loads nothing (the log gives the line and column).
#pragma once
#include <cstddef>
#include <filesystem>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace leonida {

inline constexpr size_t kLanguageFileMax = 1 << 20;        // 1 MB
inline constexpr size_t kLanguageTextsMax = 128 << 10;     // 128 KB of loaded texts (key + translation bytes)
inline constexpr size_t kTranslationMax = 120;             // bytes per translation

struct LanguageLoad {
  enum class Status { Missing, Loaded, Invalid, TooBig, Unreadable };
  Status status = Status::Missing;
  size_t loaded = 0;        // translations in use
  size_t empty = 0;         // "" values (English)
  size_t without_name = 0;  // dropped: the menu's name missing from the translation
  size_t too_long = 0;      // dropped: over kTranslationMax bytes
  size_t over_budget = 0;   // dropped: past kLanguageTextsMax
  size_t bad_utf8 = 0;      // dropped: not valid UTF-8
  std::string error;        // Invalid: "line L, column C: what"; TooBig / Unreadable: why
};

class Language {
 public:
  static Language Parse(std::string_view json, LanguageLoad* out = nullptr);
  static Language Load(const std::filesystem::path& file, LanguageLoad* out = nullptr);

  // The translation of exactly this English text, or the English itself.
  std::string_view Text(std::string_view english) const;
  // A row label: the whole label if it has a translation; otherwise, for a label that ends in a bracketed part the
  // port adds (" (not available on PC yet)", " (PS5 only)"), the part before it translated plus that part (itself
  // translated if the file has it).
  std::string Label(std::string_view english) const;

  size_t size() const { return map_.size(); }
  size_t bytes() const { return bytes_; }

 private:
  std::map<std::string, std::string, std::less<>> map_;
  size_t bytes_ = 0;
};

// Settings Menu > Language: "texts loaded: N", "language.json is not valid JSON", ...
std::string LanguageStatusText(const LanguageLoad& st);
// The lines for loader.log (none for a missing file).
std::vector<std::string> LanguageLogLines(const LanguageLoad& st);

}  // namespace leonida
