// SPDX-License-Identifier: GPL-3.0-or-later
// from worldsmith by worldsmithh (toggles.rs, mission.rs)
// ws2 Task 7: Misc Menu > Missions & cutscenes (Skip cutscenes, Auto-skip checkpoint on fail, Skip checkpoint) over a
// fake queue, a fake clock, a fake invoker and a fake script-task game (fake_task_env.h).
#include <gtest/gtest.h>

#include <bit>
#include <cstdint>
#include <cstring>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "fake_task_env.h"
#include "features.h"
#include "hashes.h"
#include "invoke.h"
#include "missions.h"
#include "registry.h"
#include "script_task.h"

using namespace leonida;
using namespace leonida::features;
using leonida::testing::FakeTaskGame;

// ---- the pure parts ----

TEST(CutsceneSkip, PressesTwoOfEveryTwoAndAHalfSeconds) {
  CutsceneSkip c;
  EXPECT_TRUE(c.Press(true, 10000));
  EXPECT_EQ(c.at, 10000u);
  EXPECT_TRUE(c.Press(true, 11999));
  EXPECT_FALSE(c.Press(true, 12000));
  EXPECT_FALSE(c.Press(true, 12499));
  EXPECT_TRUE(c.Press(true, 12500));
  EXPECT_FALSE(c.Press(false, 13000));
  EXPECT_EQ(c.at, 0u);
  EXPECT_TRUE(c.Press(true, 20000));
  EXPECT_EQ(c.at, 20000u);
}

TEST(FailSkip, ArmsOnFailPressesOnlyWhenFaded) {
  FailSkip f;
  EXPECT_FALSE(f.Step(true, false, 1000).has_value());
  EXPECT_EQ(f.armed, 1000u);
  const auto a = f.Step(false, true, 1100);  // t = 100
  ASSERT_TRUE(a.has_value());
  EXPECT_EQ(a->control, 0);
  EXPECT_EQ(f.armed, 1000u | FailSkip::kFaded);
  EXPECT_FALSE(f.Step(false, true, 1300).has_value());  // t 300: 300 % 500 = 300
  const auto b = f.Step(false, true, 1600);              // t 600: 600 % 500 = 100 < 200
  ASSERT_TRUE(b.has_value());
  EXPECT_EQ(b->control, 2);
  EXPECT_FALSE(f.Step(false, true, 1800).has_value());  // t 800
}

TEST(FailSkip, WindowEndsAfterThirtySeconds) {
  FailSkip f;
  EXPECT_FALSE(f.Step(true, false, 1000).has_value());
  EXPECT_FALSE(f.Step(false, true, 31001).has_value());
  EXPECT_EQ(f.armed, 0u);
}

TEST(FailSkip, NeverPressesWithoutAFail) {
  FailSkip f;
  EXPECT_FALSE(f.Step(false, true, 5000).has_value());
  EXPECT_EQ(f.armed, 0u);
}

// ---- the menu ----

