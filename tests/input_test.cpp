// SPDX-License-Identifier: GPL-3.0-or-later
#include <gtest/gtest.h>

#include <filesystem>
#include <mutex>

#include <windows.h>

#include "input.h"

using namespace leonida;

// The keyboard hook thread posts WM_QUIT right after startup: must neither hang nor fail.
TEST(InputInstall, InstallThenImmediateRemoveDoesNotHang) {
  const auto dir = std::filesystem::temp_directory_path() / "leonida-input-test";
  std::filesystem::create_directories(dir);
  for (int i = 0; i < 25; ++i) {
    HookRegistry hooks;
    std::mutex m;
    ASSERT_TRUE(InstallInput(LogFile(dir), dir, hooks, m));
    EXPECT_FALSE(InstallInput(LogFile(dir), dir, hooks, m));  // a second install is refused
    EXPECT_TRUE(hooks.RemoveAll());
    EXPECT_FALSE(MenuOpen());
  }
}

// Security review (Task 10a): XInput is loaded from System32 only, never from the game's folder or the
// current directory (DLL search-order planting).
TEST(InputXInput, SystemDllLoaderIgnoresTheApplicationFolder) {
  wchar_t exe[MAX_PATH] = {};
  ASSERT_GT(GetModuleFileNameW(nullptr, exe, MAX_PATH), 0u);
  const std::filesystem::path fake(LEONIDA_FAKE_CORE_DLL);
  if (std::filesystem::path(exe).parent_path() != fake.parent_path()) GTEST_SKIP() << "fake core not beside the exe";
  // A DLL that sits only next to the executable: the default search finds it ...
  HMODULE plain = LoadLibraryW(fake.filename().c_str());
  ASSERT_NE(plain, nullptr);
  FreeLibrary(plain);
  // ... the System32-only loader does not.
  EXPECT_EQ(LoadSystemDll(fake.filename().c_str()), nullptr);
  void* xinput = LoadSystemDll(L"xinput1_4.dll");  // Windows 10+ ships it in System32
  EXPECT_NE(xinput, nullptr);
  if (xinput) FreeLibrary(static_cast<HMODULE>(xinput));
}
