// SPDX-License-Identifier: GPL-3.0-or-later
// from worldsmith by worldsmithh (game.rs, esp.rs, spawn.rs, shape.rs, scriptthread.rs)
// The shared entity pools (docs/ws-phase1-plumbing-map.md section 2) on a fake game memory: the pool header layout,
// the occupied walk, the handle cache and its re-checks, the ped pool fallback and garbage headers.
#include <gtest/gtest.h>

#include <algorithm>
#include <cstring>
#include <map>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include "entity_pools.h"

namespace {

using namespace leonida;
using namespace leonida::pools;

// A byte image (missing bytes read as zero), unreadable ranges, HandleOf = the u64 pair at entity + 0x100, FromId
// from a table. Counts every call.
class FakeSource final : public Source {
 public:
  std::map<uintptr_t, uint8_t> image;
  std::vector<std::pair<uintptr_t, uintptr_t>> unreadable;  // [lo, hi)
  std::map<uint32_t, uintptr_t> ids;
  std::vector<std::pair<uintptr_t, size_t>> reads;
  int handle_calls = 0, from_id_calls = 0;

  void W32(uintptr_t a, uint32_t v) {
    for (int i = 0; i < 4; ++i) image[a + i] = uint8_t(v >> (8 * i));
  }
  void W64(uintptr_t a, uint64_t v) {
    for (int i = 0; i < 8; ++i) image[a + i] = uint8_t(v >> (8 * i));
  }
  bool Read(uintptr_t at, void* out, size_t n) override {
    reads.push_back({at, n});
    for (const auto& [lo, hi] : unreadable)
      if (at < hi && at + n > lo) return false;
    auto* o = static_cast<uint8_t*>(out);
    std::memset(o, 0, n);
    for (auto it = image.lower_bound(at); it != image.end() && it->first < at + n; ++it) o[it->first - at] = it->second;
    return true;
  }
  std::optional<EntityHandle> HandleOf(uintptr_t entity) override {
    ++handle_calls;
    uint64_t h[2] = {};
    if (!Read(entity + 0x100, h, sizeof h)) return std::nullopt;
    return EntityHandle{h[0], h[1]};
  }
  uintptr_t FromId(uint32_t id) override {
    ++from_id_calls;
    const auto it = ids.find(id);
    return it == ids.end() ? 0 : it->second;
  }
  // Reads that start at `at` (a walk reads the flag array from its start).
  size_t ReadsAt(uintptr_t at) const {
    return size_t(std::count_if(reads.begin(), reads.end(), [&](const auto& r) { return r.first == at; }));
  }
};

constexpr uintptr_t kPools = 0x100000;
constexpr uint32_t kElem = 0x200;
constexpr uint32_t kOcc = 1;

// One pool of kind `k`: header at 0x200000 + k * 0x1000, storage at 0x1000000 * k, flags at 0x400000 + k * 0x10000.
struct PoolRig {
  uintptr_t header, storage, flags;
  uint32_t capacity;
};
PoolRig PlantPool(FakeSource& s, uint32_t k, uint32_t capacity, std::initializer_list<uint32_t> occupied,
                  bool in_array = true) {
  PoolRig p{0x200000 + k * 0x1000, uintptr_t{0x1000000} * k, 0x400000 + k * 0x10000, capacity};
  if (in_array) s.W64(kPools + k * 8, p.header);
  s.W64(p.header, p.storage);
  s.W32(p.header + 0x8, kElem);
  s.W32(p.header + 0xc, capacity);
  s.W32(p.header + 0x10, uint32_t(occupied.size()));  // live count (not read)
  s.W64(p.header + 0x28, p.flags);
  s.W32(p.header + 0x30, kOcc);
  for (const uint32_t i : occupied) s.W32(p.flags + 4 * i, 0x00020000 | kOcc);
  return p;
}
uintptr_t Slot(const PoolRig& p, uint32_t i) { return p.storage + uintptr_t{i} * kElem; }
void GiveHandle(FakeSource& s, uintptr_t entity, EntityHandle h) {
  s.W64(entity + 0x100, h.lo);
  s.W64(entity + 0x108, h.hi);
}

std::vector<uintptr_t> Visits(EntityPools& pools, Kind k) {
  std::vector<uintptr_t> out;
  pools.ForEach(k, [&](uintptr_t e) {
    out.push_back(e);
    return true;
  });
  return out;
}

}  // namespace