namespace {

constexpr uint64_t kEvent = 0xB73A81DDDB2C9477;
constexpr uint64_t kOne = 0x3F800000;  // 1.0f

struct Recorded {
  uint64_t hash;
  std::vector<uint64_t> slots;
};

struct Game {
  std::vector<Recorded> calls;
  EntityHandle ped{0x11, 0x22};
  bool cutscene = false, dead = false, arrested = false, faded = false;
  uint64_t player = 7;
  // SUBMIT_SCRIPT_EVENT's buffers, copied out while the call runs (the port's buffers live on its stack).
  std::vector<uint8_t> payload;
  std::vector<uint64_t> type_object, bits;
};
Game* g = nullptr;

bool Invoker(uint64_t hash, NativeArgs& args, uint64_t (&ret)[detail::kRetSlots]) noexcept {
  const uint64_t* s = args.slots();
  g->calls.push_back({hash, std::vector<uint64_t>(s, s + args.count())});
  if (hash == kPlayerPedId) {
    ret[0] = g->ped.lo;
    ret[1] = g->ped.hi;
  } else if (hash == hash::GET_PLAYER_INDEX) {
    ret[0] = g->player;
  } else if (hash == hash::IS_CUTSCENE_PLAYING) {
    ret[0] = g->cutscene ? 0xFFFFFF01 : 0xFFFFFF00;  // only the low byte counts
  } else if (hash == hash::IS_PED_DEAD_OR_DYING) {
    ret[0] = g->dead;
  } else if (hash == hash::IS_PLAYER_BEING_ARRESTED) {
    ret[0] = g->arrested;
  } else if (hash == hash::IS_SCREEN_FADED_OUT) {
    ret[0] = g->faded;
  } else if (hash == hash::SUBMIT_SCRIPT_EVENT && args.count() == 3) {
    const auto* p = reinterpret_cast<const uint8_t*>(s[0]);
    g->payload.assign(p, p + hash::kEventPayloadBytes);
    const auto* t = reinterpret_cast<const uint64_t*>(s[1]);
    g->type_object.assign(t, t + 3);
    g->bits.assign(reinterpret_cast<const uint64_t*>(s[2]), reinterpret_cast<const uint64_t*>(s[2]) + 1);
  }
  return true;
}

struct Rig {
  Game game;
  std::vector<std::function<void()>> jobs;
  uint64_t now = 10000;
  std::vector<std::string> log;
  ScriptTasks tasks{[this](std::function<void()> j) { jobs.push_back(std::move(j)); }, [this] { return now; },
                    [this](std::string_view s) { log.emplace_back(s); }};
  FeatureRegistry reg{[this](std::function<void()> j) { jobs.push_back(std::move(j)); }};

  Rig() {
    g = &game;
    SetInvoker(&Invoker);
  }
  ~Rig() {
    SetTaskEnv({});
    SetInvoker(nullptr);
    g = nullptr;
  }
  void Build(bool approved = true) {
    AddMissionsMenu(reg, approved, &tasks, [this] { return now; });
  }
  void Pump() {
    auto run = std::move(jobs);
    jobs.clear();
    for (auto& j : run) j();
  }
  int Id(std::string_view label) const {
    const int id = reg.Find(label, "Missions & cutscenes");
    EXPECT_NE(id, 0) << label;
    return id;
  }
  void Send(int id, bool on) {
    Change c;
    c.id = id;
    c.kind = reg.row(id).kind;
    c.on = on;
    reg.OnChange(c);
    Pump();
  }
  void Tick() { reg.Tick(now); }
  std::vector<Recorded> Of(uint64_t h) const {
    std::vector<Recorded> out;
    for (const auto& c : game.calls)
      if (c.hash == h) out.push_back(c);
    return out;
  }
  bool Logged(std::string_view text) const {
    for (const auto& l : log)
      if (l.find(text) != std::string::npos) return true;
    return false;
  }
};

const std::string kSkipReason =
    "changes saved progress (the mission stage: the save after it records a later stage); waiting for the user's "
    "ruling (docs/worldsmith-parity.md Q4)";
const std::string kFailReason =
    "changes saved progress (the mission stage, through the game's own skip offer on the fail screen); waiting for "
    "the user's ruling (docs/worldsmith-parity.md Q4)";

}  // namespace

TEST(MissionsMenu, SkipCutscenesPressesWhilePlaying) {
  Rig r;
  r.Build();
  const int id = r.Id("Skip cutscenes");
  EXPECT_EQ(r.reg.row(id).config_key, "missionsCutscenesSkipCutscenes");
  EXPECT_EQ(r.reg.row(id).tick_ms, 0u);
  r.Send(id, true);
  r.game.calls.clear();
  r.game.cutscene = true;
  r.Tick();
  ASSERT_EQ(r.game.calls.size(), 2u);
  EXPECT_EQ(r.game.calls[0].hash, hash::IS_CUTSCENE_PLAYING);
  EXPECT_TRUE(r.game.calls[0].slots.empty());
  EXPECT_EQ(r.game.calls[1].hash, hash::SET_CONTROL_VALUE_NEXT_FRAME);
  EXPECT_EQ(r.game.calls[1].slots, (std::vector<uint64_t>{0, 0xCDC4E4E9, kOne}));
  // 2 of every 2.5 s, counted from the first tick that saw the cutscene.
  r.game.calls.clear();
  r.now += 2100;
  r.Tick();
  EXPECT_TRUE(r.Of(hash::SET_CONTROL_VALUE_NEXT_FRAME).empty());
  r.game.cutscene = false;
  r.game.calls.clear();
  r.now += 1000;
  r.Tick();
  EXPECT_EQ(r.Of(hash::IS_CUTSCENE_PLAYING).size(), 1u);
  EXPECT_TRUE(r.Of(hash::SET_CONTROL_VALUE_NEXT_FRAME).empty());
}

