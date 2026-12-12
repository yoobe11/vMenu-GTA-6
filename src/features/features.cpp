// SPDX-License-Identifier: GPL-3.0-or-later
#include "features.h"

#include <atomic>
#include <chrono>
#include <thread>

#include "bodyguard.h"
#include "consumables.h"
#include "debug.h"
#include "fun.h"
#include "game_mods.h"
#include "ipl.h"
#include "misc.h"
#include "missions.h"
#include "native_queue.h"
#include "particles.h"
#include "runtime_pages.h"
#include "player_model.h"
#include "script_task.h"
#include "self.h"
#include "settings.h"
#include "spawn.h"
#include "spooner.h"
#include "stats.h"
#include "teleport.h"
#include "vehicle.h"
#include "wanted.h"
#include "weapon.h"
#include "world.h"

namespace leonida::features {

namespace {
std::atomic<bool> g_tick_queued{false};
std::atomic<bool> g_reset_done{false};
std::atomic<size_t> g_reset_rows{0};
std::atomic<uint64_t> g_script_ticks{0};
std::atomic<uint64_t> g_drain_until{0};  // NowMs() by which the unload drain ends (ResetFeaturesBeforeUnload)

uint64_t NowMs() {
  return uint64_t(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch())
                      .count());
}

// The last part of the reset, on a script thread, once the drain below ends.
void EndReset(size_t /*left: logged by the drain*/) {
  Spawner().Abandon();  // a spawn in progress releases its model; spawned cars are kept, not deleted
  Tasks().Abandon();    // nothing is queued or held any more (or the drain logged how many handles are left)
  g_reset_done.store(true);
}

void ResetJob() {
  g_reset_rows.store(Features().ResetAll());
  Guards().Abandon();   // a guard spawn chain and a queued attack check are forgotten; guards are kept
  Spooner().Abandon();  // spawned peds are kept, not deleted: only the references are let go
  Teleports().Release();  // a teleport still settling is unfrozen where it is (not moved back)
  Models().Restore();     // a borrowed model goes back to the own ped (the borrowed ped is let go)
  Models().Abandon();     // outfit and model work still waiting is forgotten
  // Final review I1: every script task still held with PIN (a car, a ped, a weapon being given) is released with
  // UNPIN on its own script thread once the game is done with it, before Tasks().Abandon(), within the unload budget.
  // Queued task steps do nothing from here on (no new PIN, no answer). The spawner gives up after the drain, so its
  // model is not released while the create task still runs. Runs again on later Pumps until the drain ends.
  Tasks().Drain(g_drain_until.load(), &EndReset);
}

void TickJob() {
  g_tick_queued.store(false);
  Features().Tick(NowMs());
}
}  // namespace

FeatureRegistry& Features() {
  static FeatureRegistry reg = [] {
    // The vehicle spawn's game side: script tasks, when the core supplied them before the menus are built.
    if (ScriptTasksAvailable()) Spawner().SetBackend(TaskSpawnBackend(Tasks()));
    FeatureRegistry r;
    AddSelfMenu(r);
    AddPlayerModelMenu(r);
    AddStatsMenu(r);
    AddWantedLevelMenu(r);
    AddWeaponMenu(r);
    AddVehicleMenu(r);
    AddTeleportMenu(r);
    AddWorldMenu(r);
    AddConsumablesMenu(r);
    AddObjectSpoonerMenu(r);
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
  }();
  return reg;
}

bool ResetFeaturesBeforeUnload(uint32_t wait_ms) {
  g_reset_done.store(false);
  // The drain may use half the wait: the reset then still ends (on the next Pump) well inside it.
  g_drain_until.store(NowMs() + wait_ms / 2);
  Enqueue(&ResetJob);
  const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(wait_ms);
  while (!g_reset_done.load()) {
    if (std::chrono::steady_clock::now() >= until) return false;
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  return true;
}

size_t LastResetRows() { return g_reset_rows.load(); }

void ForgetScriptWork() noexcept {
  try {
    Spawner().Abandon(/*release_model=*/false);  // no native here: a spawn in progress is only forgotten
    Guards().Abandon();
    Spooner().Abandon();
    Models().Abandon();
    Tasks().Abandon();
  } catch (...) {
  }
}

uint64_t ScriptTicks() { return g_script_ticks.load(); }

void FeaturesScriptTick() noexcept {
  g_script_ticks.fetch_add(1);
  try {
    if (Features().AnyTicking() && !g_tick_queued.exchange(true)) Enqueue(&TickJob);
  } catch (...) {
  }
}

}  // namespace leonida::features
