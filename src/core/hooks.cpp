// SPDX-License-Identifier: GPL-3.0-or-later
#include "hooks.h"

#include <cstddef>
#include <iterator>

namespace leonida {

void HookRegistry::Add(std::string name, std::function<void()> remove) {
  hooks_.push_back({std::move(name), std::move(remove)});
}

bool HookRegistry::RemoveAll() {
  auto pending = std::move(hooks_);
  hooks_.clear();
  std::vector<Entry> failed;
  for (auto it = pending.rbegin(); it != pending.rend(); ++it) {
    try {
      if (it->remove) it->remove();
    } catch (...) {
      failed.push_back(std::move(*it));
    }
  }
  hooks_.assign(std::make_move_iterator(failed.rbegin()), std::make_move_iterator(failed.rend()));
  return hooks_.empty();
}

bool HookRegistry::Remove(std::string_view name) {
  // A remover may not touch the registry (the core holds g_mutex around every call), so the vector is stable.
  bool left = false;
  for (size_t i = hooks_.size(); i-- > 0;) {
    if (hooks_[i].name != name) continue;
    try {
      if (hooks_[i].remove) hooks_[i].remove();
      hooks_.erase(hooks_.begin() + static_cast<std::ptrdiff_t>(i));
    } catch (...) {
      left = true;  // stays registered: its hook may still be installed
    }
  }
  return !left;
}

}  // namespace leonida
