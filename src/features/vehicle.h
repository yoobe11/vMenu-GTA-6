// SPDX-License-Identifier: GPL-3.0-or-later
// Task 8c: Leonida v0.6's Vehicle Menu (docs/leonida-features.md Part C), with its sub-pages Spawn
// Options Menu, Paint, Stance & wheels, Extras and Funny car, and its Garage rows, in Leonida's order.
#pragma once
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>

#include "registry.h"
#include "spawn.h"

namespace leonida::features {

namespace mod_shop {
class Shop;
}

// Leonida's garage slots (Vehicle Menu > Garage (saved cars)): 10 slots, each empty or holding a
// car's 64-bit model key (what GET_ENTITY_MODEL returns, from vicehook (MIT, Ethan Aldrich): the whole key). The slots live in memory only: Leonida's file of them, config/garage.cfg, is not read or
// written on PC (its format is not mapped, Part E 6; Task 9b). Thread-safe: the script thread changes it, the
// overlay thread reads Text.
class GarageSlots {
 public:
  static constexpr int kSlots = 10;

  void Select(int slot);  // 1-based; clamped to 1..kSlots
  int Selected() const;
  void Save(uint64_t model);  // into the selected slot
  void Clear();               // the selected slot
  std::optional<uint64_t> At(int slot) const;
  void Load(int slot, std::optional<uint64_t> model);  // fill a slot from outside (no file reads it on PC yet)
  // "In this slot": "Empty", the row label of the matching kVehicles entry ("Emerus"), else "model 0x" + 16 hex digits.
  std::string SlotText() const;

 private:
  mutable std::mutex mutex_;
  int selected_ = 1;
  std::optional<uint64_t> slots_[kSlots];
};

// The process-wide garage the menu rows use.
GarageSlots& Garage();

// "Garage file": what the PC port does with Leonida's garage.cfg (Task 9b). Thread-safe; set once at start by the
// XML pages (features/xml_community.h); kGarageFileText until then.
inline constexpr const char* kGarageFileText = "in memory (garage.cfg is not read on PC)";
std::string GarageFileText();
void SetGarageFileText(std::string text);

// `shop`: the mod shop the Paint and Stance & wheels rows use (null: the process-wide one, mod_shop::ProcessShop()).
// Its rows are live only when it was attached with the targets they need (mod_shop::Shop::Unavailable).
// `spawner`: the vehicle spawn the Spawn Vehicle pages and Spawn Options use (null: the process-wide one, Spawner()).
// The spawn rows work only when `approved` (the user's OK for W1) and the script tasks are available
// (ScriptTasksAvailable(), read here); else each is greyed with kSpawnAwaitingApproval or kNoScriptTask. Random style
// and Spawn customized also need `style_approved` (W3 / W4).
void AddVehicleMenu(FeatureRegistry& reg, GarageSlots& garage = Garage(), mod_shop::Shop* shop = nullptr,
                    VehicleSpawner* spawner = nullptr, bool approved = kSpawnVehicleApproved,
                    bool style_approved = kSpawnStyleApproved);

}  // namespace leonida::features
