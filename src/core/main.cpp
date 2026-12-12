// SPDX-License-Identifier: GPL-3.0-or-later
// The hot-reloadable core: identifies the game, resolves addresses, and installs the script-thread
// native bridge (Task 5) and input (Task 6). Hooks register a remover in g_hooks (while holding g_mutex), which
// CoreStop and every failed CoreStart drain first.
#define LEONIDA_CORE_EXPORTS
#include <windows.h>
#include <intrin.h>

#include <cstdio>
#include <mutex>
#include <optional>

#include "addresses.h"
#include "build_info.h"
#include "core_stop.h"
#include "dll_exit.h"
#include "entity_pools.h"
#include "features.h"
#include "game.h"
#include "game_thread.h"
#include "hooks.h"
#include "host.h"
#include "input.h"
#include "inventory.h"
#include "log.h"
#include "logfmt.h"
#include "mod_shop.h"
#include "mod_shop_win.h"
#include "native_queue.h"
#include "overlay.h"
#include "pad_gate.h"
#include "player_model.h"
#include "script_bridge.h"
#include "script_task.h"
#include "soft_swap.h"
#include "spooner.h"
#include "version.h"

namespace {

std::mutex g_mutex;  // guards everything below; the script bridge holds it around g_hooks.Add
std::optional<leonida::LogFile> g_log;
leonida::HookRegistry g_hooks;
bool g_started = false;
bool g_starting = false;

enum class Outcome { Ok, Rejected, Failed };

void LogAddress(const leonida::LogFile& log, const char* name, std::optional<uintptr_t> rva, uintptr_t base) {
  log.Write(leonida::FormatAddressLine(name, rva, base));
}

bool SafeRead(uintptr_t addr, void* dst, size_t n) {
  SIZE_T got = 0;
  return ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<LPCVOID>(addr), dst, n, &got) && got == n;
}

std::string HexRva(uintptr_t v) {
  char buf[24];
  std::snprintf(buf, sizeof buf, "0x%llx", static_cast<unsigned long long>(v));
  return buf;
}

// Task 8s: the script-task port (Worldsmith's scriptspawn.rs) gets the game's PIN / UNPIN and fault-safe
// memory reads. Both signatures must have resolved and both entries must still look like the
// function entries they matched; otherwise the rows that need a script task stay greyed.
void InstallScriptTasks(const leonida::LogFile& log, const leonida::GameImage& game, const leonida::Addresses& a) {
  using namespace leonida::features;
  SetTaskEnv({});
  if (!a.task_pin || !a.task_unpin) {
    log.Write("script tasks unavailable: the PIN / UNPIN signatures did not resolve (Give all weapons stays greyed)");
    return;
  }
  // The start check (script_task.h CheckTaskFunctions): both entries unpatched, PIN's and UNPIN's
  // `mov edx, 2; call` land on the same helper, and UNPIN's call at +0x78 lands on the native lock
  // enter resolved above. Fault-safe reads; any mismatch leaves script tasks unavailable.
  uint8_t pin_head[task_check::kBytes] = {}, unpin_head[task_check::kBytes] = {};
  const bool read = *a.task_pin + sizeof pin_head <= game.size && *a.task_unpin + sizeof unpin_head <= game.size &&
                    SafeRead(game.base + *a.task_pin, pin_head, sizeof pin_head) &&
                    SafeRead(game.base + *a.task_unpin, unpin_head, sizeof unpin_head);
  const std::string why =
      read ? CheckTaskFunctions(pin_head, sizeof pin_head, *a.task_pin, unpin_head, sizeof unpin_head, *a.task_unpin,
                                a.native_lock_enter ? std::optional<uint64_t>(*a.native_lock_enter) : std::nullopt)
           : std::string("could not read PIN / UNPIN");
  if (!why.empty()) {
    log.Write("script tasks unavailable: " + why + " (PIN image+" + HexRva(*a.task_pin) + ", UNPIN image+" +
              HexRva(*a.task_unpin) + "); the rows that need them stay greyed");
    return;
  }
  using PinFn = void (*)(uint64_t*, uint64_t);
  using UnpinFn = void (*)(uint64_t*);
  using CallFn = uint64_t (*)(uint64_t);
  const auto pin = reinterpret_cast<PinFn>(game.base + *a.task_pin);
  const auto unpin = reinterpret_cast<UnpinFn>(game.base + *a.task_unpin);
  TaskEnv env;
  env.read = [](uint64_t at, void* dst, size_t n) { return SafeRead(static_cast<uintptr_t>(at), dst, n); };
  env.tls = [] { return static_cast<uint64_t>(__readgsqword(0x58)); };
  env.call = [](uint64_t fn, uint64_t arg) { return reinterpret_cast<CallFn>(fn)(arg); };
  env.pin = [pin](uint64_t* holder, uint64_t task) { pin(holder, task); };
  env.unpin = [unpin](uint64_t* holder) { unpin(holder); };
  env.image_lo = game.base;
  env.image_hi = game.base + game.size;
  SetTaskEnv(std::move(env));
  log.Write("script tasks: PIN image+" + HexRva(*a.task_pin) + ", UNPIN image+" + HexRva(*a.task_unpin));
}

