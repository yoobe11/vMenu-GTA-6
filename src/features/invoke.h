// SPDX-License-Identifier: GPL-3.0-or-later
// How features call natives. Everything goes through one replaceable invoker so the feature code
// can be tested with a fake one; the default is the core's detail::CallNative, which refuses (and
// logs) a call off the script thread or to a hash that is not in the Xbox native map.
#pragma once
#include <cstdint>
#include <optional>
#include <type_traits>

#include "natives.h"

namespace leonida::features {

using InvokerFn = bool (*)(uint64_t hash, NativeArgs& args, uint64_t (&ret)[detail::kRetSlots]) noexcept;

// nullptr restores the default (detail::CallNative). Tests only; set it before any job runs.
void SetInvoker(InvokerFn fn);
InvokerFn CurrentInvoker();

// Packs the arguments into 8-byte slots (16-byte entity handles take two) and calls the invoker.
// On a refused call it returns R{}.
template <class R = void, class... A>
R Call(uint64_t hash, A... args) {
  NativeArgs packed;
  (packed.Push(args), ...);
  uint64_t ret[detail::kRetSlots] = {};
  const bool ok = CurrentInvoker()(hash, packed, ret);
  if constexpr (std::is_void_v<R>) {
    (void)ok;
  } else {
    if (!ok) return R{};
    return detail::FromRet<R>(ret);
  }
}

// As Call, but a refused call is nullopt instead of R{}: for a read a row acts on, where R{} (a zero vector,
// a 0 count) would make it act on a wrong value.
template <class R, class... A>
std::optional<R> TryCall(uint64_t hash, A... args) {
  NativeArgs packed;
  (packed.Push(args), ...);
  uint64_t ret[detail::kRetSlots] = {};
  if (!CurrentInvoker()(hash, packed, ret)) return std::nullopt;
  return detail::FromRet<R>(ret);
}

inline bool IsNull(EntityHandle h) { return h.lo == 0 && h.hi == 0; }

// PLAYER_PED_ID; a null handle while there is no player (loading screen).
EntityHandle PlayerPed();

// GET_PLAYER_INDEX. A Player is a 32-bit int: only the low 32 bits of the return are kept, as Worldsmith's
// people.rs does (docs/worldsmith-architecture.md §4, final review M8).
uint64_t PlayerIndex();

}  // namespace leonida::features
