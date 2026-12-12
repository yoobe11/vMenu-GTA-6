// SPDX-License-Identifier: GPL-3.0-or-later
#include "natives.h"

#include <cstdio>
#include <string>
#include <unordered_set>
#include <utility>

namespace leonida {

namespace {
// Written only while no script hook is live (before install, after removal), read on the script
// thread; the hook install/removal stores order those accesses.
std::unordered_map<uint64_t, NativeHandler> g_table;
// Unknown hashes already logged (script thread only): a per-tick feature would otherwise log every
// tick. Reset with the table.
std::unordered_set<uint64_t> g_reported;

std::string Hex(uint64_t v) {
  char buf[24];
  std::snprintf(buf, sizeof buf, "0x%llX", static_cast<unsigned long long>(v));
  return buf;
}
}  // namespace

void SetNativeTable(std::unordered_map<uint64_t, NativeHandler> table) {
  g_table = std::move(table);
  g_reported.clear();
}
void ClearNativeTable() {
  g_table.clear();
  g_reported.clear();
}

namespace detail {
bool CallNative(uint64_t hash, NativeArgs& args, uint64_t (&ret)[kRetSlots]) noexcept {
  try {
    if (!InScriptPump()) {
      NativeLog("native " + Hex(hash) + " refused: Invoke called off the script thread");
      return false;
    }
    if (args.overflow()) {
      NativeLog("native " + Hex(hash) + " refused: more than 32 argument slots");
      return false;
    }
    const auto it = g_table.find(hash);
    if (it == g_table.end() || !it->second) {
      if (g_reported.insert(hash).second) NativeLog("unknown native " + Hex(hash) + " (refused; logged once)");
      return false;
    }
    NativeCtx ctx{args.slots(), ret, args.count(), 4};
    it->second(&ctx);
    return true;
  } catch (...) {
    return false;
  }
}
}  // namespace detail

std::string FormatPlayerPedLine(EntityHandle ped, Vector3 at) {
  char buf[160];
  std::snprintf(buf, sizeof buf, "player ped 0x%llX:0x%llX at %.2f %.2f %.2f", static_cast<unsigned long long>(ped.lo),
                static_cast<unsigned long long>(ped.hi), at.x, at.y, at.z);
  return buf;
}

}  // namespace leonida
