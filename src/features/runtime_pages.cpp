// SPDX-License-Identifier: GPL-3.0-or-later
// Task 8g fix 1: the Animations Menu placeholder; see runtime_pages.h.
#include "runtime_pages.h"

#include "rows.h"

namespace leonida::features {

void AddRunTimeRootPages(FeatureRegistry& reg) {
  using namespace rows;
  // Drawn "Built at run time in Leonida (not available on PC yet)"; an info row with no value text.
  reg.Add(Off(Row({"Animations Menu"}, "Built at run time in Leonida", ItemKind::Info),
              "this page is built at run time in Leonida (page 0x3f: its animation list and play options); its rows "
              "are not extracted, so it is not available on PC yet"));
}

}  // namespace leonida::features
