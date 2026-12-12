// SPDX-License-Identifier: GPL-3.0-or-later
// Task 8f1: the Player Model, Stats, Wanted Level and Consumables menus, over a fake queue, a fake
// invoker and the fake script-task game. Worldsmith (worldsmith by worldsmithh, GPL-3.0-or-later) is
// the source of every native and argument order checked here.
#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <bit>
#include <chrono>
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "consumables.h"
#include "fake_task_env.h"
#include "features.h"
#include "hashes.h"
#include "invoke.h"
#include "joaat.h"
#include "leonida_tables/models.h"
#include "log.h"
#include "natives.h"
#include "player_model.h"
#include "registry.h"
#include "script_task.h"
#include "soft_swap.h"
#include "mask_world.h"
#include "soft_swap_world.h"
#include "xml_community.h"
#include "stats.h"
#include "wanted.h"
#include "wanted_logic.h"

using namespace leonida;
using namespace leonida::features;
using leonida::testing::FakeTaskGame;

namespace {

struct Recorded {
  uint64_t hash;
  std::vector<uint64_t> slots;
  EntityHandle pointee;  // DELETE_PED: the handle its pointer argument pointed at, at call time
};

struct Game {
  std::vector<Recorded> calls;
  EntityHandle me{0x11, 0x22};
  uint64_t player_index = 0xDEAD'0000'0007;  // only the low 32 bits are the player (M8)
  Vector3 coords{100, 200, 30};
  std::deque<std::optional<float>> ground;  // GET_GROUND_Z_AND_NORMAL answers (empty: no hit)
  bool switching = false, char_switching = false, cutscene = false, faded = false;
  std::set<uint64_t> gps;  // GPS slots with a route
  EntityHandle car{};
  bool refuse_switch = false;
  std::map<uint64_t, bool> exists;     // by handle.lo
  std::map<uint64_t, uint32_t> outfit;  // GET_EQUIPPED_OUTFIT_FOR_PED by handle.lo
  int32_t wanted = 0;
  uint32_t thread = 3;
  uint64_t apply_ret = 0x7701;  // APPLY_INVENTORY_ITEM_TO_PED: only the low byte counts
  std::set<uint64_t> dying;     // IS_PED_DEAD_OR_DYING says yes for these (by handle.lo)
  std::set<uint64_t> yes;       // any other native whose hash is here answers true
  std::map<uint64_t, uint64_t> rets;  // any other native whose hash is here answers this value in ret[0]
};
Game* g = nullptr;

uint64_t F(float f) { return std::bit_cast<uint32_t>(f); }
uint64_t V(Vector3 v) { return F(v.x) | (F(v.y) << 32); }

bool Invoker(uint64_t hash, NativeArgs& args, uint64_t (&ret)[detail::kRetSlots]) noexcept {
  const uint64_t* a = args.slots();
  Recorded r{hash, std::vector<uint64_t>(a, a + args.count()), {}};
  if (hash == hash::DELETE_PED) {
    auto* h = reinterpret_cast<EntityHandle*>(a[0]);
    r.pointee = *h;
    g->exists[h->lo] = false;
  }
  g->calls.push_back(r);
  auto vec = [&](Vector3 v) {
    ret[0] = V(v);
    ret[1] = F(v.z);
  };
  if (hash == kPlayerPedId) {
    ret[0] = g->me.lo;
    ret[1] = g->me.hi;
  } else if (hash == kGetEntityCoords) {
    vec(g->coords);
  } else if (hash == hash::GET_GROUND_Z_AND_NORMAL) {
    std::optional<float> z;
    if (!g->ground.empty()) {
      z = g->ground.front();
      g->ground.pop_front();
    }
    if (z) *reinterpret_cast<uint64_t*>(a[2]) = F(*z);
    ret[0] = z.has_value();
  } else if (hash == hash::IS_PLAYER_SWITCH_IN_PROGRESS) {
    ret[0] = g->switching ? 0x101 : 0x100;  // only the low byte counts
  } else if (hash == hash::CHARACTER_IS_SWITCHING) {
    ret[0] = g->char_switching;
  } else if (hash == hash::IS_CUTSCENE_PLAYING) {
    ret[0] = g->cutscene;
  } else if (hash == hash::IS_SCREEN_FADED_OUT) {
    ret[0] = g->faded;
  } else if (hash == hash::HAS_ROUTE_IN_GPS_SLOT) {
    ret[0] = g->gps.count(a[0]) ? 1 : 0;
  } else if (hash == hash::GET_VEHICLE_PED_IS_USING) {
    ret[0] = g->car.lo;
    ret[1] = g->car.hi;
  } else if (hash == hash::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS) {
    vec({g->coords.x + 1.5f, g->coords.y, g->coords.z});
  } else if (hash == hash::GET_PLAYER_INDEX) {
    ret[0] = g->player_index;
  } else if (hash == hash::CHANGE_PLAYER_TO_PED) {
    if (!g->refuse_switch) g->me = {a[1], a[2]};
  } else if (hash == hash::DOES_ENTITY_EXIST) {
    ret[0] = g->exists[a[0]];
  } else if (hash == hash::GET_EQUIPPED_OUTFIT_FOR_PED) {
    ret[0] = 0xABCD'0000'0000ull | g->outfit[a[0]];  // Worldsmith reads r[0] as u32
  } else if (hash == hash::GET_PLAYER_WANTED_LEVEL) {
    ret[0] = uint64_t(int64_t(g->wanted));
  } else if (hash == hash::IS_MODEL_VALID || hash == hash::IS_MODEL_A_PED) {
    ret[0] = 1;
  } else if (hash == task_hash::GET_ID_OF_THIS_THREAD) {
    ret[0] = g->thread;
  } else if (hash == task_hash::REQUEST_OUTFIT_FROM_PED || hash == task_hash::CREATE_PED) {
    ret[0] = FakeTaskGame::kTask;
  } else if (hash == hash::APPLY_INVENTORY_ITEM_TO_PED) {
    ret[0] = g->apply_ret;
  } else if (hash == hash::IS_PED_DEAD_OR_DYING) {
    ret[0] = g->dying.count(a[0]) ? 1 : 0;
  } else if (g->yes.count(hash)) {
    ret[0] = 1;
  } else if (g->rets.count(hash)) {
    ret[0] = g->rets[hash];
  }
  return true;
}

// A deferred fake backend: the test answers creates and wears.
struct FakeBackend {
  int creates = 0;
  uint64_t model = 0;
  Vector3 at{};
  float heading = 0;
  std::function<void(EntityHandle)> created;
  std::vector<EntityHandle> removed;
  struct WearCall {
    EntityHandle ped;
    uint32_t outfit;
  };
  std::vector<WearCall> wears;
  std::function<void(bool)> worn;
};

struct Rig {
  FakeTaskGame task_game{task_hash::PED_TASK};
  Game game;
  std::vector<std::function<void()>> jobs;
  uint64_t now = 1000;
  std::vector<std::string> said;
  ScriptTasks tasks{[this](std::function<void()> j) { jobs.push_back(std::move(j)); }, [this] { return now; },
                    [this](std::string_view s) { said.emplace_back(s); }};
  FakeBackend fake;
  PlayerModels pm{tasks, Backend(), [this](std::string_view s) { said.emplace_back(s); }};
  FeatureRegistry reg{[this](std::function<void()> j) { jobs.push_back(std::move(j)); }};

