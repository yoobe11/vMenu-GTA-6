// SPDX-License-Identifier: GPL-3.0-or-later
// from worldsmith by worldsmithh (game.rs, esp.rs, spawn.rs, shape.rs, scriptthread.rs)
// The entity pools, the Windows side (leonida-win): the real game behind pools::Source. Reads are ReadProcessMemory
// (fault-safe from any thread); ENTITY_TO_SCRIPT_HANDLE (Worldsmith scriptthread.rs handle_of) and ENTITY_FROM_ID
// (shape.rs) are called at their signatures' addresses, each guarded: an access violation inside the game function
// gives nothing instead of crashing the game. Neither writes game memory (only Yoobe's out-buffer).
#include "entity_pools.h"

#define NOMINMAX
#include <windows.h>

#include "game.h"

namespace leonida::pools {

namespace {

using HandleFn = void (*)(uint64_t, uint64_t*, int32_t);
using FromIdFn = uint64_t (*)(uint32_t);

// The guards hold no C++ objects (SEH and unwinding do not mix).
int Filter(unsigned long code) {
  return code == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH;
}
bool GuardHandle(HandleFn f, uint64_t ent, uint64_t* h) {
  __try {
    f(ent, h, 2);  // Worldsmith handle_of: (entity, out [u64; 2], 2)
    return true;
  } __except (Filter(GetExceptionCode())) {
    return false;
  }
}
bool GuardFromId(FromIdFn f, uint32_t id, uint64_t* out) {
  __try {
    *out = f(id);
    return true;
  } __except (Filter(GetExceptionCode())) {
    return false;
  }
}

class Process final : public Source {
 public:
  Process(const GameImage& game, const Addresses& a) {
    auto at = [&](const std::optional<uintptr_t>& f) { return f ? game.base + *f : uintptr_t{0}; };
    handle_ = at(a.entity_handle);
    from_id_ = at(a.entity_from_id);
  }
  bool Read(uintptr_t at, void* out, size_t n) override {
    if (n == 0) return true;
    SIZE_T got = 0;
    return ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<LPCVOID>(at), out, n, &got) && got == n;
  }
  std::optional<EntityHandle> HandleOf(uintptr_t entity) override { return GuardedEntityHandle(handle_, entity); }
  uintptr_t FromId(uint32_t id) override { return GuardedEntityFromId(from_id_, id); }

 private:
  uintptr_t handle_ = 0;
  uintptr_t from_id_ = 0;
};

}  // namespace

std::optional<EntityHandle> GuardedEntityHandle(uintptr_t fn, uintptr_t entity) {
  uint64_t h[2] = {0, 0};
  if (!fn || !GuardHandle(reinterpret_cast<HandleFn>(fn), entity, h)) return std::nullopt;
  return EntityHandle{h[0], h[1]};
}

uintptr_t GuardedEntityFromId(uintptr_t fn, uint32_t id) {
  uint64_t e = 0;
  if (!fn || !GuardFromId(reinterpret_cast<FromIdFn>(fn), id, &e)) return 0;
  return uintptr_t(e);
}

std::shared_ptr<Source> ProcessPoolSource(const GameImage& game, const Addresses& a) {
  return std::make_shared<Process>(game, a);
}

}  // namespace leonida::pools
