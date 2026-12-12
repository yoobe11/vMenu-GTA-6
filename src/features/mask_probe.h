// SPDX-License-Identifier: GPL-3.0-or-later
// Mask checks (read-only): the probes P1 (look dump), P2 (rebuild watch) and P3 (model info dump) of
// docs/character-mask-map.md section 6. They answer three questions about how the game builds a ped's look before
// anyone writes a "look transplant". NOTHING here changes the game: no memory write (the memory interface it shares
// with the soft swap has a compare-and-swap, which this code never calls), no native that changes state.
//
// Credit: the appearance record, its item and tag layout, and the kit natives were first used by worldsmith by
// worldsmithh and the worldsmith contributors (GPL-3.0-or-later, https://git.gtahub.st/WorldSmith/WorldSmithTrainerVI;
// outfit.rs APPEARANCE / KIT_DEF / worn / tags). Here they are re-implemented as guarded data reads: the game's
// appearance lookup is a pure lookup over three globals, and the kit definition lookup is a read-only hash-table
// lookup, so neither function is called.
//
// Libraries: pure logic (leonida-logic): no Windows calls and no natives. The page (player_model.cpp) calls the few
// read-only natives (the state flags) and logs every returned line. Every line starts with "mask check:".
// Threads: every method locks; the script thread and a log reader may both call it.
#pragma once
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "addresses.h"
#include "resolver.h"
#include "soft_swap.h"

namespace leonida::features::mask_probe {

using soft_swap::GameMemory;
using soft_swap::SwapTargets;

// The data the probes read, as absolute addresses (image base + the data offset of each Addresses load).
struct MaskTargets {
  std::optional<uintptr_t> appearance_stride;  // u32: handle index multiplier of the appearance lookup
  std::optional<uintptr_t> appearance_map;     // pointer to the u16 slot map
  std::optional<uintptr_t> appearance_pool;    // pointer to the pool (+0x70 base, +0x78 stride)
  std::optional<uintptr_t> kit_table;          // pointer to the kit tables (0x30 per kit type)
};
// Each Addresses field through RipTarget(regions, field, sig::kSoftSwapRipDispAt, sig::kSoftSwapRipLen) + base.
MaskTargets TargetsFrom(const Addresses& a, std::span<const ScanRegion> regions, uintptr_t base);
// "" when every target is found, else the names of the missing ones, e.g. "appearance_map, kit_table not found".
std::string MissingTargets(const MaskTargets& t);

// Names from docs/character-mask-map.md (joaat of the slot name).
inline constexpr uint32_t kSlotHeads = 0x378ad10c;
inline constexpr uint32_t kSlotBodyUppers = 0x3817131d;
inline constexpr uint32_t kSlotBodyUpper = 0x110a4625;
inline constexpr uint32_t kSlotBodyLowers = 0x44925bfd;
inline constexpr uint32_t kSlotBodyLower = 0x58c5c99c;
inline constexpr uint32_t kSlotBodyGenitals = 0x2a7a13a4;
inline constexpr uint32_t kTagTone = 0x0e56e910;
// nullptr for a slot the doc does not name (the hair slot is not known yet: P1 shows it).
const char* SlotName(uint32_t slot);

// The bounds of every dump.
inline constexpr size_t kMaxItems = 64;
inline constexpr size_t kMaxTagGroups = 16;
inline constexpr size_t kMaxKitProbeGroups = 64;  // a kit lookup never walks more groups than this
inline constexpr size_t kMaxVariantWalk = 8;  // parent kits followed when a variant is not in the kit itself
inline constexpr uint32_t kKitTypeNormal = 0;  // assumed when a ped's model info is not known (map: "likely type 0")
inline constexpr uint32_t kKitTypeMarker = 0xf6a70676;
inline constexpr size_t kInfoDumpBytes = 0x300;
// P2: at most this many lines per second; more are counted and summarised once things are quiet.
inline constexpr size_t kWatchMaxLinesPerSecond = 20;
inline constexpr uint64_t kWatchQuietMs = 1000;

// One ped to dump: its label for the log, its script handle (0 = read it from the ped pointer's +0x9c) and its
// pointer (0 = only the handle is known: the look is still dumped, the model info is not). Both 0: logged, skipped.
struct PedRef {
  std::string label;
  uint32_t handle = 0;
  uintptr_t ped = 0;
  // The script handle the natives gave for this ped (PLAYER_PED_ID for the player), logged next to the ped's +0x9c so
  // a run shows whether "script handle == +0x9c" holds.
  bool has_script = false;
  uint64_t script_lo = 0, script_hi = 0;
};

// A view of `inner` that can only read: Cas and IsWritableData always fail and nothing is forwarded. MaskProbe works
// through one, so read-only is a property of the code and not only of what it happens to call.
std::shared_ptr<GameMemory> ReadOnlyView(std::shared_ptr<GameMemory> inner);

// The read-only state flags P2 prints (natives, read by the page): IS_PLAYER_DEAD, IS_PED_BEING_ARRESTED,
// GET_IS_LOADING_SCREEN_ACTIVE, IS_PLAYER_SWITCH_IN_PROGRESS.
struct Flags {
  bool dead = false;
  bool arrested = false;
  bool loading = false;
  bool switching = false;
};

class MaskProbe {
 public:
  // Sets the memory and the targets (the soft swap's data targets locate the player and the model infos). Nothing
  // is written, so the memory can be replaced at any time.
  void Attach(std::shared_ptr<GameMemory> mem, const SwapTargets& soft, const MaskTargets& mask);
  // Why a probe cannot run ("" = it can): P1 needs the three appearance targets (the kit table only adds the kit
  // definition lines), P2 the player pointer (the kit and item fields read "n/a" without the appearance targets), P3
  // the soft swap's model-map and model-info targets.
  std::string UnavailableLooks() const;
  std::string UnavailableWatch() const;
  std::string UnavailableInfos() const;

