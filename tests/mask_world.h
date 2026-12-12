// SPDX-License-Identifier: GPL-3.0-or-later
// The mask checks' fake game (mask_probe.h): the soft swap's fake world plus the appearance records and the kit
// tables, laid out as docs/character-mask-map.md section 1 describes them, at made-up addresses. The memory counts
// every compare-and-swap and every writability question: a read-only probe leaves both at 0.
#pragma once
#include <cstdint>
#include <map>
#include <memory>
#include <utility>
#include <vector>

#include "mask_probe.h"
#include "soft_swap_world.h"

namespace leonida::testing::mask_world {

using namespace leonida::features::mask_probe;
namespace sw = leonida::testing::soft_swap_world;
using World = sw::World;

// A FakeMemory that also counts the IsWritableData questions (only a writer asks them).
class CountingMemory : public sw::FakeMemory {
 public:
  int writable_questions = 0;
  bool IsWritableData(uintptr_t at, int width) override {
    ++writable_questions;
    return sw::FakeMemory::IsWritableData(at, width);
  }
  int reads = 0;
  std::optional<uint64_t> Read(uintptr_t at, int width) override {
    ++reads;
    return sw::FakeMemory::Read(at, width);
  }
};

struct ItemSpec {
  uint32_t slot = 0, kit = 0, variant = 0;
};

struct VariantSpec {
  uint32_t variant = 0;
  uint64_t assets[4] = {0, 0, 0, 0};
};

struct MaskWorld {
  static constexpr uintptr_t kStrideAt = 0x700000, kMapAt = 0x700008, kPoolAt = 0x700010, kKitAt = 0x700018;
  static constexpr uintptr_t kSlotMap = 0x710000, kPool = 0x720000, kRecords = 0x730000, kKitTables = 0x7c0000,
                             kDefs = 0x7d0000, kGroups = 0x7e0000, kHeap = 0x800000;
  static constexpr uint32_t kStride = 2, kRecStride = 0x400, kCap = 4;

  CountingMemory mem;
  sw::World w;
  MaskTargets m;
  uintptr_t heap = kHeap;
  uint32_t next_slot = 1;
  std::map<uint32_t, uint32_t> defs_used;  // type -> next def index

  // The soft swap world must use this memory: World owns a FakeMemory, so build into it.
  MaskWorld() {
    m.appearance_stride = kStrideAt;
    m.appearance_map = kMapAt;
    m.appearance_pool = kPoolAt;
    m.kit_table = kKitAt;
  }

  uintptr_t Alloc(size_t n) {
    const uintptr_t at = heap;
    heap += (n + 0xf) & ~size_t{0xf};
    for (size_t i = 0; i < n; ++i) mem.bytes[at + i] = 0;
    return at;
  }

  // Lays out the soft swap world, then the globals, the pool, the kit tables and 0x300 bytes of each model info.
  void Build() {
    w.Build(sw::kLuciaValue);  // the player is Lucia
    mem.bytes = w.mem.bytes;
    mem.Put32(World::kPed + 0x9c, Handle(1));  // the player ped's script handle
    for (uintptr_t a = kSlotMap; a < kSlotMap + 0x400; ++a) mem.bytes[a] = 0xff;  // every handle: no record
    for (const auto& [k, v] : w.entries) {
      for (uintptr_t o = 0; o < kInfoDumpBytes; ++o) mem.bytes[World::InfoAt(v) + o] = static_cast<uint8_t>(o);
    }
    for (const auto& [k, v] : w.entries) mem.Put64(World::InfoAt(v) + 0x60, k);  // infos overlap: keys last
    mem.Put32(World::InfoAt(sw::kLuciaValue) + 0x264, kKitTypeMarker);
    mem.Put32(kStrideAt, kStride);
    mem.Put64(kMapAt, kSlotMap);
    mem.Put64(kPoolAt, kPool);
    mem.Put64(kKitAt, kKitTables);
    mem.Put64(kPool + 0x70, kRecords);
    mem.Put64(kPool + 0x78, kRecStride);
    for (uint32_t t = 0; t < 2; ++t) {
      const uintptr_t tab = kKitTables + t * 0x30;
      mem.Put64(tab + 0x10, kDefs + t * 0x10000);
      mem.Put32(tab + 0x18, kCap);
      mem.Put64(tab + 0x20, kGroups + t * 0x1000);
      mem.Put64(tab + 0x28, 1);  // ready flag (a byte; the rest zero)
      for (uint32_t g = 0; g < kCap; ++g)
        for (int i = 0; i < 16; ++i) mem.bytes[kGroups + t * 0x1000 + g * 0xd0 + i] = 0x80;
    }
  }

