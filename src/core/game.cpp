// SPDX-License-Identifier: GPL-3.0-or-later
#include "game.h"

#define NOMINMAX
#include <windows.h>
#include <psapi.h>

#include <algorithm>

#include "pe.h"
#include "version.h"

namespace leonida {

namespace {

// Fault-safe: ReadProcessMemory on ourselves fails with a return value instead of an exception.
bool SafeRead(uintptr_t addr, void* dst, size_t n) {
  SIZE_T got = 0;
  return ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<LPCVOID>(addr), dst, n, &got) && got == n;
}

std::wstring ModuleName(HMODULE m) {
  wchar_t buf[MAX_PATH];
  const DWORD n = GetModuleBaseNameW(GetCurrentProcess(), m, buf, MAX_PATH);
  return std::wstring(buf, n);
}

// Pages we may read: committed, and a protection that includes read (execute-only is excluded).
bool Readable(const MEMORY_BASIC_INFORMATION& mbi) {
  constexpr DWORD kReadMask = PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READ |
                              PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
  return mbi.State == MEM_COMMIT && (mbi.Protect & kReadMask) && !(mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD));
}

// Adds [base+rva, base+rva+len) to `out` as in-place regions, split at unreadable pages (VirtualQuery),
// so scanning can never touch an unmapped or guarded page.
void AddReadable(uintptr_t base, uint32_t rva, uint32_t len, std::vector<ScanRegion>& out) {
  uintptr_t addr = base + rva;
  const uintptr_t end = addr + len;
  while (addr < end) {
    MEMORY_BASIC_INFORMATION mbi;
    if (!VirtualQuery(reinterpret_cast<LPCVOID>(addr), &mbi, sizeof mbi)) break;
    const uintptr_t region_end = reinterpret_cast<uintptr_t>(mbi.BaseAddress) + mbi.RegionSize;
    const uintptr_t stop = std::min(region_end, end);
    if (stop <= addr) break;
    if (Readable(mbi)) {
      out.push_back({{reinterpret_cast<const uint8_t*>(addr), stop - addr}, addr - base});
    }
    addr = stop;
  }
}

struct ScanResult {
  std::optional<GameImage> game;
  // A darner-image module whose headers read fine (so it is populated) but is no known build, or
  // that is the game: only this ends the wait early. An unreadable one may just not be filled in yet.
  bool darner_image_settled = false;
};

ScanResult Scan(const LogFile& log) {
  ScanResult res;
  HMODULE mods[2048];
  DWORD needed = 0;
  if (!EnumProcessModules(GetCurrentProcess(), mods, sizeof mods, &needed)) return res;
  const size_t count = std::min<size_t>(needed / sizeof(HMODULE), 2048);
  for (size_t i = 0; i < count; ++i) {
    const uintptr_t base = reinterpret_cast<uintptr_t>(mods[i]);
    const std::wstring name = ModuleName(mods[i]);
    const bool darner = name.rfind(L"darner-image", 0) == 0;
    auto read = [base](uint32_t rva, void* dst, size_t n) { return SafeRead(base + rva, dst, n); };
    auto id = ReadPeIdentity(read);
    if (!id) continue;
    auto build = IdentifyBuild(id->size_of_image, id->guid, id->age);
    if (!build) {
      if (darner) res.darner_image_settled = true;
      if (darner) {
        char narrow[MAX_PATH] = {};
        WideCharToMultiByte(CP_UTF8, 0, name.c_str(), -1, narrow, sizeof narrow - 1, nullptr, nullptr);
        log.Write(std::string("module ") + narrow + " does not match a known build");
      }
      continue;
    }
    auto sections = ReadPeSections(read);
    if (!sections) continue;
    GameImage g;
    g.build = *build;
    g.base = base;
    g.size = id->size_of_image;
    for (const auto& s : *sections) {
      if (!s.executable() || s.virtual_size == 0 || s.rva >= g.size) continue;
      AddReadable(base, s.rva, std::min(s.virtual_size, g.size - s.rva), g.regions);
    }
    res.game = std::move(g);
    return res;
  }
  return res;
}

}  // namespace

std::optional<GameImage> FindGame(const LogFile& log, uint32_t wait_ms) {
  const ULONGLONG start = GetTickCount64();
  bool waited = false;
  for (;;) {
    ScanResult r = Scan(log);
    if (r.game) return std::move(r.game);
    if (r.darner_image_settled) return std::nullopt;  // image is mapped but not a known build
    if (GetTickCount64() - start >= wait_ms) return std::nullopt;
    if (!waited) log.Write("waiting for the game image");
    waited = true;
    Sleep(500);
  }
}

}  // namespace leonida