Outcome StartImpl(const leonida::CoreHost* host) {
  using namespace leonida;
  if (!host || host->size < sizeof(CoreHost) || !host->log_dir) return Outcome::Rejected;
  {
    std::lock_guard lock(g_mutex);
    if (g_started || g_starting) return Outcome::Rejected;
    g_starting = true;
  }
  const LogFile log(host->log_dir);
  log.Write("yoobe-core " + BuildVersionText() + " starting");

  // Not under g_mutex: this may wait for the game image.
  auto game = FindGame(log, host->game_wait_ms);
  if (!game) {
    log.Write(FormatNotSupportedLine(""));
    return Outcome::Failed;
  }
  log.Write(FormatGameBuildLine(game->build, game->base));
  if (!IsSupportedBuild(game->build)) {
    log.Write(FormatNotSupportedLine(game->build));
    return Outcome::Failed;
  }
  log.Write(FormatGateLine(game->build));

  const Addresses a = ResolveAllRegions(game->regions);
  LogAddress(log, "script_tick", a.script_tick, game->base);
  LogAddress(log, "pad_button", a.pad_button, game->base);
  LogAddress(log, "pad_trigger", a.pad_trigger, game->base);
  LogAddress(log, "pad_stick", a.pad_stick, game->base);
  LogAddress(log, "native_lock_enter", a.native_lock_enter, game->base);
  LogAddress(log, "native_lock_leave", a.native_lock_leave, game->base);
  LogAddress(log, "task_pin", a.task_pin, game->base);
  LogAddress(log, "task_unpin", a.task_unpin, game->base);
  // Soft swap (docs/soft-swap-map.md "On Xbox 1.0.2.1"): each is the game's own RIP-relative load of the target.
  LogAddress(log, "model_map", a.model_map, game->base);
  LogAddress(log, "model_map_count", a.model_map_count, game->base);
  LogAddress(log, "model_info_table", a.model_info_table, game->base);
  LogAddress(log, "model_info_bits", a.model_info_bits, game->base);
  LogAddress(log, "model_info_stride", a.model_info_stride, game->base);
  LogAddress(log, "local_player", a.local_player, game->base);
  // Mask checks (docs/character-mask-map.md section 1): the appearance lookup's three loads and the kit table's.
  LogAddress(log, "appearance_stride", a.appearance_stride, game->base);
  LogAddress(log, "appearance_map", a.appearance_map, game->base);
  LogAddress(log, "appearance_pool", a.appearance_pool, game->base);
  LogAddress(log, "kit_table", a.kit_table, game->base);
  // Before the menus are built (they read ProcessSoftSwapPage): the process-wide swap gets the real, fault-safe
  // memory and the data targets. A target not found leaves Lucia's toggle greyed with the reason naming it.
  {
    namespace ss = leonida::features::soft_swap;
    namespace mp = leonida::features::mask_probe;
    const std::shared_ptr<ss::GameMemory> memory = ss::ProcessMemory(*game);
    const ss::SwapTargets swap_targets = ss::TargetsFrom(a, game->regions, game->base);
    const std::string why = leonida::features::AttachProcessSoftSwap(memory, swap_targets);
    log.Write(why.empty() ? std::string("soft swap: every target found; Lucia's toggle is live")
                          : "soft swap unavailable: " + why);
    // The mask checks (read-only; Player Model Menu > Soft swap > Mask checks): the same fault-safe reads.
    const mp::MaskTargets mask_targets = mp::TargetsFrom(a, game->regions, game->base);
    mp::ProcessProbe().Attach(memory, swap_targets, mask_targets);
    const std::string missing = mp::MissingTargets(mask_targets);
    log.Write(missing.empty() ? std::string("mask check: every target found; the checks are live")
                              : "mask check: " + missing);
  }
  // Entity pools (docs/ws-phase1-plumbing-map.md section 2; read only): the shared pool walks and handle lookups.
  // A target not found greys only what needs it (vehicles, peds and objects need entity_pools; FromId needs
  // ENTITY_FROM_ID; peds fall back to ped_pool).
  {
    namespace pl = leonida::pools;
    LogAddress(log, "entity_from_id", a.entity_from_id, game->base);
    LogAddress(log, "ped_pool", a.ped_pool, game->base);
    LogAddress(log, "entity_pool_records", a.entity_pool_records, game->base);
    const pl::Targets pt = pl::TargetsFrom(a, game->regions, game->base);
    pl::ProcessPools().Attach(pl::ProcessPoolSource(*game, a), pt);
    log.Write(std::string("entity pools: vehicles, peds, objects ") +
              (pt.entity_pools ? "readable" : "greyed: missed entity_pools") + "; ENTITY_FROM_ID " +
              (a.entity_from_id ? "found" : "missed"));
  }
  // Mod shop (docs/mod-shop-map.md): before the menus are built (they read ProcessShop().Unavailable). A target not
  // found ("missed <name>") greys only the rows that need it.
  {
    namespace ms = leonida::features::mod_shop;
    for (const auto& [name, field] :
         std::initializer_list<std::pair<const char*, std::optional<uintptr_t>>>{
             {"item_component", a.item_component}, {"item_install", a.item_install},
          {"item_remove_slot", a.item_remove_slot}, {"look_rebuild", a.look_rebuild}, {"entity_handle", a.entity_handle},
          {"item_registry", a.item_registry}, {"item_pool", a.item_pool}, {"paint_registry", a.paint_registry},
          {"entity_pools", a.entity_pools}, {"vt_appearance", a.vt_appearance}, {"vt_catalog1", a.vt_catalog1},
          {"vt_catalog2", a.vt_catalog2}, {"vt_decal", a.vt_decal}, {"vt_modset", a.vt_modset},
          {"vt_kit", a.vt_kit}})
      LogAddress(log, name, field, game->base);
    const ms::Targets t =
        ms::TargetsFrom(a, game->regions, game->base, [&log](std::string_view s) { log.Write(std::string(s)); });
    ms::ProcessShop().Attach(ms::ProcessGame(*game, a), t, [](std::string_view s) { leonida::NativeLog(s); });
    const std::string parts = ms::ProcessShop().Unavailable(ms::Need::Parts);
    const std::string paint = ms::ProcessShop().Unavailable(ms::Need::Paint);
    log.Write("mod shop: parts (Customize, Wheel design, Wraps & liveries) " + (parts.empty() ? "live" : "greyed: " + parts) +
              "; paint (Colour, Finish, Rainbow, Respray colours) " + (paint.empty() ? "live" : "greyed: " + paint) +
              "; changes are live only (no inventory write)");
  }
  // Before the bridge and the menu: the menus read ScriptTasksAvailable() when they are built.
  InstallScriptTasks(log, *game, a);
  // Task 8d: spawn-journal.txt beside loader.log (Worldsmith's spawn.rs journal, a crash-diagnosis log).
  leonida::features::SetSpawnJournalPath(log.path().parent_path() / L"spawn-journal.txt");

  // Not under g_mutex (it takes it around g_hooks.Add). A missing bridge is logged and the core
  // still starts: everything else keeps working, natives just do not run.
  if (InstallScriptBridge(log, *game, a, g_hooks, g_mutex)) {
    // Input is driven from the bridge's tick, so it is only worth installing with the bridge live.
    const std::filesystem::path data_dir = host->data_dir ? host->data_dir : host->log_dir;
    // Task 1c: the pad gate's call sites, found in the executable regions; input drives it while the menu is open.
    pad_gate::InstallPadGate(log, game->base, game->regions, a);
    if (InstallInput(log, data_dir, g_hooks, g_mutex)) InstallMenuOverlay(log, data_dir, g_hooks, g_mutex);
  }
  // The game-thread probe (docs/ws-phase1-plumbing-map.md section 1), independent of the bridge: the three calls into
  // the game-thread function are re-pointed at a log-only detour. Not under g_mutex (it takes it around g_hooks.Add).
  // A site not found or changed is logged ("missed game_thread_site <n>: ...") and skipped; the queue stays closed.
  LogAddress(log, "game_thread_fn", a.game_thread_fn, game->base);
  LogAddress(log, "game_thread_site1", a.game_thread_site1, game->base);
  LogAddress(log, "game_thread_site2", a.game_thread_site2, game->base);
  LogAddress(log, "game_thread_site3", a.game_thread_site3, game->base);
  game_thread::InstallGameThread(log, game->base, a, g_hooks, g_mutex);
  // Inventory transactions (docs/ws-phase1-plumbing-map.md section 3): resolved and logged only. They change saved
  // progress, so no menu row calls them (nothing calls inventory::ProcessInventory in phase 1); every saved-progress
  // row stays greyed. INV_SUBMIT_TXN's entry is among the WorldsmithRanges the game-thread sites avoid.
  {
    namespace inv = leonida::inventory;
    for (const auto& [name, field] : std::initializer_list<std::pair<const char*, std::optional<uintptr_t>>>{
             {"inventory_get", a.inventory_get}, {"inv_begin_txn", a.inv_begin_txn}, {"inv_op_init", a.inv_op_init},
             {"inv_txn_add", a.inv_txn_add}, {"inv_op_drop", a.inv_op_drop}, {"inv_submit_txn", a.inv_submit_txn},
             {"inv_txn_remove", a.inv_txn_remove}, {"inv_add_items_checked", a.inv_add_items_checked},
             {"inv_no_txn", a.inv_no_txn}, {"item_def", a.item_def}, {"item_db", a.item_db},
             {"money_cash_now", a.money_cash_now}, {"money_bank_now", a.money_bank_now}})
      LogAddress(log, name, field, game->base);
    log.Write(inv::StartupLine(inv::TargetsFrom(a, game->regions, game->base)));
  }

  std::lock_guard lock(g_mutex);
  g_log.emplace(log);
  g_started = true;
  g_starting = false;
  return Outcome::Ok;
}

