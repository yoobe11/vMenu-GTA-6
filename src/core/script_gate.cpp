// SPDX-License-Identifier: GPL-3.0-or-later
#include "script_gate.h"

namespace leonida::gate {

std::atomic<uintptr_t> previous{0};

namespace {
std::atomic<TickFn> g_tick{nullptr};
std::atomic<bool> g_open{false};
std::atomic<bool> g_busy{false};
std::atomic<int> g_in_flight{0};
thread_local bool t_pumping = false;
}  // namespace

void SetTick(TickFn tick) { g_tick.store(tick); }
void SetOpen(bool open) { g_open.store(open); }
int InFlight() { return g_in_flight.load(); }
bool Pumping() { return t_pumping; }

// Reached through the stub from the handler's `call lock_enter`, with rcx = the lock: a plain x64
// call, so an ordinary function works (the handler expects only callee-saved registers back and
// uses nothing the lock enter returns).
void Detour(void* lock) {
  g_in_flight.fetch_add(1);
  const TickFn tick = g_tick.load();
  if (tick && g_open.load() && !t_pumping && !g_busy.exchange(true)) {
    t_pumping = true;
    tick();  // noexcept
    t_pumping = false;
    g_busy.store(false);
  }
  reinterpret_cast<void (*)(void*)>(previous.load())(lock);
  g_in_flight.fetch_sub(1);
}

}  // namespace leonida::gate
