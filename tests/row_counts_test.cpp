// SPDX-License-Identifier: GPL-3.0-or-later
// Task 9: the numbers docs/user-guide.md quotes ("About N of the M rows work", the per-menu table) come from the registry the
// process builds (Features(), features.cpp), counted here by RowSpec::available() per root menu. The script-task rows
// read ScriptTasksAvailable() when their menu is built, so the registry is built twice: with a complete task
// environment (PIN / UNPIN found) and without. If this fails after a change to the rows, update docs/user-guide.md (and the summary in README.md).
#include <gtest/gtest.h>

#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "bodyguard.h"
#include "consumables.h"
#include "debug.h"
#include "features.h"
#include "fun.h"
#include "game_mods.h"
#include "ipl.h"
#include "misc.h"
#include "missions.h"
#include "particles.h"
#include "player_model.h"
#include "runtime_pages.h"
#include "script_task.h"
#include "self.h"
#include "settings.h"
#include "soft_swap.h"
#include "spooner.h"
#include "stats.h"
#include "teleport.h"
#include "vehicle.h"
#include "wanted.h"
#include "weapon.h"
#include "world.h"

using namespace leonida::features;

namespace {

TaskEnv StubEnv() {
  TaskEnv e;
  e.read = [](uint64_t, void*, size_t) { return false; };
  e.tls = [] { return uint64_t{0}; };
  e.call = [](uint64_t, uint64_t) { return uint64_t{0}; };
  e.pin = [](uint64_t*, uint64_t) {};
  e.unpin = [](uint64_t*) {};
  e.image_lo = 1;
  e.image_hi = 2;
  return e;
}

// The same order as Features() in features.cpp. The Soft swap page is counted as on the game with every soft swap
// target found (core/main.cpp attaches them at load; in this process nothing is attached).
FeatureRegistry Build(bool approved = kSpawnVehicleApproved) {
  FeatureRegistry r{[](std::function<void()>) {}};
  AddSelfMenu(r);
  const SoftSwapPage live{&soft_swap::ProcessSwap(), "", {}};
  AddPlayerModelMenu(r, nullptr, &live);
  AddStatsMenu(r);
  AddWantedLevelMenu(r);
  AddWeaponMenu(r);
  AddVehicleMenu(r, Garage(), nullptr, nullptr, approved);
  AddTeleportMenu(r);
  AddWorldMenu(r);
  AddConsumablesMenu(r);
  AddObjectSpoonerMenu(r, nullptr, nullptr, approved);
  AddBodyguardMenu(r);
  AddFunMenu(r);
  AddParticlesMenu(r);
  AddGameModsMenu(r);
  AddXmlCommunityMenu(r);
  AddIplMenu(r);
  AddRunTimeRootPages(r);
  AddSettingsMenu(r);
  AddMiscMenu(r);
  AddMissionsMenu(r);
  AddDebugMenu(r);
  return r;
}

// "<root menu>: <available> of <rows>" lines in first-seen order, then the total.
std::string Counts(const FeatureRegistry& reg) {
  std::vector<std::string> order;
  std::map<std::string, std::pair<int, int>> by;
  int avail = 0;
  for (size_t i = 1; i <= reg.size(); ++i) {
    const RowSpec& s = reg.row(int(i));
    const std::string root = s.path.empty() ? "(root)" : s.path[0];
    if (!by.count(root)) order.push_back(root);
    auto& c = by[root];
    ++c.second;
    if (s.available()) ++c.first, ++avail;
  }
  std::ostringstream o;
  for (const auto& k : order) o << k << ": " << by[k].first << " of " << by[k].second << "\n";
  o << "total: " << avail << " of " << reg.size() << "\n";
  return o.str();
}

}  // namespace

