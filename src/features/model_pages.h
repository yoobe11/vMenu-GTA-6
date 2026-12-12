// SPDX-License-Identifier: GPL-3.0-or-later
// Task 4 (Leonida's tables): Leonida's model list as menu pages, shared by Player Model Menu > Model Changer, Object
// Spooner Menu > Spawn Entity Into World > Peds & animals and Bodyguard Menu > Pick model (Model Changer list)
// (docs/leonida-tables.md section 4; the list is src/features/leonida_tables/models.h).
//
// Leonida builds the three pages from one table: its 17 model categories (menu table 0xfb5e0) are submenus
// "<name> (<count>)" (page 0x11 rows 1..17, menu 0xa2438-0xa24a0; page 0x4a rows 0..16, menu 0xa154d; both end in
// menu 0xa2962-0xa297f: the name, " (", the count, ")"), each listing its models, records first .. first + count - 1
// of the model list (page 0x12, menu 0xa401e-0xa4046; page 0x4b, menu 0xa17ad-0xa17e0). Model Changer and Pick model
// are the same page 0x11, whose row 0 is "Favorites (<n>)" (a submenu to page 0x4f, menu 0xa3149): the models
// starred with Favorite current model, kept in a file. The port has no such list; that row is greyed (kModelFavorites).
// PARTIAL PORT (labels, ruling R5): a model row's label is the record's LDT1 string 0 on all three pages. Leonida's
// Model Changer and Pick model rows (page 0x12, label menu 0xa4510-0xa4579) put "* " before a favourite and show the
// game's text for the record's text hash when the game resolves it (279 records have one); its category rows show the
// game's text for the category's hash (menu 0xa61c5). Peds & animals rows are LDT1 string 0 in Leonida too (menu
// 0x5ba9e). The port has no favourites and no game-text lookup.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

#include "leonida_tables/models.h"
#include "rows.h"

namespace leonida::features {

inline constexpr std::string_view kModelFavorites =
    "Leonida's Favorites list (page 0x4f: the models starred with Player Model Menu > Favorite current model, kept in "
    "a file) is not ported, and Favorite current model is not available on PC; the community favorites files are "
    "Player Model Menu > Model favorites (XML)";

// A model category's submenu label: "<name> (<count>)".
inline std::string ModelCategoryLabel(const leonida_tables::Category& c) {
  return std::string(c.title) + " (" + std::to_string(c.count) + ")";
}

// Calls row(path, model index) for each of Leonida's models in its order: per category, path is base + the
// category's label.
template <class Fn>
void ForEachModelRow(const rows::Path& base, Fn&& row) {
  for (size_t c = 0; c < leonida_tables::kModelCategoriesCount; ++c) {
    const leonida_tables::Category& cat = leonida_tables::kModelCategories[c];
    rows::Path path = base;
    path.push_back(ModelCategoryLabel(cat));
    for (uint32_t r = 0; r < cat.count && size_t(cat.first) + r < leonida_tables::kModelsCount; ++r)
      row(path, size_t(cat.first) + r);
  }
}

}  // namespace leonida::features