  // The player's ped pointer: [local_player]; 0 when there is none or the read fails.
  uintptr_t PlayerPed() const;

  // P1: the dump of each ped, as lines to log. A ped whose pointer is 0 gives one line saying it is skipped.
  std::vector<std::string> DumpLooks(const std::vector<PedRef>& peds);
  // P3: 0x300 bytes of the model info of Lucia, Mandy and Jason, one after the other as 16-byte hex rows.
  std::vector<std::string> DumpModelInfos();

  // P2: Start() resets the state and the rate limit; Poll() returns the lines to log for the current state (empty
  // when nothing changed); Stop() returns the closing lines ("mask check: watch off").
  void WatchStart();
  std::vector<std::string> WatchPoll(const Flags& flags, uint64_t now_ms);
  std::vector<std::string> WatchStop();

 private:
  struct Item {
    uint32_t slot = 0, kit = 0, variant = 0;
  };
  // Lookups, as data reads (docs/character-mask-map.md section 1). mu_ held.
  std::optional<uintptr_t> AppearanceOf(uintptr_t handle, std::string* why) const;
  std::optional<uint32_t> ReadU32(uintptr_t at) const;
  std::optional<uint64_t> ReadU64(uintptr_t at) const;
  std::optional<uintptr_t> ReadPtr(uintptr_t at) const;
  std::optional<Item> ReadItem(uintptr_t rec, size_t i) const;
  // nullopt when not found; *capped is set when the probe hit kMaxKitProbeGroups.
  std::optional<uintptr_t> KitDef(uint32_t type, uint32_t kit, bool* capped = nullptr) const;
  // The kit type of a model info: 1 when +0x264 is not 0xf6a70676, else 0 (the game's own test, map section 1).
  std::optional<uint32_t> KitType(uintptr_t info) const;
  void DumpOne(const PedRef& ref, std::vector<std::string>* out) const;
  void DumpKitDef(const std::string& label, uint32_t type, const Item& item, std::vector<std::string>* out) const;
  std::string WatchState(const Flags& flags) const;

  mutable std::mutex mu_;
  std::shared_ptr<GameMemory> mem_;
  SwapTargets soft_;
  MaskTargets mask_;
  // P2.
  bool watching_ = false;
  bool have_state_ = false;
  std::string last_state_;
  std::deque<uint64_t> logged_at_;  // when the last lines were logged (within a second)
  size_t suppressed_ = 0;
  uint64_t last_change_ms_ = 0;
};

// The process-wide probe the Soft swap page drives (attached by the core, like the soft swap).
MaskProbe& ProcessProbe();

}  // namespace leonida::features::mask_probe
