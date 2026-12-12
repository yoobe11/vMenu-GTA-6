// SPDX-License-Identifier: GPL-3.0-or-later
// Final review M1 / M9: CoreStop's order. The overlay and input go first, so nothing can queue a change once the
// reset has begun; then the reset; then the script bridge; then the spooner and script tasks forget their work.
#include <gtest/gtest.h>
#include <windows.h>

#include <filesystem>
#include <mutex>
#include <string>
#include <vector>

#include "core_stop.h"
#include "hooks.h"
#include "input.h"
#include "log.h"
#include "overlay.h"

using namespace leonida;

namespace {
struct Rig {
  HookRegistry hooks;
  std::vector<std::string> order;
  StopSteps steps;
  // The hooks as CoreStart adds them: the bridge first, then input, then the overlay.
  Rig() {
    hooks.Add("script bridge", [this] { order.push_back("script bridge"); });
    hooks.Add(kInputHook, [this] { order.push_back("input"); });
    hooks.Add(kOverlayHook, [this] { order.push_back("menu-overlay"); });
    steps.reset = [this] { order.push_back("reset"); };
    steps.forget = [this] { order.push_back("forget"); };
  }
};
}  // namespace

TEST(CoreStop, TheOverlayAndInputGoBeforeTheResetAndTheBridgeAfterIt) {
  Rig r;
  EXPECT_TRUE(StopInOrder(r.hooks, r.steps));
  EXPECT_EQ(r.order, (std::vector<std::string>{"menu-overlay", "input", "reset", "script bridge", "forget"}));
  EXPECT_EQ(r.hooks.Count(), 0u);
}

TEST(CoreStop, ACoreThatNeverStartedHasNoReset) {
  Rig r;
  r.steps.reset = nullptr;
  EXPECT_TRUE(StopInOrder(r.hooks, r.steps));
  EXPECT_EQ(r.order, (std::vector<std::string>{"menu-overlay", "input", "script bridge", "forget"}));
}

TEST(CoreStop, AHookLeftInKeepsTheCoreAndForgetsNothing) {
  Rig r;
  r.hooks.Add("stuck", [] { throw 1; });
  EXPECT_FALSE(StopInOrder(r.hooks, r.steps));
  EXPECT_EQ(r.order, (std::vector<std::string>{"menu-overlay", "input", "reset", "script bridge"}));
  EXPECT_EQ(r.hooks.Count(), 1u);  // retried by the loader's next CoreStop
}

TEST(CoreStop, AnOverlayThatCannotBeRemovedIsRetriedAndKeepsTheCore) {
  HookRegistry hooks;
  std::vector<std::string> order;
  int tries = 0;
  hooks.Add("script bridge", [&] { order.push_back("script bridge"); });
  hooks.Add(kOverlayHook, [&] {
    ++tries;
    throw 1;
  });
  StopSteps steps;
  steps.reset = [&] { order.push_back("reset"); };
  steps.forget = [&] { order.push_back("forget"); };
  EXPECT_FALSE(StopInOrder(hooks, steps));
  EXPECT_EQ(tries, 2);  // first, then again with the rest
  EXPECT_EQ(order, (std::vector<std::string>{"reset", "script bridge"}));
  EXPECT_EQ(hooks.Count(), 1u);
}

TEST(Hooks, RemoveByNameRunsOnlyThatRemover) {
  HookRegistry reg;
  std::vector<std::string> order;
  reg.Add("a", [&] { order.push_back("a"); });
  reg.Add("b", [&] { order.push_back("b"); });
  reg.Add("c", [&] { order.push_back("c"); });
  EXPECT_TRUE(reg.Remove("b"));
  EXPECT_EQ(order, (std::vector<std::string>{"b"}));
  EXPECT_TRUE(reg.Remove("b"));  // none left: nothing runs
  EXPECT_TRUE(reg.Remove("absent"));
  EXPECT_EQ(reg.Count(), 2u);
  EXPECT_TRUE(reg.RemoveAll());
  EXPECT_EQ(order, (std::vector<std::string>{"b", "c", "a"}));
}

TEST(Hooks, RemoveByNameKeepsARemoverThatThrows) {
  HookRegistry reg;
  reg.Add("a", [] {});
  reg.Add("bad", [] { throw 1; });
  EXPECT_FALSE(reg.Remove("bad"));
  EXPECT_EQ(reg.Count(), 2u);
}

// With the real overlay and input: when the reset begins, the overlay thread (the only caller of
// FeatureRegistry::OnChange / ApplyFromFile and of the XML pages' sends; the input only feeds it key edges) has left
// its loop and been joined, so no change can be queued after the reset began. The bridge is still in for the
// reset's Pump.
TEST(CoreStop, WithTheRealOverlayAndInputNothingCanQueueAChangeOnceTheResetBegins) {
  const auto dir = std::filesystem::temp_directory_path() / "leonida-core-stop-test";
  std::filesystem::create_directories(dir);
  HookRegistry hooks;
  std::mutex m;
  std::vector<std::string> order;
  hooks.Add("script bridge", [&] { order.push_back("script bridge"); });
  ASSERT_TRUE(InstallInput(LogFile(dir), dir, hooks, m));
  ASSERT_TRUE(InstallMenuOverlay(LogFile(dir), dir, hooks, m));
  const HWND window = static_cast<HWND>(MenuOverlayWindow());
  ASSERT_NE(window, nullptr);
  bool overlay_gone = false;
  StopSteps steps;
  steps.reset = [&] {
    order.push_back("reset");
    overlay_gone = MenuOverlayWindow() == nullptr && !IsWindow(window) && !MenuVisible();
  };
  steps.forget = [&] { order.push_back("forget"); };
  EXPECT_TRUE(StopInOrder(hooks, steps));
  EXPECT_TRUE(overlay_gone);
  EXPECT_EQ(order, (std::vector<std::string>{"reset", "script bridge", "forget"}));
}