// Undoes a soft swap that is on (Player Model Menu > Soft swap) into the loader log and detaches the swap from the
// game's memory, in one locked step (SoftSwap::Shutdown): a switch-on still queued (a bridge that did not come out)
// is then refused by SwitchOn (no memory) and cannot write after the undo. No natives, any thread; never throws.
// Without g_log (a core that never started) the undo still runs, unlogged.
void UndoSoftSwap() noexcept {
  namespace ss = leonida::features::soft_swap;
  try {
    if (g_log)
      ss::UndoSoftSwapOnStop(*g_log);
    else
      ss::ProcessSwap().Shutdown({});
  } catch (...) {
  }
}

// Best-effort: never throws. Uses g_log if set, else a log built from the host's log_dir.
void NoteError(const leonida::CoreHost* host, const char* what) noexcept {
  try {
    if (g_log) {
      g_log->Write(what);
    } else if (host && host->size >= sizeof(leonida::CoreHost) && host->log_dir) {
      leonida::LogFile(host->log_dir).Write(what);
    }
  } catch (...) {
  }
}

}  // namespace

// Final review C1: at process exit nothing calls CoreStop, so the threads it would join must not crash the CRT's
// teardown (core/dll_exit.h). Nothing else here: this runs under the loader lock.
BOOL APIENTRY DllMain(HMODULE, DWORD reason, LPVOID reserved) {
  leonida::CoreDllMain(reason, reserved);
  return TRUE;
}

