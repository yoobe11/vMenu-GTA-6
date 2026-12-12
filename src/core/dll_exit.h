// SPDX-License-Identifier: GPL-3.0-or-later
// The core's DllMain body (final review C1). The core keeps two std::thread globals (the overlay thread and the
// keyboard hook thread) that only CoreStop joins, and nothing calls CoreStop when the game quits. At process exit
// Windows has already ended those threads, then sends DLL_PROCESS_DETACH, and the static CRT destroys the DLL's
// globals; ~thread on a thread object that is still joinable calls std::terminate (fast fail 0xC0000409), so every
// normal quit would crash. Kept apart from core/main.cpp so tests/exit_probe.cpp runs exactly this body.
#pragma once

namespace leonida {

// Call from DllMain with its reason and lpReserved, under the loader lock: it never joins, waits, logs or loads.
// Only on DLL_PROCESS_DETACH with lpReserved != nullptr (the process is exiting; the other threads are gone) it lets
// go of both thread objects without a join. A FreeLibrary (lpReserved == nullptr, hot reload) changes nothing:
// CoreStop has joined both threads by then.
void CoreDllMain(unsigned long reason, void* reserved) noexcept;

}  // namespace leonida
