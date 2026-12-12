// SPDX-License-Identifier: GPL-3.0-or-later
// Task 8f2: the Bodyguard Menu and the guards (Worldsmith's people.rs bodyguards / guard / combat_tick),
// over a fake queue, a fake invoker, a fake ped create and the fake script-task game.
#include <gtest/gtest.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "animation_table.h"
#include "bodyguard.h"
#include "fake_task_env.h"
#include "features.h"
#include "hashes.h"
#include "invoke.h"
#include "joaat.h"
#include "leonida_tables/models.h"
#include "natives.h"
#include "registry.h"
#include "script_task.h"
#include "spawn.h"
#include "spooner.h"

using namespace leonida;
using namespace leonida::features;
using leonida::testing::FakeTaskGame;

namespace {

struct Recorded {
  uint64_t hash;
  std::vector<uint64_t> slots;
};

struct Game {
  std::vector<Recorded> calls;
  uint32_t thread = 3;
  EntityHandle me{0x11, 0x22};
  Vector3 coords{100, 200, 30};
  std::optional<float> ground;       // GET_GROUND_Z_AND_NORMAL's hit
  std::map<uint64_t, bool> exists;   // by handle.lo
  std::map<uint64_t, bool> dead;     // IS_PED_DEAD_OR_DYING
  std::map<uint64_t, bool> in_car;   // GET_VEHICLE_PED_IS_USING
  std::map<uint64_t, bool> is_ped;   // IS_ENTITY_A_PED
  uint64_t player_index = 0xDEAD'0000'0007;  // only the low 32 bits are the player
  std::optional<EntityHandle> free_aim, lock_on, melee;
  bool shooting = false, damaged = false;
  std::set<uint64_t> refuse;  // hashes the invoker refuses (the core's refusal: no call, Call returns R{})
};
Game* g = nullptr;

uint64_t F(float f) { return std::bit_cast<uint32_t>(f); }

bool Invoker(uint64_t hash, NativeArgs& args, uint64_t (&ret)[detail::kRetSlots]) noexcept {
  const uint64_t* a = args.slots();
  if (g->refuse.count(hash)) return false;
  g->calls.push_back({hash, std::vector<uint64_t>(a, a + args.count())});
  auto aim = [&](const std::optional<EntityHandle>& e) {
    if (!e) return;
    auto* buf = reinterpret_cast<uint64_t*>(a[1]);
    buf[0] = e->lo;
    buf[1] = e->hi;
    ret[0] = 1;
  };
  if (hash == kPlayerPedId) {
    ret[0] = g->me.lo;
    ret[1] = g->me.hi;
  } else if (hash == kGetEntityCoords) {
    ret[0] = F(g->coords.x) | (F(g->coords.y) << 32);
    ret[1] = F(g->coords.z);
  } else if (hash == hash::GET_GROUND_Z_AND_NORMAL) {
    if (g->ground) *reinterpret_cast<uint64_t*>(a[2]) = F(*g->ground);
    ret[0] = g->ground.has_value();
  } else if (hash == hash::DOES_ENTITY_EXIST) {
    ret[0] = g->exists[a[0]];
  } else if (hash == hash::IS_PED_DEAD_OR_DYING) {
    ret[0] = g->dead[a[0]];
  } else if (hash == hash::GET_VEHICLE_PED_IS_USING) {
    ret[0] = g->in_car[a[0]] ? 0xCA5 : 0;
    ret[1] = g->in_car[a[0]] ? 0xCA6 : 0;
  } else if (hash == hash::IS_ENTITY_A_PED) {
    ret[0] = g->is_ped[a[0]];
  } else if (hash == hash::GET_PLAYER_INDEX) {
    ret[0] = g->player_index;
  } else if (hash == hash::GET_ENTITY_PLAYER_IS_FREE_AIMING_AT) {
    aim(g->free_aim);
  } else if (hash == hash::GET_PLAYER_TARGET_ENTITY) {
    aim(g->lock_on);
  } else if (hash == hash::GET_MELEE_TARGET_FOR_PED) {
    if (g->melee) {
      ret[0] = g->melee->lo;
      ret[1] = g->melee->hi;
    }
  } else if (hash == hash::IS_PED_SHOOTING) {
    ret[0] = g->shooting;
  } else if (hash == hash::HAS_ENTITY_BEEN_DAMAGED_BY_ENTITY) {
    ret[0] = g->damaged;
  } else if (hash == hash::DELETE_PED) {
    g->exists[reinterpret_cast<EntityHandle*>(a[0])->lo] = false;
  } else if (hash == task_hash::GET_ID_OF_THIS_THREAD) {
    ret[0] = g->thread;
  }
  return true;
}

struct FakeCreate {
  int calls = 0;
  Vector3 at;
  float heading = 0;
  uint64_t model = 0;
  PedSetupFn setup;
  std::function<void(EntityHandle)> done;
};

struct Rig {
  FakeTaskGame task_game{task_hash::PED_TASK};
  Game game;
  std::vector<std::function<void()>> jobs;
  uint64_t now = 1000;
  std::vector<std::string> said;
  ScriptTasks tasks{[this](std::function<void()> j) { jobs.push_back(std::move(j)); }, [this] { return now; },
                    [this](std::string_view s) { said.emplace_back(s); }};
  FakeCreate create;
  std::unique_ptr<ObjectSpooner> sp;
  std::unique_ptr<Bodyguards> guards;
  FeatureRegistry reg{[this](std::function<void()> j) { jobs.push_back(std::move(j)); }};

  explicit Rig(bool task_env = true) {
    g = &game;
    SetInvoker(&Invoker);
    if (task_env) SetTaskEnv(task_game.Env());
    PedBackend b;
    b.valid = [](uint64_t) { return true; };
    b.create = [this](uint64_t model, Vector3 at, float heading, PedSetupFn setup, std::function<void(EntityHandle)> done) {
      ++create.calls;
      create.model = model;
      create.at = at;
      create.heading = heading;
      create.setup = std::move(setup);
      create.done = std::move(done);
    };
    sp = std::make_unique<ObjectSpooner>(tasks, std::move(b), [this] { return now; },
                                         [this](std::string_view s) { said.emplace_back(s); }, [](std::string_view) {});
    guards = std::make_unique<Bodyguards>(tasks, *sp, [this](std::string_view s) { said.emplace_back(s); });
  }
  ~Rig() {
    SetTaskEnv({});
    SetInvoker(nullptr);
    g = nullptr;
  }
  void Add() { AddBodyguardMenu(reg, guards.get()); }
  void Pump() {
    auto run = std::move(jobs);
    jobs.clear();
    for (auto& j : run) j();
  }
  // The fake create answers: the ped is made (exists), its setup runs, then the spooner's done.
  void Answer(EntityHandle e) {
    auto d = std::move(create.done);
    create.done = {};
    if (e.lo) {
      game.exists[e.lo] = true;
      if (create.setup) create.setup(e, game.me);
    }
    d(e);
  }
  int Id(std::string_view label, std::string_view page = {}) {
    const int id = reg.Find(label, page);
    EXPECT_NE(id, 0) << label;
    return id;
  }
  void Set(int id, bool on = false, double value = 0, size_t index = 0) {
    Change c;
    c.id = id;
    c.kind = reg.row(id).kind;
    c.on = on;
    c.value = value;
    c.index = index;
    reg.OnChange(c);
    Pump();
  }
  void Press(std::string_view label, std::string_view page = {}) { Set(Id(label, page)); }
  std::vector<Recorded> Of(uint64_t hash) const {
    std::vector<Recorded> out;
    for (const auto& c : game.calls)
      if (c.hash == hash) out.push_back(c);
    return out;
  }
  int Count(uint64_t hash) const { return int(Of(hash).size()); }
  bool Said(std::string_view s) const {
    for (const auto& x : said)
      if (x.find(s) != std::string::npos) return true;
    return false;
  }
  // Two guards made through the menu (A, then B), with the fake game's answers.
  void TwoGuards() {
    Press("Spawn bodyguard(s)");
    Answer(kA);
    Answer(kB);
  }
  static constexpr EntityHandle kA{0xA1, 0xA2}, kB{0xB1, 0xB2};
};

constexpr EntityHandle kA = Rig::kA, kB = Rig::kB, kT{0x71, 0x72};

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
std::vector<std::string> NaAll(std::vector<std::string> v) {
  for (auto& s : v) s = Na(s);
  return v;
}

// Task 4: a model category's submenu label, "<name> (<count>)" (menu 0xa2962-0xa297f).
std::string CategoryLabel(const leonida_tables::Category& c) {
  return std::string(c.title) + " (" + std::to_string(c.count) + ")";
}

std::vector<uint64_t> H(EntityHandle e, std::vector<uint64_t> rest = {}) {
  std::vector<uint64_t> v{e.lo, e.hi};
  v.insert(v.end(), rest.begin(), rest.end());
  return v;
}

const std::vector<std::string> kGuns = {"None",     "Girardi ES9",  "AdB PD-90", "Fortune & Son Moreland 850",
                                        "Duke 556", "Kozlov KZ-59", "AdB M350"};

}  // namespace