TEST(MissionsMenu, AutoSkipPressesTheMenuOptionAfterADeathAndFade) {
  Rig r;
  r.Build(true);
  const int id = r.Id("Auto-skip checkpoint on fail");
  ASSERT_TRUE(r.reg.row(id).available());
  EXPECT_EQ(r.reg.row(id).config_key, "missionsCutscenesAutoSkipCheckpointOnFail");
  EXPECT_EQ(r.reg.row(id).tick_ms, 0u);
  r.Send(id, true);
  r.game.calls.clear();
  r.Tick();  // alive, not arrested: nothing armed
  EXPECT_EQ(r.Of(hash::IS_PED_DEAD_OR_DYING).size(), 1u);
  EXPECT_EQ(r.Of(hash::IS_PED_DEAD_OR_DYING)[0].slots, (std::vector<uint64_t>{0x11, 0x22, 1}));
  EXPECT_EQ(r.Of(hash::IS_PLAYER_BEING_ARRESTED).size(), 1u);
  EXPECT_EQ(r.Of(hash::IS_PLAYER_BEING_ARRESTED)[0].slots, (std::vector<uint64_t>{0x11, 0x22, 1}));
  EXPECT_TRUE(r.Of(hash::SET_CONTROL_VALUE_NEXT_FRAME).empty());
  r.game.dead = true;
  r.Tick();  // armed at 10000
  EXPECT_TRUE(r.Of(hash::SET_CONTROL_VALUE_NEXT_FRAME).empty());
  EXPECT_TRUE(r.Logged("auto-skip armed"));
  r.now += 100;
  r.Tick();  // armed, not faded yet
  EXPECT_TRUE(r.Of(hash::SET_CONTROL_VALUE_NEXT_FRAME).empty());
  r.game.faded = true;
  r.game.calls.clear();
  r.now += 50;  // t = 150
  r.Tick();
  const auto press = r.Of(hash::SET_CONTROL_VALUE_NEXT_FRAME);
  ASSERT_EQ(press.size(), 1u);
  EXPECT_EQ(press[0].slots, (std::vector<uint64_t>{0, 0xFBD7B3E6, kOne}));
  // Off clears the window: on again with a faded screen and no fail, nothing is pressed.
  r.Send(id, false);
  r.game.dead = false;
  r.Send(id, true);
  r.game.calls.clear();
  r.now += 500;
  r.Tick();
  EXPECT_TRUE(r.Of(hash::SET_CONTROL_VALUE_NEXT_FRAME).empty());
}

TEST(MissionsMenu, SkipCheckpointSubmitsOnTheOwnerThread) {
  Rig r;
  FakeTaskGame tg{kEvent};
  tg.P32(0x70088 + hash::kEventRecordId, 0xABCD1234);
  uint16_t size = 0x1a0;
  tg.Put(0x70088 + hash::kEventRecordSize, &size, sizeof size);
  SetTaskEnv(tg.Env());
  r.Build(true);
  const int id = r.Id("Skip checkpoint");
  ASSERT_TRUE(r.reg.row(id).available());
  EXPECT_EQ(r.reg.row(id).kind, ItemKind::Action);
  EXPECT_TRUE(r.reg.row(id).config_key.empty());
  r.Send(id, false);  // the action runs: OnOwner queues its step
  EXPECT_TRUE(r.Of(hash::SUBMIT_SCRIPT_EVENT).empty());
  r.Pump();
  const auto sub = r.Of(hash::SUBMIT_SCRIPT_EVENT);
  ASSERT_EQ(sub.size(), 1u);
  ASSERT_EQ(sub[0].slots.size(), 3u);
  ASSERT_EQ(r.game.payload.size(), 0x1b0u);
  uint64_t first = 0;
  std::memcpy(&first, r.game.payload.data(), 8);
  EXPECT_EQ(first, 4u);
  for (size_t i = 8; i < 0x1b0; ++i) EXPECT_EQ(r.game.payload[i], 0) << i;
  ASSERT_EQ(r.game.type_object.size(), 3u);
  EXPECT_EQ(r.game.type_object[0], 0u);
  EXPECT_EQ(r.game.type_object[1], 0u);
  EXPECT_EQ(r.game.type_object[2], 0x70088u);
  ASSERT_EQ(r.game.bits.size(), 1u);
  EXPECT_EQ(r.game.bits[0], 1ull << 7);
  EXPECT_TRUE(r.Logged("missions: skip sent (record 0x70088, id 0xabcd1234, size 416)"));
  EXPECT_TRUE(r.jobs.empty());
}