// Where the rows come from since Leonida's tables (docs/leonida-tables.md), by page. Rows (working with the script-task
// functions) before -> after:
//  Teleport 23 (10) -> 2161 (2152): Places, Strip clubs, Nightclubs and Secrets get 2,142 place rows (Secrets 566),
//    in place of 4 greyed rows: +2138 rows, +2142 working, with or without the script-task functions. Map locations
//    stays greyed.
//  Player Model 42 (11) -> 1705 (1673): Model Changer gets 1,664 models and a greyed Favorites row, in place of
//    Worldsmith's two play-as rows (Mandy, Vicki: now models 243 and 374): +1663 rows, +1662 working (11 - 2 + 1664).
//  Object Spooner 31 (6) -> 1694 (1669): Peds & animals gets 1,664 models, in place of the soldier row (now model
//    672): +1663 rows, +1663 working (6 - 1 + 1664).
//  Bodyguard 86 (7) -> 1750 (1671): Pick model gets 1,664 models and a greyed Favorites row, in place of its one greyed
//    row: +1664 rows, +1664 working (7 + 1664).
// Total 976 (262) -> 8104 (7393): +7128 rows (2138 + 1663 + 1663 + 1664), +7131 working (2142 + 1662 + 1663 + 1664).
// Without the script-task functions the model rows are greyed, so only the place rows count: 131 -> 2273 (+2142).
// Soft swap plan Task 4, Player Model 1705 rows (1673 working) -> 1705 (1679), with every soft swap target found:
//  - Soft swap (the story keeps working): "Lucia plays as this model" and "Status" work (memory writes), and so do
//    Leonida's info rows "1.", "2.", "3." (+5); "Both", Jason's toggle and "Keep the model's walk & voice" stay greyed;
//  - Player Model Menu: the info row "Shops & items on a model" (pointing at Soft swap) works too (+1).
// +0 rows, +6 working, with or without the script-task functions (the swap needs none): total 7393 -> 7399,
// without 2273 -> 2279.
// In-game fix 3 (the user's request: three simple choices), Player Model 1705 rows (1679 working) -> 3107 (3083):
//  - removed, 8 rows (the old page): the info rows "1.", "2.", "3." and "Both", the toggles "Lucia plays as this model"
//    and "Jason plays as this model", "Keep the model's walk & voice" and "Status";
//  - added, 7 rows (the new page): "Character to change" (list), "Chosen" (info), "Swap now (then load a save)" and
//    "Undo swap" (actions), "Tip" (info: the save warning), and the two kept, "Keep the model's walk & voice" (greyed)
//    and "Status";
//  - the picker "Change into": one row per model of Leonida's 1,664 that is not an animal. 261 animals, all in the
//    "Animals: ..." categories, are not offered (those categories are left out), so 1,403 rows, all working (a pick
//    only stores the choice);
//  - rows: 1705 - 8 + 7 + 1403 = 3107 (+1,402). Working with the script-task functions: the old page's 5 (1., 2., 3.,
//    Lucia's toggle, Status) become 6 (Character to change, Chosen, Swap now, Undo swap, Tip, Status), plus the 1,403
//    picker rows: 1679 + 1 + 1403 = 3083. Without them "Swap now" is greyed (its play-as needs them): 10 + 5 - 5 +
//    1403 = 1413 (the old page had 5 working: its toggle needed none).
// Total 8104 (7399) -> 9506 (8803): +1,402 rows, +1,404 working; without the script-task functions 2279 -> 3682
// (+1,403).
// Mask checks (read-only), Player Model 3107 rows (3083 working) -> 3110 (3086): the Soft swap page gets the submenu
// "Mask checks (read-only)" with three rows, "Dump looks (P1)", "Watch rebuilds (P2)" and "Dump model infos (P3)".
// They read and log only, need no script-task functions, and work when their game data was found (this test builds the
// page as on the game with every target found). +3 rows, +3 working, with or without the script-task functions:
// total 9506 (8803) -> 9509 (8806), without 3682 -> 3685.
// Menu look (Yoobe Menu), Settings 6 -> 9 rows, all working: Menu theme, Theme effects, Flashing effects. +3 rows, +3
// working: total 9509 (8806) -> 9512 (8809), without 3685 -> 3688.
// Drift (test/combined), Vehicle 117 -> 131 rows (28 -> 42 working): the Drift page's 14 rows, 13 of them working
// (Steering lock is greyed), and Extras > "Drift mode (low tyre grip)" now works. +14 rows, +14 working: total
// 9512 (8809) -> 9526 (8823), without 3688 -> 3702. The mod shop adds no rows here: its rows stay greyed in this test
// (its game data is not attached); with every target found the Vehicle Menu has 47 working (mod_shop_test.cpp).
// Worldsmith parity phase 2, Task 1: Self 62 -> 68 rows (20 -> 26 working): Bulletproof, Fireproof, Explosion-proof,
// Stagger-proof, No fall damage, Fast health regen. +6 rows, +6 working: total 9532 (8829) -> 9538 (8835), without
// 3708 -> 3714.
// Worldsmith parity phase 2, Task 3: Self 26 -> 28 working of 68: "No clip (L1/R1 down/up, L3 fast)" and "No clip
// speed" are filled (no new row). +2 working: total 8836 -> 8838, without 3715 -> 3717.
// Wanted: Suspect stars and Lock suspect stars (ws2, approved 2026-12-12): +2 rows, +2 working: 8840 of 9541, without 3719.
// Worldsmith parity phase 2, Task 5: Vehicle 44 of 133 -> 47 of 134: "Auto-repair" is a new row; "Lock doors" and
// "Indicators" are filled. +1 row, +3 working: total 8843 of 9542, without 3722.
// Worldsmith parity phase 2, Task 6: Teleport 2152 of 2161 -> 2154 of 2162: "Teleport to objective" is filled and
// "Go back to where I was (again: forward)" is new. +1 row, +2 working: total 8845 of 9543, without 3724.
// Worldsmith parity phase 2, Task 7: Misc 3 of 121 -> 6 of 124: the new page Missions & cutscenes (Skip cutscenes,
// Auto-skip checkpoint on fail, Skip checkpoint; saved-progress rows approved 2026-12-12). Skip checkpoint needs the
// script-task functions. +3 rows, +3 working: total 8848 of 9546; without them +2: 3726.
// Spawn vehicle plan, Task 7: Vehicle 47 of 134 -> 47 of 460: Spawn Vehicle's greyed placeholder becomes its 24 class
// pages with Leonida's 327 vehicle rows, all greyed until the user's OK (kSpawnVehicleApproved = false; Task 10 sets
// the final numbers). +326 rows, +0 working: total 8848 of 9872, without 3726 of 9872.
// Spawn vehicle plan, Task 9: Object Spooner 1669 of 1694 -> 1669 of 2047: Spawn Entity Into World > Spawn Vehicle's
// greyed placeholder becomes the 24 class pages with the 327 vehicle rows, and Towing > Spawn a trailer's the 28
// Trailers rows, all greyed until the user's OK (kSpawnVehicleApproved = false). +353 rows, +0 working: total 8848 of
// 10225, without 3726 of 10225.
// Spawn vehicle plan, Task 10: the user approved W1 on 2026-12-12 (kSpawnVehicleApproved = true; W3 / W4 stay greyed).
// Vehicle 47 -> 380 working (+327 vehicles, +6: Spawn inside, Aircraft spawn in the air, Delete previous spawn, Delete
// last spawned, Clone last car, Spawn saved car), Object Spooner 1669 -> 2024 (+327 +28 trailers): +333 +355 = +688
// working, total 8848 -> 9536 of 10225. Without the script-task functions the spawn rows stay greyed: 3726 as before.
// Spawn vehicle plan, Task 10 fix 3: Settings 13 -> 16 rows, all working: the Credits page names vicehook, Kerosene and
// gta6master. +3 rows, +3 working, with or without the script-task functions: total 9536 -> 9539 of 10228, without
// 3726 -> 3729, gate shut 8848 -> 8851.
TEST(RowCounts, PerMenuAvailableRowsWithScriptTasks) {
  SetTaskEnv(StubEnv());
  ASSERT_TRUE(ScriptTasksAvailable());
  const std::string got = Counts(Build());
  SetTaskEnv({});
  EXPECT_EQ(got,
            "Self Menu: 28 of 68\n"
            "Player Model Menu: 3086 of 3110\n"
            "Stats Menu: 0 of 20\n"
            "Wanted Level Menu: 9 of 12\n"
            "Weapon Menu: 117 of 175\n"
            "Vehicle Menu: 380 of 460\n"
            "Teleport Menu: 2154 of 2162\n"
            "World Menu: 32 of 62\n"
            "Consumables Menu: 0 of 79\n"
            "Object Spooner Menu: 2024 of 2047\n"
            "Bodyguard Menu: 1671 of 1750\n"
            "Fun Menu: 5 of 49\n"
            "Particles Menu: 0 of 13\n"
            "Game Mods Menu: 0 of 5\n"
            "XML Community Menu: 0 of 6\n"
            "IPL Menu: 0 of 14\n"
            "Animations Menu: 0 of 1\n"
            "Settings Menu: 16 of 16\n"
            "Misc Menu: 6 of 124\n"
            "Debug Menu: 11 of 55\n"
            "total: 9539 of 10228\n");
}

