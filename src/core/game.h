// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "log.h"
#include "resolver.h"

namespace leonida {

struct GameImage {
  std::string build;
  uintptr_t base = 0;
  uint32_t size = 0;
  // Executable sections of the mapped image, scanned in place (no copy), restricted to committed,
  // readable pages. `rva` is relative to `base`. Valid only while the image stays mapped.
  std::vector<ScanRegion> regions;
};

// Walks the loaded modules (EnumProcessModules), identifies each by SizeOfImage + CodeView GUID +
// age, and returns the first that matches a known build. darner maps the game image after it loads
// the mods, so it polls up to `wait_ms` (0: look once), but stops waiting as soon as a
// `darner-image*` module is present, whether or not it matches (unrecognised: nullopt at once).
std::optional<GameImage> FindGame(const LogFile& log, uint32_t wait_ms);

}  // namespace leonida
