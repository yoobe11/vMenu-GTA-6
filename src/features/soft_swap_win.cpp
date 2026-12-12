// SPDX-License-Identifier: GPL-3.0-or-later
// Soft swap, the Windows side (leonida-win): the real, fault-safe game memory and the CoreStop adapter that undoes
// the process-wide swap into the loader log. The engine itself (soft_swap.cpp) is pure logic in leonida-logic.
#include "soft_swap.h"

#define NOMINMAX
#include <windows.h>

namespace leonida::features::soft_swap {

namespace {

// The real memory. Executable sections: [start, end) absolute.
class Process final : public GameMemory {
 public:
  explicit Process(const GameImage& game) {
    for (const auto& r : game.regions) exec_.emplace_back(game.base + r.rva, game.base + r.rva + r.bytes.size());
  }

  std::optional<uint64_t> Read(uintptr_t at, int width) override {
    if (width != 4 && width != 8) return std::nullopt;
    uint64_t v = 0;
    SIZE_T got = 0;
    if (!ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<LPCVOID>(at), &v, static_cast<SIZE_T>(width),
                           &got) ||
        got != static_cast<SIZE_T>(width))
      return std::nullopt;
    return v;
  }

  bool IsWritableData(uintptr_t at, int width) override {
    if ((width != 4 && width != 8) || at == 0) return false;
    const uintptr_t end = at + static_cast<uintptr_t>(width);
    if (end < at) return false;
    for (const auto& [s, e] : exec_)
      if (at < e && s < end) return false;
    MEMORY_BASIC_INFORMATION mbi;
    if (!VirtualQuery(reinterpret_cast<LPCVOID>(at), &mbi, sizeof mbi)) return false;
    if (mbi.State != MEM_COMMIT || (mbi.Protect & (PAGE_GUARD | PAGE_NOACCESS))) return false;
    const DWORD prot = mbi.Protect & 0xff;
    if (prot != PAGE_READWRITE && prot != PAGE_WRITECOPY) return false;
    return end <= reinterpret_cast<uintptr_t>(mbi.BaseAddress) + mbi.RegionSize;
  }

  bool Cas(uintptr_t at, int width, uint64_t expected, uint64_t desired) override {
    if ((width != 4 && width != 8) || at % static_cast<uintptr_t>(width) != 0) return false;
    if (width == 4 && (expected >> 32 != 0 || desired >> 32 != 0)) return false;
    if (!IsWritableData(at, width)) return false;
    return GuardedCas(at, width, expected, desired);
  }

 private:
  // The page was checked just before; the fault guard only covers it being freed in between. No C++ objects here
  // (SEH and unwinding do not mix).
  static bool GuardedCas(uintptr_t at, int width, uint64_t expected, uint64_t desired) {
    __try {
      if (width == 4) {
        const LONG prev = InterlockedCompareExchange(reinterpret_cast<volatile LONG*>(at), static_cast<LONG>(desired),
                                                     static_cast<LONG>(expected));
        return static_cast<uint32_t>(prev) == static_cast<uint32_t>(expected);
      }
      const LONG64 prev = InterlockedCompareExchange64(reinterpret_cast<volatile LONG64*>(at),
                                                       static_cast<LONG64>(desired), static_cast<LONG64>(expected));
      return static_cast<uint64_t>(prev) == expected;
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER
                                                                   : EXCEPTION_CONTINUE_SEARCH) {
      return false;
    }
  }

  std::vector<std::pair<uintptr_t, uintptr_t>> exec_;
};

}  // namespace

std::unique_ptr<GameMemory> ProcessMemory(const GameImage& game) { return std::make_unique<Process>(game); }

void UndoSoftSwapOnStop(const LogFile& log) noexcept {
  try {
    ProcessSwap().Shutdown([&log](std::string_view text) { log.Write(text); });
  } catch (...) {
    // Building the log sink cannot throw in practice; nothing else to do here.
  }
}

}  // namespace leonida::features::soft_swap
