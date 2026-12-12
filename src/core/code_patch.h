// SPDX-License-Identifier: GPL-3.0-or-later
// Helpers for writing to code that other threads may be executing, shared by CallSiteHook and the pad gate.
#pragma once
#include <cstddef>
#include <cstdint>
#include <optional>

namespace leonida {

// `size` bytes (a multiple of 4 KiB) of committed PAGE_READWRITE memory within rel32 reach of `near_addr`,
// walking outward in 64 KiB steps (below first, as Worldsmith's alloc_near does, then above). 0 if none.
uintptr_t AllocNear(uintptr_t near_addr, size_t size = 0x1000);

// A rel32 at an instruction ending at `from_next` can reach `to`.
bool Reachable(uintptr_t from_next, uintptr_t to);

// One compare-and-swap on code under a temporary PAGE_EXECUTE_READWRITE protection, then the previous protection
// is restored and the instruction cache flushed. True only if the value was `expected` (and is now `desired`).
// CasCode64 needs an 8-aligned `at` (CasCode128, below, a 16-aligned one). CasCode32 takes any `at` whose 4 bytes stay inside one 64-byte cache line
// (a locked access across two lines is a split lock, which is not guaranteed atomic); it refuses any other.
bool CasCode64(uintptr_t at, uint64_t expected, uint64_t desired);
bool CasCode32(uintptr_t at, uint32_t expected, uint32_t desired);

// 16 bytes of code as two little-endian qwords: `lo` is the bytes at +0..7, `hi` those at +8..15.
struct alignas(16) Code128 {
  uint64_t lo = 0, hi = 0;
};

// CasCode64's 16-byte sibling, one InterlockedCompareExchange128 (`lock cmpxchg16b`). False unless `at` is
// 16-aligned; a 16-aligned block never crosses a cache line, so it is never a split lock.
bool CasCode128(uintptr_t at, Code128 expected, Code128 desired);

// An aligned block of code that one CAS covers: `size` is 8 (CasCode64) or 16 (CasCode128), `at` a multiple of it.
struct CodeBlock {
  uintptr_t at = 0;
  size_t size = 0;
};

// The smallest aligned block that holds the rel32 of the `E8 rel32` at `call_site` (call_site+1 .. +4): the
// 8-aligned qword if it fits there, else the 16-aligned block if it fits there, else nullopt.
constexpr std::optional<CodeBlock> Rel32Block(uintptr_t call_site) {
  const uintptr_t first = call_site + 1, end = call_site + 1 + 4;
  for (const size_t size : {size_t{8}, size_t{16}}) {
    const uintptr_t at = first & ~uintptr_t{size - 1};
    if (end <= at + size) return CodeBlock{at, size};
  }
  return std::nullopt;
}

// The `n` bytes at `at` cross a 64-byte cache line.
constexpr bool CrossesCacheLine(uintptr_t at, size_t n = 4) { return (at / 64) != ((at + n - 1) / 64); }

// Makes [at, at+n) PAGE_EXECUTE_READ and flushes the instruction cache over its first `flush` bytes.
bool SealCode(uintptr_t at, size_t n, size_t flush);

}  // namespace leonida
