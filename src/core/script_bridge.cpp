// SPDX-License-Identifier: GPL-3.0-or-later
// The script-thread bridge. Native discovery follows Worldsmith (worldsmith by worldsmithh,
// GPL-3.0-or-later; docs/worldsmith-architecture.md §4); the hook point is the PS5 Leonida
// HOOK_SCRIPT site (docs/leonida-features.md Part A).
#include "script_bridge.h"

#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <optional>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

#include "callsite_hook.h"
#include "features.h"
#include "input.h"
#include "native_map.h"
#include "overlay.h"
#include "native_queue.h"
#include "natives.h"
#include "patch_bytes.h"
#include "pe.h"
#include "resolver.h"
#include "script_gate.h"

namespace leonida {

namespace {

constexpr uintptr_t kLockCallOffset = 0x1a;  // PLAYER_PED_ID handler: E8 rel32 to the lock enter
// Handler bytes from +7 up to and including the E8 of the lock call. The 7 prologue bytes are left
// out: another mod (Worldsmith) may have replaced them with its own jump.
constexpr const char* kHandlerBody = "83 79 10 00 48 89 CE 78 ?? 48 8D 3D ?? ?? ?? ?? 48 89 F9 E8";

CallSiteHook g_hook;
std::atomic<bool> g_proof_queued{false};
std::optional<LogFile> g_bridge_log;  // set before the hook goes live, reset after it is drained

bool SafeRead(uintptr_t addr, void* dst, size_t n) {
  SIZE_T got = 0;
  return ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<LPCVOID>(addr), dst, n, &got) && got == n;
}

std::string Hex(uint64_t v) {
  char buf[24];
  std::snprintf(buf, sizeof buf, "0x%llx", static_cast<unsigned long long>(v));
  return buf;
}

void ProofJob() {
  const EntityHandle ped = Invoke<EntityHandle>(kPlayerPedId);
  if (ped.lo == 0 && ped.hi == 0) {  // no player yet (loading screen): try again on the next tick
    Enqueue(&ProofJob);
    return;
  }
  const Vector3 at = Invoke<Vector3>(kGetEntityCoords, ped, 0);
  if (g_bridge_log) g_bridge_log->Write(FormatPlayerPedLine(ped, at));
}

void Tick() noexcept {
  try {
    if (!g_proof_queued.exchange(true)) Enqueue(&ProofJob);
    InputTick();
    MenuOverlayTick();
    features::FeaturesScriptTick();
    Pump();
  } catch (...) {
    NativeLog("script tick threw an exception");
  }
}

void Note(const std::string& text) noexcept {
  try {
    if (g_bridge_log) g_bridge_log->Write(text);
  } catch (...) {
  }
}

// Idempotent; throws (so the registry keeps it and the loader keeps the DLL) only if threads are
// still inside the detour after 5 s.
void RemoveScriptBridge() {
  gate::SetOpen(false);
  const CallSiteHook::Removed r = g_hook.Remove();
  if (r == CallSiteHook::Removed::LeftChained) {
    Note("script bridge: a later hook owns the lock call; our stub now passes straight through");
  }
  if (r != CallSiteHook::Removed::NotInstalled || gate::InFlight() != 0) {
    Sleep(200);  // a thread may be between the call and the stub's jump
  }
  const ULONGLONG start = GetTickCount64();
  while (gate::InFlight() != 0) {
    if (GetTickCount64() - start > 5000) throw std::runtime_error("script bridge: threads still inside the hook");
    Sleep(5);
  }
  Sleep(50);  // a thread that just left the gate may still be in the detour's epilogue
  ClearQueue();
  SetNativeLogSink({});
  ClearNativeTable();
  g_bridge_log.reset();
}

}  // namespace

