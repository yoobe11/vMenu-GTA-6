// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <atomic>
#include <cstdint>

namespace leonida::gate {

// The detour the PLAYER_PED_ID lock-call stub jumps to (one per core DLL), split out of the core so
// the tests can drive it on a fake handler.
//
// Detour(lock) runs the tick FIRST, then calls previous (the native lock enter, or a hook chained
// before us), the same order as Worldsmith, which runs its jobs before the handler body. So
// natives a job calls run with the lock NOT held by this frame, and each handler takes and
// releases the lock itself: nothing relies on the lock being re-entrant.
//
// A job that calls PLAYER_PED_ID re-enters this detour on the same thread. A thread-local
// "pumping" flag makes that inner pass skip the tick and go straight to the lock enter, so the
// native runs normally and returns its value. Only one thread ticks at a time (a busy flag); the
// others pass straight through.

using TickFn = void (*)() noexcept;

// What the lock call pointed at before us; CallSiteHook::Install publishes it here.
extern std::atomic<uintptr_t> previous;

void SetTick(TickFn tick);       // set before the hook goes live
void SetOpen(bool open);         // false: every pass goes straight to previous
int InFlight();                  // threads inside Detour right now
bool Pumping();                  // this thread is inside the tick

void Detour(void* lock);

}  // namespace leonida::gate
