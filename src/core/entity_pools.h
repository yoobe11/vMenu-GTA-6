// SPDX-License-Identifier: GPL-3.0-or-later
// from worldsmith by worldsmithh (game.rs, esp.rs, spawn.rs, shape.rs, scriptthread.rs)
// The game's entity pools, read only (docs/ws-phase1-plumbing-map.md section 2). The pool array holds one pool per
// entity type (2 vehicles, 3 peds, 4 objects); a pool header has the storage at +0, the u32 element size at +0x8,
// the u32 capacity at +0xc, the flags pointer at +0x28 and the u32 occupied mask at +0x30. Flags are u32, one per
// slot: a slot is live when (flag & occupied) == occupied; the generation is flag & 0x07fe0000.
//
// Every read is fault-safe (Source::Read) from any thread, and a slot is re-checked (occupied and in bounds) before
// it is handed out. Nothing here writes game memory: the two game functions it calls (ENTITY_TO_SCRIPT_HANDLE,
// ENTITY_FROM_ID) only write to Yoobe's own out-buffer. Pure logic: the game is behind Source (entity_pools_win.cpp
// is the real one; tests use a fake).
#pragma once
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <utility>

#include "addresses.h"
#include "natives.h"

namespace leonida {

struct GameImage;  // game.h

namespace pools {

enum class Kind : uint32_t { Vehicle = 2, Ped = 3, Object = 4 };
inline constexpr uint32_t kIdIndexMask = 0x1ffff;        // entity id bits 0-16
inline constexpr uint32_t kGenerationMask = 0x07fe0000;  // pool flag generation
inline constexpr uint32_t kMaxSlots = 0x20000;           // any walk reads at most this many flags
inline constexpr size_t kCacheMax = 64;                  // FromHandle cache entries before it is cleared

// An entity id (entity + 0x9c): the slot index in bits 0-16, the type (Kind) in bits 17-21.
constexpr uint32_t IndexOfId(uint32_t id) { return id & kIdIndexMask; }
constexpr uint32_t TypeOfId(uint32_t id) { return (id >> 17) & 0x1f; }

// Worldsmith mem.rs ptr_ok: a plausible user-space pointer, 4-byte aligned.
inline bool PtrOk(uint64_t p) { return p >= 0x10000 && (p >> 47) == 0 && (p & 3) == 0; }

// A pool header as read (PoolOf gives only headers that pass its checks).
struct Pool {
  uintptr_t storage;
  uint32_t elem;
  uint32_t capacity;
  uintptr_t flags;
  uint32_t occupied;
};

// Absolute addresses (game base + the data offset); 0 = missed.
struct Targets {
  uintptr_t entity_pools = 0, ped_pool = 0, entity_pool_records = 0;
};
// From the resolved signatures: each RIP-relative load decoded, plus base.
Targets TargetsFrom(const Addresses& a, std::span<const ScanRegion> regions, uintptr_t base);

// The game as the pools see it. mod_shop::Game derives from it.
class Source {
 public:
  virtual ~Source() = default;
  // Fault-safe read of n bytes; false if any of them cannot be read. Any thread.
  virtual bool Read(uintptr_t at, void* out, size_t n) = 0;
  // ENTITY_TO_SCRIPT_HANDLE; nullopt if it is not found or faulted.
  virtual std::optional<EntityHandle> HandleOf(uintptr_t entity) = 0;
  // ENTITY_FROM_ID; 0 = none.
  virtual uintptr_t FromId(uint32_t /*id*/) { return 0; }
};

class EntityPools {
 public:
  // Clears the cache. A null source or missing targets make every lookup give nothing.
  void Attach(std::shared_ptr<Source> src, Targets t);
  // The pool of a kind: [entity_pools + kind * 8]; for peds, [ped_pool] when that element is empty. nullopt unless
  // the header reads and holds plausible pointers, a non-zero element size, capacity and occupied mask.
  std::optional<Pool> PoolOf(Kind k);
  // `entity` is a slot of k's pool: at or above storage, on the element stride, below the capacity, occupied.
  bool IsLive(Kind k, uintptr_t entity);
  // Every occupied slot, in index order, until fn returns false. One read of min(capacity, kMaxSlots) flags.
  void ForEach(Kind k, const std::function<bool(uintptr_t entity)>& fn);
  // The entity's script handle (Source::HandleOf); nullopt for a null or implausible pointer.
  std::optional<EntityHandle> HandleOf(uintptr_t entity);
  // The live slot of k's pool whose handle is h; 0 = none. Cached by handle: a hit must still be live, have the same
  // generation and the same handle, or the pool is walked again.
  uintptr_t FromHandle(Kind k, EntityHandle h);
  // ENTITY_FROM_ID, accepted only if the pointer is live in the pool of TypeOfId(id); 0 otherwise.
  uintptr_t FromId(uint32_t id);

 private:
  struct State {
    std::shared_ptr<Source> src;
    Targets t;
    uint64_t epoch = 0;
  };
  State Snapshot();
  // The flag of a live slot (nullopt if `entity` is not one).
  static std::optional<uint32_t> LiveFlag(Source& s, const Pool& p, uintptr_t entity);
  static std::optional<Pool> PoolIn(Source& s, const Targets& t, Kind k);
  // fn(entity, flag) for every occupied slot; false stops.
  static void Walk(Source& s, const Pool& p, const std::function<bool(uintptr_t, uint32_t)>& fn);

  struct Cached {
    uintptr_t entity = 0;
    uint32_t generation = 0;
  };
  std::mutex mutex_;  // src_, t_, epoch_, cache_
  std::shared_ptr<Source> src_;
  Targets t_;
  uint64_t epoch_ = 0;  // bumped by Attach: a walk begun before it does not fill the new cache
  std::map<std::pair<uint64_t, uint64_t>, Cached> cache_;
};

// The process-wide pools (main.cpp attaches them; features read them).
EntityPools& ProcessPools();

// entity_pools_win.cpp (leonida-win). Each call is guarded: an access violation inside the game function gives
// nothing instead of crashing the game. fn 0: not found, nothing is called.
std::optional<EntityHandle> GuardedEntityHandle(uintptr_t fn, uintptr_t entity);  // (entity, out u64[2], 2)
uintptr_t GuardedEntityFromId(uintptr_t fn, uint32_t id);                          // (u32) -> entity
// ReadProcessMemory for reads, and the game's ENTITY_TO_SCRIPT_HANDLE and ENTITY_FROM_ID at their signatures.
std::shared_ptr<Source> ProcessPoolSource(const GameImage& game, const Addresses& a);

}  // namespace pools
}  // namespace leonida
