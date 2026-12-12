// SPDX-License-Identifier: GPL-3.0-or-later
// The process-wide feature registry and its script-thread hook.
#pragma once
#include <cstddef>
#include <cstdint>

#include "registry.h"

namespace leonida::features {

// Built once (thread-safe) with every ported menu, using the process-wide native queue.
FeatureRegistry& Features();

// Before the core unloads (CoreStop, any thread but the script thread): queues Features().ResetAll
// and waits up to wait_ms for a Pump to run it. True if it ran. False if no Pump ran in time (a
// loading screen, no bridge): then nothing is reset, since natives never run off the script
// thread, and the job is dropped when the bridge clears the queue. Inside the reset, for up to
// wait_ms / 2, every script task still held with PIN is released with UNPIN on its own script
// thread (ScriptTasks::Drain; final review I1); what is still held then is logged and dropped.
bool ResetFeaturesBeforeUnload(uint32_t wait_ms);
size_t LastResetRows();  // rows the last reset switched off that had changed the game (RowSpec::engaged)

// CoreStop, after every hook is out (no Pump can run any more), before the spawn journal is closed:
// the spooner lets go of its references (a create still under way is journaled "abandoned") and
// every script-task step still queued does nothing. Calls no natives, so any thread may run it.
void ForgetScriptWork() noexcept;

// Script thread, once per tick (before Pump): while any row has per-tick work, queues one job that
// runs Features().Tick inside the next Pump. "Hold the picked weather" is on from the start, so in
// the process registry a job is queued every tick; Tick only runs the rows that are due (the hold
// every 2 s, and it does nothing until a weather is picked).
void FeaturesScriptTick() noexcept;
// How many times FeaturesScriptTick ran (any thread): the overlay's game-running clock for the saved settings'
// start delay and crash guard (settings.h RunningClock).
uint64_t ScriptTicks();

}  // namespace leonida::features
