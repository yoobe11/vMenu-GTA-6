// SPDX-License-Identifier: GPL-3.0-or-later
// A stand-in core whose CoreStart succeeds, so the integration test can exercise a full
// start / stop / unload / reload cycle. Records each call in <log_dir>\fake.log.
#include <windows.h>

#include <string>

#include "hooks.h"
#include "host.h"

namespace {
std::wstring g_dir;
void Note(const wchar_t* what) {
  if (g_dir.empty()) return;
  HANDLE h = CreateFileW((g_dir + L"\\fake.log").c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE,
                         nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (h == INVALID_HANDLE_VALUE) return;
  std::string s;
  for (const wchar_t* p = what; *p; ++p) s.push_back(static_cast<char>(*p));
  s.push_back('\n');
  DWORD n;
  WriteFile(h, s.data(), static_cast<DWORD>(s.size()), &n, nullptr);
  CloseHandle(h);
}
}  // namespace

BOOL APIENTRY DllMain(HMODULE, DWORD, LPVOID) { return TRUE; }
leonida::HookRegistry g_hooks;

extern "C" __declspec(dllexport) bool CoreStart(const leonida::CoreHost* h) noexcept {
  g_dir = h->log_dir;
  Note(L"start");
  if (GetFileAttributesW((g_dir + L"\\fail.flag").c_str()) != INVALID_FILE_ATTRIBUTES) {
    // Install a fake hook, then fail: the contract says CoreStart removes it before returning false.
    g_hooks.Add("fake", [] { Note(L"hook-removed"); });
    Note(L"hook-installed");
    g_hooks.RemoveAll();
    return false;
  }
  return true;
}
extern "C" __declspec(dllexport) bool CoreStop() noexcept {
  Note(L"stop");
  if (GetFileAttributesW((g_dir + L"\\throw.flag").c_str()) != INVALID_FILE_ATTRIBUTES) {
    // A hook whose removal throws: CoreStop must report failure so the loader keeps the module.
    leonida::HookRegistry r;
    r.Add("stuck", [] { throw 1; });
    return r.RemoveAll();
  }
  return true;
}