  ModelBackend Backend() {
    ModelBackend b;
    b.valid = [](uint64_t model) { return model != 0xBAD; };
    b.create = [this](uint64_t model, Vector3 at, float heading, std::function<void(EntityHandle)> done) {
      ++fake.creates;
      fake.model = model;
      fake.at = at;
      fake.heading = heading;
      fake.created = std::move(done);
    };
    b.remove = [this](EntityHandle p) { fake.removed.push_back(p); };
    b.wear = [this](EntityHandle ped, uint32_t outfit, std::function<void(bool)> done) {
      fake.wears.push_back({ped, outfit});
      fake.worn = std::move(done);
    };
    return b;
  }
  Rig() {
    g = &game;
    SetInvoker(&Invoker);
    SetTaskEnv(task_game.Env());
    game.exists[game.me.lo] = true;
  }
  ~Rig() {
    SetTaskEnv({});
    SetInvoker(nullptr);
    g = nullptr;
  }
  void Pump() {
    auto run = std::move(jobs);
    jobs.clear();
    for (auto& j : run) j();
  }
  // The fake create answers with `p` (made, so it exists).
  void Made(EntityHandle p) {
    auto d = std::move(fake.created);
    fake.created = {};
    if (p.lo) game.exists[p.lo] = true;
    d(p);
  }
  void Worn(bool ok) {
    auto d = std::move(fake.worn);
    fake.worn = {};
    d(ok);
  }
  std::vector<Recorded> Of(uint64_t hash) const {
    std::vector<Recorded> out;
    for (const auto& c : game.calls)
      if (c.hash == hash) out.push_back(c);
    return out;
  }
  // Every call except PLAYER_PED_ID.
  std::vector<Recorded> Calls() const {
    std::vector<Recorded> out;
    for (const auto& c : game.calls)
      if (c.hash != kPlayerPedId) out.push_back(c);
    return out;
  }
  bool Said(std::string_view s) const {
    for (const auto& x : said)
      if (x.find(s) != std::string::npos) return true;
    return false;
  }
  int Id(std::string_view label, std::string_view page = {}) const {
    const int id = reg.Find(label, page);
    EXPECT_NE(id, 0) << label;
    return id;
  }
  void Send(int id, bool on = false, double value = 0, size_t index = 0) {
    Change c;
    c.id = id;
    c.kind = reg.row(id).kind;
    c.on = on;
    c.value = value;
    c.index = index;
    reg.OnChange(c);
    Pump();
  }
  void Run(std::string_view label, std::string_view page = {}) { Send(Id(label, page)); }
  void Toggle(std::string_view label, bool on, std::string_view page = {}) { Send(Id(label, page), on); }
  void Pick(std::string_view label, size_t i, std::string_view page = {}) { Send(Id(label, page), false, 0, i); }
  // Plays as Mandy with the fake backend: the ped `p` is made and becomes the player.
  void PlayAsMandy(EntityHandle p) {
    pm.PlayAs(kPlayAsModels[0].key, kPlayAsModels[0].name);
    Made(p);
  }
};

constexpr EntityHandle kMandy{0xA1, 0xA2}, kVicki{0xB1, 0xB2}, kOutfitObj{0x5000'0077, 0x88};

std::vector<std::string> Labels(const Page& p) {
  std::vector<std::string> out;
  for (const Item& it : p.items) out.push_back(it.label);
  return out;
}
const Page& SubPage(const Menu& m, const Page& parent, std::string_view label) {
  for (const Item& it : parent.items)
    if (it.label == label) return m.GetPage(it.target);
  ADD_FAILURE() << "no submenu " << label;
  return m.GetPage(0);
}
std::string Na(std::string s) { return s + std::string(kUnavailableSuffix); }
// Task 4: a model category's submenu label, "<name> (<count>)" (menu 0xa2962-0xa297f).
std::string CategoryLabel(const leonida_tables::Category& c) {
  return std::string(c.title) + " (" + std::to_string(c.count) + ")";
}

// Every disabled row: a change enqueues nothing and it carries a reason.
void ExpectDisabledRowsEnqueueNothing(Rig& r) {
  for (size_t id = 1; id <= r.reg.size(); ++id) {
    const RowSpec& s = r.reg.row(int(id));
    if (s.available()) continue;
    EXPECT_FALSE(s.unavailable.empty()) << s.label;
    EXPECT_FALSE(s.apply) << s.label;
    EXPECT_FALSE(s.tick) << s.label;
    Change c;
    c.id = int(id);
    c.kind = s.kind;
    c.on = true;
    c.index = 1;
    c.value = 1;
    r.reg.OnChange(c);
  }
  EXPECT_TRUE(r.jobs.empty());
}

}  // namespace

// ======================= Wanted Level Menu =======================

TEST(WantedLevelMenu, RowsAreLeonidasInLeonidasOrder) {
  Rig r;
  AddWantedLevelMenu(r.reg, [&] { return r.now; });
  ASSERT_EQ(r.reg.size(), 12u);  // Part C's 10 rows and the two suspect-stars rows (ws2)
  Menu m = BuildMenu(r.reg);
  EXPECT_EQ(Labels(SubPage(m, m.GetPage(0), "Wanted Level Menu")),
            (std::vector<std::string>{"Wanted level", Na("Police"), "Set wanted stars", "Suspect stars", "Lock suspect stars",
                                      "Clear wanted level", "Never wanted", "Freeze wanted level", "Max wanted level", "Police ignore me",
                                      Na("Crimes add no stars"), Na("Police difficulty")}));
  for (size_t id = 1; id <= r.reg.size(); ++id)
    EXPECT_EQ(r.reg.row(int(id)).path, std::vector<std::string>{"Wanted Level Menu"});
}

TEST(WantedLevelMenu, ShapesAreTheMenuImages) {
  Rig r;
  AddWantedLevelMenu(r.reg, [&] { return r.now; });
  // menu.elf (8b method): list count = (a >> 32) + 1, strings through the pointer array at c; the
  // defaults are bss (0).
  const RowSpec& stars = r.reg.row(r.Id("Set wanted stars"));  // c = 0xc4d50, a >> 32 = 6
  EXPECT_EQ(stars.kind, ItemKind::List);
  EXPECT_EQ(stars.options, (std::vector<std::string>{"0", "1", "2", "3", "4", "5", "6"}));
  EXPECT_EQ(stars.init.index, 0u);
  EXPECT_TRUE(stars.runs_on_cross);  // t = 0x1002e0004: a grouped list that runs on Cross
  EXPECT_EQ(stars.config_key, "");
  const RowSpec& max = r.reg.row(r.Id("Max wanted level"));  // c = 0xc4d90, a >> 32 = 7
  EXPECT_EQ(max.options, (std::vector<std::string>{"Game", "0", "1", "2", "3", "4", "5", "6"}));
  EXPECT_EQ(max.config_key, "wantedLevelMaxWantedLevel");
  EXPECT_EQ(max.init.index, 0u);
  const RowSpec& diff = r.reg.row(r.Id("Police difficulty"));  // c = 0xc4dd0, a >> 32 = 5
  EXPECT_EQ(diff.options,
            (std::vector<std::string>{"Game", "Very easy", "Easy", "Normal", "Hard", "Very hard"}));
  EXPECT_EQ(diff.config_key, "wantedLevelPoliceDifficulty");
  const std::pair<const char*, const char*> toggles[] = {{"Never wanted", "neverWanted"},
                                                         {"Freeze wanted level", "wantedLevelFreezeWantedLevel"},
                                                         {"Police ignore me", "policeIgnoreMe"},
                                                         {"Crimes add no stars", "crimesAddNoStars"}};
  for (const auto& [label, key] : toggles) {
    const RowSpec& s = r.reg.row(r.Id(label));
    EXPECT_EQ(s.kind, ItemKind::Toggle) << label;
    EXPECT_EQ(s.config_key, key) << label;
    EXPECT_FALSE(s.init.on) << label;  // bss
  }
  EXPECT_EQ(r.reg.row(r.Id("Wanted level")).kind, ItemKind::Info);
  EXPECT_EQ(r.reg.row(r.Id("Police")).kind, ItemKind::Info);
  EXPECT_EQ(r.reg.row(r.Id("Clear wanted level")).kind, ItemKind::Action);
  const RowSpec& suspect = r.reg.row(r.Id("Suspect stars"));  // wanted.rs set_crime_tier: a Cross-action list, no key
  EXPECT_EQ(suspect.kind, ItemKind::List);
  EXPECT_EQ(suspect.options, (std::vector<std::string>{"0", "1", "2", "3", "4", "5", "6"}));
  EXPECT_TRUE(suspect.runs_on_cross);
  EXPECT_EQ(suspect.config_key, "");
  const RowSpec& lock = r.reg.row(r.Id("Lock suspect stars"));  // toggles.rs CRIME, the slow 1 s tick
  EXPECT_EQ(lock.kind, ItemKind::Toggle);
  EXPECT_EQ(lock.config_key, "wantedLevelLockSuspectStars");
  EXPECT_EQ(lock.tick_ms, hash::kWsSlowTickMs);
  EXPECT_FALSE(r.reg.AnyTicking());
}

TEST(WantedLevelMenu, SetWantedStarsRunsOnCrossWithThePickedValueAndIsNeverReset) {
  Rig r;
  AddWantedLevelMenu(r.reg, [&] { return r.now; });
  // Through the built menu: Left / Right only pick the stars, Cross sets them (CONFIG.md: a list whose
  // Cross runs an action; menu.elf t = 0x1002e0004).
  Menu m = BuildMenu(r.reg);
  m.SetOnChange([&](const Change& c) { r.reg.OnChange(c); });
  const Page& root = m.GetPage(0);
  size_t at = 0;
  while (root.items[at].label != "Wanted Level Menu") ++at;
  m.Move(int(at));
  m.Activate();
  m.Move(2);  // Set wanted stars
  ASSERT_EQ(m.CursorItem()->label, "Set wanted stars");
  EXPECT_TRUE(m.CursorItem()->fires_on_activate);
  for (int i = 0; i < 5; ++i) m.Adjust(1);
  EXPECT_TRUE(r.jobs.empty());  // scrolling 0 -> 5 sets nothing on the way
  m.Activate();
  r.Pump();
  ASSERT_EQ(r.Calls().size(), 1u);
  EXPECT_EQ(r.Calls()[0].hash, hash::SET_WANTED_LEVEL_FOR_PED);
  EXPECT_EQ(r.Calls()[0].slots, (std::vector<uint64_t>{0x11, 0x22, 5}));
  EXPECT_EQ(m.CursorItem()->index, 5u);
  m.Activate();  // the same value can be set again
  r.Pump();
  ASSERT_EQ(r.Calls().size(), 2u);
  EXPECT_EQ(r.Calls()[1].slots, (std::vector<uint64_t>{0x11, 0x22, 5}));
  m.Adjust(-1);
  m.Adjust(-1);
  m.Activate();
  r.Pump();
  EXPECT_EQ(r.Calls().back().slots, (std::vector<uint64_t>{0x11, 0x22, 3}));
  r.Pick("Set wanted stars", 0);
  EXPECT_EQ(r.Calls().back().slots, (std::vector<uint64_t>{0x11, 0x22, 0}));
  r.Pick("Set wanted stars", 6);
  EXPECT_EQ(r.Calls().back().slots, (std::vector<uint64_t>{0x11, 0x22, 6}));
  EXPECT_FALSE(r.reg.AnyTicking());
  r.game.calls.clear();
  EXPECT_EQ(r.reg.ResetAll(), 0u);  // a Cross action is not a state to undo
  EXPECT_TRUE(r.Calls().empty());
}

TEST(WantedLevelMenu, FreezeDoesNotPullTheLevelBackWhileNeverWantedIsOn) {
  Rig r;
  AddWantedLevelMenu(r.reg, [&] { return r.now; });
  r.game.wanted = 3;
  r.Toggle("Freeze wanted level", true);  // remembers 3
  r.Toggle("Never wanted", true);        // clears; the cap is 0
  r.game.wanted = 0;
  r.game.calls.clear();
  r.reg.Tick(1);
  EXPECT_TRUE(r.Of(hash::SET_WANTED_LEVEL_FOR_PED).empty());
  r.Toggle("Never wanted", false);
  r.game.calls.clear();
  r.reg.Tick(100000);
  ASSERT_EQ(r.Of(hash::SET_WANTED_LEVEL_FOR_PED).size(), 1u);  // back to Freeze's own work
  EXPECT_EQ(r.Of(hash::SET_WANTED_LEVEL_FOR_PED)[0].slots, (std::vector<uint64_t>{0x11, 0x22, 3}));
}

// ---- Phase 2 (ws2): clear heat, Suspect stars, Lock suspect stars (wanted.rs, toggles.rs) ----

TEST(WantedLogic, TierOfKnownAndUnknown) {
  EXPECT_EQ(TierOf(0), 0);
  EXPECT_EQ(TierOf(0x79899614), 3);
  EXPECT_EQ(TierOf(0x9326A70C), 6);
  EXPECT_EQ(TierOf(0x12345678), 0);
  EXPECT_EQ(TierOf(0xB846A9F9), 2);
  EXPECT_EQ(ClearedText(0x10, 0, 0x79899614, 0), "wanted: cleared (records 10 -> 0, law standing 79899614 -> 0)");
}

namespace {

using Calls = std::vector<std::pair<uint64_t, std::vector<uint64_t>>>;
constexpr uint64_t kLaw = 0x11CA4541;

Calls Seen(const Rig& r) {
  Calls out;
  for (const auto& c : r.Calls()) out.emplace_back(c.hash, c.slots);
  return out;
}

void Records(Calls& c) {
  c.push_back({hash::HAS_ENTITY_CRIMES_FOR_FACTION_TYPE, {0x11, 0x22, 0, 0, 0, 1}});
  c.push_back({hash::HAS_ENTITY_CRIMES_FOR_FACTION_TYPE, {0x11, 0x22, 4, 0, 0, 1}});
  c.push_back({hash::GET_FACTION_STANDING_FOR_ENTITY, {0x11, 0x22, kLaw, 0x11, 0x22, 1}});
}

}  // namespace

TEST(WantedLevelMenu, ClearWantedLevelRunsWorldsmithsClearAllInOrder) {
  Rig r;
  AddWantedLevelMenu(r.reg, [&] { return r.now; }, true);
  r.game.rets[hash::GET_WANTED_INCIDENT_FOR_PED] = uint64_t(int64_t(5));
  r.game.rets[hash::IS_INCIDENT_VALID] = 1;
  r.game.rets[hash::GET_LAW_FACTION_OF_PED] = 0x22222222;
  r.game.car = {0x33, 0x44};
  r.Run("Clear wanted level");
  Calls want;
  Records(want);
  want.push_back({hash::GET_WANTED_INCIDENT_FOR_PED, {0x11, 0x22, 0, 0}});
  want.push_back({hash::IS_INCIDENT_VALID, {5, 0}});
  want.push_back({hash::DELETE_INCIDENT, {5}});
  want.push_back({hash::CLEAR_PLAYER_WANTED_LEVEL, {0x11, 0x22}});
  want.push_back({hash::CLEAR_PED_LAW_RECORDS_FOR_FACTION, {0x11, 0x22, kLaw, 0, 1}});
  want.push_back({hash::DISCARD_CRIMES_OF_PED, {0x11, 0x22}});
  want.push_back({hash::CLEAR_PED_CRIMES_FOR_FACTION, {0x11, 0x22, kLaw, 0, 0}});
  want.push_back({hash::GET_LAW_FACTION_OF_PED, {0, 0}});
  want.push_back({hash::CLEAR_PED_CRIMES_FOR_FACTION, {0x11, 0x22, 0x22222222, 0, 0}});
  want.push_back({hash::GET_VEHICLE_PED_IS_USING, {0x11, 0x22, 0}});
  for (uint64_t c = 0; c < 5; ++c) want.push_back({hash::ABSOLVE_PED_CRIMES, {0x11, 0x22, c, 0, 0}});
  for (uint64_t c = 0; c < 5; ++c) want.push_back({hash::ABSOLVE_PED_CRIMES, {0x33, 0x44, c, 0, 0}});
  want.push_back({hash::CLEAR_PED_CRIMES_FOR_FACTION, {0x33, 0x44, kLaw, 0, 0}});
  want.push_back({hash::CLEAR_CRIME_RECORD_FOR_PED, {0x11, 0x22, 1}});
  want.push_back({hash::CLEAR_CRIME_RECORD_FOR_PED, {0x11, 0x22, 0}});
  want.push_back({hash::CLEAR_PED_LAW_JURISDICTION, {0x11, 0x22, kLaw}});
  want.push_back({hash::ABSOLVE_PED_RECOGNITION, {0x11, 0x22, kLaw, 0x11, 0x22}});
  want.push_back({hash::ABSOLVE_PED_FROM_WITNESSES, {0x11, 0x22, 0, 0}});
  want.push_back({hash::RESET_WANTED_LEVEL_DIFFICULTY, {0x11, 0x22}});
  want.push_back({hash::CLEAR_ACTIVE_STUNT_JUMP, {}});
  want.push_back({hash::CANCEL_ALL_POLICE_REPORTS, {}});
  Records(want);
  EXPECT_EQ(Seen(r), want);
}

TEST(WantedLevelMenu, ClearWantedLevelNoIncidentSendsNoDelete) {
  for (int variant = 0; variant < 2; ++variant) {
    Rig r;
    AddWantedLevelMenu(r.reg, [&] { return r.now; }, true);
    r.game.rets[hash::GET_WANTED_INCIDENT_FOR_PED] = variant ? uint64_t(5) : uint64_t(int64_t(-1));  // 0: none
    r.game.rets[hash::IS_INCIDENT_VALID] = 0;  // variant 1: an id, but not valid
    r.Run("Clear wanted level");
    EXPECT_TRUE(r.Of(hash::DELETE_INCIDENT).empty()) << variant;
    EXPECT_EQ(r.Of(hash::CLEAR_PLAYER_WANTED_LEVEL).size(), 1u) << variant;
  }
}

TEST(WantedLevelMenu, ClearWantedLevelSkipsTheSameLawFactionAndNoCar) {
  Rig r;
  AddWantedLevelMenu(r.reg, [&] { return r.now; }, true);
  r.game.rets[hash::GET_LAW_FACTION_OF_PED] = kLaw;
  r.Run("Clear wanted level");
  EXPECT_EQ(r.Of(hash::CLEAR_PED_CRIMES_FOR_FACTION).size(), 1u);  // only the LAW clear
  EXPECT_EQ(r.Of(hash::ABSOLVE_PED_CRIMES).size(), 5u);            // the ped only, no car
  for (const auto& c : r.Of(hash::ABSOLVE_PED_CRIMES)) EXPECT_EQ(c.slots[0], 0x11u);
}

TEST(WantedLevelMenu, ClearWantedLevelUnapprovedIsTheSingleCall) {
  Rig r;
  AddWantedLevelMenu(r.reg, [&] { return r.now; }, false);
  r.Run("Clear wanted level");
  ASSERT_EQ(r.Calls().size(), 1u);
  EXPECT_EQ(r.Calls()[0].hash, hash::CLEAR_PLAYER_WANTED_LEVEL);
  EXPECT_EQ(r.Calls()[0].slots, (std::vector<uint64_t>{0x11, 0x22}));
  r.game.me = {};
  r.game.calls.clear();
  r.Run("Clear wanted level");
  EXPECT_TRUE(r.Calls().empty());
}

TEST(WantedLevelMenu, SuspectStarsSetsTheTier) {
  Rig r;
  AddWantedLevelMenu(r.reg, [&] { return r.now; }, true);
  r.Pick("Suspect stars", 3);
  const Calls sets = [&] {
    Calls c;
    for (const auto& x : r.Calls())
      if (x.hash != hash::GET_FACTION_STANDING_FOR_ENTITY) c.emplace_back(x.hash, x.slots);
    return c;
  }();
  Calls want;
  want.push_back({hash::CLEAR_PED_CRIMES_FOR_FACTION, {0x11, 0x22, kLaw, 0, 0}});
  want.push_back({hash::SET_FACTION_STANDING_FOR_ENTITY, {0x11, 0x22, kLaw, 0x11, 0x22, 0x79899614, 1, 1, 0xBF800000, 0}});
  EXPECT_EQ(sets, want);
  r.game.calls.clear();
  r.Pick("Suspect stars", 0);
  ASSERT_FALSE(r.Calls().empty());
  EXPECT_EQ(r.Calls()[0].hash, hash::CLEAR_PED_CRIMES_FOR_FACTION);
  EXPECT_TRUE(r.Of(hash::SET_FACTION_STANDING_FOR_ENTITY).empty());  // pick 0: only the clear
}

TEST(WantedLevelMenu, LockSuspectStarsHoldsTheTierItFound) {
  Rig r;
  AddWantedLevelMenu(r.reg, [&] { return r.now; }, true);
  r.game.rets[hash::GET_FACTION_STANDING_FOR_ENTITY] = 0xB846A9F9;  // tier 2
  r.Toggle("Lock suspect stars", true);
  EXPECT_TRUE(r.Calls().empty());  // switching on sends nothing
  r.reg.Tick(0);                   // the first tick only reads
  ASSERT_EQ(r.Calls().size(), 1u);
  EXPECT_EQ(r.Calls()[0].hash, hash::GET_FACTION_STANDING_FOR_ENTITY);
  r.game.calls.clear();
  r.game.rets[hash::GET_FACTION_STANDING_FOR_ENTITY] = 0;  // the tier moved
  r.reg.Tick(1000);
  ASSERT_EQ(r.Of(hash::SET_FACTION_STANDING_FOR_ENTITY).size(), 1u);
  EXPECT_EQ(r.Of(hash::SET_FACTION_STANDING_FOR_ENTITY)[0].slots[5], 0xB846A9F9u);
  EXPECT_EQ(r.Of(hash::CLEAR_PED_CRIMES_FOR_FACTION).size(), 1u);
  r.game.calls.clear();
  r.reg.Tick(1500);  // within the slow tick
  EXPECT_TRUE(r.Calls().empty());
  r.reg.Tick(2000);  // still moved: set again
  EXPECT_EQ(r.Of(hash::SET_FACTION_STANDING_FOR_ENTITY).size(), 1u);
  r.game.calls.clear();
  r.Toggle("Lock suspect stars", false);
  r.reg.Tick(5000);
  EXPECT_TRUE(r.Calls().empty());  // off: nothing, and nothing to give back
}

TEST(WantedLevelMenu, LockFollowsASuspectStarsPick) {
  Rig r;
  AddWantedLevelMenu(r.reg, [&] { return r.now; }, true);
  r.game.rets[hash::GET_FACTION_STANDING_FOR_ENTITY] = 0;
  r.Toggle("Lock suspect stars", true);
  r.reg.Tick(0);  // finds tier 0
  r.Pick("Suspect stars", 4);
  r.game.calls.clear();
  r.reg.Tick(1000);  // standing still reads 0: the lock re-sets the picked tier 4
  ASSERT_EQ(r.Of(hash::SET_FACTION_STANDING_FOR_ENTITY).size(), 1u);
  EXPECT_EQ(r.Of(hash::SET_FACTION_STANDING_FOR_ENTITY)[0].slots[5], 0x622EEB4Eu);
}

TEST(WantedLevelMenu, SuspectRowsUnapprovedAreGreyedWithTheSavedProgressReason) {
  Rig r;
  AddWantedLevelMenu(r.reg, [&] { return r.now; }, false);
  for (const char* label : {"Suspect stars", "Lock suspect stars"}) {
    const RowSpec& s = r.reg.row(r.Id(label));
    EXPECT_FALSE(s.available()) << label;
    EXPECT_EQ(s.unavailable.find("changes saved progress (law standing); "), 0u) << label;
    EXPECT_FALSE(s.apply) << label;
    EXPECT_FALSE(s.tick) << label;
  }
  ExpectDisabledRowsEnqueueNothing(r);
  EXPECT_EQ(r.reg.row(r.Id("Suspect stars")).runs_on_cross, true);
}

TEST(WantedLevelMenu, SuspectRowsAreApprovedByDefault) {
  Rig r;
  AddWantedLevelMenu(r.reg, [&] { return r.now; });  // kWs2SavedProgressApproved: the user said yes on 2026-12-12
  EXPECT_TRUE(r.reg.row(r.Id("Suspect stars")).available());
  EXPECT_TRUE(r.reg.row(r.Id("Lock suspect stars")).available());
}

TEST(WantedLevelMenu, FreezeKeepsTheLevelItHadAndFollowsTheMenusOwnChanges) {
  Rig r;
  AddWantedLevelMenu(r.reg, [&] { return r.now; });
  r.game.wanted = 2;
  r.Toggle("Freeze wanted level", true);  // remembers 2
  EXPECT_EQ(r.Of(hash::GET_PLAYER_WANTED_LEVEL)[0].slots, (std::vector<uint64_t>{0x11, 0x22}));
  r.game.wanted = 4;
  r.game.calls.clear();
  r.reg.Tick(1);
  ASSERT_EQ(r.Of(hash::SET_WANTED_LEVEL_FOR_PED).size(), 1u);
  EXPECT_EQ(r.Of(hash::SET_WANTED_LEVEL_FOR_PED)[0].slots, (std::vector<uint64_t>{0x11, 0x22, 2}));
  r.game.wanted = 2;
  r.game.calls.clear();
  r.reg.Tick(100000);
  EXPECT_TRUE(r.Of(hash::SET_WANTED_LEVEL_FOR_PED).empty());
  // The menu's own changes move the frozen level.
  r.Pick("Set wanted stars", 5);
  r.game.wanted = 5;
  r.game.calls.clear();
  r.reg.Tick(200000);
  EXPECT_TRUE(r.Of(hash::SET_WANTED_LEVEL_FOR_PED).empty());
  r.Run("Clear wanted level");
  r.game.wanted = 0;
  r.game.calls.clear();
  r.reg.Tick(300000);
  EXPECT_TRUE(r.Of(hash::SET_WANTED_LEVEL_FOR_PED).empty());
  // Off: the game's level is left alone.
  r.Toggle("Freeze wanted level", false);
  r.game.wanted = 3;
  r.game.calls.clear();
  r.reg.Tick(400000);
  EXPECT_TRUE(r.Calls().empty());
}

TEST(WantedLevelMenu, NeverWantedCapsAtZeroClearsAndGivesTheCapBack) {
  Rig r;
  AddWantedLevelMenu(r.reg, [&] { return r.now; });
  r.Toggle("Never wanted", true);
  // wanted.rs set_never: SET_MAX_WANTED_LEVEL (0), then the clear.
  ASSERT_EQ(r.Calls().size(), 2u);
  EXPECT_EQ(r.Calls()[0].hash, hash::SET_MAX_WANTED_LEVEL);
  EXPECT_EQ(r.Calls()[0].slots, std::vector<uint64_t>{0});
  EXPECT_EQ(r.Calls()[1].hash, hash::CLEAR_PLAYER_WANTED_LEVEL);
  EXPECT_EQ(r.Calls()[1].slots, (std::vector<uint64_t>{0x11, 0x22}));
  r.game.calls.clear();
  r.reg.Tick(1);  // re-asserted while on
  ASSERT_EQ(r.Of(hash::SET_MAX_WANTED_LEVEL).size(), 1u);
  EXPECT_EQ(r.Of(hash::SET_MAX_WANTED_LEVEL)[0].slots, std::vector<uint64_t>{0});
  r.game.calls.clear();
  r.Toggle("Never wanted", false);  // Max wanted level is Game: Worldsmith's MAX_LEVEL
  ASSERT_EQ(r.Calls().size(), 1u);
  EXPECT_EQ(r.Calls()[0].slots, std::vector<uint64_t>{6});
  // With a Max wanted level picked, off gives that cap back.
  r.game.calls.clear();
  r.Toggle("Never wanted", true);
  r.Pick("Max wanted level", 3);  // "2": not applied while Never wanted is on
  for (const auto& c : r.Of(hash::SET_MAX_WANTED_LEVEL)) EXPECT_EQ(c.slots, std::vector<uint64_t>{0});
  r.game.calls.clear();
  r.reg.Tick(10000);
  for (const auto& c : r.Of(hash::SET_MAX_WANTED_LEVEL)) EXPECT_EQ(c.slots, std::vector<uint64_t>{0});
  r.game.calls.clear();
  r.Toggle("Never wanted", false);
  ASSERT_EQ(r.Of(hash::SET_MAX_WANTED_LEVEL).size(), 1u);
  EXPECT_EQ(r.Of(hash::SET_MAX_WANTED_LEVEL)[0].slots, std::vector<uint64_t>{2});
}

TEST(WantedLevelMenu, MaxWantedLevelSetsTheCapKeepsItAndGameGivesItBack) {
  Rig r;
  AddWantedLevelMenu(r.reg, [&] { return r.now; });
  const int max = r.Id("Max wanted level");
  r.Pick("Max wanted level", 1);  // "0"
  ASSERT_EQ(r.Calls().size(), 1u);
  EXPECT_EQ(r.Calls()[0].hash, hash::SET_MAX_WANTED_LEVEL);
  EXPECT_EQ(r.Calls()[0].slots, std::vector<uint64_t>{0});
  r.Pick("Max wanted level", 5);  // "4"
  EXPECT_EQ(r.Calls().back().slots, std::vector<uint64_t>{4});
  EXPECT_TRUE(r.reg.IsTicking(max));
  r.game.calls.clear();
  r.reg.Tick(1);
  ASSERT_EQ(r.Calls().size(), 1u);
  EXPECT_EQ(r.Calls()[0].slots, std::vector<uint64_t>{4});
  r.game.calls.clear();
  r.Pick("Max wanted level", 0);  // Game
  ASSERT_EQ(r.Calls().size(), 1u);
  EXPECT_EQ(r.Calls()[0].hash, hash::SET_MAX_WANTED_LEVEL);
  EXPECT_EQ(r.Calls()[0].slots, std::vector<uint64_t>{6});
  EXPECT_FALSE(r.reg.IsTicking(max));
}

TEST(WantedLevelMenu, PoliceIgnoreMeIsWorldsmithsToggle) {
  Rig r;
  AddWantedLevelMenu(r.reg, [&] { return r.now; });
  const uint64_t law = Joaat("law");
  r.Toggle("Police ignore me", true);
  ASSERT_EQ(r.Calls().size(), 2u);
  EXPECT_EQ(r.Calls()[0].hash, hash::ABSOLVE_PED_BY_FACTION);
  EXPECT_EQ(r.Calls()[0].slots, (std::vector<uint64_t>{0x11, 0x22, law, 1}));
  EXPECT_EQ(r.Calls()[1].hash, hash::SET_WANTED_ACTION_INHIBITED);
  EXPECT_EQ(r.Calls()[1].slots, (std::vector<uint64_t>{0x11, 0x22, 1}));
  r.game.calls.clear();
  r.reg.Tick(1);
  ASSERT_EQ(r.Calls().size(), 2u);
  EXPECT_EQ(r.Calls()[0].slots, (std::vector<uint64_t>{0x11, 0x22, law, 1}));
  r.game.calls.clear();
  r.Toggle("Police ignore me", false);
  ASSERT_EQ(r.Calls().size(), 2u);
  EXPECT_EQ(r.Calls()[0].slots, (std::vector<uint64_t>{0x11, 0x22, law, 0}));
  EXPECT_EQ(r.Calls()[1].slots, (std::vector<uint64_t>{0x11, 0x22, 0}));
}

TEST(WantedLevelMenu, ResetAllSwitchesEveryRowOffAndLeavesTheGamesCap) {
  Rig r;
  AddWantedLevelMenu(r.reg, [&] { return r.now; });
  r.Toggle("Never wanted", true);
  r.Toggle("Freeze wanted level", true);
  r.Pick("Max wanted level", 4);
  r.Toggle("Police ignore me", true);
  r.Pick("Set wanted stars", 2);
  r.Toggle("Lock suspect stars", true);
  r.game.calls.clear();
  EXPECT_EQ(r.reg.ResetAll(), 5u);
  EXPECT_FALSE(r.reg.AnyTicking());
  const auto caps = r.Of(hash::SET_MAX_WANTED_LEVEL);
  ASSERT_FALSE(caps.empty());
  EXPECT_EQ(caps.back().slots, std::vector<uint64_t>{6});  // the game's cap (Worldsmith's MAX_LEVEL)
  ASSERT_EQ(r.Of(hash::SET_WANTED_ACTION_INHIBITED).size(), 1u);
  EXPECT_EQ(r.Of(hash::SET_WANTED_ACTION_INHIBITED)[0].slots, (std::vector<uint64_t>{0x11, 0x22, 0}));
  EXPECT_TRUE(r.Of(hash::SET_WANTED_LEVEL_FOR_PED).empty());  // the stars are not touched
  // Lock suspect stars has nothing to give back: it sends no call on reset.
  EXPECT_TRUE(r.Of(hash::SET_FACTION_STANDING_FOR_ENTITY).empty());
  EXPECT_TRUE(r.Of(hash::CLEAR_PED_CRIMES_FOR_FACTION).empty());
}

TEST(WantedLevelMenu, TheStatusRowReadsTheLevelOnTheScriptThreadAtMostEvery250Ms) {
  Rig r;
  AddWantedLevelMenu(r.reg, [&] { return r.now; });
  const RowSpec& s = r.reg.row(r.Id("Wanted level"));
  ASSERT_TRUE(s.info);
  r.game.wanted = 2;
  EXPECT_EQ(s.info(), "-");  // Leonida's starting text; a read is asked for
  EXPECT_TRUE(r.game.calls.empty());  // no native on the overlay thread
  ASSERT_EQ(r.jobs.size(), 1u);
  EXPECT_EQ(s.info(), "-");  // one read at a time
  EXPECT_EQ(r.jobs.size(), 1u);
  r.Pump();
  ASSERT_EQ(r.Of(hash::GET_PLAYER_WANTED_LEVEL).size(), 1u);
  EXPECT_EQ(r.Of(hash::GET_PLAYER_WANTED_LEVEL)[0].slots, (std::vector<uint64_t>{0x11, 0x22}));
  EXPECT_EQ(s.info(), "2 star(s)");
  EXPECT_TRUE(r.jobs.empty());  // within 250 ms of the last ask
  r.now += kWantedReadMs;
  r.game.wanted = 0;
  EXPECT_EQ(s.info(), "2 star(s)");
  r.Pump();
  EXPECT_EQ(s.info(), "0 star(s)");
  EXPECT_EQ(WantedText(1), "1 star(s)");
  EXPECT_EQ(WantedText(-1), "-");
}

TEST(WantedLevelMenu, DisabledRowsEnqueueNothingAndCarryReasons) {
  Rig r;
  AddWantedLevelMenu(r.reg, [&] { return r.now; });
  ExpectDisabledRowsEnqueueNothing(r);
  EXPECT_NE(r.reg.row(r.Id("Crimes add no stars")).unavailable.find("Lock suspect stars"), std::string::npos);
  // Task 5: Part G finds Leonida's native calls for these two rows; the reasons say why none of them is ported.
  EXPECT_NE(r.reg.row(r.Id("Crimes add no stars")).unavailable.find("ps5:0x6bbf3e0"), std::string::npos);
  EXPECT_NE(r.reg.row(r.Id("Police difficulty")).unavailable.find("SET_WANTED_LEVEL_DIFFICULTY 0x6A7ECA88BD1256CE"),
            std::string::npos);
  EXPECT_NE(r.reg.row(r.Id("Police difficulty")).unavailable.find("menu 0xfb8d0"), std::string::npos);
}

TEST(WantedLevelMenu, TheProcessRegistryHasItAndNoStopGapPage) {
  const FeatureRegistry& reg = Features();
  const int clear = reg.Find("Clear wanted level");
  ASSERT_NE(clear, 0);
  const int freeze = reg.Find("Freeze wanted level");
  ASSERT_NE(freeze, 0);
  EXPECT_EQ(freeze, clear + 2);  // Leonida's order: Clear, Never wanted, Freeze
  EXPECT_EQ(reg.row(clear).path, std::vector<std::string>{"Wanted Level Menu"});
  int count = 0;
  for (size_t id = 1; id <= reg.size(); ++id) count += reg.row(int(id)).label == "Freeze wanted level";
  EXPECT_EQ(count, 1);
}

// Task 8f1 fix 1: every list ported so far whose Cross runs an action in Leonida (menu.elf: a list
// record with t != 0x4, CONFIG.md: "Lists whose Cross runs an action") is marked, and no other is.
TEST(CrossActionLists, TheProcessRegistryMarksExactlyLeonidasCrossActionLists) {
  const FeatureRegistry& reg = Features();
  std::vector<std::string> marked;
  for (size_t id = 1; id <= reg.size(); ++id) {
    const RowSpec& s = reg.row(int(id));
    if (s.runs_on_cross) {
      EXPECT_EQ(s.kind, ItemKind::List) << s.label;
      EXPECT_EQ(s.config_key, "") << s.label;  // CONFIG.md: never saved
      marked.push_back(s.label);
    }
  }
  std::sort(marked.begin(), marked.end());
  // Task 8f2 adds the Bodyguard Menu's five and the Particles Menu's two (all disabled on PC for now:
  // a disabled row still carries the mark to the menu item). Task 8f3 adds none: every list record of the
  // Misc Menu (VI-Patches aside) and the Debug Menu has t = 0x4, a value list (menu.elf). Task 8g adds none
  // either: the VI-Patches lists (FPS, Resolution, PS5 Pro preset, Ultrawide, Weather fix, Lucia replaced by) are
  // records with t = 0x4 (0xcd080-0xcd400), the IPL rows are actions (kind 0), the Radio rows a toggle / int /
  // toggle, and the Game Mods and XML Community entries submenus or a toggle.
  std::vector<std::string> want = {"Add bank", "Add cash", "All windows", "Door", "Explode myself (deadly)",
                                   "Last used vehicle", "Nearest vehicle", "Remove bank", "Remove cash",
                                   "Set wanted stars", "Trick (in a car, X runs it)", "Scenario",
                                   "Vehicle attackers", "Clone of me as", "Pet", "Chauffeur to waypoint",
                                   "One-shot FX", "Place looped FX here",
                                   "Rear push test",  // the PC port's Drift page check (drift.cpp)
                                   "Suspect stars"};  // ws2: Worldsmith's set_crime_tier, run on Cross like Set wanted stars
  std::sort(want.begin(), want.end());
  EXPECT_EQ(marked, want);
  Menu m = BuildMenu(reg);  // the flag reaches the menu items
  int flagged = 0;
  for (size_t p = 0; p < m.PageCount(); ++p)
    for (const Item& it : m.GetPage(int(p)).items) flagged += it.fires_on_activate;
  EXPECT_EQ(flagged, int(want.size()));
}

// ======================= Stats Menu =======================

TEST(StatsMenu, RowsAreLeonidasInLeonidasOrderAllDisabled) {
  Rig r;
  AddStatsMenu(r.reg);
  ASSERT_EQ(r.reg.size(), 20u);
  Menu m = BuildMenu(r.reg);
  const std::vector<std::string> person = {Na("Criminal profile"),  Na("Reset profile"), Na("Max health"),
                                           Na("Max stamina"),       Na("Max melee stamina"), Na("Max focus"),
                                           Na("Max all")};
  std::vector<std::string> want = {Na("Relationship"), Na("Relationship points")};
  want.insert(want.end(), person.begin(), person.end());  // Lucia
  want.insert(want.end(), person.begin(), person.end());  // Jason
  for (const char* s : {"Add cash", "Add bank", "Remove cash", "Remove bank"}) want.push_back(Na(s));
  EXPECT_EQ(Labels(SubPage(m, m.GetPage(0), "Stats Menu")), want);
  for (size_t id = 1; id <= r.reg.size(); ++id) {
    const RowSpec& s = r.reg.row(int(id));
    EXPECT_FALSE(s.available()) << s.label;
    EXPECT_NE(s.unavailable.find("save"), std::string::npos) << s.label;  // every reason says it is saved progress
  }
}

TEST(StatsMenu, ShapesAreTheMenuImages) {
  Rig r;
  AddStatsMenu(r.reg);
  const RowSpec& rel = r.reg.row(1);  // c = 0xc46e0, a >> 32 = 3; var 0x119280 = -1 (shown as the first)
  EXPECT_EQ(rel.kind, ItemKind::List);
  EXPECT_EQ(rel.options,
            (std::vector<std::string>{"Running on Empty", "Partners in Crime", "Crazy in Love", "Hot Together"}));
  EXPECT_EQ(rel.init.index, 0u);
  const RowSpec& pts = r.reg.row(2);  // a = 0x64'00000000, b = 5
  EXPECT_EQ(pts.kind, ItemKind::Slider);
  EXPECT_EQ(pts.min, 0);
  EXPECT_EQ(pts.max, 100);
  EXPECT_EQ(pts.step, 5);
  const RowSpec& profile = r.reg.row(3);  // c = 0xc4700
  EXPECT_EQ(profile.options,
            (std::vector<std::string>{"Psychopathic", "Ruthless", "Hardened", "Professional"}));
  for (int id : {5, 6, 7, 8, 12, 13, 14, 15}) {  // the four Max sliders of Lucia, then Jason
    const RowSpec& s = r.reg.row(id);
    EXPECT_EQ(s.kind, ItemKind::Slider) << s.label;
    EXPECT_EQ(s.min, 0) << s.label;
    EXPECT_EQ(s.max, 100) << s.label;
    EXPECT_EQ(s.step, 10) << s.label;
    EXPECT_EQ(s.init.value, 0) << s.label;  // bss
  }
  for (int id = 17; id <= 20; ++id) {  // c = 0xc4720, a >> 32 = 4; var 0x119054 = 2
    const RowSpec& s = r.reg.row(id);
    EXPECT_EQ(s.options,
              (std::vector<std::string>{"$1,000", "$10,000", "$100,000", "$1,000,000", "$10,000,000"}));
    EXPECT_EQ(s.init.index, 2u) << s.label;
  }
}

TEST(StatsMenu, DisabledRowsEnqueueNothing) {
  Rig r;
  AddStatsMenu(r.reg);
  ExpectDisabledRowsEnqueueNothing(r);
}

// ======================= Consumables Menu =======================

TEST(ConsumablesMenu, RowsAreLeonidasInLeonidasOrderAllDisabled) {
  Rig r;
  AddConsumablesMenu(r.reg);
  ASSERT_EQ(r.reg.size(), 79u);  // Part C's 79 rows
  Menu m = BuildMenu(r.reg);
  const Page& root = SubPage(m, m.GetPage(0), "Consumables Menu");
  EXPECT_EQ(Labels(root), (std::vector<std::string>{Na("Amount"), Na("Spawn to"), Na("Hand"), "Food", "Drinks",
                                                    "Medical & armor", "Other"}));
  const Page& food = SubPage(m, root, "Food");
  const Page& drinks = SubPage(m, root, "Drinks");
  const Page& med = SubPage(m, root, "Medical & armor");
  const Page& other = SubPage(m, root, "Other");
  EXPECT_EQ(food.items.size(), 22u);
  EXPECT_EQ(drinks.items.size(), 37u);
  EXPECT_EQ(med.items.size(), 8u);
  EXPECT_EQ(other.items.size(), 9u);
  EXPECT_EQ(food.items.front().label, Na("Hors d'Oeuvres"));
  EXPECT_EQ(food.items[12].label, Na("Belial Hot Sauce (inventory)"));
  EXPECT_EQ(food.items.back().label, Na("Sandwich"));
  EXPECT_EQ(drinks.items.front().label, Na("Barracho Beer"));
  EXPECT_EQ(drinks.items.back().label, Na("Red: Crimson Harlot"));
  EXPECT_EQ(Labels(med), (std::vector<std::string>{Na("First Aid Kit"), Na("Trauma Kit"), Na("Adrenaline"),
                                                   Na("Zombix"), Na("Energy Bar"), Na("Vitality Manifestick"),
                                                   Na("Pure Manifestick"), Na("Body Armor")}));
  EXPECT_EQ(Labels(other),
            (std::vector<std::string>{Na("Ammo Pack"), Na("Explosives Pack"), Na("Cigarettes"), Na("Macizo Cigar"),
                                      Na("Driip Vape"), Na("Joint"), Na("Coke Baggie"),
                                      Na("Pet Snacks x10 (inventory)"), Na("Veterinary Pills")}));
}

TEST(ConsumablesMenu, ShapesAreTheMenuImages) {
  Rig r;
  AddConsumablesMenu(r.reg);
  const RowSpec& amount = r.reg.row(r.Id("Amount"));  // a = 0xa'00000001, b = 1; var 0x119074 = 1
  EXPECT_EQ(amount.kind, ItemKind::Slider);
  EXPECT_EQ(amount.min, 1);
  EXPECT_EQ(amount.max, 10);
  EXPECT_EQ(amount.step, 1);
  EXPECT_EQ(amount.init.value, 1);
  EXPECT_EQ(amount.config_key, "consumablesAmount");
  const RowSpec& to = r.reg.row(r.Id("Spawn to"));  // c = 0xca420
  EXPECT_EQ(to.options, (std::vector<std::string>{"Inventory", "Ground"}));
  EXPECT_EQ(to.config_key, "consumablesSpawnTo");
  EXPECT_EQ(to.init.index, 0u);
  const RowSpec& hand = r.reg.row(r.Id("Hand"));  // c = 0xca430
  EXPECT_EQ(hand.options, (std::vector<std::string>{"Game picks", "Right", "Left"}));
  EXPECT_EQ(hand.config_key, "consumablesHand");
  EXPECT_EQ(hand.init.index, 0u);
}

TEST(ConsumablesMenu, DisabledRowsEnqueueNothing) {
  Rig r;
  AddConsumablesMenu(r.reg);
  ExpectDisabledRowsEnqueueNothing(r);
  EXPECT_NE(r.reg.row(r.Id("Body Armor")).unavailable.find("vest"), std::string::npos);
}

// ======================= Player Model Menu: rows =======================

TEST(PlayerModelMenu, RowsAreLeonidasInLeonidasOrder) {
  Rig r;
  AddPlayerModelMenu(r.reg, &r.pm);
  // Part C's 41 rows; Model Changer is a real page here (Task 4): its Favorites row and Leonida's 1,664 models in
  // place of the one Model Changer row and Worldsmith's two models. In-game fix 3: the Soft swap page's 8 rows are
  // 7 rows (with Tip) and the picker's one row per model that is not an animal.
  size_t humans = 0;
  for (size_t i = 0; i < leonida_tables::kModelsCount; ++i)
    if (!IsAnimalModel(leonida_tables::kModels[i].model)) ++humans;
  // The Soft swap page's read-only Mask checks add 3 rows.
  ASSERT_EQ(r.reg.size(), 42u - 2u + 1u + 1664u - 8u + 7u + 3u + humans);
  Menu m = BuildMenu(r.reg);
  const Page& root = SubPage(m, m.GetPage(0), "Player Model Menu");
  EXPECT_EQ(Labels(root),
            (std::vector<std::string>{"Model Changer", Na("Type model name"), "Back to my character",
                                      Na("Favorite current model"), Na("Model favorites (XML)"),
                                      Na("Outfit Changer"), "Outfit presets", Na("Nearby peds' outfits"),
                                      "Lock outfit", Na("Keep look, allow accessories"),
                                      Na("Random outfit every (saved!)"), Na("Keep weapons on model change"),
                                      Na("Animal attack (R2)"), Na("Fight & grab on a model"),
                                      Na("Use Lucia's animations"), Na("Use Jason's animations"),
                                      Na("Shops & items on a model"), "Soft swap (the story keeps working)"}));
  EXPECT_EQ(Labels(SubPage(m, root, "Model Changer")).size(), 18u);  // Favorites + 17 categories (below)
  const Page& presets = SubPage(m, root, "Outfit presets");
  EXPECT_EQ(Labels(presets),
            (std::vector<std::string>{"Slot", "In this slot", "Save current outfit here", "Load (model, then outfit)",
                                      "Clear this slot", Na("Saved outfits (XML)"), Na("Naked (take off all clothes)"),
                                      Na("Random outfit"), Na("Remove tattoos"), "Undo last change",
                                      Na("Random outfit for nearest ped"), Na("Remove tattoos of nearest ped"),
                                      "Jason", "Lucia", "Presets file"}));  // Task 9b: says what is done with outfits.cfg
  EXPECT_EQ(Labels(SubPage(m, presets, "Jason")),
            (std::vector<std::string>{Na("Ready outfits"), Na("Load this slot on Jason")}));
  EXPECT_EQ(Labels(SubPage(m, presets, "Lucia")),
            (std::vector<std::string>{Na("Ready outfits"), Na("Load this slot on Lucia")}));
  EXPECT_EQ(Labels(SubPage(m, root, "Soft swap (the story keeps working)")),
            (std::vector<std::string>{"Character to change", "Change into", "Chosen", "Swap now (then load a save)",
                                      "Undo swap", Na("Keep the model's walk & voice"), "Tip", "Mask checks (read-only)",
                                      "Status"}));
  for (size_t id = 1; id <= r.reg.size(); ++id) {
    const RowSpec& s = r.reg.row(int(id));
    EXPECT_EQ(s.path.front(), "Player Model Menu") << s.label;
    EXPECT_EQ(s.config_key, "") << s.label;  // Part C: no config key on this menu
    if (s.kind != ItemKind::Info) EXPECT_TRUE(s.available() == bool(s.apply)) << s.label;
  }
}

// Task 4 (Leonida's tables): Model Changer is Leonida's page 0x11: row 0 "Favorites (" (page 0x4f, not ported), then
// the 17 model categories (menu table 0xfb5e0) as submenus "<name> (<count>)", each listing its models (page 0x12) in
// Leonida's order, labelled with LDT1 string 0.
TEST(PlayerModelMenu, ModelChangerListsLeonidasModels) {
  Rig r;
  AddPlayerModelMenu(r.reg, &r.pm);
  Menu m = BuildMenu(r.reg);
  const Page& root = SubPage(m, m.GetPage(0), "Player Model Menu");
  const Page& changer = SubPage(m, root, "Model Changer");
  std::vector<std::string> want{Na("Favorites")};
  for (const leonida_tables::Category& c : leonida_tables::kModelCategories) want.push_back(CategoryLabel(c));
  EXPECT_EQ(Labels(changer), want);
  EXPECT_EQ(want[1], "Main Characters (2)");
  EXPECT_EQ(want[17], "Pedestrians: Women (119)");
  size_t rows = 0;
  for (const leonida_tables::Category& c : leonida_tables::kModelCategories) {
    const Page& page = SubPage(m, changer, CategoryLabel(c));
    std::vector<std::string> labels;
    for (uint32_t i = 0; i < c.count; ++i) labels.push_back(leonida_tables::kModels[c.first + i].label);
    EXPECT_EQ(Labels(page), labels) << c.title;  // every row works (no "not available" suffix)
    rows += page.items.size();
  }
  EXPECT_EQ(rows, leonida_tables::kModelsCount);
  EXPECT_EQ(rows, 1664u);
  // Worldsmith's two play-as models (menu.rs QUICK_PICKS) are Leonida's models 243 and 374 (Story Characters); they
  // are rows of Leonida's list now, not rows of their own.
  EXPECT_EQ(leonida_tables::kModels[243].model, kPlayAsModels[0].key);
  EXPECT_EQ(std::string(leonida_tables::kModels[243].label), "Mandy");
  EXPECT_EQ(leonida_tables::kModels[374].model, kPlayAsModels[1].key);
  EXPECT_EQ(std::string(leonida_tables::kModels[374].label), "Vicki");
  EXPECT_NE(r.reg.Find("Mandy", "Story Characters (389)"), 0);
  EXPECT_NE(r.reg.Find("Vicki", "Story Characters (389)"), 0);
  EXPECT_EQ(r.reg.Find("Mandy", "Model Changer"), 0);
  const RowSpec& fav = r.reg.row(r.Id("Favorites", "Model Changer"));
  EXPECT_FALSE(fav.available());
  EXPECT_NE(fav.unavailable.find("0x4f"), std::string::npos);
}

// The first and last rows of the page, and an animal: PlayAs with the row's exact key and label.
TEST(PlayerModelMenu, ModelRowPlaysAsThatModel) {
  EXPECT_EQ(leonida_tables::kModels[0].model, 0x6B13B6B43F959856ull);  // "Lucia Caminos", menu 0xea750
  EXPECT_EQ(leonida_tables::kModels[391].model, 0xF214BEDDCCA5D317ull);  // "American Foxhound"
  EXPECT_EQ(leonida_tables::kModels[1663].model, 0x201823EAD37CAABAull);  // "Yoga Sport (F)"
  const std::pair<size_t, const char*> cases[] = {
      {0, "Main Characters (2)"}, {391, "Animals: Dogs (43)"}, {1663, "Pedestrians: Women (119)"}};
  for (const auto& [i, page] : cases) {
    Rig r;
    AddPlayerModelMenu(r.reg, &r.pm);
    const leonida_tables::PedModel& want = leonida_tables::kModels[i];
    r.Run(want.label, page);
    ASSERT_EQ(r.fake.creates, 1) << i;
    EXPECT_EQ(r.fake.model, want.model) << i;
    r.Made(kMandy);
    EXPECT_TRUE(r.pm.borrowed()) << i;
    EXPECT_TRUE(r.Said(std::string("you are ") + want.label + " now")) << i;
  }
}

// Plan Review Focus #5: a model row picked while a model change is under way is refused (said why), not queued.
TEST(PlayerModelMenu, ModelRowRefusedWhileChanging) {
  Rig r;
  AddPlayerModelMenu(r.reg, &r.pm);
  r.Run("Mandy", "Story Characters (389)");
  ASSERT_EQ(r.fake.creates, 1);
  ASSERT_TRUE(r.pm.changing());
  const size_t calls = r.game.calls.size();
  r.said.clear();
  r.Run("Lucia Caminos", "Main Characters (2)");
  EXPECT_EQ(r.fake.creates, 1);  // no second create
  EXPECT_EQ(r.game.calls.size(), calls);  // no native either
  EXPECT_TRUE(r.jobs.empty());
  EXPECT_TRUE(r.Said(kModelChanging));
  r.Made(kMandy);  // the first change ends as Mandy; nothing else follows
  EXPECT_TRUE(r.pm.borrowed());
  EXPECT_EQ(r.fake.creates, 1);
  EXPECT_TRUE(r.Said("you are Mandy now"));
  EXPECT_FALSE(r.Said("you are Lucia Caminos now"));
}

TEST(PlayerModelMenu, ShapesAreTheMenuImages) {
  Rig r;
  AddPlayerModelMenu(r.reg, &r.pm);
  const RowSpec& slot = r.reg.row(r.Id("Slot"));  // a = 0x14'00000001, b = 1; var 0x1186a8 = 1
  EXPECT_EQ(slot.kind, ItemKind::Slider);
  EXPECT_EQ(slot.min, 1);
  EXPECT_EQ(slot.max, 20);
  EXPECT_EQ(slot.step, 1);
  EXPECT_EQ(slot.init.value, 1);
  const RowSpec& every = r.reg.row(r.Id("Random outfit every (saved!)"));  // c = 0xc0350, a >> 32 = 3
  EXPECT_EQ(every.options, (std::vector<std::string>{"Off", "5 s", "10 s", "30 s"}));
  EXPECT_EQ(every.init.index, 0u);
  const RowSpec& animal = r.reg.row(r.Id("Animal attack (R2)"));  // var 0x11928c = 1
  EXPECT_EQ(animal.kind, ItemKind::Toggle);
  EXPECT_TRUE(animal.init.on);
  EXPECT_FALSE(animal.available());
  for (const char* t : {"Lock outfit", "Keep look, allow accessories", "Keep weapons on model change",
                        "Use Lucia's animations", "Use Jason's animations",
                        "Keep the model's walk & voice"}) {
    const RowSpec& s = r.reg.row(r.Id(t));
    EXPECT_EQ(s.kind, ItemKind::Toggle) << t;
    EXPECT_FALSE(s.init.on) << t;  // bss
  }
  // Leonida's static texts (menu.elf d pointers).
  const std::pair<const char*, const char*> infos[] = {{"Fight & grab on a model", "try rows below"},
                                                       {"Shops & items on a model", "need Soft swap"},
                                                       {"Chosen", "none yet: pick one in Change into"},
                                                       {"Presets file", "in memory (outfits.cfg is not read on PC)"},
                                                       {"In this slot", ""}};
  for (const auto& [label, text] : infos) {
    const RowSpec& s = r.reg.row(r.Id(label));
    EXPECT_EQ(s.kind, ItemKind::Info) << label;
    ASSERT_TRUE(s.info) << label;
    EXPECT_EQ(s.info(), text) << label;
  }
  // Animal attack starts on but is disabled: nothing ticks but Soft swap's Status, which owns the swap's main tick.
  const int status = r.Id("Status", "Soft swap (the story keeps working)");
  EXPECT_TRUE(r.reg.IsTicking(status));
  EXPECT_EQ(r.reg.row(status).info(), std::string(kSoftSwapNotAttached));
}

TEST(PlayerModelMenu, DisabledRowsEnqueueNothingAndCarryReasons) {
  Rig r;
  AddPlayerModelMenu(r.reg, &r.pm);
  ExpectDisabledRowsEnqueueNothing(r);
  EXPECT_NE(r.reg.row(r.Id("Type model name")).unavailable.find("text entry"), std::string::npos);
  // Task 9b: the XML pages are the overlay's (xml_community.h); the registry rows are their placeholders.
  EXPECT_EQ(r.reg.row(r.Id("Model favorites (XML)")).unavailable, kXmlPageReason);
  EXPECT_EQ(r.reg.row(r.Id("Saved outfits (XML)")).unavailable, kXmlPageReason);
  EXPECT_NE(r.reg.row(r.Id("Favorite current model")).unavailable.find("no Favorites list"), std::string::npos);
  EXPECT_NE(r.reg.row(r.Id("Keep weapons on model change")).unavailable.find("TODO-map"), std::string::npos);
}

TEST(PlayerModelMenu, WithoutScriptTasksTheSwapAndOutfitRowsAreGreyed) {
  SetTaskEnv({});
  std::vector<std::function<void()>> jobs;
  FeatureRegistry reg{[&](std::function<void()> j) { jobs.push_back(std::move(j)); }};
  AddPlayerModelMenu(reg);
  for (const char* label : {"Mandy", "Vicki", "Lucia Caminos", "Yoga Sport (F)", "Back to my character",
                            "Save current outfit here",
                            "Load (model, then outfit)", "Undo last change", "Lock outfit"}) {
    const RowSpec& s = reg.row(reg.Find(label));
    EXPECT_FALSE(s.available()) << label;
    EXPECT_EQ(s.unavailable, std::string(kNoScriptTask)) << label;
  }
  EXPECT_TRUE(reg.row(reg.Find("Slot")).available());
  EXPECT_TRUE(reg.row(reg.Find("Clear this slot")).available());
}

TEST(PlayerModelMenu, TheProcessRegistryHasTheFourMenus) {
  const FeatureRegistry& reg = Features();
  EXPECT_NE(reg.Find("Mandy", "Story Characters (389)"), 0);
  EXPECT_NE(reg.Find("Max all"), 0);
  EXPECT_NE(reg.Find("Never wanted"), 0);
  EXPECT_NE(reg.Find("Hors d'Oeuvres", "Food"), 0);
}

// ======================= Player Model: the swap =======================

TEST(PlayAs, MakesTheModelBesideThePlayerAndBecomesIt) {
  Rig r;
  r.game.ground = {std::optional<float>(40.0f)};
  r.pm.PlayAs(kPlayAsModels[0].key, "Mandy");
  ASSERT_EQ(r.fake.creates, 1);
  EXPECT_EQ(r.fake.model, 0x95460bfdb3907738u);
  // people.rs spawn_story: spot(p, 0) is 3 m along +x with heading 90; z is the ground from 3 m up, +1 m.
  EXPECT_FLOAT_EQ(r.fake.at.x, 103);
  EXPECT_FLOAT_EQ(r.fake.at.y, 200);
  EXPECT_FLOAT_EQ(r.fake.at.z, 41);
  EXPECT_FLOAT_EQ(r.fake.heading, 90);
  const auto ground = r.Of(hash::GET_GROUND_Z_AND_NORMAL);
  ASSERT_EQ(ground.size(), 1u);
  EXPECT_EQ(ground[0].slots[0], V({103, 200, 33}));
  EXPECT_EQ(ground[0].slots[1], F(33));
  EXPECT_TRUE(r.pm.changing());
  r.game.calls.clear();
  r.Made(kMandy);
  // swap.rs become_ped: 1.5 m to the side, then CHANGE_PLAYER_TO_PED (player, ped, 0, 0, 0).
  const auto off = r.Of(hash::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS);
  ASSERT_EQ(off.size(), 1u);
  EXPECT_EQ(off[0].slots, (std::vector<uint64_t>{0x11, 0x22, V({1.5f, 0, 0}), F(0)}));
  const auto set = r.Of(hash::SET_ENTITY_COORDS);
  ASSERT_EQ(set.size(), 1u);
  EXPECT_EQ(set[0].slots, (std::vector<uint64_t>{kMandy.lo, kMandy.hi, V({101.5f, 200, 30}), F(30), 0, 1, 1, 0,
                                                 F(-1.0f)}));
  const auto change = r.Of(hash::CHANGE_PLAYER_TO_PED);
  ASSERT_EQ(change.size(), 1u);
  EXPECT_EQ(change[0].slots, (std::vector<uint64_t>{7, kMandy.lo, kMandy.hi, 0, 0, 0}));
  EXPECT_EQ(r.game.me, kMandy);
  EXPECT_TRUE(r.pm.borrowed());
  EXPECT_FALSE(r.pm.changing());
  EXPECT_TRUE(r.Said("you are Mandy now"));
  EXPECT_TRUE(r.fake.removed.empty());
}

TEST(PlayAs, WithNoGroundTheModelIsMadeAtThePlayersHeight) {
  Rig r;
  r.pm.PlayAs(kPlayAsModels[1].key, "Vicki");
  ASSERT_EQ(r.fake.creates, 1);
  EXPECT_EQ(r.fake.model, 0x63073d1ee4a0783au);
  EXPECT_FLOAT_EQ(r.fake.at.z, 30);
}

TEST(PlayAs, RefusedWhileBusyAsWorldsmithIs) {
  struct Case {
    std::function<void(Game&)> set;
    const char* why;
  };
  const Case cases[] = {
      {[](Game& g) { g.switching = true; }, "a switch is already going on"},
      {[](Game& g) { g.char_switching = true; }, "a switch is already going on"},
      {[](Game& g) { g.cutscene = true; }, "not during a cutscene"},
      {[](Game& g) { g.faded = true; }, "not during a cutscene"},
      {[](Game& g) { g.gps = {3}; }, "not during a mission"},
      {[](Game& g) { g.car = {0xC1, 0xC2}; }, "get out of the car first"},
  };
  for (const Case& c : cases) {
    Rig r;
    c.set(r.game);
    r.pm.PlayAs(kPlayAsModels[0].key, "Mandy");
    EXPECT_EQ(r.fake.creates, 0) << c.why;
    EXPECT_TRUE(r.Said(c.why)) << c.why;
  }
  Rig r;  // the GPS slots asked are 1, 2 and 3; the car is asked as (me, 0)
  r.pm.PlayAs(kPlayAsModels[0].key, "Mandy");
  const auto gps = r.Of(hash::HAS_ROUTE_IN_GPS_SLOT);
  ASSERT_EQ(gps.size(), 3u);
  EXPECT_EQ(gps[0].slots, std::vector<uint64_t>{1});
  EXPECT_EQ(gps[2].slots, std::vector<uint64_t>{3});
  EXPECT_EQ(r.Of(hash::GET_VEHICLE_PED_IS_USING)[0].slots, (std::vector<uint64_t>{0x11, 0x22, 0}));
}

TEST(PlayAs, OneAtATimeAndNotWhileBorrowed) {
  Rig r;
  r.pm.PlayAs(kPlayAsModels[0].key, "Mandy");
  r.pm.PlayAs(kPlayAsModels[1].key, "Vicki");
  EXPECT_EQ(r.fake.creates, 1);
  EXPECT_TRUE(r.Said(kModelChanging));
  r.Made(kMandy);
  r.pm.PlayAs(kPlayAsModels[1].key, "Vicki");
  EXPECT_EQ(r.fake.creates, 1);
  EXPECT_TRUE(r.Said(kGoBackFirst));
}

TEST(PlayAs, AnInvalidModelIsRefusedBeforeAnyCreate) {
  Rig r;
  r.pm.PlayAs(0xBAD, "Nobody");
  EXPECT_EQ(r.fake.creates, 0);
  EXPECT_TRUE(r.Said("not a valid person here"));
}

TEST(PlayAs, APedThatDidNotBecomeThePlayerIsDeleted) {
  Rig r;
  r.game.refuse_switch = true;
  r.pm.PlayAs(kPlayAsModels[0].key, "Mandy");
  r.Made(kMandy);
  EXPECT_FALSE(r.pm.borrowed());
  ASSERT_EQ(r.fake.removed.size(), 1u);
  EXPECT_EQ(r.fake.removed[0], kMandy);
  EXPECT_TRUE(r.Said(kDidNotSwitch));
  // Busy by the time the ped is made: deleted, no switch.
  r.game.refuse_switch = false;
  r.pm.PlayAs(kPlayAsModels[0].key, "Mandy");
  r.game.cutscene = true;
  r.game.calls.clear();
  r.Made(kVicki);
  EXPECT_TRUE(r.Of(hash::CHANGE_PLAYER_TO_PED).empty());
  ASSERT_EQ(r.fake.removed.size(), 2u);
  EXPECT_EQ(r.fake.removed[1], kVicki);
  // No ped made: nothing to delete, the next one may go.
  r.game.cutscene = false;
  r.pm.PlayAs(kPlayAsModels[0].key, "Mandy");
  r.Made({});
  EXPECT_FALSE(r.pm.changing());
  EXPECT_EQ(r.fake.removed.size(), 2u);
}

TEST(PlayAs, TasksAbandonEndsTheWaitAndALateAnswerIsIgnored) {
  Rig r;
  r.pm.PlayAs(kPlayAsModels[0].key, "Mandy");
  EXPECT_TRUE(r.pm.changing());
  r.tasks.Abandon();
  EXPECT_FALSE(r.pm.changing());
  r.pm.Abandon();
  r.Made(kMandy);
  EXPECT_FALSE(r.pm.borrowed());
  EXPECT_TRUE(r.Of(hash::CHANGE_PLAYER_TO_PED).empty());
}

TEST(BackToMe, GoesBackToTheOwnPedAndDeletesTheBorrowedOne) {
  Rig r;
  const EntityHandle own = r.game.me;
  r.PlayAsMandy(kMandy);
  r.game.calls.clear();
  EXPECT_TRUE(r.pm.BackToMe());
  const auto change = r.Of(hash::CHANGE_PLAYER_TO_PED);
  ASSERT_EQ(change.size(), 1u);
  EXPECT_EQ(change[0].slots, (std::vector<uint64_t>{7, own.lo, own.hi, 0, 0, 0}));
  EXPECT_EQ(r.Of(hash::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS)[0].slots[0], kMandy.lo);  // beside the borrowed ped
  EXPECT_EQ(r.game.me, own);
  EXPECT_FALSE(r.pm.borrowed());
  ASSERT_EQ(r.fake.removed.size(), 1u);
  EXPECT_EQ(r.fake.removed[0], kMandy);
  EXPECT_TRUE(r.Said(kBackToYourself));
  EXPECT_FALSE(r.pm.BackToMe());
  EXPECT_TRUE(r.Said(kYouAreYourself));
}

TEST(BackToMe, TheOwnPedGoneForgetsTheSwapAndBusyKeepsIt) {
  Rig r;
  const EntityHandle own = r.game.me;
  r.PlayAsMandy(kMandy);
  r.game.cutscene = true;
  EXPECT_FALSE(r.pm.BackToMe());
  EXPECT_TRUE(r.pm.borrowed());
  r.game.cutscene = false;
  r.game.exists[own.lo] = false;
  EXPECT_FALSE(r.pm.BackToMe());
  EXPECT_TRUE(r.Said(kOwnPedGone));
  EXPECT_FALSE(r.pm.borrowed());
  EXPECT_TRUE(r.fake.removed.empty());
}

TEST(BackToMe, RestoreOnlyFromALivingBorrowedPlayerAndElseOnlyForgets) {
  {
    Rig r;  // the game switched the player away from the borrowed ped meanwhile
    r.PlayAsMandy(kMandy);
    r.game.me = {0x31, 0x32};
    r.game.calls.clear();
    EXPECT_FALSE(r.pm.Restore());
    EXPECT_TRUE(r.Of(hash::CHANGE_PLAYER_TO_PED).empty());
    EXPECT_FALSE(r.pm.borrowed());
    EXPECT_TRUE(r.fake.removed.empty());
  }
  {
    Rig r;  // the borrowed ped is dead or dying
    r.PlayAsMandy(kMandy);
    r.game.dying.insert(kMandy.lo);
    r.game.calls.clear();
    EXPECT_FALSE(r.pm.Restore());
    const auto dead = r.Of(hash::IS_PED_DEAD_OR_DYING);
    ASSERT_EQ(dead.size(), 1u);
    EXPECT_EQ(dead[0].slots, (std::vector<uint64_t>{kMandy.lo, kMandy.hi, 1}));  // Worldsmith's (ped, 1)
    EXPECT_TRUE(r.Of(hash::CHANGE_PLAYER_TO_PED).empty());
    EXPECT_FALSE(r.pm.borrowed());
    EXPECT_TRUE(r.Said("not switched back"));
  }
}

TEST(BackToMe, RestoreBeforeUnloadGoesBackAndLetsTheBorrowedPedGo) {
  Rig r;
  const EntityHandle own = r.game.me;
  EXPECT_FALSE(r.pm.Restore());
  r.PlayAsMandy(kMandy);
  EXPECT_TRUE(r.pm.Restore());
  EXPECT_EQ(r.game.me, own);
  EXPECT_FALSE(r.pm.borrowed());
  EXPECT_TRUE(r.fake.removed.empty());  // queued steps are dropped on unload: the ped is only let go
}

TEST(PlayerModelMenu, ModelChangerAndBackRowsRunTheSwap) {
  Rig r;
  AddPlayerModelMenu(r.reg, &r.pm);
  r.Run("Vicki", "Story Characters (389)");
  ASSERT_EQ(r.fake.creates, 1);
  EXPECT_EQ(r.fake.model, kPlayAsModels[1].key);
  r.Made(kVicki);
  EXPECT_TRUE(r.pm.borrowed());
  r.Run("Back to my character");
  EXPECT_FALSE(r.pm.borrowed());
  EXPECT_EQ(r.reg.ResetAll(), 0u);  // actions only: nothing on
}

// ======================= Player Model: outfits =======================

TEST(OutfitPresets, SaveNeedsAModelChangerModel) {
  Rig r;
  r.game.outfit[r.game.me.lo] = 0x1234;
  r.pm.Save();
  EXPECT_TRUE(r.Said(kOutfitsOnModelsOnly));
  EXPECT_EQ(r.pm.SlotText(), "");
  EXPECT_TRUE(r.Of(hash::GET_EQUIPPED_OUTFIT_FOR_PED).empty());
}

TEST(OutfitPresets, SaveLoadClearOnTheSameModel) {
  Rig r;
  r.PlayAsMandy(kMandy);
  r.game.outfit[kMandy.lo] = 0xC0FFEE01;
  r.pm.SelectSlot(3);
  r.pm.Save();
  const auto eq = r.Of(hash::GET_EQUIPPED_OUTFIT_FOR_PED);
  ASSERT_EQ(eq.size(), 1u);
  EXPECT_EQ(eq[0].slots, (std::vector<uint64_t>{kMandy.lo, kMandy.hi}));
  EXPECT_EQ(r.pm.SlotText(), "Mandy outfit c0ffee01");  // the low 32 bits only
  r.pm.SelectSlot(1);
  EXPECT_EQ(r.pm.SlotText(), "");
  r.pm.SelectSlot(3);
  r.game.outfit[kMandy.lo] = 0x22;
  r.pm.Load();
  ASSERT_EQ(r.fake.wears.size(), 1u);
  EXPECT_EQ(r.fake.wears[0].ped, kMandy);
  EXPECT_EQ(r.fake.wears[0].outfit, 0xC0FFEE01u);
  r.Worn(true);
  r.pm.Clear();
  EXPECT_EQ(r.pm.SlotText(), "");
  r.pm.Load();
  EXPECT_EQ(r.fake.wears.size(), 1u);
  EXPECT_TRUE(r.Said("empty"));
}

TEST(OutfitPresets, LoadOnTheOwnCharacterPlaysAsTheModelThenWearsTheOutfit) {
  Rig r;
  const EntityHandle own = r.game.me;
  r.PlayAsMandy(kMandy);
  r.game.outfit[kMandy.lo] = 0x51;
  r.pm.Save();
  EXPECT_TRUE(r.pm.BackToMe());
  EXPECT_EQ(r.game.me, own);
  r.pm.Load();
  ASSERT_EQ(r.fake.creates, 2);
  EXPECT_EQ(r.fake.model, kPlayAsModels[0].key);
  EXPECT_TRUE(r.fake.wears.empty());
  r.Made(kVicki);  // a new Mandy ped
  ASSERT_EQ(r.fake.wears.size(), 1u);
  EXPECT_EQ(r.fake.wears[0].ped, kVicki);
  EXPECT_EQ(r.fake.wears[0].outfit, 0x51u);
}

TEST(OutfitPresets, LoadOnAnotherModelGoesBackFirst) {
  Rig r;
  r.PlayAsMandy(kMandy);
  r.game.outfit[kMandy.lo] = 0x51;
  r.pm.Save();
  r.pm.BackToMe();
  r.pm.PlayAs(kPlayAsModels[1].key, "Vicki");
  r.Made(kVicki);
  r.pm.Load();  // the slot holds Mandy: back to self, then Mandy, then the outfit
  ASSERT_EQ(r.fake.removed.size(), 2u);
  EXPECT_EQ(r.fake.removed[1], kVicki);
  ASSERT_EQ(r.fake.creates, 3);
  EXPECT_EQ(r.fake.model, kPlayAsModels[0].key);
}

// Task 9b: the XML pages read the slots (overlay thread) and load an outfit file's model and base outfit the same
// way as Load (model, then outfit); a favorites list's model is played as.
TEST(OutfitPresets, SlotAtGivesTheKeptSlotOrNothing) {
  Rig r;
  EXPECT_FALSE(r.pm.SlotAt(1));
  EXPECT_FALSE(r.pm.SlotAt(0));
  EXPECT_FALSE(r.pm.SlotAt(21));
  r.PlayAsMandy(kMandy);
  r.game.outfit[kMandy.lo] = 0xC0FFEE01;
  r.pm.SelectSlot(4);
  r.pm.Save();
  const auto s = r.pm.SlotAt(4);
  ASSERT_TRUE(s);
  EXPECT_EQ(s->model, kPlayAsModels[0].key);
  EXPECT_EQ(s->name, "Mandy");
  EXPECT_EQ(s->outfit, 0xC0FFEE01u);
  EXPECT_FALSE(r.pm.SlotAt(3));
}

TEST(OutfitPresets, LoadOutfitIsLoadModelThenOutfitForAnyRecord) {
  Rig r;
  r.pm.LoadOutfit(kPlayAsModels[1].key, "Vicki", 0x77);  // on the own character: the model first
  ASSERT_EQ(r.fake.creates, 1);
  EXPECT_EQ(r.fake.model, kPlayAsModels[1].key);
  EXPECT_TRUE(r.fake.wears.empty());
  r.Made(kVicki);
  ASSERT_EQ(r.fake.wears.size(), 1u);
  EXPECT_EQ(r.fake.wears[0].outfit, 0x77u);
  r.Worn(true);
  r.pm.LoadOutfit(kPlayAsModels[1].key, "Vicki", 0x78);  // already that model: only the outfit
  EXPECT_EQ(r.fake.creates, 1);
  ASSERT_EQ(r.fake.wears.size(), 2u);
  EXPECT_EQ(r.fake.wears[1].ped, kVicki);
  EXPECT_EQ(r.fake.wears[1].outfit, 0x78u);
}

TEST(OutfitPresets, PlayModelSwitchesOrSaysYouAreItAlready) {
  Rig r;
  r.pm.PlayModel(kPlayAsModels[0].key, "Mandy");
  ASSERT_EQ(r.fake.creates, 1);
  r.Made(kMandy);
  EXPECT_TRUE(r.pm.borrowed());
  r.pm.PlayModel(kPlayAsModels[0].key, "Mandy");
  EXPECT_EQ(r.fake.creates, 1);
  EXPECT_TRUE(r.Said("you are Mandy already"));
  r.pm.PlayModel(kPlayAsModels[1].key, "Vicki");  // another model: back to yourself first, then Vicki
  ASSERT_EQ(r.fake.removed.size(), 1u);
  EXPECT_EQ(r.fake.removed[0], kMandy);
  EXPECT_EQ(r.fake.creates, 2);
  EXPECT_EQ(r.fake.model, kPlayAsModels[1].key);
}

TEST(OutfitPresets, UndoPutsBackTheOutfitBeforeTheLastWear) {
  Rig r;
  r.PlayAsMandy(kMandy);
  r.pm.Undo();
  EXPECT_TRUE(r.Said("nothing to undo"));
  r.game.outfit[kMandy.lo] = 0x51;
  r.pm.Save();
  r.game.outfit[kMandy.lo] = 0x77;  // the look changed since
  r.pm.Load();
  r.Worn(true);
  r.game.outfit[kMandy.lo] = 0x51;
  r.pm.Undo();
  ASSERT_EQ(r.fake.wears.size(), 2u);
  EXPECT_EQ(r.fake.wears[1].outfit, 0x77u);
  r.Worn(true);
  r.pm.Undo();  // one level
  EXPECT_EQ(r.fake.wears.size(), 2u);
}

TEST(OutfitPresets, OneWearAtATimeAndAFailedWearChangesNothing) {
  Rig r;
  r.PlayAsMandy(kMandy);
  r.game.outfit[kMandy.lo] = 0x51;
  r.pm.Save();
  r.game.outfit[kMandy.lo] = 0x77;
  r.pm.Load();
  r.pm.Load();
  EXPECT_EQ(r.fake.wears.size(), 1u);
  EXPECT_TRUE(r.Said(kOutfitBusy));
  r.Worn(false);
  EXPECT_TRUE(r.Said("not applied"));
  r.pm.Undo();
  EXPECT_TRUE(r.Said("nothing to undo"));
}

TEST(OutfitPresets, LockOutfitPutsBackALookTheGameChanged) {
  Rig r;
  AddPlayerModelMenu(r.reg, &r.pm);
  r.PlayAsMandy(kMandy);
  r.game.outfit[kMandy.lo] = 0x51;
  const int lock = r.Id("Lock outfit");
  r.Send(lock, true);
  EXPECT_TRUE(r.reg.IsTicking(lock));
  r.reg.Tick(1);
  EXPECT_TRUE(r.fake.wears.empty());  // unchanged
  r.game.outfit[kMandy.lo] = 0x99;     // the game changed the look
  r.reg.Tick(10000);
  ASSERT_EQ(r.fake.wears.size(), 1u);
  EXPECT_EQ(r.fake.wears[0].ped, kMandy);
  EXPECT_EQ(r.fake.wears[0].outfit, 0x51u);
  r.reg.Tick(20000);  // still being put on: not asked again
  EXPECT_EQ(r.fake.wears.size(), 1u);
  r.Worn(true);
  r.game.outfit[kMandy.lo] = 0x51;
  // A preset loaded while locked becomes the locked look.
  r.game.outfit[kMandy.lo] = 0x60;
  r.pm.Save();
  r.game.outfit[kMandy.lo] = 0x51;
  r.pm.Load();
  r.Worn(true);
  r.game.outfit[kMandy.lo] = 0x60;
  r.reg.Tick(30000);
  EXPECT_EQ(r.fake.wears.size(), 2u);
  // Off: no more checks; ResetAll covers it.
  EXPECT_EQ(r.reg.ResetAll(), 1u);
  EXPECT_FALSE(r.pm.locked());
  r.game.outfit[kMandy.lo] = 0x01;
  r.reg.Tick(40000);
  EXPECT_EQ(r.fake.wears.size(), 2u);
}

// Task 9a (8f1 minor): a value set from config.json does not say "needs a model": only a press does. (CONFIG.md
// saves no Player Model row, so Lock outfit has no key; the row still stays quiet on the file path.)
TEST(OutfitPresets, LockOutfitFromTheFileSaysNothing) {
  Rig r;
  AddPlayerModelMenu(r.reg, &r.pm);
  const int lock = r.Id("Lock outfit");
  EXPECT_EQ(r.reg.row(lock).config_key, "");
  Change c;
  c.id = lock;
  c.kind = ItemKind::Toggle;
  c.on = true;
  r.reg.ApplyFromFile(c);
  r.Pump();
  EXPECT_TRUE(r.pm.locked());
  EXPECT_EQ(std::count(r.said.begin(), r.said.end(), std::string(kOutfitsOnModelsOnly)), 0);
  r.Send(lock, false);
  r.Send(lock, true);  // a press does say it
  EXPECT_EQ(std::count(r.said.begin(), r.said.end(), std::string(kOutfitsOnModelsOnly)), 1);
}

TEST(OutfitPresets, LockOnTheOwnCharacterDoesNothing) {
  Rig r;
  r.pm.SetLock(true);
  EXPECT_EQ(std::count(r.said.begin(), r.said.end(), std::string(kOutfitsOnModelsOnly)), 1);
  r.game.outfit[r.game.me.lo] = 0x99;
  r.pm.LockTick();
  r.game.outfit[r.game.me.lo] = 0x98;
  r.pm.LockTick();
  EXPECT_EQ(std::count(r.said.begin(), r.said.end(), std::string(kOutfitsOnModelsOnly)), 1);  // said once
  EXPECT_TRUE(r.fake.wears.empty());
  EXPECT_TRUE(r.Of(hash::GET_EQUIPPED_OUTFIT_FOR_PED).empty());
}

TEST(OutfitPresets, SlotRowsUseTheSelectedSlot) {
  Rig r;
  AddPlayerModelMenu(r.reg, &r.pm);
  r.PlayAsMandy(kMandy);
  r.game.outfit[kMandy.lo] = 0xAB;
  r.Send(r.Id("Slot"), false, 7);
  r.Run("Save current outfit here");
  EXPECT_EQ(r.reg.row(r.Id("In this slot")).info(), "Mandy outfit 000000ab");
  r.Send(r.Id("Slot"), false, 8);
  EXPECT_EQ(r.reg.row(r.Id("In this slot")).info(), "");
  r.Send(r.Id("Slot"), false, 7);
  r.Run("Clear this slot");
  EXPECT_EQ(r.reg.row(r.Id("In this slot")).info(), "");
}

// ======================= Worldsmith's backend =======================

TEST(WorldsmithModelBackend, WearRunsRequestOutfitFromPedThenAppliesAndReleases) {
  Rig r;
  r.task_game.SetOwned(task_hash::OUTFIT_TASK);
  const ModelBackend b = WorldsmithModelBackend(r.tasks);
  ASSERT_TRUE(b.complete());
  std::optional<bool> got;
  b.wear(kMandy, 0xC0FFEE01, [&](bool ok) { got = ok; });
  r.Pump();
  const auto req = r.Of(task_hash::REQUEST_OUTFIT_FROM_PED);
  ASSERT_EQ(req.size(), 1u);
  EXPECT_EQ(req[0].slots, (std::vector<uint64_t>{kMandy.lo, kMandy.hi, 0xC0FFEE01, 0, FakeTaskGame::kToken}));
  r.task_game.Finish(0, kOutfitObj);
  r.Pump();
  r.Pump();
  const auto apply = r.Of(hash::APPLY_INVENTORY_ITEM_TO_PED);
  ASSERT_EQ(apply.size(), 1u);
  EXPECT_EQ(apply[0].slots, (std::vector<uint64_t>{kMandy.lo, kMandy.hi, kOutfitObj.lo, kOutfitObj.hi, 0}));
  const auto rel = r.Of(hash::RELEASE_OUTFIT);
  ASSERT_EQ(rel.size(), 1u);
  EXPECT_EQ(rel[0].slots, (std::vector<uint64_t>{kOutfitObj.lo, kOutfitObj.hi}));
  ASSERT_TRUE(got.has_value());
  EXPECT_TRUE(*got);  // APPLY's low byte (0x01)
}

TEST(WorldsmithModelBackend, AResultWithZeroLow32BitsIsNotApplied) {
  Rig r;
  r.task_game.SetOwned(task_hash::OUTFIT_TASK);
  const ModelBackend b = WorldsmithModelBackend(r.tasks);
  std::optional<bool> got;
  b.wear(kMandy, 0x51, [&](bool ok) { got = ok; });
  r.Pump();
  r.task_game.Finish(0, {0xFFFF'FFFF'0000'0000ull, 0x88});  // outfit.rs:109: o[0] as u32 != 0
  r.Pump();
  r.Pump();
  EXPECT_TRUE(r.Of(hash::APPLY_INVENTORY_ITEM_TO_PED).empty());
  EXPECT_TRUE(r.Of(hash::RELEASE_OUTFIT).empty());
  ASSERT_TRUE(got.has_value());
  EXPECT_FALSE(*got);
  bool zero_called = false;
  b.wear(kMandy, 0, [&](bool ok) { zero_called = !ok; });  // wear_hash: o != 0
  EXPECT_TRUE(zero_called);
  EXPECT_EQ(r.Of(task_hash::REQUEST_OUTFIT_FROM_PED).size(), 1u);
}

TEST(WorldsmithModelBackend, RemoveIsPeoplesDeleteOnAPedTaskThread) {
  Rig r;
  const ModelBackend b = WorldsmithModelBackend(r.tasks);
  r.game.exists[kMandy.lo] = true;
  b.remove(kMandy);
  EXPECT_TRUE(r.Of(hash::DELETE_PED).empty());
  r.Pump();
  const auto m = r.Of(hash::SET_ENTITY_AS_MISSION_ENTITY);
  ASSERT_EQ(m.size(), 1u);
  EXPECT_EQ(m[0].slots, (std::vector<uint64_t>{kMandy.lo, kMandy.hi, 1, 1}));
  const auto d = r.Of(hash::DELETE_PED);
  ASSERT_EQ(d.size(), 1u);
  EXPECT_EQ(d[0].pointee, kMandy);
}

TEST(WorldsmithModelBackend, ValidAndCreateAreThePedSpawn) {
  Rig r;
  const ModelBackend b = WorldsmithModelBackend(r.tasks);
  EXPECT_TRUE(b.valid(kPlayAsModels[0].key));
  EXPECT_EQ(r.Of(hash::IS_MODEL_VALID)[0].slots, std::vector<uint64_t>{kPlayAsModels[0].key});
  EntityHandle got{9, 9};
  b.create(kPlayAsModels[0].key, {1, 2, 3}, 90.0f, [&](EntityHandle e) { got = e; });
  r.Pump();
  const auto creates = r.Of(task_hash::CREATE_PED);
  ASSERT_EQ(creates.size(), 1u);
  EXPECT_EQ(creates[0].slots, PedCells(kPlayAsModels[0].key, {1, 2, 3}, 90.0f, FakeTaskGame::kToken));
  r.task_game.Finish(0, kMandy);
  r.Pump();
  r.Pump();
  EXPECT_EQ(got, kMandy);
}

// ======================= Player Model Menu: Soft swap (the story keeps working) =======================
// Soft swap plan Task 4: the page over the engine (soft_swap.h) and the fake game of soft_swap_world.h. Leonida's
// behaviour: docs/soft-swap-map.md.

namespace {

namespace sw = leonida::testing::soft_swap_world;
namespace ss = leonida::features::soft_swap;

constexpr uint32_t kVickiValue = 0x00000008;  // Vicki's map value in the fake game
constexpr const char* kSoftPage = "Soft swap (the story keeps working)";

// The picker row (Change into > <category> > <label>) of a model, by its label.
int PickerId(const FeatureRegistry& reg, std::string_view label) {
  for (int id = 1; id <= int(reg.size()); ++id) {
    const RowSpec& s = reg.row(id);
    if (s.path.size() >= 3 && s.path[1] == kSoftPage && s.path[2] == "Change into" && s.label == label) return id;
  }
  ADD_FAILURE() << "no picker row " << label;
  return 0;
}

// The Player Model Menu over a live soft swap page: its own SoftSwap, attached to a fake game whose player's body is
// `body` (by map value). `extra` adds models to the game's map first.
struct SwapRig : Rig {
  sw::World w;
  ss::SoftSwap swap;
  SoftSwapPage page;
  std::vector<std::string> lines;

  explicit SwapRig(uint32_t body = sw::kBodyValue, std::map<uint64_t, uint32_t> extra = {}) {
    // The body model is the one the page plays as: Mandy's key at the fake body's map value, and Vicki's at its own.
    w.entries.erase(sw::kBodyKey);
    w.entries[kPlayAsModels[0].key] = sw::kBodyValue;
    w.entries[kPlayAsModels[1].key] = kVickiValue;
    for (const auto& [k, v] : extra) w.entries[k] = v;
    w.Build(body);
    page.swap = &swap;
    page.unavailable = AttachSoftSwap(swap, sw::Borrow(w.mem), w.t);
    page.log = [this](std::string_view t) { lines.emplace_back(t); };
    AddPlayerModelMenu(reg, &pm, &page);
  }
  // The game builds the player from the model with map value `value` (its info pointer at [[local_player]+0x20]).
  void BodyIs(uint32_t value) { w.mem.Put64(sw::World::kPed + 0x20, sw::World::InfoAt(value)); }
  int SubmitId() const { return Id("Swap now (then load a save)", kSoftPage); }
  // In-game fix 3: the page is three choices. Choose a model in Change into, Submit, and the fake create completes.
  void Choose(std::string_view label) { Send(PickerId(reg, label)); }
  void Submit() { Send(SubmitId()); }
  void Undo() { Send(Id("Undo swap", kSoftPage)); }
  // Choose, Submit and let the play-as finish with `ped`, which wears `outfit` (the body's outfit at switch-on).
  void Go(std::string_view label = "Mandy", EntityHandle ped = kMandy, uint32_t outfit = 0) {
    Choose(label);
    Submit();
    game.outfit[ped.lo] = outfit;
    Made(ped);
    reg.Tick(now);  // the switch-on happens on the first tick after the play-as (the game's body is there)
  }
  std::string Status() const { return reg.row(Id("Status", kSoftPage)).info(); }
  bool Logged(std::string_view t) const {
    for (const auto& l : lines)
      if (l.find(t) != std::string::npos) return true;
    return false;
  }
};

std::filesystem::path FreshLogDir() {
  static std::atomic<int> n{0};
  const auto tick = std::chrono::steady_clock::now().time_since_epoch().count();
  auto dir = std::filesystem::temp_directory_path() /
             ("leonida-soft-swap-page-" + std::to_string(tick) + "-" + std::to_string(++n));
  std::filesystem::create_directories(dir);
  return dir;
}
std::string ReadAll(const std::filesystem::path& p) {
  std::ifstream f(p, std::ios::binary);
  std::stringstream s;
  s << f.rdbuf();
  return s.str();
}

}  // namespace

TEST(SoftSwapPage, RowsAreTheThreeChoices) {
  SwapRig r;
  ASSERT_EQ(r.page.unavailable, "");
  Menu m = BuildMenu(r.reg);
  const Page& root = SubPage(m, m.GetPage(0), "Player Model Menu");
  EXPECT_EQ(Labels(SubPage(m, root, kSoftPage)),
            (std::vector<std::string>{"Character to change", "Change into", "Chosen", "Swap now (then load a save)",
                                      "Undo swap", Na("Keep the model's walk & voice"), "Tip", "Mask checks (read-only)",
                                      "Status"}));
  EXPECT_EQ(r.reg.row(r.Id("Tip", kSoftPage)).info(), "keep a save from before the swap; load from the pause menu");
  EXPECT_EQ(r.reg.row(r.Id("Character to change", kSoftPage)).options, (std::vector<std::string>{"Lucia", "Jason"}));
  EXPECT_EQ(r.reg.row(r.Id("Chosen", kSoftPage)).info(), "none yet: pick one in Change into");
  EXPECT_EQ(r.reg.row(r.Id("Shops & items on a model")).info(), "need Soft swap");
  r.Choose("Mandy");
  EXPECT_EQ(r.reg.row(r.Id("Chosen", kSoftPage)).info(), "Mandy");
  EXPECT_EQ(r.Status(), "off");
  EXPECT_EQ(r.fake.creates, 0);  // picking does not play as it
}

TEST(SoftSwapPage, SubmitPlaysAsThenSwitchesOn) {
  SwapRig r;
  const auto before = r.w.mem.bytes;
  const EntityHandle own = r.game.me;
  r.Choose("Mandy");
  r.Submit();
  ASSERT_EQ(r.fake.creates, 1);  // one play-as of the chosen key
  EXPECT_EQ(r.fake.model, kPlayAsModels[0].key);
  EXPECT_FALSE(r.swap.active(ss::kLucia));  // waits for the ped
  EXPECT_TRUE(r.w.mem.cas_done.empty());
  r.game.outfit[kMandy.lo] = 0xB0D1;
  r.Made(kMandy);
  EXPECT_FALSE(r.swap.active(ss::kLucia));  // not inside the play-as: the first tick does it
  r.reg.Tick(r.now);
  ASSERT_TRUE(r.swap.active(ss::kLucia));
  // The map's two writes, in its order: T1 Lucia's map slot gets the body's value, T2 the body's info +0x60 gets
  // Lucia's key. Nothing else.
  ASSERT_EQ(r.w.mem.cas_done.size(), 2u);
  EXPECT_EQ(r.w.mem.cas_done[0], std::make_pair(r.w.slot_of.at(sw::kLuciaKey), uint64_t{sw::kBodyValue}));
  EXPECT_EQ(r.w.mem.cas_done[1], std::make_pair(sw::World::InfoAt(sw::kBodyValue) + 0x60, sw::kLuciaKey));
  EXPECT_EQ(r.w.Slot(sw::kLuciaKey), sw::kBodyValue);
  EXPECT_EQ(r.w.KeyOf(sw::kBodyValue), sw::kLuciaKey);
  EXPECT_TRUE(r.Logged("soft swap ON: map slot "));
  EXPECT_TRUE(r.Logged("soft swap keep look: body outfit 0000b0d1 saved"));
  EXPECT_EQ(r.Status(), "ON for Lucia: now load a save");
  // The feature tick re-asserts a field the game put back to its original (Leonida's main tick), no toggle needed.
  r.w.mem.Put32(r.w.slot_of.at(sw::kLuciaKey), sw::kLuciaValue);
  r.reg.Tick(r.now);
  EXPECT_EQ(r.w.Slot(sw::kLuciaKey), sw::kBodyValue);
  // Undo swap: the fake memory is the original again and you are your own character.
  r.Undo();
  EXPECT_FALSE(r.swap.active(ss::kLucia));
  EXPECT_EQ(r.w.mem.bytes, before);
  EXPECT_EQ(r.game.me, own);
  EXPECT_EQ(r.Status(), "Lucia off (load your save)");
  // The row reset (ResetAll, before an unload) undoes it too, and counts the swap once.
  r.Go();
  ASSERT_TRUE(r.swap.active(ss::kLucia));
  EXPECT_EQ(r.reg.ResetAll(), 1u);
  EXPECT_FALSE(r.swap.active(ss::kLucia));
  EXPECT_EQ(r.w.mem.bytes, before);
}

TEST(SoftSwapPage, SubmitRefusesWithoutAChoice) {
  SwapRig r;
  const auto before = r.w.mem.bytes;
  r.Submit();
  EXPECT_EQ(r.fake.creates, 0);
  EXPECT_TRUE(r.w.mem.cas_done.empty());
  EXPECT_EQ(r.w.mem.bytes, before);
  EXPECT_EQ(r.Status(), "none yet: pick one in Change into");
  EXPECT_TRUE(r.Logged("soft swap refused: none yet: pick one in Change into"));
}

TEST(SoftSwapPage, SubmitRefusesJason) {
  SwapRig r;
  r.Choose("Mandy");
  r.Send(r.Id("Character to change", kSoftPage), false, 0, 1);  // Jason
  r.Submit();
  EXPECT_EQ(r.fake.creates, 0);
  EXPECT_TRUE(r.w.mem.cas_done.empty());
  EXPECT_EQ(r.Status(), "Jason: not on PC yet (Lucia only for now)");
  r.Send(r.Id("Character to change", kSoftPage), false, 0, 0);  // Lucia again
  r.Submit();
  EXPECT_EQ(r.fake.creates, 1);
}

TEST(SoftSwapPage, SubmitRefusesWhenTargetsMissing) {
  sw::World w;
  w.Build();
  ss::SwapTargets t = w.t;
  t.local_player.reset();
  t.model_info_bits.reset();
  ss::SoftSwap swap;
  SoftSwapPage page{&swap, AttachSoftSwap(swap, sw::Borrow(w.mem), t), {}};
  EXPECT_NE(page.unavailable.find("model_info_bits, local_player not found"), std::string::npos) << page.unavailable;
  Rig r;
  AddPlayerModelMenu(r.reg, &r.pm, &page);
  r.Send(PickerId(r.reg, "Mandy"));
  r.Send(r.Id("Swap now (then load a save)", kSoftPage));
  EXPECT_EQ(r.fake.creates, 0);
  EXPECT_TRUE(w.mem.cas_done.empty());
  EXPECT_EQ(r.reg.row(r.Id("Status", kSoftPage)).info(), page.unavailable);
  // The notes about the swap stay greyed with the target reason.
  const RowSpec& shops = r.reg.row(r.Id("Shops & items on a model"));
  EXPECT_FALSE(shops.available());
  EXPECT_EQ(shops.unavailable, page.unavailable);
  ExpectDisabledRowsEnqueueNothing(r);
  // No memory: greyed as well. Every target found and the memory there: live.
  ss::SoftSwap other;
  EXPECT_EQ(AttachSoftSwap(other, nullptr, w.t), "the game's memory is not attached");
  EXPECT_EQ(AttachSoftSwap(other, sw::Borrow(w.mem), w.t), "");
  // Nothing attached in this process (no game): the process page is greyed.
  EXPECT_FALSE(ProcessSoftSwapPage().unavailable.empty());
}

// The engine refuses (the body is still Lucia's own: R3): the play-as happened, the swap stays off, Status says why.
TEST(SoftSwapPage, EngineRefusalLeavesTheSwapOff) {
  SwapRig r(sw::kLuciaValue);
  const auto before = r.w.mem.bytes;
  r.Go();
  for (int i = 0; i < 400; ++i) r.reg.Tick(r.now);  // the switch-on retries until its deadline
  EXPECT_FALSE(r.swap.active(ss::kLucia));
  EXPECT_TRUE(r.w.mem.cas_done.empty());
  EXPECT_EQ(r.w.mem.bytes, before);
  EXPECT_EQ(r.Status(), "could not switch on: " + std::string(ss::kChangeModelFirst));
  EXPECT_TRUE(r.Logged("soft swap refused: could not switch on: change model first (you are Jason / Lucia)"));
  EXPECT_EQ(r.reg.ResetAll(), 0u);
  r.Undo();  // never refused
  EXPECT_EQ(r.Status(), ss::kWasNotOn);
}

// Leonida's R0: a model or outfit change under way, or no player ped; Status "busy, try again". Nothing written.
// Undo swap is never refused.
TEST(SoftSwapPage, SubmitRefusedWhileBusyOrNoPlayer) {
  SwapRig r;
  r.Run("Mandy", "Story Characters (389)");  // a Model Changer play-as waits for its ped
  ASSERT_TRUE(r.pm.busy());
  r.Choose("Mandy");
  r.Submit();
  EXPECT_EQ(r.fake.creates, 1);  // only Model Changer's
  EXPECT_FALSE(r.swap.active(ss::kLucia));
  EXPECT_TRUE(r.w.mem.cas_done.empty());
  EXPECT_EQ(r.Status(), ss::kBusy);
  EXPECT_TRUE(r.Logged(kSoftSwapR0Log));
  r.Made({});  // the change ends (no ped)
  ASSERT_FALSE(r.pm.busy());
  r.lines.clear();
  r.game.me = {};  // PLAYER_PED_ID gives no ped
  r.Submit();
  EXPECT_EQ(r.fake.creates, 1);
  EXPECT_EQ(r.Status(), ss::kBusy);
  EXPECT_TRUE(r.Logged(kSoftSwapR0Log));
  r.game.me = {0x11, 0x22};
  // On, then an outfit change under way: Undo swap still undoes.
  const auto before = r.w.mem.bytes;
  r.Go();
  ASSERT_TRUE(r.swap.active(ss::kLucia));
  r.Undo();
  EXPECT_FALSE(r.swap.active(ss::kLucia));
  EXPECT_EQ(r.w.mem.bytes, before);
}

// A failed play-as shows its reason in Status and leaves the swap off.
TEST(SoftSwapPage, FailedPlayAsShowsItsReason) {
  SwapRig r;
  r.Choose("Mandy");
  r.Submit();
  r.Made({});  // the model would not load
  EXPECT_FALSE(r.swap.active(ss::kLucia));
  EXPECT_NE(r.Status().find("could not make her here"), std::string::npos) << r.Status();
}

// "Soft swap body: switch the swap off first": no Model Changer body change while the swap is on.
TEST(SoftSwapPage, PickChangeRefusedWhileOn) {
  SwapRig r;
  r.Go();
  ASSERT_TRUE(r.swap.active(ss::kLucia));
  r.said.clear();
  r.Run("Mandy", "Story Characters (389)");
  EXPECT_EQ(r.fake.creates, 1);
  EXPECT_TRUE(r.Said(kSoftSwapBodyOn));
  r.said.clear();
  r.pm.PlayModel(kPlayAsModels[1].key, kPlayAsModels[1].name);  // an XML favorite
  r.pm.LoadOutfit(kPlayAsModels[1].key, kPlayAsModels[1].name, 0x1234);  // an XML outfit
  EXPECT_EQ(r.fake.creates, 1);
  EXPECT_TRUE(r.Said(kSoftSwapBodyOn));
  EXPECT_TRUE(r.swap.active(ss::kLucia));
  // Undo swap: the pick goes through again.
  r.Undo();
  r.Run("Mandy", "Story Characters (389)");
  EXPECT_EQ(r.fake.creates, 2);
}

TEST(SoftSwapPage, StatusShowsWhatIsSwapped) {
  SwapRig r;
  EXPECT_EQ(r.Status(), "off");
  r.Go();
  EXPECT_EQ(r.Status(), "ON for Lucia: now load a save");  // Leonida's Status text (menu 0x60213)
  // A field the game changed is reported (the tick leaves a third value alone).
  r.w.mem.Put64(sw::World::InfoAt(sw::kBodyValue) + 0x60, 0x999);
  r.reg.Tick(r.now);
  EXPECT_NE(r.Status().find("changed by the game"), std::string::npos) << r.Status();
  r.w.mem.Put64(sw::World::InfoAt(sw::kBodyValue) + 0x60, sw::kLuciaKey);
  r.reg.Tick(r.now);
  EXPECT_EQ(r.Status(), "ON for Lucia: now load a save");
  r.Undo();
  EXPECT_EQ(r.Status(), "Lucia off (load your save)");
}

TEST(SoftSwapPage, UndoSwapRestoresAndGoesBack) {
  SwapRig r;
  const auto before = r.w.mem.bytes;
  const EntityHandle own = r.game.me;
  r.Go();
  ASSERT_TRUE(r.swap.active(ss::kLucia));
  ASSERT_EQ(r.game.me, kMandy);
  r.Undo();
  EXPECT_FALSE(r.swap.active(ss::kLucia));
  EXPECT_EQ(r.w.mem.bytes, before);
  EXPECT_EQ(r.game.me, own);
  ASSERT_EQ(r.fake.removed.size(), 1u);
  EXPECT_EQ(r.fake.removed[0], kMandy);
  EXPECT_EQ(r.Status(), "Lucia off (load your save)");
}

TEST(SoftSwapPage, SubmitFromABorrowedPedGoesBackFirst) {
  SwapRig r;
  const EntityHandle own = r.game.me;
  r.PlayAsMandy(kMandy);  // Model Changer's play-as: borrowed
  ASSERT_TRUE(r.pm.borrowed());
  r.Choose(kPlayAsModels[1].name);
  r.Submit();
  EXPECT_EQ(r.game.me, own);  // back to your own character first
  ASSERT_EQ(r.fake.removed.size(), 1u);
  EXPECT_EQ(r.fake.removed[0], kMandy);
  ASSERT_EQ(r.fake.creates, 2);
  EXPECT_EQ(r.fake.model, kPlayAsModels[1].key);
  r.Made(kVicki);
  r.BodyIs(kVickiValue);
  r.reg.Tick(r.now);
  EXPECT_TRUE(r.swap.active(ss::kLucia));
  EXPECT_EQ(r.game.me, kVicki);
}

TEST(SoftSwapPage, RowsStayGreyedWhereThePortDoesNotDoThem) {
  SwapRig r;
  const RowSpec& voice = r.reg.row(r.Id("Keep the model's walk & voice", kSoftPage));
  EXPECT_FALSE(voice.available());
  // Ruling R7: the reason is the PS5 data-address rule, not the natives the spec named.
  EXPECT_NE(voice.unavailable.find("PS5 data addresses"), std::string::npos) << voice.unavailable;
  EXPECT_EQ(voice.unavailable.find("0x6cd1e10"), std::string::npos);
  EXPECT_EQ(voice.unavailable.find("0x6c7c390"), std::string::npos);
  ExpectDisabledRowsEnqueueNothing(r);
}

// The picker offers Leonida's categories without the animals.
TEST(SoftSwapPage, PickerHasNoAnimals) {
  SwapRig r;
  size_t humans = 0, picker = 0, changer = 0;
  for (size_t i = 0; i < leonida_tables::kModelsCount; ++i)
    if (!IsAnimalModel(leonida_tables::kModels[i].model)) ++humans;
  EXPECT_LT(humans, leonida_tables::kModelsCount);
  for (int id = 1; id <= int(r.reg.size()); ++id) {
    const RowSpec& s = r.reg.row(id);
    if (s.path.size() >= 3 && s.path[1] == kSoftPage && s.path[2] == "Change into") {
      ++picker;
      EXPECT_NE(s.path.back().rfind("Animals: ", 0), 0u) << s.path.back();
      EXPECT_NE(s.label, "American Foxhound");
      EXPECT_TRUE(s.available());
    }
    if (s.path.size() >= 3 && s.path[1] == "Model Changer") ++changer;
  }
  EXPECT_EQ(picker, humans);
  EXPECT_EQ(changer, leonida_tables::kModelsCount);
  // A category left empty is not offered (every "Animals: ..." one is all animals).
  Menu m = BuildMenu(r.reg);
  const Page& root = SubPage(m, m.GetPage(0), "Player Model Menu");
  const Page& change = SubPage(m, SubPage(m, root, kSoftPage), "Change into");
  for (const std::string& l : Labels(change)) EXPECT_NE(l.rfind("Animals: ", 0), 0u) << l;
}

// The swap's tick runs with no toggle: from the start, whenever the swap is on.
TEST(SoftSwapPage, TickRunsWithoutAToggle) {
  SwapRig r;
  EXPECT_TRUE(r.reg.IsTicking(r.Id("Status", kSoftPage)));
  EXPECT_TRUE(r.reg.AnyTicking());
  r.reg.Tick(r.now);  // off: nothing
  r.Go();
  r.w.mem.Put32(r.w.slot_of.at(sw::kLuciaKey), sw::kLuciaValue);
  r.game.calls.clear();
  r.reg.Tick(r.now);
  EXPECT_EQ(r.w.Slot(sw::kLuciaKey), sw::kBodyValue);  // re-asserted
  bool requested = false;
  for (const auto& c : r.game.calls) requested = requested || c.hash == hash::REQUEST_MODEL;
  EXPECT_TRUE(requested);
  r.Undo();
  r.w.mem.Put32(r.w.slot_of.at(sw::kLuciaKey), sw::kLuciaValue);
  r.reg.Tick(r.now);
  EXPECT_EQ(r.w.Slot(sw::kLuciaKey), sw::kLuciaValue);  // off: left alone
}

// The CoreStop path (core/main.cpp): with the swap on and no script tick, UndoSoftSwapOnStop restores the game's
// data through the memory the swap went through, logs Leonida's line, and queues or calls no native.
TEST(SoftSwapPage, CoreStopUndoesTheSwap) {
  sw::World w;
  // Whatever fails below, the process-wide swap is left off and detached from `w` for the tests after this one.
  struct Detach {
    ~Detach() {
      ss::ProcessSwap().UndoAll({});
      ss::ProcessSwap().Attach(nullptr, ss::SwapTargets{});
    }
  } detach;
  w.entries.erase(sw::kBodyKey);
  w.entries[kPlayAsModels[0].key] = sw::kBodyValue;  // the body is the model Swap now plays as (Mandy)
  w.Build();
  const auto before = w.mem.bytes;
  ASSERT_TRUE(ss::ProcessSwap().Attach(sw::Borrow(w.mem), w.t));
  {
    Rig r;
    SoftSwapPage page{&ss::ProcessSwap(), "", {}};
    AddPlayerModelMenu(r.reg, &r.pm, &page);
    r.Send(PickerId(r.reg, "Mandy"));
    r.Send(r.Id("Swap now (then load a save)", kSoftPage));
    r.Made(kMandy);
    r.reg.Tick(r.now);
    ASSERT_TRUE(ss::ProcessSwap().active(ss::kLucia));
    ASSERT_NE(w.mem.bytes, before);
    const size_t calls = r.game.calls.size();
    const LogFile log(FreshLogDir());
    ss::UndoSoftSwapOnStop(log);
    EXPECT_FALSE(ss::ProcessSwap().active(ss::kLucia));
    EXPECT_EQ(w.mem.bytes, before);
    EXPECT_EQ(r.game.calls.size(), calls);  // no native called
    EXPECT_TRUE(r.jobs.empty());            // none queued
    EXPECT_NE(ReadAll(log.path()).find("soft swap: menu reload / unload, undoing it"), std::string::npos);
  }
  EXPECT_TRUE(ss::ProcessSwap().Attach(nullptr, ss::SwapTargets{}));  // nothing on: detaching is allowed
}

// In-game fix 1: the model natives the swap's main tick and undo make (Xbox natives by purpose).
namespace {
std::vector<Recorded> ModelCalls(const Game& g) {
  std::vector<Recorded> out;
  for (const auto& c : g.calls)
    if (c.hash == hash::REQUEST_MODEL || c.hash == hash::SET_MODEL_AS_NO_LONGER_NEEDED) out.push_back(c);
  return out;
}
}  // namespace

TEST(SoftSwapPage, RequestsTheBodyModelEvery150Ticks) {
  SwapRig r;
  r.Go();
  ASSERT_TRUE(r.swap.active(ss::kLucia));
  EXPECT_TRUE(ModelCalls(r.game).empty());
  r.reg.Tick(r.now);  // the first tick after the switch-on
  auto calls = ModelCalls(r.game);
  ASSERT_EQ(calls.size(), 1u);
  EXPECT_EQ(calls[0].hash, hash::REQUEST_MODEL);
  ASSERT_EQ(calls[0].slots.size(), 2u);
  EXPECT_EQ(calls[0].slots[0], kPlayAsModels[0].key);
  EXPECT_EQ(calls[0].slots[1], 0u);
  EXPECT_TRUE(r.Logged("soft swap watch: player info "));
  for (int i = 0; i < 149; ++i) r.reg.Tick(r.now);
  EXPECT_EQ(ModelCalls(r.game).size(), 1u);
  r.reg.Tick(r.now);  // tick 151
  calls = ModelCalls(r.game);
  ASSERT_EQ(calls.size(), 2u);
  EXPECT_EQ(calls[1].hash, hash::REQUEST_MODEL);
  EXPECT_EQ(calls[1].slots[0], kPlayAsModels[0].key);
}

TEST(SoftSwapPage, SwitchOffReleasesTheBodyModel) {
  SwapRig r;
  r.Go();
  r.reg.Tick(r.now);
  r.game.calls.clear();
  r.Undo();
  const auto calls = ModelCalls(r.game);
  ASSERT_EQ(calls.size(), 1u);
  EXPECT_EQ(calls[0].hash, hash::SET_MODEL_AS_NO_LONGER_NEEDED);
  ASSERT_EQ(calls[0].slots.size(), 1u);
  EXPECT_EQ(calls[0].slots[0], kPlayAsModels[0].key);
  // Off again (it was not on): nothing more.
  r.game.calls.clear();
  r.Undo();
  EXPECT_TRUE(ModelCalls(r.game).empty());
}

TEST(SoftSwapPage, NoRequestWhenOffOrRefused) {
  {
    SwapRig r(sw::kLuciaValue);  // still Lucia: refused, the toggle stays drawn on
    r.Go();
    ASSERT_FALSE(r.swap.active(ss::kLucia));
    for (int i = 0; i < 300; ++i) r.reg.Tick(r.now);
    EXPECT_TRUE(ModelCalls(r.game).empty());
    r.Undo();
    EXPECT_TRUE(ModelCalls(r.game).empty());
  }
  {
    SwapRig r;
    for (int i = 0; i < 300; ++i) r.reg.Tick(r.now);  // toggle never switched on
    EXPECT_TRUE(ModelCalls(r.game).empty());
    r.Go();
    r.Undo();
    r.game.calls.clear();
    for (int i = 0; i < 300; ++i) r.reg.Tick(r.now);
    EXPECT_TRUE(ModelCalls(r.game).empty());
  }
}

// In-game fix 2: keep look (Leonida's main tick step 5) through the outfit path (Equipped / Wear).
namespace {
constexpr EntityHandle kNewBody{0x33, 0x44};
constexpr uint32_t kBodyOutfit = 0xB0D1;
// A rig whose player (the body, Model Changer's Mandy) wears `outfit` when the swap goes on.
struct KeepRig : SwapRig {
  explicit KeepRig(uint32_t outfit = kBodyOutfit) {
    Go("Mandy", kMandy, outfit);
  }
  void NewBodyPed() {
    game.me = kNewBody;
    game.outfit[kNewBody.lo] = 0x1111;  // the game dressed it in the protagonist's look
  }
};
}  // namespace

TEST(SoftSwapPage, KeepLookSavesTheBodyOutfitAtSwitchOn) {
  KeepRig r;
  ASSERT_TRUE(r.swap.active(ss::kLucia));
  EXPECT_TRUE(r.Logged("soft swap keep look: body outfit 0000b0d1 saved"));
}

TEST(SoftSwapPage, KeepLookPutsTheOutfitBackOnANewBodyPed) {
  KeepRig r;
  r.reg.Tick(r.now);
  EXPECT_TRUE(r.fake.wears.empty());  // same ped: nothing to do
  r.NewBodyPed();
  r.reg.Tick(r.now);
  ASSERT_EQ(r.fake.wears.size(), 1u);
  EXPECT_EQ(r.fake.wears[0].ped, kNewBody);
  EXPECT_EQ(r.fake.wears[0].outfit, kBodyOutfit);
  EXPECT_TRUE(r.Logged("soft swap keep look: new body ped, putting its own outfit back (0000b0d1)"));
  r.Worn(true);
  for (int i = 0; i < 5; ++i) r.reg.Tick(r.now);
  EXPECT_EQ(r.fake.wears.size(), 1u);
}

TEST(SoftSwapPage, KeepLookIgnoresLuciasOwnPed) {
  KeepRig r;
  r.NewBodyPed();
  r.w.mem.Put64(sw::World::kPed + 0x20, sw::World::InfoAt(sw::kLuciaValue));  // the game built Lucia from her model
  for (int i = 0; i < 5; ++i) r.reg.Tick(r.now);
  EXPECT_TRUE(r.fake.wears.empty());
}

TEST(SoftSwapPage, KeepLookWaitsWhileBusy) {
  KeepRig r;
  r.NewBodyPed();
  r.reg.Tick(r.now);
  ASSERT_EQ(r.fake.wears.size(), 1u);  // wearing now
  r.game.me = {0x55, 0x66};            // yet another body ped while the wear is pending
  r.game.outfit[0x55] = 0x2222;
  for (int i = 0; i < 5; ++i) r.reg.Tick(r.now);
  EXPECT_EQ(r.fake.wears.size(), 1u);
  r.Worn(true);
  r.reg.Tick(r.now);
  ASSERT_EQ(r.fake.wears.size(), 2u);
  EXPECT_EQ(r.fake.wears[1].ped, (EntityHandle{0x55, 0x66}));
}

TEST(SoftSwapPage, KeepLookWithNoOutfit) {
  KeepRig r(0);
  EXPECT_TRUE(r.Logged("soft swap keep look: the body wears no outfit; its look cannot be put back"));
  r.NewBodyPed();
  for (int i = 0; i < 5; ++i) r.reg.Tick(r.now);
  EXPECT_TRUE(r.fake.wears.empty());
}

TEST(SoftSwapPage, KeepLookStopsAtSwitchOff) {
  KeepRig r;
  r.Undo();
  r.NewBodyPed();
  for (int i = 0; i < 5; ++i) r.reg.Tick(r.now);
  EXPECT_TRUE(r.fake.wears.empty());
}

TEST(SoftSwapPage, KeepLookGivesUpAfter600Tries) {
  KeepRig r;
  SetTaskEnv({});  // no script-task functions: KeepLook is refused on every tick
  r.NewBodyPed();
  auto count = [&] {
    int n = 0;
    for (const auto& l : r.lines)
      if (l.find("soft swap keep look: could not put the body's outfit back") != std::string::npos) ++n;
    return n;
  };
  for (int i = 0; i < 599; ++i) r.reg.Tick(r.now);
  EXPECT_EQ(count(), 0);
  r.reg.Tick(r.now);  // the 600th failed try
  EXPECT_EQ(count(), 1);
  for (int i = 0; i < 700; ++i) r.reg.Tick(r.now);  // more than a whole second round of tries
  EXPECT_EQ(count(), 1);
  EXPECT_TRUE(r.fake.wears.empty());
}

TEST(SoftSwapPage, KeepLookRefusedWithoutScriptTasks) {
  Rig r;
  SetTaskEnv({});
  EXPECT_FALSE(r.pm.KeepLook(0x77));
  EXPECT_TRUE(r.fake.wears.empty());
}

// busy() through changing(): a model change under way (no swap can be on then, so KeepLook is tested directly).
TEST(SoftSwapPage, KeepLookRefusedWhileAModelChangeIsPending) {
  Rig r;
  r.pm.PlayAs(kPlayAsModels[0].key, kPlayAsModels[0].name);
  ASSERT_TRUE(r.pm.busy());
  EXPECT_FALSE(r.pm.KeepLook(0x77));
  EXPECT_TRUE(r.fake.wears.empty());
  r.Made(kMandy);
  EXPECT_TRUE(r.pm.KeepLook(0x77));
  EXPECT_EQ(r.fake.wears.size(), 1u);
}

// A second Swap now over a swap that is on: the first swap is undone (fields restored, body model released), the new
// model is played as and the swap goes on again.
TEST(SoftSwapPage, SubmitWhileOnSwapsAgain) {
  SwapRig r;
  const auto before = r.w.mem.bytes;
  r.Go();
  ASSERT_TRUE(r.swap.active(ss::kLucia));
  r.game.calls.clear();
  r.Choose(kPlayAsModels[1].name);
  r.Submit();
  EXPECT_FALSE(r.swap.active(ss::kLucia));
  EXPECT_EQ(r.w.mem.bytes, before);  // the first swap's fields are restored
  const auto calls = ModelCalls(r.game);
  ASSERT_EQ(calls.size(), 1u);
  EXPECT_EQ(calls[0].hash, hash::SET_MODEL_AS_NO_LONGER_NEEDED);
  ASSERT_EQ(r.fake.creates, 2);
  EXPECT_EQ(r.fake.model, kPlayAsModels[1].key);
  r.Made(kVicki);
  r.BodyIs(kVickiValue);
  r.reg.Tick(r.now);
  EXPECT_TRUE(r.swap.active(ss::kLucia));
  EXPECT_EQ(r.w.Slot(sw::kLuciaKey), kVickiValue);
  EXPECT_EQ(r.Status(), "ON for Lucia: now load a save");
}

// Review round 1 (in-game fix 3).
// The player's body info follows the CHANGE_PLAYER_TO_PED native a few ticks later: the switch-on waits for it and
// happens exactly once.
TEST(SoftSwapPage, SwitchOnWaitsForTheGamesBodyToCatchUp) {
  SwapRig r;
  r.Choose("Mandy");
  r.Submit();
  r.Made(kMandy);
  r.w.mem.Put64(sw::World::kPed + 0x20, sw::World::InfoAt(sw::kLuciaValue));  // still Lucia's info
  for (int i = 0; i < 3; ++i) r.reg.Tick(r.now);
  EXPECT_FALSE(r.swap.active(ss::kLucia));
  EXPECT_TRUE(r.w.mem.cas_done.empty());
  EXPECT_EQ(r.w.Slot(sw::kLuciaKey), sw::kLuciaValue);  // no field written
  EXPECT_EQ(r.w.KeyOf(sw::kBodyValue), kPlayAsModels[0].key);
  EXPECT_NE(r.Status().find("waiting for the game"), std::string::npos) << r.Status();
  EXPECT_FALSE(r.Logged("soft swap refused"));  // the waiting is quiet
  r.w.mem.Put64(sw::World::kPed + 0x20, sw::World::InfoAt(sw::kBodyValue));  // the game caught up
  for (int i = 0; i < 12; ++i) r.reg.Tick(r.now);
  EXPECT_TRUE(r.swap.active(ss::kLucia));
  EXPECT_EQ(r.w.mem.cas_done.size(), 2u);  // switched on exactly once
  EXPECT_EQ(r.Status(), "ON for Lucia: now load a save");
}

TEST(SoftSwapPage, SwitchOnGivesUpAtTheDeadlineWithTheReason) {
  SwapRig r;
  r.Choose("Mandy");
  r.Submit();
  r.Made(kMandy);
  r.w.mem.Put64(sw::World::kPed + 0x20, sw::World::InfoAt(sw::kLuciaValue));  // never catches up
  for (int i = 0; i < 400; ++i) r.reg.Tick(r.now);
  EXPECT_FALSE(r.swap.active(ss::kLucia));
  EXPECT_TRUE(r.w.mem.cas_done.empty());
  EXPECT_EQ(r.w.Slot(sw::kLuciaKey), sw::kLuciaValue);
  EXPECT_EQ(r.w.KeyOf(sw::kBodyValue), kPlayAsModels[0].key);
  EXPECT_EQ(r.Status(), "could not switch on: " + std::string(ss::kChangeModelFirst));
  int lines = 0;
  for (const auto& l : r.lines)
    if (l.find("soft swap refused: could not switch on") != std::string::npos) ++lines;
  EXPECT_EQ(lines, 1);
  // You stay the new character with no swap; the next Swap now goes back first.
  EXPECT_EQ(r.game.me, kMandy);
  r.w.mem.Put64(sw::World::kPed + 0x20, sw::World::InfoAt(sw::kBodyValue));
  r.Choose(kPlayAsModels[1].name);
  r.Submit();
  ASSERT_EQ(r.fake.removed.size(), 1u);
  EXPECT_EQ(r.fake.removed[0], kMandy);
}

// A Swap now that PlayAs would refuse (a cutscene) leaves the working swap on.
TEST(SoftSwapPage, SubmitRefusedBeforeTheOldSwapIsTornDown) {
  SwapRig r;
  r.Go();
  ASSERT_TRUE(r.swap.active(ss::kLucia));
  const auto cas = r.w.mem.cas_done.size();
  r.game.cutscene = true;
  r.Choose(kPlayAsModels[1].name);
  r.Submit();
  EXPECT_TRUE(r.swap.active(ss::kLucia));
  EXPECT_EQ(r.w.mem.cas_done.size(), cas);  // nothing restored
  EXPECT_EQ(r.fake.creates, 1);
  EXPECT_EQ(r.Status(), "not during a cutscene");
  EXPECT_EQ(r.pm.PlayAsRefusal(kPlayAsModels[1].key), "not during a cutscene");
  r.game.cutscene = false;
  EXPECT_EQ(r.pm.PlayAsRefusal(kPlayAsModels[1].key), "");
}

// If the undo of the earlier swap leaves a field, Swap now stops with its own text.
TEST(SoftSwapPage, SubmitStopsWhenTheEarlierSwapCannotBeUndone) {
  SwapRig r;
  r.Go();
  ASSERT_TRUE(r.swap.active(ss::kLucia));
  r.w.mem.Put64(sw::World::InfoAt(sw::kBodyValue) + 0x60, 0x999);  // the game changed a field: it is left
  r.Choose(kPlayAsModels[1].name);
  r.Submit();
  EXPECT_FALSE(r.swap.active(ss::kLucia));
  EXPECT_EQ(r.fake.creates, 1);  // no new play-as
  EXPECT_EQ(r.Status(), "could not undo the earlier swap: restart the game");
}

// Two presses before the fake play-as completes: one play-as, the second is refused as busy.
TEST(SoftSwapPage, TwoSubmitsBeforeThePlayAsCompletesGiveOnePlayAs) {
  SwapRig r;
  r.Choose("Mandy");
  r.Submit();
  r.Submit();
  EXPECT_EQ(r.fake.creates, 1);
  EXPECT_EQ(r.Status(), ss::kBusy);
  r.Made(kMandy);
  r.reg.Tick(r.now);
  EXPECT_TRUE(r.swap.active(ss::kLucia));
}

// Review round 2 (in-game fix 3).
// A retry never switches on against another model: a stale info that is a third valid body gets no writes until
// the game's body is the chosen one.
TEST(SoftSwapPage, RetryNeverSwitchesOnAgainstAThirdBody) {
  SwapRig r;
  r.Choose("Mandy");
  r.Submit();
  r.Made(kMandy);
  r.BodyIs(sw::kOtherValue);  // a borrowed Model Changer ped from before: a valid body that is not the chosen one
  for (int i = 0; i < 60; ++i) r.reg.Tick(r.now);
  EXPECT_FALSE(r.swap.active(ss::kLucia));
  EXPECT_TRUE(r.w.mem.cas_done.empty());
  EXPECT_NE(r.Status().find("waiting for the game"), std::string::npos) << r.Status();
  r.BodyIs(sw::kBodyValue);  // the chosen body
  for (int i = 0; i < 12; ++i) r.reg.Tick(r.now);
  EXPECT_TRUE(r.swap.active(ss::kLucia));
  EXPECT_EQ(r.w.mem.cas_done.size(), 2u);
  EXPECT_EQ(r.w.KeyOf(sw::kBodyValue), sw::kLuciaKey);
  EXPECT_EQ(r.w.KeyOf(sw::kOtherValue), sw::kOtherKey);  // the third body was never touched
}

TEST(SoftSwapPage, DeadlineNamesTheChosenBodyReason) {
  SwapRig r;
  r.Choose("Mandy");
  r.Submit();
  r.Made(kMandy);
  r.BodyIs(sw::kOtherValue);  // never the chosen one
  for (int i = 0; i < 400; ++i) r.reg.Tick(r.now);
  EXPECT_TRUE(r.w.mem.cas_done.empty());
  EXPECT_EQ(r.Status(), "could not switch on: " + std::string(ss::kNotTheChosenBody));
}

// The native never made the player the new ped: the deadline says so.
TEST(SoftSwapPage, DeadlineWhenThePlayerIsNotTheNewPed) {
  SwapRig r;
  r.Choose("Mandy");
  r.Submit();
  r.Made(kMandy);
  r.game.me = {0x99, 0x98};  // something else is the player
  for (int i = 0; i < 400; ++i) r.reg.Tick(r.now);
  EXPECT_FALSE(r.swap.active(ss::kLucia));
  EXPECT_EQ(r.Status(), "could not switch on: the game did not make you the new character");
}

// Undo swap while a play-as is in flight: its end does nothing (no switch-on later).
TEST(SoftSwapPage, UndoSwapCancelsAPlayAsInFlight) {
  SwapRig r;
  r.Choose("Mandy");
  r.Submit();
  r.Undo();
  r.Made(kMandy);
  for (int i = 0; i < 20; ++i) r.reg.Tick(r.now);
  EXPECT_FALSE(r.swap.active(ss::kLucia));
  EXPECT_TRUE(r.w.mem.cas_done.empty());
  EXPECT_EQ(r.Status(), "off (was not on)");
}

// ---- Mask checks (read-only): the page's rows (mask_probe.h; tests/mask_probe_test.cpp tests the probes) ----

using leonida::features::mask_probe::kSlotBodyUpper;
using leonida::features::mask_probe::kSlotHeads;
using leonida::features::mask_probe::MaskProbe;

namespace {
// The Soft swap page with a probe over the mask fake game. No native that changes the game may be called by any of
// the three rows: every native they call is on this list, and every one of them only reads.
struct MaskRig : Rig {
  leonida::testing::mask_world::MaskWorld mw;
  ss::SoftSwap swap;
  MaskProbe probe;
  SoftSwapPage page;
  std::vector<std::string> lines;

  explicit MaskRig(bool attached = true) {
    mw.Build();
    page.swap = &swap;
    page.unavailable = AttachSoftSwap(swap, sw::Borrow(mw.mem), mw.w.t);
    page.mask = &probe;
    if (attached) {
      mw.AddRecord(leonida::testing::mask_world::MaskWorld::Handle(1),
                   {{kSlotHeads, 0x11110001, 0xaaaa0001}, {kSlotBodyUpper, 0x33330003, 0xcccc0003}}, {});
      probe.Attach(sw::Borrow(mw.mem), mw.w.t, mw.m);
    }
    page.looks_off = probe.UnavailableLooks();
    page.watch_off = probe.UnavailableWatch();
    page.infos_off = probe.UnavailableInfos();
    page.log = [this](std::string_view t) { lines.emplace_back(t); };
    AddPlayerModelMenu(reg, &pm, &page);
  }
  static constexpr const char* kMaskPage = "Mask checks (read-only)";
  int RowId(std::string_view label) const {
    for (int id = 1; id <= int(reg.size()); ++id) {
      const RowSpec& s = reg.row(id);
      if (s.path.size() >= 3 && s.path[2] == kMaskPage && s.label == label) return id;
    }
    ADD_FAILURE() << "no mask row " << label;
    return 0;
  }
  bool Logged(std::string_view t) const {
    for (const auto& l : lines)
      if (l.find(t) != std::string::npos) return true;
    return false;
  }
  // The hard rule: nothing was written, and every native called only reads.
  void ExpectReadOnly() const {
    EXPECT_EQ(mw.mem.cas_calls, 0);
    EXPECT_TRUE(mw.mem.cas_done.empty());
    EXPECT_EQ(mw.mem.writable_questions, 0);
    const std::set<uint64_t> allowed{kPlayerPedId, hash::GET_PLAYER_INDEX, hash::IS_PLAYER_DEAD,
                                     hash::IS_PED_BEING_ARRESTED, hash::GET_IS_LOADING_SCREEN_ACTIVE,
                                     hash::IS_PLAYER_SWITCH_IN_PROGRESS};
    for (const auto& c : game.calls) EXPECT_TRUE(allowed.count(c.hash)) << std::hex << c.hash;
  }
};
}  // namespace

TEST(MaskChecksPage, ThreeRowsInASubmenuAboveStatus) {
  MaskRig r;
  Menu m = BuildMenu(r.reg);
  const Page& root = SubPage(m, m.GetPage(0), "Player Model Menu");
  const Page& soft = SubPage(m, root, kSoftPage);
  EXPECT_EQ(Labels(soft).back(), "Status");
  EXPECT_EQ(Labels(soft)[Labels(soft).size() - 2], "Mask checks (read-only)");
  EXPECT_EQ(Labels(SubPage(m, soft, "Mask checks (read-only)")),
            (std::vector<std::string>{"Dump looks (P1)", "Watch rebuilds (P2)", "Dump model infos (P3)"}));
  const RowSpec& watch = r.reg.row(r.RowId("Watch rebuilds (P2)"));
  EXPECT_EQ(watch.kind, ItemKind::Toggle);
  EXPECT_FALSE(watch.init.on);           // off by default
  EXPECT_TRUE(watch.config_key.empty());  // not saved
  EXPECT_EQ(r.reg.row(r.RowId("Dump looks (P1)")).kind, ItemKind::Action);
  EXPECT_EQ(r.reg.row(r.RowId("Dump model infos (P3)")).kind, ItemKind::Action);
}

TEST(MaskChecksPage, RowsAreGreyedWithTheReasonWhenTheTargetsAreMissing) {
  MaskRig r(false);  // the probe was never attached
  for (const char* label : {"Dump looks (P1)", "Watch rebuilds (P2)", "Dump model infos (P3)"}) {
    const RowSpec& s = r.reg.row(r.RowId(label));
    EXPECT_FALSE(s.available()) << label;
    EXPECT_FALSE(s.unavailable.empty()) << label;
    EXPECT_FALSE(s.apply) << label;
    EXPECT_FALSE(s.tick) << label;
  }
}

TEST(MaskChecksPage, DumpLooksLogsTheFlowAndTheLookAndWritesNothing) {
  MaskRig r;
  r.Run("Dump looks (P1)", "Mask checks (read-only)");
  for (const auto& l : r.lines) EXPECT_EQ(l.rfind("mask check: ", 0), 0u) << l;
  EXPECT_TRUE(r.Logged("run it once as Lucia, then play as Mandy"));
  EXPECT_TRUE(r.Logged("player: handle 0x00060001 ped 0x600000"));
  EXPECT_TRUE(r.Logged("player: script handle 0x11:0x22, +0x9c handle 0x00060001, low 32 bits differ"));
  EXPECT_TRUE(r.Logged("item 0 slot 0x378ad10c (heads) kit 0x11110001 variant 0xaaaa0001"));
  EXPECT_TRUE(r.Logged("persistent-character ped: not dumped"));
  r.ExpectReadOnly();
}

TEST(MaskChecksPage, DumpLooksSaysWhenLuciasOwnPedIsNotDumped) {
  MaskRig r;
  r.PlayAsMandy(kMandy);  // the player is a borrowed ped now
  r.game.calls.clear();   // only the row's own natives count for the read-only list
  r.Run("Dump looks (P1)", "Mask checks (read-only)");
  EXPECT_TRUE(r.Logged("Lucia's own ped: not dumped"));
  r.ExpectReadOnly();
}

TEST(MaskChecksPage, DumpModelInfosLogsThreeModels) {
  MaskRig r;
  r.Run("Dump model infos (P3)", "Mask checks (read-only)");
  EXPECT_TRUE(r.Logged("model info Lucia (key 0x6b13b6b43f959856): info 0x"));
  EXPECT_TRUE(r.Logged("model info Jason (key 0xfbf1dae41545b75d): info 0x"));
  EXPECT_TRUE(r.Logged("model info Mandy (key 0x95460bfdb3907738): not loaded"));
  r.ExpectReadOnly();
}

TEST(MaskChecksPage, WatchLogsOnTickAndOnFlagChangesAndStopsWhenSwitchedOff) {
  MaskRig r;
  r.Toggle("Watch rebuilds (P2)", true, "Mask checks (read-only)");
  EXPECT_TRUE(r.Logged("mask check: watch on"));
  const size_t before = r.lines.size();
  r.now += 250;
  r.reg.Tick(r.now);
  ASSERT_EQ(r.lines.size(), before + 1);
  EXPECT_NE(r.lines.back().find("watch on: ped=0x600000 handle=0x60001"), std::string::npos) << r.lines.back();
  EXPECT_NE(r.lines.back().find("dead=0 arrested=0 loading=0 switching=0"), std::string::npos);
  r.now += 250;
  r.reg.Tick(r.now);
  EXPECT_EQ(r.lines.size(), before + 1);  // nothing changed: nothing logged
  r.game.yes.insert(hash::IS_PLAYER_DEAD);
  r.game.yes.insert(hash::GET_IS_LOADING_SCREEN_ACTIVE);
  r.now += 250;
  r.reg.Tick(r.now);
  ASSERT_EQ(r.lines.size(), before + 2);
  EXPECT_NE(r.lines.back().find("change: "), std::string::npos) << r.lines.back();
  EXPECT_NE(r.lines.back().find("dead=1 arrested=0 loading=1 switching=0"), std::string::npos) << r.lines.back();
  r.Toggle("Watch rebuilds (P2)", false, "Mask checks (read-only)");
  EXPECT_EQ(r.lines.back(), "mask check: watch off");
  const size_t after = r.lines.size();
  r.now += 250;
  r.reg.Tick(r.now);
  EXPECT_EQ(r.lines.size(), after);  // off: no more polling
  r.ExpectReadOnly();
}

TEST(MaskChecksPage, WatchIsSwitchedOffByResetAllWithoutCountingAsUndone) {
  MaskRig r;
  r.Toggle("Watch rebuilds (P2)", true, "Mask checks (read-only)");
  EXPECT_EQ(r.reg.ResetAll(), 0);
  EXPECT_EQ(r.lines.back(), "mask check: watch off");
}
