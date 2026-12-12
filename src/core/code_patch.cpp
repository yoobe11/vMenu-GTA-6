// SPDX-License-Identifier: GPL-3.0-or-later
#include "code_patch.h"

#define NOMINMAX
#include <windows.h>

namespace leonida {

uintptr_t AllocNear(uintptr_t near_addr, size_t size) {
  constexpr uintptr_t kStep = 0x10000;
  constexpr uintptr_t kReach = 0x7FF00000;  // keep a margin inside +-2 GiB
  const uintptr_t start = near_addr & ~(kStep - 1);
  for (uintptr_t d = kStep; d < kReach; d += kStep) {
    for (int dir = 0; dir < 2; ++dir) {
      if (dir == 0 && start < d) continue;
      const uintptr_t at = dir == 0 ? start - d : start + d;
      void* p = VirtualAlloc(reinterpret_cast<void*>(at), size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
      if (p) return reinterpret_cast<uintptr_t>(p);
    }
  }
  return 0;
}

bool Reachable(uintptr_t from_next, uintptr_t to) {
  const int64_t d = static_cast<int64_t>(to) - static_cast<int64_t>(from_next);
  return d >= INT32_MIN && d <= INT32_MAX;
}

bool CasCode64(uintptr_t at, uint64_t expected, uint64_t desired) {
  DWORD old = 0;
  if (!VirtualProtect(reinterpret_cast<void*>(at), 8, PAGE_EXECUTE_READWRITE, &old)) return false;
  const LONG64 seen = InterlockedCompareExchange64(reinterpret_cast<volatile LONG64*>(at), static_cast<LONG64>(desired),
                                                   static_cast<LONG64>(expected));
  DWORD ignored = 0;
  VirtualProtect(reinterpret_cast<void*>(at), 8, old, &ignored);
  FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void*>(at), 8);
  return static_cast<uint64_t>(seen) == expected;
}

bool CasCode32(uintptr_t at, uint32_t expected, uint32_t desired) {
  if (CrossesCacheLine(at, 4)) return false;
  DWORD old = 0;
  if (!VirtualProtect(reinterpret_cast<void*>(at), 4, PAGE_EXECUTE_READWRITE, &old)) return false;
  // `lock cmpxchg` on a dword that need not be 4-aligned: atomic as long as it stays inside one cache line.
  const LONG seen = InterlockedCompareExchange(reinterpret_cast<volatile LONG*>(at), static_cast<LONG>(desired),
                                               static_cast<LONG>(expected));
  DWORD ignored = 0;
  VirtualProtect(reinterpret_cast<void*>(at), 4, old, &ignored);
  FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void*>(at), 4);
  return static_cast<uint32_t>(seen) == expected;
}

bool CasCode128(uintptr_t at, Code128 expected, Code128 desired) {
  if (at % 16 != 0) return false;  // cmpxchg16b faults on a misaligned operand
  DWORD old = 0;
  if (!VirtualProtect(reinterpret_cast<void*>(at), 16, PAGE_EXECUTE_READWRITE, &old)) return false;
  // The intrinsic writes the value it saw back into the comparand (lo, hi), as the 64-bit CAS returns it.
  alignas(16) LONG64 comparand[2] = {static_cast<LONG64>(expected.lo), static_cast<LONG64>(expected.hi)};
  InterlockedCompareExchange128(reinterpret_cast<volatile LONG64*>(at), static_cast<LONG64>(desired.hi),
                                static_cast<LONG64>(desired.lo), comparand);
  DWORD ignored = 0;
  VirtualProtect(reinterpret_cast<void*>(at), 16, old, &ignored);
  FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void*>(at), 16);
  return static_cast<uint64_t>(comparand[0]) == expected.lo && static_cast<uint64_t>(comparand[1]) == expected.hi;
}

bool SealCode(uintptr_t at, size_t n, size_t flush) {
  DWORD old = 0;
  const bool ok = VirtualProtect(reinterpret_cast<void*>(at), n, PAGE_EXECUTE_READ, &old) != 0;
  FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void*>(at), flush);
  return ok;
}

}  // namespace leonida