// ======================= the menu =======================

TEST(BodyguardMenu, RowsAreLeonidasInLeonidasOrder) {
  Rig r;
  r.Add();
  // Part C's 86 rows (headers are not rows); Task 4: Pick model is a page here (Leonida's Model Changer list: a
  // Favorites row and the 1,664 models) in place of its one row.
  ASSERT_EQ(r.reg.size(), 86u - 1u + 1u + 1664u);
  Menu m = BuildMenu(r.reg);
  const Page& bg = SubPage(m, m.GetPage(0), "Bodyguard Menu");
  EXPECT_EQ(Labels(bg),
            (std::vector<std::string>{"Spawn bodyguard(s)", "Delete all bodyguards", "Kill all bodyguards",
                                      Na("Stop animation"), Na("Give weapon to guards"),
                                      Na("Revive dead ped next to me"), "Invincible", Na("Follow me"),
                                      "Attack my target", Na("Hold fire until I shoot"), Na("Max chase distance (m)"),
                                      "Pick model (Model Changer list)", Na("Type model name"), "Count",
                                      Na("Weapon"), Na("Type weapon name for guards"), Na("Formation"),
                                      Na("Spacing (m)"), "Animations (play on bodyguards)",
                                      Na("Outfit Changer (dress guards)"), Na("Guard to dress (0 = all)"),
                                      Na("Consumables (guards use them)"), Na("Guard to use them (0 = all)"),
                                      Na("Outfits per bodyguard"), "Vehicle convoy", Na("Weapon Editor (guards' guns)"),
                                      "Other peds", "Player actions"}));
  const Page& anim = SubPage(m, bg, "Animations (play on bodyguards)");
  std::vector<std::string> want_anim = NaAll({"Play on", "Radius (m)", "Type animation (dict clip)",
                                              "Type facial animation (dict clip)", "Loop", "Blend (smooth loop)",
                                              "Stop animation", "Playing now", "Walk style (mood)",
                                              "Sync with partner (?)", "Paired (ready)"});
  want_anim.push_back("Face, scenarios, voice");
  for (const char* s : {"Dances", "Strip club", "Sexy", "Gestures", "Fun", "Facial (182)", "Dances (1362)",
                        "Workout (288)", "Phone &amp; selfies (2018)", "Smoking &amp; drinking (4393)",
                        "Gestures &amp; reactions (7972)", "Animals (4276)", "Vehicles (12065)", "Combat (9311)",
                        "Sitting &amp; lying (5127)", "Movement (6925)", "Ambient &amp; scenarios (3319)",
                        "Cutscenes &amp; missions (7220)", "Other (5661)"})
    want_anim.push_back(Na(s));
  EXPECT_EQ(Labels(anim), want_anim);
  EXPECT_EQ(Labels(SubPage(m, anim, "Face, scenarios, voice")),
            (std::vector<std::string>{Na("Face dict"), Na("Face clip #"), Na("Play face clip"), Na("Stop face clip"),
                                      "Scenario", Na("Stop scenario"), Na("Pain sound type"), Na("Say ouch")}));
  EXPECT_EQ(Labels(SubPage(m, bg, "Vehicle convoy")),
            NaAll({"Convoy (guards drive behind me)", "Convoy", "Add nearest empty car", "Add my car (I take another)",
                   "Spawn convoy car (vehicle list)", "Remove convoy cars"}));
  const Page& other = SubPage(m, bg, "Other peds");
  std::vector<std::string> want_other{"Spawn and attackers"};
  for (const char* s : {"Pet", "Chauffeur to waypoint", "Dismiss chauffeur", "Delete spawned peds"})
    want_other.push_back(Na(s));
  EXPECT_EQ(Labels(other), want_other);
  EXPECT_EQ(Labels(SubPage(m, other, "Spawn and attackers")),
            NaAll({"Model", "Count", "Weapon", "Spawn attackers", "Vehicle attackers", "Clone of me as",
                   "Passengers in my car", "Sentry here", "Attack dogs (?)", "Delete attackers"}));
  EXPECT_EQ(Labels(SubPage(m, bg, "Player actions")),
            NaAll({"Walk me to waypoint", "Become nearest animal", "Return to my body", "Tennis swing (+racket, saved)"}));
}

// Task 4 (Leonida's tables): Bodyguard Menu > Pick model (Model Changer list) is a submenu to Leonida's page 0x11 (page
// 0x42 row 12), the Model Changer list: row 0 "Favorites (" (page 0x4f, not ported), then the 17 model categories.
TEST(BodyguardMenu, PickModelListsLeonidasModels) {
  Rig r;
  r.Add();
  Menu m = BuildMenu(r.reg);
  const Page& bg = SubPage(m, m.GetPage(0), "Bodyguard Menu");
  const Page& pick = SubPage(m, bg, "Pick model (Model Changer list)");
  std::vector<std::string> want{Na("Favorites")};
  for (const leonida_tables::Category& c : leonida_tables::kModelCategories) want.push_back(CategoryLabel(c));
  EXPECT_EQ(Labels(pick), want);
  size_t rows = 0;
  for (const leonida_tables::Category& c : leonida_tables::kModelCategories) {
    const Page& page = SubPage(m, pick, CategoryLabel(c));
    std::vector<std::string> labels;
    for (uint32_t i = 0; i < c.count; ++i) labels.push_back(leonida_tables::kModels[c.first + i].label);
    EXPECT_EQ(Labels(page), labels) << c.title;
    rows += page.items.size();
  }
  EXPECT_EQ(rows, 1664u);
  EXPECT_NE(r.reg.row(r.Id("Favorites", "Pick model (Model Changer list)")).unavailable.find("0x4f"),
            std::string::npos);
}

