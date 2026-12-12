// SPDX-License-Identifier: GPL-3.0-or-later
// Task 8f1: Leonida v0.6's Stats Menu (labels, order, ranges, options and defaults from the v0.6 menu,
// menu.elf). Every row changes saved progress, so under the 8f1 ruling a row is ported only if Leonida
// does exactly that through a native Worldsmith (worldsmith by worldsmithh, GPL-3.0-or-later) names.
// None does on this build: each row is disabled with its reason, and nothing here writes to a save.
#include "stats.h"

#include <string>
#include <utility>
#include <vector>

#include "rows.h"

namespace leonida::features {

namespace {

using namespace rows;

const char* const kSaved = "changes saved progress (kept in the save on the next autosave)";
const std::string kRelationship =
    std::string(kSaved) +
    "; Worldsmith sets the partners' bond through its own natives (character.rs force_bond), but which natives "
    "Leonida calls is not mapped (Part C: PS5 handlers only), so it is not shown that Leonida does exactly that";
const std::string kProfile =
    std::string(kSaved) +
    "; Worldsmith picks a criminal profile through its own natives (character.rs pick_temper_for), but which "
    "natives Leonida calls is not mapped (Part C: PS5 handlers only), so it is not shown that Leonida does exactly "
    "that";
const std::string kSkill =
    std::string(kSaved) +
    "; a skill stat in the save, and Worldsmith names no native that sets it (it only reads stats, body.rs)";
const std::string kMoney =
    std::string(kSaved) +
    "; Worldsmith changes cash and bank only through game functions at fixed addresses (spawn.rs give_cash, "
    "garage.rs create_stack), and no money native is identified on this build";

void AddPerson(FeatureRegistry& reg, const Path& root) {
  reg.Add(Off(List(root, "Criminal profile", {"Psychopathic", "Ruthless", "Hardened", "Professional"}, 0), kProfile));
  reg.Add(Off(Row(root, "Reset profile", ItemKind::Action), kProfile));
  for (const char* label : {"Max health", "Max stamina", "Max melee stamina", "Max focus"})
    reg.Add(Off(Slider(root, label, 0, 100, 10, 0), kSkill));
  reg.Add(Off(Row(root, "Max all", ItemKind::Action), kSkill));
}

RowSpec Money(const Path& root, const char* label) {
  // A list whose Cross runs the action (menu.elf t = 0x[1-4]002a0004); var 0x119054 = 2 ($100,000).
  RowSpec s = List(root, label, {"$1,000", "$10,000", "$100,000", "$1,000,000", "$10,000,000"}, 2);
  s.runs_on_cross = true;
  return Off(std::move(s), kMoney);
}

}  // namespace

void AddStatsMenu(FeatureRegistry& reg) {
  const Path root{"Stats Menu"};
  // ---- Jason & Lucia ----
  // Leonida starts both at -1 (menu.elf 0x119280 / 0x119284: not read yet); shown as the first value.
  reg.Add(Off(List(root, "Relationship", {"Running on Empty", "Partners in Crime", "Crazy in Love", "Hot Together"}, 0),
              kRelationship));
  reg.Add(Off(Slider(root, "Relationship points", 0, 100, 5, 0), kRelationship));
  // ---- Lucia, then Jason ----
  AddPerson(reg, root);
  AddPerson(reg, root);
  // ---- Money ----
  for (const char* label : {"Add cash", "Add bank", "Remove cash", "Remove bank"}) reg.Add(Money(root, label));
}

}  // namespace leonida::features
