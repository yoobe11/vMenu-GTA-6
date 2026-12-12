// SPDX-License-Identifier: GPL-3.0-or-later
#include <gtest/gtest.h>

#include <bit>
#include <string>
#include <thread>
#include <vector>

#include "native_queue.h"
#include "natives.h"

using namespace leonida;

TEST(NativeQueue, NativeQueue_RunsOnlyWhenPumped) {
  NativeQueue q;
  std::vector<int> ran;
  q.Enqueue([&] { ran.push_back(1); });
  q.Enqueue([&] { ran.push_back(2); });
  q.Enqueue([&] { ran.push_back(3); });
  EXPECT_TRUE(ran.empty());  // nothing runs until Pump
  EXPECT_EQ(q.Size(), 3u);
  q.Pump();
  EXPECT_EQ(ran, (std::vector<int>{1, 2, 3}));  // FIFO
  q.Pump();
  EXPECT_EQ(ran.size(), 3u);  // once
  EXPECT_EQ(q.Size(), 0u);
}

TEST(NativeQueue, WorkQueuedDuringPumpWaitsForNextPump) {
  NativeQueue q;
  std::vector<int> ran;
  q.Enqueue([&] {
    ran.push_back(1);
    q.Enqueue([&] { ran.push_back(2); });
  });
  q.Pump();
  EXPECT_EQ(ran, (std::vector<int>{1}));
  q.Pump();
  EXPECT_EQ(ran, (std::vector<int>{1, 2}));
}

TEST(NativeQueue, ThrowingJobIsLoggedAndOthersStillRun) {
  NativeQueue q;
  std::vector<std::string> log;
  SetNativeLogSink([&](std::string_view s) { log.emplace_back(s); });
  int ran = 0;
  q.Enqueue([] { throw 1; });
  q.Enqueue([&] { ++ran; });
  q.Pump();
  SetNativeLogSink({});
  EXPECT_EQ(ran, 1);
  ASSERT_EQ(log.size(), 1u);
  EXPECT_NE(log[0].find("threw"), std::string::npos);
}

TEST(NativeQueue, InScriptPumpOnlyInsidePump) {
  NativeQueue q;
  bool inside = false;
  q.Enqueue([&] { inside = InScriptPump(); });
  EXPECT_FALSE(InScriptPump());
  q.Pump();
  EXPECT_TRUE(inside);
  EXPECT_FALSE(InScriptPump());
}

// --- Ctx packing ---

TEST(NativeArgs, PackZeroArgs) {
  NativeArgs a;
  EXPECT_EQ(a.count(), 0);
  EXPECT_FALSE(a.overflow());
}

TEST(NativeArgs, PackOneArg) {
  NativeArgs a;
  a.Push(int32_t{-1});
  ASSERT_EQ(a.count(), 1);
  EXPECT_EQ(a.slots()[0], 0xFFFFFFFFFFFFFFFFull);  // sign-extended
  NativeArgs b;
  b.Push(uint32_t{0xFFFFFFFF});
  EXPECT_EQ(b.slots()[0], 0xFFFFFFFFull);  // zero-extended
}

TEST(NativeArgs, PackThreeArgs) {
  NativeArgs a;
  a.Push(true);
  a.Push(1.5f);
  a.Push(uint64_t{0x1122334455667788});
  ASSERT_EQ(a.count(), 3);
  EXPECT_EQ(a.slots()[0], 1u);
  EXPECT_EQ(a.slots()[1], uint64_t{std::bit_cast<uint32_t>(1.5f)});
  EXPECT_EQ(a.slots()[2], 0x1122334455667788ull);
}

TEST(NativeArgs, EntityHandleTakesTwoSlots) {
  // GET_ENTITY_COORDS(handle, alive): argc 3 on this build (Part B).
  NativeArgs a;
  a.Push(EntityHandle{0xAAAA, 0xBBBB});
  a.Push(0);
  ASSERT_EQ(a.count(), 3);
  EXPECT_EQ(a.slots()[0], 0xAAAAu);
  EXPECT_EQ(a.slots()[1], 0xBBBBu);
  EXPECT_EQ(a.slots()[2], 0u);
}

TEST(NativeArgs, Vector3PacksLikeWorldsmith) {
  NativeArgs a;
  a.Push(Vector3{1.0f, 2.0f, 3.0f});
  ASSERT_EQ(a.count(), 2);
  EXPECT_EQ(a.slots()[0], uint64_t{std::bit_cast<uint32_t>(1.0f)} | (uint64_t{std::bit_cast<uint32_t>(2.0f)} << 32));
  EXPECT_EQ(a.slots()[1], uint64_t{std::bit_cast<uint32_t>(3.0f)});
}