TEST(EntityPools, IdFieldsSplit) {
  static_assert(IndexOfId(0x00061234) == 0x1234);
  EXPECT_EQ(IndexOfId(0x00061234), 0x1234u);
  EXPECT_EQ(TypeOfId(0x00061234), 3u);
  EXPECT_EQ(TypeOfId(0x00041234), 2u);
}

TEST(EntityPools, VehiclePoolIsElement2) {
  auto s = std::make_shared<FakeSource>();
  const PoolRig p = PlantPool(*s, 2, 8, {2});
  EntityPools pools;
  pools.Attach(s, {.entity_pools = kPools});
  const auto pool = pools.PoolOf(Kind::Vehicle);
  ASSERT_TRUE(pool.has_value());
  EXPECT_EQ(pool->storage, p.storage);
  EXPECT_EQ(pool->elem, kElem);
  EXPECT_EQ(pool->capacity, 8u);
  EXPECT_EQ(pool->flags, p.flags);
  EXPECT_EQ(pool->occupied, kOcc);
  EXPECT_FALSE(pools.PoolOf(Kind::Object).has_value());  // nothing planted at element 4
}

TEST(EntityPools, IsLiveNeedsOccupiedStrideAndCapacity) {
  auto s = std::make_shared<FakeSource>();
  const PoolRig p = PlantPool(*s, 2, 8, {2, 9});  // slot 9 is past the capacity
  s->W32(p.flags + 4 * 3, 0x00020000);            // slot 3: a generation, no occupied bit
  EntityPools pools;
  pools.Attach(s, {.entity_pools = kPools});
  EXPECT_TRUE(pools.IsLive(Kind::Vehicle, Slot(p, 2)));
  EXPECT_FALSE(pools.IsLive(Kind::Vehicle, Slot(p, 2) + 8));     // not a multiple of the element size
  EXPECT_FALSE(pools.IsLive(Kind::Vehicle, Slot(p, 9)));         // index >= capacity
  EXPECT_FALSE(pools.IsLive(Kind::Vehicle, Slot(p, 3)));         // flag lacks the mask bit
  EXPECT_FALSE(pools.IsLive(Kind::Vehicle, p.storage - kElem));  // below storage
  EXPECT_FALSE(pools.IsLive(Kind::Ped, Slot(p, 2)));             // another kind's pool (none here)
}

TEST(EntityPools, ForEachVisitsOccupiedSlotsInOrderAndStops) {
  auto s = std::make_shared<FakeSource>();
  const PoolRig p = PlantPool(*s, 2, 8, {7, 1, 4});
  EntityPools pools;
  pools.Attach(s, {.entity_pools = kPools});
  EXPECT_EQ(Visits(pools, Kind::Vehicle), (std::vector<uintptr_t>{Slot(p, 1), Slot(p, 4), Slot(p, 7)}));
  int calls = 0;
  pools.ForEach(Kind::Vehicle, [&](uintptr_t) { return ++calls < 2; });
  EXPECT_EQ(calls, 2);
}

TEST(EntityPools, PedPoolFallsBackToPedPoolGlobal) {
  auto s = std::make_shared<FakeSource>();
  const PoolRig p = PlantPool(*s, 3, 8, {5}, /*in_array=*/false);  // [pools + 3*8] stays 0
  constexpr uintptr_t kPedGlobal = 0x180000;
  s->W64(kPedGlobal, p.header);
  EntityPools pools;
  pools.Attach(s, {.entity_pools = kPools, .ped_pool = kPedGlobal});
  const auto pool = pools.PoolOf(Kind::Ped);
  ASSERT_TRUE(pool.has_value());
  EXPECT_EQ(pool->storage, p.storage);
  EXPECT_EQ(Visits(pools, Kind::Ped), std::vector<uintptr_t>{Slot(p, 5)});
  EXPECT_FALSE(pools.PoolOf(Kind::Vehicle).has_value());  // no fallback for other kinds

  EntityPools none;
  none.Attach(s, {.entity_pools = kPools, .ped_pool = 0});
  EXPECT_FALSE(none.PoolOf(Kind::Ped).has_value());
}

