// SPDX-License-Identifier: GPL-3.0-or-later
#include "callsite_hook.h"

#define NOMINMAX
#include <windows.h>

#include <atomic>
#include <cstring>
#include <optional>

#include "code_patch.h"

namespace leonida {

namespace {
constexpr size_t kStubTarget = 8;  // the 8-byte jump target, naturally aligned for atomic stores

void StoreStubTarget(uintptr_t stub, uintptr_t target) {
  DWORD old = 0;
  VirtualProtect(reinterpret_cast<void*>(stub), 0x1000, PAGE_EXECUTE_READWRITE, &old);
  reinterpret_cast<std::atomic<uint64_t>*>(stub + kStubTarget)->store(target);
  VirtualProtect(reinterpret_cast<void*>(stub), 0x1000, PAGE_EXECUTE_READ, &old);
  FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void*>(stub), 16);
}

// One CAS over the whole block: CasCode64 on a qword (`lo` only), CasCode128 on a 16-byte block.
bool CasBlock(const CodeBlock& block, const Code128& expected, const Code128& desired) {
  if (block.size == 8) return CasCode64(block.at, expected.lo, desired.lo);
  return block.size == 16 && CasCode128(block.at, expected, desired);
}
}  // namespace

bool CallSiteHook::Install(uintptr_t site, const void* detour, std::string* err,
                           std::atomic<uintptr_t>* publish_previous) {
  auto fail = [err](const char* why) {
    if (err) *err = why;
    return false;
  };
  if (installed_) return fail("already installed");
  const uint8_t* p = reinterpret_cast<const uint8_t*>(site);
  if (p[0] != 0xE8) return fail("not an E8 call");
  const std::optional<CodeBlock> block = Rel32Block(site);
  if (!block) return fail("the call's rel32 does not fit one aligned 8- or 16-byte block");

  const uintptr_t stub = AllocNear(site);
  if (!stub) return fail("no memory within rel32 reach of the call site");
  if (!Reachable(site + 5, stub)) {
    VirtualFree(reinterpret_cast<void*>(stub), 0, MEM_RELEASE);
    return fail("stub out of rel32 reach");
  }
  // jmp [rip+2]; int3 int3; dq detour
  uint8_t code[16] = {0xFF, 0x25, 0x02, 0x00, 0x00, 0x00, 0xCC, 0xCC};
  const uint64_t to = reinterpret_cast<uintptr_t>(detour);
  std::memcpy(code + kStubTarget, &to, 8);
  std::memcpy(reinterpret_cast<void*>(stub), code, sizeof code);
  SealCode(stub, 0x1000, sizeof code);

  // Only the block's own bytes are read; a qword block leaves `hi` zero (CasBlock ignores it).
  Code128 original;
  std::memcpy(&original, reinterpret_cast<const void*>(block->at), block->size);
  uint8_t bytes[16];
  std::memcpy(bytes, &original, sizeof bytes);
  // previous comes from the same block the CAS compares against, so a concurrent change to the
  // call fails the CAS instead of leaving previous_ stale.
  const size_t rel_at = site + 1 - block->at;
  int32_t rel;
  std::memcpy(&rel, bytes + rel_at, 4);
  const uintptr_t previous = site + 5 + static_cast<int64_t>(rel);
  const int32_t new_rel = static_cast<int32_t>(static_cast<int64_t>(stub) - static_cast<int64_t>(site + 5));
  std::memcpy(bytes + rel_at, &new_rel, 4);
  Code128 patched;
  std::memcpy(&patched, bytes, sizeof bytes);

  // Set the state before the store: from the store on, threads may already be in the detour,
  // which reads previous().
  site_ = site;
  stub_ = stub;
  previous_ = previous;
  block_ = *block;
  original_ = original;
  patched_ = patched;
  if (publish_previous) publish_previous->store(previous);
  if (!CasBlock(block_, original_, patched_)) {
    VirtualFree(reinterpret_cast<void*>(stub), 0, MEM_RELEASE);
    site_ = stub_ = previous_ = 0;
    block_ = {};
    return fail("the call site changed while patching it");
  }
  installed_ = true;
  return true;
}

CallSiteHook::Removed CallSiteHook::Remove() {
  if (!installed_) return Removed::NotInstalled;
  // 1. Nothing reaches the detour from here on, however the call site is left.
  StoreStubTarget(stub_, previous_);
  // 2. Put the original call back if it still points at our stub.
  const bool restored = CasBlock(block_, patched_, original_);
  installed_ = false;  // the stub page stays allocated on purpose: something may still jump to it
  return restored ? Removed::Restored : Removed::LeftChained;
}

}  // namespace leonida
