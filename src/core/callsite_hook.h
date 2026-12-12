// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <atomic>
#include <cstdint>
#include <string>

#include "code_patch.h"

namespace leonida {

// Redirects one `E8 rel32` call instruction to `detour`, through a small stub page allocated
// within +-2 GiB of the site: the stub is `jmp [rip]` + an 8-byte target. This is the PS5 Leonida
// HOOK_SCRIPT technique (the loader re-points the rel32 of the PLAYER_PED_ID handler's lock call).
//
// It never touches the bytes around the call, so a detour another mod put on the same function's
// entry (Worldsmith patches the first 8 bytes of this very handler) is unaffected, in either load
// order. Whatever the call pointed at before (the real callee, or another hook) is previous(); the
// detour must call it.
//
// The rel32 must fit one 8- or 16-aligned block (Rel32Block): install and removal are single
// compare-and-swaps on that block (against the bytes read just before), InterlockedCompareExchange64
// on the 8-aligned qword when the rel32 fits one, else InterlockedCompareExchange128 on the
// 16-aligned block, so a thread executing the call never sees a torn displacement. Neither block
// ever crosses a cache line. A rel32 that fits neither is refused (Install fails, the bridge is
// reported unavailable). For PLAYER_PED_ID (handler 16-aligned) the block is the qword
// handler+0x18..0x1f; Worldsmith's 8-byte store covers handler+0..7 only, so the two patches never
// share bytes.
class CallSiteHook {
 public:
  CallSiteHook() = default;
  CallSiteHook(const CallSiteHook&) = delete;
  CallSiteHook& operator=(const CallSiteHook&) = delete;
  ~CallSiteHook() = default;  // deliberately does not remove: Remove() is explicit

  // False (with `err` set) if the site is not an E8, no stub memory is near, or the store failed.
  // `publish_previous`, if given, receives previous() before the call is re-pointed, so a detour
  // that reads it can never see it unset.
  bool Install(uintptr_t site, const void* detour, std::string* err,
               std::atomic<uintptr_t>* publish_previous = nullptr);

  enum class Removed {
    NotInstalled,  // nothing to do (also on every call after the first: idempotent)
    Restored,      // the call points at previous() again
    LeftChained,   // someone re-pointed the call after us; our stub now jumps straight to previous()
  };
  // Makes the stub a pass-through to previous() first (so nothing reaches `detour` any more, and
  // the stub page, which is intentionally never freed, never points into an unloaded DLL), then
  // restores the call if it still points at the stub. Callers must still wait for threads already
  // inside the detour.
  Removed Remove();

  bool installed() const { return installed_; }
  uintptr_t previous() const { return previous_; }
  uintptr_t stub() const { return stub_; }

 private:
  // The two 16-aligned Code128s first, so the layout needs no padding between members.
  Code128 original_;  // the block's bytes before the patch (a qword block uses `lo` only)
  Code128 patched_;
  CodeBlock block_;
  uintptr_t site_ = 0;
  uintptr_t stub_ = 0;
  uintptr_t previous_ = 0;
  bool installed_ = false;
};

}  // namespace leonida