TEST(RowCounts, PerMenuAvailableRowsWithoutScriptTasks) {
  SetTaskEnv({});
  ASSERT_FALSE(ScriptTasksAvailable());
  EXPECT_EQ(Counts(Build()),
            "Self Menu: 28 of 68\n"
            "Player Model Menu: 1416 of 3110\n"
            "Stats Menu: 0 of 20\n"
            "Wanted Level Menu: 9 of 12\n"
            "Weapon Menu: 5 of 175\n"
            "Vehicle Menu: 47 of 460\n"
            "Teleport Menu: 2154 of 2162\n"
            "World Menu: 32 of 62\n"
            "Consumables Menu: 0 of 79\n"
            "Object Spooner Menu: 0 of 2047\n"
            "Bodyguard Menu: 2 of 1750\n"
            "Fun Menu: 4 of 49\n"
            "Particles Menu: 0 of 13\n"
            "Game Mods Menu: 0 of 5\n"
            "XML Community Menu: 0 of 6\n"
            "IPL Menu: 0 of 14\n"
            "Animations Menu: 0 of 1\n"
            "Settings Menu: 16 of 16\n"
            "Misc Menu: 5 of 124\n"
            "Debug Menu: 11 of 55\n"
            "total: 3729 of 10228\n");
}

// The same build with the gate set both ways, whatever kSpawnVehicleApproved is.
TEST(RowCounts, SpawnRowsWhenApproved) {
  SetTaskEnv(StubEnv());
  const std::string got = Counts(Build(true));
  SetTaskEnv({});
  EXPECT_NE(got.find("Vehicle Menu: 380 of 460\n"), std::string::npos) << got;
  EXPECT_NE(got.find("Object Spooner Menu: 2024 of 2047\n"), std::string::npos) << got;
  EXPECT_NE(got.find("total: 9539 of 10228\n"), std::string::npos) << got;
}

TEST(RowCounts, SpawnRowsGreyedUntilApproved) {
  SetTaskEnv(StubEnv());
  const std::string got = Counts(Build(false));
  SetTaskEnv({});
  EXPECT_NE(got.find("Vehicle Menu: 47 of 460\n"), std::string::npos) << got;
  EXPECT_NE(got.find("Object Spooner Menu: 1669 of 2047\n"), std::string::npos) << got;
  EXPECT_NE(got.find("total: 8851 of 10228\n"), std::string::npos) << got;
}
