// SPDX-License-Identifier: GPL-3.0-or-later
#include "config.h"

#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#endif

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <fstream>
#include <system_error>

namespace leonida {

namespace fs = std::filesystem;

std::string PathText(const fs::path& p) {
  const auto& w = p.native();
  if constexpr (sizeof(w[0]) == 1) {
    return std::string(w.begin(), w.end());
  } else {
    // UTF-16 to UTF-8 by hand: path::u8string() throws std::system_error on a lone surrogate.
    std::string out;
    out.reserve(w.size());
    for (size_t i = 0; i < w.size(); ++i) {
      uint32_t cp = uint16_t(w[i]);
      if (cp >= 0xD800 && cp <= 0xDBFF && i + 1 < w.size() && uint16_t(w[i + 1]) >= 0xDC00 &&
          uint16_t(w[i + 1]) <= 0xDFFF) {
        cp = 0x10000 + ((cp - 0xD800) << 10) + (uint16_t(w[i + 1]) - 0xDC00);
        ++i;
      } else if (cp >= 0xD800 && cp <= 0xDFFF) {
        cp = 0xFFFD;  // a lone surrogate
      }
      if (cp < 0x80) {
        out += char(cp);
      } else if (cp < 0x800) {
        out += char(0xC0 | (cp >> 6));
        out += char(0x80 | (cp & 0x3F));
      } else if (cp < 0x10000) {
        out += char(0xE0 | (cp >> 12));
        out += char(0x80 | ((cp >> 6) & 0x3F));
        out += char(0x80 | (cp & 0x3F));
      } else {
        out += char(0xF0 | (cp >> 18));
        out += char(0x80 | ((cp >> 12) & 0x3F));
        out += char(0x80 | ((cp >> 6) & 0x3F));
        out += char(0x80 | (cp & 0x3F));
      }
    }
    return out;
  }
}

namespace {

// UTF-8 text of a path for log lines; never throws (see PathText).
std::string Show(const fs::path& p) { return PathText(p); }

constexpr wchar_t kTempTag[] = L".tmp";  // WriteFileAtomic's temp: <name>.tmp<digits>

// <dir>\<name>.old, or the first free of .old2, .old3... (nothing is ever overwritten).
fs::path NextFree(const fs::path& dir, const std::wstring& name) {
  std::error_code ec;
  fs::path p = dir / (name + L".old");
  for (int n = 2; fs::exists(p, ec); ++n) p = dir / (name + L".old" + std::to_wstring(n));
  return p;
}

// Writes `text` to a new file and flushes it to the disk before returning (FlushFileBuffers), so the rename that
// follows never publishes data that is still only in the cache.
bool WriteFlushed(const fs::path& p, std::string_view text) {
#ifdef _WIN32
  HANDLE h = CreateFileW(p.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (h == INVALID_HANDLE_VALUE) return false;
  bool ok = true;
  size_t done = 0;
  while (ok && done < text.size()) {
    DWORD n = 0;
    const DWORD want = DWORD(std::min<size_t>(text.size() - done, 1u << 20));
    ok = WriteFile(h, text.data() + done, want, &n, nullptr) && n == want;
    done += n;
  }
  ok = ok && FlushFileBuffers(h);
  CloseHandle(h);
  return ok;
#else
  std::ofstream f(p, std::ios::binary | std::ios::trunc);
  f.write(text.data(), std::streamsize(text.size()));
  f.flush();
  return bool(f);
#endif
}

}  // namespace

std::optional<std::string> ReadSmallFile(const fs::path& p, size_t max, bool* missing, std::string* error) {
  if (missing) *missing = false;
  std::error_code ec;
  const bool exists = fs::exists(p, ec);
  if (!ec && !exists) {
    if (missing) *missing = true;
    return std::nullopt;
  }
  const auto size = fs::file_size(p, ec);
  if (ec) {
    if (error) *error = "cannot read it (" + ec.message() + ")";
    return std::nullopt;
  }
  if (size > max) {
    if (error) *error = "over " + std::to_string(max) + " bytes: not read";
    return std::nullopt;
  }
  std::ifstream f(p, std::ios::binary);
  if (!f) {
    if (error) *error = "cannot open it";
    return std::nullopt;
  }
  std::string s(size_t(size), '\0');
  f.read(s.data(), std::streamsize(s.size()));
  s.resize(size_t(f.gcount()));
  return s;
}

bool WriteFileAtomic(const fs::path& p, std::string_view text, std::string* error) {
  std::error_code ec;
  fs::create_directories(p.parent_path(), ec);
  const auto tick = std::chrono::steady_clock::now().time_since_epoch().count();
  fs::path tmp = p;
  tmp += std::wstring(kTempTag) + std::to_wstring(tick);
  if (!WriteFlushed(tmp, text)) {
    fs::remove(tmp, ec);
    if (error) *error = "cannot write " + Show(tmp);
    return false;
  }
  fs::rename(tmp, p, ec);  // MoveFileExW(MOVEFILE_REPLACE_EXISTING): the old file stays whole until this
  if (ec) {
    const std::string why = ec.message();
    fs::remove(tmp, ec);
    if (error) *error = "cannot replace " + Show(p) + " (" + why + ")";
    return false;
  }
  return true;
}

bool WriteFileNew(const fs::path& p, std::string_view text, std::string* error, bool* taken) {
  if (taken) *taken = false;
  std::error_code ec;
  fs::create_directories(p.parent_path(), ec);
  const auto tick = std::chrono::steady_clock::now().time_since_epoch().count();
  fs::path tmp = p;
  tmp += std::wstring(kTempTag) + std::to_wstring(tick);
  if (!WriteFlushed(tmp, text)) {
    fs::remove(tmp, ec);
    if (error) *error = "cannot write " + Show(tmp);
    return false;
  }
#ifdef _WIN32
  const bool moved = MoveFileExW(tmp.c_str(), p.c_str(), MOVEFILE_WRITE_THROUGH) != 0;  // no REPLACE_EXISTING
  const DWORD why = moved ? 0 : GetLastError();
  const bool exists = why == ERROR_ALREADY_EXISTS || why == ERROR_FILE_EXISTS;
#else
  const bool exists = fs::exists(p, ec);
  const bool moved = !exists && (fs::rename(tmp, p, ec), !ec);
  const int why = moved ? 0 : 1;
#endif
  if (moved) return true;
  fs::remove(tmp, ec);
  if (taken) *taken = exists;
  if (error) *error = exists ? Show(p) + " is taken" : "cannot write " + Show(p) + " (error " + std::to_string(why) + ")";
  return false;
}

ConfigFiles::ConfigFiles(fs::path data_dir) : data_dir_(std::move(data_dir)) {}

ConfigRead ConfigFiles::Read() const {
  ConfigRead r;
  bool missing = false;
  std::string why;
  const auto text = ReadSmallFile(config_json(), kConfigFileMax, &missing, &why);
  if (!text) {
    r.status = missing ? ConfigRead::Status::Missing : ConfigRead::Status::Unreadable;
    r.error = why;
    return r;
  }
  json::ParseError err;
  json::ParseInfo info;
  auto obj = json::ParseObject(*text, &err, &info);
  if (!obj) {
    r.status = ConfigRead::Status::Invalid;
    r.error = err.Text();
    return r;
  }
  r.status = ConfigRead::Status::Ok;
  r.object = std::move(*obj);
  if (info.out_of_range)
    r.note = std::to_string(info.out_of_range) +
             " number(s) outside the double range read as 0 (tiny) or the largest number (huge)";
  return r;
}

bool ConfigFiles::Write(const json::Object& obj, std::string* error) const {
  return WriteFileAtomic(config_json(), json::Serialize(obj), error);
}

bool ConfigFiles::MarkerExists() const {
  std::error_code ec;
  return fs::exists(applying_marker(), ec);
}

bool ConfigFiles::WriteMarker() const {
  std::error_code ec;
  fs::create_directories(applying_marker().parent_path(), ec);
  std::ofstream f(applying_marker(), std::ios::binary | std::ios::trunc);
  f << "Yoobe Menu: the saved settings are being applied at start; this file is removed after 60 s of game.\n";
  f.flush();
  return bool(f);
}

bool ConfigFiles::RemoveMarker() const {
  std::error_code ec;
  fs::remove(applying_marker(), ec);
  return !ec && !MarkerExists();
}

std::optional<fs::path> ConfigFiles::Backup(std::string* error) const {
  std::error_code ec;
  if (!fs::is_regular_file(config_json(), ec)) {
    if (error) *error = "no config.json to back up";
    return std::nullopt;
  }
  const fs::path dst = NextFree(config_json().parent_path(), L"config.json");
  if (!fs::copy_file(config_json(), dst, fs::copy_options::none, ec) || ec) {
    if (error) *error = "cannot copy config.json to " + Show(dst) + " (" + (ec ? ec.message() : "copy failed") + ")";
    return std::nullopt;
  }
  return dst;
}

std::vector<std::string> ConfigFiles::RemoveStrayTemps() const {
  std::vector<std::string> lines;
  std::error_code ec;
  const fs::path dir = config_json().parent_path();
  if (!fs::is_directory(dir, ec)) return lines;
  const std::wstring prefix = L"config.json" + std::wstring(kTempTag);
  std::vector<fs::path> stray;
  for (const auto& e : fs::directory_iterator(dir, ec)) {
    const std::wstring name = e.path().filename().wstring();
    if (name.size() > prefix.size() && name.compare(0, prefix.size(), prefix) == 0 &&
        name.find_first_not_of(L"0123456789", prefix.size()) == std::wstring::npos && e.is_regular_file(ec))
      stray.push_back(e.path());
  }
  for (const fs::path& p : stray) {
    fs::remove(p, ec);
    lines.push_back(ec ? "config: could not remove " + Show(p) + " (" + ec.message() + ")"
                       : "config: removed " + Show(p) + " (a temp file left half-written by a crash)");
  }
  return lines;
}

std::vector<std::string> ConfigFiles::MigrateOldFiles() const {
  std::vector<std::string> lines;
  const struct {
    const wchar_t* name;
    const wchar_t* folder;
  } kFiles[] = {{L"config.json", L"config"}, {L"language.json", L"lang"}};
  for (const auto& f : kFiles) {
    const fs::path old = data_dir_ / f.name;
    std::error_code ec;
    if (!fs::is_regular_file(old, ec)) continue;
    const fs::path dir = data_dir_ / f.folder;
    fs::create_directories(dir, ec);
    fs::path dst = dir / f.name;
    if (fs::exists(dst, ec)) dst = NextFree(dir, f.name);
    fs::rename(old, dst, ec);
    if (ec) {
      lines.push_back("config: could not move " + Show(old) + " to " + Show(dst) + " (" + ec.message() + ")");
    } else {
      lines.push_back("config: moved " + Show(old) + " (the place up to v0.5b) to " + Show(dst));
    }
  }
  return lines;
}

}  // namespace leonida
