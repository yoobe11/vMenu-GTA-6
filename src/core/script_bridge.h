// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <mutex>

#include "addresses.h"
#include "game.h"
#include "hooks.h"
#include "log.h"

namespace leonida {

// HOOK_SCRIPT: builds the native hash -> handler map from the game's .pdata, then re-points the
// PLAYER_PED_ID handler's call to the native lock enter (handler+0x1a) at gate::Detour, which runs
// Pump() on the script thread and THEN calls the lock enter (so jobs run without this frame holding
// the lock). The handler's entry is deliberately not hooked (no MinHook entry detour): Worldsmith
// hooks this same handler only if its first 8 bytes are the original prologue, so an entry detour
// by Leonida loaded first would stop Worldsmith from hooking. The call site leaves those bytes
// alone, so both chain in either load order. The first Pump of each core generation queues one
// proof job that logs "player ped <lo>:<hi> at <x> <y> <z>".
//
// Registers its remover in `hooks` (holding `mutex`) before patching. Returns true if the bridge is
// live; false (logged as "native bridge unavailable: ...") leaves the game unpatched, and the core
// keeps running without natives.
bool InstallScriptBridge(const LogFile& log, const GameImage& game, const Addresses& addrs, HookRegistry& hooks,
                         std::mutex& mutex);

}  // namespace leonida
