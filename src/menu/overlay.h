// SPDX-License-Identifier: GPL-3.0-or-later
// The menu's on-screen window: a click-through, topmost, no-activate layered window on its own
// thread, kept over the game window and drawn with MenuRenderer on a ~60 Hz timer (redrawn on a change or
// while something moves). No graphics-API hook (docs/worldsmith-architecture.md §6). Design follows
// Worldsmith's menu.rs.
#pragma once
#include <filesystem>
#include <mutex>

#include "hooks.h"
#include "log.h"

namespace leonida {

// Starts the overlay thread and registers its idempotent remover in `hooks` (holding `mutex`).
// On the overlay thread it reads <data_dir>\config\config.json (theme, Settings rows) and
// <data_dir>\lang\language.json (Task 9a; files at the v0.5b places are moved first), and lists the community
// files of <data_dir>\xml\ when an XML page opens (Task 9b, features/xml_community.h). False if
// already installed or the window could not be created (logged; nothing stays registered).
bool InstallMenuOverlay(const LogFile& log, const std::filesystem::path& data_dir, HookRegistry& hooks,
                        std::mutex& mutex);

// True while the menu window is on screen: open, the game window in front, and the game says it is
// safe to draw (no cutscene, fade or player switch). Any thread. Input suppression follows this, so
// a hidden menu never locks the player out.
bool MenuVisible();

// Script thread, once per tick (after InputTick, before Pump). While the menu is open it queues a
// job that asks the game whether it is safe to draw (no cutscene, fade or player switch).
void MenuOverlayTick() noexcept;

// The overlay window (an HWND) from its creation until its thread leaves the message loop, else nullptr. Any
// thread; for tests, which must not find the window by its class name (another process may have one).
void* MenuOverlayWindow();

// Process exit only (core/dll_exit.h): the overlay thread has already been ended by Windows. Lets go of its
// std::thread without a join, so the CRT's teardown does not call std::terminate. Loader-lock safe.
void LeaveOverlayThreadAtProcessExit() noexcept;

}  // namespace leonida