TEST(MissionsMenu, SkipCheckpointMissedSendsNothing) {
  Rig r;
  FakeTaskGame tg{0x9999};  // the running script program owns no mission event
  SetTaskEnv(tg.Env());
  r.Build(true);
  r.Send(r.Id("Skip checkpoint"), false);
  r.Pump();
  EXPECT_FALSE(r.jobs.empty());  // still waiting for an owner
  r.now += 5001;
  r.Pump();
  EXPECT_TRUE(r.Of(hash::SUBMIT_SCRIPT_EVENT).empty());
  EXPECT_TRUE(r.Logged("missions: no mission script owns the event (no mission running?)"));
  EXPECT_TRUE(r.jobs.empty());
}

TEST(MissionsMenu, RowsAndGates) {
  {
    Rig r;
    FakeTaskGame tg{kEvent};
    SetTaskEnv(tg.Env());
    r.Build(true);
    std::vector<std::string> labels;
    for (int id = 1; id <= int(r.reg.size()); ++id) {
      const RowSpec& s = r.reg.row(id);
      EXPECT_EQ(s.path, (std::vector<std::string>{"Misc Menu", "Missions & cutscenes"}));
      labels.push_back(s.label);
      EXPECT_TRUE(s.available()) << s.label;
    }
    EXPECT_EQ(labels, (std::vector<std::string>{"Skip cutscenes", "Auto-skip checkpoint on fail", "Skip checkpoint"}));
  }
  {
    Rig r;  // not approved: the two saved-progress rows are greyed with the reason
    FakeTaskGame tg{kEvent};
    SetTaskEnv(tg.Env());
    r.Build(false);
    EXPECT_TRUE(r.reg.row(r.Id("Skip cutscenes")).available());
    EXPECT_EQ(r.reg.row(r.Id("Auto-skip checkpoint on fail")).unavailable, kFailReason);
    EXPECT_EQ(r.reg.row(r.Id("Skip checkpoint")).unavailable, kSkipReason);
  }
  {
    Rig r;  // no script tasks: Skip checkpoint is greyed
    SetTaskEnv({});
    r.Build(true);
    EXPECT_TRUE(r.reg.row(r.Id("Skip cutscenes")).available());
    EXPECT_TRUE(r.reg.row(r.Id("Auto-skip checkpoint on fail")).available());
    EXPECT_EQ(r.reg.row(r.Id("Skip checkpoint")).unavailable, std::string(kNoScriptTask));
  }
}

TEST(MissionsMenu, ResetAllStopsPressing) {
  Rig r;
  r.Build(true);
  r.Send(r.Id("Skip cutscenes"), true);
  r.Send(r.Id("Auto-skip checkpoint on fail"), true);
  r.game.cutscene = r.game.dead = true;
  r.Tick();
  r.game.faded = true;
  r.now += 10;
  r.Tick();
  ASSERT_FALSE(r.Of(hash::SET_CONTROL_VALUE_NEXT_FRAME).empty());
  r.reg.ResetAll();
  r.game.calls.clear();
  r.now += 2500;
  r.Tick();
  EXPECT_TRUE(r.Of(hash::SET_CONTROL_VALUE_NEXT_FRAME).empty());
  EXPECT_FALSE(r.reg.IsTicking(r.Id("Skip cutscenes")));
  EXPECT_FALSE(r.reg.IsTicking(r.Id("Auto-skip checkpoint on fail")));
}

TEST(MissionsMenu, TheProcessRegistryHasThePage) {
  EXPECT_NE(Features().Find("Skip checkpoint", "Missions & cutscenes"), 0);
}
