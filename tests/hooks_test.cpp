// SPDX-License-Identifier: GPL-3.0-or-later
#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "hooks.h"

using namespace leonida;

TEST(Hooks, RemoveAllRunsInReverseOrderAndEmptiesRegistry) {
  HookRegistry reg;
  std::vector<std::string> order;
  reg.Add("a", [&] { order.push_back("a"); });
  reg.Add("b", [&] { order.push_back("b"); });
  reg.Add("c", [&] { order.push_back("c"); });
  EXPECT_EQ(reg.Count(), 3u);
  reg.RemoveAll();
  EXPECT_EQ(order, (std::vector<std::string>{"c", "b", "a"}));
  EXPECT_EQ(reg.Count(), 0u);
  reg.RemoveAll();  // idempotent
  EXPECT_EQ(order.size(), 3u);
}

TEST(Hooks, ThrowingRemoverDoesNotStopTheRest) {
  HookRegistry reg;
  int ran = 0;
  reg.Add("a", [&] { ++ran; });
  reg.Add("bad", [] { throw 1; });
  reg.Add("c", [&] { ++ran; });
  EXPECT_FALSE(reg.RemoveAll());
  EXPECT_EQ(ran, 2);
  EXPECT_EQ(reg.Count(), 1u);  // the failed hook stays registered; it may still be installed
}