  // Changes the kit of item `i` of the record `rec` (an appearance rebuild, as P2 sees it).
  void SetKit(uintptr_t rec, size_t i, uint32_t kit) {
    const uintptr_t chunk = mem.Get(rec + 0x168 + (i / 3) * 8, 8);
    mem.Put32(mem.Get(chunk + (i % 3) * 0x28 + 8, 8), kit);
  }

  // A handle the lookup accepts: type bits 3, index n.
  static uint32_t Handle(uint32_t n) { return 0x60000u | (n & 0x1ffff); }

  // An appearance record for `handle`, reachable through the slot map; returns its address.
  uintptr_t AddRecord(uint32_t handle, const std::vector<ItemSpec>& items,
                      const std::vector<std::pair<uint32_t, uint32_t>>& tags, uint32_t declared_count = 0xffffffffu) {
    const uint32_t slot = next_slot++;
    const uint32_t idx = (handle & 0x1ffff) * kStride + 7;
    mem.Put(kSlotMap + idx * 2, 2, slot);
    const uintptr_t rec = kRecords + slot * kRecStride;
    mem.Put32(rec + 0x160, declared_count == 0xffffffffu ? static_cast<uint32_t>(items.size()) : declared_count);
    for (size_t i = 0; i < items.size(); ++i) {
      const uintptr_t chunk_at = rec + 0x168 + (i / 3) * 8;
      if (i % 3 == 0) mem.Put64(chunk_at, Alloc(0x78));
      const uintptr_t chunk = mem.Get(chunk_at, 8);
      const uintptr_t item = chunk + (i % 3) * 0x28;
      const uintptr_t resolved = Alloc(0x60);
      mem.Put32(resolved + 0x54, items[i].slot);
      const uintptr_t kitrec = Alloc(8);
      mem.Put32(kitrec, items[i].kit);
      mem.Put32(kitrec + 4, items[i].variant);
      mem.Put64(item + 0, resolved);
      mem.Put64(item + 8, kitrec);
    }
    // Tags: groups of 0x90 (16 control bytes, then 16 entries of key u32 + value u32).
    const uint32_t groups = static_cast<uint32_t>((tags.size() + 15) / 16);
    mem.Put32(rec + 0x2d0, groups);
    if (groups) {
      const uintptr_t at = Alloc(groups * 0x90);
      mem.Put64(rec + 0x2d8, at);
      for (uint32_t g = 0; g < groups; ++g)
        for (int i = 0; i < 16; ++i) mem.bytes[at + g * 0x90 + i] = 0x80;
      for (size_t k = 0; k < tags.size(); ++k) {
        const uintptr_t grp = at + (k / 16) * 0x90;
        const int i = static_cast<int>(k % 16);
        mem.bytes[grp + i] = 0x01;
        mem.Put32(grp + 0x10 + i * 8, tags[k].first);
        mem.Put32(grp + 0x14 + i * 8, tags[k].second);
      }
    }
    return rec;
  }

  // A kit definition of `type` in the game-wide hash table.
  void AddKit(uint32_t type, uint32_t kit, uint32_t parent, uint32_t slot, const std::vector<VariantSpec>& variants) {
    const uintptr_t tab = kKitTables + type * 0x30;
    const uint32_t index = defs_used[type]++;
    const uintptr_t def = mem.Get(tab + 0x10, 8) + index * 0x58;
    mem.Put32(def + 4, parent);
    mem.Put32(def + 0xc, static_cast<uint32_t>(variants.size()));
    const uintptr_t vars = Alloc(variants.size() * 0xb8 + 8);
    mem.Put64(def + 0x10, vars);
    mem.Put32(def + 0x18, slot);
    mem.Put32(def + 0x1c, 0);
    mem.Put32(def + 0x24, 0x5151);
    for (size_t v = 0; v < variants.size(); ++v) {
      mem.Put32(vars + v * 0xb8, variants[v].variant);
      for (int a = 0; a < 4; ++a) mem.Put64(vars + v * 0xb8 + 8 + a * 8, variants[v].assets[a]);
    }
    // The hash table: group (kit >> 7) & (cap - 1), control byte kit & 0x7f, slot key + index.
    const uintptr_t groups = mem.Get(tab + 0x20, 8);
    for (uint32_t g = (kit >> 7) & (kCap - 1);; g = (g + 1) & (kCap - 1)) {
      const uintptr_t grp = groups + g * 0xd0;
      for (int i = 0; i < 16; ++i) {
        if (mem.bytes[grp + i] != 0x80) continue;
        mem.bytes[grp + i] = static_cast<uint8_t>(kit & 0x7f);
        mem.Put32(grp + 0x10 + i * 12, kit);
        mem.Put32(grp + 0x14 + i * 12, index);
        return;
      }
    }
  }
};

}  // namespace leonida::testing::mask_world
