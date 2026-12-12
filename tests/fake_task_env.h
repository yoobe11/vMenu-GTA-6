// SPDX-License-Identifier: GPL-3.0-or-later
// Task 8s: a fake game for the script-task port. Sparse memory laid out like the structures
// scriptspawn.rs walks (TLS block, script context, program type table, task slot table, task),
// a fake PIN / UNPIN and a fake "call" for the program() virtual.
#pragma once
#include <cstdint>
#include <cstring>
#include <map>
#include <vector>

#include "script_task.h"

namespace leonida::testing {

struct FakeTaskGame {
  static constexpr uint64_t kImageLo = 0x140000000, kImageHi = 0x14B06D000;
  static constexpr uint64_t kTls = 0x10000, kBlock = 0x20000, kCtx = 0x30000, kProgram = 0x40000;
  static constexpr uint64_t kTable = 0x50000, kModule0 = 0x60000, kModule1 = 0x61000, kRecords = 0x70000;
  static constexpr uint64_t kTaskCtx = 0x80000, kSlots = 0x90000, kTaskObj = 0xA0000, kTask = 0xB0000;
  static constexpr uint64_t kVtable = kImageLo + 0x100, kProgramFn = kImageLo + 0x500;
  static constexpr uint32_t kToken = 21;       // the record index that holds the owned type
  static constexpr uint32_t kHandle = 0x1230;  // what PIN writes into holder[0]

  std::map<uint64_t, uint8_t> mem;
  uint64_t owned_type = 0;  // the type hash in record kToken
  std::vector<uint64_t> pinned;    // tasks PIN was called with
  int unpins = 0;
  uint32_t pin_handle = kHandle;

  void Put(uint64_t at, const void* p, size_t n) {
    for (size_t i = 0; i < n; ++i) mem[at + i] = static_cast<const uint8_t*>(p)[i];
  }
  void P64(uint64_t at, uint64_t v) { Put(at, &v, 8); }
  void P32(uint64_t at, uint32_t v) { Put(at, &v, 4); }
  void P8(uint64_t at, uint8_t v) { Put(at, &v, 1); }
  bool Read(uint64_t at, void* dst, size_t n) const {
    for (size_t i = 0; i < n; ++i) {
      auto it = mem.find(at + i);
      if (it == mem.end()) return false;
      static_cast<uint8_t*>(dst)[i] = it->second;
    }
    return true;
  }

  explicit FakeTaskGame(uint64_t type) : owned_type(type) {
    using namespace features::task_layout;
    // TLS: slot 0 empty, slot 1 a block with no context, slot 2 the real block.
    P64(kTls, 0);
    P64(kTls + 8, 0x25000);
    P64(0x25000 + kBlockProgramCtx, 0);
    P64(kTls + 16, kBlock);
    for (int i = 3; i < kTlsSlots; ++i) P64(kTls + 8 * i, 0);
    P64(kBlock + kBlockProgramCtx, kCtx);
    P64(kCtx, kVtable);
    P64(kVtable + kCtxProgramFn, kProgramFn);
    // Program: two type ranges; the owned type sits in range 1 at index kToken.
    P32(kProgram + kProgramTypeCount, 2);
    P64(kProgram + kProgramTypeTable, kTable);
    P64(kTable, kModule0);
    P32(kTable + kTypeRangeFirst, 10);
    P32(kTable + kTypeRangeEnd, 12);
    P64(kModule0 + kModuleRecords, kRecords + 0x8000);
    for (uint32_t k = 0; k < 2; ++k) P64(kRecords + 0x8000 + k * kRecordSize + kRecordHash, 0x1111 + k);
    P64(kTable + kTypeRangeSize, kModule1);
    P32(kTable + kTypeRangeSize + kTypeRangeFirst, 20);
    P32(kTable + kTypeRangeSize + kTypeRangeEnd, 23);
    P64(kModule1 + kModuleRecords, kRecords);
    for (uint32_t k = 20; k < 23; ++k) P64(kRecords + (k - 20) * kRecordSize + kRecordHash, 0x2222 + k);
    SetOwned(type);
    // Task lookup: handle -> slot -> task object (top byte is a tag the mask strips).
    P64(kBlock + kBlockTaskCtx, kTaskCtx);
    P64(kTaskCtx + kTaskSlots, kSlots);
    P32(kTaskCtx + kTaskSlotStride, 8);
    P64(kSlots + uint64_t((kHandle >> 4) & 0xffffff) * 8, kTaskObj | (0xABull << 56));
    for (size_t i = 0; i < kTaskBytes; ++i) P8(kTaskObj + i, 0);
    P64(kTask, 0x5EED);  // the command's task: readable
  }
  void SetOwned(uint64_t type) {
    owned_type = type;
    P64(kRecords + (kToken - 20) * features::task_layout::kRecordSize + features::task_layout::kRecordHash, type);
  }
  void Finish(uint64_t error, EntityHandle result) {
    using namespace features::task_layout;
    P8(kTaskObj + kTaskStatus, kTaskDone);
    P64(kTaskObj + kTaskError, error);
    P64(kTaskObj + kTaskResult, result.lo);
    P64(kTaskObj + kTaskResult + 8, result.hi);
  }

  features::TaskEnv Env() {
    features::TaskEnv e;
    e.read = [this](uint64_t a, void* d, size_t n) { return Read(a, d, n); };
    e.tls = [] { return kTls; };
    e.call = [](uint64_t fn, uint64_t arg) -> uint64_t { return fn == kProgramFn && arg == kCtx ? kProgram : 0; };
    e.pin = [this](uint64_t* holder, uint64_t task) {
      pinned.push_back(task);
      holder[0] = pin_handle;
    };
    e.unpin = [this](uint64_t*) { ++unpins; };
    e.image_lo = kImageLo;
    e.image_hi = kImageHi;
    return e;
  }
};

}  // namespace leonida::testing