// Leonida's guard spawn takes the picked model (var 0x1192c8 -> key var 0x151978, menu 0x6a0ff-0x6a11e) into the
// spooner's spawn path; the port's guards are made with the picked model through the same SpawnPed.
TEST(Bodyguards, GuardPickModelUsedOnSpawn) {
  Rig r;
  r.Add();
  const leonida_tables::PedModel& vicki = leonida_tables::kModels[374];
  r.Press("Vicki", "Story Characters (389)");
  EXPECT_EQ(r.create.calls, 0);  // a pick spawns nothing by itself
  EXPECT_TRUE(r.game.calls.empty());
  EXPECT_TRUE(r.Said("Vicki"));
  r.Press("Spawn bodyguard(s)");  // Count 2
  ASSERT_EQ(r.create.calls, 1);
  EXPECT_EQ(r.create.model, vicki.model);
  r.Answer(kA);
  ASSERT_EQ(r.create.calls, 2);
  EXPECT_EQ(r.create.model, vicki.model);  // the whole chain
  // A pick while the chain runs changes the next press only.
  r.Press("Yoga Sport (F)", "Pedestrians: Women (119)");
  r.Answer(kB);
  EXPECT_EQ(r.create.calls, 2);
  for (const SpawnedEntity& e : r.sp->entries()) {
    EXPECT_EQ(e.model, vicki.model);
    EXPECT_EQ(e.kind, SpawnKind::Bodyguard);
  }
  r.Press("Spawn bodyguard(s)");
  ASSERT_EQ(r.create.calls, 3);
  EXPECT_EQ(r.create.model, leonida_tables::kModels[1663].model);
  // The first and the last row of the list, and an animal.
  for (const size_t i : {size_t{0}, size_t{391}, size_t{1663}}) {
    Rig q;
    q.Add();
    const leonida_tables::PedModel& want = leonida_tables::kModels[i];
    std::string page;
    for (const leonida_tables::Category& c : leonida_tables::kModelCategories)
      if (i >= c.first && i < c.first + c.count) page = CategoryLabel(c);
    q.Press(want.label, page);
    q.Press("Spawn bodyguard(s)");
    ASSERT_EQ(q.create.calls, 1) << i;
    EXPECT_EQ(q.create.model, want.model) << i;
  }
}

TEST(Bodyguards, WithNoPickTheGuardIsWorldsmithsSoldier) {
  Rig r;
  r.Add();
  r.Press("Spawn bodyguard(s)");
  ASSERT_EQ(r.create.calls, 1);
  EXPECT_EQ(r.create.model, kSoldierModel);  // Leonida's model 672, "Navy Combat (M)"
  EXPECT_EQ(leonida_tables::kModels[672].model, kSoldierModel);
}

TEST(BodyguardMenu, ShapesAreTheMenuImages) {
  Rig r;
  r.Add();
  // menu.elf records (8b method): int a = min | max << 32, b = step, default = the variable's initial
  // value (0 for a .bss variable); list count = (a >> 32) + 1, strings through the pointer array at c.
  auto slider = [&](std::string_view label, std::string_view page, double lo, double hi, double step, double init,
                    std::string key = {}) {
    const RowSpec& s = r.reg.row(r.Id(label, page));
    EXPECT_EQ(s.kind, ItemKind::Slider) << label;
    EXPECT_EQ(s.min, lo) << label;
    EXPECT_EQ(s.max, hi) << label;
    EXPECT_EQ(s.step, step) << label;
    EXPECT_EQ(s.init.value, init) << label;
    EXPECT_EQ(s.config_key, key) << label;
  };
  auto list = [&](std::string_view label, std::string_view page, std::vector<std::string> opts, size_t init,
                  std::string key = {}) {
    const RowSpec& s = r.reg.row(r.Id(label, page));
    EXPECT_EQ(s.kind, ItemKind::List) << label;
    EXPECT_EQ(s.options, opts) << label;
    EXPECT_EQ(s.init.index, init) << label;
    EXPECT_EQ(s.config_key, key) << label;
  };
  auto toggle = [&](std::string_view label, bool init, std::string key = {}) {
    const RowSpec& s = r.reg.row(r.Id(label, "Bodyguard Menu"));
    EXPECT_EQ(s.kind, ItemKind::Toggle) << label;
    EXPECT_EQ(s.init.on, init) << label;
    EXPECT_EQ(s.config_key, key) << label;
  };
  toggle("Invincible", true, "bodyguardInvincible");        // var 0x119298 = 1
  toggle("Follow me", true, "bodyguardFollowMe");           // var 0x11929c = 1
  toggle("Attack my target", true, "bodyguardAttackMyTarget");  // var 0x1192dc = 1
  toggle("Hold fire until I shoot", false);                 // var 0x151aec (bss)
  slider("Max chase distance (m)", "Bodyguard Menu", 0, 150, 10, 60);  // var 0x1192ec = 60
  slider("Count", "Bodyguard Menu", 1, 8, 1, 2, "bodyguardCount");    // var 0x119294 = 2
  list("Weapon", "Bodyguard Menu", kGuns, 4, "bodyguardWeapon");       // var 0x119290 = 4
  list("Formation", "Bodyguard Menu",
       {"Loose", "Line behind", "Single file", "V / wedge", "Circle around me", "Side by side"}, 0,
       "bodyguardFormation");
  slider("Spacing (m)", "Bodyguard Menu", 1, 8, 1, 2, "bodyguardSpacing");  // var 0x1192e8 = 2
  const std::string anim = "Animations (play on bodyguards)";
  list("Play on", anim,
       {"Me", "Nearest ped", "All nearby peds on foot", "My bodyguards", "My clones", "Spooner ped (selected)",
        "All Spooner peds"},
       0);
  slider("Radius (m)", anim, 5, 100, 5, 15);  // var 0x11945c = 15
  list("Blend (smooth loop)", anim, {"Off", "Smooth", "Very smooth"}, 0);
  list("Walk style (mood)", anim,
       {"Off", "Angry", "Agitated", "Furious", "Cautious", "Excited", "Nervous", "Relaxed", "Anxious", "Scared",
        "Panic", "Curious", "Brave", "Combat", "WTF", "Shocked (Lucia)", "Sexy (Lucia)"},
       0);
  list("Sync with partner (?)", anim, {"Off", "Me", "Nearest ped", "A bodyguard", "Spooner ped (selected)"}, 0);
  const std::string face = "Face, scenarios, voice";
  list("Face dict", face,
       {"Lucia mood (26)", "Jason mood (29)", "Lucia layer (35)", "Lucia 1-shot (13)", "Jason 1-shot (12)"}, 0,
       "faceScenariosVoiceFaceDict");
  slider("Face clip #", face, 1, 35, 1, 1, "faceScenariosVoiceFaceClip");  // var 0x11a050 = 1
  list("Scenario", face,
       {"Smoke", "Arms crossed", "Wait", "Phone", "Stand", "Sit ground", "Sit + phone", "Lean + phone", "Lean wall",
        "Sit ground 2", "Lean wall 2"},
       0);
  slider("Pain sound type", face, 0, 13, 1, 6, "faceScenariosVoicePainSoundType");  // var 0x11a054 = 6
  slider("Guard to dress (0 = all)", "Bodyguard Menu", 0, 8, 1, 0);
  slider("Guard to use them (0 = all)", "Bodyguard Menu", 0, 8, 1, 0);
  const std::string att = "Spawn and attackers";
  list("Model", att, {"Cartel", "Armored SWAT", "Security"}, 0);
  slider("Count", att, 1, 6, 1, 3);  // var 0x11a058 = 3
  list("Weapon", att, kGuns, 4);     // var 0x11a080 = 4
  list("Vehicle attackers", att, {"Car", "Heli (?)"}, 0);
  list("Clone of me as", att, {"Neutral", "Companion", "Enemy"}, 0);
  list("Pet", "Other peds", {"German shepherd", "Doberman", "Border collie"}, 0);
  list("Chauffeur to waypoint", "Other peds", {"Safe", "Fast", "Reckless"}, 0);
  list("Walk me to waypoint", "Player actions", {"Off", "Walk", "Run", "Wander"}, 0);
  EXPECT_EQ(r.reg.row(r.Id("Convoy", "Vehicle convoy")).kind, ItemKind::Info);
}

