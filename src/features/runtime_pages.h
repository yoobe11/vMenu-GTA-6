// SPDX-License-Identifier: GPL-3.0-or-later
// Task 8g fix 1 (controller ruling R1): Leonida v0.6's Animations Menu is a page Leonida builds wholly at run time
// (menu.elf page builder 0x9f705; page 0x3f). Its rows are not extracted, so the page shows one disabled info row
// saying so, and it calls no native, reads no file and changes nothing. (The Settings Menu, page 0x34, had such a
// row until Task 9a gave it CONFIG.md's settings rows: settings.h.)
#pragma once
#include "registry.h"

namespace leonida::features {

void AddRunTimeRootPages(FeatureRegistry& reg);

}  // namespace leonida::features
