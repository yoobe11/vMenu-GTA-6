// SPDX-License-Identifier: GPL-3.0-or-later
// The free mod shop, the Windows side (leonida-win): the real game behind mod_shop::Game. The game functions are
// Worldsmith's (worldsmith by worldsmithh, GPL-3.0-or-later; spawn.rs install_items, remove_def, rebuild_look;
// scriptthread.rs handle_of), called through the signatures' addresses; the scan is Worldsmith's model_data_ranges /
// scan_model_data (read only). Each call is guarded: an access violation inside the game function makes it report
// failure instead of crashing the game. The paint write is the soft swap's fault-safe compare-and-swap. Stock and Reset
// take a part off with the game's own native REMOVE_VEHICLE_CUSTOM_ITEM (docs/mod-shop-rims-map.md Q2), called like
// every feature native (invoke.h), and check it later through the script tasks' After (a later Pump, never a sleep).
#include "mod_shop_win.h"

#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <functional>
#include <unordered_set>
#include <utility>
#include <vector>

#include "game_window.h"
#include "hashes.h"
#include "invoke.h"
#include "script_task.h"
#include "soft_swap.h"

namespace leonida::features::mod_shop {

namespace {

using CompFn = uint64_t (*)(uint32_t);
using InstallFn = uint64_t (*)(uint64_t, uint64_t, uint32_t, uint32_t);
using RemoveFn = void (*)(uint64_t, uint32_t);
using RebuildFn = uint64_t (*)(uint64_t, uint64_t, uint32_t, uint64_t);

// The guards hold no C++ objects (SEH and unwinding do not mix).
int Filter(unsigned long code) {
  return code == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH;
}
bool GuardComp(CompFn f, uint32_t id, uint64_t* out) {
  __try {
    *out = f(id);
    return true;
  } __except (Filter(GetExceptionCode())) {
    return false;
  }
}
bool GuardInstall(InstallFn f, uint64_t comp, uint64_t def, uint32_t more) {
  __try {
    f(comp, def, more, 0);
    return true;
  } __except (Filter(GetExceptionCode())) {
    return false;
  }
}
bool GuardRemove(RemoveFn f, uint64_t comp, uint32_t slot) {
  __try {
    f(comp, slot);
    return true;
  } __except (Filter(GetExceptionCode())) {
    return false;
  }
}
bool GuardRebuild(RebuildFn f, uint64_t comp, uint64_t veh) {
  __try {
    f(comp + 0x10, veh, 0xb, comp + 0x60);  // Worldsmith rebuild_look
    return true;
  } __except (Filter(GetExceptionCode())) {
    return false;
  }
}

class Process final : public Game {
 public:
  Process(const GameImage& game, const Addresses& a) : cas_(soft_swap::ProcessMemory(game)) {
    auto at = [&](const std::optional<uintptr_t>& f) { return f ? game.base + *f : uintptr_t{0}; };
    comp_ = reinterpret_cast<CompFn>(at(a.item_component));
    install_ = reinterpret_cast<InstallFn>(at(a.item_install));
    remove_ = reinterpret_cast<RemoveFn>(at(a.item_remove_slot));
    rebuild_ = reinterpret_cast<RebuildFn>(at(a.look_rebuild));
    handle_ = at(a.entity_handle);
  }

  bool Read(uintptr_t at, void* out, size_t n) override {
    if (n == 0) return true;
    SIZE_T got = 0;
    return ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<LPCVOID>(at), out, n, &got) && got == n;
  }

  uintptr_t ItemComponent(uint32_t entity_id) override {
    uint64_t c = 0;
    return comp_ && GuardComp(comp_, entity_id, &c) ? uintptr_t(c) : 0;
  }
  bool Install(uintptr_t component, uintptr_t def, bool more) override {
    return install_ && GuardInstall(install_, component, def, more ? 1u : 0u);
  }
  bool RemoveSlot(uintptr_t component, uint32_t slot) override {
    return remove_ && GuardRemove(remove_, component, slot);
  }
  bool Rebuild(uintptr_t component, uintptr_t vehicle) override {
    return rebuild_ && GuardRebuild(rebuild_, component, vehicle);
  }
  // REMOVE_VEHICLE_CUSTOM_ITEM (car, item hash), no result: the same path as FIT_NITROUS (vehicle.cpp FitNitrous).
  // False when the invoker refused it (not in the native map, or off the script thread).
  bool RemoveItem(EntityHandle car, uint32_t item) override {
    NativeArgs args;
    args.Push(car);
    args.Push(item);
    uint64_t ret[leonida::detail::kRetSlots] = {};
    return CurrentInvoker()(hash::REMOVE_VEHICLE_CUSTOM_ITEM, args, ret);
  }
  void After(uint32_t ms, std::function<void()> fn) override { Tasks().After(ms, std::move(fn)); }
  std::optional<EntityHandle> HandleOf(uintptr_t entity) override {
    return pools::GuardedEntityHandle(handle_, entity);  // Worldsmith handle_of, guarded (entity_pools_win.cpp)
  }
  bool SwapListEntry(uintptr_t at, uintptr_t expected, uintptr_t desired) override {
    return cas_ && cas_->Cas(at, 8, expected, desired);
  }