TEST(NativeArgs, OverflowIsFlagged) {
  NativeArgs a;
  for (int i = 0; i < 33; ++i) a.Push(i);
  EXPECT_EQ(a.count(), 32);
  EXPECT_TRUE(a.overflow());
}

// --- Invoke through a fake handler ---

namespace {
NativeCtx g_seen{};
std::vector<uint64_t> g_seen_args;
int g_calls = 0;

void FakeCoords(NativeCtx* c) {
  ++g_calls;
  g_seen = *c;
  g_seen_args.assign(c->args, c->args + c->argc);
  c->ret[0] = uint64_t{std::bit_cast<uint32_t>(10.5f)} | (uint64_t{std::bit_cast<uint32_t>(-20.25f)} << 32);
  c->ret[1] = uint64_t{std::bit_cast<uint32_t>(30.0f)};
}

void FakePed(NativeCtx* c) {
  ++g_calls;
  g_seen = *c;
  c->ret[0] = 0x1234;
  c->ret[1] = 0x5678;
}

struct TableScope {
  TableScope() {
    g_calls = 0;
    SetNativeTable({{kGetEntityCoords, &FakeCoords}, {kPlayerPedId, &FakePed}});
  }
  ~TableScope() { ClearNativeTable(); }
};
}  // namespace

TEST(Invoke, PacksCtxAndUnpacksReturnInsidePump) {
  TableScope t;
  NativeQueue q;
  EntityHandle ped;
  Vector3 at;
  q.Enqueue([&] {
    ped = Invoke<EntityHandle>(kPlayerPedId);
    EXPECT_EQ(g_seen.argc, 0);
    EXPECT_EQ(g_seen.retc, 4);
    at = Invoke<Vector3>(kGetEntityCoords, ped, 0);
  });
  q.Pump();
  EXPECT_EQ(g_calls, 2);
  EXPECT_EQ(ped, (EntityHandle{0x1234, 0x5678}));
  EXPECT_EQ(g_seen.argc, 3);
  EXPECT_EQ(g_seen.retc, 4);
  EXPECT_EQ(g_seen_args, (std::vector<uint64_t>{0x1234, 0x5678, 0}));
  EXPECT_FLOAT_EQ(at.x, 10.5f);
  EXPECT_FLOAT_EQ(at.y, -20.25f);
  EXPECT_FLOAT_EQ(at.z, 30.0f);
}

#ifdef NDEBUG  // in debug builds the guard is an assert
TEST(Invoke, OffThreadCallIsRefusedAndLogged) {
  TableScope t;
  std::vector<std::string> log;
  SetNativeLogSink([&](std::string_view s) { log.emplace_back(s); });
  const EntityHandle h = Invoke<EntityHandle>(kPlayerPedId);  // not inside Pump
  EntityHandle h2{1, 1};
  std::thread([&] { h2 = Invoke<EntityHandle>(kPlayerPedId); }).join();  // another thread
  SetNativeLogSink({});
  EXPECT_EQ(g_calls, 0);  // the game was never called
  EXPECT_EQ(h, EntityHandle{});
  EXPECT_EQ(h2, EntityHandle{});
  ASSERT_EQ(log.size(), 2u);
  EXPECT_NE(log[0].find("off the script thread"), std::string::npos);
}
#endif

TEST(Invoke, UnknownHashReturnsDefault) {
  TableScope t;
  NativeQueue q;
  std::vector<std::string> log;
  SetNativeLogSink([&](std::string_view s) { log.emplace_back(s); });
  int r = 7;
  q.Enqueue([&] { r = Invoke<int>(0xDEAD); });
  q.Pump();
  SetNativeLogSink({});
  EXPECT_EQ(r, 0);
  ASSERT_EQ(log.size(), 1u);
  EXPECT_NE(log[0].find("unknown native"), std::string::npos);
}

TEST(Invoke, AnUnknownHashIsLoggedOncePerTable) {
  TableScope t;
  NativeQueue q;
  std::vector<std::string> log;
  SetNativeLogSink([&](std::string_view s) { log.emplace_back(s); });
  q.Enqueue([&] {
    for (int i = 0; i < 5; ++i) Invoke(0xBEEF);  // a per-tick feature must not flood the log
    Invoke(0xF00D);
  });
  q.Pump();
  SetNativeLogSink({});
  ASSERT_EQ(log.size(), 2u);
  EXPECT_NE(log[0].find("0xBEEF"), std::string::npos);
  EXPECT_NE(log[1].find("0xF00D"), std::string::npos);
}

TEST(Invoke, FormatPlayerPedLine) {
  EXPECT_EQ(FormatPlayerPedLine({0x1234, 0x5678}, {1.0f, -2.5f, 30.1f}),
            "player ped 0x1234:0x5678 at 1.00 -2.50 30.10");
}
