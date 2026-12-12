// SPDX-License-Identifier: GPL-3.0-or-later
// Soft swap (Player Model Menu > Soft swap): the protagonist plays the story with the body the player has now.
// docs/soft-swap-map.md is the authority: which fields, which values, in which order, and every refusal.
//
// The only feature allowed to write game memory: game DATA only, never code, never the save, and always undone.
// Two fields per swap (map rows T1 and T2), in this order:
//  - T1, the model map's u32 value for the protagonist's key gets the body model's map value;
//  - T2, the body's model info +0x60 (its u64 model key) gets the protagonist's key.
// T3 (Leonida's voice fields) is never written on PC (controller ruling R7).
//
// Every write is one aligned 4- or 8-byte compare-and-swap on a committed PAGE_READWRITE / PAGE_WRITECOPY page that
// lies in no executable section of the game image. Its old value is kept in a Journal. Undo goes in reverse order,
// also by compare-and-swap from our value, so a field the game changed since is left alone and logged.
//
// Ported from Leonida v0.6 (menu ELF; addresses are menu vaddrs, see the map): the switch-on checks R1-R8 (menu
// 0x16c3d-0x233ea), the main tick's re-assertion (0x10f7-0x1138), the undo (0x60235, 0x60c5e). Partial port:
//  - info +0x68 does not exist on Xbox (map R10): Lucia's and Jason's real infos are resolved through the map
//    (key -> value -> info) at switch-on, before any T1 write, and kept; R3, R5, R7 and the T2 undo guard compare
//    info pointers against them;
//  - the Xbox map lookup also rejects a value still pending in its bucket's second list (map R11): before T1 is
//    written and before every re-assertion, the body's index is checked against Lucia's and the body's buckets
//    (ruling R12);
//  - the player's body info is [[local_player] + 0x20] (Task 2), read as data: no PLAYER_PED_ID, no natives here;
//  - the body model's request and release are the page's (Xbox natives chosen by purpose, in-game fix 1); this
//    engine only names the key (body_key) and watches what the game built (Watch);
//  - no voice fields (T3), no keep-look, no VI-Patch state (disabled on PC).
//
// Libraries: soft_swap.cpp is pure logic (leonida-logic: no Windows calls, logs through LogFn). ProcessMemory and
// UndoSoftSwapOnStop are defined in soft_swap_win.cpp (leonida-win).
//
// Threads: GameMemory and the pure functions are thread-safe if the memory is. SoftSwap locks itself, so the
// script thread (switch on / off, Tick) and the CoreStop thread (UndoSoftSwapOnStop) may both call it.
#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "addresses.h"
#include "game.h"
#include "log.h"

