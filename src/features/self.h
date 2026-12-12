// SPDX-License-Identifier: GPL-3.0-or-later
// Task 8a: the Self Menu (Leonida v0.6, docs/leonida-features.md Part C). Infinite ammo moved to the
// Weapon Menu in Task 8b; the plan's wanted-level rows moved to the Wanted Level Menu in Task 8f1.
#pragma once
#include <string>
#include <vector>

#include "registry.h"

namespace leonida::features {

void AddSelfMenu(FeatureRegistry& reg);

// Leonida's "Slow motion" list (Off / 75% / 50% / 25%, var 0x14ea68). Leonida shows the same variable in
// the Self Menu (Movement) and in the Fun Menu, so both rows are one value (RowSpec::shared, Task 8f2
// fix 1): a pick on either shows on both, Off on either is Off for both, only the row last changed
// re-applies the scale each tick, and ResetAll restores it once. SET_TIME_SCALE (toggles.rs:172).
// While the Misc Menu's "Time while menu is open" is on Slow motion and the menu is shown, both rows
// apply the menu's 25 % instead (menu.elf 0xac76-0xacd2).
RowSpec SlowMotionRow(std::vector<std::string> path);

// Task 8f3: the Misc Menu's "Time while menu is open" (Off / Slow motion, var 0x14ea6c, key
// miscTimeWhileMenuIsOpen). menu.elf 0xac76-0xacd2: with Slow motion picked and the menu open, the
// slow-motion time-scale call (table 0xfb700: 1, 0.75, 0.5, 0.25) gets entry 3, 25 %; otherwise the Slow
// motion row's own scale. Ported with SET_TIME_SCALE (toggles.rs:172, the Slow motion row's native):
//  - script thread, every 100 ms while on: the scale is sent when it changes (the menu opens or closes),
//    and re-sent about every second while it is not 1 (Leonida re-sends every 30 frames);
//  - Off and ResetAll give the game back the Slow motion row's scale (1 when that is off) if this row
//    had changed it; `engaged` holds while it does.
RowSpec TimeWhileMenuOpenRow(std::vector<std::string> path);

// Whether the menu is on screen, asked on the script thread by the two rows above. The overlay sets it
// to MenuVisible (an atomic read) when it installs and clears it when it goes; null (tests, no overlay):
// never shown. Any thread.
void SetMenuShownQuery(bool (*shown)());

}  // namespace leonida::features
