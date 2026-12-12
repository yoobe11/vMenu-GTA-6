// SPDX-License-Identifier: GPL-3.0-or-later
#include "yoobe_rename.h"

#include <algorithm>
#include <cctype>

namespace leonida {

namespace {

bool SameName(std::string_view a, std::string_view b) {
  return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
           return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
         });
}

std::string Slashes(std::string_view p) {
  std::string s(p);
  std::replace(s.begin(), s.end(), '/', '\\');
  return s;
}

bool SamePath(std::string_view a, std::string_view b) { return SameName(Slashes(a), Slashes(b)); }

bool Has(const FolderState& f, std::string_view path) {
  return f.exists && std::any_of(f.files.begin(), f.files.end(), [&](const std::string& e) { return SamePath(e, path); });
}

// The first part of a relative path ("config" of "config\\config.json"); the whole path for a root file.
std::string_view Top(std::string_view p) {
  const size_t at = p.find_first_of("\\/");
  return at == std::string_view::npos ? p : p.substr(0, at);
}

}  // namespace

bool IsMigrationTemp(std::string_view path) {
  return path.size() > kMigrationTempTag.size() &&
         SameName(path.substr(path.size() - kMigrationTempTag.size()), kMigrationTempTag);
}

std::vector<CopyStep> PlanMigration(const FolderState& old_dir, const FolderState& new_dir) {
  std::vector<CopyStep> copy;
  if (!old_dir.exists) return copy;
  const struct {
    std::string_view root, moved;
  } kRootFiles[] = {{"config.json", "config\\config.json"}, {"language.json", "lang\\language.json"}};
  for (const std::string& f : old_dir.files) {
    if (IsMigrationTemp(f)) continue;
    const std::string_view top = Top(f);
    const bool is_root = top.size() == f.size();
    bool take = false;
    if (is_root) {
      take = SameName(f, "settings.txt");
      for (const auto& r : kRootFiles)
        if (SameName(f, r.root))
          take = !Has(old_dir, r.moved) && !Has(new_dir, r.root) && !Has(new_dir, r.moved);
    } else {
      for (const std::string_view dir : {"config", "lang", "xml"})
        if (SameName(top, dir)) take = true;
    }
    if (take && !Has(new_dir, f)) copy.push_back({Slashes(f), Slashes(f)});
  }
  return copy;
}

LoaderRole DecideLoaderRole(MutexClaim own, MutexClaim old, bool old_core_present) {
  if (own == MutexClaim::Failed) return LoaderRole::IdleNoMutex;
  if (own == MutexClaim::AlreadyHeld) return LoaderRole::IdleSecondCopy;
  if (old == MutexClaim::AlreadyHeld && old_core_present) return LoaderRole::IdleOldLoaderRunning;
  return LoaderRole::Run;
}

}  // namespace leonida