namespace leonida::features::soft_swap {

// Where the engine's log lines go (the convention of script_task.h / settings.h LogFn). Empty = not logged.
using LogFn = std::function<void(std::string_view)>;

// Protagonist index i, as Leonida's menu table 0xea750: 0 = Lucia, 1 = Jason (kModels[0], kModels[1]).
inline constexpr int kLucia = 0;
inline constexpr int kJason = 1;
uint64_t ProtagonistKey(int i);
const char* ProtagonistName(int i);

// Leonida's messages (Status text; refusals are logged as "soft swap refused: %s").
inline constexpr std::string_view kRefusedPrefix = "soft swap refused: ";
inline constexpr std::string_view kBusy = "busy, try again";                          // R0, R11 / R12
inline constexpr std::string_view kAlreadyOn = "already on (switch it off first)";    // R1
inline constexpr std::string_view kNoPlayerPed = "no player ped";                     // R2
inline constexpr std::string_view kChangeModelFirst = "change model first (you are Jason / Lucia)";  // R3
inline constexpr std::string_view kAlreadyPlaysJason = "this model already plays Jason";  // R4, i = 0
inline constexpr std::string_view kAlreadyPlaysLucia = "this model already plays Lucia";  // R4, i = 1
inline constexpr std::string_view kBodyRenamed = "body renamed: restart the game";    // R5 (no VI-Patch on PC)
inline constexpr std::string_view kLuciaNotFound = "Lucia not found: change model from her";  // R7, i = 0
inline constexpr std::string_view kJasonNotFound = "Jason not found: change model from him";  // R7, i = 1
inline constexpr std::string_view kNotInModelMap = "model not in the game's model map";        // R8
inline constexpr std::string_view kWasNotOn = "off (was not on)";
// Port only: why a re-assertion or an undo leaves a field alone when the body changed in the map (ruling R20).
// Port only: a switch-on that expects a given body (the Soft swap page's Swap now) finds another model as the player.
inline constexpr std::string_view kNotTheChosenBody = "waiting for the chosen body";
inline constexpr std::string_view kBodyLeftTheMap = "the body is no longer in the game's model map";

// The memory the swap reads and writes. Fault-safe: a read that faults gives nullopt, a CAS that cannot be done
// gives false. The real one (ProcessMemory) checks writable, non-executable data pages.
struct GameMemory {
  virtual ~GameMemory() = default;
  virtual std::optional<uint64_t> Read(uintptr_t at, int width) = 0;  // width 4 or 8
  virtual bool IsWritableData(uintptr_t at, int width) = 0;
  // One aligned compare-and-swap: true only if `at` held `expected` and now holds `desired`.
  virtual bool Cas(uintptr_t at, int width, uint64_t expected, uint64_t desired) = 0;
};

// leonida-win (soft_swap_win.cpp). The real, fault-safe memory of this process: reads by ReadProcessMemory on the
// current process; IsWritableData by VirtualQuery (committed; PAGE_READWRITE or PAGE_WRITECOPY, no guard; the whole
// field in the region; not in any of `game.regions`, the image's executable sections); Cas by
// InterlockedCompareExchange(64), aligned only, re-checking IsWritableData first.
std::unique_ptr<GameMemory> ProcessMemory(const GameImage& game);

// Which map row a field is: T1 (the map slot), T2 (info +0x60), or anything else (no swap-specific check).
enum class FieldKind { kOther, kMapSlot, kInfoKey };

// One field write: `at` holds `old_value` (u32 or u64) and gets `new_value`. `what` is Leonida's log text,
// "map slot %x: %x -> %x" or "info %x +0x60: %x -> %x"; the part before ": " names the field in later lines.
struct FieldWrite {
  uintptr_t at = 0;
  int width = 0;
  uint64_t old_value = 0;
  uint64_t new_value = 0;
  std::string what;
  FieldKind kind = FieldKind::kOther;
};

// Checks a field before a re-assertion or an undo: returns a reason to leave it alone ("" = go on). It may move
// `field.at` to where the field lives now (the map slot, when the game regrew the bucket's value array).
using FieldCheck = std::function<std::string(FieldWrite& field)>;

// The undo journal of one swap. Not thread-safe by itself (SoftSwap locks).
class Journal {
 public:
  // All or nothing: every field is aligned and writable data first, then each is CAS'd old -> new in order. If one
  // fails, the ones already written are put back (reverse order, CAS new -> old), `why` gets the reason and the
  // journal stays empty. Refused if the journal is not empty. Logs "soft swap ON: <what>" per field.
  // A put-back that fails (the game changed that field in between) leaves our value there: logged, not journaled.
  bool Apply(GameMemory& mem, std::span<const FieldWrite> writes, std::string* why, const LogFn& log = {});
  // Ruling R8: puts each field back to our value, in order, but only from its journaled original (CAS old -> new).
  // A field that holds our value is left as is; a third value is left alone and logged once. Returns "" when every
  // field holds our value afterwards, else what is wrong (for Status).
  std::string Reassert(GameMemory& mem, const LogFn& log = {}, const FieldCheck& check = {});
  // Reverse order, CAS new -> old. A field that no longer holds our value is left alone and logged (if it already
  // holds the old value, it counts as restored). Needs nothing but `mem`: no natives, no script tick. Empties the
  // journal. Returns the fields restored.
  size_t Undo(GameMemory& mem, const LogFn& log = {}, const FieldCheck& check = {});
  // Forgets every field without writing anything.
  void Clear();
  bool empty() const { return fields_.empty(); }
  std::span<const FieldWrite> fields() const { return fields_; }

