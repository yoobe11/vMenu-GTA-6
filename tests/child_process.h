// SPDX-License-Identifier: GPL-3.0-or-later
// Tests that need a second process run this test program again with one test (a DISABLED_ one) selected and an
// environment variable telling it what to do.
#pragma once
#include <windows.h>

#include <optional>
#include <string>

namespace leonida::test {

// Starts this program with --gtest_filter=<test> (disabled tests included) and var=value in its environment.
// Returns the process handle (the caller closes it), or nullptr.
inline HANDLE StartChildTest(const wchar_t* test, const wchar_t* var, const std::wstring& value) {
  wchar_t exe[MAX_PATH] = {};
  if (GetModuleFileNameW(nullptr, exe, MAX_PATH) == 0) return nullptr;
  std::wstring cmd = L"\"" + std::wstring(exe) + L"\" --gtest_also_run_disabled_tests --gtest_filter=" + test;
  if (!SetEnvironmentVariableW(var, value.c_str())) return nullptr;
  STARTUPINFOW si{sizeof si};
  PROCESS_INFORMATION pi{};
  const BOOL created =
      CreateProcessW(exe, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
  SetEnvironmentVariableW(var, nullptr);
  if (!created) return nullptr;
  CloseHandle(pi.hThread);
  return pi.hProcess;
}

// The child's exit code; nullopt (and the child is ended) if it has not exited within ms.
inline std::optional<DWORD> WaitChild(HANDLE process, DWORD ms) {
  if (WaitForSingleObject(process, ms) != WAIT_OBJECT_0) {
    TerminateProcess(process, 1);
    WaitForSingleObject(process, 5000);
    return std::nullopt;
  }
  DWORD code = 1;
  GetExitCodeProcess(process, &code);
  return code;
}

// The value of var in this process, or "" (the child tests skip themselves when it is not set).
inline std::wstring ChildVar(const wchar_t* var) {
  wchar_t buf[1024] = {};
  const DWORD n = GetEnvironmentVariableW(var, buf, 1024);
  return n > 0 && n < 1024 ? std::wstring(buf, n) : std::wstring();
}

}  // namespace leonida::test