TEST(BodyguardMenu, CrossActionListsAreMarked) {
  Rig r;
  r.Add();
  std::vector<std::string> marked;
  for (size_t id = 1; id <= r.reg.size(); ++id)
    if (r.reg.row(int(id)).runs_on_cross) marked.push_back(r.reg.row(int(id)).label);
  // menu.elf: the lists whose record t is not 0x4.
  EXPECT_EQ(marked, (std::vector<std::string>{"Scenario", "Vehicle attackers", "Clone of me as", "Pet",
                                              "Chauffeur to waypoint"}));
}

TEST(BodyguardMenu, DisabledRowsEnqueueNothingAndSayWhy) {
  Rig r;
  r.Add();
  int disabled = 0;
  for (size_t id = 1; id <= r.reg.size(); ++id) {
    const RowSpec& s = r.reg.row(int(id));
    EXPECT_EQ(s.available(), bool(s.apply)) << s.label;
    if (s.available()) continue;
    ++disabled;
    EXPECT_FALSE(s.unavailable.empty()) << s.label;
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
  // Spawn, Delete, Kill, Invincible, Attack my target, Count, Scenario and the 1,664 Pick model rows work.
  EXPECT_EQ(disabled, 1750 - 7 - 1664);
  EXPECT_NE(r.reg.row(r.Id("Follow me")).unavailable.find("0xC753288C9B024633"), std::string::npos);
  EXPECT_TRUE(r.game.calls.empty());
}

TEST(BodyguardMenu, WithoutScriptTasksTheGuardRowsAreGreyed) {
  Rig r(false);
  r.Add();
  for (const char* label : {"Spawn bodyguard(s)", "Delete all bodyguards", "Kill all bodyguards", "Invincible",
                            "Attack my target"}) {
    const RowSpec& s = r.reg.row(r.Id(label));
    EXPECT_EQ(s.unavailable, kNoScriptTask) << label;
  }
  for (int id = 1; id <= int(r.reg.size()); ++id) EXPECT_FALSE(r.reg.IsTicking(id)) << r.reg.row(id).label;
  EXPECT_TRUE(r.reg.row(r.Id("Count")).available());  // a setting
  for (const char* label : {"Lucia Caminos", "Vicki", "Yoga Sport (F)"})  // Pick model: only Spawn uses it
    EXPECT_EQ(r.reg.row(r.Id(label)).unavailable, kNoScriptTask) << label;
  // Scenario is a task native called on the player on the script thread (no script task needed).
  EXPECT_TRUE(r.reg.row(r.Id("Scenario", "Face, scenarios, voice")).available());
}

// ======================= Task 6: Scenario (TASK_START_SCENARIO_IN_PLACE_HASH) =======================

namespace {
// Leonida call at menu 0x95cf1: ps5:0x6d42870 argc 8 = (player ped, scenario, block menu 0xd3d80 = -1, 1, 0,
// 0xbf800000, then slot 7 = 0).
std::vector<uint64_t> ScenarioSlots(EntityHandle ped, uint32_t scenario) {
  return H(ped, {scenario, 0xFFFF'FFFF'FFFF'FFFFull, 1, 0, 0xBF80'0000ull, 0});
}
}  // namespace

// The port's exit (not Leonida's): Worldsmith's player-task clear CLEAR_PED_TASKS (ped, 1, 0) (car.rs:115, as
// Auto-drive's off in vehicle.cpp).
std::vector<uint64_t> StopSlots(EntityHandle ped) { return H(ped, {1, 0}); }

TEST(BodyguardScenario, CrossPlaysThePickedScenarioOnThePlayerWithLeonidasEightSlots) {
  Rig r;
  r.Add();
  const int id = r.Id("Scenario", "Face, scenarios, voice");
  ASSERT_TRUE(r.reg.row(id).available());
  for (size_t i = 0; i < std::size(animation_table::kScenarios); ++i) {
    r.game.calls.clear();
    r.Set(id, false, 0, i);  // start
    const auto played = r.Of(hash::TASK_START_SCENARIO_IN_PLACE_HASH);
    ASSERT_EQ(played.size(), 1u) << i;
    EXPECT_EQ(played[0].slots, ScenarioSlots(r.game.me, animation_table::kScenarios[i].hash)) << i;
    // Only the player is read and the scenario sent: none of Leonida's memory pre-checks is ported.
    EXPECT_EQ(r.game.calls.size(), 2u) << i;
    EXPECT_EQ(r.game.calls[0].hash, kPlayerPedId) << i;
    r.Set(id, false, 0, i);  // the running scenario is stopped before the next one starts
  }
  EXPECT_EQ(r.Of(hash::TASK_START_SCENARIO_IN_PLACE_HASH).back().slots[2], 0x3A3DEBC6u);  // Lean wall 2
  EXPECT_EQ(hash::TASK_START_SCENARIO_IN_PLACE_HASH, 0xEDD6EAB0ADB4ABC9ull);
}

TEST(BodyguardScenario, SelectingAgainWhileRunningStopsItWithWorldsmithsClearAndForgetsThePed) {
  Rig r;
  r.Add();
  const int id = r.Id("Scenario", "Face, scenarios, voice");
  r.Set(id, false, 0, 4);  // start: the port remembers the ped it started
  ASSERT_EQ(r.Count(hash::TASK_START_SCENARIO_IN_PLACE_HASH), 1);
  r.game.calls.clear();
  r.Set(id, false, 0, 7);  // again, any entry: stop instead of start
  ASSERT_EQ(r.game.calls.size(), 2u);
  EXPECT_EQ(r.game.calls[0].hash, kPlayerPedId);
  EXPECT_EQ(r.game.calls[1].hash, hash::CLEAR_PED_TASKS);
  EXPECT_EQ(r.game.calls[1].slots, StopSlots(r.game.me));
  EXPECT_EQ(hash::CLEAR_PED_TASKS, 0xE9500D321E10C3EDull);
  r.game.calls.clear();
  r.Set(id, false, 0, 7);  // the ped is forgotten: a start again, of the entry picked now
  ASSERT_EQ(r.Count(hash::TASK_START_SCENARIO_IN_PLACE_HASH), 1);
  EXPECT_EQ(r.Count(hash::CLEAR_PED_TASKS), 0);
  EXPECT_EQ(r.Of(hash::TASK_START_SCENARIO_IN_PLACE_HASH)[0].slots,
            ScenarioSlots(r.game.me, animation_table::kScenarios[7].hash));
}

TEST(BodyguardScenario, NoPlayerOrARefusedPlayerReadSendsNothing) {
  Rig r;
  r.Add();
  const int id = r.Id("Scenario", "Face, scenarios, voice");
  r.game.me = {0, 0};  // loading screen
  r.Set(id, false, 0, 3);
  EXPECT_EQ(r.Count(hash::TASK_START_SCENARIO_IN_PLACE_HASH), 0);
  r.game.me = {0x11, 0x22};
  r.game.refuse.insert(kPlayerPedId);  // the core refuses PLAYER_PED_ID: Call<EntityHandle> reads null
  r.Set(id, false, 0, 3);
  EXPECT_EQ(r.Count(hash::TASK_START_SCENARIO_IN_PLACE_HASH), 0);
  r.game.refuse.clear();
  r.Set(id, false, 0, 3);  // nothing was started before: this is a start, not a stop
  EXPECT_EQ(r.Count(hash::TASK_START_SCENARIO_IN_PLACE_HASH), 1);
  EXPECT_EQ(r.Count(hash::CLEAR_PED_TASKS), 0);
  // Running, then the player read is refused: no stop is sent and the ped is kept, so the next select stops.
  r.game.refuse.insert(kPlayerPedId);
  r.Set(id, false, 0, 3);
  EXPECT_EQ(r.Count(hash::CLEAR_PED_TASKS), 0);
  r.game.refuse.clear();
  r.Set(id, false, 0, 3);
  EXPECT_EQ(r.Count(hash::CLEAR_PED_TASKS), 1);
  EXPECT_EQ(r.Count(hash::TASK_START_SCENARIO_IN_PLACE_HASH), 1);
}

TEST(BodyguardScenario, AnIndexPastTheTableSendsNothing) {
  Rig r;
  r.Add();
  r.Set(r.Id("Scenario", "Face, scenarios, voice"), false, 0, std::size(animation_table::kScenarios));
  EXPECT_TRUE(r.game.calls.empty());
}

TEST(BodyguardScenario, ResetStopsOnlyAScenarioThePortStarted) {
  Rig r;
  r.Add();
  const int id = r.Id("Scenario", "Face, scenarios, voice");
  EXPECT_EQ(r.reg.ResetAll(), 0u);  // never started: nothing sent, not counted
  EXPECT_TRUE(r.game.calls.empty());
  r.Set(id, false, 0, 0);
  r.game.calls.clear();
  EXPECT_EQ(r.reg.ResetAll(), 1u);  // started: one stop, counted
  ASSERT_EQ(r.game.calls.size(), 2u);
  EXPECT_EQ(r.game.calls[1].hash, hash::CLEAR_PED_TASKS);
  EXPECT_EQ(r.game.calls[1].slots, StopSlots(r.game.me));
  r.game.calls.clear();
  EXPECT_EQ(r.reg.ResetAll(), 0u);  // the ped is forgotten: no second stop
  EXPECT_TRUE(r.game.calls.empty());
  r.Set(id, false, 0, 0);  // and the next select starts
  r.Set(id, false, 0, 0);  // stopped by a select: a reset after it sends nothing
  r.game.calls.clear();
  EXPECT_EQ(r.reg.ResetAll(), 0u);
  EXPECT_TRUE(r.game.calls.empty());
}

// Final review I1: the port remembers the ped it sent the start to, and only a start that reached the game.
TEST(BodyguardScenario, ARefusedStartRemembersNothingAndTheNextCrossStarts) {
  Rig r;
  r.Add();
  const int id = r.Id("Scenario", "Face, scenarios, voice");
  r.game.refuse.insert(hash::TASK_START_SCENARIO_IN_PLACE_HASH);  // the core refuses the start: no call
  r.Set(id, false, 0, 2);
  ASSERT_EQ(r.game.calls.size(), 1u);
  EXPECT_EQ(r.game.calls[0].hash, kPlayerPedId);
  r.game.refuse.clear();
  r.game.calls.clear();
  EXPECT_EQ(r.reg.ResetAll(), 0u);  // nothing was started: no clear, not counted
  EXPECT_TRUE(r.game.calls.empty());
  r.Set(id, false, 0, 5);  // a start, not a clear
  ASSERT_EQ(r.game.calls.size(), 2u);
  EXPECT_EQ(r.game.calls[0].hash, kPlayerPedId);
  EXPECT_EQ(r.game.calls[1].hash, hash::TASK_START_SCENARIO_IN_PLACE_HASH);
  EXPECT_EQ(r.game.calls[1].slots, ScenarioSlots(r.game.me, animation_table::kScenarios[5].hash));
  EXPECT_EQ(r.Count(hash::CLEAR_PED_TASKS), 0);
}

TEST(BodyguardScenario, AfterThePlayerPedChangesCrossStartsOnTheNewPedInsteadOfClearing) {
  Rig r;
  r.Add();
  const int id = r.Id("Scenario", "Face, scenarios, voice");
  const EntityHandle first = r.game.me;
  r.Set(id, false, 0, 1);  // started on `first`
  ASSERT_EQ(r.Count(hash::TASK_START_SCENARIO_IN_PLACE_HASH), 1);
  constexpr EntityHandle kRespawned{0x33, 0x44};  // died and respawned, or another model through Player Model
  r.game.me = kRespawned;
  r.game.calls.clear();
  r.Set(id, false, 0, 6);  // not the ped the start went to: a start on the new ped, no clear
  ASSERT_EQ(r.game.calls.size(), 2u);
  EXPECT_EQ(r.game.calls[0].hash, kPlayerPedId);
  EXPECT_EQ(r.game.calls[1].hash, hash::TASK_START_SCENARIO_IN_PLACE_HASH);
  EXPECT_EQ(r.game.calls[1].slots, ScenarioSlots(kRespawned, animation_table::kScenarios[6].hash));
  r.game.calls.clear();
  r.Set(id, false, 0, 6);  // the new ped is the one started: Cross clears it
  ASSERT_EQ(r.game.calls.size(), 2u);
  EXPECT_EQ(r.game.calls[1].hash, hash::CLEAR_PED_TASKS);
  EXPECT_EQ(r.game.calls[1].slots, StopSlots(kRespawned));
  // Back to the first ped: its handle was dropped when the new start went out, so Cross starts.
  r.game.me = first;
  r.game.calls.clear();
  r.Set(id, false, 0, 0);
  ASSERT_EQ(r.game.calls.size(), 2u);
  EXPECT_EQ(r.game.calls[1].hash, hash::TASK_START_SCENARIO_IN_PLACE_HASH);
  EXPECT_EQ(r.game.calls[1].slots, ScenarioSlots(first, animation_table::kScenarios[0].hash));
}

TEST(BodyguardScenario, ResetWithADifferentPlayerPedSendsNothingAndForgetsTheStart) {
  Rig r;
  r.Add();
  const int id = r.Id("Scenario", "Face, scenarios, voice");
  const EntityHandle first = r.game.me;
  r.Set(id, false, 0, 3);
  ASSERT_EQ(r.Count(hash::TASK_START_SCENARIO_IN_PLACE_HASH), 1);
  r.game.me = {0x33, 0x44};  // a borrowed model (Player Model) or a respawn: not the ped the start went to
  r.game.calls.clear();
  EXPECT_EQ(r.reg.ResetAll(), 0u);
  ASSERT_EQ(r.game.calls.size(), 1u);  // only the player read
  EXPECT_EQ(r.game.calls[0].hash, kPlayerPedId);
  // The handle is dropped: back on the first ped, a reset sends nothing and Cross starts.
  r.game.me = first;
  r.game.calls.clear();
  EXPECT_EQ(r.reg.ResetAll(), 0u);
  EXPECT_TRUE(r.game.calls.empty());
  r.Set(id, false, 0, 3);
  ASSERT_EQ(r.game.calls.size(), 2u);
  EXPECT_EQ(r.game.calls[1].hash, hash::TASK_START_SCENARIO_IN_PLACE_HASH);
  EXPECT_EQ(r.game.calls[1].slots, ScenarioSlots(first, animation_table::kScenarios[3].hash));
  // A reset with no player (loading screen) or a refused player read sends nothing and forgets the start too.
  r.game.me = {0, 0};
  r.game.calls.clear();
  EXPECT_EQ(r.reg.ResetAll(), 0u);
  EXPECT_EQ(r.Count(hash::CLEAR_PED_TASKS), 0);
  r.game.me = first;
  r.game.calls.clear();
  r.Set(id, false, 0, 4);
  EXPECT_EQ(r.Count(hash::TASK_START_SCENARIO_IN_PLACE_HASH), 1);
  EXPECT_EQ(r.Count(hash::CLEAR_PED_TASKS), 0);
  r.game.refuse.insert(kPlayerPedId);
  r.game.calls.clear();
  EXPECT_EQ(r.reg.ResetAll(), 0u);
  EXPECT_TRUE(r.game.calls.empty());
  r.game.refuse.clear();
  r.Set(id, false, 0, 4);
  EXPECT_EQ(r.Count(hash::TASK_START_SCENARIO_IN_PLACE_HASH), 1);
  EXPECT_EQ(r.Count(hash::CLEAR_PED_TASKS), 0);
  EXPECT_EQ(r.Of(hash::TASK_START_SCENARIO_IN_PLACE_HASH)[0].slots,
            ScenarioSlots(first, animation_table::kScenarios[4].hash));
}

TEST(BodyguardScenario, ASettingsLoadSendsNothing) {
  // A Cross list is never applied from config.json, before or after a scenario was started.
  Rig r;
  r.Add();
  const int id = r.Id("Scenario", "Face, scenarios, voice");
  Change c;
  c.id = id;
  c.kind = ItemKind::List;
  c.index = 2;
  r.reg.ApplyFromFile(c);
  r.Pump();
  EXPECT_TRUE(r.game.calls.empty());
  r.Set(id, false, 0, 1);
  r.game.calls.clear();
  r.reg.ApplyFromFile(c);
  r.Pump();
  EXPECT_TRUE(r.game.calls.empty());
  EXPECT_FALSE(r.reg.IsTicking(id));
}

TEST(BodyguardMenu, AnimationReasonsNameLeonidasHandlersAndTheMissingNatives) {
  Rig r;
  r.Add();
  auto why = [&](std::string_view label, std::string_view page) { return r.reg.row(r.Id(label, page)).unavailable; };
  const std::string anim = "Animations (play on bodyguards)", face = "Face, scenarios, voice";
  for (const char* p : {"Dances", "Fun", "Other (5661)", "Play on", "Loop", "Paired (ready)"})
    EXPECT_NE(why(p, anim).find("TASK_PLAY_ANIM has no NativeDB entry"), std::string::npos) << p;
  EXPECT_NE(why("Stop animation", anim).find("STOP_ANIM_PLAYBACK"), std::string::npos);
  EXPECT_NE(why("Stop animation", "Bodyguard Menu").find("0x6ba65"), std::string::npos);
  EXPECT_NE(why("Stop scenario", face).find("0x6d293e0"), std::string::npos);
  EXPECT_NE(why("Say ouch", face).find("guide-order-conflict"), std::string::npos);
  EXPECT_NE(why("Play face clip", face).find("argc 1"), std::string::npos);
  EXPECT_NE(why("Walk style (mood)", anim).find("0x6c516e0"), std::string::npos);
  EXPECT_NE(why("Walk style (mood)", anim).find("_PED_EMOTIONAL_PRESET_LOCO_MOTION"), std::string::npos);
  EXPECT_EQ(why("Walk style (mood)", anim).find("at any confidence"), std::string::npos);
  EXPECT_NE(why("Give weapon to guards", "Bodyguard Menu").find("_GIVE_WEAPON_COLLECTION_TO_PED"), std::string::npos);
  EXPECT_NE(why("Follow me", "Bodyguard Menu").find("SET_PED_CAN_TELEPORT_TO_GROUP_LEADER"), std::string::npos);
}

// Task 5 fix round 1: the chauffeur is not ported; its reason must not say that PIN / UNPIN are missing.
TEST(BodyguardMenu, ChauffeurReasonSaysWhatIsMissingNotTheScriptTasks) {
  Rig r;
  r.Add();
  const std::string why = r.reg.row(r.Id("Chauffeur to waypoint", "Other peds")).unavailable;
  EXPECT_EQ(why,
            "not available on PC yet: the chauffeur (its ped, its car and the drive to the waypoint) is not ported, and "
            "this row is not wired to the vehicle spawn");
  EXPECT_EQ(why.find("PIN"), std::string::npos);
}

// Spawn vehicle plan, Task 9: the vehicle spawn exists now, so these two rows say what is really missing: the convoy
// (kConvoy, as the rest of its page) and the attackers (as Spawn attackers), never the script tasks or a factory.
TEST(BodyguardMenu, ConvoyAndVehicleAttackersNameTheirOwnReason) {
  Rig r;
  r.Add();
  auto why = [&](std::string_view label, std::string_view page) { return r.reg.row(r.Id(label, page)).unavailable; };
  const std::string convoy = why("Spawn convoy car (vehicle list)", "Vehicle convoy");
  const std::string attackers = why("Vehicle attackers", "Spawn and attackers");
  EXPECT_EQ(convoy, why("Convoy (guards drive behind me)", "Vehicle convoy"));  // kConvoy alone
  EXPECT_EQ(convoy,
            "Worldsmith's convoy (people.rs escort) picks the guards' cars from the game's vehicle pool at fixed "
            "offsets (not ported)");
  EXPECT_EQ(attackers, why("Spawn attackers", "Spawn and attackers"));  // the attackers' reason alone
  for (const std::string& w : {convoy, attackers}) {
    EXPECT_EQ(w.find("vehicle factory"), std::string::npos) << w;
    EXPECT_EQ(w.find(kSpawnUnavailable), std::string::npos) << w;
    EXPECT_EQ(w.find("PIN"), std::string::npos) << w;
  }
  EXPECT_FALSE(r.reg.row(r.Id("Spawn convoy car (vehicle list)", "Vehicle convoy")).available());
  EXPECT_FALSE(r.reg.row(r.Id("Vehicle attackers", "Spawn and attackers")).available());
}

// ======================= the guards =======================

TEST(Bodyguards, SpotIsWorldsmithsGoldenAngleSpiral) {
  const GuardSpot s0 = GuardSpotAt({100, 200, 30}, 0);
  EXPECT_FLOAT_EQ(s0.x, 103);
  EXPECT_FLOAT_EQ(s0.y, 200);
  EXPECT_FLOAT_EQ(s0.heading, 90);
  const GuardSpot s1 = GuardSpotAt({100, 200, 30}, 1);  // angle 2.399963, 4 m out
  EXPECT_NEAR(s1.x, 100 + 4 * std::cos(2.399963f), 1e-4);
  EXPECT_NEAR(s1.y, 200 + 4 * std::sin(2.399963f), 1e-4);
  EXPECT_NEAR(s1.heading, 2.399963f * 180 / 3.14159265f + 90, 1e-3);
}

TEST(Bodyguards, SpawnMakesCountSoldiersOneAfterTheOtherWithWorldsmithsSetup) {
  Rig r;
  r.Add();
  r.game.ground = 5.0f;
  r.Press("Spawn bodyguard(s)");  // Count starts at 2
  ASSERT_EQ(r.create.calls, 1);
  EXPECT_EQ(r.create.model, kSoldierModel);
  EXPECT_FLOAT_EQ(r.create.at.x, 103);
  EXPECT_FLOAT_EQ(r.create.at.y, 200);
  EXPECT_FLOAT_EQ(r.create.at.z, 6);  // ground 5 + 1
  EXPECT_FLOAT_EQ(r.create.heading, 90);
  ASSERT_EQ(r.Count(hash::GET_GROUND_Z_AND_NORMAL), 1);
  EXPECT_EQ(r.Of(hash::GET_GROUND_Z_AND_NORMAL)[0].slots[1], F(33));  // from the player's z + 3
  r.game.calls.clear();
  r.Answer(kA);
  // guard(): the named calls, in Worldsmith's order, then Invincible (on from the start).
  std::vector<Recorded> want = {
      {hash::SET_ENTITY_AS_MISSION_ENTITY, H(kA, {1, 1})},
      {hash::SET_PED_COMBAT_INFO, H(kA, {Joaat("aggressive")})},
      {hash::SET_PED_RELATIONSHIP_GROUP_HASH, H(kA, {Joaat("rel_player_ally")})},
      {hash::SET_PED_COMBAT_ATTRIBUTES, H(kA, {7, 1})},
      {hash::SET_PED_COMBAT_ATTRIBUTES, H(kA, {8, 0})},
      {hash::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS, H(kA, {0})},
      {hash::SET_RELATIONSHIP_BETWEEN_GROUPS, {5, Joaat("rel_player_ally"), Joaat("rel_player_enemy")}},
      {hash::SET_RELATIONSHIP_BETWEEN_GROUPS, {5, Joaat("rel_player_enemy"), Joaat("rel_player_ally")}},
      {hash::SET_RELATIONSHIP_BETWEEN_GROUPS, {5, Joaat("rel_player_ally"), Joaat("hates_player")}},
      {hash::SET_RELATIONSHIP_BETWEEN_GROUPS, {5, Joaat("hates_player"), Joaat("rel_player_ally")}},
  };
  ASSERT_GE(r.game.calls.size(), want.size());
  for (size_t i = 0; i < want.size(); ++i) {
    EXPECT_EQ(r.game.calls[i].hash, want[i].hash) << i;
    EXPECT_EQ(r.game.calls[i].slots, want[i].slots) << i;
  }
  ASSERT_EQ(r.Count(hash::SET_ENTITY_INVINCIBLE), 1);
  EXPECT_EQ(r.Of(hash::SET_ENTITY_INVINCIBLE)[0].slots, H(kA, {1}));
  ASSERT_EQ(r.create.calls, 2);  // the second guard is started once the first is made
  EXPECT_NEAR(r.create.at.x, 100 + 4 * std::cos(2.399963f), 1e-4);
  r.Answer(kB);
  EXPECT_EQ(r.create.calls, 2);
  EXPECT_EQ(r.guards->List(), (std::vector<EntityHandle>{kA, kB}));
  for (const SpawnedEntity& e : r.sp->entries()) EXPECT_EQ(e.kind, SpawnKind::Bodyguard);
  EXPECT_TRUE(r.Said("bodyguards: 2 made"));
  EXPECT_TRUE(r.guards->invincible_engaged());
}

TEST(Bodyguards, CountSetsHowManyAndNoGroundUsesThePlayersHeight) {
  Rig r;
  r.Add();
  r.Set(r.Id("Count", "Bodyguard Menu"), false, 1);
  r.Press("Spawn bodyguard(s)");
  EXPECT_FLOAT_EQ(r.create.at.z, 30);  // no ground hit: the player's z
  r.Answer(kA);
  EXPECT_EQ(r.create.calls, 1);
  EXPECT_TRUE(r.Said("bodyguards: 1 made"));
}

TEST(Bodyguards, ANullPedEndsTheChain) {
  Rig r;
  r.Add();
  r.Press("Spawn bodyguard(s)");
  r.Answer({});
  EXPECT_EQ(r.create.calls, 1);
  EXPECT_EQ(r.Count(hash::SET_ENTITY_INVINCIBLE), 0);
  EXPECT_TRUE(r.guards->List().empty());
}

TEST(Bodyguards, KillAllSetsHealthZeroOnTheLivingGuardsOnly) {
  Rig r;
  r.Add();
  r.TwoGuards();
  r.game.dead[kB.lo] = true;
  r.game.calls.clear();
  r.Press("Kill all bodyguards");
  ASSERT_EQ(r.Count(hash::SET_ENTITY_HEALTH), 1);
  EXPECT_EQ(r.Of(hash::SET_ENTITY_HEALTH)[0].slots, H(kA, {0, 0, 0, 1, 1}));  // world.rs:47
  EXPECT_TRUE(r.Said("bodyguards: 1 killed"));
}

TEST(Bodyguards, DeleteAllDeletesOnlyTheGuardsOnAPedTaskThread) {
  Rig r;
  r.Add();
  r.sp->Record({0xC1, 0xC2}, kSoldierModel, SpawnKind::Ped);
  r.game.exists[0xC1] = true;
  r.TwoGuards();
  r.game.calls.clear();
  r.Press("Delete all bodyguards");
  r.Pump();  // the spooner's delete, on a PED_TASK thread
  EXPECT_EQ(r.Count(hash::DELETE_PED), 2);
  ASSERT_EQ(r.sp->entries().size(), 1u);
  EXPECT_EQ(r.sp->entries()[0].kind, SpawnKind::Ped);
  r.game.calls.clear();
  r.Press("Delete all bodyguards");
  EXPECT_TRUE(r.Said(kNoGuards));
  EXPECT_TRUE(r.jobs.empty());
}

TEST(Bodyguards, InvincibleOffRestoresAndResetAllCountsItOnlyWhenItChangedAGuard) {
  Rig r;
  r.Add();
  EXPECT_EQ(r.reg.ResetAll(), 0u);  // fresh: Invincible and Attack are on but did nothing
  r.Pump();
  EXPECT_TRUE(r.game.calls.empty());
  r.Set(r.Id("Invincible"), true);
  r.Set(r.Id("Attack my target"), true);
  r.TwoGuards();
  r.game.calls.clear();
  EXPECT_EQ(r.reg.ResetAll(), 1u);  // Invincible made the guards invincible; Attack sent nobody
  r.Pump();
  const auto inv = r.Of(hash::SET_ENTITY_INVINCIBLE);
  ASSERT_EQ(inv.size(), 2u);
  EXPECT_EQ(inv[0].slots, H(kA, {0}));
  EXPECT_EQ(inv[1].slots, H(kB, {0}));
  EXPECT_EQ(r.Count(hash::DELETE_PED), 0);  // guards are never deleted by a reset
  r.game.calls.clear();
  r.Set(r.Id("Invincible"), true);
  EXPECT_EQ(r.Count(hash::SET_ENTITY_INVINCIBLE), 2);
}

TEST(Bodyguards, AttackTickWithNoGuardsDoesNothing) {
  Rig r;
  r.Add();
  // On from the start: it ticks at once, but with no guards it calls nothing and queues nothing.
  std::vector<std::string> ticking;
  for (int id = 1; id <= int(r.reg.size()); ++id)
    if (r.reg.IsTicking(id)) ticking.push_back(r.reg.row(id).label);
  EXPECT_EQ(ticking, std::vector<std::string>{"Attack my target"});
  r.now += kGuardTickMs;
  r.reg.Tick(r.now);
  r.reg.Tick(r.now + kGuardTickMs);
  r.Pump();
  EXPECT_TRUE(r.game.calls.empty());
  EXPECT_TRUE(r.jobs.empty());
}

TEST(Bodyguards, AttackSendsTheGuardsOnFootAtWhatThePlayerShootsAtOnce) {
  Rig r;
  r.Add();
  r.TwoGuards();
  r.game.in_car[kB.lo] = true;
  r.game.exists[kT.lo] = true;
  r.game.is_ped[kT.lo] = true;
  r.game.free_aim = kT;
  r.game.shooting = true;
  r.game.calls.clear();
  r.guards->AttackTick();
  EXPECT_EQ(r.Count(hash::REGISTER_TARGET), 0);  // on a PED_TASK thread, in the next Pump
  r.Pump();
  ASSERT_EQ(r.Count(hash::GET_ENTITY_PLAYER_IS_FREE_AIMING_AT), 1);
  EXPECT_EQ(r.Of(hash::GET_ENTITY_PLAYER_IS_FREE_AIMING_AT)[0].slots[0], 7u);  // the player index's low 32 bits
  ASSERT_EQ(r.Count(hash::REGISTER_TARGET), 1);
  EXPECT_EQ(r.Of(hash::REGISTER_TARGET)[0].slots, H(kA, {kT.lo, kT.hi, 1}));
  ASSERT_EQ(r.Count(hash::TASK_COMBAT_PED), 1);
  EXPECT_EQ(r.Of(hash::TASK_COMBAT_PED)[0].slots, H(kA, {kT.lo, kT.hi, 0, 0, 0xffffffffu, 0}));
  EXPECT_TRUE(r.guards->attack_engaged());
  r.game.calls.clear();
  r.guards->AttackTick();
  r.Pump();
  EXPECT_EQ(r.Count(hash::TASK_COMBAT_PED), 0);  // the same target: not sent again
}

TEST(Bodyguards, AttackIgnoresTargetsThePlayerHasNotShotOrHurtAndNonPeds) {
  Rig r;
  r.Add();
  r.TwoGuards();
  r.game.exists[kT.lo] = true;
  r.game.is_ped[kT.lo] = true;
  r.game.lock_on = kT;  // lock-on, not shooting, not hurt
  r.guards->AttackTick();
  r.Pump();
  EXPECT_EQ(r.Count(hash::TASK_COMBAT_PED), 0);
  r.game.damaged = true;
  r.game.is_ped[kT.lo] = false;  // hurt, but not a ped
  r.guards->AttackTick();
  r.Pump();
  EXPECT_EQ(r.Count(hash::TASK_COMBAT_PED), 0);
  r.game.free_aim = kA;  // a guard is never a target; lock-on is not read once free aim answered
  r.game.is_ped[kA.lo] = true;
  r.guards->AttackTick();
  r.Pump();
  EXPECT_EQ(r.Count(hash::TASK_COMBAT_PED), 0);
  r.game.free_aim.reset();
  r.game.lock_on.reset();
  r.game.melee = kT;  // melee, and hurt
  r.game.is_ped[kT.lo] = true;
  r.guards->AttackTick();
  r.Pump();
  EXPECT_EQ(r.Count(hash::TASK_COMBAT_PED), 2);
  ASSERT_GE(r.Count(hash::GET_MELEE_TARGET_FOR_PED), 1);
  EXPECT_EQ(r.Of(hash::GET_MELEE_TARGET_FOR_PED).back().slots, H(r.game.me));  // Worldsmith's two slots
}

TEST(Bodyguards, AttackOffForgetsTheTargetAndStopsTicking) {
  Rig r;
  r.Add();
  r.TwoGuards();
  r.game.exists[kT.lo] = true;
  r.game.is_ped[kT.lo] = true;
  r.game.free_aim = kT;
  r.game.shooting = true;
  r.guards->AttackTick();
  r.Pump();
  const int id = r.Id("Attack my target");
  r.Set(id, false);
  EXPECT_FALSE(r.reg.IsTicking(id));
  EXPECT_FALSE(r.guards->attack_engaged());
  r.game.calls.clear();
  r.guards->AttackTick();  // off: nothing
  r.Pump();
  EXPECT_TRUE(r.game.calls.empty());
  r.Set(id, true);
  r.guards->AttackTick();
  r.Pump();
  EXPECT_EQ(r.Count(hash::TASK_COMBAT_PED), 2);  // forgotten: sent again
}

TEST(Bodyguards, UnloadLetsTheGuardsGoWithoutANative) {
  Rig r;
  r.Add();
  r.TwoGuards();
  r.guards->AttackTick();  // queued
  r.Press("Spawn bodyguard(s)");  // a chain under way
  r.game.calls.clear();
  r.guards->Abandon();
  r.sp->Abandon();
  r.tasks.Abandon();
  r.Pump();
  if (auto late = std::move(r.create.done)) late({0xD1, 0xD2});  // a late answer is ignored
  EXPECT_TRUE(r.sp->entries().empty());
  EXPECT_EQ(r.Count(hash::DELETE_PED), 0);
  EXPECT_EQ(r.Count(hash::SET_ENTITY_INVINCIBLE), 0);
  EXPECT_EQ(r.Count(hash::TASK_COMBAT_PED), 0);
}

// ---- Task 8f2 fix 1 ----

TEST(Bodyguards, SpawnAgainDismissesTheGuardsThereFirst) {
  Rig r;
  r.Add();
  r.TwoGuards();
  r.game.calls.clear();
  r.Press("Spawn bodyguard(s)");  // people.rs:448-450: has_guards -> dismiss, then the new set
  EXPECT_EQ(r.create.calls, 3);
  r.Pump();  // the dismiss, on a PED_TASK thread
  const auto del = r.Of(hash::DELETE_PED);
  ASSERT_EQ(del.size(), 2u);
  r.Answer({0xE1, 0xE2});
  r.Pump();
  EXPECT_EQ(r.Count(hash::DELETE_PED), 2);  // the new guard is not taken by the dismiss
  EXPECT_EQ(r.create.calls, 4);
  r.Answer({0xF1, 0xF2});
  EXPECT_EQ(r.guards->List(), (std::vector<EntityHandle>{{0xE1, 0xE2}, {0xF1, 0xF2}}));
}

TEST(Bodyguards, SpawnWhileAPedIsStillSpawningDismissesNobody) {
  Rig r;
  r.Add();
  r.TwoGuards();
  r.sp->SpawnPed(kSoldierModel, SpawnKind::Ped, {}, 0);  // busy
  r.game.calls.clear();
  r.Press("Spawn bodyguard(s)");
  r.Pump();
  EXPECT_EQ(r.Count(hash::DELETE_PED), 0);
  EXPECT_TRUE(r.Said(kPedStillSpawning));
  EXPECT_EQ(r.guards->List().size(), 2u);
}

TEST(Bodyguards, KillAllWithNoGuardsSaysSo) {
  Rig r;
  r.Add();
  r.Press("Kill all bodyguards");
  EXPECT_TRUE(r.Said(kNoGuards));
  EXPECT_TRUE(r.game.calls.empty());
}

TEST(Bodyguards, InvincibleIsNotCountedOnceNoGuardRemains) {
  Rig r;
  r.Add();
  r.TwoGuards();
  EXPECT_TRUE(r.guards->invincible_engaged());
  r.Press("Delete all bodyguards");
  r.Pump();
  EXPECT_FALSE(r.guards->invincible_engaged());
  r.game.calls.clear();
  EXPECT_EQ(r.reg.ResetAll(), 0u);  // nothing left that it changed
  EXPECT_EQ(r.Count(hash::SET_ENTITY_INVINCIBLE), 0);
}
