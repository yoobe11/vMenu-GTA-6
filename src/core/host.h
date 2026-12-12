// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>

namespace leonida {

// What the loader hands to CoreStart. Paths are injectable so tests never touch the real
// %LOCALAPPDATA%\darner\mods. The strings are owned by the loader and valid until CoreStop returns.
struct CoreHost {
  uint32_t size;          // sizeof(CoreHost), for forward compatibility
  uint32_t generation;    // n of "core #n"
  uint32_t game_wait_ms;  // how long CoreStart may wait for the game image to appear (0: look once)
  const wchar_t* data_dir;  // mods\yoobe
  const wchar_t* log_dir;   // where loader.log lives (normally == data_dir)
  const wchar_t* live_dir;  // %TEMP%\yoobe-live, informational for the core
};

// Contract:
//  - CoreStart(host) returns true only if the core is fully started. On EVERY false return it has
//    already removed whatever it installed (nothing may point into the DLL afterwards), so the
//    loader may FreeLibrary at once. The loader also calls CoreStop after a false return as a
//    safety net, so CoreStop must be harmless on a core that never started.
//  - CoreStop removes every hook and returns only when none can still be running. It returns true
//    if every hook is gone. If it returns false a hook may still be installed, so the loader must NOT
//    FreeLibrary that core (it logs "core kept loaded: hook removal failed" and leaks the module).
//  - Both are noexcept: no C++ exception crosses the boundary. A second CoreStart while started
//    returns false and changes nothing.
using CoreStartFn = bool (*)(const CoreHost*) noexcept;
using CoreStopFn = bool (*)() noexcept;

}  // namespace leonida

#ifdef LEONIDA_CORE_EXPORTS
#define LEONIDA_API extern "C" __declspec(dllexport)
#else
#define LEONIDA_API extern "C"
#endif
