// SPDX-License-Identifier: GPL-3.0-or-later
// The mod shop's names (docs/mod-shop-map.md "Slots and names"). The game keys every part and slot by the joaat hash
// of its internal name: item 0x7AC793B4 is "comet7_bumf_offr_04a", slot 0xE7A4B1F5 is "bumper_f". Leonida v0.6 named
// its parts the same way (3,519 of its 3,568 labels are such names, prettified). The port recovers names Leonida's
// table does not have by hashing candidate names built from the words of Leonida's own labels (car words, part words
// and shop tags), and names slots from a word list. Nothing is guessed: a name is shown only when its hash matches.
//
// A part's shop is not in its name: the game keeps the shops that sell a part in its key record and the shops that
// serve a car in its vehicle record (docs/mod-shop-shops-map.md), as numbered bits. ShopName names those numbers.
#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace leonida::features::mod_shop {

// Jenkins one-at-a-time, lower-cased (the game's hash of names).
uint32_t Joaat(std::string_view s);

// "comet7_bumf_offr_04a" -> "Comet7 Bumf Offr 04a" (Leonida's style).
std::string PrettyName(std::string_view internal);

// A part name split: car word, part word, shop tag ("" if none). From an internal name or a Leonida label.
struct NameParts {
  std::string car, part, tag;
};
NameParts SplitName(std::string_view name);

// A shop number's name (ours, no game data; docs/mod-shop-shops-plan.md "Part names"): 41 -> "One-Eyed Willie's Auto
// Shop"; a number with no proven name -> "Shop 42".
std::string ShopName(int shop);

// A slot's menu label from Leonida's slot table (and the slots named here by hashing), else "".
std::string_view SlotLabel(uint32_t slot);
// A slot's internal name when its hash is one of the known slot words ("bumper_f"), else "".
std::string_view SlotWord(uint32_t slot);
// A slot word shown in the menu: "bumper_f" -> "Front bumper", "interior_rollcage" -> "Interior rollcage".
std::string PrettySlot(std::string_view word);

// Recovers the internal names of `items` (one car's parts) by hashing candidates built from Leonida's words.
// `known` are internal names already known for this car's parts (from Leonida's table): their car word is tried
// first. Returns item -> internal name for every item whose hash matched.
std::unordered_map<uint32_t, std::string> RecoverNames(const std::vector<uint32_t>& items,
                                                       const std::vector<std::string>& known);

}  // namespace leonida::features::mod_shop
