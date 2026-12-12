// SPDX-License-Identifier: GPL-3.0-or-later
#include <gtest/gtest.h>

#include <functional>
#include <string>
#include <vector>

#include "reload.h"

using namespace leonida;

TEST(Reload, LiveCopyName) {
  EXPECT_EQ(LiveCopyName(1234, 1), "core-1234-1.dll");
  EXPECT_EQ(LiveCopyName(7, 12), "core-7-12.dll");
}

TEST(Reload, ChangeDetectionByWriteTimeAndSize) {
  FileStamp a{100, 10};
  EXPECT_FALSE(StampChanged(a, FileStamp{100, 10}));
  EXPECT_TRUE(StampChanged(a, FileStamp{101, 10}));
  EXPECT_TRUE(StampChanged(a, FileStamp{100, 11}));
}

namespace {
struct FakeOps : CoreOps {
  std::vector<std::string> calls;
  bool prepare_ok = true, start_ok = true;
  std::function<void()> during_prepare;
  bool Prepare(unsigned gen) override {
    calls.push_back("prepare" + std::to_string(gen));
    if (during_prepare) during_prepare();
    return prepare_ok;
  }
  void StopCurrent() override { calls.push_back("stop"); }
  void UnloadCurrent() override { calls.push_back("unload"); }
  bool StartPrepared() override {
    calls.push_back("start");
    return start_ok;
  }
};
using R = ReloadManager::Result;
}  // namespace

TEST(Reload, FirstPollLoadsGenerationOne) {
  FakeOps ops;
  ReloadManager m(ops);
  EXPECT_EQ(m.Poll({1, 1}), R::Started);
  EXPECT_EQ(ops.calls, (std::vector<std::string>{"prepare1", "start"}));
  EXPECT_EQ(m.generation(), 1u);
  EXPECT_TRUE(m.running());
}

TEST(Reload, UnchangedStampDoesNothing) {
  FakeOps ops;
  ReloadManager m(ops);
  m.Poll({1, 1});
  ops.calls.clear();
  EXPECT_EQ(m.Poll({1, 1}), R::Unchanged);
  EXPECT_TRUE(ops.calls.empty());
}

TEST(Reload, ReloadStopsBeforeUnloadBeforeStart) {
  FakeOps ops;
  ReloadManager m(ops);
  m.Poll({1, 1});
  ops.calls.clear();
  EXPECT_EQ(m.Poll({2, 1}), R::Started);
  EXPECT_EQ(ops.calls, (std::vector<std::string>{"prepare2", "stop", "unload", "start"}));
  EXPECT_EQ(m.generation(), 2u);
}

TEST(Reload, NoReloadWhileOneIsInProgress) {
  FakeOps ops;
  ReloadManager m(ops);
  m.Poll({1, 1});
  ops.calls.clear();
  R inner = R::Started;
  ops.during_prepare = [&] { inner = m.Poll({3, 1}); };
  EXPECT_EQ(m.Poll({2, 1}), R::Started);
  EXPECT_EQ(inner, R::Busy);
  EXPECT_EQ(m.generation(), 2u);
}

TEST(Reload, FailedLoadKeepsOldCore) {
  FakeOps ops;
  ReloadManager m(ops);
  m.Poll({1, 1});
  ops.calls.clear();
  ops.prepare_ok = false;
  EXPECT_EQ(m.Poll({2, 1}), R::KeptOld);
  EXPECT_EQ(ops.calls, (std::vector<std::string>{"prepare2"}));  // old never stopped
  EXPECT_TRUE(m.running());
  // same bad stamp is not retried in a loop
  ops.calls.clear();
  EXPECT_EQ(m.Poll({2, 1}), R::Unchanged);
  EXPECT_TRUE(ops.calls.empty());
  // a newer write retries
  ops.prepare_ok = true;
  EXPECT_EQ(m.Poll({3, 1}), R::Started);
}

TEST(Reload, CoreStartFalseLeavesNothingRunning) {
  FakeOps ops;
  ops.start_ok = false;
  ReloadManager m(ops);
  EXPECT_EQ(m.Poll({1, 1}), R::Failed);
  EXPECT_FALSE(m.running());
  ops.calls.clear();
  m.Shutdown();
  EXPECT_TRUE(ops.calls.empty());  // nothing to stop
}

TEST(Reload, ShutdownStopsThenUnloads) {
  FakeOps ops;
  ReloadManager m(ops);
  m.Poll({1, 1});
  ops.calls.clear();
  m.Shutdown();
  EXPECT_EQ(ops.calls, (std::vector<std::string>{"stop", "unload"}));
  EXPECT_FALSE(m.running());
}

TEST(Reload, NeedsReloadMirrorsPoll) {
  FakeOps ops;
  ReloadManager m(ops);
  EXPECT_TRUE(m.NeedsReload({1, 1}));
  m.Poll({1, 1});
  EXPECT_FALSE(m.NeedsReload({1, 1}));
  EXPECT_TRUE(m.NeedsReload({1, 2}));
}