 private:
  std::vector<FieldWrite> fields_;
  std::vector<bool> reported_;  // R8: a third value is logged once per field
};

// The targets, as absolute addresses (image base + the data offset of each Addresses load). Ruling R1.
struct SwapTargets {
  std::optional<uintptr_t> model_map;          // the map: bucket b at +0x58 * b
  std::optional<uintptr_t> model_map_count;    // u32 bucket count
  std::optional<uintptr_t> model_info_table;   // pointer to the info pointers
  std::optional<uintptr_t> model_info_bits;    // pointer to the validity bitset
  std::optional<uintptr_t> model_info_stride;  // u32 stride of the table
  std::optional<uintptr_t> local_player;       // pointer to the player's ped (0 when there is none)
};
// Each Addresses field through RipTarget(regions, field, sig::kSoftSwapRipDispAt, sig::kSoftSwapRipLen) + base.
SwapTargets TargetsFrom(const Addresses& a, std::span<const ScanRegion> regions, uintptr_t base);

// The game's map lookup (Xbox model_by_hash, map "On Xbox 1.0.2.1"), as data reads.
struct MapSlot {
  uintptr_t bucket = 0;  // map + 0x58 * (key % count)
  uintptr_t slot = 0;    // &values[k]: T1's address for the protagonist's key
  uint32_t value = 0;
};
// nullopt for key 0, count 0, a missing key or any failed read. Ignores the second list (see BodyNotReady).
std::optional<MapSlot> FindMapSlot(GameMemory& mem, const SwapTargets& t, uint64_t key);
// The model info of a map value: index = value & 0x3fffff (0x3fffff = none), its bit in the bitset, then
// *(table + index * stride). nullopt if any of it is missing or 0.
std::optional<uintptr_t> ModelInfo(GameMemory& mem, const SwapTargets& t, uint32_t value);
// Ruling R12: "" when the body's index (value & 0x3fffff) is in neither second list (bucket +0x2c count, +0x30 u32
// array, entries masked 0x3fffff) of the protagonist's bucket nor of the body's own bucket, and the value resolves
// to an info; else kBusy. Resolving is no substitute for "not pending": pending entries resolve.
std::string BodyNotReady(GameMemory& mem, const SwapTargets& t, uintptr_t protagonist_bucket,
                         uintptr_t body_bucket, uint32_t body_value);

// Lucia's and Jason's real model infos (0 = not resolved), read through the map before any T1 write (R13).
struct ProtagonistInfos {
  uintptr_t info[2] = {0, 0};
};
// The other protagonist's swap while it is on: R4 compares bodies; its journaled real infos are used, since its
// own T1 already points its slot at its body.
struct OtherSwap {
  uintptr_t body_info = 0;
  ProtagonistInfos real;
};

struct PlanResult {
  std::vector<FieldWrite> writes;  // T1 then T2, the map's order
  std::string error;               // "" = OK, else "soft swap refused: <reason>"
  std::string reason;              // the bare reason (Leonida's Status text)
  // What the swap keeps (valid when error is empty).
  uint64_t body_key = 0;
  uint32_t body_value = 0;
  uintptr_t body_info = 0;
  uintptr_t protagonist_bucket = 0;
  uintptr_t body_bucket = 0;
  ProtagonistInfos real;
};

// The writes for "protagonist i plays as the player's current body", read from live data as the map says. The body
// is [[local_player] + 0x20], the player's body after Model Changer's play-as (ruling R9): Leonida reads no picked
// key, so none is taken here. Checks, in Leonida's order: every target resolved ("<target> not found"); a player
// ped (R0 kBusy); R2; R3; R4 (if `other`); R5; R7; R8 (and the body's map value must resolve to this very body);
// R12. R1 (already on) is the caller's (SoftSwap). Reads only; writes nothing.
PlanResult PlanSwap(GameMemory& mem, const SwapTargets& t, int protagonist, const OtherSwap* other = nullptr);

// SoftSwap's check before a re-assertion (`reassert`) or an undo of one of `plan`'s fields, by its kind:
//  - kMapSlot (T1): the protagonist's slot is found again and `f.at` follows it; before a re-assertion also R12;
//  - kInfoKey (T2): not a protagonist's real info (R13's undo guard), and the body's key still leads to this info;
//  - kOther: no check.
// Returns a reason to leave the field alone, "" to go on.
std::string CheckField(GameMemory& mem, const SwapTargets& t, int protagonist, const PlanResult& plan, FieldWrite& f,
                       bool reassert);

// The two swaps (Lucia, Jason) and the memory they go through: Leonida's records 0x136450 + 0x48 * i, without the
// menu. Every method locks; none calls a native.
class SoftSwap {
 public:
  // Sets the memory and the targets. Ignored (returns false) while a swap is on, so an undo always goes through the
  // memory its writes went through.
  bool Attach(std::shared_ptr<GameMemory> mem, const SwapTargets& t);
  // Switch on (Leonida's pending 9): R1, PlanSwap, then Journal::Apply. Returns the Status text: "ON for Lucia: now
  // load a save" or the refusal's reason (logged "soft swap refused: %s").
  // `expect_body` (optional): the model key the body must have; another body is refused (kNotTheChosenBody) after
  // PlanSwap and before any write. The Soft swap page passes the chosen key, since its play-as may not have shown in
  // [[local_player]+0x20] yet.
  std::string SwitchOn(int protagonist, const LogFn& log, std::optional<uint64_t> expect_body = std::nullopt);
  // Switch off (pending 10, menu 0x60235): undo, then "Lucia off (load your save)", or "Lucia off: N field(s) left
  // (restart the game)" when some field could not be put back; kWasNotOn if it was not on.
  std::string SwitchOff(int protagonist, const LogFn& log);
  // Feature tick (ruling R8): re-asserts each swap that is on. Skipped while there is no player ped (R14). T1 is
  // re-written only while its slot is found, the body's key still has the journaled value leading to the journaled
  // info, and the body is ready (R12); T2 only while the body is still in the map at that info. Returns "" when every
  // field holds, else what is wrong.
  std::string Tick(const LogFn& log);
  // Unload / reload (menu 0xf06-0xf53): undoes every swap that is on. No natives, any thread.
  void UndoAll(const LogFn& log) noexcept;
  // CoreStop: UndoAll and detach from the memory in one locked step, so no switch-on can write after the undo
  // (SwitchOn is then refused: "game memory not found"). Attach again to use it.
  void Shutdown(const LogFn& log) noexcept;
  bool active(int protagonist) const;
  // The body model the swap keeps (the active record's plan.body_key); empty when the swap is off. The page requests
  // and releases it through natives; this class calls none.
  std::optional<uint64_t> body_key(int protagonist) const;
  // In-game fix 1: what the game built the player from, for the log. While the swap is on, reads (never writes) the
  // player's body info [[local_player]+0x20], its +0x60 key and the protagonist's map slot value, and names the info:
  // "Lucia's own" / "Jason's own" (the journaled real info), "the body", "none" (no ped) or "other". Returns
  // "soft swap watch: player info <hex> (<name>) key <hex>, Lucia's slot <hex>" only when that tuple differs from the
  // last one returned, else "". A failed read shows as "?". Reset at switch-on and switch-off.
  std::string Watch(int protagonist);
  // In-game fix 2 (keep look): while the swap is on, true when the player's body info [[local_player]+0x20] is the
  // swap's body (plan.body_info), false for Lucia's own, another or no info. nullopt when the swap is off or a read
  // failed. Read-only, never throws, no natives.
  std::optional<bool> PlayerIsBody(int protagonist) const;
  // The Status text for protagonist i: the last Tick's problem if any, else the last switch on / off text.
  std::string status(int protagonist) const;

 private:
  struct Record {
    bool active = false;
    Journal journal;
    PlanResult plan;
    std::string status;       // the last switch on / off text
    std::string tick_status;  // the last Tick's problem ("" = every field holds)
    std::string last_watch;   // the last Watch line returned ("" = none yet)
  };
  FieldCheck CheckFor(int protagonist, bool reassert);
  size_t UndoLocked(int protagonist, const LogFn& log);

  mutable std::mutex mu_;
  std::shared_ptr<GameMemory> mem_;
  SwapTargets targets_;
  Record rec_[2];
};

// The process-wide swap that the Soft swap page drives (ruling R5; Task 4 attaches the memory and the targets).
SoftSwap& ProcessSwap();
// leonida-win (soft_swap_win.cpp). CoreStop and reload: ProcessSwap().Shutdown, logging into `log`: undoes the swap
// through the memory it was applied with, then detaches it. No natives, any thread; logs "soft swap: menu reload /
// unload, undoing it" when something was on.
void UndoSoftSwapOnStop(const LogFile& log) noexcept;

}  // namespace leonida::features::soft_swap
