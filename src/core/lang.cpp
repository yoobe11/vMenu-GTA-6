// SPDX-License-Identifier: GPL-3.0-or-later
#include "lang.h"

#include <cstdint>

#include "config.h"
#include "json.h"

namespace leonida {

namespace {

// TRANSLATING.md "The menu's name stays".
constexpr std::string_view kNames[] = {"Leonida", "LeonidaVI", "AlexZero", "goodfeelings"};

bool KeepsTheNames(std::string_view english, std::string_view text) {
  for (std::string_view n : kNames)
    if (english.find(n) != std::string_view::npos && text.find(n) == std::string_view::npos) return false;
  return true;
}

// Well-formed UTF-8 (no overlong forms, no surrogates, nothing past U+10FFFF). The menu cuts texts "never in the
// middle of a letter", which needs whole letters to begin with.
bool ValidUtf8(std::string_view s) {
  for (size_t i = 0; i < s.size();) {
    const auto c = static_cast<unsigned char>(s[i]);
    size_t n = 0;
    uint32_t cp = 0;
    if (c < 0x80) {
      ++i;
      continue;
    } else if (c >= 0xC2 && c <= 0xDF) {
      n = 1;
      cp = c & 0x1F;
    } else if (c >= 0xE0 && c <= 0xEF) {
      n = 2;
      cp = c & 0x0F;
    } else if (c >= 0xF0 && c <= 0xF4) {
      n = 3;
      cp = c & 0x07;
    } else {
      return false;
    }
    for (size_t k = 1; k <= n; ++k) {
      if (i + k >= s.size()) return false;
      const auto t = static_cast<unsigned char>(s[i + k]);
      if ((t & 0xC0) != 0x80) return false;
      cp = (cp << 6) | (t & 0x3F);
    }
    if ((n == 2 && cp < 0x800) || (n == 3 && (cp < 0x10000 || cp > 0x10FFFF)) || (cp >= 0xD800 && cp <= 0xDFFF))
      return false;
    i += n + 1;
  }
  return true;
}

}  // namespace

Language Language::Parse(std::string_view text, LanguageLoad* out) {
  LanguageLoad st;
  Language lang;
  json::ParseError err;
  const auto obj = json::ParseObject(text, &err);
  if (!obj) {
    st.status = LanguageLoad::Status::Invalid;
    st.error = err.Text();
    if (out) *out = st;
    return lang;
  }
  st.status = LanguageLoad::Status::Loaded;
  for (const json::Member& m : obj->members()) {  // a later duplicate already replaced the earlier one
    if (m.value.type != json::Type::String || m.value.string.empty()) {
      ++st.empty;
      continue;
    }
    if (!ValidUtf8(m.value.string)) {
      ++st.bad_utf8;
      continue;
    }
    std::string t = m.value.string;
    for (char& c : t) {  // the menu's text is HTML
      if (c == '<') c = '(';
      if (c == '>') c = ')';
    }
    if (t.size() > kTranslationMax) {
      ++st.too_long;
      continue;
    }
    if (!KeepsTheNames(m.key, t)) {
      ++st.without_name;
      continue;
    }
    if (lang.bytes_ + m.key.size() + t.size() > kLanguageTextsMax) {
      ++st.over_budget;
      continue;
    }
    lang.bytes_ += m.key.size() + t.size();
    lang.map_[m.key] = std::move(t);
  }
  st.loaded = lang.map_.size();
  if (out) *out = st;
  return lang;
}

Language Language::Load(const std::filesystem::path& file, LanguageLoad* out) {
  bool missing = false;
  std::string why;
  const auto text = ReadSmallFile(file, kLanguageFileMax, &missing, &why);
  if (!text) {
    if (out) {
      *out = LanguageLoad{};
      out->status = missing ? LanguageLoad::Status::Missing
                            : why.rfind("over ", 0) == 0 ? LanguageLoad::Status::TooBig : LanguageLoad::Status::Unreadable;
      out->error = why;
    }
    return {};
  }
  return Parse(*text, out);
}

std::string_view Language::Text(std::string_view english) const {
  const auto it = map_.find(english);
  return it == map_.end() ? english : std::string_view(it->second);
}

std::string Language::Label(std::string_view english) const {
  const auto whole = map_.find(english);
  if (whole != map_.end()) return whole->second;
  // Only a trailing " (...)" can be the port's suffix; Leonida's own bracketed labels match whole above.
  const size_t open = english.rfind(" (");
  if (open != std::string_view::npos && !english.empty() && english.back() == ')') {
    const std::string_view head = english.substr(0, open), tail = english.substr(open);
    const auto h = map_.find(head);
    if (h != map_.end()) return h->second + std::string(Text(tail));
  }
  return std::string(english);
}

std::string LanguageStatusText(const LanguageLoad& st) {
  switch (st.status) {
    case LanguageLoad::Status::Loaded: return "texts loaded: " + std::to_string(st.loaded);
    case LanguageLoad::Status::Invalid: return "language.json is not valid JSON";
    case LanguageLoad::Status::TooBig: return "language.json is over 1 MB: not read";
    case LanguageLoad::Status::Unreadable: return "language.json could not be read";
    default: return "no language.json: English";
  }
}

std::vector<std::string> LanguageLogLines(const LanguageLoad& st) {
  std::vector<std::string> lines;
  switch (st.status) {
    case LanguageLoad::Status::Missing:
      break;
    case LanguageLoad::Status::Invalid:
      lines.push_back("language: language.json is not valid JSON at " + st.error + ": not loaded (English)");
      break;
    case LanguageLoad::Status::TooBig:
    case LanguageLoad::Status::Unreadable:
      lines.push_back("language: language.json " + st.error + " (English)");
      break;
    case LanguageLoad::Status::Loaded:
      lines.push_back("language: " + std::to_string(st.loaded) + " text(s) loaded from language.json");
      if (st.without_name)
        lines.push_back("language: " + std::to_string(st.without_name) +
                        " translation(s) without the menu's name (Leonida, LeonidaVI, AlexZero, goodfeelings) left in "
                        "English");
      if (st.too_long)
        lines.push_back("language: " + std::to_string(st.too_long) + " translation(s) over 120 bytes left in English");
      if (st.bad_utf8)
        lines.push_back("language: " + std::to_string(st.bad_utf8) +
                        " translation(s) that are not valid UTF-8 left in English (save the file as UTF-8)");
      if (st.over_budget)
        lines.push_back("language: " + std::to_string(st.over_budget) +
                        " translation(s) past the 128 KB of loaded texts left in English");
      break;
  }
  return lines;
}

}  // namespace leonida
