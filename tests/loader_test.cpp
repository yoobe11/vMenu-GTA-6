// SPDX-License-Identifier: GPL-3.0-or-later
// Windows integration: drives LoaderRuntime against the real built DLLs, in a temp dir.
#include <gtest/gtest.h>
#include <windows.h>

#include <filesystem>
#include <fstream>
#include <sstream>

#include "runtime.h"

namespace fs = std::filesystem;
using namespace leonida;
using R = ReloadManager::Result;

namespace {

struct Sandbox {
  fs::path root, data, live, src;
  explicit Sandbox(const char* dll, const wchar_t* suffix = L"") {
    root = fs::temp_directory_path() /
           (L"leonida-test-" + std::to_wstring(GetCurrentProcessId()) + L"-" + fs::path(dll).wstring() + suffix);
    fs::remove_all(root);
    data = root / "mods" / "yoobe";
    live = root / "live";
    fs::create_directories(data);
    src = data / "yoobe-core.dll";
    fs::copy_file(dll == std::string("real") ? LEONIDA_CORE_DLL : LEONIDA_FAKE_CORE_DLL, src);
  }
  ~Sandbox() {
    std::error_code ec;  // a deliberately leaked module keeps its file
    fs::remove_all(root, ec);
  }
  HostConfig Cfg() const {
    HostConfig c;
    c.src = src;
    c.data_dir = data;
    c.log_dir = data;
    c.live_dir = live;
    c.game_wait_ms = 0;
    c.settle_ms = 30;
    return c;
  }
  std::string Read(const char* name) const {
    std::ifstream f(data / name, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
  }
  int LiveCopies() const {
    int n = 0;
    for (auto& e : fs::directory_iterator(live))
      if (e.path().filename().string().rfind("core-", 0) == 0) ++n;
    return n;
  }
  void Touch() const {  // new write time, same bytes
    HANDLE h = CreateFileW(src.c_str(), FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                           OPEN_EXISTING, 0, nullptr);
    FILETIME ft;
    GetSystemTimeAsFileTime(&ft);
    ULARGE_INTEGER u{};
    u.LowPart = ft.dwLowDateTime;
    u.HighPart = ft.dwHighDateTime;
    u.QuadPart += 50000000;  // +5 s so it differs even on coarse timestamps
    ft.dwLowDateTime = u.LowPart;
    ft.dwHighDateTime = u.HighPart;
    SetFileTime(h, nullptr, nullptr, &ft);
    CloseHandle(h);
  }
};

bool Has(const std::string& hay, const char* needle) { return hay.find(needle) != std::string::npos; }

}  // namespace

TEST(LoaderIntegration, RealCoreRefusesWithoutGameAndLogsNotSupported) {
  Sandbox sb("real");
  LoaderRuntime rt(sb.Cfg());
  EXPECT_EQ(rt.Tick(), R::Failed);
  EXPECT_FALSE(rt.running());
  const std::string log = sb.Read("loader.log");
  EXPECT_TRUE(Has(log, "GTA VI unknown is not supported, nothing was changed")) << log;
  EXPECT_TRUE(Has(log, "loader: core #1 not started")) << log;
  EXPECT_EQ(sb.LiveCopies(), 0);  // the refused copy is cleaned up
}

TEST(LoaderIntegration, RewritingTheSourceTriggersExactlyOneReload) {
  Sandbox sb("real");
  LoaderRuntime rt(sb.Cfg());
  rt.Tick();
  EXPECT_EQ(rt.generation(), 1u);
  EXPECT_EQ(rt.Tick(), R::Unchanged);
  sb.Touch();
  rt.Tick();
  EXPECT_EQ(rt.generation(), 2u);
  EXPECT_EQ(rt.Tick(), R::Unchanged);
  EXPECT_EQ(rt.generation(), 2u);
  // A size change counts too.
  { std::ofstream(sb.src, std::ios::binary | std::ios::app) << '\0'; }
  rt.Tick();
  EXPECT_EQ(rt.generation(), 3u);
}

TEST(LoaderIntegration, FullReloadCycleStopsBeforeUnloadAndKeepsOneLiveCopy) {
  Sandbox sb("fake");
  LoaderRuntime rt(sb.Cfg());
  EXPECT_EQ(rt.Tick(), R::Started);
  EXPECT_TRUE(rt.running());
  EXPECT_EQ(sb.LiveCopies(), 1);
  sb.Touch();
  EXPECT_EQ(rt.Tick(), R::Started);
  EXPECT_EQ(rt.generation(), 2u);
  EXPECT_EQ(sb.LiveCopies(), 1);  // old copy deleted, new one live
  EXPECT_EQ(sb.Read("fake.log"), "start\nstop\nstart\n");
  const std::string log = sb.Read("loader.log");
  EXPECT_TRUE(Has(log, "loader: core #1 started")) << log;
  EXPECT_TRUE(Has(log, "loader: core #2 started")) << log;
  rt.Shutdown();
  EXPECT_EQ(sb.Read("fake.log"), "start\nstop\nstart\nstop\n");
  EXPECT_EQ(sb.LiveCopies(), 0);
}

TEST(LoaderIntegration, BrokenReplacementKeepsOldCoreRunning) {
  Sandbox sb("fake");
  LoaderRuntime rt(sb.Cfg());
  ASSERT_EQ(rt.Tick(), R::Started);
  { std::ofstream(sb.src, std::ios::binary | std::ios::trunc) << "not a dll"; }
  EXPECT_EQ(rt.Tick(), R::KeptOld);
  EXPECT_TRUE(rt.running());
  EXPECT_EQ(sb.Read("fake.log"), "start\n");  // old core was never stopped
  EXPECT_EQ(sb.LiveCopies(), 1);
}

TEST(LoaderIntegration, FailedStartRemovesHooksThenLoaderStopsAndUnloads) {
  Sandbox sb("fake");
  { std::ofstream(sb.data / "fail.flag") << "x"; }
  LoaderRuntime rt(sb.Cfg());
  EXPECT_EQ(rt.Tick(), R::Failed);
  EXPECT_FALSE(rt.running());
  // The core removed its own hook before returning false; the loader then still calls CoreStop.
  EXPECT_EQ(sb.Read("fake.log"), "start\nhook-installed\nhook-removed\nstop\n");
  EXPECT_EQ(sb.LiveCopies(), 0);
}

TEST(LoaderIntegration, NonAsciiPathsWork) {
  Sandbox sb("fake", L"-t\u00e9st-\u4e2d\u6587");
  LoaderRuntime rt(sb.Cfg());
  EXPECT_EQ(rt.Tick(), R::Started);
  sb.Touch();
  EXPECT_EQ(rt.Tick(), R::Started);
  EXPECT_EQ(sb.LiveCopies(), 1);
  const std::string log = sb.Read("loader.log");
  EXPECT_TRUE(Has(log, "loader: watching ")) << log;
  EXPECT_TRUE(Has(log, "t\xC3\xA9st")) << log;  // UTF-8, not truncated or thrown
  EXPECT_TRUE(Has(log, "loader: core #2 started")) << log;
}

TEST(LoaderIntegration, FailedHookRemovalKeepsModuleLoadedAndLogsIt) {
  Sandbox sb("fake");
  LoaderRuntime rt(sb.Cfg());
  ASSERT_EQ(rt.Tick(), R::Started);
  const fs::path first = sb.live / LiveCopyName(GetCurrentProcessId(), 1);
  { std::ofstream(sb.data / "throw.flag") << "x"; }
  sb.Touch();
  EXPECT_EQ(rt.Tick(), R::Started);
  const std::string log = sb.Read("loader.log");
  EXPECT_TRUE(Has(log, "loader: core #1 kept loaded: hook removal failed")) << log;
  EXPECT_NE(GetModuleHandleW(first.c_str()), nullptr);  // leaked, not FreeLibrary'd
  EXPECT_TRUE(fs::exists(first));
}
