// SPDX-License-Identifier: GPL-3.0-or-later
// Task 8g: the IPL Menu; see ipl.h. Credit: worldsmith by worldsmithh (GPL-3.0-or-later), whose source was
// searched for the IPL natives.
#include "ipl.h"

#include <string>

#include "rows.h"

namespace leonida::features {

namespace {

using namespace rows;

// Task 8 (NativeDB rows): Leonida's calls (menu.elf addresses; reference/leonida-calls) and the NativeDB entries.
#define LEONIDA_IPL_ENTRIES                                                                    \
  "the NativeDB entries that fit, REQUEST_IPL_HASH and IS_IPL_ACTIVE_HASH (guide-order-conflict) " \
  "and REMOVE_IPL (inferred-medium), are not trusted"
const char* const kNoIplNative =
    "no IPL (map data) native is named in Worldsmith's source (no REQUEST_IPL / REMOVE_IPL or equivalent); "
    "Leonida switches this place's map data by hash through ps5:0x6cd1ff0 argc 1 (menu 0x6909, high path) and one "
    "of ps5:0x6cd2800, 0x6cd1e60 or 0x6cd1ff0 argc 1 (menu 0x62716, medium), not identified on this build; "
    LEONIDA_IPL_ENTRIES "; its place table (menu.elf 0xf8f10) holds the position and map-data hashes, not IPL names";
const char* const kAllIpls =
    "Leonida builds this page at run time from the game's map data; there is no trustworthy IPL name list "
    "(Leonida's own table holds hashes only), no IPL native is named in Worldsmith's source, and " LEONIDA_IPL_ENTRIES;
#undef LEONIDA_IPL_ENTRIES
const char* const kUnload =
    "removes the map data the IPL rows load and returns the player; those rows are not available on PC yet, so "
    "there is nothing to unload";

}  // namespace

void AddIplMenu(FeatureRegistry& reg) {
  const Path root{"IPL Menu"};
  // menu.elf records 0xcf300-0xcf640: actions with t = i << 32 | 0x460000 (Leonida sets its pending IPL
  // request to i + 2 at 0xabebd); row i is record i of the place table at 0xf8f10. Headers (Minigame maps,
  // Secret / hidden locations, Story & end-game scenes) are not rows.
  for (const char* place : {"Street Trash III", "Time Jackers", "Tenebrae Lux", "Bang For Your Buck 1",
                            "Bang For Your Buck 2", "Bang For Your Buck 3", "UFO mothership", "Telenovela town",
                            "Malibu Club", "Cargo ship", "President's office", "Jason's crash pad"})
    reg.Add(Off(Row(root, place, ItemKind::Action), kNoIplNative));
  // All IPLs: Leonida's run-time page 0xfd (a disabled placeholder, as for the other run-time pages).
  reg.Add(Off(Row(root, "All IPLs", ItemKind::Action), kAllIpls));
  // Unload / back: t = 0xffffffff00460000 (pending request 1).
  reg.Add(Off(Row(root, "Unload / back", ItemKind::Action), kUnload));
}

}  // namespace leonida::features
