// SPDX-License-Identifier: GPL-3.0-or-later
// from worldsmith by worldsmithh (gamethread.rs, vmhook.rs)
// The game-thread hook's Windows half (docs/ws-phase1-plumbing-map.md section 1, "Design for Yoobe"): the three
// detours and their gate, the install over the three call sites into the game-thread function, and the remover.
// Worldsmith patches the function's entry with its own 8-byte jump; Yoobe re-points the rel32 of the three calls INTO
// it instead (CallSiteHook), so both chain in either load order and Worldsmith's bytes are never touched.
//
// Phase 1 is a LOG-ONLY probe: the tick only counts the call (thread, caller); ReportProbe, on the menu overlay thread,
// writes one summary per 10 s window (final review I2: no I/O on the frame path, where the game holds its locks). The
// game-thread queue is drained only if kQueueEnabled, which is false: no job ever runs on the game thread.
#include "game_thread.h"

#define NOMINMAX
#include <windows.h>

#include <cstdio>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>

#include "callsite_hook.h"
#include "game_window.h"
#include "hooks.h"
#include "log.h"

namespace leonida::game_thread {

// --- The gate ---

namespace gate {

std::atomic<uintptr_t> previous[kSites]{};

namespace {
std::atomic<TickFn> g_tick{nullptr};
std::atomic<bool> g_open{false};
std::atomic<int> g_in_flight{0};
thread_local bool t_ticking = false;

// Reached through site N's stub from the caller's `call`, which passes nothing the function reads, so a plain x64
// function works. The tick first, then the function (or the hook chained before us), as Worldsmith's on_tick.
template <int N>
void Detour() {
  g_in_flight.fetch_add(1);
  const TickFn tick = g_tick.load();
  if (tick && g_open.load() && !t_ticking) {
    t_ticking = true;
    tick(N);  // noexcept
    t_ticking = false;
  }
  reinterpret_cast<void (*)()>(previous[N - 1].load())();
  g_in_flight.fetch_sub(1);
}
}  // namespace

void SetTick(TickFn tick) { g_tick.store(tick); }
void SetOpen(bool open) { g_open.store(open); }
int InFlight() { return g_in_flight.load(); }

const void* DetourFor(int n) {
  switch (n) {
    case 1: return reinterpret_cast<const void*>(&Detour<1>);
    case 2: return reinterpret_cast<const void*>(&Detour<2>);
    case 3: return reinterpret_cast<const void*>(&Detour<3>);
    default: return nullptr;
  }
}

}  // namespace gate

// --- Install and remove ---

namespace {

CallSiteHook g_sites[kSites];
// The reporting state: the probe's log (set before the hook goes live, reset by the remover after it is drained) and
// the reporter. The remover (the loader's thread, or CoreStart's on a failed start) and ReportProbe (the overlay
// thread) both take g_report_mutex, so ReportProbe never writes once the remover has ended the reporting. The game
// thread never takes it.
std::mutex g_report_mutex;
std::optional<LogFile> g_log;  // guarded by g_report_mutex
ProbeReporter g_reporter;      // guarded by g_report_mutex

bool SafeRead(uintptr_t addr, void* dst, size_t n) {
  SIZE_T got = 0;
  return ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<LPCVOID>(addr), dst, n, &got) && got == n;
}

std::string Hex(uint64_t v) {
  char buf[24];
  std::snprintf(buf, sizeof buf, "0x%llx", static_cast<unsigned long long>(v));
  return buf;
}

// Never from the game thread (the remover only).
void Note(const std::string& text) noexcept {
  try {
    std::lock_guard lock(g_report_mutex);
    if (g_log) g_log->Write(text);
  } catch (...) {
  }
}

// Every pass with the gate open: count it, and nothing else. Site 1's caller holds the game's five global locks, so
// the tick does no I/O, allocates nothing and takes no lock (Record is atomics only; ProcessProbe is constinit).
// ReportProbe writes the summary from the overlay thread. Never waits.
void Tick(int caller) noexcept {
  try {
    ProcessProbe().Record(caller, GetCurrentThreadId(), GetTickCount64());
    if constexpr (kQueueEnabled) ProcessQueue().Drain();
  } catch (...) {
  }
}

// Idempotent; throws (so the registry keeps it and the loader keeps the DLL) only if threads are still inside a
// detour after 5 s.
void RemoveGameThread() {
  gate::SetOpen(false);
  bool any = false;
  for (int k = 0; k < kSites; ++k) {
    const std::string site = "game thread: site " + std::to_string(k + 1);
    switch (g_sites[k].Remove()) {
      case CallSiteHook::Removed::Restored:
        Note(site + " restored");
        any = true;
        break;
      case CallSiteHook::Removed::LeftChained:
        Note(site + " left as a pass-through (a later hook owns it)");
        any = true;
        break;
      case CallSiteHook::Removed::NotInstalled:
        break;
    }
  }
  if (any || gate::InFlight() != 0) {
    Sleep(200);  // a thread may be between a call and its stub's jump
  }
  const ULONGLONG start = GetTickCount64();
  while (gate::InFlight() != 0) {
    if (GetTickCount64() - start > 5000) throw std::runtime_error("game thread: threads still inside the hook");
    Sleep(5);
  }
  Sleep(50);  // a thread that just left the count may still be in a detour's epilogue
  ProcessQueue().Close();
  Note("game thread probe: " + std::to_string(ProcessProbe().Counts().calls) + " calls in total");
  std::lock_guard lock(g_report_mutex);  // a ReportProbe under way finishes first; none writes after this
  g_log.reset();
  g_reporter.Forget();
}

bool InstallProbe(const LogFile& log, uintptr_t base, const Addresses& a, HookRegistry& hooks, std::mutex& mutex) {
  const std::array<SitePlan, kSites> plan = PlanSites(a, base, &SafeRead, WorldsmithRanges(a, base));
  int planned = 0;
  for (const SitePlan& p : plan) {
    if (p.site) {
      ++planned;
    } else {
      log.Write("missed game_thread_site " + std::to_string(p.n) + ": " + p.missed);
    }
  }
  const auto summary = [&log](int hooked) {
    log.Write("game thread probe: " + std::to_string(hooked) + " of " + std::to_string(kSites) +
              " sites hooked; log only, the game-thread queue is closed");
  };
  if (planned == 0) {
    summary(0);
    return false;
  }

  // The remover goes in first, so a failure below is undone. The window thread is not looked for here (the game
  // window may not exist yet): ReportProbe resolves it, off the game thread, until it is found.
  {
    std::lock_guard lock(g_report_mutex);
    g_log.emplace(log);
    g_reporter.Forget();
  }
  {
    std::lock_guard lock(mutex);
    hooks.Add("game thread", &RemoveGameThread);
  }
  gate::SetTick(&Tick);
  gate::SetOpen(true);
  int hooked = 0;
  for (const SitePlan& p : plan) {
    if (!p.site) continue;
    const size_t i = static_cast<size_t>(p.n - 1);
    std::string err;
    if (!g_sites[i].Install(p.site, gate::DetourFor(p.n), &err, &gate::previous[i])) {
      log.Write("missed game_thread_site " + std::to_string(p.n) + ": " + err);
      continue;
    }
    ++hooked;
    log.Write("game thread: hooked site " + std::to_string(p.n) + " at " + Hex(p.site) + " (image+" +
              Hex(p.site - base) + "), previous target " + Hex(g_sites[i].previous()));
  }
  summary(hooked);
  if (hooked == 0) gate::SetOpen(false);
  return hooked > 0;
}

}  // namespace

bool ReportProbeAt(uint64_t now_ms) noexcept {
  try {
    std::lock_guard lock(g_report_mutex);
    if (!g_log) return false;  // not installed, or removed
    const LogFile& log = *g_log;
    return g_reporter.Report(ProcessProbe(), now_ms, &GameWindowThread, [&log](const std::string& line) {
      log.Write(line);
    });
  } catch (...) {
    return false;
  }
}

void ReportProbe() noexcept { ReportProbeAt(GetTickCount64()); }

bool InstallGameThread(const LogFile& log, uintptr_t base, const Addresses& a, HookRegistry& hooks, std::mutex& mutex) {
  if constexpr (!kProbeEnabled) {
    log.Write("game thread probe: off in this build");
    return false;
  } else {
    return InstallProbe(log, base, a, hooks, mutex);
  }
}

}  // namespace leonida::game_thread
