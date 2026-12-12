// SPDX-License-Identifier: GPL-3.0-or-later
#include "core_stop.h"

namespace leonida {

bool StopInOrder(HookRegistry& hooks, const StopSteps& steps) {
  // A failure here is not final: RemoveAll below tries the remover again, and reports it.
  hooks.Remove(kOverlayHook);
  hooks.Remove(kInputHook);
  if (steps.reset) steps.reset();
  if (!hooks.RemoveAll()) return false;
  if (steps.forget) steps.forget();
  return true;
}

}  // namespace leonida
