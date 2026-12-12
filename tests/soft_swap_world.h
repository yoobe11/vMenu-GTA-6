// SPDX-License-Identifier: GPL-3.0-or-later
// The soft swap's fake game (Task 3, shared with Task 4's page tests): a byte-addressed fake memory and the model map,
// the model-info table and the player's ped laid out exactly as docs/soft-swap-map.md describes the Xbox build ("On
// Xbox 1.0.2.1"), at made-up addresses.
#pragma once
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <utility>
#include <vector>

#include "soft_swap.h"

namespace leonida::testing::soft_swap_world {

using namespace leonida::features::soft_swap;

// A byte-addressed fake: reads need every byte present; `read_only` fields are not writable data; every CAS call is
// recorded, and the `fail_cas_at`-th call (0-based) fails.
class FakeMemory : public GameMemory {
 public:
  std::map<uintptr_t, uint8_t> bytes;
  std::set<uintptr_t> read_only;
  std::vector<std::pair<uintptr_t, uint64_t>> cas_done;  // (at, desired) of each CAS that wrote
  int fail_cas_at = -1;
  int cas_calls = 0;

  void Put(uintptr_t at, int width, uint64_t v) {
    for (int i = 0; i < width; ++i) bytes[at + i] = static_cast<uint8_t>(v >> (8 * i));
  }
  void Put32(uintptr_t at, uint32_t v) { Put(at, 4, v); }
  void Put64(uintptr_t at, uint64_t v) { Put(at, 8, v); }
  uint64_t Get(uintptr_t at, int width) const {
    uint64_t v = 0;
    for (int i = 0; i < width; ++i) v |= uint64_t(bytes.at(at + i)) << (8 * i);
    return v;
  }

  std::optional<uint64_t> Read(uintptr_t at, int width) override {
    if (width != 4 && width != 8) return std::nullopt;
    for (int i = 0; i < width; ++i)
      if (!bytes.count(at + i)) return std::nullopt;
    return Get(at, width);
  }
  bool IsWritableData(uintptr_t at, int width) override {
    return !read_only.count(at) && Read(at, width).has_value();
  }
  bool Cas(uintptr_t at, int width, uint64_t expected, uint64_t desired) override {
    if (cas_calls++ == fail_cas_at) return false;
    if (at % width != 0 || !IsWritableData(at, width) || Get(at, width) != expected) return false;
    Put(at, width, desired);
    cas_done.emplace_back(at, desired);
    return true;
  }
};

constexpr uint64_t kLuciaKey = 0x6B13B6B43F959856ull;
constexpr uint64_t kJasonKey = 0xFBF1DAE41545B75Dull;
constexpr uint64_t kBodyKey = 0x1234567890ABCDEFull;
constexpr uint64_t kOtherKey = 0x0BADC0DE0BADC0DEull;
// Map values: the low 22 bits are the model index; the upper bits are kept as they are.
constexpr uint32_t kLuciaValue = 0x00400003;
constexpr uint32_t kJasonValue = 0x00000004;
constexpr uint32_t kBodyValue = 0x00C00005;
constexpr uint32_t kOtherValue = 0x00000006;

// The game's data, laid out as the map says: buckets of 0x58 bytes (+0x0c count, +0x10 keys, +0x20 values, +0x2c
// second-list count, +0x30 second list), the info table (bitset, table, stride) and the player's ped (+0x20 info).
struct World {
  static constexpr uintptr_t kMap = 0x100000;
  static constexpr uintptr_t kTablePtr = 0x200000, kBitsPtr = 0x200008, kStride = 0x200010, kLocalPlayer = 0x200020;
  static constexpr uintptr_t kTable = 0x300000, kBits = 0x340000, kHeap = 0x400000, kInfos = 0x500000;
  static constexpr uintptr_t kPed = 0x600000;
  static constexpr uint32_t kCount = 7;

  FakeMemory mem;
  SwapTargets t;
  std::map<uint64_t, uint32_t> entries{
      {kLuciaKey, kLuciaValue}, {kJasonKey, kJasonValue}, {kBodyKey, kBodyValue}, {kOtherKey, kOtherValue}};
  std::map<uint32_t, std::vector<uint32_t>> pending;  // bucket -> second list
  std::map<uint64_t, uintptr_t> slot_of;
  uint32_t count = kCount;

  static uintptr_t InfoAt(uint32_t value) { return kInfos + (value & 0x3fffff) * 0x100; }
  static uint32_t BucketOf(uint64_t key) { return static_cast<uint32_t>(key % kCount); }
  static uintptr_t BucketAt(uint64_t key) { return kMap + 0x58 * BucketOf(key); }

  World() {
    t.model_map = kMap;
    t.model_map_count = kMap + 4;
    t.model_info_table = kTablePtr;
    t.model_info_bits = kBitsPtr;
    t.model_info_stride = kStride;
    t.local_player = kLocalPlayer;
  }

  // Lays everything out; `body` is the value the player's body was made from.
  void Build(uint32_t body = kBodyValue) {
    mem.Put32(kMap, count);
    mem.Put32(kMap + 4, count);
    uintptr_t heap = kHeap;
    for (uint32_t b = 0; b < kCount; ++b) {
      const uintptr_t at = kMap + 0x58 * b;
      std::vector<std::pair<uint64_t, uint32_t>> in;
      for (const auto& [k, v] : entries)
        if (BucketOf(k) == b) in.emplace_back(k, v);
      const uintptr_t keys = heap, vals = heap + 0x100, list = heap + 0x200;
      heap += 0x1000;
      mem.Put32(at + 0x0c, static_cast<uint32_t>(in.size()));
      mem.Put64(at + 0x10, keys);
      mem.Put64(at + 0x20, vals);
      for (size_t k = 0; k < in.size(); ++k) {
        mem.Put64(keys + 8 * k, in[k].first);
        mem.Put32(vals + 4 * k, in[k].second);
        slot_of[in[k].first] = vals + 4 * k;
      }
      const auto& p = pending[b];
      mem.Put32(at + 0x2c, static_cast<uint32_t>(p.size()));
      mem.Put64(at + 0x30, list);
      for (size_t k = 0; k < p.size(); ++k) mem.Put32(list + 4 * k, p[k]);
    }
    mem.Put64(kTablePtr, kTable);
    mem.Put64(kBitsPtr, kBits);
    mem.Put32(kStride, 8);
    for (uint32_t i = 0; i < 64; ++i) mem.Put64(kTable + 8 * i, 0);
    mem.Put64(kBits, 0);
    for (const auto& [k, v] : entries) {
      const uint32_t idx = v & 0x3fffff;
      mem.bytes[kBits + idx / 8] |= static_cast<uint8_t>(1u << (idx % 8));
      mem.Put64(kTable + 8 * idx, InfoAt(v));
      mem.Put64(InfoAt(v) + 0x60, k);
    }
    mem.Put64(kLocalPlayer, kPed);
    mem.Put64(kPed + 0x20, InfoAt(body));
  }

  uint32_t Slot(uint64_t key) const { return static_cast<uint32_t>(mem.Get(slot_of.at(key), 4)); }
  uint64_t KeyOf(uint32_t value) const { return mem.Get(InfoAt(value) + 0x60, 8); }
};

// A shared_ptr to a fake that the test owns (SoftSwap::Attach keeps the memory it is given).
inline std::shared_ptr<GameMemory> Borrow(FakeMemory& m) { return std::shared_ptr<GameMemory>(&m, [](GameMemory*) {}); }

}  // namespace leonida::testing::soft_swap_world
