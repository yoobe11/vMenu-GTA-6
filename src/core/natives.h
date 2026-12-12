// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <bit>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <string>
#include <type_traits>
#include <unordered_map>

#include "native_queue.h"

namespace leonida {

// Native hashes used by the core itself (docs/leonida-features.md Part B).
inline constexpr uint64_t kPlayerPedId = 0x6471F11FF69D8A77;      // argc 0, returns a 16-byte handle
inline constexpr uint64_t kGetEntityCoords = 0x6C660BB25792A0F9;  // argc 3 (handle, alive), returns a vector
inline constexpr uint64_t kDisableControlAction = 0xF863094301664992;  // (pad 0, control hash, true)

// The context every Xbox native handler takes in rcx (Worldsmith's Ctx, Leonida's invoker):
// [+0] args, [+8] ret, [+0x10] argc, [+0x14] retc. Worldsmith passes retc = 4 and so do we.
struct NativeCtx {
  uint64_t* args;
  uint64_t* ret;
  int32_t argc;
  int32_t retc;
};
static_assert(offsetof(NativeCtx, argc) == 0x10 && offsetof(NativeCtx, retc) == 0x14 && sizeof(NativeCtx) == 0x18);

using NativeHandler = void (*)(NativeCtx*);

// Entity handles are 16 bytes on this build and take two argument slots (Part B).
struct EntityHandle {
  uint64_t lo = 0;
  uint64_t hi = 0;
  bool operator==(const EntityHandle&) const = default;
};

// A vector packs into two slots: x | y << 32, then z (Worldsmith's v3 / to_v3).
struct Vector3 {
  float x = 0, y = 0, z = 0;
};

// 8-byte argument slots, packed in call order.
class NativeArgs {
 public:
  static constexpr size_t kSlots = 32;

  template <class T>
  void Push(T v) {
    if constexpr (std::is_same_v<T, EntityHandle>) {
      Put(v.lo);
      Put(v.hi);
    } else if constexpr (std::is_same_v<T, Vector3>) {
      Put(uint64_t{std::bit_cast<uint32_t>(v.x)} | (uint64_t{std::bit_cast<uint32_t>(v.y)} << 32));
      Put(uint64_t{std::bit_cast<uint32_t>(v.z)});
    } else if constexpr (std::is_same_v<T, bool>) {
      Put(v ? 1u : 0u);
    } else if constexpr (std::is_same_v<T, float>) {
      Put(uint64_t{std::bit_cast<uint32_t>(v)});
    } else if constexpr (std::is_enum_v<T>) {
      Push(static_cast<std::underlying_type_t<T>>(v));
    } else if constexpr (std::is_integral_v<T>) {
      // Signed values are sign-extended to 64 bits, unsigned zero-extended.
      Put(static_cast<uint64_t>(static_cast<std::conditional_t<std::is_signed_v<T>, int64_t, uint64_t>>(v)));
    } else if constexpr (std::is_pointer_v<T>) {
      Put(reinterpret_cast<uint64_t>(v));
    } else {
      static_assert(sizeof(T) == 0, "unsupported native argument type");
    }
  }

  const uint64_t* slots() const { return slots_; }
  uint64_t* slots() { return slots_; }
  int32_t count() const { return count_; }
  bool overflow() const { return overflow_; }

 private:
  void Put(uint64_t v) {
    if (count_ >= static_cast<int32_t>(kSlots)) {
      overflow_ = true;
      return;
    }
    slots_[count_++] = v;
  }
  uint64_t slots_[kSlots] = {};
  int32_t count_ = 0;
  bool overflow_ = false;
};

// The hash -> handler table Invoke calls through. Set once before the script hook goes live.
void SetNativeTable(std::unordered_map<uint64_t, NativeHandler> table);
void ClearNativeTable();

namespace detail {
inline constexpr size_t kRetSlots = 16;
// Checks the thread, looks the hash up and calls the handler. False (and a log line) if the call
// was refused: off the script thread, unknown hash (logged once per hash), or too many argument slots.
bool CallNative(uint64_t hash, NativeArgs& args, uint64_t (&ret)[kRetSlots]) noexcept;

template <class R>
R FromRet(const uint64_t (&ret)[kRetSlots]) {
  if constexpr (std::is_same_v<R, EntityHandle>) {
    return {ret[0], ret[1]};
  } else if constexpr (std::is_same_v<R, Vector3>) {
    return {std::bit_cast<float>(static_cast<uint32_t>(ret[0])), std::bit_cast<float>(static_cast<uint32_t>(ret[0] >> 32)),
            std::bit_cast<float>(static_cast<uint32_t>(ret[1]))};
  } else if constexpr (std::is_same_v<R, bool>) {
    // Only the low byte: a bool handler sets al and leaves the rest of the slot as it was
    // (Worldsmith: `r[0] & 0xff != 0`, e.g. swap.rs yes()).
    return (ret[0] & 0xff) != 0;
  } else if constexpr (std::is_same_v<R, float>) {
    return std::bit_cast<float>(static_cast<uint32_t>(ret[0]));
  } else if constexpr (std::is_integral_v<R> || std::is_enum_v<R>) {
    return static_cast<R>(ret[0]);
  } else {
    static_assert(sizeof(R) == 0, "unsupported native return type");
  }
}
}  // namespace detail

// Calls a native by hash. Only on the script thread, from inside Pump: anywhere else it asserts in
// debug builds, and in release logs and returns R{} without calling the game. The handlers take
// the native lock themselves (each calls the lock-enter helper and tail-jumps to lock-leave), so
// Invoke takes no lock of its own. Pump runs before the hooked handler takes the lock (see
// script_gate.h), so nothing depends on the lock being re-entrant.
template <class R = void, class... A>
R Invoke(uint64_t hash, A... args) {
  assert(InScriptPump() && "Invoke called off the script thread");
  NativeArgs packed;
  (packed.Push(args), ...);
  uint64_t ret[detail::kRetSlots] = {};
  const bool ok = detail::CallNative(hash, packed, ret);
  if constexpr (std::is_void_v<R>) {
    (void)ok;
  } else {
    if (!ok) return R{};
    return detail::FromRet<R>(ret);
  }
}

// "player ped <lo>:<hi> at <x> <y> <z>" (handle halves in hex, coordinates with 2 decimals).
std::string FormatPlayerPedLine(EntityHandle ped, Vector3 at);

}  // namespace leonida
