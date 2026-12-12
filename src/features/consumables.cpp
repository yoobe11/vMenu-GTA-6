// SPDX-License-Identifier: GPL-3.0-or-later
// Task 8f1: Leonida v0.6's Consumables Menu (labels, order, ranges, options and defaults from the v0.6
// menu, menu.elf; config keys from CONFIG.md, docs/leonida-features.md Part C). Items are given only
// through a native Worldsmith (worldsmith by worldsmithh, GPL-3.0-or-later) names or the 8s script-task
// path; none exists for these items on this build, so every row is disabled with its reason.
#include "consumables.h"

#include <string>
#include <utility>
#include <vector>

#include "rows.h"

namespace leonida::features {

namespace {

using namespace rows;

// Task 8 (NativeDB rows): Leonida's calls (menu.elf addresses; reference/leonida-calls) and the NativeDB entries.
const char* const kNoItem =
    "Leonida gives the item from its own item table (not extracted) through game functions (Part C) and calls not "
    "identified on this build (menu 0x1445f ps5:0x6cd1c90 argc 2, high path; in helpers 0x68a7b / 0x68cdb, medium: "
    "menu 0x60d2a ps5:0x6d791b0 argc 5, 0x68e9b ps5:0x6d86020 argc 3, 0x68eb9 ps5:0x6d77200 argc 4, 0x68eef "
    "ps5:0x6d7a720 argc 5); the only NativeDB entry that gives an item, VI_GIVE_ITEM_TO_PED_ASYNC (argc 10), is "
    "inferred-medium (untrusted), and the trusted INVENTORY_GET_* / ITEMDATABASE_FILLOUT_* entries only read; "
    "Worldsmith adds inventory items only through game functions at fixed addresses (garage.rs create_stack); and an "
    "item added to the inventory is kept in the saved game, which the port does not change";
const std::string kSetting = std::string("a setting for the items below, which are not available: ") + kNoItem;

const char* const kFood[] = {"Hors d'Oeuvres", "Bam's Buns", "Granola Bar", "Candybox Milk Chocolate",
                             "Meteorite Bar", "Angel-Os", "Muesli", "Bocadillos Chips", "Flaming O's Chili Chips",
                             "Maize Balls", "Phat Chips", "Quads Chips", "Belial Hot Sauce (inventory)",
                             "Glazed Donut", "Empanada", "Fuel Tank Protein Bar", "Throb Protein Bar", "Apple",
                             "Hot Dog", "Mac and Cheese", "Cheese Pasta", "Sandwich"};
const char* const kDrinks[] = {"Barracho Beer", "Dreich Pilsner", "Lavazas Beer", "Logger Beer", "Patriot Beer",
                               "Pindayho Beer", "Pisswasser Pilsner", "Stronzo Beer", "Pisswasser Can",
                               "Pisswasser 6-Pack", "Patriot 6-Pack", "Logger 6-Pack", "Barracho 6-Pack",
                               "Lavazas 6-Pack", "Pindayho 6-Pack", "Protein Shake", "Champagne",
                               "La Nuit Etoilee Champagne", "Coffee (Mug)", "Coffee (Low)", "Coffee (Low 2)",
                               "Coffee (Mid)", "Coffee (High)", "Coffee Grounds", "Sprunk Fuel Soda", "Smoothie",
                               "Blitz Berry Smoothie", "Blitz Green Smoothie", "Soda Bottle", "eCola Soda",
                               "Sprunk Soda", "Mr Enigma Soda", "Fizzazz Soda", "CBD Soda", "Raine Water",
                               "Macbeth Whiskey", "Red: Crimson Harlot"};
const char* const kMedical[] = {"First Aid Kit", "Trauma Kit", "Adrenaline", "Zombix", "Energy Bar",
                                "Vitality Manifestick", "Pure Manifestick", "Body Armor"};
const char* const kOther[] = {"Ammo Pack", "Explosives Pack", "Cigarettes", "Macizo Cigar", "Driip Vape", "Joint",
                              "Coke Baggie", "Pet Snacks x10 (inventory)", "Veterinary Pills"};

template <size_t N>
void AddItems(FeatureRegistry& reg, const Path& page, const char* const (&items)[N]) {
  for (const char* label : items) {
    std::string why = kNoItem;
    if (std::string(label) == "Body Armor")
      why += "; Worldsmith's armour (character.rs armour) puts a vest on the ped, it does not give the item";
    reg.Add(Off(Row(page, label, ItemKind::Action), std::move(why)));
  }
}

}  // namespace

void AddConsumablesMenu(FeatureRegistry& reg) {
  const Path root{"Consumables Menu"};
  reg.Add(Off(Slider(root, "Amount", 1, 10, 1, 1, "consumablesAmount"), kSetting));  // var 0x119074 = 1
  reg.Add(Off(List(root, "Spawn to", {"Inventory", "Ground"}, 0, "consumablesSpawnTo"), kSetting));
  reg.Add(Off(List(root, "Hand", {"Game picks", "Right", "Left"}, 0, "consumablesHand"), kSetting));
  AddItems(reg, {"Consumables Menu", "Food"}, kFood);
  AddItems(reg, {"Consumables Menu", "Drinks"}, kDrinks);
  AddItems(reg, {"Consumables Menu", "Medical & armor"}, kMedical);
  AddItems(reg, {"Consumables Menu", "Other"}, kOther);
}

}  // namespace leonida::features
