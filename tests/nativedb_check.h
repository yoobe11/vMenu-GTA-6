// SPDX-License-Identifier: GPL-3.0-or-later
// The one rule that decides whether a ScriptHook VI NativeDB entry may be used (CC BY 4.0 data, see
// docs/leonida-features.md Part F). tools/nativedb.py applies the same rule independently.
#pragma once
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_map>

#include "json.h"

namespace leonida::nativedb {

// 0x09D5557CAEFDE2C9: Worldsmith GET_PREV_WEATHER_TYPE_HASH vs NativeDB GET_NEXT_WEATHER_TYPE_HASH_NAME.
inline constexpr uint64_t kExcludedHash = 0x09D5557CAEFDE2C9;

struct DbEntry {
  uint64_t hash = 0;
  std::string name;
  std::string confidence;
  int argc = -1;
};

// The database parsed once: hash -> entry (all namespaces).
using DbIndex = std::unordered_map<uint64_t, DbEntry>;

inline bool IsTrustedConfidence(std::string_view c) {
  return c == "verified-high" || c == "verified-medium" || c == "verified-descriptive" || c == "corroborated";
}

// The trust rule: a trusted confidence level, and not the excluded hash.
inline bool IsTrusted(const DbEntry& e) { return IsTrustedConfidence(e.confidence) && e.hash != kExcludedHash; }

// Parses one raw JSON object text (a nested value is kept as raw text by json::ParseObject).
inline std::optional<json::Object> Sub(const json::Value* v) {
  if (!v || v->type != json::Type::Object) return std::nullopt;
  return json::ParseObject(v->raw);
}

// A key is "0x" then 1-16 hex digits and nothing else; anything else is malformed (nullopt, never 0).
inline std::optional<uint64_t> ParseHashKey(std::string_view key) {
  if (key.size() < 3 || key.size() > 18 || key[0] != '0' || (key[1] != 'x' && key[1] != 'X')) return std::nullopt;
  uint64_t h = 0;
  for (const char c : key.substr(2)) {
    int d;
    if (c >= '0' && c <= '9') d = c - '0';
    else if (c >= 'a' && c <= 'f') d = c - 'a' + 10;
    else if (c >= 'A' && c <= 'F') d = c - 'A' + 10;
    else return std::nullopt;
    h = (h << 4) | uint64_t(d);
  }
  return h;
}

// Parses every entry of every namespace once. A malformed key or a non-object entry is skipped.
inline DbIndex BuildIndex(const json::Object& db) {
  DbIndex index;
  for (const json::Member& ns : db.members()) {
    auto nso = Sub(&ns.value);
    if (!nso) continue;
    for (const json::Member& m : nso->members()) {
      const auto hash = ParseHashKey(m.key);
      if (!hash) continue;
      auto eo = Sub(&m.value);
      if (!eo) continue;
      DbEntry e;
      e.hash = *hash;
      if (const json::Value* n = eo->Find("name"); n && n->type == json::Type::String) e.name = n->string;
      if (auto vi = Sub(eo->Find("vi"))) {
        if (const json::Value* c = vi->Find("confidence"); c && c->type == json::Type::String) e.confidence = c->string;
        if (const json::Value* a = vi->Find("argc"); a && a->type == json::Type::Number) e.argc = int(a->number);
      }
      index.emplace(*hash, std::move(e));
    }
  }
  return index;
}

inline std::optional<DbEntry> Lookup(const DbIndex& index, uint64_t hash) {
  const auto it = index.find(hash);
  if (it == index.end()) return std::nullopt;
  return it->second;
}

inline std::optional<json::Object> LoadDb(const std::filesystem::path& p) {
  std::ifstream f(p, std::ios::binary);
  if (!f) return std::nullopt;
  std::ostringstream ss;
  ss << f.rdbuf();
  return json::ParseObject(ss.str());
}

inline std::filesystem::path DefaultDbPath() {
  if (const char* e = std::getenv("LEONIDA_NATIVEDB"); e && *e) return e;
  return std::filesystem::path(LEONIDA_REPO_ROOT) / "reference" / "scripthook-vi-nativedb" / "db_1794606036_natives.json";
}

}  // namespace leonida::nativedb
