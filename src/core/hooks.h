// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace leonida {

// Every installed hook registers a remover here. CoreStop drains it (the overlay and input by name first, then the
// rest newest first: core/core_stop.h), so the core never leaves a patch behind when its DLL is unloaded. Every hook
// (script bridge, input, overlay) adds one.
//
// Removers must be idempotent: one may run twice (CoreStart's failure cleanup, then the loader's
// safety-net CoreStop), and a remover that threw after partly unpatching is run again later.
//
// Thread safety: none of its own. The core guards it with g_mutex (core/main.cpp), and every
// caller must hold that mutex around g_hooks.Add.
class HookRegistry {
 public:
  void Add(std::string name, std::function<void()> remove);
  // Runs every remover, newest first; a throwing remover does not stop the others. Returns true if
  // all hooks are gone. A remover that threw stays registered (its hook may still be installed), so
  // a later call retries it and Count() reports it.
  bool RemoveAll();
  // Runs the removers registered under `name` only, newest first, as RemoveAll does. Returns true if none with that
  // name is left (also when there was none).
  bool Remove(std::string_view name);
  size_t Count() const { return hooks_.size(); }

 private:
  struct Entry {
    std::string name;
    std::function<void()> remove;
  };
  std::vector<Entry> hooks_;
};

}  // namespace leonida