TEST(EntityPools, FromHandleCachesAndRechecks) {
  auto s = std::make_shared<FakeSource>();
  const PoolRig p = PlantPool(*s, 2, 8, {1, 2, 6});
  const EntityHandle h{0x1234, 0x5678};
  for (const uint32_t i : {1u, 2u, 6u}) GiveHandle(*s, Slot(p, i), {0x100 + i, 0});
  GiveHandle(*s, Slot(p, 2), h);
  EntityPools pools;
  pools.Attach(s, {.entity_pools = kPools});

  EXPECT_EQ(pools.FromHandle(Kind::Vehicle, h), Slot(p, 2));
  EXPECT_EQ(s->ReadsAt(p.flags), 1u);  // the walk read the flag array once
  EXPECT_EQ(pools.FromHandle(Kind::Vehicle, h), Slot(p, 2));
  EXPECT_EQ(s->ReadsAt(p.flags), 1u);  // the cache hit made no walk

  s->W32(p.flags + 4 * 2, 0);  // the slot is freed
  EXPECT_EQ(pools.FromHandle(Kind::Vehicle, h), 0u);
  EXPECT_EQ(pools.FromHandle(Kind::Vehicle, EntityHandle{0x9999, 0}), 0u);  // no such handle
}

TEST(EntityPools, FromHandleDropsACachedSlotWhoseGenerationChanged) {
  auto s = std::make_shared<FakeSource>();
  const PoolRig p = PlantPool(*s, 2, 8, {3});
  const EntityHandle h{0xabc, 1};
  GiveHandle(*s, Slot(p, 3), h);
  s->W32(p.flags + 4 * 3, 0x00020001);
  EntityPools pools;
  pools.Attach(s, {.entity_pools = kPools});
  EXPECT_EQ(pools.FromHandle(Kind::Vehicle, h), Slot(p, 3));
  EXPECT_EQ(s->ReadsAt(p.flags), 1u);

  s->W32(p.flags + 4 * 3, 0x00040001);  // the slot was reused: same occupied bit and handle, new generation
  EXPECT_EQ(pools.FromHandle(Kind::Vehicle, h), Slot(p, 3));
  EXPECT_EQ(s->ReadsAt(p.flags), 2u);  // the cache missed: the walk ran again
  EXPECT_EQ(pools.FromHandle(Kind::Vehicle, h), Slot(p, 3));
  EXPECT_EQ(s->ReadsAt(p.flags), 2u);  // and cached the new generation
}

TEST(EntityPools, FromHandleCacheIsClearedPastItsLimit) {
  auto s = std::make_shared<FakeSource>();
  const uint32_t n = uint32_t(kCacheMax) + 3;
  std::vector<uint32_t> all;
  for (uint32_t i = 0; i < n; ++i) all.push_back(i);
  PoolRig p{0x200000 + 2 * 0x1000, 0x2000000, 0x420000, n};
  s->W64(kPools + 2 * 8, p.header);
  s->W64(p.header, p.storage);
  s->W32(p.header + 0x8, kElem);
  s->W32(p.header + 0xc, n);
  s->W64(p.header + 0x28, p.flags);
  s->W32(p.header + 0x30, kOcc);
  for (const uint32_t i : all) {
    s->W32(p.flags + 4 * i, kOcc);
    GiveHandle(*s, Slot(p, i), {0x1000 + i, 0});
  }
  EntityPools pools;
  pools.Attach(s, {.entity_pools = kPools});
  for (const uint32_t i : all) EXPECT_EQ(pools.FromHandle(Kind::Vehicle, {0x1000 + i, 0}), Slot(p, i));
  // The first handles were dropped when the cache passed kCacheMax: looking one up walks again.
  const size_t walks = s->ReadsAt(p.flags);
  EXPECT_EQ(pools.FromHandle(Kind::Vehicle, {0x1000, 0}), Slot(p, 0));
  EXPECT_EQ(s->ReadsAt(p.flags), walks + 1);
}

