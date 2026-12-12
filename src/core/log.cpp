// SPDX-License-Identifier: GPL-3.0-or-later
#include "log.h"

#include <windows.h>

#include "logfmt.h"

namespace leonida {

std::string Utf8(const std::filesystem::path& p) {
  const std::wstring& w = p.native();
  if (w.empty()) return {};
  const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
  std::string s(n > 0 ? n : 0, '\0');
  if (n > 0) WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), n, nullptr, nullptr);
  return s;
}

LogFile::LogFile(const std::filesystem::path& dir, std::string prefix)
    : path_(dir / L"loader.log"), prefix_(std::move(prefix)) {
  std::error_code ec;
  std::filesystem::create_directories(dir, ec);
}

void LogFile::Write(std::string_view text) const {
  if (path_.empty()) return;
  FILETIME ft;
  GetSystemTimeAsFileTime(&ft);
  const uint64_t ticks = (uint64_t(ft.dwHighDateTime) << 32) | ft.dwLowDateTime;
  const uint64_t unix_ms = (ticks - 116444736000000000ULL) / 10000ULL;
  std::string line = FormatLogLine(unix_ms, prefix_ + std::string(text)) + "\n";
  HANDLE h = CreateFileW(path_.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                         OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (h == INVALID_HANDLE_VALUE) return;
  DWORD n = 0;
  WriteFile(h, line.data(), static_cast<DWORD>(line.size()), &n, nullptr);
  CloseHandle(h);
}

}  // namespace leonida