LEONIDA_API bool CoreStart(const leonida::CoreHost* host) noexcept {
  Outcome out = Outcome::Failed;
  try {
    out = StartImpl(host);
  } catch (...) {
    NoteError(host, "CoreStart threw an exception; starting aborted");
  }
  if (out == Outcome::Failed) {
    // Contract: a false return leaves nothing installed.
    try {
      std::lock_guard lock(g_mutex);
      if (!g_hooks.RemoveAll()) NoteError(host, "hook removal failed after a failed start");
      UndoSoftSwap();  // nothing can be on yet; the core is going away all the same
      leonida::features::SetTaskEnv({});
      leonida::features::SetSpawnJournalPath({});
      g_starting = false;
    } catch (...) {
      NoteError(host, "CoreStart cleanup threw an exception");
    }
  }
  return out == Outcome::Ok;
}

LEONIDA_API bool CoreStop() noexcept {
  try {
    std::lock_guard lock(g_mutex);
    leonida::StopSteps steps;
    // core/core_stop.h: the overlay and input are out first (final review M1), so no key press or settings load
    // can queue a change behind the reset. Then the game is put back as the menu found it (god mode, slow motion,
    // invisible...) while the script bridge still pumps. Natives only run there: if no Pump comes within 500 ms
    // (loading screen, no bridge) the reset is skipped and the job is dropped with the queue.
    // The count is the rows that had changed the game: "Hold the picked weather" (on by default) is
    // switched off too but counts only if it froze a weather (RowSpec::engaged).
    if (g_started) {
      steps.reset = [] {
        const bool reset = leonida::features::ResetFeaturesBeforeUnload(500);
        if (g_log) {
          g_log->Write(reset ? "features: " + std::to_string(leonida::features::LastResetRows()) +
                                   " row(s) switched off before unload"
                             : std::string("features: no script tick within 500 ms; toggles not reset before unload"));
        }
      };
    }
    // No Pump can run now: let the spooner's references go (a spawn still under way is journaled
    // "abandoned", not left as a crash marker) and drop every queued script-task step.
    steps.forget = [] {
      leonida::features::mod_shop::ProcessShop().Stop();  // joins the catalog reader (read only; it stops at once)
      leonida::features::ForgetScriptWork();
      leonida::features::SetTaskEnv({});
      leonida::features::SetSpawnJournalPath({});
    };
    const bool hooks_out = leonida::StopInOrder(g_hooks, steps);  // every hook out before the DLL can be unloaded
    // Soft swap: the core is going away (unload, or a hot reload, which runs this same CoreStop), so the swap is
    // undone here whatever came before: the reset above can be skipped (no script tick within 500 ms), and even with
    // a hook left in the core is replaced. Data writes only, no natives, this thread (the loader's).
    UndoSoftSwap();
    if (!hooks_out) {
      NoteError(nullptr, "hook removal failed in CoreStop; the core must stay loaded");
      return false;
    }
    if (g_log && g_started) NoteError(nullptr, "core stopped, 0 hooks left");  // a log failure must not leak the core
    g_started = false;
    g_starting = false;
    return true;
  } catch (...) {
    UndoSoftSwap();  // the swap never outlives a stop, even a failed one
    NoteError(nullptr, "CoreStop threw an exception; the core must stay loaded");
    return false;
  }
}