TEST(EntityPools, FromIdChecksTheIdsPool) {
  auto s = std::make_shared<FakeSource>();
  const PoolRig veh = PlantPool(*s, 2, 8, {1});
  const PoolRig ped = PlantPool(*s, 3, 8, {2});
  const uint32_t veh_id = (2u << 17) | 1, ped_id = (3u << 17) | 2, wrong = (3u << 17) | 7, odd = (5u << 17) | 1;
  s->ids[veh_id] = Slot(veh, 1);
  s->ids[ped_id] = Slot(ped, 2);
  s->ids[wrong] = Slot(veh, 1);  // a ped id whose pointer is a vehicle: not in the ped pool
  s->ids[odd] = Slot(veh, 1);
  EntityPools pools;
  pools.Attach(s, {.entity_pools = kPools});
  EXPECT_EQ(pools.FromId(veh_id), Slot(veh, 1));
  EXPECT_EQ(pools.FromId(ped_id), Slot(ped, 2));
  EXPECT_EQ(pools.FromId(wrong), 0u);
  EXPECT_EQ(pools.FromId(odd), 0u);                // type 5 is not a pool kind
  EXPECT_EQ(pools.FromId((2u << 17) | 6), 0u);     // the source has nothing for it
}

TEST(EntityPools, GarbageHeaderGivesNothingAndWalkIsBounded) {
  {  // storage 0
    auto s = std::make_shared<FakeSource>();
    const PoolRig p = PlantPool(*s, 2, 8, {1});
    s->W64(p.header, 0);
    EntityPools pools;
    pools.Attach(s, {.entity_pools = kPools});
    EXPECT_TRUE(Visits(pools, Kind::Vehicle).empty());
  }
  {  // element size 0
    auto s = std::make_shared<FakeSource>();
    const PoolRig p = PlantPool(*s, 2, 8, {0, 1});
    s->W32(p.header + 0x8, 0);
    EntityPools pools;
    pools.Attach(s, {.entity_pools = kPools});
    EXPECT_FALSE(pools.IsLive(Kind::Vehicle, p.storage));
    EXPECT_FALSE(pools.IsLive(Kind::Vehicle, Slot(p, 1)));
  }
  {  // capacity 0xFFFFFFFF: one flags read of at most kMaxSlots flags
    auto s = std::make_shared<FakeSource>();
    const PoolRig p = PlantPool(*s, 2, 0xFFFFFFFFu, {1});
    EntityPools pools;
    pools.Attach(s, {.entity_pools = kPools});
    EXPECT_NO_THROW(Visits(pools, Kind::Vehicle));
    ASSERT_EQ(s->ReadsAt(p.flags), 1u);
    for (const auto& [at, n] : s->reads)
      if (at == p.flags) EXPECT_LE(n, size_t{kMaxSlots} * 4);
  }
  {  // unreadable flags
    auto s = std::make_shared<FakeSource>();
    const PoolRig p = PlantPool(*s, 2, 8, {1, 2});
    s->unreadable.push_back({p.flags, p.flags + 0x1000});
    EntityPools pools;
    pools.Attach(s, {.entity_pools = kPools});
    EXPECT_NO_THROW(EXPECT_TRUE(Visits(pools, Kind::Vehicle).empty()));
    EXPECT_FALSE(pools.IsLive(Kind::Vehicle, Slot(p, 1)));
    EXPECT_EQ(pools.FromHandle(Kind::Vehicle, {1, 0}), 0u);
  }
}

TEST(EntityPools, MissingTargetsGiveNothing) {
  auto s = std::make_shared<FakeSource>();
  const PoolRig p = PlantPool(*s, 2, 8, {1});
  GiveHandle(*s, Slot(p, 1), {7, 0});
  s->ids[(2u << 17) | 1] = Slot(p, 1);
  EntityPools pools;
  pools.Attach(s, Targets{});
  for (const Kind k : {Kind::Vehicle, Kind::Ped, Kind::Object}) EXPECT_FALSE(pools.PoolOf(k).has_value());
  EXPECT_EQ(pools.FromHandle(Kind::Vehicle, {7, 0}), 0u);
  EXPECT_EQ(pools.FromId((2u << 17) | 1), 0u);

  EntityPools detached;  // never attached: no source at all
  EXPECT_FALSE(detached.PoolOf(Kind::Vehicle).has_value());
  EXPECT_FALSE(detached.HandleOf(Slot(p, 1)).has_value());
  EXPECT_EQ(detached.FromId((2u << 17) | 1), 0u);
}
