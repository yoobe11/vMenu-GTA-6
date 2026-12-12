// SPDX-License-Identifier: GPL-3.0-or-later
// The game image for the real-image tests, from the environment: LEONIDA_GAME_IMAGE names the Xbox executable
// (game_scarlett_master.exe) or darner's image of it. Both are in file layout and keep the same section RVAs. Unset,
// or naming a missing file: the tests skip with kNoGameImage.
#pragma once
#include <cstdlib>
#include <filesystem>
#include <optional>

namespace leonida::test {

inline constexpr const char* kNoGameImage =
    "set LEONIDA_GAME_IMAGE to game_scarlett_master.exe or darner's image of it (unset or missing)";

inline std::optional<std::filesystem::path> GameImagePath() {
  const char* e = std::getenv("LEONIDA_GAME_IMAGE");
  if (!e || !*e) return std::nullopt;
  std::filesystem::path p(e);
  std::error_code ec;
  if (!std::filesystem::is_regular_file(p, ec)) return std::nullopt;
  return p;
}

}  // namespace leonida::test
