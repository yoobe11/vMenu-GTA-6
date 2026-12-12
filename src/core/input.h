// SPDX-License-Identifier: GPL-3.0-or-later
// HOOK_PAD: keyboard (GetAsyncKeyState + a low-level hook that swallows menu keys) and controller
// (XInput) input for the menu. Design follows Worldsmith (worldsmith by worldsmithh,
// GPL-3.0-or-later; docs/worldsmith-architecture.md §5).
#pragma once
#include <filesystem>
#include <mutex>

#include "hooks.h"
#include "keymap.h"
#include "log.h"

namespace leonida {

// Reads <data_dir>\settings.txt (missing: defaults; bad lines: logged, default kept), starts the
// keyboard hook thread and registers its remover in `hooks` (holding `mutex`). False if already
// installed. The hook failing is logged and not fatal: polling still works.
bool InstallInput(const LogFile& log, const std::filesystem::path& data_dir, HookRegistry& hooks, std::mutex& mutex);

// Script thread, once per tick from the call-site stub (before Pump). Polls at most every 15 ms,
// toggles the menu on Open / QuickCombo, and while the menu is on screen (MenuVisible) queues the per-frame
// DISABLE_CONTROL_ACTION job that Pump runs.
void InputTick() noexcept;

// The latest poll's edges (true for one poll after the press, or on a repeat). Not consuming, and
// it can be missed by a slow reader: other threads (the Task 7 overlay) must use TakePressed.
bool Pressed(Action a);

// Every edge since the previous call, as a bit mask (bit i = Action i); clears on read.
uint32_t TakePressed();

// LoadLibrary of a Windows DLL from System32 only (never the game's folder or the current directory). Null if
// it is not there. Used for XInput.
void* LoadSystemDll(const wchar_t* name);

// The menu's open state (Task 7 draws it; until then it is only logged).
bool MenuOpen();

// Process exit only (core/dll_exit.h): the keyboard hook thread has already been ended by Windows. Lets go of its
// std::thread without a join, so the CRT's teardown does not call std::terminate. Loader-lock safe.
void LeaveInputThreadAtProcessExit() noexcept;

}  // namespace leonida
