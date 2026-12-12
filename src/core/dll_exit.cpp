// SPDX-License-Identifier: GPL-3.0-or-later
#include "dll_exit.h"

#include <windows.h>

#include "input.h"
#include "overlay.h"

namespace leonida {

void CoreDllMain(unsigned long reason, void* reserved) noexcept {
  // DllMain runs before the CRT destroys the DLL's globals on detach, so this is in time. The threads were
  // ended by Windows before any DLL_PROCESS_DETACH; detaching only closes their handles (no join, no wait).
  if (reason != DLL_PROCESS_DETACH || reserved == nullptr) return;
  LeaveOverlayThreadAtProcessExit();
  LeaveInputThreadAtProcessExit();
}

}  // namespace leonida