bool InstallScriptBridge(const LogFile& log, const GameImage& game, const Addresses& addrs, HookRegistry& hooks,
                         std::mutex& mutex) {
  auto unavailable = [&log](const std::string& why) {
    log.Write("native bridge unavailable: " + why);
    return false;
  };
  const uintptr_t base = game.base;
  const ReadFn read = [base](uint32_t rva, void* dst, size_t n) { return SafeRead(base + rva, dst, n); };

  // 1. The native map, from .pdata over .text.
  const auto sections = ReadPeSections(read);
  if (!sections) return unavailable("no section table");
  const auto text = std::find_if(sections->begin(), sections->end(), [](const PeSection& s) {
    return std::string_view(s.name.data(), 6) == std::string_view(".text\0", 6);
  });
  if (text == sections->end()) return unavailable("no .text section");
  const auto pdata_dir = ReadPeDirectory(read, 3);
  if (!pdata_dir || pdata_dir->size > (64u << 20)) return unavailable("no exception directory (.pdata)");
  std::vector<uint8_t> pdata(pdata_dir->size);
  if (!read(pdata_dir->rva, pdata.data(), pdata.size())) return unavailable("cannot read .pdata");
  std::vector<ScanRegion> code;
  const uintptr_t t0 = text->rva, t1 = uintptr_t{text->rva} + text->virtual_size;
  for (const auto& r : game.regions) {
    const uintptr_t lo = std::max(r.rva, t0), hi = std::min(r.rva + r.bytes.size(), t1);
    if (lo < hi) code.push_back({r.bytes.subspan(lo - r.rva, hi - lo), lo});
  }
  const auto map = ParseNativeHandlers(pdata, code);
  log.Write("native map: " + std::to_string(map.size()) + " handlers from " + std::to_string(pdata.size() / 12) +
            " functions");

  // 2. The PLAYER_PED_ID handler and its lock call.
  const auto ped = map.find(kPlayerPedId);
  if (ped == map.end()) return unavailable("PLAYER_PED_ID is not in the native map");
  if (addrs.script_tick && *addrs.script_tick != ped->second) {
    return unavailable("the script_tick signature (image+" + Hex(*addrs.script_tick) +
                       ") and the native map (image+" + Hex(ped->second) + ") disagree");
  }
  const uintptr_t handler = base + ped->second;
  uint8_t head[0x30];
  if (!SafeRead(handler, head, sizeof head)) return unavailable("cannot read the PLAYER_PED_ID handler");
  const EntryInfo entry = ClassifyEntry(head, handler);
  if (entry.patched()) {
    log.Write("PLAYER_PED_ID entry " + Hex(handler) + " is already patched (" + std::string(EntryKindName(entry.kind)) +
              (entry.target ? " to " + Hex(*entry.target) : std::string()) +
              "): another mod hooks it (Worldsmith does), or an earlier core was kept loaded. "
              "Yoobe Menu leaves the entry alone and hooks the lock call at +0x1a, so both run");
  }
  if (FindUnique(std::span<const uint8_t>(head + 7, kLockCallOffset - 7 + 1), kHandlerBody) != 0u) {
    return unavailable("the PLAYER_PED_ID handler body is not as expected");
  }
  const uintptr_t site = handler + kLockCallOffset;
  const EntryInfo call = ClassifyEntry(std::span<const uint8_t>(head + kLockCallOffset, 5), site);
  if (addrs.native_lock_enter && call.target != base + *addrs.native_lock_enter) {
    log.Write("the lock call at " + Hex(site) + " already points at " + Hex(call.target.value_or(0)) +
              " instead of the lock enter (another mod, or a kept-loaded earlier core); chaining after it");
  }

  // 3. Natives callable, then the hook. The remover goes in first so a failure below is undone.
  std::unordered_map<uint64_t, NativeHandler> table;
  table.reserve(map.size());
  for (const auto& [hash, rva] : map) table.emplace(hash, reinterpret_cast<NativeHandler>(base + rva));
  SetNativeTable(std::move(table));
  g_bridge_log.emplace(log);
  SetNativeLogSink([log](std::string_view s) { log.Write(s); });
  g_proof_queued.store(false);
  {
    std::lock_guard lock(mutex);
    hooks.Add("script bridge", &RemoveScriptBridge);
  }
  gate::SetTick(&Tick);
  gate::SetOpen(true);
  std::string err;
  if (!g_hook.Install(site, reinterpret_cast<const void*>(&gate::Detour), &err, &gate::previous)) {
    gate::SetOpen(false);
    return unavailable("cannot patch the lock call: " + err);
  }
  log.Write("script bridge: hooked the PLAYER_PED_ID lock call at " + Hex(site) + " (image+" + Hex(site - base) +
            "), previous target " + Hex(g_hook.previous()));
  return true;
}

}  // namespace leonida