  // Worldsmith model_data_ranges: the allocations holding the samples, as one span (their lowest start to their
  // highest end); then scan_model_data over the committed, readable regions of that span, 1 MiB at a time.
  void ScanAround(const std::vector<uintptr_t>& samples, const ChunkFn& f) override {
    std::unordered_set<uintptr_t> bases;
    MEMORY_BASIC_INFORMATION m;
    for (const uintptr_t s : samples)
      if (VirtualQuery(reinterpret_cast<LPCVOID>(s), &m, sizeof m)) bases.insert(reinterpret_cast<uintptr_t>(m.AllocationBase));
    uintptr_t lo = UINTPTR_MAX, hi = 0;
    for (const uintptr_t ab : bases) {
      if (ab == 0) continue;
      uintptr_t at = ab;
      while (VirtualQuery(reinterpret_cast<LPCVOID>(at), &m, sizeof m) &&
             reinterpret_cast<uintptr_t>(m.AllocationBase) == ab)
        at = reinterpret_cast<uintptr_t>(m.BaseAddress) + std::max<SIZE_T>(m.RegionSize, 0x1000);
      if (at > ab) {
        lo = std::min(lo, ab);
        hi = std::max(hi, at);
      }
    }
    if (hi == 0) {  // Worldsmith's fallback
      lo = 0x100000000;
      hi = 0x200000000;
    }
    std::vector<uint64_t> buf((1u << 20) / 8);
    for (uintptr_t at = lo; at < hi;) {
      if (!VirtualQuery(reinterpret_cast<LPCVOID>(at), &m, sizeof m)) break;
      const uintptr_t rb = reinterpret_cast<uintptr_t>(m.BaseAddress);
      const uintptr_t size = m.RegionSize;
      if (m.State == MEM_COMMIT && !(m.Protect & (PAGE_NOACCESS | PAGE_GUARD))) {
        for (uintptr_t off = 0; off < size;) {
          const size_t len = size_t(std::min<uintptr_t>(size - off, buf.size() * 8)) / 8 * 8;
          if (len == 0) break;
          SIZE_T got = 0;
          if (ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<LPCVOID>(rb + off), buf.data(), len, &got) &&
              got == len && !f(rb + off, buf.data(), len / 8))
            return;
          off += len;
        }
      }
      at = rb + std::max<uintptr_t>(size, 0x1000);
    }
  }

  std::string ThreadNote() override {
    const std::optional<uint32_t> window = GameWindowThread();  // the overlays skipped (game_window.h)
    const DWORD me = GetCurrentThreadId();
    char buf[320];
    if (!window) {
      std::snprintf(buf, sizeof buf,
                    "mod shop: game functions run on the script thread (tid %lu); the game window was not found, so "
                    "whether that is the main thread is unknown",
                    me);
    } else {
      const DWORD win = *window;
      if (win == me)
        std::snprintf(buf, sizeof buf,
                      "mod shop: the script thread (tid %lu) is the game window's thread: the game functions run in "
                      "Worldsmith's main-thread context",
                      me);
      else
        std::snprintf(buf, sizeof buf,
                      "mod shop: the script thread (tid %lu) is NOT the game window's thread (tid %lu): the game "
                      "functions run off the main thread (Worldsmith calls them on it); if a change misbehaves, a "
                      "main-thread hook is the fallback (a code patch: needs the user's OK)",
                      me, win);
    }
    return buf;
  }

 private:
  std::unique_ptr<soft_swap::GameMemory> cas_;
  CompFn comp_ = nullptr;
  InstallFn install_ = nullptr;
  RemoveFn remove_ = nullptr;
  RebuildFn rebuild_ = nullptr;
  uintptr_t handle_ = 0;
};

}  // namespace

std::shared_ptr<Game> ProcessGame(const GameImage& game, const Addresses& a) {
  return std::make_shared<Process>(game, a);
}

}  // namespace leonida::features::mod_shop
